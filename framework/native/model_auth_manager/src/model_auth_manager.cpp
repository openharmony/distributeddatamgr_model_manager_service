/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "model_auth_manager.h"

#include <cstdlib>
#include <fstream>
#include <filesystem>

#include "ability_manager_client.h"
#include "common_utils.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "mms_ffrt.h"
#include "file_utils.h"
#include "in_process_call_wrapper.h"
#include "ipc_skeleton.h"
#include "parameters.h"
#include "want.h"
#include "window_manager_lite.h"
#include "model_config_manager.h"
#include "model_download_manager.h"
#include "model_file_manager.h"
#include "model_status_manager.h"

namespace OHOS {
namespace ModelManagerService {
using namespace Rosen;
using namespace Security::AccessToken;

static constexpr const char *AUTH_TO_DOWNLOAD = "authToDownload";
static constexpr uint32_t SHORT_TIME = 1;  // 1ms

// Timer names must be unique per running task, so that several authorized
// downloads do not overwrite each other's timer.
static std::string MakeAuthDownloadTimerName(const std::string &modelName)
{
    return std::string(AUTH_TO_DOWNLOAD) + "_" + modelName;
}

// Empty by default: read the real system parameter. Unit tests set a value to
// override the read-only const.* parameter (see model_auth_manager.h).
std::string ModelAuthManager::testOverseaParam_;

// Negative by default: read the real network state (see model_auth_manager.h).
int32_t ModelAuthManager::testDownloadNetworkError_ = -1;

ModelAuthManager::ModelAuthManager()
{
    auto callback = [](MmsCommonEvent event) {
        if (event == MmsCommonEvent::EVENT_NETWORK_CONNECTED) {
            ModelAuthManager::GetInstance().ResumeDeferredDownloads();
        }
    };
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_NETWORK_CONNECTED, callback);
}

ModelAuthManager &ModelAuthManager::GetInstance()
{
    static ModelAuthManager instance;
    return instance;
}

bool ModelAuthManager::IsMmsDialogHap()
{
    auto tokenId = IPCSkeleton::GetCallingTokenID();
    auto tokenType = AccessTokenKit::GetTokenTypeFlag(tokenId);
    MMS_CHECK_RETURN_LOGE(tokenType == ATokenTypeEnum::TOKEN_HAP, false, "Not hap request");

    HapTokenInfo hapInfo;
    int32_t ret = AccessTokenKit::GetHapTokenInfo(tokenId, hapInfo);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), false, "Get hap info failed");
    MMS_CHECK_RETURN_LOGE(hapInfo.bundleName == MMS_AUTH_DIALOG_BUNDLE, false, "Not Dcas dialog hap");
    return true;
}

int32_t ModelAuthManager::RequestAuthViaDialog(const ModelDownloadInfo &info, int32_t callerPid, uint64_t modelSize,
    uint32_t callerTokenId)
{
    std::string modelName = info.GetName();

    // Get userId first (lightweight token query), check auth before expensive window info lookup.
    AppInfo appInfo;
    int32_t ret = GetCallerAppInfo(appInfo, callerTokenId);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Get caller hap info failed");
    int32_t userId = appInfo.userId;
    MMS_CHECK_RETURN_LOGE(userId != ERROR_USERID,
        static_cast<int32_t>(MMSError::E_INVALID_PARAM), "Invalid userId");

    if (IsAuthorized(modelName, userId)) {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    WindowRect windowRect;
    sptr<IRemoteObject> abilityToken = nullptr;
    ret = GetCallerWindowInfo(callerPid, callerTokenId, userId, windowRect, abilityToken);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "Get window info failed for pid %{public}d, cannot show auth dialog", callerPid);

    std::string reqKey = MakeAuthKey(modelName, userId);
    std::lock_guard<std::mutex> lock(requestMutex_);
    if (pendingRequests_.count(reqKey) > 0) {
        MMS_LOGI("Auth dialog already pending for %{public}s, userId=%{public}d", modelName.c_str(), userId);
        return static_cast<int32_t>(MMSError::MANAGE_E_WAITING_AUTH);
    }

    AuthRequest req;
    req.modelName = modelName;
    req.callerPid = callerPid;
    req.userId = userId;
    req.windowRect = windowRect;
    req.modelSize = modelSize;
    req.abilityToken = abilityToken;
    return ConnectAuthAbility(req);
}

int32_t ModelAuthManager::GetCallerAppInfo(AppInfo &info, uint32_t callerTokenId)
{
    info.userId = ERROR_USERID;
    info.tokenId = callerTokenId;
    info.tokenType = AccessTokenKit::GetTokenTypeFlag(info.tokenId);
    MMS_CHECK_RETURN_LOGE(info.tokenType == ATokenTypeEnum::TOKEN_HAP,
        static_cast<int32_t>(MMSError::E_INVALID_PARAM),
        "Not hap, not allow use dialog, tokenType:%{public}d", info.tokenType);

    HapTokenInfo hapInfo;
    int32_t ret = AccessTokenKit::GetHapTokenInfo(info.tokenId, hapInfo);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM), "Get hap info failed");
    info.bundleName = hapInfo.bundleName;
    info.appIndex = hapInfo.instIndex;
    info.userId = hapInfo.userID;

    MMS_LOGD("GetAppInfo complete: bundleName=%{public}s, userId=%{public}d, tokenType=%{public}d",
        info.bundleName.c_str(), info.userId, info.tokenType);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelAuthManager::GetCallerWindowInfo(int32_t callerPid, uint32_t callerTokenId, int32_t userId,
                                              WindowRect &windowRect, sptr<IRemoteObject> &abilityToken)
{
    MMS_CHECK_RETURN_LOGE(userId != ERROR_USERID,
        static_cast<int32_t>(MMSError::E_INVALID_PARAM), "Invalid userId");

    auto &wmLite = WindowManagerLite::GetInstance(userId);
    std::vector<MainWindowInfo> mainWindows;
    auto wret = wmLite.GetAllMainWindowInfos(mainWindows);
    MMS_CHECK_RETURN_LOGE(wret == WMError::WM_OK, static_cast<int32_t>(MMSError::MANAGE_E_NO_WINDOW),
        "GetAllMainWindowInfos failed, ret=%{public}d", static_cast<int32_t>(wret));

    int32_t targetWindowId = -1;
    for (const auto &info : mainWindows) {
        if (info.pid_ == callerPid) {
            targetWindowId = info.persistentId_;
            break;
        }
    }

    MMS_CHECK_RETURN_LOGE(targetWindowId >= 0, static_cast<int32_t>(MMSError::MANAGE_E_NO_WINDOW),
        "No main window found for pid %{public}d", callerPid);

    FocusChangeInfo focusWindowInfo;
    WindowManagerLite::GetInstance(userId).GetFocusWindowInfo(focusWindowInfo);
    MMS_CHECK_RETURN_LOGE(focusWindowInfo.windowId_ == targetWindowId,
        static_cast<int32_t>(MMSError::MANAGE_E_WINDOW_NOT_FOCUS),
        "Current focus window not requst hap window");
    abilityToken = focusWindowInfo.abilityToken_;
    MMS_CHECK_RETURN_LOGE(abilityToken != nullptr, static_cast<int32_t>(MMSError::E_INVALID_PARAM),
        "AbilityToken is nullptr");

    WindowInfoOption option;
    option.windowId = targetWindowId;
    std::vector<sptr<WindowInfo>> windowInfos;
    wret = wmLite.ListWindowInfo(option, windowInfos);
    MMS_CHECK_RETURN_LOGE(wret == WMError::WM_OK, static_cast<int32_t>(MMSError::MANAGE_E_NO_WINDOW),
        "ListWindowInfo failed, ret=%{public}d", static_cast<int32_t>(wret));
    MMS_CHECK_RETURN_LOGE(!windowInfos.empty(), static_cast<int32_t>(MMSError::MANAGE_E_NO_WINDOW),
        "WindowInfo is empty");
    MMS_CHECK_RETURN_LOGE(windowInfos[0] != nullptr, static_cast<int32_t>(MMSError::MANAGE_E_NO_WINDOW),
        "WindowInfo[0] is nullptr");

    WindowLayoutInfo windowlayoutInfo = windowInfos[0]->windowLayoutInfo;
    const auto &rect = windowlayoutInfo.rect;
    windowRect.left = rect.posX_;
    windowRect.top = rect.posY_;
    windowRect.width = static_cast<int32_t>(rect.width_);
    windowRect.height = static_cast<int32_t>(rect.height_);
    return static_cast<int32_t>(MMSError::E_OK);
}

AAFwk::Want ModelAuthManager::BuildAuthWant(const AuthRequest &req, const sptr<AuthResultCallback> &callback)
{
    AAFwk::Want want;
    want.SetElementName(MMS_AUTH_DIALOG_BUNDLE, MMS_AUTH_DIALOG_ABILITY);
    want.SetAction(MMS_AUTH_DIALOG_ABILITY);
    want.SetParam(PARAM_MODEL_NAME, req.modelName);
    want.SetParam(PARAM_MODEL_SIZE, static_cast<int64_t>(req.modelSize));
    want.SetParam(PARAM_WINDOW_LEFT, req.windowRect.left);
    want.SetParam(PARAM_WINDOW_TOP, req.windowRect.top);
    want.SetParam(PARAM_WINDOW_WIDTH, req.windowRect.width);
    want.SetParam(PARAM_WINDOW_HEIGHT, req.windowRect.height);
    want.SetParam(PARAM_TOKEN_KEY, req.abilityToken);
    want.SetParam(PARAM_AUTH_CALLBACK, callback->AsObject());
    // Tell the dialog whether the model is already installed (update flow) and
    // whether the device is in the overseas variant (oversea dialog copy).
    ModelConfig modelConfig;
    int32_t ret = ModelConfigManager::GetInstance().GetInstallModelConfig(req.modelName, modelConfig);
    want.SetParam(PARAM_IS_UPDATE, ret == static_cast<int32_t>(MMSError::E_OK) ? 1 : 0);
    std::string isOverseaStr = testOverseaParam_.empty()
        ? OHOS::system::GetParameter("const.cust.is_oversea", "false")
        : testOverseaParam_;
    bool isOversea = (isOverseaStr == "true");
    want.SetParam(PARAM_IS_OVERSEA, isOversea);
    return want;
}

std::string ModelAuthManager::MakeAuthKey(const std::string &modelName, int32_t userId)
{
    return modelName + "/" + std::to_string(userId);
}

int32_t ModelAuthManager::ConnectAuthAbility(const AuthRequest &req)
{
    std::string reqKey = MakeAuthKey(req.modelName, req.userId);
    auto callback = sptr<AuthResultCallback>::MakeSptr(reqKey);
    authCallbacks_[reqKey] = callback;
    AAFwk::Want want = BuildAuthWant(req, callback);

    auto abilityManager = AAFwk::AbilityManagerClient::GetInstance();
    if (abilityManager == nullptr) {
        MMS_LOGE("Get ability manager service failed");
        authCallbacks_.erase(reqKey);
        return static_cast<int32_t>(MMSError::MANAGE_E_START_DIALOG_FAILED);
    }

    auto connection = sptr<DialogConnection>::MakeSptr(reqKey);
    dialogConnections_[reqKey] = connection;
    int32_t ret = IN_PROCESS_CALL(abilityManager->ConnectAbility(want,
        iface_cast<AAFwk::IAbilityConnection>(connection), nullptr));
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to connect auth ability for %{public}s, ret=%{public}d", req.modelName.c_str(), ret);
        dialogConnections_.erase(reqKey);
        authCallbacks_.erase(reqKey);
        return static_cast<int32_t>(MMSError::MANAGE_E_START_DIALOG_FAILED);
    }

    ret = IN_PROCESS_CALL(abilityManager->StartAbility(want));
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to start auth ability for %{public}s, ret=%{public}d", req.modelName.c_str(), ret);
        IN_PROCESS_CALL(abilityManager->DisconnectAbility(connection));
        dialogConnections_.erase(reqKey);
        authCallbacks_.erase(reqKey);
        return static_cast<int32_t>(MMSError::MANAGE_E_START_DIALOG_FAILED);
    }
    AuthRequest storedReq = req;
    storedReq.previousStatus = ModelStatusManager::GetInstance().GetModelStatus(req.modelName);
    ModelDownloadInfo statusInfo(req.modelName);
    ModelFileManager::GetInstance().NotifyDownloadStatusToBusiness(0, statusInfo);
    pendingRequests_[reqKey] = std::move(storedReq);

    MMS_LOGI("Auth dialog launched for %{public}s, userId=%{public}d, returning ERR_AUTH_WAITING",
        req.modelName.c_str(), req.userId);
    MMSTimer::GetInstance().DelayUnloadSA();
    return static_cast<int32_t>(MMSError::MANAGE_E_WAITING_AUTH);
}

bool ModelAuthManager::CleanupAuthRequestLocked(std::map<std::string, AuthRequest>::iterator it,
    ModelDownloadInfo &info, sptr<DialogConnection> &connection)
{
    if (it == pendingRequests_.end()) {
        return false;
    }
    std::string reqKey = it->first;
    info.SetStatus(it->second.previousStatus);
    ModelStatusManager::GetInstance().SetModelStatus(it->second.modelName, it->second.previousStatus);
    pendingRequests_.erase(it);
    authCallbacks_.erase(reqKey);
    connection = dialogConnections_[reqKey];
    dialogConnections_.erase(reqKey);
    return true;
}

// Ends the request under the request lock and hands out its data. False when no
// request waits for the key any more (already handled by the disconnect callback).
bool ModelAuthManager::TakeAuthRequest(const std::string &reqKey, int32_t authResult, std::string &modelName,
    ModelDownloadInfo &info, sptr<DialogConnection> &connection, bool &isAuthorized)
{
    std::lock_guard<std::mutex> lock(requestMutex_);
    auto it = pendingRequests_.find(reqKey);
    if (it == pendingRequests_.end()) {
        MMS_LOGI("Auth result already handled for %{public}s, skip", reqKey.c_str());
        return false;
    }
    modelName = it->second.modelName;
    int32_t userId = it->second.userId;
    // The notifications of the request name its model; the status is set by the cleanup.
    info = ModelDownloadInfo(modelName);
    if (!CleanupAuthRequestLocked(it, info, connection)) {
        MMS_LOGI("Auth result already handled for %{public}s, skip", reqKey.c_str());
        return false;
    }
    // Create auth file under lock to prevent concurrent duplicate dialog
    isAuthorized = authResult == static_cast<int32_t>(DownloadAuthResult::AUTHORIZED) &&
        CreateAuthFileLocked(userId, modelName);
    return true;
}

// Disconnects the dialog ability outside the request lock, which its callbacks take.
void ModelAuthManager::DisconnectDialog(const sptr<DialogConnection> &connection)
{
    if (connection == nullptr) {
        return;
    }
    auto abilityManager = AAFwk::AbilityManagerClient::GetInstance();
    if (abilityManager != nullptr) {
        IN_PROCESS_CALL(abilityManager->DisconnectAbility(connection));
    }
}

int32_t ModelAuthManager::HandleAuthResult(const std::string &reqKey, int32_t authResult)
{
    std::string modelName;
    ModelDownloadInfo info;
    sptr<DialogConnection> connection = nullptr;
    bool isAuthorized = false;
    // Mutual exclusion: skip if already handled by disconnect callback
    if (!TakeAuthRequest(reqKey, authResult, modelName, info, connection, isAuthorized)) {
        return authResult == static_cast<int32_t>(DownloadAuthResult::AUTHORIZED) ?
            HandleConsentWithoutRequest(reqKey) : static_cast<int32_t>(MMSError::E_OK);
    }
    DisconnectDialog(connection);
    if (!isAuthorized) {
        ModelFileManager::GetInstance().NotifyDownloadStatusToBusiness(
            static_cast<int32_t>(MMSError::MANAGE_E_USER_DENIED), info);
        MMS_LOGI("Handle Auth result submitted async");
        return static_cast<int32_t>(MMSError::E_OK);
    }
    return ScheduleAuthorizedDownload(info);
}

// The user agreed and the consent is recorded: the download starts through the timer,
// or waits for its network. Returns what the caller of the authorization interface
// is to learn about it.
int32_t ModelAuthManager::ScheduleAuthorizedDownload(const ModelDownloadInfo &info)
{
    // The consent is announced, because a later download of the model must not ask again.
    ModelFileManager::GetInstance().NotifyDownloadStatusToBusiness(
        static_cast<int32_t>(MMSError::MANAGE_USER_AGREE), info);

    // The download that follows the consent needs the model's network. Checking it here
    // reports the reason to the caller (the authorization dialog); the business is told
    // as well, because the model keeps its status and nothing else would.
    int32_t networkErr = GetDownloadNetworkError(info.GetName());
    if (networkErr != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Network not available for authorized download, model: %{public}s, ret=%{public}d",
            info.GetName().c_str(), networkErr);
        DeferAuthorizedDownload(info, networkErr);
        return networkErr;
    }
    auto task = [info](const std::string &) {
        ModelAuthManager::GetInstance().StartAuthorizedDownload(info);
    };
    int32_t timerRet = MMSTimer::GetInstance().StartTimer(MakeAuthDownloadTimerName(info.GetName()), SHORT_TIME,
        task);
    if (timerRet != static_cast<int32_t>(MMSError::E_OK)) {
        // Nothing will start the download: report that instead of a request taken for granted.
        MMS_LOGE("Start authorized download timer failed, model: %{public}s, ret=%{public}d",
            info.GetName().c_str(), timerRet);
        return timerRet;
    }
    MMS_LOGI("Handle Auth result submitted async");
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelAuthManager::AbortAuthRequest(const std::string &reqKey, int32_t errCode)
{
    std::string modelName;
    ModelDownloadInfo info;
    sptr<DialogConnection> connection = nullptr;
    bool isAuthorized = false;
    // Taken without a consent: the download the user agreed to never starts, which the
    // caller of the authorization interface reports; the business is not told.
    if (!TakeAuthRequest(reqKey, static_cast<int32_t>(DownloadAuthResult::DENIED), modelName, info, connection,
        isAuthorized)) {
        return errCode;
    }
    DisconnectDialog(connection);
    return errCode;
}

int32_t ModelAuthManager::HandleConsentWithoutRequest(const std::string &reqKey)
{
    // No dialog waits for this consent, so nothing is started on it. For a model the user it
    // was given for is authorized for already, the network is the only thing that can hold
    // its download back: that is reported instead of a success that starts nothing.
    size_t separator = reqKey.find_last_of('/');
    if (separator == std::string::npos) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    std::string modelName = reqKey.substr(0, separator);
    int32_t userId = static_cast<int32_t>(std::strtol(reqKey.c_str() + separator + 1, nullptr, 10));
    if (!IsAuthorized(modelName, userId)) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    int32_t networkErr = GetDownloadNetworkError(modelName);
    if (networkErr != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Network not available for authorized model, model: %{public}s, ret=%{public}d",
            modelName.c_str(), networkErr);
    }
    return networkErr;
}

int32_t ModelAuthManager::GetDownloadNetworkError(const std::string &modelName)
{
    if (testDownloadNetworkError_ >= 0) {
        return testDownloadNetworkError_;
    }
    ModelConfig modelConfig;
    if (!ModelConfigManager::GetInstance().IsModelSupported(modelName, modelConfig)) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    return CommonUtils::CheckNetworkState(modelConfig.network);
}

void ModelAuthManager::NotifyDownloadNotStarted(const ModelDownloadInfo &info, int32_t errCode)
{
    // Same shape as any other download that fails to start: DOWNLOAD_FAILED plus the
    // reason. The persisted status is left alone (it still describes the model).
    ModelDownloadInfo failed = info;
    failed.SetStatus(ModelStatus::DOWNLOAD_FAILED);
    ModelFileManager::GetInstance().NotifyDownloadStatusToBusiness(errCode, failed);
}

void ModelAuthManager::DeferAuthorizedDownload(const ModelDownloadInfo &info, int32_t networkErr)
{
    {
        std::lock_guard<std::mutex> lock(requestMutex_);
        deferredDownloads_[info.GetName()] = info;
    }
    MMS_LOGI("Authorized download waits for the network, model: %{public}s, ret=%{public}d",
        info.GetName().c_str(), networkErr);
    // The business learns why nothing is downloading: the model keeps its status and the
    // notification carries the unmet network condition.
    ModelFileManager::GetInstance().NotifyDownloadStatusToBusiness(networkErr, info);
}

void ModelAuthManager::StartAuthorizedDownload(const ModelDownloadInfo &info)
{
    // The package needs room on the device: a download that is known to have none is
    // rejected before it starts instead of failing later during the install.
    int32_t ret = ModelFileManager::GetInstance().DownloadModel(info, true);
    if (ret == static_cast<int32_t>(MMSError::E_OK)) {
        return;
    }
    if (IsNetworkError(ret)) {
        // The network went away between the check and the start, or does not satisfy the
        // model after all: wait for it like a consent given offline.
        DeferAuthorizedDownload(info, ret);
        return;
    }
    MMS_LOGE("Authorized download did not start, model: %{public}s, ret=%{public}d",
        info.GetName().c_str(), ret);
    NotifyDownloadNotStarted(info, ret);
}

void ModelAuthManager::ResumeDeferredDownloads()
{
    std::map<std::string, ModelDownloadInfo> deferred;
    {
        std::lock_guard<std::mutex> lock(requestMutex_);
        deferred = deferredDownloads_;
    }
    for (const auto &item : deferred) {
        const std::string &modelName = item.first;
        // The authorization belongs to the user who gave it: once another user is
        // active the download must not start behind that user's back.
        int32_t userId = MmsCommonEventManager::GetInstance().GetActiveUserId();
        if (GetDownloadNetworkError(modelName) != static_cast<int32_t>(MMSError::E_OK) ||
            !IsAuthorized(modelName, userId)) {
            continue;
        }
        MMS_LOGI("Network available again, start authorized download, model: %{public}s", modelName.c_str());
        auto task = [info = item.second](const std::string &) {
            ModelAuthManager::GetInstance().StartAuthorizedDownload(info);
        };
        int32_t timerRet = MMSTimer::GetInstance().StartTimer(MakeAuthDownloadTimerName(modelName), SHORT_TIME,
            task);
        if (timerRet != static_cast<int32_t>(MMSError::E_OK)) {
            // The start was not scheduled: keep the entry, the next network event tries again.
            MMS_LOGE("Start deferred authorized download timer failed, model: %{public}s, ret=%{public}d",
                modelName.c_str(), timerRet);
            continue;
        }
        RemoveDeferredDownload(modelName);
    }
}

bool ModelAuthManager::HasDeferredDownload()
{
    std::lock_guard<std::mutex> lock(requestMutex_);
    return !deferredDownloads_.empty();
}

void ModelAuthManager::RemoveDeferredDownload(const std::string &modelName)
{
    std::lock_guard<std::mutex> lock(requestMutex_);
    deferredDownloads_.erase(modelName);
}

bool ModelAuthManager::CreateAuthFileLocked(int32_t userId, const std::string &modelName)
{
    if (userId == ERROR_USERID) {
        MMS_LOGW("Invalid userId for auth file, modelName=%{public}s", modelName.c_str());
        return false;
    }
    if (!EnsureAuthDir(userId)) {
        MMS_LOGW("Ensure auth dir failed, modelName=%{public}s, userId=%{public}d", modelName.c_str(), userId);
        return false;
    }
    std::string authFilePath = GetAuthFilePath(modelName, userId);
    if (!CreateAuthFile(authFilePath, CONFIG_FILE_PERMISSION)) {
        MMS_LOGW("Create auth file failed, modelName=%{public}s", modelName.c_str());
        return false;
    }
    UpdateAuthCache(MakeAuthKey(modelName, userId), true);
    return true;
}

int32_t ModelAuthManager::HandleDialogDisconnected(const std::string &reqKey)
{
    ModelDownloadInfo info;
    sptr<DialogConnection> connection = nullptr;
    {
        std::lock_guard<std::mutex> lock(requestMutex_);
        auto it = pendingRequests_.find(reqKey);
        if (it == pendingRequests_.end()) {
            MMS_LOGI("Disconnect cleanup not needed for %{public}s, already handled", reqKey.c_str());
            return static_cast<int32_t>(MMSError::E_OK);
        }
        info = ModelDownloadInfo(it->second.modelName);
        if (!CleanupAuthRequestLocked(it, info, connection)) {
            MMS_LOGI("Disconnect cleanup not needed for %{public}s, already handled", reqKey.c_str());
            return static_cast<int32_t>(MMSError::E_OK);
        }
    }
    MMS_LOGW("Dialog abnormal disconnected for %{public}s, cleaning up", reqKey.c_str());
    ModelFileManager::GetInstance().NotifyDownloadStatusToBusiness(
        static_cast<int32_t>(MMSError::MANAGE_E_USER_DENIED), info);
    return static_cast<int32_t>(MMSError::E_OK);
}

bool ModelAuthManager::IsAuthorized(const std::string &modelName, int32_t userId)
{
    if (userId == ERROR_USERID) {
        MMS_LOGE("IsAuthorized: invalid userId");
        return false;
    }
    std::string reqKey = MakeAuthKey(modelName, userId);
    {
        std::lock_guard<std::mutex> lock(authCacheMutex_);
        auto it = authCache_.find(reqKey);
        if (it != authCache_.end()) {
            return it->second;
        }
    }
    std::string authFilePath = GetAuthFilePath(modelName, userId);
    if (!IsValidAuthFilePath(authFilePath)) {
        MMS_LOGE("IsAuthorized: invalid auth file path");
        return false;
    }
    bool authorized = FileUtils::IsExistPath(authFilePath);
    UpdateAuthCache(reqKey, authorized);
    return authorized;
}

int32_t ModelAuthManager::RemoveAuthFile(const std::string &modelName, int32_t userId)
{
    if (userId == ERROR_USERID) {
        MMS_LOGE("RemoveAuthFile: invalid userId");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    std::string authFilePath = GetAuthFilePath(modelName, userId);
    if (!IsValidAuthFilePath(authFilePath)) {
        MMS_LOGE("RemoveAuthFile: invalid auth file path");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    if (!FileUtils::IsExistPath(authFilePath)) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    if (!FileUtils::DeleteFile(authFilePath)) {
        MMS_LOGW("Failed to remove auth file for %{public}s", modelName.c_str());
        return static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED);
    }
    ClearAuthCache(MakeAuthKey(modelName, userId));
    MMS_LOGI("Auth file removed for %{public}s, userId=%{public}d", modelName.c_str(), userId);
    return static_cast<int32_t>(MMSError::E_OK);
}

void ModelAuthManager::RemoveAllAuthFiles(const std::string &modelName)
{
    if (modelName.find('/') != std::string::npos || modelName.find('\0') != std::string::npos) {
        MMS_LOGE("RemoveAllAuthFiles: invalid modelName");
        return;
    }
    std::error_code ec;
    auto dirIter = std::filesystem::directory_iterator(MMS_AUTH_PATH, ec);
    if (ec) {
        MMS_LOGW("RemoveAllAuthFiles: failed to read auth dir");
        return;
    }
    for (const auto &entry : dirIter) {
        if (!entry.is_directory()) {
            continue;
        }
        std::string authFilePath = entry.path().string() + "/" + modelName + ".auth";
        if (FileUtils::IsExistPath(authFilePath)) {
            FileUtils::DeleteFile(authFilePath);
            MMS_LOGI("RemoveAllAuthFiles: removed %{public}s for user dir %{public}s",
                modelName.c_str(), entry.path().filename().string().c_str());
        }
    }
    ClearAuthCacheForModel(modelName);
}

std::string ModelAuthManager::GetAuthFilePath(const std::string &modelName, int32_t userId)
{
    if (userId < 0) {
        MMS_LOGE("GetAuthFilePath: invalid userId=%{public}d", userId);
        return "";
    }
    if (modelName.find('/') != std::string::npos || modelName.find('\0') != std::string::npos) {
        MMS_LOGE("GetAuthFilePath: invalid modelName contains '/' or null");
        return "";
    }
    return MMS_AUTH_PATH + std::to_string(userId) + "/" + modelName + ".auth";
}

bool ModelAuthManager::EnsureAuthDir(int32_t userId)
{
    if (userId < 0) {
        MMS_LOGE("EnsureAuthDir: invalid userId=%{public}d", userId);
        return false;
    }
    std::string dir = MMS_AUTH_PATH + std::to_string(userId) + "/";
    if (!FileUtils::CreateDirectory(dir, CONFIG_FILE_PERMISSION)) {
        MMS_LOGE("EnsureAuthDir: create directory failed, dir=%{public}s", dir.c_str());
        return false;
    }
    return true;
}

bool ModelAuthManager::CreateAuthFile(const std::string &path, const mode_t mode)
{
    if (!IsValidAuthFilePath(path)) {
        MMS_LOGE("CreateAuthFile: invalid auth file path");
        return false;
    }
    std::string normalizedPath = FileUtils::WeaklyCanonical(path);
    std::ofstream fileStream(normalizedPath, std::ios::out | std::ios::trunc);
    MMS_CHECK_RETURN_LOGE(fileStream.is_open(), false, "Failed to open config file for writing");
    fileStream.close();

    MMS_CHECK_RETURN_LOGE(FileUtils::ChmodFileOrDir(normalizedPath.c_str(), CONFIG_FILE_PERMISSION), false,
        "Chmod auth file failed");
    return true;
}

bool ModelAuthManager::IsValidAuthFilePath(const std::string &path)
{
    std::string normalizedPath = FileUtils::WeaklyCanonical(path);
    return normalizedPath.compare(0, MMS_AUTH_PATH.size(), MMS_AUTH_PATH) == 0;
}

bool ModelAuthManager::HasPendingAuthRequest()
{
    std::lock_guard<std::mutex> lock(requestMutex_);
    return !pendingRequests_.empty();
}

void ModelAuthManager::UpdateAuthCache(const std::string &reqKey, bool authorized)
{
    std::lock_guard<std::mutex> lock(authCacheMutex_);
    authCache_[reqKey] = authorized;
}

void ModelAuthManager::ClearAuthCache(const std::string &reqKey)
{
    std::lock_guard<std::mutex> lock(authCacheMutex_);
    authCache_.erase(reqKey);
}

void ModelAuthManager::ClearAuthCacheForModel(const std::string &modelName)
{
    std::lock_guard<std::mutex> lock(authCacheMutex_);
    for (auto it = authCache_.begin(); it != authCache_.end();) {
        if (it->first.rfind(modelName + "/", 0) == 0) {
            it = authCache_.erase(it);
        } else {
            ++it;
        }
    }
}
}  // namespace ModelManagerService
}  // namespace OHOS
