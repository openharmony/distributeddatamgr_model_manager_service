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
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& modelName : registeredModels_) {
        ModelDownloadInfo info(modelName);
        if (CheckModelUpdate(info)) {
            MMS_LOGI("AutoCheckUpdate modelName: %{public}s need update", modelName.c_str());
            mmsModelCallback_->OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info);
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
    if (!registeredModels_.empty()) {
        registeredModels_.insert(modelName);
        return;
    }

    registeredModels_.insert(modelName);
    int32_t ret = MmsScheduledTimer::GetInstance().StartTimer(AUTO_CHECK_UPDATE, CHECK_UPDATE_INTERVAL, callback);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Start auto check task failed");
    }
}

int32_t MMSClient::CheckWlanState(const ModelDownloadInfo &info)
{
    if (info.GetNetworkType() != NetworkType::NETWORK_WIFI) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    return CommonUtils::CheckWlanState();
}

bool MMSClient::CheckModelUpdate(ModelDownloadInfo &modelInfo)
{
    if (modelInfo.GetName().empty()) {
        MMS_LOGE("CheckModelUpdate failed: modelName is empty");
        return false;
    }
    MMS_CHECK_RETURN_LOGE(CheckWlanState(modelInfo) == static_cast<int32_t>(MMSError::E_OK), false,
        "Network not available for model: %{public}s", modelInfo.GetName().c_str());
    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, false);
    bool isUpdateAvailable = false;
    int32_t ret = proxy->CheckModelUpdate(modelInfo, isUpdateAvailable);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("CheckModelUpdate failed, ret=%{public}d", ret);
        return false;
    }

    return isUpdateAvailable;
}

int32_t MMSClient::RegisterSdkCallback(const ModelDownloadInfo &info, sptr<IModelManagerService> proxy)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (mmsModelCallback_ == nullptr) {
        MMS_LOGE("RegisterModelUpdateCallback failed: mmsModelCallback_ is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    return proxy->RegisterModelUpdateCallback(info, mmsModelCallback_);
}

int32_t MMSClient::RegisterModelUpdateCallback(const ModelDownloadInfo &info,
    const sptr<IModelStatusCallback> &statusCallback)
{
    if (info.GetName().empty()) {
        MMS_LOGE("RegisterModelUpdateCallback failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    if (statusCallback == nullptr) {
        MMS_LOGE("RegisterModelUpdateCallback failed: statusCallback is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (mmsModelCallback_ == nullptr) {
        MMS_LOGE("RegisterModelUpdateCallback failed: mmsModelCallback_ is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    mmsModelCallback_->RegisterCallback(info.GetName(), statusCallback);
    StartAutoCheckUpdate(info.GetName());

    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    int32_t ret = proxy->RegisterModelUpdateCallback(info, mmsModelCallback_);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "RegisterModelUpdateCallback failed, ret=%{public}d", ret);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSClient::GetInstallModelInfo(const std::string &modelName, ModelDownloadInfo &info)
{
    if (modelName.empty()) {
        MMS_LOGE("GetInstallModelInfo failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }

    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    int32_t ret = proxy->GetInstallModelInfo(modelName, info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "GetInstallModelInfo failed, ret=%{public}d", ret);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSClient::DownloadModel(const ModelDownloadInfo &info)
{
    if (info.GetName().empty()) {
        MMS_LOGE("DownloadModel failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    int32_t ret = CheckWlanState(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "Network not available for model: %{public}s", info.GetName().c_str());

    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    ret = RegisterSdkCallback(info, proxy);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Register sdk callback failed");

    ret = proxy->DownloadModel(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "DownloadModel failed, ret=%{public}d", ret);
    MMSManager::GetInstance().SetModelIsTriggerDownload(info, true);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSClient::TriggerAuthDownload(const ModelDownloadInfo &info, int32_t callerPid, uint32_t callerTokenId)
{
    if (info.GetName().empty()) {
        MMS_LOGE("TriggerAuthDownload failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }

    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    int32_t ret = RegisterSdkCallback(info, proxy);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Register sdk callback failed");

    ret = proxy->TriggerAuthDownload(info, callerPid, callerTokenId);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "TriggerAuthDownload failed, ret=%{public}d", ret);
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

int32_t MMSClient::NotifyDownloadAuthResult(const ModelDownloadInfo &info, int32_t authResult)
{
    if (info.GetName().empty()) {
        MMS_LOGE("NotifyDownloadAuthResult failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    MMS_CHECK_NULL_RETURN(proxy, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    int32_t ret = proxy->NotifyDownloadAuthResult(info, authResult);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "NotifyDownloadAuthResult failed, ret=%{public}d", ret);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSClient::Resume(const ModelDownloadInfo &info)
{
    if (info.GetName().empty()) {
        MMS_LOGE("Resume failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    int32_t ret = CheckWlanState(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "Network not available for model: %{public}s", info.GetName().c_str());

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