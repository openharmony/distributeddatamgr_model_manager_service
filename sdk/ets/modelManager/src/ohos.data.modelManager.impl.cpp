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

#include "ohos.data.modelManager.impl.h"

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "accesstoken_kit.h"
#include "common.h"
#include "mms_client.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "ipc_skeleton.h"
#include "model_status_dispatcher.h"
#include "modelmanager_ani_status_callback.h"
#include "modelmanager_public_error.h"
#include "tokenid_kit.h"

namespace OHOS {
namespace ModelManagerService {
namespace ModelManagerAni {
using OHOS::Security::AccessToken::AccessTokenKit;
using OHOS::Security::AccessToken::TokenIdKit;
namespace mm = ohos::data::modelManager;

namespace {
namespace NapiErr = OHOS::ModelManagerService::ModelManagerNapi;

// Field length limits (bytes), aligned with the dynamic (NAPI) side.
constexpr size_t MAX_MODEL_NAME_LENGTH = 256;
constexpr size_t MAX_MODEL_VERSION_LENGTH = 64;
constexpr size_t MAX_MODEL_PATH_LENGTH = 1024;
constexpr size_t MAX_EXT_PARAM_LENGTH = 4096;

std::mutex g_subscriptionsMutex;
std::map<std::string, std::vector<sptr<AniModelStatusCallback>>> g_subscriptions;

// Track-level bridge registered with the process-wide dispatcher. It is a singleton so that
// the dispatcher keeps exactly one ANI listener per model, and it fans the event out to every
// ANI subscription of that model.
class AniStatusBridge final : public ModelStatusCallbackStub {
public:
    int32_t OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        std::vector<sptr<AniModelStatusCallback>> callbacks;
        {
            std::lock_guard<std::mutex> lock(g_subscriptionsMutex);
            auto it = g_subscriptions.find(info.GetName());
            if (it == g_subscriptions.end() || it->second.empty()) {
                MMS_LOGW("Model: %{public}s has no ANI subscription", info.GetName().c_str());
                return static_cast<int32_t>(MMSError::E_OK);
            }
            callbacks = it->second;  // Copy and release the lock before dispatching.
        }
        for (const auto &callback : callbacks) {
            if (callback != nullptr) {
                callback->OnModelStatusChanged(error, info);
            }
        }
        return static_cast<int32_t>(MMSError::E_OK);
    }
};

sptr<AniStatusBridge> GetAniStatusBridge()
{
    static sptr<AniStatusBridge> bridge = sptr<AniStatusBridge>::MakeSptr();
    return bridge;
}

bool IsSystemApp()
{
    uint64_t tokenId = IPCSkeleton::GetSelfTokenID();
    return TokenIdKit::IsSystemAppByFullTokenID(tokenId);
}

// Caller permission pre-check (the service re-verifies on the SA side).
bool CheckPermission(const std::string &permission)
{
    auto tokenId = IPCSkeleton::GetSelfTokenID();
    return AccessTokenKit::VerifyAccessToken(tokenId, permission) ==
        OHOS::Security::AccessToken::PermissionState::PERMISSION_GRANTED;
}

// Record the error hilog and set the business error for the ANI caller
// (rejects the promise / throws for the JS caller, same as the NAPI side).
void SetBusinessError(int32_t publicCode, int32_t mmsErrorCode, const std::string &detail)
{
    std::string message = NapiErr::BuildErrorMessage(publicCode);
    if (!detail.empty()) {
        message += ", " + detail;
    }
    MMS_LOGE("errorCode=%{public}d, errorMessage=%{public}s, internalError=%{public}d",
        publicCode, message.c_str(), mmsErrorCode);
    taihe::set_business_error(publicCode, message.c_str());
}

// Common entry check: device type must be a supported form factor.
// Sets 801 and returns false when the device is unsupported.
bool CheckDeviceSupported()
{
    if (NapiErr::IsSupportedDeviceType()) {
        return true;
    }
    SetBusinessError(NapiErr::ERR_DEVICE_UNSUPPORTED, static_cast<int32_t>(MMSError::E_FAULT),
        "device not support");
    return false;
}

// Common entry checks: device type + system app + permission.
// Sets 801/202/201 and returns false on failure.
bool CheckEntryConditions(const std::string &permission)
{
    if (!CheckDeviceSupported()) {
        return false;
    }
    if (!IsSystemApp()) {
        SetBusinessError(NapiErr::ERR_NOT_SYSTEM_APP, static_cast<int32_t>(MMSError::E_NO_PERMISSION),
            "check failed: not a system app");
        return false;
    }
    if (!CheckPermission(permission)) {
        SetBusinessError(NapiErr::ERR_NO_PERMISSION, static_cast<int32_t>(MMSError::E_NO_PERMISSION),
            "check failed: missing permission " + permission);
        return false;
    }
    return true;
}

// Validate the model name (1-256 bytes). Sets 401 and returns false on failure.
bool IsValidModelName(const std::string &modelName)
{
    if (modelName.empty() || modelName.size() > MAX_MODEL_NAME_LENGTH) {
        SetBusinessError(NapiErr::ERR_INVALID_PARAM, static_cast<int32_t>(MMSError::E_INVALID_PARAM),
            "check failed: modelName must be a non-empty string of at most 256 bytes");
        return false;
    }
    return true;
}

std::string GetOptionalString(const taihe::optional<taihe::string> &value, size_t maxLength,
    const char *field, bool &valid)
{
    if (value.has_value()) {
        std::string str(value.value().c_str());
        if (str.size() > maxLength) {
            SetBusinessError(NapiErr::ERR_INVALID_PARAM, static_cast<int32_t>(MMSError::E_INVALID_PARAM),
                std::string("check failed: ") + field + " exceeds the length limit");
            valid = false;
            return "";
        }
        return str;
    }
    return "";
}

// Convert the ANI ModelInfo to ModelDownloadInfo. Returns false after setting 401.
bool ConvertModelInfo(const mm::ModelInfo &modelInfo, ModelDownloadInfo &info)
{
    if (!IsValidModelName(std::string(modelInfo.modelName.c_str()))) {
        return false;
    }
    info.SetName(std::string(modelInfo.modelName.c_str()));
    bool valid = true;
    info.SetVersion(GetOptionalString(modelInfo.modelVersion, MAX_MODEL_VERSION_LENGTH, "modelVersion",
        valid));
    if (!valid) {
        return false;
    }
    info.SetPath(GetOptionalString(modelInfo.modelPath, MAX_MODEL_PATH_LENGTH, "modelPath", valid));
    if (!valid) {
        return false;
    }
    if (modelInfo.modelSize.has_value()) {
        info.SetModelSize(static_cast<uint64_t>(modelInfo.modelSize.value()));
    }
    info.SetModelId(GetOptionalString(modelInfo.modelId, MAX_MODEL_NAME_LENGTH, "modelId", valid));
    if (!valid) {
        return false;
    }
    info.SetExtParam(GetOptionalString(modelInfo.extParam, MAX_EXT_PARAM_LENGTH, "extParam", valid));
    return valid;
}

// Record the client call result: sets the mapped public error and returns true when it failed.
bool ReportClientError(int32_t ret, const std::string &detail)
{
    if (ret == static_cast<int32_t>(MMSError::E_OK)) {
        return false;
    }
    SetBusinessError(NapiErr::MapMmsErrorToPublic(ret), ret, detail);
    return true;
}

// Build the base ModelInfo aggregate shared by ModelStatusInfo and the entry params.
mm::ModelInfo MakeModelInfo(const ModelDownloadInfo &info)
{
    return mm::ModelInfo{
        taihe::string(info.GetName().c_str()),
        taihe::optional<taihe::string>(std::in_place, info.GetVersion().c_str()),
        taihe::optional<taihe::string>(std::in_place, info.GetPath().c_str()),
        taihe::optional<int64_t>(std::in_place, static_cast<int64_t>(info.GetModelSize())),
        taihe::optional<taihe::string>(std::in_place, info.GetModelId().c_str()),
        taihe::optional<taihe::string>(std::in_place, info.GetExtParam().c_str()),
    };
}

// Placeholder result for the failure paths of GetInstallModelInfoSync (ModelStatus
// has no default constructor, so an empty aggregate cannot be returned directly).
// Empty result array for GetModelListSync failure paths. taihe::array has no default
// or from-rvalue-vector constructor (and array(size) default-constructs elements, which
// ModelStatusInfo does not support), so copy from a non-const empty lvalue vector.
taihe::array<mm::ModelStatusInfo> MakeEmptyModelStatusInfoArray()
{
    std::vector<mm::ModelStatusInfo> empty;
    return taihe::array<mm::ModelStatusInfo>(empty);
}

mm::ModelStatusInfo MakeEmptyStatusInfo()
{
    mm::ModelInfo empty{
        taihe::string(""),
        taihe::optional<taihe::string>(),
        taihe::optional<taihe::string>(),
        taihe::optional<int64_t>(),
        taihe::optional<taihe::string>(),
        taihe::optional<taihe::string>(),
    };
    return mm::ModelStatusInfo{std::move(empty), mm::ModelStatus(mm::ModelStatus::key_t::UNKNOWN), 0, false,
        taihe::optional<int32_t>()};
}

mm::ModelStatusInfo ConvertModelStatusInfo(const ModelDownloadInfo &info)
{
    // Keep the field mapping aligned with ConvertModelStatusInfo2Js of the dynamic (NAPI) side.
    return mm::ModelStatusInfo{MakeModelInfo(info),
        mm::ModelStatus(static_cast<mm::ModelStatus::key_t>(static_cast<int32_t>(info.GetStatus()))),
        static_cast<int32_t>(info.GetProgress()), info.IsEnable(), taihe::optional<int32_t>()};
}

// Remove subscriptions of one model that match the callback (all when callback is null);
// append the model to modelsToUnregister when the last subscription of the model is removed,
// so the caller can unregister the bridge outside g_subscriptionsMutex (synchronous IPC).
// Must be called with g_subscriptionsMutex held.
void RemoveMatchingLocked(const std::string &model, const taihe::callback_view<void(mm::ModelStatusInfo
    const &)> *callback, std::vector<std::string> &modelsToUnregister)
{
    auto it = g_subscriptions.find(model);
    if (it == g_subscriptions.end()) {
        return;
    }
    auto &callbacks = it->second;
    for (auto cbIt = callbacks.begin(); cbIt != callbacks.end();) {
        if (callback != nullptr && !(*cbIt)->Matches(*callback)) {
            ++cbIt;
            continue;
        }
        cbIt = callbacks.erase(cbIt);
    }
    if (callbacks.empty()) {
        g_subscriptions.erase(it);
        modelsToUnregister.push_back(model);
    }
}

// Unregister the track bridge from the process-wide dispatcher. Must be called WITHOUT
// g_subscriptionsMutex held (the dispatcher may perform synchronous IPC).
int32_t UnregisterBridge(const std::string &model)
{
    return ModelStatusDispatcher::GetInstance()->Unsubscribe(model, GetAniStatusBridge());
}

// Unregisters every model of the list and returns the first failure, if any.
int32_t UnregisterAllBridges(const std::vector<std::string> &models)
{
    int32_t result = static_cast<int32_t>(MMSError::E_OK);
    for (const auto &model : models) {
        int32_t ret = UnregisterBridge(model);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGE("Unregister status callback failed, modelName=%{public}s, ret=%{public}d",
                model.c_str(), ret);
            if (result == static_cast<int32_t>(MMSError::E_OK)) {
                result = ret;
            }
        }
    }
    return result;
}
} // namespace

bool CheckModelUpdateSync(mm::ModelInfo const &modelInfo)
{
    if (!CheckEntryConditions(PERMISSION_MMS_AUTH_MODEL)) {
        return false;
    }
    ModelDownloadInfo info;
    if (!ConvertModelInfo(modelInfo, info)) {
        return false;
    }
    bool isUpdateAvailable = false;
    if (ReportClientError(MMSClient::GetInstance().CheckUpdate(info, isUpdateAvailable),
        "async op failed, model=" + info.GetName())) {
        return false;
    }
    return isUpdateAvailable;
}

mm::ModelStatusInfo GetInstallModelInfoSync(taihe::string_view modelName)
{
    if (!CheckEntryConditions(PERMISSION_MMS_AUTH_MODEL)) {
        return MakeEmptyStatusInfo();
    }
    std::string name(modelName.c_str());
    if (!IsValidModelName(name)) {
        return MakeEmptyStatusInfo();
    }
    ModelDownloadInfo info;
    if (ReportClientError(MMSClient::GetInstance().GetInstallInfo(name, info),
        "async op failed, model=" + name)) {
        return MakeEmptyStatusInfo();
    }
    return ConvertModelStatusInfo(info);
}

taihe::array<mm::ModelStatusInfo> GetModelListSync()
{
    if (!CheckEntryConditions(PERMISSION_MMS_AUTH_MODEL)) {
        return MakeEmptyModelStatusInfoArray();
    }
    std::vector<ModelDownloadInfo> infos;
    if (ReportClientError(MMSClient::GetInstance().GetModelList(infos), "getModelList failed")) {
        return MakeEmptyModelStatusInfoArray();
    }
    std::vector<mm::ModelStatusInfo> result;
    result.reserve(infos.size());
    for (const auto &info : infos) {
        result.push_back(ConvertModelStatusInfo(info));
    }
    return taihe::array<mm::ModelStatusInfo>(result);
}

void CleanModelSync(mm::ModelInfo const &modelInfo)
{
    if (!CheckEntryConditions(PERMISSION_MMS_DELETE_MODEL_FILE)) {
        return;
    }
    ModelDownloadInfo info;
    if (!ConvertModelInfo(modelInfo, info)) {
        return;
    }
    ReportClientError(MMSClient::GetInstance().CleanModel(info), "cleanModel failed, model=" + info.GetName());
}

void DownloadModelSync(mm::ModelInfo const &modelInfo)
{
    if (!CheckEntryConditions(PERMISSION_MMS_AUTH_MODEL)) {
        return;
    }
    ModelDownloadInfo info;
    if (!ConvertModelInfo(modelInfo, info)) {
        return;
    }
    ReportClientError(MMSClient::GetInstance().Download(info), "async op failed, model=" + info.GetName());
}

void DownloadWithAuthorizationSync(mm::ModelInfo const &modelInfo, mm::DownloadAuthResult authResult)
{
    if (!CheckEntryConditions(PERMISSION_MMS_AUTH_MODEL)) {
        return;
    }
    ModelDownloadInfo info;
    if (!ConvertModelInfo(modelInfo, info)) {
        return;
    }
    ReportClientError(MMSClient::GetInstance().DownloadByAuth(info,
        static_cast<DownloadAuthResult>(static_cast<int32_t>(authResult))),
        "async op failed, model=" + info.GetName());
}

void PauseDownloadSync(mm::ModelInfo const &modelInfo)
{
    if (!CheckEntryConditions(PERMISSION_MMS_AUTH_MODEL)) {
        return;
    }
    ModelDownloadInfo info;
    if (!ConvertModelInfo(modelInfo, info)) {
        return;
    }
    ReportClientError(MMSClient::GetInstance().Pause(info), "async op failed, model=" + info.GetName());
}

void ResumeDownloadSync(mm::ModelInfo const &modelInfo)
{
    if (!CheckEntryConditions(PERMISSION_MMS_AUTH_MODEL)) {
        return;
    }
    ModelDownloadInfo info;
    if (!ConvertModelInfo(modelInfo, info)) {
        return;
    }
    ReportClientError(MMSClient::GetInstance().Resume(info), "async op failed, model=" + info.GetName());
}

void CancelDownloadSync(mm::ModelInfo const &modelInfo)
{
    if (!CheckEntryConditions(PERMISSION_MMS_AUTH_MODEL)) {
        return;
    }
    ModelDownloadInfo info;
    if (!ConvertModelInfo(modelInfo, info)) {
        return;
    }
    ReportClientError(MMSClient::GetInstance().Cancel(info), "async op failed, model=" + info.GetName());
}

// reportModelUsage(modelName: string): Promise<void>
void ReportModelUsageSync(taihe::string_view modelName)
{
    if (!CheckEntryConditions(PERMISSION_MMS_AUTH_MODEL)) {
        return;
    }
    std::string name(modelName.c_str());
    if (!IsValidModelName(name)) {
        return;
    }
    ReportClientError(MMSClient::GetInstance().ReportModelUsage(name), "async op failed, model=" + name);
}

void OnModelStatusChange(taihe::string_view modelName,
    taihe::callback_view<void(mm::ModelStatusInfo const &)> callback)
{
    if (!CheckEntryConditions(PERMISSION_MMS_AUTH_MODEL)) {
        return;
    }
    std::string name(modelName.c_str());
    if (!IsValidModelName(name)) {
        return;
    }
    {
        // Idempotent registration: the same callback subscribed twice for one model must not
        // receive duplicate events.
        std::lock_guard<std::mutex> lock(g_subscriptionsMutex);
        auto it = g_subscriptions.find(name);
        if (it != g_subscriptions.end()) {
            for (const auto &existing : it->second) {
                if (existing != nullptr && existing->Matches(callback)) {
                    MMS_LOGI("Subscribe ignored: duplicate callback, modelName=%{public}s", name.c_str());
                    return;
                }
            }
        }
    }
    auto registered = std::make_shared<taihe::callback<void(mm::ModelStatusInfo const &)>>(callback);
    // sptr owns the callback: if registration fails, the failure path simply returns and the
    // sptr destructor releases the object (no manual delete / leak).
    sptr<AniModelStatusCallback> statusCallback = new (std::nothrow) AniModelStatusCallback(registered);
    if (statusCallback == nullptr) {
        SetBusinessError(NapiErr::MakeMmsPublicCode(1001), static_cast<int32_t>(MMSError::E_MALLOC_FAILED),
            "subscribe failed, model=" + name);
        return;
    }
    int32_t ret = ModelStatusDispatcher::GetInstance()->Subscribe(name, GetAniStatusBridge());
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Register status callback failed, modelName=%{public}s, ret=%{public}d", name.c_str(), ret);
        SetBusinessError(NapiErr::MapMmsErrorToPublic(ret), ret, "subscribe failed, model=" + name);
        return;
    }
    {
        std::lock_guard<std::mutex> lock(g_subscriptionsMutex);
        g_subscriptions[name].push_back(statusCallback);
    }
    MMS_LOGI("Subscribe success, modelName=%{public}s", name.c_str());
}

void OffModelStatusChange(taihe::optional_view<taihe::string> modelName,
    taihe::optional_view<taihe::callback<void(mm::ModelStatusInfo const &)>> callback)
{
    if (!CheckEntryConditions(PERMISSION_MMS_AUTH_MODEL)) {
        return;
    }
    std::vector<std::string> modelsToUnregister;
    // Empty when every subscription is removed; otherwise the model being unsubscribed.
    std::string name;
    bool hadSubscription = false;
    {
        std::lock_guard<std::mutex> lock(g_subscriptionsMutex);
        if (!modelName.has_value()) {
            // Off all: remove every model subscription.
            std::vector<std::string> models;
            for (auto &item : g_subscriptions) {
                models.push_back(item.first);
            }
            for (const auto &model : models) {
                RemoveMatchingLocked(model, nullptr, modelsToUnregister);
            }
        } else {
            name.assign(modelName.value().c_str());
            if (!IsValidModelName(name)) {
                return;
            }
            hadSubscription = g_subscriptions.count(name) > 0;
            if (callback.has_value()) {
                auto view = callback.value();
                RemoveMatchingLocked(name, &view, modelsToUnregister);
            } else {
                RemoveMatchingLocked(name, nullptr, modelsToUnregister);
            }
        }
    }
    // Unregister outside the mutex: this is a synchronous cross-process call and must not
    // block Dispatch or other off calls waiting on the lock.
    int32_t result = UnregisterAllBridges(modelsToUnregister);
    if (result != static_cast<int32_t>(MMSError::E_OK)) {
        SetBusinessError(NapiErr::MapMmsErrorToPublic(result), result, "unsubscribe failed");
        return;
    }
    // This process never subscribed to the model. For a registered model that is a harmless
    // no-op, but an unregistered model must be reported instead of a hollow success; only
    // the service knows which models are registered.
    if (!name.empty() && !hadSubscription) {
        ModelDownloadInfo info;
        int32_t ret = MMSClient::GetInstance().GetInstallInfo(name, info);
        ReportClientError(ret == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL) ?
            static_cast<int32_t>(MMSError::E_OK) : ret, "unsubscribe failed, model=" + name);
    }
}
} // namespace ModelManagerAni
} // namespace ModelManagerService
} // namespace OHOS

// Since these macros are auto-generated, lint will cause false positive.
// NOLINTBEGIN
TH_EXPORT_CPP_API_CheckModelUpdateSync(OHOS::ModelManagerService::ModelManagerAni::CheckModelUpdateSync);
TH_EXPORT_CPP_API_GetInstallModelInfoSync(
    OHOS::ModelManagerService::ModelManagerAni::GetInstallModelInfoSync);
TH_EXPORT_CPP_API_GetModelListSync(OHOS::ModelManagerService::ModelManagerAni::GetModelListSync);
TH_EXPORT_CPP_API_CleanModelSync(OHOS::ModelManagerService::ModelManagerAni::CleanModelSync);
TH_EXPORT_CPP_API_DownloadModelSync(OHOS::ModelManagerService::ModelManagerAni::DownloadModelSync);
TH_EXPORT_CPP_API_DownloadWithAuthorizationSync(
    OHOS::ModelManagerService::ModelManagerAni::DownloadWithAuthorizationSync);
TH_EXPORT_CPP_API_PauseDownloadSync(OHOS::ModelManagerService::ModelManagerAni::PauseDownloadSync);
TH_EXPORT_CPP_API_ResumeDownloadSync(OHOS::ModelManagerService::ModelManagerAni::ResumeDownloadSync);
TH_EXPORT_CPP_API_CancelDownloadSync(OHOS::ModelManagerService::ModelManagerAni::CancelDownloadSync);
TH_EXPORT_CPP_API_ReportModelUsageSync(
    OHOS::ModelManagerService::ModelManagerAni::ReportModelUsageSync);
TH_EXPORT_CPP_API_OnModelStatusChange(OHOS::ModelManagerService::ModelManagerAni::OnModelStatusChange);
TH_EXPORT_CPP_API_OffModelStatusChange(OHOS::ModelManagerService::ModelManagerAni::OffModelStatusChange);
// NOLINTEND
