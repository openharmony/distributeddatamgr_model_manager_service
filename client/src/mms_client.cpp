/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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

#include "mms_client.h"

#include "mms_error_code.h"
#include "mms_logger.h"
#include "mms_manager.h"
#include "mms_scheduled_timer.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
    // The SDK checks the models with a registered status callback for updates
    // once every 12 hours and reports an available update to the business.
    constexpr uint64_t CHECK_UPDATE_INTERVAL = 12 * 60 * 60 * 1000;  // 12 hour
    const std::string AUTO_CHECK_UPDATE = "StartAutoCheckUpdate";
}

MMSClient::MMSClient()
{
    mmsModelCallback_ = sptr<MmsModelStatusCallback>::MakeSptr();
}

MMSClient::~MMSClient()
{
    std::lock_guard<std::mutex> lock(mutex_);
    mmsModelCallback_ = nullptr;
    MMS_LOGI("MMSClient Destroy.");
}

MMSClient &MMSClient::GetInstance()
{
    static MMSClient instance;
    return instance;
}

void MMSClient::RunUpdateChecker()
{
    // Only the snapshot is taken under mutex_. The update query, the
    // notification of the business callback and the timer restart all run
    // without it: the business may call any SDK interface (download, pause,
    // register or unregister a callback) from inside the callback on this
    // thread, and those interfaces take the same non-recursive mutex_. They
    // would deadlock, and every other SDK call would wait for the whole check
    // to finish.
    std::vector<std::string> models;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (registeredModels_.empty()) {
            // The last callback was unregistered while the timer fired: nothing
            // to check, and the timer must not be started again.
            isAutoCheckRunning_ = false;
            return;
        }
        models.assign(registeredModels_.begin(), registeredModels_.end());
    }
    MMS_LOGI("Start runUpdateChecker, model count: %{public}zu", models.size());
    for (const auto &modelName : models) {
        ModelDownloadInfo info(modelName);
        bool isUpdateAvailable = false;
        int32_t ret = CheckUpdate(info, isUpdateAvailable);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGE("AutoCheckUpdate failed, modelName: %{public}s, ret=%{public}d", modelName.c_str(), ret);
            continue;
        }
        if (isUpdateAvailable) {
            MMS_LOGI("AutoCheckUpdate modelName: %{public}s need update", modelName.c_str());
            NotifyUpdateAvailable(info);
        }
    }
    int32_t ret = StartAutoCheckTimer();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // The last callback may have been unregistered while the check ran:
        // the timer started above is stopped again so that it does not wake up
        // for nothing.
        if (registeredModels_.empty() && ret == static_cast<int32_t>(MMSError::E_OK)) {
            MmsScheduledTimer::GetInstance().CancelTimer(AUTO_CHECK_UPDATE);
        }
        isAutoCheckRunning_ = ret == static_cast<int32_t>(MMSError::E_OK) && !registeredModels_.empty();
        // A failed timer start is retried by the next RegisterStatusCallback.
    }
    MMS_LOGI("End runUpdateChecker");
}

void MMSClient::NotifyUpdateAvailable(const ModelDownloadInfo &info)
{
    sptr<MmsModelStatusCallback> callback = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        callback = mmsModelCallback_;
    }
    // An unregistered model is skipped by the callback itself; a null
    // callback means the SDK instance is being destroyed.
    if (callback == nullptr) {
        MMS_LOGW("NotifyUpdateAvailable skipped: no status callback holder");
        return;
    }
    callback->OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info);
}

int32_t MMSClient::StartAutoCheckTimer()
{
    auto callback = []() {
        MMSClient::GetInstance().RunUpdateChecker();
    };
    int32_t ret = MmsScheduledTimer::GetInstance().StartTimer(AUTO_CHECK_UPDATE, CHECK_UPDATE_INTERVAL, callback);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Start auto check timer failed, ret=%{public}d", ret);
    }
    return ret;
}

// Called with mutex_ held (RegisterStatusCallback holds it for the whole
// registration), so it must not lock mutex_ again.
void MMSClient::StartAutoCheckUpdate(const std::string &modelName)
{
    registeredModels_.insert(modelName);
    if (isAutoCheckRunning_) {
        return;
    }
    int32_t ret = StartAutoCheckTimer();
    if (ret == static_cast<int32_t>(MMSError::E_OK)) {
        isAutoCheckRunning_ = true;
    }
}

int32_t MMSClient::CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable)
{
    if (modelInfo.GetName().empty()) {
        MMS_LOGE("CheckUpdate failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));
    isUpdateAvailable = false;
    int32_t ret = proxy->CheckUpdate(modelInfo, isUpdateAvailable);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("CheckUpdate failed, ret=%{public}d", ret);
        return ret;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSClient::RegisterSdkCallback(const ModelDownloadInfo &info, sptr<IModelManagerService> proxy)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (mmsModelCallback_ == nullptr) {
        MMS_LOGE("RegisterStatusCallback failed: mmsModelCallback_ is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    return proxy->RegisterStatusCallback(info, mmsModelCallback_);
}

int32_t MMSClient::RegisterStatusCallback(const ModelDownloadInfo &info,
    const sptr<IModelStatusCallback> &statusCallback)
{
    if (info.GetName().empty()) {
        MMS_LOGE("RegisterStatusCallback failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    if (statusCallback == nullptr) {
        MMS_LOGE("RegisterStatusCallback failed: statusCallback is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (mmsModelCallback_ == nullptr) {
        MMS_LOGE("RegisterStatusCallback failed: mmsModelCallback_ is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    mmsModelCallback_->RegisterCallback(info.GetName(), statusCallback);
    StartAutoCheckUpdate(info.GetName());

    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    int32_t ret = proxy->RegisterStatusCallback(info, mmsModelCallback_);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "RegisterStatusCallback failed, ret=%{public}d", ret);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSClient::UnregisterStatusCallback(const ModelDownloadInfo &info)
{
    if (info.GetName().empty()) {
        MMS_LOGE("UnregisterStatusCallback failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (mmsModelCallback_ == nullptr) {
        MMS_LOGE("UnregisterStatusCallback failed: mmsModelCallback_ is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    mmsModelCallback_->UnregisterCallback(info.GetName());
    registeredModels_.erase(info.GetName());
    // No registered model left, stop the auto-check timer to avoid useless wakeups.
    if (registeredModels_.empty() && isAutoCheckRunning_) {
        int32_t ret = MmsScheduledTimer::GetInstance().CancelTimer(AUTO_CHECK_UPDATE);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            // The timer has already fired: RunUpdateChecker finds no model and
            // does not start it again.
            MMS_LOGW("Stop auto check timer failed, ret=%{public}d", ret);
        }
        isAutoCheckRunning_ = false;
        MMS_LOGI("No registered models, auto-check timer stopped");
    }

    // Notify the server to remove the callback it still holds so it stops pushing
    // status. A null proxy means the SA is unreachable; local cleanup has already
    // been done, so treat this as success to keep unregister idempotent.
    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    if (proxy == nullptr) {
        MMS_LOGW("UnregisterStatusCallback: proxy is null, skip IPC");
        MMS_LOGI("UnregisterStatusCallback success, model=%{public}s", info.GetName().c_str());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    int32_t ret = proxy->UnregisterStatusCallback(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "UnregisterStatusCallback failed, ret=%{public}d", ret);
    MMS_LOGI("UnregisterStatusCallback success, model=%{public}s", info.GetName().c_str());
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSClient::GetInstallInfo(const std::string &modelName, ModelDownloadInfo &info)
{
    if (modelName.empty()) {
        MMS_LOGE("GetInstallInfo failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }

    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    int32_t ret = proxy->GetInstallInfo(modelName, info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "GetInstallInfo failed, ret=%{public}d", ret);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSClient::GetModelList(std::vector<ModelDownloadInfo> &infos)
{
    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    infos.clear();
    int32_t ret = proxy->GetModelList(infos);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "GetModelList failed, ret=%{public}d", ret);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSClient::CleanModel(const ModelDownloadInfo &info)
{
    if (info.GetName().empty()) {
        MMS_LOGE("CleanModel failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    if (info.GetName().size() > MAX_MODEL_NAME_LENGTH) {
        MMS_LOGE("CleanModel failed: modelName is too long");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }

    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    int32_t ret = proxy->CleanModel(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "CleanModel failed, ret=%{public}d", ret);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSClient::Download(const ModelDownloadInfo &info)
{
    if (info.GetName().empty()) {
        MMS_LOGE("Download failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }

    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    int32_t ret = RegisterSdkCallback(info, proxy);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Register client callback failed");

    ret = proxy->Download(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "Download failed, ret=%{public}d", ret);
    MMSManager::GetInstance().SetModelIsAuthDownload(info, false);
    MMSManager::GetInstance().SetModelIsTriggerDownload(info, true);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSClient::DownloadByCaller(const ModelDownloadInfo &info, int32_t callerPid, uint32_t callerTokenId)
{
    if (info.GetName().empty()) {
        MMS_LOGE("DownloadByCaller failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }

    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    int32_t ret = RegisterSdkCallback(info, proxy);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Register client callback failed");

    ret = proxy->DownloadByCaller(info, callerPid, callerTokenId);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "DownloadByCaller failed, ret=%{public}d", ret);
    MMSManager::GetInstance().SetModelIsAuthDownload(info, false);
    MMSManager::GetInstance().SetModelIsTriggerDownload(info, true);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSClient::Cancel(const ModelDownloadInfo &info)
{
    if (info.GetName().empty()) {
        MMS_LOGE("Cancel failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));
    int32_t ret = RegisterSdkCallback(info, proxy);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Register client callback failed");

    ret = proxy->Cancel(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "Cancel failed, ret=%{public}d", ret);
    // A cancelled download is never resumed by the SDK.
    MMSManager::GetInstance().SetModelIsStoppedByBusiness(info, true);
    MMSManager::GetInstance().SetModelIsTriggerDownload(info, false);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSClient::Pause(const ModelDownloadInfo &info)
{
    if (info.GetName().empty()) {
        MMS_LOGE("Pause failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));
    int32_t ret = RegisterSdkCallback(info, proxy);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Register client callback failed");

    ret = proxy->Pause(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "Pause failed, ret=%{public}d", ret);
    // A download paused by the business is never resumed by the SDK, not even
    // when a download status notification that arrives later raises the
    // recover flag again.
    MMSManager::GetInstance().SetModelIsStoppedByBusiness(info, true);
    MMSManager::GetInstance().SetModelIsTriggerDownload(info, false);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSClient::DownloadByAuth(const ModelDownloadInfo &info, DownloadAuthResult authResult)
{
    if (info.GetName().empty()) {
        MMS_LOGE("DownloadByAuth failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    int32_t ret = RegisterSdkCallback(info, proxy);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Register client callback failed");

    ret = proxy->DownloadByAuth(info, static_cast<int32_t>(authResult));
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "DownloadByAuth failed, ret=%{public}d", ret);
    if (authResult == DownloadAuthResult::AUTHORIZED || authResult == DownloadAuthResult::AUTHORIZED_WLAN) {
        // A download was started on the consent the business reported. The
        // auth result is cached so that the SDK resume re-sends it through
        // DownloadByAuth: the consent lives in the service memory only and is
        // gone after a service restart, and the download network must keep
        // following the consent rather than the model config.
        MMSManager::GetInstance().SetModelIsAuthDownload(info, true, authResult);
        MMSManager::GetInstance().SetModelIsTriggerDownload(info, true);
    } else {
        // A denial withdraws the consent the business reported earlier, so the
        // cached auth result is dropped: the SDK resume must not re-send it and
        // grant again a consent the user has just refused. The service does not
        // stop a download that is still running, and its later DOWNLOADING
        // notifications would raise the recover flag again, so the model is
        // also marked as stopped by the business, like after Pause or Cancel.
        // The order matters: clearing the auth mark also clears the stopped
        // mark.
        MMSManager::GetInstance().SetModelIsAuthDownload(info, false);
        MMSManager::GetInstance().SetModelIsStoppedByBusiness(info, true);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSClient::ReportModelUsage(const std::string &modelName)
{
    if (modelName.empty() || modelName.length() > MAX_MODEL_NAME_LENGTH) {
        MMS_LOGE("ReportModelUsage failed: invalid modelName");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    int32_t ret = proxy->ReportModelUsage(modelName);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "ReportModelUsage failed, ret=%{public}d", ret);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSClient::Resume(const ModelDownloadInfo &info)
{
    if (info.GetName().empty()) {
        MMS_LOGE("Resume failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    int32_t ret = static_cast<int32_t>(MMSError::E_OK);

    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));
    ret = RegisterSdkCallback(info, proxy);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Register client callback failed");

    ret = proxy->Resume(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "Resume failed, ret=%{public}d", ret);
    MMSManager::GetInstance().SetModelIsAuthDownload(info, false);
    MMSManager::GetInstance().SetModelIsTriggerDownload(info, true);
    return static_cast<int32_t>(MMSError::E_OK);
}

}  // namespace ModelManagerService
}  // namespace OHOS
