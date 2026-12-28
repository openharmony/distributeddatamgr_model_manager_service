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

#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include <memory>
#include <vector>
#include <atomic>
#include <chrono>
#include <thread>
#include "mms_manager.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "model_download_info.h"
#include "ipc_object_stub.h"

#undef LOG_TAG
#define LOG_TAG "MMSManagerTest"

using namespace OHOS::ModelManagerService;
using namespace testing::ext;

#define private public

namespace OHOS {
namespace ModelManagerService {

class MMSManagerTest : public ::testing::Test {
protected:
    MMSManagerTest() {}
    ~MMSManagerTest() {}

    void SetUp() override
    {
    }

    void TearDown() override
    {
    }

    ModelDownloadInfo CreateModelDownloadInfo(const std::string& name)
    {
        ModelDownloadInfo info;
        info.SetName(name);
        return info;
    }

    static constexpr uint32_t mmsSaId = 66524;
};

HWTEST_F(MMSManagerTest, MMSManager_SetDeathCallback, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    bool callbackCalled = false;
    auto callback = [&callbackCalled]() {
        callbackCalled = true;
    };
    manager.SetDeathCallback(callback);
    EXPECT_NE(manager.callback_, nullptr);
    manager.ClearDeathCallback();
    EXPECT_EQ(manager.callback_, nullptr);
}

HWTEST_F(MMSManagerTest, MMSManager_ClearDeathCallback, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    auto callback = []() {};
    manager.SetDeathCallback(callback);
    EXPECT_NE(manager.callback_, nullptr);
    manager.ClearDeathCallback();
    EXPECT_EQ(manager.callback_, nullptr);
}

HWTEST_F(MMSManagerTest, MMSManager_SetModelIsTriggerDownload, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model");
    manager.SetModelIsTriggerDownload(modelInfo, true);
    auto it = manager.downloadInfo_.find("test_model");
    EXPECT_NE(it, manager.downloadInfo_.end());
    EXPECT_TRUE(it->second.isTriggerDownload);
    EXPECT_EQ(it->second.resumeCount, 0);
}

HWTEST_F(MMSManagerTest, MMSManager_SetModelIsTriggerDownload_False, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_false");
    manager.SetModelIsTriggerDownload(modelInfo, false);
    auto it = manager.downloadInfo_.find("test_model_false");
    EXPECT_NE(it, manager.downloadInfo_.end());
    EXPECT_FALSE(it->second.isTriggerDownload);
}

HWTEST_F(MMSManagerTest, MMSManager_SetModelIsTriggerDownload_PreserveModelInfo, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.downloadInfo_.clear();
    // Business triggers the download with the full modelInfo.
    ModelDownloadInfo bizInfo = CreateModelDownloadInfo("test_model_preserve");
    manager.SetModelIsTriggerDownload(bizInfo, true);
    auto it = manager.downloadInfo_.find("test_model_preserve");
    ASSERT_NE(it, manager.downloadInfo_.end());
    it->second.resumeCount = 2;
 
    // Status callback arrives with a service-built info.
    ModelDownloadInfo cbInfo = CreateModelDownloadInfo("test_model_preserve");
    manager.SetModelIsTriggerDownload(cbInfo, false);
    auto it2 = manager.downloadInfo_.find("test_model_preserve");
    ASSERT_NE(it2, manager.downloadInfo_.end());
    // The business-passed modelInfo and resumeCount must be preserved.
    EXPECT_FALSE(it2->second.isTriggerDownload);
    EXPECT_EQ(it2->second.resumeCount, 2);
}

HWTEST_F(MMSManagerTest, MMSManager_LoadSystemAbilityFail_NullProxy, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.LoadSystemAbilityFail();
    EXPECT_EQ(manager.mmsProxy_, nullptr);
}

HWTEST_F(MMSManagerTest, MMSManager_OnRemoteSvrDied_RemoteObjectNull, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    wptr<IRemoteObject> remote;
    manager.OnRemoteSvrDied(remote);
    EXPECT_EQ(manager.mmsProxy_, nullptr);
}

HWTEST_F(MMSManagerTest, MMSManager_ResetMmsProxy_NullProxy, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    sptr<IRemoteObject> remote;
    manager.ResetMmsProxy(remote);
    EXPECT_EQ(manager.mmsProxy_, nullptr);
}

HWTEST_F(MMSManagerTest, MMSManager_SystemAbilityStatusChangeListener_OnAddSystemAbility_mmsSaId, TestSize.Level1)
{
    auto listener = sptr<MMSManager::MMSSystemAbilityStatusChangeListener>::MakeSptr();
    ASSERT_NE(listener, nullptr);
    EXPECT_NO_FATAL_FAILURE(listener->OnAddSystemAbility(mmsSaId, "device123"));
}

HWTEST_F(MMSManagerTest, MMSManager_SystemAbilityStatusChangeListener_OnAddSystemAbility_Other_SA_ID, TestSize.Level1)
{
    auto listener = sptr<MMSManager::MMSSystemAbilityStatusChangeListener>::MakeSptr();
    ASSERT_NE(listener, nullptr);
    EXPECT_NO_FATAL_FAILURE(listener->OnAddSystemAbility(mmsSaId + 1, "device123"));
}

HWTEST_F(MMSManagerTest, MMSManager_SystemAbilityStatusChangeListener_OnRemoveSystemAbility_mmsSaId, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    auto listener = sptr<MMSManager::MMSSystemAbilityStatusChangeListener>::MakeSptr();
    ASSERT_NE(listener, nullptr);
    listener->OnRemoveSystemAbility(mmsSaId, "device123");
    EXPECT_EQ(manager.mmsProxy_, nullptr);
}

HWTEST_F(MMSManagerTest,
    MMSManager_SystemAbilityStatusChangeListener_OnRemoveSystemAbility_Other_SA_ID,
    TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    auto listener = sptr<MMSManager::MMSSystemAbilityStatusChangeListener>::MakeSptr();
    ASSERT_NE(listener, nullptr);
    listener->OnRemoveSystemAbility(mmsSaId + 1, "device123");
    EXPECT_EQ(manager.mmsProxy_, nullptr);
}

HWTEST_F(MMSManagerTest, MMSManager_CommEventCallback_WifiConnected, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    EXPECT_NO_FATAL_FAILURE(manager.CommEventCallback(MmsCommonEvent::EVENT_NETWORK_CONNECTED));
}

HWTEST_F(MMSManagerTest, MMSManager_CommEventCallback_WifiDisconnected, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    EXPECT_NO_FATAL_FAILURE(manager.CommEventCallback(MmsCommonEvent::EVENT_NETWORK_DISCONNECTED));
}

HWTEST_F(MMSManagerTest, MMSManager_CommEventCallback_UnknownEvent, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    manager.CommEventCallback(static_cast<MmsCommonEvent>(999));
}

HWTEST_F(MMSManagerTest, MMSManager_ResumeTriggerDownloads_NoDownload, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model");
    manager.SetModelIsTriggerDownload(modelInfo, false);
    manager.ResumeTriggerDownloads("test");
}

HWTEST_F(MMSManagerTest, MMSManager_ResumeTriggerDownloads_TriggerDownload, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_triggered");
    manager.SetModelIsTriggerDownload(modelInfo, true);
    manager.ResumeTriggerDownloads("test");
}

HWTEST_F(MMSManagerTest, MMSManager_ResumeDownloadingTask_NoDownload, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_no_download");
    manager.SetModelIsTriggerDownload(modelInfo, false);
    manager.ResumeDownloadingTask();
    auto it = manager.downloadInfo_.find("test_model_no_download");
    EXPECT_NE(it, manager.downloadInfo_.end());
}

/**
 * @tc.name: MMSManager_AuthDownload_ResumedWithCachedAuthResult
 * @tc.desc: a download started by DownloadByAuth takes part in the SDK resume like any other
 *           download, keeps its cached auth result and stops after MAX_RESUME_COUNT attempts.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_AuthDownload_ResumedWithCachedAuthResult, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_auth_download");
    manager.SetModelIsAuthDownload(modelInfo, true, DownloadAuthResult::AUTHORIZED_WLAN);

    // A DOWNLOADING notification raises the recover flag for the auth download as well.
    manager.SetModelIsTriggerDownload(modelInfo, true);
    manager.ResumeDownloadingTask();
    manager.ResumeTriggerDownloads("test");

    auto it = manager.downloadInfo_.find("test_model_auth_download");
    ASSERT_NE(it, manager.downloadInfo_.end());
    EXPECT_TRUE(it->second.isAuthDownload);
    EXPECT_EQ(it->second.authResult, DownloadAuthResult::AUTHORIZED_WLAN);
    EXPECT_TRUE(it->second.isTriggerDownload);
    EXPECT_EQ(it->second.resumeCount, 1);

    // The service-restart resume counts like the one of a config-driven download and stops at 3.
    manager.ResumeDownloadingTask();
    manager.ResumeDownloadingTask();
    manager.ResumeDownloadingTask();
    EXPECT_EQ(it->second.resumeCount, 3);

    // A later config-driven download takes the model over again.
    manager.SetModelIsAuthDownload(modelInfo, false);
    EXPECT_FALSE(it->second.isAuthDownload);
    EXPECT_EQ(it->second.authResult, DownloadAuthResult::DENIED);
    manager.downloadInfo_.clear();
}

/**
 * @tc.name: MMSManager_StoppedByBusiness_NotResumed
 * @tc.desc: a download the business paused or cancelled is skipped by both resume paths, and a
 *           status notification does not flag it for the resume again.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_StoppedByBusiness_NotResumed, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_stopped");
    manager.SetModelIsTriggerDownload(modelInfo, true);
    manager.SetModelIsStoppedByBusiness(modelInfo, true);

    // A late DOWNLOADING notification.
    manager.SetModelIsTriggerDownload(modelInfo, true);
    manager.ResumeDownloadingTask();
    manager.ResumeTriggerDownloads("test");

    auto it = manager.downloadInfo_.find("test_model_stopped");
    ASSERT_NE(it, manager.downloadInfo_.end());
    EXPECT_TRUE(it->second.isStoppedByBusiness);
    EXPECT_FALSE(it->second.isTriggerDownload);
    EXPECT_EQ(it->second.resumeCount, 0);

    // A new download started by the business clears the mark.
    manager.SetModelIsAuthDownload(modelInfo, false);
    EXPECT_FALSE(it->second.isStoppedByBusiness);
    manager.downloadInfo_.clear();
}

HWTEST_F(MMSManagerTest, MMSManager_ResumeDownloadingTask_OverMaxResumeCount, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_max_resume");
    manager.SetModelIsTriggerDownload(modelInfo, true);
    auto it = manager.downloadInfo_.find("test_model_max_resume");
    if (it != manager.downloadInfo_.end()) {
        it->second.resumeCount = 10;
    }
    manager.ResumeDownloadingTask();
    auto it2 = manager.downloadInfo_.find("test_model_max_resume");
    EXPECT_NE(it2, manager.downloadInfo_.end());
}

HWTEST_F(MMSManagerTest, MMSManager_ResumeDownloadingTask_UserIdMismatch, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_resume_user");
    manager.SetModelIsTriggerDownload(modelInfo, true);
    manager.ResumeDownloadingTask();
    auto it = manager.downloadInfo_.find("test_model_resume_user");
    EXPECT_NE(it, manager.downloadInfo_.end());
}

HWTEST_F(MMSManagerTest, MMSManager_ResumeDownloadingTask_TriggerDownload, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_trigger");
    manager.SetModelIsTriggerDownload(modelInfo, true);
    manager.ResumeDownloadingTask();
    auto it = manager.downloadInfo_.find("test_model_trigger");
    EXPECT_NE(it, manager.downloadInfo_.end());
    EXPECT_EQ(it->second.resumeCount, 1);
}

HWTEST_F(MMSManagerTest, MMSManager_MMSRecipient_OnRemoteDied, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    auto recipient = sptr<MMSManager::MMSRecipient>::MakeSptr();
    ASSERT_NE(recipient, nullptr);
    wptr<IRemoteObject> remote;
    recipient->OnRemoteDied(remote);
    EXPECT_EQ(manager.mmsProxy_, nullptr);
}

// ==================== Branch Coverage Additions ====================

/**
 * @tc.name: MMSManager_CommEventCallback_UserSwitched
 * @tc.desc: CommEventCallback handles the user-switched event without affecting the live proxy.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_CommEventCallback_UserSwitched, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    EXPECT_NO_FATAL_FAILURE(manager.CommEventCallback(MmsCommonEvent::EVENT_USER_SWITCHED));
}

/**
 * @tc.name: MMSManager_LoadSystemAbilitySuccess_NullRemote
 * @tc.desc: LoadSystemAbilitySuccess returns early when the remote object is null.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_LoadSystemAbilitySuccess_NullRemote, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    sptr<IRemoteObject> nullRemote;

    ASSERT_NO_FATAL_FAILURE(manager.LoadSystemAbilitySuccess(nullRemote));
    EXPECT_EQ(manager.mmsProxy_, nullptr);
}

/**
 * @tc.name: MMSManager_OnRemoteSvrDied_PromoteSuccess
 * @tc.desc: OnRemoteSvrDied proceeds to reset when the weak remote object promotes successfully.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_OnRemoteSvrDied_PromoteSuccess, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    sptr<IRemoteObject> obj = sptr<IPCObjectStub>::MakeSptr(u"mms_manager_test_stub");
    wptr<IRemoteObject> weak(obj);

    manager.OnRemoteSvrDied(weak);

    EXPECT_EQ(manager.mmsProxy_, nullptr);
}

/**
 * @tc.name: MMSManager_OnRemoteSvrDied_WhenDestroying
 * @tc.desc: OnRemoteSvrDied returns early when the manager is being destroyed.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_OnRemoteSvrDied_WhenDestroying, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.isDestroying_.store(true);
    wptr<IRemoteObject> remote;
    ASSERT_NO_FATAL_FAILURE(manager.OnRemoteSvrDied(remote));
    EXPECT_TRUE(manager.IsDestroying());
    manager.isDestroying_.store(false);
}

/**
 * @tc.name: MMSManager_OnRemoveSystemAbility_WhenDestroying
 * @tc.desc: OnRemoveSystemAbility returns early when the manager is being destroyed.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_OnRemoveSystemAbility_WhenDestroying, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.isDestroying_.store(true);
    auto listener = sptr<MMSManager::MMSSystemAbilityStatusChangeListener>::MakeSptr();
    ASSERT_NE(listener, nullptr);
    ASSERT_NO_FATAL_FAILURE(listener->OnRemoveSystemAbility(mmsSaId, "device123"));
    EXPECT_TRUE(manager.IsDestroying());
    manager.isDestroying_.store(false);
}

namespace {
// Minimal concrete IModelManagerService used to inject a controllable
// non-null proxy into MMSManager without depending on IPC broker registration
// (iface_cast would return nullptr for an unregistered descriptor).
class TestMmsProxy : public IModelManagerService {
public:
    explicit TestMmsProxy(const sptr<IRemoteObject> &object) : object_(object) {}
    ~TestMmsProxy() override = default;

    sptr<IRemoteObject> AsObject() override
    {
        return object_;
    }

    ErrCode CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable) override
    {
        (void)modelInfo;
        (void)isUpdateAvailable;
        return 0;
    }
    ErrCode RegisterStatusCallback(const ModelDownloadInfo &modelInfo,
        const sptr<IModelStatusCallback> &statusCallback) override
    {
        (void)modelInfo;
        (void)statusCallback;
        return 0;
    }
    ErrCode UnregisterStatusCallback(const ModelDownloadInfo &modelInfo) override
    {
        (void)modelInfo;
        return 0;
    }
    ErrCode GetInstallInfo(const std::string &modelName, ModelDownloadInfo &modelInfo) override
    {
        (void)modelName;
        (void)modelInfo;
        return 0;
    }
    ErrCode Download(const ModelDownloadInfo &modelInfo) override
    {
        if (modelInfo.GetName() == trackedName_) {
            trackedDownloadCalls_++;
        }
        return 0;
    }
    ErrCode DownloadByCaller(const ModelDownloadInfo &modelInfo, int32_t callerPid,
        uint32_t callerTokenId) override
    {
        (void)modelInfo;
        (void)callerPid;
        (void)callerTokenId;
        return 0;
    }
    ErrCode Cancel(const ModelDownloadInfo &modelInfo) override
    {
        (void)modelInfo;
        return 0;
    }
    ErrCode Pause(const ModelDownloadInfo &modelInfo) override
    {
        (void)modelInfo;
        return 0;
    }
    ErrCode Resume(const ModelDownloadInfo &modelInfo) override
    {
        (void)modelInfo;
        return 0;
    }
    ErrCode DownloadByAuth(const ModelDownloadInfo &modelInfo, int32_t authResult) override
    {
        if (modelInfo.GetName() == trackedName_) {
            trackedAuthCalls_++;
            trackedAuthResult_ = authResult;
        }
        return 0;
    }
    ErrCode ReportModelUsage(const std::string &modelName) override
    {
        (void)modelName;
        return 0;
    }
    ErrCode LoadModel(const std::string &modelName, const MmsModelRuntimeConfig &config) override
    {
        (void)modelName;
        (void)config;
        return 0;
    }
    ErrCode RunModel(const std::string &modelName, const std::vector<std::vector<uint8_t>> &input,
        std::vector<std::vector<float>> &output) override
    {
        (void)modelName;
        (void)input;
        (void)output;
        return 0;
    }
    ErrCode RunModel(const std::string &modelName, int inputFd, int32_t inputSize, int outputFd,
        int32_t outputSize) override
    {
        (void)modelName;
        (void)inputFd;
        (void)inputSize;
        (void)outputFd;
        (void)outputSize;
        return 0;
    }
    ErrCode UnloadModel(const std::string &modelName) override
    {
        (void)modelName;
        return 0;
    }

private:
    sptr<IRemoteObject> object_;

public:
    // Counts only the calls for trackedName_: resume tasks started by other
    // tests may reach this proxy later and must not be counted.
    void Track(const std::string &name)
    {
        trackedName_ = name;
    }

    std::atomic<uint32_t> trackedDownloadCalls_ { 0 };
    std::atomic<uint32_t> trackedAuthCalls_ { 0 };
    std::atomic<int32_t> trackedAuthResult_ { -1 };

private:
    std::string trackedName_;
};

sptr<IRemoteObject> MakeTestRemoteObject()
{
    return sptr<IPCObjectStub>::MakeSptr(u"mms_manager_test_stub");
}
} // namespace

/**
 * @tc.name: MMSManager_ResumeDownloadingTask_AuthDownloadRoute
 * @tc.desc: the service-restart resume re-triggers a DownloadByAuth download through DownloadByAuth
 *           with the cached auth result, not through Download.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_ResumeDownloadingTask_AuthDownloadRoute, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.downloadInfo_.clear();
    sptr<IRemoteObject> obj = MakeTestRemoteObject();
    sptr<TestMmsProxy> proxy = new TestMmsProxy(obj);
    const std::string modelName = "test_model_auth_route";
    proxy->Track(modelName);
    manager.mmsProxy_ = proxy;
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo(modelName);
    manager.SetModelIsAuthDownload(modelInfo, true, DownloadAuthResult::AUTHORIZED);
    manager.SetModelIsTriggerDownload(modelInfo, true);

    manager.ResumeDownloadingTask();
    // The resume request is sent from a short timer task.
    for (int32_t i = 0; i < 200 && proxy->trackedAuthCalls_.load() == 0; i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    EXPECT_EQ(proxy->trackedAuthCalls_.load(), 1u);
    EXPECT_EQ(proxy->trackedDownloadCalls_.load(), 0u);
    EXPECT_EQ(proxy->trackedAuthResult_.load(), static_cast<int32_t>(DownloadAuthResult::AUTHORIZED));
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
}

/**
 * @tc.name: MMSManager_ResumeDownloadingTask_NonAuthDownloadRoute
 * @tc.desc: the service-restart resume re-triggers a config-driven download through Download.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_ResumeDownloadingTask_NonAuthDownloadRoute, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.downloadInfo_.clear();
    sptr<IRemoteObject> obj = MakeTestRemoteObject();
    sptr<TestMmsProxy> proxy = new TestMmsProxy(obj);
    const std::string modelName = "test_model_plain_route";
    proxy->Track(modelName);
    manager.mmsProxy_ = proxy;
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo(modelName);
    manager.SetModelIsTriggerDownload(modelInfo, true);

    manager.ResumeDownloadingTask();
    for (int32_t i = 0; i < 200 && proxy->trackedDownloadCalls_.load() == 0; i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    EXPECT_EQ(proxy->trackedDownloadCalls_.load(), 1u);
    EXPECT_EQ(proxy->trackedAuthCalls_.load(), 0u);
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
}

/**
 * @tc.name: MMSManager_ResetMmsProxy_MatchWithCallback
 * @tc.desc: ResetMmsProxy clears the proxy and invokes the death callback on a matching remote object.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_ResetMmsProxy_MatchWithCallback, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.downloadInfo_.clear();
    sptr<IRemoteObject> obj = MakeTestRemoteObject();
    manager.mmsProxy_ = new TestMmsProxy(obj);
    bool callbackCalled = false;
    manager.callback_ = [&callbackCalled]() {
        callbackCalled = true;
    };

    manager.ResetMmsProxy(obj);
    bool reset = (manager.mmsProxy_ == nullptr);
    manager.callback_ = nullptr;
    manager.downloadInfo_.clear();

    EXPECT_TRUE(callbackCalled);
    EXPECT_TRUE(reset);
}

/**
 * @tc.name: MMSManager_ResetMmsProxy_ProxyObjNull
 * @tc.desc: ResetMmsProxy returns early when the proxy object is null.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_ResetMmsProxy_ProxyObjNull, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = new TestMmsProxy(nullptr);
    sptr<IRemoteObject> nullRemote;

    manager.ResetMmsProxy(nullRemote);
    bool stillSet = (manager.mmsProxy_ != nullptr);
    manager.mmsProxy_ = nullptr;

    EXPECT_TRUE(stillSet);
}

/**
 * @tc.name: MMSManager_ResetMmsProxy_RemoteMismatch
 * @tc.desc: ResetMmsProxy returns early when the remote object differs from the proxy object.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_ResetMmsProxy_RemoteMismatch, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.downloadInfo_.clear();
    sptr<IRemoteObject> ownObj = MakeTestRemoteObject();
    sptr<IRemoteObject> otherObj = MakeTestRemoteObject();
    manager.mmsProxy_ = new TestMmsProxy(ownObj);

    manager.ResetMmsProxy(otherObj);
    bool stillSet = (manager.mmsProxy_ != nullptr);
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();

    EXPECT_TRUE(stillSet);
}

/**
 * @tc.name: MMSManager_ResumeDownloadingTask_UserMismatch
 * @tc.desc: ResumeDownloadingTask skips a triggered download belonging to another user.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_ResumeDownloadingTask_UserMismatch, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_resume_mismatch");
    manager.SetModelIsTriggerDownload(modelInfo, true);
    auto it = manager.downloadInfo_.find("test_model_resume_mismatch");
    ASSERT_NE(it, manager.downloadInfo_.end());
    it->second.userId = 2147483647;
    manager.ResumeDownloadingTask();
    EXPECT_EQ(it->second.resumeCount, 0);
    manager.downloadInfo_.clear();
}

/**
 * @tc.name: MMSManager_ResumeTriggerDownloads_NoTrigger
 * @tc.desc: ResumeTriggerDownloads skips entries that were not triggered for download.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_ResumeTriggerDownloads_NoTrigger, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_trigger_none");
    manager.SetModelIsTriggerDownload(modelInfo, false);
    ASSERT_NO_FATAL_FAILURE(manager.ResumeTriggerDownloads("network"));
    EXPECT_EQ(manager.downloadInfo_.count("test_model_trigger_none"), static_cast<size_t>(1));
    manager.downloadInfo_.clear();
}

/**
 * @tc.name: MMSManager_ResumeTriggerDownloads_UserMismatch
 * @tc.desc: ResumeTriggerDownloads skips a triggered download belonging to another user.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_ResumeTriggerDownloads_UserMismatch, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_trigger_mismatch");
    manager.SetModelIsTriggerDownload(modelInfo, true);
    auto it = manager.downloadInfo_.find("test_model_trigger_mismatch");
    ASSERT_NE(it, manager.downloadInfo_.end());
    it->second.userId = 2147483647;
    ASSERT_NO_FATAL_FAILURE(manager.ResumeTriggerDownloads("switch"));
    manager.downloadInfo_.clear();
}

/**
 * @tc.name: MMSManager_ResumeTriggerDownloads_Trigger
 * @tc.desc: ResumeTriggerDownloads schedules a resume task for a triggered download of the active user.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_ResumeTriggerDownloads_Trigger, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_trigger_active");
    manager.SetModelIsTriggerDownload(modelInfo, true);
    auto it = manager.downloadInfo_.find("test_model_trigger_active");
    ASSERT_NE(it, manager.downloadInfo_.end());
    it->second.userId = ERROR_USERID;
    ASSERT_NO_FATAL_FAILURE(manager.ResumeTriggerDownloads("network"));
    manager.downloadInfo_.clear();
}

/**
 * @tc.name: MMSManager_ResumeTriggerDownloads_ProxyAlive
 * @tc.desc: ResumeTriggerDownloads returns early when the mms proxy is alive.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_ResumeTriggerDownloads_ProxyAlive, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_trigger_proxy_alive");
    manager.SetModelIsTriggerDownload(modelInfo, true);
    auto it = manager.downloadInfo_.find("test_model_trigger_proxy_alive");
    ASSERT_NE(it, manager.downloadInfo_.end());
    it->second.userId = ERROR_USERID;

    manager.mmsProxy_ = new TestMmsProxy(MakeTestRemoteObject());
    manager.ResumeTriggerDownloads("network");
    bool stillTrigger = it->second.isTriggerDownload;
    size_t count = manager.downloadInfo_.count("test_model_trigger_proxy_alive");
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();

    EXPECT_TRUE(stillTrigger);
    EXPECT_EQ(count, static_cast<size_t>(1));
}

/**
 * @tc.name: MMSManager_ResumeTriggerDownloads_DefaultUser
 * @tc.desc: ResumeTriggerDownloads handles an entry whose userId defaults to the active user.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_ResumeTriggerDownloads_DefaultUser, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_trigger_default_user");
    manager.SetModelIsTriggerDownload(modelInfo, true);
    auto it = manager.downloadInfo_.find("test_model_trigger_default_user");
    ASSERT_NE(it, manager.downloadInfo_.end());

    manager.ResumeTriggerDownloads("network");
    size_t count = manager.downloadInfo_.count("test_model_trigger_default_user");
    manager.downloadInfo_.clear();

    EXPECT_EQ(count, static_cast<size_t>(1));
}

/**
 * @tc.name: MMSManager_SubscribeMmsStatusEvent_AlreadySubscribed
 * @tc.desc: SubscribeMmsStatusEvent returns immediately when already subscribed.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_SubscribeMmsStatusEvent_AlreadySubscribed, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.isSubscribeSa_.store(true);
    ASSERT_NO_FATAL_FAILURE(manager.SubscribeMmsStatusEvent());
    EXPECT_TRUE(manager.isSubscribeSa_.load());
    manager.isSubscribeSa_.store(false);
}

/**
 * @tc.name: MMSManager_SubscribeMmsStatusEvent_NotSubscribed
 * @tc.desc: SubscribeMmsStatusEvent executes the real subscribe path when not yet subscribed.
 * @tc.type: FUNC
 */
HWTEST_F(MMSManagerTest, MMSManager_SubscribeMmsStatusEvent_NotSubscribed, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.isSubscribeSa_.store(false);

    manager.SubscribeMmsStatusEvent();
    bool hasCallback = (manager.mmsSaCallback_ != nullptr);
    manager.isSubscribeSa_.store(false);

    EXPECT_TRUE(hasCallback);
}

} // ModelManagerService
} // namespace OHOS
