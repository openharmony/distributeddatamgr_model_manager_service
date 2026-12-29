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

#ifndef MMS_SDK_INCLUDE_MANAGER_H
#define MMS_SDK_INCLUDE_MANAGER_H

#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>

#include "mms_event_subscriber.h"
#include "mms_ffrt.h"
#include "imodel_manager_service.h"
#include "if_system_ability_manager.h"
#include "model_download_info.h"
#include "system_ability_status_change_stub.h"

namespace OHOS {
namespace ModelManagerService {

using OnServerDeathCallback = std::function<void()>;
struct ClientModelInfo {
    bool isTriggerDownload;
    int32_t userId = ERROR_USERID;
    uint8_t resumeCount;
    ModelDownloadInfo modelInfo;
    // Set when the download was started by DownloadByAuth. The SDK resume
    // then re-sends the cached auth result through DownloadByAuth instead of
    // starting a config-driven download: the consent lives in the service
    // memory only and is gone after a service restart.
    bool isAuthDownload = false;
    DownloadAuthResult authResult = DownloadAuthResult::DENIED;
    // Set when the business paused or cancelled the download. Such a download
    // is never resumed by the SDK, even if a status notification that arrives
    // later would raise the recover flag again.
    bool isStoppedByBusiness = false;
};
class MMSManager {
public:
    static MMSManager &GetInstance();

    sptr<IModelManagerService> GetMMSProxy();
    void LoadSystemAbilitySuccess(const sptr<IRemoteObject> &remoteObject);
    void LoadSystemAbilityFail();
    void OnRemoteSvrDied(const wptr<IRemoteObject> &remote);
    void SetDeathCallback(const OnServerDeathCallback &callback);
    void SetModelIsTriggerDownload(const ModelDownloadInfo &info, bool triggerDownload);
    // Marks the model as downloaded through DownloadByAuth and caches the auth
    // result, so that the SDK resume re-sends it. Passing false drops the mark
    // (the download is now config-driven). Either call clears the stopped mark.
    void SetModelIsAuthDownload(const ModelDownloadInfo &info, bool isAuthDownload,
                                DownloadAuthResult authResult = DownloadAuthResult::DENIED);
    // Records that the business paused or cancelled the download. While it is
    // set the model is not flagged for the SDK resume.
    void SetModelIsStoppedByBusiness(const ModelDownloadInfo &info, bool isStopped);
    void ProcessSwitched();
    void ClearDeathCallback();
    bool IsDestroying() const;

private:
    MMSManager();
    ~MMSManager();
    MMSManager(const MMSManager &) = delete;
    MMSManager &operator=(const MMSManager &) = delete;
    MMSManager(MMSManager &&) = delete;
    MMSManager &operator=(MMSManager &&) = delete;
    sptr<IModelManagerService> GetMMSProxySlow();
    void ResumeDownloadingTask();
    void ResetMmsProxy(const sptr<IRemoteObject> &remoteObject);
    void SubscribeMmsStatusEvent();
    void CommEventCallback(const MmsCommonEvent &event);
    void ResumeTriggerDownloads(const std::string &reason);
    void ProcessNetworkConnected();
    // Re-triggers one download for the SDK resume: through DownloadByAuth with
    // the cached auth result when the download was started that way, through
    // Download otherwise.
    static int32_t ResumeDownload(const ModelDownloadInfo &modelInfo, bool isAuthDownload,
                                  DownloadAuthResult authResult);

    class MMSRecipient : public IRemoteObject::DeathRecipient {
    public:
        void OnRemoteDied(const wptr<IRemoteObject> &remote) override;
    };

    class MMSSystemAbilityStatusChangeListener : public SystemAbilityStatusChangeStub {
    public:
        explicit MMSSystemAbilityStatusChangeListener() = default;
        ~MMSSystemAbilityStatusChangeListener() = default;
        void OnAddSystemAbility(int32_t systemAbilityId, const std::string& deviceId) override;
        void OnRemoveSystemAbility(int32_t systemAbilityId, const std::string& deviceId) override;
    };

    std::mutex proxyMutex_;
    // Serializes the SAMGR load slow path. Never held while calling into user code.
    std::mutex loadMutex_;
    std::condition_variable loadConVar_;
    std::atomic<bool> proxyReady_ = false;
    std::atomic<bool> loadFailed_ = false;
    sptr<IModelManagerService> mmsProxy_ = nullptr;
    sptr<MMSRecipient> mmsRecipient_ = nullptr;
    sptr<MMSSystemAbilityStatusChangeListener> mmsSaCallback_ = nullptr;
    OnServerDeathCallback callback_ = nullptr;
    std::map<std::string, ClientModelInfo> downloadInfo_;
    std::atomic<bool> isSubscribeSa_ = false;
    std::atomic<bool> isDestroying_ = false;
};
} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_SDK_INCLUDE_MANAGER_H