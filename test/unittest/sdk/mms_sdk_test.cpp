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
#include <iostream>
#include <thread>
#include <chrono>
#include <fstream>
#include <sstream>

#include "cJSON.h"
#include "access_token.h"
#include "accesstoken_kit.h"
#include "mms_client.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "model_download_info.h"
#include "model_status_callback_stub.h"
#include "nativetoken_kit.h"
#include "parameters.h"
#include "file_utils.h"
#include "common.h"
#include "token_setproc.h"

using namespace testing::ext;
using namespace OHOS::Security::AccessToken;

namespace OHOS {
namespace ModelManagerService {

const static std::string NO_EXIST_NAME = "no_exist_name";
const static std::string MSDP_BERT_NAME = "msdp_bert";
const static std::string MSDP_MOBILEBERT_NAME = "msdp_mobilebertv3s";
const static std::string MSDP_TRANSFORMER_NAME = "msdp_tansformer";
const static std::string MSDP_ORDER_STATUS_NAME = "msdp_order_status";
const static std::string APP_DETECTION_NAME = "app_detection_model";
const static std::string ARK_DATA_EMBEDDING_CHS_NAME = "arkdata_text_embedding_chs";
const static std::string HOTA_FEATURE_NAME = "SpatialImage";
const static std::string HOTA_FEATURE_NAME_2 = "AiMagicEmoRes";

std::string ModelStatus2Str(ModelStatus status)
{
    switch (status) {
        case ModelStatus::UNKNOWN:
            return "UNKNOWN";
        case ModelStatus::READY:
            return "READY";
        case ModelStatus::UNDOWNLOADED:
            return "UNDOWNLOADED";
        case ModelStatus::DOWNLOADING:
            return "DOWNLOADING";
        case ModelStatus::DOWNLOAD_FAILED:
            return "DOWNLOAD_FAILED";
        case ModelStatus::DOWNLOAD_PAUSED:
            return "DOWNLOAD_PAUSED";
        case ModelStatus::NEED_UPDATE:
            return "NEED_UPDATE";
        case ModelStatus::COPYING:
            return "COPYING";
        case ModelStatus::COPY_FAILED:
            return "COPY_FAILED";
        case ModelStatus::INSTALLING:
            return "INSTALLING";
        case ModelStatus::INSTALL_FAILED:
            return "INSTALL_FAILED";
        default:
            return "UNKNOWN";
    }
}

class ModelStatusCallbackImpl : public ModelStatusCallbackStub {
public:
    ModelStatusCallbackImpl() = default;
    virtual ~ModelStatusCallbackImpl() = default;

    ErrCode OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        std::cout << "Model: " << info.GetName().c_str()
                  << " status callback, status: " << ModelStatus2Str(info.GetStatus()).c_str()
                  << ", progress: " << std::to_string(info.GetProgress()) << std::endl;
        if (info.GetStatus() == ModelStatus::READY) {
            std::cout << "New ModelName: " << info.GetName() << std::endl;
            std::cout << "New ModelVersion: " << info.GetVersion() << std::endl;
            std::cout << "New ModelPath: " << info.GetPath() << std::endl;
            std::cout << "New ModelEnable: " << info.IsEnable() << std::endl;
        }
        return ERR_OK;
    }

    DECLARE_INTERFACE_DESCRIPTOR(u"OHOS.ModelManagerService.IModelStatusCallback");
};

class MockNativeToken {
public:
    static AccessTokenID GetNativeTokenIdFromProcess(const std::string &process)
    {
        std::string dumpInfo;
        AtmToolsParamInfo info;
        info.processName = process;
        AccessTokenKit::DumpTokenInfo(info, dumpInfo);
        size_t pos = dumpInfo.find("\"tokenID\": ");
        if (pos == std::string::npos) {
            return 0;
        }
        pos += std::string("\"tokenID\": ").length();
        std::string numStr;
        while (pos < dumpInfo.length() && std::isdigit(dumpInfo[pos])) {
            numStr += dumpInfo[pos];
            ++pos;
        }

        std::istringstream iss(numStr);
        AccessTokenID tokenID;
        iss >> tokenID;
        return tokenID;
    }

    static void Mock(const std::string &process)
    {
        uint32_t tokenId = GetSelfTokenID();
        uint32_t mockTokenId = GetNativeTokenIdFromProcess(process);
        SetSelfTokenID(mockTokenId);
        tokenId = GetSelfTokenID();
    }
};

std::string GetModelVersionCodeFromOtaConfig(const std::string &modelName)
{
    const std::string configPath = "/data/service/el1/public/mms_service/model_ota_config.json";
    std::ifstream fileStream(configPath);
    if (!fileStream.is_open()) {
        return "";
    }
    std::stringstream buffer;
    buffer << fileStream.rdbuf();
    std::string fileContent = buffer.str();

    cJSON* rootJson = cJSON_Parse(fileContent.c_str());
    if (rootJson == nullptr) {
        return "";
    }

    cJSON* modelList = cJSON_GetObjectItemCaseSensitive(rootJson, "modellist");
    if (modelList == nullptr || !cJSON_IsArray(modelList)) {
        cJSON_Delete(rootJson);
        return "";
    }

    std::string versionCode = "";
    cJSON* modelItem = nullptr;
    cJSON_ArrayForEach(modelItem, modelList) {
        cJSON* nameItem = cJSON_GetObjectItemCaseSensitive(modelItem, "modelName");
        if (nameItem != nullptr && cJSON_IsString(nameItem) &&
            modelName == std::string(nameItem->valuestring)) {
            cJSON* versionItem = cJSON_GetObjectItemCaseSensitive(modelItem, "modelVersionCode");
            if (versionItem != nullptr && cJSON_IsString(versionItem)) {
                versionCode = std::string(versionItem->valuestring);
            }
            break;
        }
    }

    cJSON_Delete(rootJson);
    return versionCode;
}

class MmsSdkTest : public testing::Test {
public:
    MmsSdkTest() {}
    ~MmsSdkTest() {}
    static void SetUpTestCase()
    {
        MockNativeToken::Mock("msdp");
    }
    static void TearDownTestCase() {}

    void SetUp() override
    {
        ModelDownloadInfo msdpBert(MSDP_BERT_NAME);
        sptr<IModelStatusCallback> statusCallback = new ModelStatusCallbackImpl();
        int32_t ret = MMSClient::GetInstance().RegisterModelUpdateCallback(msdpBert, statusCallback);
        EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

        ModelDownloadInfo msdpMoblieBert(MSDP_MOBILEBERT_NAME);
        ret = MMSClient::GetInstance().RegisterModelUpdateCallback(msdpMoblieBert, statusCallback);
        EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

        ModelDownloadInfo msdpTransformer(MSDP_TRANSFORMER_NAME);
        ret = MMSClient::GetInstance().RegisterModelUpdateCallback(msdpTransformer, statusCallback);
        EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

        ModelDownloadInfo msdpOrderStatus(MSDP_ORDER_STATUS_NAME);
        ret = MMSClient::GetInstance().RegisterModelUpdateCallback(msdpOrderStatus, statusCallback);
        EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

        ModelDownloadInfo appDetection(APP_DETECTION_NAME);
        ret = MMSClient::GetInstance().RegisterModelUpdateCallback(appDetection, statusCallback);
        EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    }
    void TearDown() override {}
};

class MmsSdkHotaTest : public testing::Test {
public:
    MmsSdkHotaTest() {}
    ~MmsSdkHotaTest() {}
    static void SetUpTestCase()
    {
        MockNativeToken::Mock("msdp");
    }
    static void TearDownTestCase() {}

    void SetUp() override
    {
        ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);
        sptr<IModelStatusCallback> statusCallback = new ModelStatusCallbackImpl();
        int32_t ret = MMSClient::GetInstance().RegisterModelUpdateCallback(modelInfo, statusCallback);
        std::cout << "RegisterModelUpdateCallback(modelInfo, statusCallback): " << ret << std::endl;
        EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

        ModelDownloadInfo modelInfo2(HOTA_FEATURE_NAME_2);
        ret = MMSClient::GetInstance().RegisterModelUpdateCallback(modelInfo2, statusCallback);
        std::cout << "RegisterModelUpdateCallback(modelInfo2, statusCallback): " << ret << std::endl;
        EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    }

    void TearDown() override {}
};

/**
 * @tc.name: Test not exist modelName
 * @tc.desc: Test for MMSClient API.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates Invalid Param.
 */
HWTEST_F(MmsSdkTest, InvalidModelNameTest001, TestSize.Level1)
{
    MMS_LOGI("start InvalidModelNameTest001");
    ModelDownloadInfo modelInfo(NO_EXIST_NAME);
    bool update = MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_FALSE(update);

    sptr<IModelStatusCallback> statusCallback = new ModelStatusCallbackImpl();
    int32_t ret = MMSClient::GetInstance().RegisterModelUpdateCallback(modelInfo, statusCallback);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));

    ret = MMSClient::GetInstance().GetInstallModelInfo(NO_EXIST_NAME, modelInfo);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));

    ret = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));

    ret = MMSClient::GetInstance().Cancel(modelInfo);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));

    ret = MMSClient::GetInstance().Pause(modelInfo);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));

    ret = MMSClient::GetInstance().Resume(modelInfo);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));

    MMS_LOGI("End InvalidModelNameTest001");
}

/**
 * @tc.name: GetInstallModelInfoTest001
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, GetInstallModelInfoTest001, TestSize.Level1)
{
    MMS_LOGI("start GetInstallModelInfoTest001");

    ModelDownloadInfo modelInfo;
    int32_t ret = MMSClient::GetInstance().GetInstallModelInfo(MSDP_BERT_NAME, modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    std::cout << "Install ModelName: " << modelInfo.GetName() << std::endl;
    std::cout << "Install ModelVersion: " << modelInfo.GetVersion() << std::endl;
    std::cout << "Install ModelPath: " << modelInfo.GetPath() << std::endl;
    std::cout << "Install ModelStastus: " << ModelStatus2Str(modelInfo.GetStatus()) << std::endl;

    MMS_LOGI("End GetInstallModelInfoTest001");
}

/**
 * @tc.name: Test CheckModelUpdate
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, CheckModelUpdateTest001, TestSize.Level1)
{
    MMS_LOGI("start CheckModelUpdateTest001");

    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);
    bool ret = MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_TRUE(ret);
    std::cout << "New ModelVersion: " << modelInfo.GetVersion() << std::endl;

    MMS_LOGI("End CheckModelUpdateTest001");
}

/**
 * @tc.name: DownloadModelTest001
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, DownloadModelTest001, TestSize.Level1)
{
    MMS_LOGI("start DownloadModelTest001");

    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);
    int32_t ret = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(1));
    MMS_LOGI("End DownloadModelTest001");
}

/**
 * @tc.name: DownloadModelTest002
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, DownloadModelTest002, TestSize.Level1)
{
    MMS_LOGI("start DownloadModelTest002");

    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);
    int32_t ret = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::seconds(5));

    ret = MMSClient::GetInstance().Cancel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::seconds(5));
    MMS_LOGI("End DownloadModelTest002");
}

/**
 * @tc.name: DownloadModelTest003
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, DownloadModelTest003, TestSize.Level1)
{
    MMS_LOGI("start DownloadModelTest003");

    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);
    int32_t ret = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::seconds(5));

    ret = MMSClient::GetInstance().Pause(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::seconds(5));

    ret = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(1));
    MMS_LOGI("End DownloadModelTest003");
}

/**
 * @tc.name: DownloadModelTest004
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, DownloadModelTest004, TestSize.Level1)
{
    MMS_LOGI("start DownloadModelTest004");
    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);

    int32_t ret = MMSClient::GetInstance().Pause(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ret = MMSClient::GetInstance().Resume(modelInfo);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));

    ret = MMSClient::GetInstance().Cancel(modelInfo);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));

    MMS_LOGI("End DownloadModelTest004");
}

/**
 * @tc.name: DownloadModelTest005
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, DownloadModelTest005, TestSize.Level1)
{
    MMS_LOGI("start DownloadModelTest005");

    ModelDownloadInfo modelInfo1(MSDP_BERT_NAME);
    int32_t ret = MMSClient::GetInstance().DownloadModel(modelInfo1);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ModelDownloadInfo modelInfo2(APP_DETECTION_NAME);
    ret = MMSClient::GetInstance().DownloadModel(modelInfo2);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(1));
    MMS_LOGI("End DownloadModelTest005");
}

/**
 * @tc.name: DownloadModelTest006
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, DownloadModelTest006, TestSize.Level1)
{
    MMS_LOGI("start DownloadModelTest006");

    ModelDownloadInfo modelInfo(ARK_DATA_EMBEDDING_CHS_NAME);
    int32_t ret = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(2));
    MMS_LOGI("End DownloadModelTest006");
}

HWTEST_F(MmsSdkTest, DownloadModelTest007, TestSize.Level1)
{
    MMS_LOGI("start DownloadModelTest007");

    ModelDownloadInfo modelInfo("MonoDepthEstimation");
    int32_t ret = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(1));
    MMS_LOGI("End DownloadModelTest007");
}

HWTEST_F(MmsSdkTest, DownloadModelTest008, TestSize.Level1)
{
    MMS_LOGI("start DownloadModelTest008");

    ModelDownloadInfo modelInfo("AREngine_ARBody");
    int32_t ret = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(1));
    MMS_LOGI("End DownloadModelTest008");
}

/**
 * @tc.name: TriggerAuthDownloadTest001
 * @tc.desc: Test TriggerAuthDownload with valid model name and caller pid.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, TriggerAuthDownloadTest001, TestSize.Level1)
{
    MMS_LOGI("start TriggerAuthDownloadTest001");

    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);
    modelInfo.SetNetworkType(NetworkType::NETWORK_CELLULAR_AND_WIFI);
    int32_t callerPid = static_cast<int32_t>(getpid());
    int32_t ret = MMSClient::GetInstance().TriggerAuthDownload(modelInfo, callerPid, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(1));
    MMS_LOGI("End TriggerAuthDownloadTest001");
}

/**
 * @tc.name: TriggerAuthDownloadTest002
 * @tc.desc: Test TriggerAuthDownload with empty model name, expect E_INVALID_PARAM.
 * @tc.type: FUNC
 * @tc.require: The MMSClient rejects invalid param.
 */
HWTEST_F(MmsSdkTest, TriggerAuthDownloadTest002, TestSize.Level1)
{
    MMS_LOGI("start TriggerAuthDownloadTest002");

    ModelDownloadInfo modelInfo("");
    int32_t ret = MMSClient::GetInstance().TriggerAuthDownload(modelInfo, 1000, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    MMS_LOGI("End TriggerAuthDownloadTest002");
}

/**
 * @tc.name: ScreenDownloadModelTest001
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, ScreenDownloadModelTest001, TestSize.Level1)
{
    MMS_LOGI("start ScreenDownloadModelTest001");

    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);
    modelInfo.SetScreenControl(ScreenControl::SCREEN_OFF_ONLY);
    int32_t ret = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(1));
    MMS_LOGI("End ScreenDownloadModelTest001");
}

/**
 * @tc.name: ScreenDownloadModelTest002
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, ScreenDownloadModelTest002, TestSize.Level1)
{
    MMS_LOGI("start ScreenDownloadModelTest002");

    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);
    modelInfo.SetScreenControl(ScreenControl::SCREEN_ON_ONLY);
    int32_t ret = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(1));
    MMS_LOGI("End ScreenDownloadModelTest002");
}

/**
 * @tc.name: ScreenDownloadModelTest003
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, ScreenDownloadModelTest003, TestSize.Level1)
{
    MMS_LOGI("start ScreenDownloadModelTest003");

    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);
    modelInfo.SetScreenControl(ScreenControl::SCREEN_BOTH);
    int32_t ret = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(1));
    MMS_LOGI("End ScreenDownloadModelTest003");
}

/**
 * @tc.name: ScreenDownloadModelTest004
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, ScreenDownloadModelTest004, TestSize.Level1)
{
    MMS_LOGI("start ScreenDownloadModelTest004");

    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);
    modelInfo.SetScreenControl(ScreenControl::SCREEN_OFF_ONLY);
    int32_t ret = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(2));
    MMS_LOGI("End ScreenDownloadModelTest004");
}

/**
 * @tc.name: MsdpDownloadModelTest001
 * @tc.desc: Test for Msdp Model.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, MsdpDownloadModelTest001, TestSize.Level1)
{
    MMS_LOGI("start MsdpDownloadModelTest001");

    ModelDownloadInfo msdpBert(MSDP_BERT_NAME);
    int32_t ret = MMSClient::GetInstance().DownloadModel(msdpBert);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ModelDownloadInfo msdpMoblieBert(MSDP_MOBILEBERT_NAME);
    ret = MMSClient::GetInstance().DownloadModel(msdpMoblieBert);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ModelDownloadInfo msdpTransformer(MSDP_TRANSFORMER_NAME);
    ret = MMSClient::GetInstance().DownloadModel(msdpTransformer);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ModelDownloadInfo msdpOrderStatus(MSDP_ORDER_STATUS_NAME);
    ret = MMSClient::GetInstance().DownloadModel(msdpOrderStatus);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(1));
    MMS_LOGI("End MsdpDownloadModelTest001");
}

HWTEST_F(MmsSdkTest, RepeatCheckUpdateTest001, TestSize.Level1)
{
    MMS_LOGI("Start RepeatCheckUpdateTest001");

    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);
    sptr<IModelStatusCallback> statusCallback = new ModelStatusCallbackImpl();
    int32_t ret = MMSClient::GetInstance().RegisterModelUpdateCallback(modelInfo, statusCallback);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(25 * 60 * 60)); // 25 hours

    MMS_LOGI("End RepeatCheckUpdateTest001");
}

/**
 * @tc.name: GetInstallModelInfoTest002
 * @tc.desc: Test for MMSClient to get installed HOTA model info.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates HOTA model info query normally.
 */
HWTEST_F(MmsSdkHotaTest, GetInstallModelInfoTest002, TestSize.Level1)
{
    MMS_LOGI("start GetInstallModelInfoTest002");

    ModelDownloadInfo modelInfo;
    int32_t ret = MMSClient::GetInstance().GetInstallModelInfo(HOTA_FEATURE_NAME, modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    std::cout << "Install ModelName: " << modelInfo.GetName() << std::endl;
    std::cout << "Install ModelVersion: " << modelInfo.GetVersion() << std::endl;
    std::cout << "Install ModelPath: " << modelInfo.GetPath() << std::endl;
    std::cout << "Install ModelStastus: " << ModelStatus2Str(modelInfo.GetStatus()) << std::endl;

    MMS_LOGI("End GetInstallModelInfoTest002");
}

/**
 * @tc.name: CheckModelUpdateTest002
 * @tc.desc: Test for MMSClient to check HOTA model update status.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates HOTA model update check normally.
 */
HWTEST_F(MmsSdkHotaTest, CheckModelUpdateTest002, TestSize.Level1)
{
    MMS_LOGI("start CheckModelUpdateTest002");

    ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);
    modelInfo.SetNetworkType(NetworkType::NETWORK_CELLULAR_AND_WIFI);
    bool ret = MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_TRUE(ret);

    std::cout << "New ModelVersion: " << modelInfo.GetVersion() << std::endl;

    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::UNDOWNLOADED);

    MMS_LOGI("End CheckModelUpdateTest002");
}

/**
 * @tc.name: HotaDownloadModelTest001
 * @tc.desc: Test for HOTA model download with pause, resume and cancel operations.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates HOTA model download control (pause/resume/cancel) normally.
 */
HWTEST_F(MmsSdkHotaTest, HotaDownloadModelTest001, TestSize.Level1)
{
    MMS_LOGI("start HotaDownloadModelTest001");
    ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);
    modelInfo.SetScreenControl(ScreenControl::SCREEN_BOTH);
    modelInfo.SetNetworkType(NetworkType::NETWORK_CELLULAR_AND_WIFI);
    bool ret = MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    std::cout << "HotaDownloadModelTest001 CheckModelUpdate: " << ret << std::endl;

    int32_t ret2 = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret2, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(8));

    MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_EQ(modelInfo.GetStatus(), ModelStatus::DOWNLOADING);

    int32_t ret3 = MMSClient::GetInstance().Pause(modelInfo);
    EXPECT_EQ(ret3, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(8));

    MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_EQ(modelInfo.GetStatus(), ModelStatus::DOWNLOAD_PAUSED);

    int32_t ret7 = MMSClient::GetInstance().Pause(modelInfo);
    std::this_thread::sleep_for(std::chrono::seconds(3));
    EXPECT_EQ(ret7, static_cast<int32_t>(MMSError::E_OK));

    int32_t ret4 = MMSClient::GetInstance().Resume(modelInfo);
    EXPECT_EQ(ret4, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(8));

    MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_EQ(modelInfo.GetStatus(), ModelStatus::DOWNLOADING);

    int32_t ret8 = MMSClient::GetInstance().Resume(modelInfo);
    std::this_thread::sleep_for(std::chrono::seconds(5));
    EXPECT_EQ(ret8, static_cast<int32_t>(MMSError::E_INVALID_STATE));

    int32_t ret9 = MMSClient::GetInstance().Cancel(modelInfo);
    std::this_thread::sleep_for(std::chrono::seconds(6));
    EXPECT_EQ(ret9, static_cast<int32_t>(MMSError::E_OK));
    MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_EQ(modelInfo.GetStatus(), ModelStatus::UNDOWNLOADED);

    MMS_LOGI("End HotaDownloadModelTest001");
}

/**
 * @tc.name: HotaConcurrentSameModelDownloadTest001
 * @tc.desc: Test for concurrent download of the same HOTA model from multiple instances.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates concurrent HOTA model download normally.
 */
HWTEST_F(MmsSdkHotaTest, HotaConcurrentSameModelDownloadTest001, TestSize.Level1)
{
    MMS_LOGI("Start HotaConcurrentSameModelDownloadTest001");
    ModelDownloadInfo modelInfo1(HOTA_FEATURE_NAME);
    modelInfo1.SetScreenControl(ScreenControl::SCREEN_BOTH);
    modelInfo1.SetNetworkType(NetworkType::NETWORK_CELLULAR_AND_WIFI);

    ModelDownloadInfo modelInfo2(HOTA_FEATURE_NAME);
    modelInfo2.SetScreenControl(ScreenControl::SCREEN_BOTH);
    modelInfo2.SetNetworkType(NetworkType::NETWORK_CELLULAR_AND_WIFI);

    std::string oldVersion1 = modelInfo1.GetVersion();
    std::string oldVersion2 = modelInfo2.GetVersion();

    bool ret = MMSClient::GetInstance().CheckModelUpdate(modelInfo1);
    MMS_LOGI("HotaConcurrentSameModelDownloadTest001 CheckModelUpdate: %{public}d", ret);
    std::cout << "HotaConcurrentSameModelDownloadTest001 CheckModelUpdate: " << ret << std::endl;

    EXPECT_NE(oldVersion1, modelInfo1.GetVersion());
    std::string productVersion = OHOS::system::GetParameter(PRODUCT_VERSION_KEY, "");
    std::string cloudPath =
        FileUtils::NormalizePath(CLOUD_ROM_PATH + productVersion + "/" + HOTA_FEATURE_NAME + "/");
    EXPECT_EQ(cloudPath, modelInfo1.GetPath());

    int32_t ret2 = MMSClient::GetInstance().DownloadModel(modelInfo1);
    EXPECT_EQ(ret2, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::seconds(8));

    bool ret3 = MMSClient::GetInstance().CheckModelUpdate(modelInfo2);
    EXPECT_TRUE(ret3);
    EXPECT_EQ(modelInfo2.GetStatus(), ModelStatus::DOWNLOADING);
    int32_t ret4 = MMSClient::GetInstance().DownloadModel(modelInfo2);
    EXPECT_EQ(ret4, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelInfo2.GetVersion(), modelInfo1.GetVersion());
    EXPECT_EQ(modelInfo2.GetPath(), modelInfo1.GetPath());

    int32_t ret5 = MMSClient::GetInstance().Pause(modelInfo2);
    EXPECT_EQ(ret5, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(6));
    MMSClient::GetInstance().CheckModelUpdate(modelInfo1);
    EXPECT_EQ(modelInfo1.GetStatus(), ModelStatus::DOWNLOAD_PAUSED);

    int32_t ret8 = MMSClient::GetInstance().Pause(modelInfo1);
    EXPECT_EQ(ret8, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(3));

    int32_t ret6 = MMSClient::GetInstance().Resume(modelInfo2);
    EXPECT_EQ(ret6, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(6));
    MMSClient::GetInstance().CheckModelUpdate(modelInfo1);
    EXPECT_EQ(modelInfo1.GetStatus(), ModelStatus::DOWNLOADING);

    int32_t ret9 = MMSClient::GetInstance().Resume(modelInfo1);
    EXPECT_EQ(ret9, static_cast<int32_t>(MMSError::E_INVALID_STATE));
    std::this_thread::sleep_for(std::chrono::seconds(3));

    int32_t ret7 = MMSClient::GetInstance().Cancel(modelInfo1);
    EXPECT_EQ(ret7, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(6));
    MMSClient::GetInstance().CheckModelUpdate(modelInfo2);
    EXPECT_EQ(modelInfo2.GetStatus(), ModelStatus::UNDOWNLOADED);

    MMS_LOGI("End HotaConcurrentSameModelDownloadTest001");
}

/**
 * @tc.name: HotaWifiDownloadTest001
 * @tc.desc: Test for HOTA model download over WiFi network.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates HOTA model download over WiFi normally.
 */
HWTEST_F(MmsSdkHotaTest, HotaWifiDownloadTest001, TestSize.Level1)
{
    MMS_LOGI("Start HotaWifiDownloadTest001");
    ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);
    modelInfo.SetScreenControl(ScreenControl::SCREEN_BOTH);

    bool ret = MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    std::cout << "HotaWifiDownloadTest001 CheckModelUpdate: " << ret << std::endl;

    int32_t downloadRet = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(downloadRet, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(8));

    std::cout << "Check wifi-only download, Please turn off the WLAN and then test" << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(10));

    std::cout << "Please turn on the WLAN, the model status should be [downloading]." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(12));
    MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::DOWNLOADING);

    MMSClient::GetInstance().Cancel(modelInfo);
    std::this_thread::sleep_for(std::chrono::seconds(5));
    MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::UNDOWNLOADED);

    MMS_LOGI("End HotaWifiDownloadTest001");
}

/**
 * @tc.name: HotaScreenOnDownloadTest001
 * @tc.desc: Test for HOTA model download with SCREEN_ON_ONLY screen control.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates HOTA model download with screen on control normally.
 */
HWTEST_F(MmsSdkHotaTest, HotaScreenOnDownloadTest001, TestSize.Level1)
{
    MMS_LOGI("Start HotaScreenOnDownloadTest001");

    ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);
    modelInfo.SetScreenControl(ScreenControl::SCREEN_ON_ONLY);
    modelInfo.SetNetworkType(NetworkType::NETWORK_CELLULAR_AND_WIFI);

    bool ret = MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    std::cout << "HotaScreenOnDownloadTest001 CheckModelUpdate: " << ret << std::endl;

    int32_t downloadRet = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(downloadRet, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(6));

    std::cout << "Check screen-on-only download, Please turn off the screen and then test, "
                 "the model status should be [pause]." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(12));

    MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::DOWNLOAD_PAUSED);

    std::cout << "Please turn on the screen, the model status should be [downloading]." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(15));
    MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::DOWNLOADING);

    MMSClient::GetInstance().Cancel(modelInfo);
    std::this_thread::sleep_for(std::chrono::seconds(5));
    MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::UNDOWNLOADED);

    MMS_LOGI("End HotaScreenOnDownloadTest001");
}

/**
 * @tc.name: HotaScreenOffDownloadTest001
 * @tc.desc: Test for HOTA model download with SCREEN_OFF_ONLY screen control.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates HOTA model download with screen off control normally.
 */
HWTEST_F(MmsSdkHotaTest, HotaScreenOffDownloadTest001, TestSize.Level1)
{
    MMS_LOGI("Start HotaScreenOffDownloadTest001");

    ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);
    modelInfo.SetScreenControl(ScreenControl::SCREEN_OFF_ONLY);
    modelInfo.SetNetworkType(NetworkType::NETWORK_CELLULAR_AND_WIFI);
    bool ret = MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    std::cout << "HotaScreenOffDownloadTest001 CheckModelUpdate: " << ret << std::endl;

    int32_t downloadRet = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(downloadRet, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(6));

    std::cout << "Check screen-off-only download, Please turn on the screen and then test, "
                 "the model status should be [pause]." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(12));

    MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::DOWNLOAD_PAUSED);

    std::cout << "Please turn off the screen, the model status should be [downloading]." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(15));
    MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::DOWNLOADING);

    MMSClient::GetInstance().Cancel(modelInfo);
    std::this_thread::sleep_for(std::chrono::seconds(5));
    MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::UNDOWNLOADED);

    MMS_LOGI("End HotaScreenOffDownloadTest001");
}

/**
 * @tc.name: HotaDownloadModelTest002
 * @tc.desc: Test for complete HOTA model download process and verify config file update.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates HOTA model download to completion and updates model_ota_config.json.
 */
HWTEST_F(MmsSdkHotaTest, HotaDownloadModelTest002, TestSize.Level1)
{
    MMS_LOGI("start HotaDownloadModelTest002");

    ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);
    modelInfo.SetScreenControl(ScreenControl::SCREEN_BOTH);
    bool ret = MMSClient::GetInstance().CheckModelUpdate(modelInfo);

    int32_t ret2 = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret2, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(8));

    bool ret3 = MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    std::cout << "HotaDownloadModelTest002 post model status =  " << ModelStatus2Str(modelInfo.GetStatus())
                << std::endl;
    EXPECT_FALSE(ret3);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::READY);

    std::string configVersion = GetModelVersionCodeFromOtaConfig(HOTA_FEATURE_NAME);
    EXPECT_EQ(configVersion, modelInfo.GetVersion());

    MMS_LOGI("End HotaDownloadModelTest002");
}

/**
 * @tc.name: HotaCellularDownloadTest001
 * @tc.desc: Test for HOTA model download over cellular network with pause, resume, cancel and verify config update.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates HOTA model download over cellular network and updates model_ota_config.json.
 */
HWTEST_F(MmsSdkHotaTest, HotaCellularDownloadTest001, TestSize.Level1)
{
    MMS_LOGI("Start HotaCellularDownloadTest001");
    ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);
    modelInfo.SetScreenControl(ScreenControl::SCREEN_BOTH);
    modelInfo.SetNetworkType(NetworkType::NETWORK_CELLULAR_AND_WIFI);

    bool ret = MMSClient::GetInstance().CheckModelUpdate(modelInfo);

    MMS_LOGI("HotaCellularDownloadTest001 CheckModelUpdate: %{public}d", ret);
    std::cout << "HotaCellularDownloadTest001 CheckModelUpdate: " << ret << std::endl;

    int32_t ret2 = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret2, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(8));
    MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::DOWNLOADING);

    int32_t ret3 = MMSClient::GetInstance().Pause(modelInfo);
    EXPECT_EQ(ret3, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(12));
    MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::DOWNLOAD_PAUSED);
    std::cout << "pause download" << std::endl;

    int32_t ret5 = MMSClient::GetInstance().Cancel(modelInfo);
    EXPECT_EQ(ret5, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(6));
    MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::UNDOWNLOADED);
    std::cout << "cancel download" << std::endl;

    int32_t ret4 = MMSClient::GetInstance().Resume(modelInfo);
    EXPECT_EQ(ret4, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(5));
    MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_EQ(modelInfo.GetStatus(), ModelStatus::DOWNLOADING);
    if (modelInfo.GetStatus() != ModelStatus::DOWNLOADING) {
        std::cout << "resume download failed" << std::endl;
        int32_t ret6 = MMSClient::GetInstance().Cancel(modelInfo);
        EXPECT_EQ(ret6, static_cast<int32_t>(MMSError::E_OK));
        std::this_thread::sleep_for(std::chrono::seconds(6));
        MMSClient::GetInstance().CheckModelUpdate(modelInfo);
        EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::UNDOWNLOADED);
        std::cout << "cancel download" << std::endl;
    } else {
        std::cout << "resume download" << std::endl;
        std::this_thread::sleep_for(std::chrono::minutes(8));
        MMSClient::GetInstance().CheckModelUpdate(modelInfo);
        EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::READY);

        std::string configVersion = GetModelVersionCodeFromOtaConfig(HOTA_FEATURE_NAME);
        EXPECT_EQ(configVersion, modelInfo.GetVersion());
    }

    MMS_LOGI("End HotaCellularDownloadTest001");
}

/**
 * @tc.name: HotaConcurrentDifferentModelDownloadTest001
 * @tc.desc: Test for concurrent download of two different HOTA models
 *           (HOTA_FEATURE_NAME and HOTA_FEATURE_NAME_2).
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates concurrent download of different HOTA models normally.
 */
HWTEST_F(MmsSdkHotaTest, HotaConcurrentDifferentModelDownloadTest001, TestSize.Level1)
{
    MMS_LOGI("Start HotaConcurrentDifferentModelDownloadTest001");

    ModelDownloadInfo modelInfo1(HOTA_FEATURE_NAME);
    modelInfo1.SetScreenControl(ScreenControl::SCREEN_BOTH);
    modelInfo1.SetNetworkType(NetworkType::NETWORK_CELLULAR_AND_WIFI);

    ModelDownloadInfo modelInfo2(HOTA_FEATURE_NAME_2);
    modelInfo2.SetScreenControl(ScreenControl::SCREEN_BOTH);
    modelInfo2.SetNetworkType(NetworkType::NETWORK_CELLULAR_AND_WIFI);

    bool ret1 = MMSClient::GetInstance().CheckModelUpdate(modelInfo1);
    bool ret2 = MMSClient::GetInstance().CheckModelUpdate(modelInfo2);
    std::cout << "HotaConcurrentDifferentModelDownloadTest001 CheckModelUpdate1: " << ret1 << std::endl;
    std::cout << "HotaConcurrentDifferentModelDownloadTest001 CheckModelUpdate2: " << ret2 << std::endl;

    int32_t downloadRet1 = MMSClient::GetInstance().DownloadModel(modelInfo1);
    EXPECT_EQ(downloadRet1, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::seconds(3));

    int32_t downloadRet2 = MMSClient::GetInstance().DownloadModel(modelInfo2);
    EXPECT_EQ(downloadRet2, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::seconds(5));

    MMSClient::GetInstance().CheckModelUpdate(modelInfo1);
    EXPECT_EQ(modelInfo1.GetStatus(), ModelStatus::DOWNLOADING);

    MMSClient::GetInstance().CheckModelUpdate(modelInfo2);
    EXPECT_EQ(modelInfo2.GetStatus(), ModelStatus::UNDOWNLOADED);
    std::cout << "img_caption is downloaded first, now status is downloading, "
                 "and then img_edit_recom is downloaded, now status is undownloaded" << std::endl;

    std::this_thread::sleep_for(std::chrono::minutes(8));

    MMSClient::GetInstance().CheckModelUpdate(modelInfo1);
    EXPECT_EQ(modelInfo1.GetStatus(), ModelStatus::READY);

    MMSClient::GetInstance().CheckModelUpdate(modelInfo2);
    EXPECT_EQ(modelInfo2.GetStatus(), ModelStatus::READY);

    MMS_LOGI("End HotaConcurrentDifferentModelDownloadTest001");
}

/**
 * @tc.name: HotaDownloadModelTest003
 * @tc.desc: Testing the download of a model at extremely low internet speeds for an extended period.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates HOTA model download to completion and updates model_ota_config.json.
 */
HWTEST_F(MmsSdkHotaTest, HotaDownloadModelTest003, TestSize.Level1)
{
    MMS_LOGI("start HotaDownloadModelTest003");

    ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);
    modelInfo.SetScreenControl(ScreenControl::SCREEN_BOTH);
    bool ret = MMSClient::GetInstance().CheckModelUpdate(modelInfo);

    int32_t ret2 = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret2, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(72));

    bool ret3 = MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    std::cout << "HotaDownloadModelTest003 post model status =  " << ModelStatus2Str(modelInfo.GetStatus())
                << std::endl;
    EXPECT_FALSE(ret3);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::READY);

    std::string configVersion = GetModelVersionCodeFromOtaConfig(HOTA_FEATURE_NAME);
    EXPECT_EQ(configVersion, modelInfo.GetVersion());

    MMS_LOGI("End HotaDownloadModelTest003");
}

/**
 * @tc.name: HotaDownloadModelTest004
 * @tc.desc: Test for complete HOTA model download process and verify config file update.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates HOTA model download to completion and updates model_ota_config.json.
 */
HWTEST_F(MmsSdkHotaTest, HotaDownloadModelTest004, TestSize.Level1)
{
    MMS_LOGI("start HotaDownloadModelTest004");

    ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);
    modelInfo.SetScreenControl(ScreenControl::SCREEN_BOTH);
    modelInfo.SetNetworkType(NetworkType::NETWORK_CELLULAR_AND_WIFI);
    bool ret = MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    int32_t ret2 = MMSClient::GetInstance().DownloadModel(modelInfo);
    EXPECT_EQ(ret2, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(10));

    bool ret3 = MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    std::cout << "HotaDownloadModelTest004 post model status =  " << ModelStatus2Str(modelInfo.GetStatus())
                << std::endl;
    EXPECT_FALSE(ret3);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::READY);

    std::string configVersion = GetModelVersionCodeFromOtaConfig(HOTA_FEATURE_NAME);
    EXPECT_EQ(configVersion, modelInfo.GetVersion());

    MMS_LOGI("End HotaDownloadModelTest004");
}

/**
 * @tc.name: MultiAppCallbackTest001
 * @tc.desc: Test multiple apps register callback for the same model
 * @tc.type: FUNC
 * @tc.require: When App A downloads a CloudRom model and App B calls
 *              RegisterModelUpdateCallback, both should receive status callbacks.
 **/
HWTEST_F(MmsSdkHotaTest, MultiAppCallbackTest001, TestSize.Level1)
{
    MMS_LOGI("start MultiAppCallbackTest001");

    ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);
    modelInfo.SetScreenControl(ScreenControl::SCREEN_BOTH);
    modelInfo.SetNetworkType(NetworkType::NETWORK_CELLULAR_AND_WIFI);
    bool ret = MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    EXPECT_TRUE(ret);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::DOWNLOADING);

    std::this_thread::sleep_for(std::chrono::minutes(8));

    MMSClient::GetInstance().CheckModelUpdate(modelInfo);
    std::string configVersion = GetModelVersionCodeFromOtaConfig(HOTA_FEATURE_NAME);
    EXPECT_EQ(configVersion, modelInfo.GetVersion());

    MMS_LOGI("End MultiAppCallbackTest001");
}

/**
 * @tc.name: MultiAppCallbackTest002
 * @tc.desc: Test the function of registering two callbacks for the same model by multiple apps.
 * @tc.type: FUNC
 * @tc.require: When App A downloads CloudRom modelA and modelB, then App B calls the same two models
 *              RegisterModelUpdateCallback, both should receive status callbacks.
 **/
HWTEST_F(MmsSdkHotaTest, MultiAppCallbackTest002, TestSize.Level1)
{
    MMS_LOGI("start MultiAppCallbackTest002");

    ModelDownloadInfo modelInfo1(HOTA_FEATURE_NAME);
    modelInfo1.SetScreenControl(ScreenControl::SCREEN_BOTH);
    modelInfo1.SetNetworkType(NetworkType::NETWORK_CELLULAR_AND_WIFI);

    ModelDownloadInfo modelInfo2(HOTA_FEATURE_NAME_2);
    modelInfo2.SetScreenControl(ScreenControl::SCREEN_BOTH);
    modelInfo2.SetNetworkType(NetworkType::NETWORK_CELLULAR_AND_WIFI);

    MMSClient::GetInstance().CheckModelUpdate(modelInfo1);
    MMSClient::GetInstance().CheckModelUpdate(modelInfo2);

    EXPECT_EQ(modelInfo1.GetStatus(),  ModelStatus::DOWNLOADING);
    EXPECT_EQ(modelInfo2.GetStatus(),  ModelStatus::UNDOWNLOADED);

    std::this_thread::sleep_for(std::chrono::minutes(12));

    MMSClient::GetInstance().CheckModelUpdate(modelInfo1);
    MMSClient::GetInstance().CheckModelUpdate(modelInfo2);

    std::string configVersion = GetModelVersionCodeFromOtaConfig(HOTA_FEATURE_NAME);
    EXPECT_EQ(configVersion, modelInfo1.GetVersion());

    configVersion = GetModelVersionCodeFromOtaConfig(HOTA_FEATURE_NAME_2);
    EXPECT_EQ(configVersion, modelInfo2.GetVersion());

    MMS_LOGI("End MultiAppCallbackTest002");
}

} // ModelManagerService
}  // namespace OHOS
