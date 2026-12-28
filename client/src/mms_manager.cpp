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
static const std::string MMS_CLIENT_RESUME_TASK = "mms_client_resume";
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
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_NETWORK_CONNECTED, callback);
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_NETWORK_DISCONNECTED, callback);
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_USER_SWITCHED, callback);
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
        case MmsCommonEvent::EVENT_NETWORK_CONNECTED:
            MMS_LOGI("DownLoad process wifi connect event");
            ProcessNetworkConnected();
            break;
        case MmsCommonEvent::EVENT_NETWORK_DISCONNECTED:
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

void MMSManager::ProcessNetworkConnected()
{
    // SDK no longer does screen on/off management; Wi-Fi reconnect resumes the
    // triggered downloads directly.
    ResumeTriggerDownloads("wifi");
}

void MMSManager::ProcessSwitched()
{
    ResumeTriggerDownloads("switch");
}

// Resumes all triggered downloads belonging to the active user. Used after a
// Wi-Fi reconnect and a user switch. The SDK no longer manages screen on/off.
void MMSManager::ResumeTriggerDownloads(const std::string &reason)
{
    std::lock_guard<std::mutex> lock(proxyMutex_);
    if (mmsProxy_ != nullptr) {
        MMS_LOGI("Mms service live, no need process %{public}s event", reason.c_str());
        return;
    }

    int32_t activeUserId = MmsCommonEventManager::GetInstance().GetActiveUserId();
    for (const auto &pair : downloadInfo_) {
        const ClientModelInfo &info = pair.second;
        if (!info.isTriggerDownload) {
            MMS_LOGI("SDK no need process download");
            continue;
        }
        if (info.userId != ERROR_USERID && info.userId != activeUserId) {
            MMS_LOGI("Resume skip (userId mismatch): %{public}s", info.modelInfo.GetName().c_str());
            continue;
        }
        if (info.isStoppedByBusiness) {
            MMS_LOGI("Resume skip (paused or cancelled by business): %{public}s",
                info.modelInfo.GetName().c_str());
            continue;
        }
        bool isAuthDownload = info.isAuthDownload;
        DownloadAuthResult authResult = info.authResult;
        ModelDownloadInfo modelInfo = info.modelInfo;
        auto task = [modelInfo, reason, isAuthDownload, authResult](const std::string &name) {
            int32_t ret = ResumeDownload(modelInfo, isAuthDownload, authResult);
            if (ret != static_cast<int32_t>(MMSError::E_OK)) {
                MMS_LOGW("SDK %{public}s resume, Download: %{public}s failed",
                    reason.c_str(), modelInfo.GetName().c_str());
                return;
            }
            MMS_LOGI("SDK resume success");
        };
        std::string taskName = MMS_CLIENT_RESUME_TASK + ":" + reason + ":" + info.modelInfo.GetName();
        MMSTimer::GetInstance().StartTimer(taskName, SHORT_TIME, task);
    }
}

int32_t MMSManager::ResumeDownload(const ModelDownloadInfo &modelInfo, bool isAuthDownload,
    DownloadAuthResult authResult)
{
    if (isAuthDownload) {
        MMS_LOGI("SDK resume through DownloadByAuth, authResult: %{public}d", static_cast<int32_t>(authResult));
        return MMSClient::GetInstance().DownloadByAuth(modelInfo, authResult);
    }
    return MMSClient::GetInstance().Download(modelInfo);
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
        if (it->second.isStoppedByBusiness && triggerDownload) {
            MMS_LOGI("Not marked for SDK resume, paused or cancelled by business: %{public}s",
                info.GetName().c_str());
            return;
        }
        it->second.isTriggerDownload = triggerDownload;
        if (it->second.userId == ERROR_USERID) {
            it->second.userId = MmsCommonEventManager::GetInstance().GetActiveUserId();
        }
        return;
    }
    int32_t userId = MmsCommonEventManager::GetInstance().GetActiveUserId();
    ClientModelInfo clientInfo = {
        .isTriggerDownload = triggerDownload,
        .userId = userId,
        .resumeCount = 0,
        .modelInfo = info
    };
    downloadInfo_[info.GetName()] = clientInfo;
}

void MMSManager::SetModelIsAuthDownload(const ModelDownloadInfo &info, bool isAuthDownload,
    DownloadAuthResult authResult)
{
    std::lock_guard<std::mutex> lock(proxyMutex_);
    auto it = downloadInfo_.find(info.GetName());
    if (it == downloadInfo_.end()) {
        // The consent belongs to the user who gave it, so the user is resolved
        // here and the SDK resume skips the model under another user.
        ClientModelInfo clientInfo = {
            .isTriggerDownload = false,
            .userId = MmsCommonEventManager::GetInstance().GetActiveUserId(),
            .resumeCount = 0,
            .modelInfo = info,
            .isAuthDownload = isAuthDownload,
            .authResult = authResult
        };
        downloadInfo_[info.GetName()] = clientInfo;
        return;
    }
    it->second.isStoppedByBusiness = false;
    it->second.isAuthDownload = isAuthDownload;
    it->second.authResult = isAuthDownload ? authResult : DownloadAuthResult::DENIED;
    if (it->second.userId == ERROR_USERID) {
        it->second.userId = MmsCommonEventManager::GetInstance().GetActiveUserId();
    }
}

void MMSManager::SetModelIsStoppedByBusiness(const ModelDownloadInfo &info, bool isStopped)
{
    std::lock_guard<std::mutex> lock(proxyMutex_);
    auto it = downloadInfo_.find(info.GetName());
    if (it == downloadInfo_.end()) {
        ClientModelInfo clientInfo = {
            .isTriggerDownload = false,
            .userId = ERROR_USERID,
            .resumeCount = 0,
            .modelInfo = info,
            .isStoppedByBusiness = isStopped
        };
        downloadInfo_[info.GetName()] = clientInfo;
        return;
    }
    it->second.isStoppedByBusiness = isStopped;
    if (isStopped) {
        it->second.isTriggerDownload = false;
    }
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
    // Fast path: plain pointer read, microsecond-scale critical section.
    {
        std::lock_guard<std::mutex> lock(proxyMutex_);
        if (mmsProxy_ != nullptr) {
            return mmsProxy_;
        }
    }
    MMS_LOGI("Enter.");
    auto proxy = GetMMSProxySlow();
    if (proxy == nullptr) {
        MMS_LOGI("Retry once due to initial failure");
        proxy = GetMMSProxySlow();
    }
    return proxy;
}

// Slow path: only one thread at a time triggers the SAMGR load; other threads
// keep running because proxyMutex_ is never held across LoadSystemAbility or
// the condition-variable wait.
sptr<IModelManagerService> MMSManager::GetMMSProxySlow()
{
    std::unique_lock<std::mutex> lock(loadMutex_);
    loadFailed_.store(false);
    // Double-check while waiting another thread may have finished the load.
    {
        std::lock_guard<std::mutex> plock(proxyMutex_);
        if (mmsProxy_ != nullptr) {
            return mmsProxy_;
        }
    }
    sptr<IModelManagerService> proxy;
    auto object = SamgrUtils::CheckSystemAbility(MMS_SA_ID);
    if (object != nullptr) {
        MMS_LOGI("Check systemAbility success.");
        proxy = iface_cast<IModelManagerService>(object);
    } else {
        sptr<MMSLoadCallback> loadCallback = sptr<MMSLoadCallback>::MakeSptr();
        int32_t ret = SamgrUtils::LoadSystemAbility(MMS_SA_ID, loadCallback);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGE("Failed to Load systemAbility ret code: %{public}d.", ret);
            return nullptr;
        }
        // The predicate flags are updated under loadMutex_ by the load callback,
        // so the notification cannot slip between this check and the wait.
        auto waitStatus = loadConVar_.wait_for(lock, std::chrono::seconds(LOADSA_TIMEOUT), []() {
            const auto &manager = MMSManager::GetInstance();
            return manager.proxyReady_.load() || manager.loadFailed_.load();
        });
        if (!waitStatus || !proxyReady_.load()) {
            MMS_LOGE("Load systemAbility failed or timeout.");
            return nullptr;
        }
        std::lock_guard<std::mutex> plock(proxyMutex_);
        proxy = mmsProxy_;
    }
    if (proxy == nullptr || !proxy->AsObject()) {
        MMS_LOGE("Failed to get proxy.");
        return nullptr;
    }
    {
        std::lock_guard<std::mutex> plock(proxyMutex_);
        mmsProxy_ = proxy;
        proxyReady_.store(true);
    }
    SubscribeMmsStatusEvent();
    return proxy;
}

void MMSManager::LoadSystemAbilitySuccess(const sptr<IRemoteObject> &remoteObject)
{
    MMS_LOGI("Load MMS systemAbility success.");
    bool loaded = false;
    {
        std::lock_guard<std::mutex> lock(proxyMutex_);
        if (remoteObject != nullptr) {
            remoteObject->AddDeathRecipient(mmsRecipient_);
        }
        mmsProxy_ = iface_cast<IModelManagerService>(remoteObject);
        loaded = (mmsProxy_ != nullptr) && mmsProxy_->AsObject();
        if (!loaded) {
            MMS_LOGE("Failed to get proxy.");
            mmsProxy_ = nullptr;
        }
    }
    // Update the wait predicate and notify while holding loadMutex_: the waiter
    // holds loadMutex_ across the predicate check and wait, so this ordering
    // closes the lost-wakeup window.
    std::lock_guard<std::mutex> loadLock(loadMutex_);
    proxyReady_.store(loaded);
    loadFailed_.store(!loaded);
    loadConVar_.notify_all();
}

void MMSManager::LoadSystemAbilityFail()
{
    MMS_LOGI("Load MMS systemAbility failed.");
    {
        std::lock_guard<std::mutex> lock(proxyMutex_);
        mmsProxy_ = nullptr;
    }
    // Notify waiters so a failed load returns immediately instead of waiting
    // out LOADSA_TIMEOUT.
    std::lock_guard<std::mutex> loadLock(loadMutex_);
    proxyReady_.store(false);
    loadFailed_.store(true);
    loadConVar_.notify_all();
}

void MMSManager::ResumeDownloadingTask()
{
    std::lock_guard<std::mutex> lock(proxyMutex_);
    int32_t activeUserId = MmsCommonEventManager::GetInstance().GetActiveUserId();
    for (auto& pair : downloadInfo_) {
        ClientModelInfo &info = pair.second;
        if (!info.isTriggerDownload) {
            MMS_LOGI("no need resume");
            continue;
        }
        if (info.userId != ERROR_USERID && info.userId != activeUserId) {
            MMS_LOGI("Resume skip (userId mismatch): %{public}s", info.modelInfo.GetName().c_str());
            continue;
        }
        if (info.isStoppedByBusiness) {
            MMS_LOGI("Resume skip (paused or cancelled by business): %{public}s",
                info.modelInfo.GetName().c_str());
            continue;
        }
        if (info.resumeCount >= MAX_RESUME_COUNT) {
            MMS_LOGW("Service die, resume over max times, modelName: %{public}s failed",
                info.modelInfo.GetName().c_str());
            continue;
        }
        info.resumeCount++;
        bool isAuthDownload = info.isAuthDownload;
        DownloadAuthResult authResult = info.authResult;
        ModelDownloadInfo modelInfo = info.modelInfo;
        // Start async task to resume
        auto task = [modelInfo, isAuthDownload, authResult](const std::string &name) {
            int32_t ret = ResumeDownload(modelInfo, isAuthDownload, authResult);
            if (ret != static_cast<int32_t>(MMSError::E_OK)) {
                MMS_LOGW("Service die, Download: %{public}s failed", modelInfo.GetName().c_str());
                return;
            }
            MMS_LOGI("SDK resume success");
        };
        std::string taskName = MMS_CLIENT_RESUME_TASK + ":die:" + modelInfo.GetName();
        MMSTimer::GetInstance().StartTimer(taskName, SHORT_TIME, task);
    }
}

void MMSManager::ResetMmsProxy(const sptr<IRemoteObject> &remoteObject)
{
    // Snapshot the death callback in the critical section; invoke it after
    // unlocking so user code re-entering any proxyMutex_-taking SDK API cannot
    // self-deadlock.
    OnServerDeathCallback deathCallback;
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
        proxyReady_.store(false);
        deathCallback = callback_;
    } // ---- unlock ----

    if (deathCallback) {
        deathCallback();
    }

    auto task = [](const std::string &name) {
        MMS_LOGI("Resume download task");
        MMSManager::GetInstance().ResumeDownloadingTask();
    };
    MMSTimer::GetInstance().CancelTimer(std::string(MMS_CLIENT_RESUME_TASK));
    MMSTimer::GetInstance().StartTimer(std::string(MMS_CLIENT_RESUME_TASK), RESUME_TIME, task);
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