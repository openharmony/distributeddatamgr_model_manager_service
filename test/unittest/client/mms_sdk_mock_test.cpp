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
#include <thread>
#include <iremote_proxy.h>

#include "mms_client.h"
#include "model_manager_service_proxy.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "mms_manager.h"
#include "iservice_registry.h"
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

class ModelManagerServiceStub : public IRemoteStub<IModelManagerService> {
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

} // ModelManagerService
} // namespace OHOS