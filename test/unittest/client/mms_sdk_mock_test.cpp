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
 
#include <gtest/gtest.h>
#include <chrono>
#include <thread>
#include <iremote_proxy.h>
#include <ipc_object_stub.h>

#include "mms_client.h"
#include "model_manager_service_proxy.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "mms_manager.h"
#include "iservice_registry.h"
#include "samgr_utils.h"
#include "system_ability_manager_mock.h"

using namespace testing::ext;
using testing::NiceMock;
const static std::string MSDP_BERT_NAME = "msdp_bert";

namespace OHOS {
namespace ModelManagerService {
class MmsSdkMockTest : public testing::Test {
public:
    MmsSdkMockTest()
    {}
    ~MmsSdkMockTest()
    {}
    static void SetUpTestCase(void)
    {
        sptr<ISystemAbilityManager> samgr = sptr<SystemAbilityManager>::MakeSptr();
        SystemAbilityManagerClient::GetInstance().SetSystemAbilityManager(samgr);
    }
    static void TearDownTestCase(void)
    {}
    void SetUp() override
    {}
    void TearDown() override
    {}
};

class MockModelManagerServiceStub : public IRemoteStub<IModelManagerService> {
public:

    int32_t Download(const ModelDownloadInfo& modelInfo) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    int32_t RegisterStatusCallback(const ModelDownloadInfo &info,
        const sptr<IModelStatusCallback> &statusCallback) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    int32_t UnregisterStatusCallback(const ModelDownloadInfo &info) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    int32_t GetInstallInfo(const std::string &modelName, ModelDownloadInfo &modelInfo) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    int32_t Cancel(const ModelDownloadInfo& modelInfo) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    int32_t Pause(const ModelDownloadInfo& modelInfo) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    int32_t Resume(const ModelDownloadInfo& modelInfo) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    ErrCode CheckUpdate(ModelDownloadInfo &info, bool &isUpdateAvailable) override
    {
        isUpdateAvailable = true;
        return ERR_OK;
    }
};

int32_t LoadSystemAbilityFailImpl(int32_t systemAbilityId, const sptr<ISystemAbilityLoadCallback> &callback)
{
    return ERR_OK;
}

int32_t LoadSystemAbilitySuccImpl(int32_t systemAbilityId, const sptr<ISystemAbilityLoadCallback> &callback)
{
    return ERR_OK;
}

class ModelStatusCallbackImpl : public ModelStatusCallbackStub {
public:
    ModelStatusCallbackImpl() = default;
    virtual ~ModelStatusCallbackImpl() = default;

    ErrCode OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        return ERR_OK;
    }

    DECLARE_INTERFACE_DESCRIPTOR(u"OHOS.ModelManagerService.IModelStatusCallback");
};

// Business callback that counts the notifications received with E_OK.
class RecordingStatusCallback : public ModelStatusCallbackImpl {
public:
    uint32_t notifyCount_ = 0;

    ErrCode OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        if (error == static_cast<int32_t>(MMSError::E_OK)) {
            notifyCount_++;
        }
        return ERR_OK;
    }
};

// Business callback that calls back into the SDK from inside the notification,
// on the thread that delivers it.
class ReentrantStatusCallback : public ModelStatusCallbackImpl {
public:
    MMSClient *client_ = nullptr;
    uint32_t notifyCount_ = 0;
    int32_t downloadRet_ = static_cast<int32_t>(MMSError::E_OK);
    int32_t unregisterRet_ = static_cast<int32_t>(MMSError::E_OK);

    ErrCode OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        if (error != static_cast<int32_t>(MMSError::E_OK) || client_ == nullptr) {
            return ERR_OK;
        }
        notifyCount_++;
        // Both calls lock MMSClient::mutex_ and MmsModelStatusCallback::mutex_
        // again; the second one also changes the registered set the update
        // check iterates over.
        downloadRet_ = client_->Download(info);
        unregisterRet_ = client_->UnregisterStatusCallback(info);
        return ERR_OK;
    }
};

/**
 * @tc.name: TestMMSManager001
 * @tc.desc: test MMSManager LoadSystemAbility
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, TestMMSManager001, TestSize.Level1)
{
    NiceMock<SystemAbilityManagerMock> mock;
    EXPECT_CALL(mock, CheckSystemAbility).WillRepeatedly(testing::Return(nullptr));
    EXPECT_CALL(mock, LoadSystemAbility).WillRepeatedly(LoadSystemAbilityFailImpl);

    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    EXPECT_EQ(proxy, nullptr);
}

/**
 * @tc.name: TestMMSManager002
 * @tc.desc: test MMSManager LoadSystemAbility
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, TestMMSManager002, TestSize.Level1)
{
    NiceMock<SystemAbilityManagerMock> mock;
    EXPECT_CALL(mock, CheckSystemAbility).WillRepeatedly(testing::Return(nullptr));
    EXPECT_CALL(mock, LoadSystemAbility).WillRepeatedly(LoadSystemAbilityFailImpl);

    MMSManager::GetInstance().OnRemoteSvrDied(nullptr);
    auto proxy = MMSManager::GetInstance().GetMMSProxy();
    EXPECT_EQ(proxy, nullptr);
}

/**
 * @tc.name: Test invalid modelName
 * @tc.desc: Test for MMSClient API.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates Invalid Param.
 */
HWTEST_F(MmsSdkMockTest, InvalidModelNameTest001, TestSize.Level1)
{
    MMS_LOGI("start InvalidModelNameTest001");
    ModelDownloadInfo modelInfo;
    bool isUpdateAvailable = false;
    int32_t ret = MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_FALSE(isUpdateAvailable);

    sptr<IModelStatusCallback> statusCallback = new ModelStatusCallbackImpl();
    ret = MMSClient::GetInstance().RegisterStatusCallback(modelInfo, statusCallback);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    ret = MMSClient::GetInstance().Download(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    ret = MMSClient::GetInstance().Cancel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    ret = MMSClient::GetInstance().Pause(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    ret = MMSClient::GetInstance().GetInstallInfo("", modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    ret = MMSClient::GetInstance().DownloadByCaller(modelInfo, 1000, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}


/**
 * @tc.name: Test valid modelName
 * @tc.desc: Test for MMSClient API.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates Invalid Param.
 */
HWTEST_F(MmsSdkMockTest, ValidModelNameTest001, TestSize.Level1)
{
    MMS_LOGI("start ValidModelNameTest001");
    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);

    sptr<IModelStatusCallback> statusCallback = new ModelStatusCallbackImpl();
    int32_t ret = MMSClient::GetInstance().RegisterStatusCallback(modelInfo, statusCallback);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    ret = MMSClient::GetInstance().RegisterStatusCallback(modelInfo, nullptr);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    ret = MMSClient::GetInstance().RegisterStatusCallback(modelInfo, statusCallback);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    ret = MMSClient::GetInstance().Download(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    ret = MMSClient::GetInstance().Cancel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    ret = MMSClient::GetInstance().Pause(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    ret = MMSClient::GetInstance().GetInstallInfo(MSDP_BERT_NAME, modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    ret = MMSClient::GetInstance().DownloadByCaller(modelInfo, 1000, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));
}

/**
 * @tc.name: UnregisterStatusCallbackTest001
 * @tc.desc: Test UnregisterStatusCallback input validation and local cleanup (no proxy needed).
 * @tc.type: FUNC
 * @tc.require: UnregisterStatusCallback validates params and removes the local callback entry.
 */
HWTEST_F(MmsSdkMockTest, UnregisterStatusCallbackTest001, TestSize.Level1)
{
    MMS_LOGI("start UnregisterStatusCallbackTest001");

    // Empty modelName returns E_INVALID_PARAM (no proxy interaction required).
    ModelDownloadInfo emptyInfo("");
    int32_t ret = MMSClient::GetInstance().UnregisterStatusCallback(emptyInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    // Unregister a model that was never registered: succeeds idempotently.
    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);
    ret = MMSClient::GetInstance().UnregisterStatusCallback(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    // Unregister the same model again: still idempotent.
    ret = MMSClient::GetInstance().UnregisterStatusCallback(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    MMS_LOGI("end UnregisterStatusCallbackTest001");
}

// ==================== Branch Coverage Additions ====================

/**
 * @tc.name: ConfigurableMmsStub
 * @tc.desc: Local stub with per-method configurable return codes used by the
 *           added branch coverage cases. Kept local to this file so the
 *           shared fixtures above are not modified.
 * @tc.type: FUNC
 */
class ConfigurableMmsStub : public IRemoteStub<IModelManagerService> {
public:
    int OnRemoteRequest(uint32_t code, MessageParcel &data, MessageParcel &reply,
        MessageOption &option) override
    {
        (void)code;
        (void)data;
        (void)reply;
        (void)option;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    int32_t CheckUpdate(ModelDownloadInfo &info, bool &funcResult) override
    {
        (void)info;
        checkUpdateCalls_++;
        funcResult = checkUpdateResult_;
        return checkUpdateRet_;
    }

    int32_t RegisterStatusCallback(const ModelDownloadInfo &info,
        const sptr<IModelStatusCallback> &statusCallback) override
    {
        (void)info;
        (void)statusCallback;
        return registerRet_;
    }

    int32_t UnregisterStatusCallback(const ModelDownloadInfo &info) override
    {
        (void)info;
        return unregisterRet_;
    }

    int32_t GetInstallInfo(const std::string &modelName, ModelDownloadInfo &modelInfo) override
    {
        (void)modelName;
        (void)modelInfo;
        return getInstallRet_;
    }

    int32_t Download(const ModelDownloadInfo &info) override
    {
        (void)info;
        downloadCalls_++;
        return downloadRet_;
    }

    int32_t DownloadByCaller(const ModelDownloadInfo &info, int32_t callerPid,
        uint32_t callerTokenId) override
    {
        (void)info;
        (void)callerPid;
        (void)callerTokenId;
        return downloadByCallerRet_;
    }

    int32_t Cancel(const ModelDownloadInfo &info) override
    {
        (void)info;
        return cancelRet_;
    }

    int32_t Pause(const ModelDownloadInfo &info) override
    {
        (void)info;
        return pauseRet_;
    }

    int32_t Resume(const ModelDownloadInfo &info) override
    {
        (void)info;
        return resumeRet_;
    }

    int32_t DownloadByAuth(const ModelDownloadInfo &info, int32_t authResult) override
    {
        (void)info;
        downloadByAuthCalls_++;
        lastAuthResult_ = authResult;
        return downloadByAuthRet_;
    }

    int32_t ReportModelUsage(const std::string &modelName) override
    {
        (void)modelName;
        return usageRet_;
    }

    int32_t LoadModel(const std::string &modelName, const MmsModelRuntimeConfig &config) override
    {
        (void)modelName;
        (void)config;
        return loadRet_;
    }

    int32_t RunModel(const std::string &modelName, const std::vector<std::vector<uint8_t>> &input,
        std::vector<std::vector<float>> &output) override
    {
        (void)modelName;
        (void)input;
        (void)output;
        return runRet_;
    }

    int32_t RunModel(const std::string &modelName, int inputFd, int32_t inputSize,
        int outputFd, int32_t outputSize) override
    {
        (void)modelName;
        (void)inputFd;
        (void)inputSize;
        (void)outputFd;
        (void)outputSize;
        return runRet_;
    }

    int32_t UnloadModel(const std::string &modelName) override
    {
        (void)modelName;
        return unloadRet_;
    }

    int32_t checkUpdateRet_ = static_cast<int32_t>(MMSError::E_OK);
    bool checkUpdateResult_ = false;
    uint32_t checkUpdateCalls_ = 0;
    int32_t registerRet_ = static_cast<int32_t>(MMSError::E_OK);
    uint32_t downloadByAuthCalls_ = 0;
    uint32_t downloadCalls_ = 0;
    int32_t lastAuthResult_ = -1;
    int32_t unregisterRet_ = static_cast<int32_t>(MMSError::E_OK);
    int32_t getInstallRet_ = static_cast<int32_t>(MMSError::E_OK);
    int32_t downloadRet_ = static_cast<int32_t>(MMSError::E_OK);
    int32_t downloadByCallerRet_ = static_cast<int32_t>(MMSError::E_OK);
    int32_t cancelRet_ = static_cast<int32_t>(MMSError::E_OK);
    int32_t pauseRet_ = static_cast<int32_t>(MMSError::E_OK);
    int32_t resumeRet_ = static_cast<int32_t>(MMSError::E_OK);
    int32_t downloadByAuthRet_ = static_cast<int32_t>(MMSError::E_OK);
    int32_t usageRet_ = static_cast<int32_t>(MMSError::E_OK);
    int32_t loadRet_ = static_cast<int32_t>(MMSError::E_OK);
    int32_t runRet_ = static_cast<int32_t>(MMSError::E_OK);
    int32_t unloadRet_ = static_cast<int32_t>(MMSError::E_OK);
};

/**
 * @tc.name: MMSClient_EmptyModelName_AllApis
 * @tc.desc: Every MMSClient API rejects an empty model name with E_INVALID_PARAM,
 *           covering the early-return branch of Resume/DownloadByAuth/Unregister as well.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_EmptyModelName_AllApis, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    ModelDownloadInfo info;
    bool isUpdateAvailable = false;
    sptr<IModelStatusCallback> statusCallback = new ModelStatusCallbackImpl();

    EXPECT_EQ(client.CheckUpdate(info, isUpdateAvailable), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.RegisterStatusCallback(info, statusCallback),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.UnregisterStatusCallback(info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.Download(info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.DownloadByCaller(info, 1, 0), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.Cancel(info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.Pause(info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.Resume(info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.DownloadByAuth(info, DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.GetInstallInfo("", info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: MMSClient_RegisterSdkCallback_NullModelCallback
 * @tc.desc: RegisterSdkCallback returns E_NULL_POINTER when the internal model callback is null.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_RegisterSdkCallback_NullModelCallback, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    sptr<MmsModelStatusCallback> saved = client.mmsModelCallback_;
    client.mmsModelCallback_ = nullptr;

    ModelDownloadInfo info(MSDP_BERT_NAME);
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    EXPECT_EQ(client.RegisterSdkCallback(info, stub), static_cast<int32_t>(MMSError::E_NULL_POINTER));

    client.mmsModelCallback_ = saved;
}

/**
 * @tc.name: MMSClient_RegisterStatusCallback_NullModelCallback
 * @tc.desc: RegisterStatusCallback returns E_NULL_POINTER when the internal model callback is null.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_RegisterStatusCallback_NullModelCallback, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    sptr<MmsModelStatusCallback> saved = client.mmsModelCallback_;
    client.mmsModelCallback_ = nullptr;

    ModelDownloadInfo info(MSDP_BERT_NAME);
    sptr<IModelStatusCallback> statusCallback = new ModelStatusCallbackImpl();
    EXPECT_EQ(client.RegisterStatusCallback(info, statusCallback),
        static_cast<int32_t>(MMSError::E_NULL_POINTER));

    client.mmsModelCallback_ = saved;
}

/**
 * @tc.name: MMSClient_RegisterStatusCallback_ProxyError
 * @tc.desc: RegisterStatusCallback propagates the proxy error when the registration IPC fails.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_RegisterStatusCallback_ProxyError, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();

    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    stub->registerRet_ = static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    manager.mmsProxy_ = stub;

    ModelDownloadInfo info(MSDP_BERT_NAME);
    sptr<IModelStatusCallback> statusCallback = new ModelStatusCallbackImpl();
    EXPECT_EQ(client.RegisterStatusCallback(info, statusCallback),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    // The model is kept in the auto update check; clean it up through the client API.
    EXPECT_EQ(client.UnregisterStatusCallback(info), static_cast<int32_t>(MMSError::E_OK));
    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSClient_RegisterStatusCallback_Success
 * @tc.desc: RegisterStatusCallback returns E_OK when the proxy registers the callback successfully.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_RegisterStatusCallback_Success, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();

    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;

    ModelDownloadInfo info(MSDP_BERT_NAME);
    sptr<IModelStatusCallback> statusCallback = new ModelStatusCallbackImpl();
    EXPECT_EQ(client.RegisterStatusCallback(info, statusCallback), static_cast<int32_t>(MMSError::E_OK));

    // Registering a callback also puts the model into the 12-hour auto update check.
    // The timer itself is not started here: this suite replaces the system ability
    // manager with a mock, so the time service is unreachable (MmsScheduledTimerTest
    // covers the timer).
    EXPECT_EQ(client.registeredModels_.count(MSDP_BERT_NAME), 1u);

    // Unregistering the last callback removes it again.
    EXPECT_EQ(client.UnregisterStatusCallback(info), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(client.registeredModels_.empty());
    EXPECT_FALSE(client.isAutoCheckRunning_);
    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSClient_RunUpdateChecker_NotifiesAvailableUpdates
 * @tc.desc: the auto update check calls CheckUpdate for every registered model and notifies the
 *           business callback only when an update is available; the last unregister stops the timer.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_RunUpdateChecker_NotifiesAvailableUpdates, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;
    stub->checkUpdateResult_ = true;
    const std::string otherModel = "msdp_bert_auto_check_other";
    ModelDownloadInfo info(MSDP_BERT_NAME);
    ModelDownloadInfo otherInfo(otherModel);
    sptr<RecordingStatusCallback> callback = new RecordingStatusCallback();
    sptr<RecordingStatusCallback> otherCallback = new RecordingStatusCallback();
    sptr<IModelStatusCallback> statusCallback = callback;
    sptr<IModelStatusCallback> otherStatusCallback = otherCallback;
    ASSERT_EQ(client.RegisterStatusCallback(info, statusCallback), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(client.RegisterStatusCallback(otherInfo, otherStatusCallback), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(client.registeredModels_.size(), 2u);

    // An update is available for both models: both callbacks are notified.
    client.RunUpdateChecker();
    EXPECT_EQ(stub->checkUpdateCalls_, 2u);
    EXPECT_EQ(callback->notifyCount_, 1u);
    EXPECT_EQ(otherCallback->notifyCount_, 1u);
    EXPECT_FALSE(client.isAutoCheckRunning_);

    // No update available: checked again, nothing reported.
    stub->checkUpdateResult_ = false;
    client.RunUpdateChecker();
    EXPECT_EQ(stub->checkUpdateCalls_, 4u);
    EXPECT_EQ(callback->notifyCount_, 1u);

    // CheckUpdate fails: the model is skipped and nothing is reported.
    stub->checkUpdateRet_ = static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    stub->checkUpdateResult_ = true;
    client.RunUpdateChecker();
    EXPECT_EQ(stub->checkUpdateCalls_, 6u);
    EXPECT_EQ(callback->notifyCount_, 1u);
    EXPECT_EQ(otherCallback->notifyCount_, 1u);

    // One registered model left: it is still checked.
    stub->unregisterRet_ = static_cast<int32_t>(MMSError::E_OK);
    EXPECT_EQ(client.UnregisterStatusCallback(info), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(client.registeredModels_.size(), 1u);
    EXPECT_EQ(client.registeredModels_.count(otherModel), 1u);

    // The last one is removed, and a late timer callback neither checks nor restarts.
    EXPECT_EQ(client.UnregisterStatusCallback(otherInfo), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(client.registeredModels_.empty());
    client.RunUpdateChecker();
    EXPECT_EQ(stub->checkUpdateCalls_, 6u);
    EXPECT_FALSE(client.isAutoCheckRunning_);
    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSClient_RunUpdateChecker_CallbackMayReenterSdk
 * @tc.desc: the business callback is notified without holding MMSClient::mutex_ or
 *           MmsModelStatusCallback::mutex_: calling Download and UnregisterStatusCallback from inside the
 *           callback, on the thread that delivers it, does not deadlock.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_RunUpdateChecker_CallbackMayReenterSdk, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;
    stub->checkUpdateResult_ = true;
    // The download is rejected by the stub, so the call stays away from the account service.
    stub->downloadRet_ = static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    stub->unregisterRet_ = static_cast<int32_t>(MMSError::E_OK);
    ModelDownloadInfo info("msdp_bert_reentrant_check");
    sptr<ReentrantStatusCallback> callback = new ReentrantStatusCallback();
    callback->client_ = &client;
    sptr<IModelStatusCallback> statusCallback = callback;
    ASSERT_EQ(client.RegisterStatusCallback(info, statusCallback), static_cast<int32_t>(MMSError::E_OK));

    client.RunUpdateChecker();
    EXPECT_EQ(callback->notifyCount_, 1u);
    EXPECT_EQ(callback->downloadRet_, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(callback->unregisterRet_, static_cast<int32_t>(MMSError::E_OK));
    // The callback unregistered itself during the check: nothing is left to check or to time.
    EXPECT_TRUE(client.registeredModels_.empty());
    EXPECT_FALSE(client.isAutoCheckRunning_);
    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSClient_UnregisterStatusCallback_NullModelCallback
 * @tc.desc: UnregisterStatusCallback returns E_NULL_POINTER when the internal model callback is null.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_UnregisterStatusCallback_NullModelCallback, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    sptr<MmsModelStatusCallback> saved = client.mmsModelCallback_;
    client.mmsModelCallback_ = nullptr;

    ModelDownloadInfo info(MSDP_BERT_NAME);
    EXPECT_EQ(client.UnregisterStatusCallback(info), static_cast<int32_t>(MMSError::E_NULL_POINTER));

    client.mmsModelCallback_ = saved;
}

/**
 * @tc.name: MMSClient_UnregisterStatusCallback_ProxyNotNull
 * @tc.desc: UnregisterStatusCallback forwards the unregister request to a live proxy and returns E_OK.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_UnregisterStatusCallback_ProxyNotNull, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();

    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;

    ModelDownloadInfo info(MSDP_BERT_NAME);
    EXPECT_EQ(client.UnregisterStatusCallback(info), static_cast<int32_t>(MMSError::E_OK));

    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSClient_UnregisterStatusCallback_ProxyNull
 * @tc.desc: UnregisterStatusCallback treats a null proxy as success (idempotent local cleanup).
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_UnregisterStatusCallback_ProxyNull, TestSize.Level1)
{
    NiceMock<SystemAbilityManagerMock> mock;
    EXPECT_CALL(mock, CheckSystemAbility).WillRepeatedly(testing::Return(nullptr));
    EXPECT_CALL(mock, LoadSystemAbility).WillRepeatedly(LoadSystemAbilityFailImpl);

    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;

    ModelDownloadInfo info(MSDP_BERT_NAME);
    EXPECT_EQ(client.UnregisterStatusCallback(info), static_cast<int32_t>(MMSError::E_OK));

    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSClient_CheckUpdate_ProxyErrorAndSuccess
 * @tc.desc: CheckUpdate returns E_OK on success and propagates the proxy error otherwise.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_CheckUpdate_ProxyErrorAndSuccess, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;

    ModelDownloadInfo info(MSDP_BERT_NAME);
    bool isUpdateAvailable = false;
    stub->checkUpdateRet_ = static_cast<int32_t>(MMSError::E_OK);
    stub->checkUpdateResult_ = true;
    EXPECT_EQ(client.CheckUpdate(info, isUpdateAvailable), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(isUpdateAvailable);

    stub->checkUpdateRet_ = static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    EXPECT_EQ(client.CheckUpdate(info, isUpdateAvailable), static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSClient_GetInstallInfo_ProxyErrorAndSuccess
 * @tc.desc: GetInstallInfo returns E_OK on success and propagates the proxy error otherwise.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_GetInstallInfo_ProxyErrorAndSuccess, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;

    ModelDownloadInfo info;
    stub->getInstallRet_ = static_cast<int32_t>(MMSError::E_OK);
    EXPECT_EQ(client.GetInstallInfo(MSDP_BERT_NAME, info), static_cast<int32_t>(MMSError::E_OK));

    stub->getInstallRet_ = static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    EXPECT_EQ(client.GetInstallInfo(MSDP_BERT_NAME, info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSClient_Download_ProxyErrorAndSuccess
 * @tc.desc: Download registers the sdk callback, returns E_OK on success and propagates the
 *           proxy download error otherwise.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_Download_ProxyErrorAndSuccess, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;
    ModelDownloadInfo info(MSDP_BERT_NAME);

    // The success path starts async work that is not safe without a real service;
    // it is intentionally not exercised here.

    stub->downloadRet_ = static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    EXPECT_EQ(client.Download(info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSClient_DownloadByCaller_RegisterErrorAndSuccess
 * @tc.desc: DownloadByCaller propagates the register-callback error and the download error,
 *           and returns E_OK on success.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_DownloadByCaller_RegisterErrorAndSuccess, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;
    ModelDownloadInfo info(MSDP_BERT_NAME);

    stub->registerRet_ = static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    EXPECT_EQ(client.DownloadByCaller(info, 1, 0), static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    stub->registerRet_ = static_cast<int32_t>(MMSError::E_OK);
    stub->downloadByCallerRet_ = static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    EXPECT_EQ(client.DownloadByCaller(info, 1, 0), static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    // The success path starts async work that is not safe without a real service;
    // it is intentionally not exercised here.

    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSClient_Cancel_ProxyErrorAndSuccess
 * @tc.desc: Cancel returns E_OK on success and propagates the proxy error otherwise.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_Cancel_ProxyErrorAndSuccess, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;
    ModelDownloadInfo info(MSDP_BERT_NAME);

    // The success path starts async work that is not safe without a real service;
    // it is intentionally not exercised here.

    stub->cancelRet_ = static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    EXPECT_EQ(client.Cancel(info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSClient_Pause_ProxyErrorAndSuccess
 * @tc.desc: Pause returns E_OK on success and propagates the proxy error otherwise.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_Pause_ProxyErrorAndSuccess, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;
    ModelDownloadInfo info(MSDP_BERT_NAME);

    // The success path starts async work that is not safe without a real service;
    // it is intentionally not exercised here.

    stub->pauseRet_ = static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    EXPECT_EQ(client.Pause(info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSClient_Resume_ProxyErrorAndSuccess
 * @tc.desc: Resume returns E_OK on success and propagates the proxy error otherwise.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_Resume_ProxyErrorAndSuccess, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;
    ModelDownloadInfo info(MSDP_BERT_NAME);

    // The success path starts async work that is not safe without a real service;
    // it is intentionally not exercised here.

    stub->resumeRet_ = static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    EXPECT_EQ(client.Resume(info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSClient_DownloadByAuth_ProxyErrorAndSuccess
 * @tc.desc: DownloadByAuth returns E_OK on success and propagates the proxy error otherwise.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_DownloadByAuth_ProxyErrorAndSuccess, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;
    ModelDownloadInfo info(MSDP_BERT_NAME);

    // The success path starts async work that is not safe without a real service;
    // it is intentionally not exercised here.

    stub->downloadByAuthRet_ = static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    EXPECT_EQ(client.DownloadByAuth(info, DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSManager_ResetMmsProxy_WithProxyNullCallback
 * @tc.desc: ResetMmsProxy clears a live proxy and skips the null death callback.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSManager_ResetMmsProxy_WithProxyNullCallback, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;
    manager.callback_ = nullptr;
    manager.ResetMmsProxy(nullptr);
    EXPECT_EQ(manager.mmsProxy_, nullptr);
}

/**
 * @tc.name: MMSManager_ResetMmsProxy_WithProxyAndCallback
 * @tc.desc: ResetMmsProxy invokes the registered death callback when a proxy is reset.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSManager_ResetMmsProxy_WithProxyAndCallback, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;
    bool callbackCalled = false;
    manager.callback_ = [&callbackCalled]() { callbackCalled = true; };
    manager.ResetMmsProxy(nullptr);
    EXPECT_TRUE(callbackCalled);
    EXPECT_EQ(manager.mmsProxy_, nullptr);
    manager.callback_ = nullptr;
}

/**
 * @tc.name: MMSManager_ResetMmsProxy_RemoteMismatch
 * @tc.desc: ResetMmsProxy refuses to reset when the given remote object differs from the proxy.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSManager_ResetMmsProxy_RemoteMismatch, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    sptr<ConfigurableMmsStub> other = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;
    manager.callback_ = nullptr;
    sptr<IRemoteObject> remote = other;
    manager.ResetMmsProxy(remote);
    // Proxy must be preserved because the remote object is not the current proxy.
    EXPECT_NE(manager.mmsProxy_, nullptr);
    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSManager_ResumeTriggerDownloads_ProxyNotNull
 * @tc.desc: ResumeTriggerDownloads returns immediately when a live proxy exists.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSManager_ResumeTriggerDownloads_ProxyNotNull, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;
    manager.downloadInfo_.clear();

    ASSERT_NO_FATAL_FAILURE(manager.ResumeTriggerDownloads("network"));
    EXPECT_NE(manager.mmsProxy_, nullptr);

    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSManager_SubscribeMmsStatusEvent_SubscribeFail
 * @tc.desc: SubscribeMmsStatusEvent keeps isSubscribeSa_ false when the subscribe call fails.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSManager_SubscribeMmsStatusEvent_SubscribeFail, TestSize.Level1)
{
    NiceMock<SystemAbilityManagerMock> mock;
    EXPECT_CALL(mock, SubscribeSystemAbility).WillRepeatedly(testing::Return(-1));

    MMSManager& manager = MMSManager::GetInstance();
    manager.isSubscribeSa_.store(false);

    ASSERT_NO_FATAL_FAILURE(manager.SubscribeMmsStatusEvent());
    EXPECT_FALSE(manager.isSubscribeSa_.load());

    manager.isSubscribeSa_.store(false);
}

/**
 * @tc.name: MMSManager_GetMMSProxy_CheckSystemAbilityHit
 * @tc.desc: GetMMSProxy takes the CheckSystemAbility-hit branch when the SA is already running.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSManager_GetMMSProxy_CheckSystemAbilityHit, TestSize.Level1)
{
    NiceMock<SystemAbilityManagerMock> mock;
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    EXPECT_CALL(mock, CheckSystemAbility).WillRepeatedly(testing::Return(stub));
    EXPECT_CALL(mock, SubscribeSystemAbility).WillRepeatedly(testing::Return(0));

    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.isSubscribeSa_.store(false);

    auto proxy = manager.GetMMSProxy();
    (void)proxy;

    manager.mmsProxy_ = nullptr;
    manager.isSubscribeSa_.store(false);
}

/**
 * @tc.name: MMSManager_LoadSystemAbilitySuccess_NonNull
 * @tc.desc: LoadSystemAbilitySuccess handles a non-null remote object.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSManager_LoadSystemAbilitySuccess_NonNull, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();

    ASSERT_NO_FATAL_FAILURE(manager.LoadSystemAbilitySuccess(stub));

    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSManager_LoadSystemAbilitySuccess_NullRemote
 * @tc.desc: LoadSystemAbilitySuccess returns early when the remote object is null.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSManager_LoadSystemAbilitySuccess_NullRemote, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    sptr<IRemoteObject> nullRemote;

    ASSERT_NO_FATAL_FAILURE(manager.LoadSystemAbilitySuccess(nullRemote));
    EXPECT_EQ(manager.mmsProxy_, nullptr);
}

/**
 * @tc.name: MMSManager_LoadSystemAbilitySuccess_UncastableRemote
 * @tc.desc: A non-null remote object that cannot be cast to IModelManagerService makes
 *           LoadSystemAbilitySuccess log the failure and leave mmsProxy_ null.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSManager_LoadSystemAbilitySuccess_UncastableRemote, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    sptr<IRemoteObject> raw = sptr<IPCObjectStub>::MakeSptr(u"mms_sdk_uncastable_stub");

    ASSERT_NO_FATAL_FAILURE(manager.LoadSystemAbilitySuccess(raw));
    EXPECT_EQ(manager.mmsProxy_, nullptr);
}

/**
 * @tc.name: SamgrUtilsSubscribeNullManager001
 * @tc.desc: SubscribeSystemAbility returns E_FAULT when the SystemAbilityManager is unavailable.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, SamgrUtilsSubscribeNullManager001, TestSize.Level1)
{
    SystemAbilityManagerClient::GetInstance().SetSystemAbilityManager(nullptr);
    sptr<SystemAbilityStatusChangeStub> nullCallback = nullptr;
    int32_t ret = SamgrUtils::SubscribeSystemAbility(1, nullCallback);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_FAULT));
    SystemAbilityManagerClient::GetInstance().SetSystemAbilityManager(
        sptr<SystemAbilityManager>::MakeSptr());
}

/**
 * @tc.name: SamgrUtilsSubscribeFailure001
 * @tc.desc: SubscribeSystemAbility maps a non-zero samgr return code to E_FAULT.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, SamgrUtilsSubscribeFailure001, TestSize.Level1)
{
    NiceMock<SystemAbilityManagerMock> mock;
    EXPECT_CALL(mock, SubscribeSystemAbility).WillRepeatedly(testing::Return(-1));
    sptr<SystemAbilityStatusChangeStub> nullCallback = nullptr;
    int32_t ret = SamgrUtils::SubscribeSystemAbility(1, nullCallback);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_FAULT));
}

// ==================== round4 MMSClient success-path coverage ====================
// BLOCKED: the success arms of Download / Cancel / Pause / Resume / DownloadByCaller
// reach MMSManager::SetModelIsTriggerDownload -> MmsCommonEventManager::GetActiveUserId
// -> AccountSA::OsAccountManager::QueryActiveOsAccountIds, which aborts in the UT
// environment (no account service). Those cases were removed. DownloadByAuth and
// ReportModelUsage do not touch the account service and are kept below.

HWTEST_F(MmsSdkMockTest, MMSClient_DownloadByAuth_Success, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;
    ModelDownloadInfo info(MSDP_BERT_NAME);

    stub->downloadByAuthRet_ = static_cast<int32_t>(MMSError::E_OK);
    manager.downloadInfo_.erase(MSDP_BERT_NAME);
    EXPECT_EQ(client.DownloadByAuth(info, DownloadAuthResult::AUTHORIZED_WLAN),
        static_cast<int32_t>(MMSError::E_OK));

    // The auth result is cached and the model is flagged for the SDK resume,
    // which re-sends that result through DownloadByAuth.
    auto it = manager.downloadInfo_.find(MSDP_BERT_NAME);
    ASSERT_NE(it, manager.downloadInfo_.end());
    EXPECT_TRUE(it->second.isAuthDownload);
    EXPECT_EQ(it->second.authResult, DownloadAuthResult::AUTHORIZED_WLAN);
    EXPECT_TRUE(it->second.isTriggerDownload);
    EXPECT_FALSE(it->second.isStoppedByBusiness);

    stub->downloadByAuthCalls_ = 0;
    stub->downloadCalls_ = 0;
    EXPECT_EQ(MMSManager::ResumeDownload(info, it->second.isAuthDownload, it->second.authResult),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(stub->downloadByAuthCalls_, 1u);
    EXPECT_EQ(stub->downloadCalls_, 0u);
    EXPECT_EQ(stub->lastAuthResult_, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED_WLAN));

    // A config-driven download takes the model over: the resume goes through Download again.
    stub->downloadRet_ = static_cast<int32_t>(MMSError::E_OK);
    MMSManager::GetInstance().SetModelIsAuthDownload(info, false);
    EXPECT_FALSE(it->second.isAuthDownload);
    EXPECT_EQ(MMSManager::ResumeDownload(info, it->second.isAuthDownload, it->second.authResult),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(stub->downloadCalls_, 1u);
    EXPECT_EQ(stub->downloadByAuthCalls_, 1u);

    manager.downloadInfo_.erase(MSDP_BERT_NAME);
    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSClient_DownloadByAuth_Denied_NotFlaggedForResume
 * @tc.desc: DownloadByAuth with DENIED returns E_OK but starts no download, so the auth result is
 *           neither cached nor is the model flagged for the SDK resume.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_DownloadByAuth_Denied_NotFlaggedForResume, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;
    ModelDownloadInfo info(MSDP_BERT_NAME);
    manager.downloadInfo_.erase(MSDP_BERT_NAME);

    stub->downloadByAuthRet_ = static_cast<int32_t>(MMSError::E_OK);
    EXPECT_EQ(client.DownloadByAuth(info, DownloadAuthResult::DENIED), static_cast<int32_t>(MMSError::E_OK));

    auto it = manager.downloadInfo_.find(MSDP_BERT_NAME);
    if (it != manager.downloadInfo_.end()) {
        EXPECT_FALSE(it->second.isAuthDownload);
        EXPECT_FALSE(it->second.isTriggerDownload);
    }
    manager.downloadInfo_.erase(MSDP_BERT_NAME);
    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSClient_Pause_ModelNotResumed
 * @tc.desc: after Pause succeeds the model is not flagged for the SDK resume, even when a download
 *           status notification raises the recover flag afterwards.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_Pause_ModelNotResumed, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;
    ModelDownloadInfo info(MSDP_BERT_NAME);
    manager.downloadInfo_.erase(MSDP_BERT_NAME);
    stub->pauseRet_ = static_cast<int32_t>(MMSError::E_OK);

    EXPECT_EQ(client.Pause(info), static_cast<int32_t>(MMSError::E_OK));
    // A late "downloading" notification from the SDK status callback.
    manager.SetModelIsTriggerDownload(info, true);

    auto it = manager.downloadInfo_.find(MSDP_BERT_NAME);
    ASSERT_NE(it, manager.downloadInfo_.end());
    EXPECT_TRUE(it->second.isStoppedByBusiness);
    EXPECT_FALSE(it->second.isTriggerDownload);

    // A new download started by the business clears the mark again.
    manager.SetModelIsAuthDownload(info, false);
    EXPECT_FALSE(it->second.isStoppedByBusiness);
    manager.downloadInfo_.erase(MSDP_BERT_NAME);
    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: MMSClient_DownloadByAuth_DeniedAfterAuthorized_NotResumed
 * @tc.desc: a denial reported after an agreement drops the cached auth result and stops the SDK resume
 *           like Pause does: a later download notification does not raise the recover flag, and a new
 *           agreement enables the resume again.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, MMSClient_DownloadByAuth_DeniedAfterAuthorized_NotResumed, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;
    ModelDownloadInfo info(MSDP_BERT_NAME);
    manager.downloadInfo_.erase(MSDP_BERT_NAME);
    stub->downloadByAuthRet_ = static_cast<int32_t>(MMSError::E_OK);

    EXPECT_EQ(client.DownloadByAuth(info, DownloadAuthResult::AUTHORIZED_WLAN), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(client.DownloadByAuth(info, DownloadAuthResult::DENIED), static_cast<int32_t>(MMSError::E_OK));

    auto it = manager.downloadInfo_.find(MSDP_BERT_NAME);
    ASSERT_NE(it, manager.downloadInfo_.end());
    EXPECT_FALSE(it->second.isAuthDownload);
    EXPECT_EQ(it->second.authResult, DownloadAuthResult::DENIED);
    EXPECT_TRUE(it->second.isStoppedByBusiness);
    EXPECT_FALSE(it->second.isTriggerDownload);
    // A late "downloading" notification of the still running task must not raise the flag.
    manager.SetModelIsTriggerDownload(info, true);
    EXPECT_FALSE(it->second.isTriggerDownload);

    // The user agrees again later: the resume through DownloadByAuth is enabled again.
    EXPECT_EQ(client.DownloadByAuth(info, DownloadAuthResult::AUTHORIZED), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(it->second.isStoppedByBusiness);
    EXPECT_TRUE(it->second.isAuthDownload);
    EXPECT_EQ(it->second.authResult, DownloadAuthResult::AUTHORIZED);
    EXPECT_TRUE(it->second.isTriggerDownload);

    manager.downloadInfo_.erase(MSDP_BERT_NAME);
    manager.mmsProxy_ = nullptr;
}

HWTEST_F(MmsSdkMockTest, MMSClient_DownloadByAuth_RegistersSdkCallback, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;
    ModelDownloadInfo info(MSDP_BERT_NAME);

    // Like the other download entries, the status callback is registered first, and
    // a failed registration stops the request before it is sent.
    stub->registerRet_ = static_cast<int32_t>(MMSError::E_NO_PERMISSION);
    EXPECT_EQ(client.DownloadByAuth(info, DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(MMSError::E_NO_PERMISSION));
    EXPECT_EQ(stub->downloadByAuthCalls_, 0u);

    manager.mmsProxy_ = nullptr;
}

HWTEST_F(MmsSdkMockTest, MMSClient_ReportModelUsage_Branches, TestSize.Level1)
{
    MMSClient& client = MMSClient::GetInstance();
    MMSManager& manager = MMSManager::GetInstance();
    sptr<ConfigurableMmsStub> stub = sptr<ConfigurableMmsStub>::MakeSptr();
    manager.mmsProxy_ = stub;

    // name longer than the telemetry limit is rejected before touching the proxy
    std::string tooLong(MAX_MODEL_NAME_LENGTH + 1, 'm');
    EXPECT_EQ(client.ReportModelUsage(tooLong), static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    // valid name, proxy success
    stub->usageRet_ = static_cast<int32_t>(MMSError::E_OK);
    EXPECT_EQ(client.ReportModelUsage(MSDP_BERT_NAME), static_cast<int32_t>(MMSError::E_OK));

    // valid name, proxy error is propagated
    stub->usageRet_ = static_cast<int32_t>(MMSError::E_FAULT);
    EXPECT_EQ(client.ReportModelUsage(MSDP_BERT_NAME), static_cast<int32_t>(MMSError::E_FAULT));

    manager.mmsProxy_ = nullptr;
}

/**
 * @tc.name: SamgrUtilsGetSystemAbilityNullManager001
 * @tc.desc: GetSystemAbility returns nullptr when the SystemAbilityManager is unavailable.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkMockTest, SamgrUtilsGetSystemAbilityNullManager001, TestSize.Level1)
{
    SystemAbilityManagerClient::GetInstance().SetSystemAbilityManager(nullptr);
    sptr<IRemoteObject> object = SamgrUtils::GetSystemAbility(1);
    EXPECT_EQ(object, nullptr);
    SystemAbilityManagerClient::GetInstance().SetSystemAbilityManager(
        sptr<SystemAbilityManager>::MakeSptr());
}

} // ModelManagerService
} // namespace OHOS