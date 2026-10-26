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

#include "mms_manager.h"

#include "iservice_registry.h"

#include "mms_error_code.h"
#include "mms_load_callback.h"
#include "mms_logger.h"
#include "mms_client.h"
#include "samgr_utils.h"

namespace OHOS {
namespace ModelManagerService {
static constexpr uint32_t MMS_SA_ID = 66524;
static constexpr uint32_t LOADSA_TIMEOUT = 3;
static constexpr uint32_t MAX_RESUME_COUNT = 3;
static const std::string MMS_SDK_RESUME_TASK = "mms_sdk_resume";
static constexpr uint32_t RESUME_TIME = 10 * 1000;  // 10s
static constexpr uint32_t SHORT_TIME = 1;  // 1ms

MMSManager::MMSManager()
{
    if (mmsRecipient_ == nullptr) {
        mmsRecipient_ = sptr<MMSRecipient>::MakeSptr();
    }
    auto callback = [](MmsCommonEvent event) {
        MMSManager::GetInstance().CommEventCallback(event);
    };
    MmsCommonEventManager::GetInstance().Subscribe();
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_SCREEN_OFF, callback);
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_SCREEN_ON, callback);
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_WIFI_CONNECTED, callback);
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_WIFI_DISCONNECTED, callback);
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_USER_SWITCHED, callback);
    isScreenOn_.store(MmsCommonEventManager::GetInstance().IsScreenOn());
}

MMSManager::~MMSManager()
{
    isDestroying_.store(true);

    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    MmsCommonEventManager::GetInstance().UnSubscribe();
}

void MMSManager::CommEventCallback(const MmsCommonEvent &event)
{
    switch (event) {
        case MmsCommonEvent::EVENT_SCREEN_OFF:
            MMS_LOGI("Sdk process screen off event");
            ProcessDownLoadWithScreen(false);
            break;
        case MmsCommonEvent::EVENT_SCREEN_ON:
            MMS_LOGI("Sdk process screen on event");
            ProcessDownLoadWithScreen(true);
            break;
        case MmsCommonEvent::EVENT_WIFI_CONNECTED:
            MMS_LOGI("DownLoad process wifi connect event");
            ProcessWifiConnected();
            break;
        case MmsCommonEvent::EVENT_WIFI_DISCONNECTED:
            MMS_LOGD("Sdk no need process wifi disconnect event");
            break;
        case MmsCommonEvent::EVENT_USER_SWITCHED:
            MMS_LOGI("Sdk process user switched event");
            ProcessSwitched();
            break;
        default:
            MMS_LOGW("Mms received unknown event");
            break;
    }
}

void MMSManager::ProcessWifiConnected()
{
    bool isScreenOn = MmsCommonEventManager::GetInstance().IsScreenOn();
    ProcessDownLoadWithScreen(isScreenOn);
}

void MMSManager::ProcessSwitched()
{
    std::lock_guard<std::mutex> lock(proxyMutex_);
    int32_t activeUserId = MmsCommonEventManager::GetInstance().GetActiveUserId();
    // Only cellular downloads are affected by user switch (auth is user-level).
    // If a cellular download is in progress and the new active user is not
    // authorized, the service will pause it; we skip it here.
    // For non-cellular downloads or idle state, just try to resume.
    for (auto &pair : downloadInfo_) {
        SdkModelInfo &info = pair.second;
        if (!info.isTriggerDownload) {
            continue;
        }
        if (info.userId != ERROR_USERID && info.userId != activeUserId) {
            MMS_LOGI("User switched, skip (userId mismatch): %{public}s",
                      info.modelInfo.GetName().c_str());
            continue;
        }
        ModelDownloadInfo modelInfo = info.modelInfo;
        // For cellular downloads, do not resume if the new user is not authorized.
        if (modelInfo.GetNetworkType() == NetworkType::NETWORK_CELLULAR_AND_WIFI && !info.isAuth) {
            MMS_LOGI("User switched, skip cellular download (no auth): %{public}s",
                      modelInfo.GetName().c_str());
            continue;
        }
        ScreenControl control = modelInfo.GetScreenControl();
        if ((control == ScreenControl::SCREEN_ON_ONLY && !isScreenOn_) ||
            (control == ScreenControl::SCREEN_OFF_ONLY && isScreenOn_)) {
            continue;
        }
        auto task = [modelInfo](const std::string &name) {
            int32_t ret = MMSClient::GetInstance().DownloadModel(modelInfo);
            if (ret != static_cast<int32_t>(MMSError::E_OK)) {
                MMS_LOGW("SDK Process switched, DownloadModel: %{public}s failed",
                          modelInfo.GetName().c_str());
                return;
            }
            MMS_LOGI("SDK resume after switch success");
        };
        std::string taskName = MMS_SDK_RESUME_TASK + ":switch:" + info.modelInfo.GetName();
        MMSTimer::GetInstance().StartTimer(taskName, SHORT_TIME, task);
    }
}

void MMSManager::ProcessDownLoadWithScreen(bool isScreenOn)
{
    std::lock_guard<std::mutex> lock(proxyMutex_);
    isScreenOn_.store(isScreenOn);
    if (mmsProxy_ != nullptr) {
        MMS_LOGI("Mms service live, no need process screen event");
        return;
    }

    int32_t activeUserId = MmsCommonEventManager::GetInstance().GetActiveUserId();
    for (const auto& pair : downloadInfo_) {
        SdkModelInfo info = pair.second;
        if (!info.isTriggerDownload) {
            MMS_LOGI("SDK no need process download");
            continue;
        }
        if (info.userId != ERROR_USERID && info.userId != activeUserId) {
            MMS_LOGI("Screen event skip (userId mismatch): %{public}s", info.modelInfo.GetName().c_str());
            continue;
        }
        ModelDownloadInfo modelInfo = info.modelInfo;
        // For cellular downloads, skip if the current user is not authorized.
        if (modelInfo.GetNetworkType() == NetworkType::NETWORK_CELLULAR_AND_WIFI && !info.isAuth) {
            MMS_LOGI("Screen/wifi event, skip cellular download (no auth): %{public}s",
                      modelInfo.GetName().c_str());
            continue;
        }
        ScreenControl control = modelInfo.GetScreenControl();
        if ((control == ScreenControl::SCREEN_ON_ONLY && !isScreenOn) ||
            (control == ScreenControl::SCREEN_OFF_ONLY && isScreenOn)) {
                continue;
        }
        // Start async task to resume
        auto task = [modelInfo](const std::string &name) {
            int32_t ret = MMSClient::GetInstance().DownloadModel(modelInfo);
            if (ret != static_cast<int32_t>(MMSError::E_OK)) {
                MMS_LOGW("SDK Process screen event, DownloadModel: %{public}s failed", modelInfo.GetName().c_str());
                return;
            }
            MMS_LOGI("SDK resume success");
        };
        std::string taskName = MMS_SDK_RESUME_TASK + ":screen:" + info.modelInfo.GetName();
        MMSTimer::GetInstance().StartTimer(taskName, SHORT_TIME, task);
    }
}

MMSManager &MMSManager::GetInstance()
{
    static MMSManager instance;
    return instance;
}

void MMSManager::SetDeathCallback(const OnServerDeathCallback &callback)
{
    std::unique_lock<std::mutex> lock(proxyMutex_);
    callback_ = callback;
}

void MMSManager::ClearDeathCallback()
{
    std::unique_lock<std::mutex> lock(proxyMutex_);
    callback_ = nullptr;
}

void MMSManager::SetModelIsTriggerDownload(const ModelDownloadInfo &info, bool triggerDownload)
{
    std::lock_guard<std::mutex> lock(proxyMutex_);
    auto it = downloadInfo_.find(info.GetName());
    if (it != downloadInfo_.end()) {
        // The record already exists (created when the business triggered the download).
        // Preserve the business-passed modelInfo (screen/network) and resumeCount;
        // only update the trigger flag. The status callback passes a service-built
        // info whose screen/network differ from the business one, so overwriting
        // modelInfo here would break SDK auto-resume conditions.
        it->second.isTriggerDownload = triggerDownload;
        if (it->second.userId == ERROR_USERID) {
            it->second.userId = MmsCommonEventManager::GetInstance().GetActiveUserId();
        }
        return;
    }
    int32_t userId = MmsCommonEventManager::GetInstance().GetActiveUserId();
    SdkModelInfo sdkInfo = {
        .isTriggerDownload = triggerDownload,
        .isAuth = false,
        .userId = userId,
        .resumeCount = 0,
        .modelInfo = info
    };
    downloadInfo_[info.GetName()] = sdkInfo;
}

void MMSManager::SetModelAuth(const std::string &modelName, bool isAuth)
{
    int32_t userId = MmsCommonEventManager::GetInstance().GetActiveUserId();
    if (userId == ERROR_USERID) {
        MMS_LOGW("SetModelAuth: invalid active user id");
        return;
    }
    std::lock_guard<std::mutex> lock(proxyMutex_);
    auto it = downloadInfo_.find(modelName);
    if (it == downloadInfo_.end()) {
        MMS_LOGW("SetModelAuth: model not found: %{public}s", modelName.c_str());
        return;
    }
    it->second.isAuth = isAuth;
}

void MMSManager::SubscribeMmsStatusEvent()
{
    if (isSubscribeSa_.load()) {
        return;
    }
    // Register mms service load and unload event
    mmsSaCallback_ = sptr<MMSSystemAbilityStatusChangeListener>::MakeSptr();
    int32_t ret = SamgrUtils::SubscribeSystemAbility(MMS_SA_ID, mmsSaCallback_);
    if (ret != ERR_OK) {
        MMS_LOGE("SubscribeSystemAbility mms failed ret:%{public}d", ret);
    } else {
        this->isSubscribeSa_.store(true);
    }
}

sptr<IModelManagerService> MMSManager::GetMMSProxy()
{
    std::unique_lock<std::mutex> lock(proxyMutex_);

    MMS_LOGI("Enter.");
    if (mmsProxy_ != nullptr) {
        return mmsProxy_;
    }
    auto proxy = GetMMSProxyInner(lock);
    if (proxy == nullptr) {
        MMS_LOGI("Retry once due to initial failure");
        proxy = GetMMSProxyInner(lock);
    }
    return proxy;
}

sptr<IModelManagerService> MMSManager::GetMMSProxyInner(std::unique_lock<std::mutex>& lock)
{
    auto object = SamgrUtils::CheckSystemAbility(MMS_SA_ID);
    if (object != nullptr) {
        MMS_LOGI("Check systemAbility success.");
        mmsProxy_ = iface_cast<IModelManagerService>(object);
        SubscribeMmsStatusEvent();
        return mmsProxy_;
    }

    sptr<MMSLoadCallback> loadCallback = sptr<MMSLoadCallback>::MakeSptr();
    int32_t ret = SamgrUtils::LoadSystemAbility(MMS_SA_ID, loadCallback);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to Load systemAbility ret code: %{public}d.", ret);
        return nullptr;
    }
    auto waitStatus = proxyConVar_.wait_for(lock, std::chrono::seconds(LOADSA_TIMEOUT), []() {
        return MMSManager::GetInstance().mmsProxy_ != nullptr;
    });
    if (!waitStatus) {
        MMS_LOGE("Load systemAbility timeout.");
        mmsProxy_ = nullptr;
        return nullptr;
    }

    SubscribeMmsStatusEvent();
    return mmsProxy_;
}

void MMSManager::LoadSystemAbilitySuccess(const sptr<IRemoteObject> &remoteObject)
{
    MMS_LOGI("Load MMS systemAbility success.");
    std::lock_guard<std::mutex> lock(proxyMutex_);
    if (remoteObject != nullptr) {
        remoteObject->AddDeathRecipient(mmsRecipient_);
    }
    mmsProxy_ = iface_cast<IModelManagerService>(remoteObject);
    if ((mmsProxy_ == nullptr) || (!mmsProxy_->AsObject())) {
        MMS_LOGE("Failed to get proxy.");
        return;
    }
    proxyConVar_.notify_one();
}

void MMSManager::LoadSystemAbilityFail()
{
    MMS_LOGI("Load MMS systemAbility failed.");
    std::lock_guard<std::mutex> lock(proxyMutex_);
    mmsProxy_ = nullptr;
}

void MMSManager::ResumeDownloadingTask()
{
    std::lock_guard<std::mutex> lock(proxyMutex_);
    int32_t activeUserId = MmsCommonEventManager::GetInstance().GetActiveUserId();
    for (auto& pair : downloadInfo_) {
        SdkModelInfo &info = pair.second;
        if (!info.isTriggerDownload) {
            MMS_LOGI("no need resume");
            continue;
        }
        if (info.userId != ERROR_USERID && info.userId != activeUserId) {
            MMS_LOGI("Resume skip (userId mismatch): %{public}s", info.modelInfo.GetName().c_str());
            continue;
        }
        ModelDownloadInfo modelInfo = info.modelInfo;
        if (info.resumeCount >= MAX_RESUME_COUNT) {
            MMS_LOGW("Service die, resume over max times, modelName: %{public}s failed",
                info.modelInfo.GetName().c_str());
            continue;
        }
        // For cellular downloads, skip if the user is no longer authorized.
        if (modelInfo.GetNetworkType() == NetworkType::NETWORK_CELLULAR_AND_WIFI && !info.isAuth) {
            MMS_LOGW("Service died, skip cellular download (no auth): %{public}s",
                     info.modelInfo.GetName().c_str());
            continue;
        }
        ScreenControl control = modelInfo.GetScreenControl();
        // If the conditions for triggering the download are not met, the restoration is not performed.
        if ((control == ScreenControl::SCREEN_ON_ONLY && !isScreenOn_) ||
            (control == ScreenControl::SCREEN_OFF_ONLY && isScreenOn_)) {
                continue;
        }
        info.resumeCount++;
        // Start async task to resume
        auto task = [modelInfo](const std::string &name) {
            int32_t ret = MMSClient::GetInstance().DownloadModel(modelInfo);
            if (ret != static_cast<int32_t>(MMSError::E_OK)) {
                MMS_LOGW("Service die, DownloadModel: %{public}s failed", modelInfo.GetName().c_str());
                return;
            }
            MMS_LOGI("SDK resume success");
        };
        std::string taskName = MMS_SDK_RESUME_TASK + ":die:" + modelInfo.GetName();
        MMSTimer::GetInstance().StartTimer(taskName, SHORT_TIME, task);
    }
}

void MMSManager::ResetMmsProxy(const sptr<IRemoteObject> &remoteObject)
{
    std::lock_guard<std::mutex> lock(proxyMutex_);

    if (mmsProxy_ == nullptr) {
        MMS_LOGW("MmsProxy is null.");
        return;
    }
    sptr<IRemoteObject> proxyObj = mmsProxy_->AsObject();
    if (proxyObj == nullptr) {
        MMS_LOGW("ProxyObj is null.");
        return;
    }
    if (remoteObject != nullptr && remoteObject != proxyObj) {
        MMS_LOGW("RemoteObject not equal proxyObj.");
        return;
    }
    proxyObj->RemoveDeathRecipient(mmsRecipient_);
    mmsProxy_ = nullptr;
    if (callback_) {
        callback_();
    }

    auto task = [](const std::string &name) {
        MMS_LOGI("Resume download task");
        MMSManager::GetInstance().ResumeDownloadingTask();
    };
    MMSTimer::GetInstance().CancelTimer(std::string(MMS_SDK_RESUME_TASK));
    MMSTimer::GetInstance().StartTimer(std::string(MMS_SDK_RESUME_TASK), RESUME_TIME, task);
}

void MMSManager::OnRemoteSvrDied(const wptr<IRemoteObject> &remote)
{
    MMS_LOGW("MMS remote service died.");
    if (IsDestroying()) {
        MMS_LOGW("MMSManager is destroying, skip OnRemoteSvrDied");
        return;
    }
    sptr<IRemoteObject> remoteObject = remote.promote();
    if (remoteObject == nullptr) {
        MMS_LOGE("Remote promote failed.");
        return;
    }
    ResetMmsProxy(remoteObject);
}

void MMSManager::MMSRecipient::OnRemoteDied(const wptr<IRemoteObject> &remote)
{
    MMSManager::GetInstance().OnRemoteSvrDied(remote);
}

void MMSManager::MMSSystemAbilityStatusChangeListener::OnAddSystemAbility(
    int32_t systemAbilityId, const std::string& deviceId)
{
    if (systemAbilityId == MMS_SA_ID) {
        MMS_LOGI("MMS service loaded");
        return;
    }
}

void MMSManager::MMSSystemAbilityStatusChangeListener::OnRemoveSystemAbility(
    int32_t systemAbilityId, const std::string& deviceId)
{
    if (systemAbilityId != MMS_SA_ID) {
        return;
    }
    MMS_LOGI("MMS service unloaded");
    if (MMSManager::GetInstance().IsDestroying()) {
        MMS_LOGW("MMSManager is destroying, skip OnRemoveSystemAbility");
        return;
    }
    MMSManager::GetInstance().ResetMmsProxy(nullptr);
}

bool MMSManager::IsDestroying() const
{
    return isDestroying_.load();
}

} // namespace ModelManagerService
} // namespace OHOS