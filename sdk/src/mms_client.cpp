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

#include "common_utils.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "mms_manager.h"
#include "mms_scheduled_timer.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
    constexpr uint64_t CHECK_UPDATE_INTERVAL = 12 * 60 * 60 * 1000; // 12 hour
    const static std::string AUTO_CHECK_UPDATE = "StartAutoCheckUpdate";
}

MMSClient::MMSClient()
{
    mmsModelCallback_ = sptr<MmsModelStatusCallback>::MakeSptr();
    CommonUtils::InitDataValue();
}

MMSClient::~MMSClient()
{
    // Stop the recurring auto-check timer before releasing the callback object, so a timer
    // callback cannot enter RunUpdateChecker during/after destruction and dereference null.
    MmsScheduledTimer::GetInstance().CancelTimer(AUTO_CHECK_UPDATE);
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
    MMS_LOGI("Start runUpdateChecker");
    std::unordered_set<std::string> models;
    sptr<MmsModelStatusCallback> statusCallback = nullptr;
    {
        // Only take a snapshot of the registered models and the callback object under the lock.
        // The blocking per-model IPC and the (potentially re-entrant) business callback must run
        // without holding mutex_, otherwise they could stall other SDK calls or self-deadlock.
        std::lock_guard<std::mutex> lock(mutex_);
        models = registeredModels_;
        statusCallback = mmsModelCallback_;
    }
    if (statusCallback == nullptr) {
        MMS_LOGE("RunUpdateChecker aborted: mmsModelCallback_ is null");
        return;
    }
    for (const auto& modelName : models) {
        ModelDownloadInfo info(modelName);
        bool isUpdateAvailable = false;
        int32_t ret = CheckUpdate(info, isUpdateAvailable);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGE("AutoCheckUpdate failed, modelName: %{public}s, ret=%{public}d", modelName.c_str(), ret);
            continue;
        }
        if (isUpdateAvailable) {
            MMS_LOGI("AutoCheckUpdate modelName: %{public}s need update", modelName.c_str());
            statusCallback->OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info);
        }
    }
    auto callback = []() {
        MMSClient::GetInstance().RunUpdateChecker();
    };
    int32_t ret = MmsScheduledTimer::GetInstance().StartTimer(AUTO_CHECK_UPDATE, CHECK_UPDATE_INTERVAL, callback);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Restart timer failed, ret=%{public}d", ret);
    }
    MMS_LOGI("End runUpdateChecker");
}

void MMSClient::StartAutoCheckUpdate(const std::string &modelName)
{
    auto callback = []() {
        MMSClient::GetInstance().RunUpdateChecker();
    };
    int32_t ret = MmsScheduledTimer::GetInstance().StartTimer(AUTO_CHECK_UPDATE, CHECK_UPDATE_INTERVAL, callback);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Start auto check task failed");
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

    // Acquire the proxy and complete the remote registration before touching local state, so a
    // failed IPC does not leave a callback/timer on the client that the service knows nothing about.
    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    sptr<MmsModelStatusCallback> localCallback = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (mmsModelCallback_ == nullptr) {
            MMS_LOGE("RegisterStatusCallback failed: mmsModelCallback_ is null");
            return static_cast<int32_t>(MMSError::E_NULL_POINTER);
        }
        localCallback = mmsModelCallback_;
    }

    int32_t ret = proxy->RegisterStatusCallback(info, localCallback);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("RegisterStatusCallback failed, ret=%{public}d", ret);
        return ret;
    }

    // Remote registration succeeded; now it is safe to persist local state.
    std::lock_guard<std::mutex> lock(mutex_);
    localCallback->RegisterCallback(info.GetName(), statusCallback);
    bool needStartTimer = registeredModels_.empty();
    registeredModels_.insert(info.GetName());
    if (needStartTimer) {
        StartAutoCheckUpdate(info.GetName());
    }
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
    // No registered models left, stop the auto-check timer to avoid useless wakeups.
    if (registeredModels_.empty()) {
        MmsScheduledTimer::GetInstance().CancelTimer(AUTO_CHECK_UPDATE);
        MMS_LOGI("No registered models, auto-check timer stopped");
    }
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

int32_t MMSClient::Download(const ModelDownloadInfo &info)
{
    if (info.GetName().empty()) {
        MMS_LOGE("Download failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }

    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    int32_t ret = RegisterSdkCallback(info, proxy);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Register sdk callback failed");

    ret = proxy->Download(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "Download failed, ret=%{public}d", ret);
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
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Register sdk callback failed");

    ret = proxy->DownloadByCaller(info, callerPid, callerTokenId);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "DownloadByCaller failed, ret=%{public}d", ret);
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
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Register sdk callback failed");

    ret = proxy->Cancel(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "Cancel failed, ret=%{public}d", ret);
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
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Register sdk callback failed");

    ret = proxy->Pause(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "Pause failed, ret=%{public}d", ret);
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

    int32_t ret = proxy->DownloadByAuth(info, static_cast<int32_t>(authResult));
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "DownloadByAuth failed, ret=%{public}d", ret);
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
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Register sdk callback failed");

    ret = proxy->Resume(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "Resume failed, ret=%{public}d", ret);
    MMSManager::GetInstance().SetModelIsTriggerDownload(info, true);
    return static_cast<int32_t>(MMSError::E_OK);
}

}  // namespace ModelManagerService
}  // namespace OHOS