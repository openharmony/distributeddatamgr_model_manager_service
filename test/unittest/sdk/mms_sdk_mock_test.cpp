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

    int32_t DownloadModel(const ModelDownloadInfo& modelInfo) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    int32_t RegisterModelUpdateCallback(const ModelDownloadInfo &info,
        const sptr<IModelStatusCallback> &statusCallback) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    int32_t GetInstallModelInfo(const std::string &modelName, ModelDownloadInfo &modelInfo) override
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

    bool CheckModelUpdate(ModelDownloadInfo &info, bool isUpdateAvailable) override
    {
        return true;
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
    bool update = MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_FALSE(update);

    sptr<IModelStatusCallback> statusCallback = new ModelStatusCallbackImpl();
    int32_t ret = MMSClient::GetInstance().RegisterModelUpdateCallback(modelInfo, statusCallback);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    ret = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    ret = MMSClient::GetInstance().Cancel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    ret = MMSClient::GetInstance().Pause(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    ret = MMSClient::GetInstance().GetInstallModelInfo("", modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    ret = MMSClient::GetInstance().TriggerAuthDownload(modelInfo, 1000, 0);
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
    int32_t ret = MMSClient::GetInstance().RegisterModelUpdateCallback(modelInfo, statusCallback);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    ret = MMSClient::GetInstance().RegisterModelUpdateCallback(modelInfo, nullptr);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    ret = MMSClient::GetInstance().RegisterModelUpdateCallback(modelInfo, statusCallback);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    ret = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    ret = MMSClient::GetInstance().Cancel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    ret = MMSClient::GetInstance().Pause(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    ret = MMSClient::GetInstance().GetInstallModelInfo(MSDP_BERT_NAME, modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));

    ret = MMSClient::GetInstance().TriggerAuthDownload(modelInfo, 1000, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));
}

} // ModelManagerService
} // namespace OHOS