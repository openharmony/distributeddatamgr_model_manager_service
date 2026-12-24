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
#include <gmock/gmock.h>
#include <string>

#include <iremote_proxy.h>

#include "imodel_manager_service.h"
#include "mms_client.h"
#include "mms_error_code.h"
#include "mms_manager.h"
#include "iservice_registry.h"
#include "system_ability_manager_mock.h"

using namespace testing::ext;
using testing::NiceMock;

namespace OHOS {
namespace ModelManagerService {

// gmock proxy installed straight into MMSManager::mmsProxy_ so that
// ReportModelUsage can be driven with a configurable IPC result.
// The two RunModel overloads are implemented manually because gmock does not
// support mocking overloaded virtual methods with MOCK_METHOD.
class ReportUsageProxyMock : public IModelManagerService {
public:
    MOCK_METHOD2(RegisterStatusCallback, ErrCode(const ModelDownloadInfo &info,
        const sptr<IModelStatusCallback> &statusCallback));
    MOCK_METHOD1(UnregisterStatusCallback, ErrCode(const ModelDownloadInfo &modelInfo));
    MOCK_METHOD2(GetInstallInfo, ErrCode(const std::string &modelName, ModelDownloadInfo &modelInfo));
    MOCK_METHOD1(Download, ErrCode(const ModelDownloadInfo &modelInfo));
    MOCK_METHOD3(DownloadByCaller, ErrCode(const ModelDownloadInfo &modelInfo, int32_t callerPid,
        uint32_t callerTokenId));
    MOCK_METHOD1(Cancel, ErrCode(const ModelDownloadInfo &modelInfo));
    MOCK_METHOD1(Pause, ErrCode(const ModelDownloadInfo &modelInfo));
    MOCK_METHOD1(Resume, ErrCode(const ModelDownloadInfo &modelInfo));
    MOCK_METHOD2(CheckUpdate, ErrCode(ModelDownloadInfo &info, bool &isUpdateAvailable));
    MOCK_METHOD1(UnloadModel, ErrCode(const std::string &modelName));
    MOCK_METHOD2(DownloadByAuth, ErrCode(const ModelDownloadInfo &info, int32_t authResult));
    MOCK_METHOD1(ReportModelUsage, ErrCode(const std::string &modelName));
    ErrCode LoadModel(const std::string &modelName, const MmsModelRuntimeConfig &config) override
    {
        (void)modelName;
        (void)config;
        return static_cast<int32_t>(MMSError::E_OK);
    }
    ErrCode RunModel(const std::string &modelName, const std::vector<std::vector<uint8_t>> &input,
        std::vector<std::vector<float>> &output) override
    {
        (void)modelName;
        (void)input;
        (void)output;
        return static_cast<int32_t>(MMSError::E_OK);
    }
    ErrCode RunModel(const std::string &modelName, int inputFd, int32_t inputSize,
        int outputFd, int32_t outputSize) override
    {
        (void)modelName;
        (void)inputFd;
        (void)inputSize;
        (void)outputFd;
        (void)outputSize;
        return static_cast<int32_t>(MMSError::E_OK);
    }
    sptr<IRemoteObject> AsObject() override
    {
        return nullptr;
    }
};

class MmsSdkReportUsageTest : public testing::Test {
public:
    static void SetUpTestCase(void)
    {
        sptr<ISystemAbilityManager> samgr = sptr<SystemAbilityManager>::MakeSptr();
        SystemAbilityManagerClient::GetInstance().SetSystemAbilityManager(samgr);
    }

    static void TearDownTestCase(void)
    {
    }

    void SetUp() override
    {
    }

    void TearDown() override
    {
        // never leak a proxy mock into other cases (e.g. NoProxy001)
        MMSManager::GetInstance().mmsProxy_ = nullptr;
    }
};

HWTEST_F(MmsSdkReportUsageTest, EmptyModelName001, TestSize.Level1)
{
    int32_t ret = MMSClient::GetInstance().ReportModelUsage("");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

HWTEST_F(MmsSdkReportUsageTest, TooLongModelName001, TestSize.Level1)
{
    std::string modelName(MAX_MODEL_NAME_LENGTH + 1, 'a');
    int32_t ret = MMSClient::GetInstance().ReportModelUsage(modelName);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

HWTEST_F(MmsSdkReportUsageTest, NoProxy001, TestSize.Level1)
{
    // The samgr injected in SetUpTestCase is a test trampoline that delegates every
    // call to SystemAbilityManagerMock::GetMock(); constructing the local mock
    // registers it, so both stubbed expectations below take effect: the "no proxy"
    // scene is explicitly driven by the mock, not the environment.
    NiceMock<SystemAbilityManagerMock> mock;
    EXPECT_CALL(mock, CheckSystemAbility).WillRepeatedly(testing::Return(nullptr));
    // Loading fails fast so GetMMSProxySlow returns nullptr immediately instead of
    // waiting out the LoadSystemAbility timeout twice.
    EXPECT_CALL(mock, LoadSystemAbility).WillRepeatedly(testing::Return(1));

    int32_t ret = MMSClient::GetInstance().ReportModelUsage("msdp_bert");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));
}

// ==================== Branch Coverage Additions ====================
// These cases exercise the MMSClient branches that the existing client targets do
// not reach. Private members are reachable because the target is built with
// -fno-access-control.

namespace {
const std::string REPORT_TEST_MODEL_NAME = "msdp_bert";
}  // namespace

/**
 * @tc.name: ReportUsageConfigurableMmsStub
 * @tc.desc: Local IPC stub with per-method configurable return codes so each
 *           MMSClient branch under test is driven by the test itself instead
 *           of the environment. Kept local to this file.
 * @tc.type: FUNC
 */
class ReportUsageConfigurableMmsStub : public IRemoteStub<IModelManagerService> {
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

    ErrCode CheckUpdate(ModelDownloadInfo &info, bool &funcResult) override
    {
        (void)info;
        checkUpdateCallCount_++;
        funcResult = checkUpdateResult_;
        return checkUpdateRet_;
    }

    ErrCode RegisterStatusCallback(const ModelDownloadInfo &info,
        const sptr<IModelStatusCallback> &statusCallback) override
    {
        (void)info;
        (void)statusCallback;
        registerCallCount_++;
        return registerRet_;
    }

    ErrCode UnregisterStatusCallback(const ModelDownloadInfo &info) override
    {
        (void)info;
        unregisterCallCount_++;
        return unregisterRet_;
    }

    ErrCode GetInstallInfo(const std::string &modelName, ModelDownloadInfo &modelInfo) override
    {
        (void)modelName;
        (void)modelInfo;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    ErrCode Download(const ModelDownloadInfo &info) override
    {
        (void)info;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    ErrCode DownloadByCaller(const ModelDownloadInfo &info, int32_t callerPid,
        uint32_t callerTokenId) override
    {
        (void)info;
        (void)callerPid;
        (void)callerTokenId;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    ErrCode Cancel(const ModelDownloadInfo &info) override
    {
        (void)info;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    ErrCode Pause(const ModelDownloadInfo &info) override
    {
        (void)info;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    ErrCode Resume(const ModelDownloadInfo &info) override
    {
        (void)info;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    ErrCode DownloadByAuth(const ModelDownloadInfo &info, int32_t authResult) override
    {
        (void)info;
        (void)authResult;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    ErrCode LoadModel(const std::string &modelName, const MmsModelRuntimeConfig &config) override
    {
        (void)modelName;
        (void)config;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    ErrCode RunModel(const std::string &modelName, const std::vector<std::vector<uint8_t>> &input,
        std::vector<std::vector<float>> &output) override
    {
        (void)modelName;
        (void)input;
        (void)output;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    ErrCode RunModel(const std::string &modelName, int inputFd, int32_t inputSize,
        int outputFd, int32_t outputSize) override
    {
        (void)modelName;
        (void)inputFd;
        (void)inputSize;
        (void)outputFd;
        (void)outputSize;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    ErrCode UnloadModel(const std::string &modelName) override
    {
        (void)modelName;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    ErrCode ReportModelUsage(const std::string &modelName) override
    {
        (void)modelName;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    int32_t checkUpdateRet_ = static_cast<int32_t>(MMSError::E_OK);
    bool checkUpdateResult_ = false;
    int32_t checkUpdateCallCount_ = 0;
    int32_t registerRet_ = static_cast<int32_t>(MMSError::E_OK);
    int32_t registerCallCount_ = 0;
    int32_t unregisterRet_ = static_cast<int32_t>(MMSError::E_OK);
    int32_t unregisterCallCount_ = 0;
};

/**
 * @tc.name: CountingStatusCallbackStub
 * @tc.desc: Callback stub that records OnModelStatusChanged invocations so the
 *           auto-check notify branch can be observed directly.
 * @tc.type: FUNC
 */
class CountingStatusCallbackStub : public ModelStatusCallbackStub {
public:
    CountingStatusCallbackStub() = default;
    ~CountingStatusCallbackStub() = default;

    int32_t OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        callCount_++;
        lastError_ = error;
        lastName_ = info.GetName();
        return ERR_OK;
    }

    DECLARE_INTERFACE_DESCRIPTOR(u"OHOS.ModelManagerService.IModelStatusCallback");

    int32_t callCount_ = 0;
    int32_t lastError_ = -1;
    std::string lastName_;
};

/**
 * @tc.name: MMSClient_AllApis_RejectEmptyModelName
 * @tc.desc: Every MMSClient deployment API returns E_INVALID_PARAM when the model
 *           name is empty, hitting each early-return guard before any IPC happens.
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkReportUsageTest, MMSClient_AllApis_RejectEmptyModelName001, TestSize.Level1)
{
    MMSClient &client = MMSClient::GetInstance();
    ModelDownloadInfo info;  // default-constructed: empty model name
    // 初始化为 false：空名校验提前返回时不触碰出参，若被置 true 则说明泄漏
    bool isUpdateAvailable = false;

    EXPECT_EQ(client.CheckUpdate(info, isUpdateAvailable), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.RegisterStatusCallback(info, nullptr), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.UnregisterStatusCallback(info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.GetInstallInfo("", info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.Download(info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.DownloadByCaller(info, 1, 0), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.Cancel(info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.Pause(info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.Resume(info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.DownloadByAuth(info, DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(client.ReportModelUsage(""), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    // CheckUpdate must not have touched the out flag before validating the name.
    EXPECT_FALSE(isUpdateAvailable);
}
/**
 * @tc.name: ReportModelUsageSuccess001
 * @tc.desc: With a live proxy returning E_OK the client returns E_OK, including a boundary-length name
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkReportUsageTest, ReportModelUsageSuccess001, TestSize.Level1)
{
    ReportUsageProxyMock *mockProxy = new ReportUsageProxyMock();
    MMSManager::GetInstance().mmsProxy_ = mockProxy;
    EXPECT_CALL(*mockProxy, ReportModelUsage(testing::_))
        .WillRepeatedly(testing::Return(static_cast<int32_t>(MMSError::E_OK)));

    EXPECT_EQ(MMSClient::GetInstance().ReportModelUsage("msdp_bert"),
              static_cast<int32_t>(MMSError::E_OK));

    // a 256-byte name is exactly at the legal limit and must reach the proxy
    std::string maxName(MAX_MODEL_NAME_LENGTH, 'a');
    EXPECT_EQ(MMSClient::GetInstance().ReportModelUsage(maxName),
              static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ReportModelUsageProxyError001
 * @tc.desc: The client passes the proxy business error codes through unchanged
 * @tc.type: FUNC
 */
HWTEST_F(MmsSdkReportUsageTest, ReportModelUsageProxyError001, TestSize.Level1)
{
    ReportUsageProxyMock *mockProxy = new ReportUsageProxyMock();
    MMSManager::GetInstance().mmsProxy_ = mockProxy;

    EXPECT_CALL(*mockProxy, ReportModelUsage(testing::_))
        .WillOnce(testing::Return(static_cast<int32_t>(MMSError::E_NO_PERMISSION)))
        .WillOnce(testing::Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)))
        .WillOnce(testing::Return(static_cast<int32_t>(MMSError::E_FAULT)));

    EXPECT_EQ(MMSClient::GetInstance().ReportModelUsage("msdp_bert"),
              static_cast<int32_t>(MMSError::E_NO_PERMISSION));
    EXPECT_EQ(MMSClient::GetInstance().ReportModelUsage("msdp_bert"),
              static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND));
    EXPECT_EQ(MMSClient::GetInstance().ReportModelUsage("msdp_bert"),
              static_cast<int32_t>(MMSError::E_FAULT));
}

}  // namespace ModelManagerService
}  // namespace OHOS
