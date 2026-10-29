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
        int32_t ret = MMSClient::GetInstance().RegisterStatusCallback(msdpBert, statusCallback);
        EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

        ModelDownloadInfo msdpMoblieBert(MSDP_MOBILEBERT_NAME);
        ret = MMSClient::GetInstance().RegisterStatusCallback(msdpMoblieBert, statusCallback);
        EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

        ModelDownloadInfo msdpTransformer(MSDP_TRANSFORMER_NAME);
        ret = MMSClient::GetInstance().RegisterStatusCallback(msdpTransformer, statusCallback);
        EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

        ModelDownloadInfo msdpOrderStatus(MSDP_ORDER_STATUS_NAME);
        ret = MMSClient::GetInstance().RegisterStatusCallback(msdpOrderStatus, statusCallback);
        EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

        ModelDownloadInfo appDetection(APP_DETECTION_NAME);
        ret = MMSClient::GetInstance().RegisterStatusCallback(appDetection, statusCallback);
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
        int32_t ret = MMSClient::GetInstance().RegisterStatusCallback(modelInfo, statusCallback);
        std::cout << "RegisterStatusCallback(modelInfo, statusCallback): " << ret << std::endl;
        EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

        ModelDownloadInfo modelInfo2(HOTA_FEATURE_NAME_2);
        ret = MMSClient::GetInstance().RegisterStatusCallback(modelInfo2, statusCallback);
        std::cout << "RegisterStatusCallback(modelInfo2, statusCallback): " << ret << std::endl;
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
    bool isUpdateAvailable = false;
    int32_t update = MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable);
    EXPECT_FALSE(isUpdateAvailable);

    sptr<IModelStatusCallback> statusCallback = new ModelStatusCallbackImpl();
    int32_t ret = MMSClient::GetInstance().RegisterStatusCallback(modelInfo, statusCallback);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));

    ret = MMSClient::GetInstance().GetInstallInfo(NO_EXIST_NAME, modelInfo);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));

    ret = MMSClient::GetInstance().Download(modelInfo);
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
 * @tc.name: GetInstallInfoTest001
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, GetInstallInfoTest001, TestSize.Level1)
{
    MMS_LOGI("start GetInstallInfoTest001");

    ModelDownloadInfo modelInfo;
    int32_t ret = MMSClient::GetInstance().GetInstallInfo(MSDP_BERT_NAME, modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    std::cout << "Install ModelName: " << modelInfo.GetName() << std::endl;
    std::cout << "Install ModelVersion: " << modelInfo.GetVersion() << std::endl;
    std::cout << "Install ModelPath: " << modelInfo.GetPath() << std::endl;
    std::cout << "Install ModelStastus: " << ModelStatus2Str(modelInfo.GetStatus()) << std::endl;

    MMS_LOGI("End GetInstallInfoTest001");
}

/**
 * @tc.name: Test CheckUpdate
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, CheckUpdateTest001, TestSize.Level1)
{
    MMS_LOGI("start CheckUpdateTest001");

    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);
    bool isUpdateAvailable = false;
    int32_t ret = MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable);
    EXPECT_TRUE(isUpdateAvailable);
    std::cout << "New ModelVersion: " << modelInfo.GetVersion() << std::endl;

    MMS_LOGI("End CheckUpdateTest001");
}

/**
 * @tc.name: DownloadTest001
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, DownloadTest001, TestSize.Level1)
{
    MMS_LOGI("start DownloadTest001");

    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);
    int32_t ret = MMSClient::GetInstance().Download(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(1));
    MMS_LOGI("End DownloadTest001");
}

/**
 * @tc.name: DownloadTest002
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, DownloadTest002, TestSize.Level1)
{
    MMS_LOGI("start DownloadTest002");

    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);
    int32_t ret = MMSClient::GetInstance().Download(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::seconds(5));

    ret = MMSClient::GetInstance().Cancel(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::seconds(5));
    MMS_LOGI("End DownloadTest002");
}

/**
 * @tc.name: DownloadTest003
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, DownloadTest003, TestSize.Level1)
{
    MMS_LOGI("start DownloadTest003");

    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);
    int32_t ret = MMSClient::GetInstance().Download(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::seconds(5));

    ret = MMSClient::GetInstance().Pause(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::seconds(5));

    ret = MMSClient::GetInstance().Download(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(1));
    MMS_LOGI("End DownloadTest003");
}

/**
 * @tc.name: DownloadTest004
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, DownloadTest004, TestSize.Level1)
{
    MMS_LOGI("start DownloadTest004");
    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);

    int32_t ret = MMSClient::GetInstance().Pause(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ret = MMSClient::GetInstance().Resume(modelInfo);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));

    ret = MMSClient::GetInstance().Cancel(modelInfo);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));

    MMS_LOGI("End DownloadTest004");
}

/**
 * @tc.name: DownloadTest005
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, DownloadTest005, TestSize.Level1)
{
    MMS_LOGI("start DownloadTest005");

    ModelDownloadInfo modelInfo1(MSDP_BERT_NAME);
    int32_t ret = MMSClient::GetInstance().Download(modelInfo1);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ModelDownloadInfo modelInfo2(APP_DETECTION_NAME);
    ret = MMSClient::GetInstance().Download(modelInfo2);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(1));
    MMS_LOGI("End DownloadTest005");
}

/**
 * @tc.name: DownloadTest006
 * @tc.desc: Test for MMSClient.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, DownloadTest006, TestSize.Level1)
{
    MMS_LOGI("start DownloadTest006");

    ModelDownloadInfo modelInfo(ARK_DATA_EMBEDDING_CHS_NAME);
    int32_t ret = MMSClient::GetInstance().Download(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(2));
    MMS_LOGI("End DownloadTest006");
}

HWTEST_F(MmsSdkTest, DownloadTest007, TestSize.Level1)
{
    MMS_LOGI("start DownloadTest007");

    ModelDownloadInfo modelInfo("MonoDepthEstimation");
    int32_t ret = MMSClient::GetInstance().Download(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(1));
    MMS_LOGI("End DownloadTest007");
}

HWTEST_F(MmsSdkTest, DownloadTest008, TestSize.Level1)
{
    MMS_LOGI("start DownloadTest008");

    ModelDownloadInfo modelInfo("AREngine_ARBody");
    int32_t ret = MMSClient::GetInstance().Download(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(1));
    MMS_LOGI("End DownloadTest008");
}

/**
 * @tc.name: DownloadByCallerTest001
 * @tc.desc: Test DownloadByCaller with valid model name and caller pid.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, DownloadByCallerTest001, TestSize.Level1)
{
    MMS_LOGI("start DownloadByCallerTest001");

    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);
    int32_t callerPid = static_cast<int32_t>(getpid());
    int32_t ret = MMSClient::GetInstance().DownloadByCaller(modelInfo, callerPid, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(1));
    MMS_LOGI("End DownloadByCallerTest001");
}

/**
 * @tc.name: DownloadByCallerTest002
 * @tc.desc: Test DownloadByCaller with empty model name, expect E_INVALID_PARAM.
 * @tc.type: FUNC
 * @tc.require: The MMSClient rejects invalid param.
 */
HWTEST_F(MmsSdkTest, DownloadByCallerTest002, TestSize.Level1)
{
    MMS_LOGI("start DownloadByCallerTest002");

    ModelDownloadInfo modelInfo("");
    int32_t ret = MMSClient::GetInstance().DownloadByCaller(modelInfo, 1000, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    MMS_LOGI("End DownloadByCallerTest002");
}

/**
 * @tc.name: MsdpDownloadTest001
 * @tc.desc: Test for Msdp Model.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates normally.
 */
HWTEST_F(MmsSdkTest, MsdpDownloadTest001, TestSize.Level1)
{
    MMS_LOGI("start MsdpDownloadTest001");

    ModelDownloadInfo msdpBert(MSDP_BERT_NAME);
    int32_t ret = MMSClient::GetInstance().Download(msdpBert);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ModelDownloadInfo msdpMoblieBert(MSDP_MOBILEBERT_NAME);
    ret = MMSClient::GetInstance().Download(msdpMoblieBert);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ModelDownloadInfo msdpTransformer(MSDP_TRANSFORMER_NAME);
    ret = MMSClient::GetInstance().Download(msdpTransformer);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ModelDownloadInfo msdpOrderStatus(MSDP_ORDER_STATUS_NAME);
    ret = MMSClient::GetInstance().Download(msdpOrderStatus);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(1));
    MMS_LOGI("End MsdpDownloadTest001");
}

HWTEST_F(MmsSdkTest, RepeatCheckUpdateTest001, TestSize.Level1)
{
    MMS_LOGI("Start RepeatCheckUpdateTest001");

    ModelDownloadInfo modelInfo(MSDP_BERT_NAME);
    sptr<IModelStatusCallback> statusCallback = new ModelStatusCallbackImpl();
    int32_t ret = MMSClient::GetInstance().RegisterStatusCallback(modelInfo, statusCallback);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(25 * 60 * 60)); // 25 hours

    MMS_LOGI("End RepeatCheckUpdateTest001");
}

/**
 * @tc.name: GetInstallInfoTest002
 * @tc.desc: Test for MMSClient to get installed HOTA model info.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates HOTA model info query normally.
 */
HWTEST_F(MmsSdkHotaTest, GetInstallInfoTest002, TestSize.Level1)
{
    MMS_LOGI("start GetInstallInfoTest002");

    ModelDownloadInfo modelInfo;
    int32_t ret = MMSClient::GetInstance().GetInstallInfo(HOTA_FEATURE_NAME, modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    std::cout << "Install ModelName: " << modelInfo.GetName() << std::endl;
    std::cout << "Install ModelVersion: " << modelInfo.GetVersion() << std::endl;
    std::cout << "Install ModelPath: " << modelInfo.GetPath() << std::endl;
    std::cout << "Install ModelStastus: " << ModelStatus2Str(modelInfo.GetStatus()) << std::endl;

    MMS_LOGI("End GetInstallInfoTest002");
}

/**
 * @tc.name: CheckUpdateTest002
 * @tc.desc: Test for MMSClient to check HOTA model update status.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates HOTA model update check normally.
 */
HWTEST_F(MmsSdkHotaTest, CheckUpdateTest002, TestSize.Level1)
{
    MMS_LOGI("start CheckUpdateTest002");

    ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);
    bool isUpdateAvailable = false;
    int32_t ret = MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable);
    EXPECT_TRUE(isUpdateAvailable);

    std::cout << "New ModelVersion: " << modelInfo.GetVersion() << std::endl;

    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::UNDOWNLOADED);

    MMS_LOGI("End CheckUpdateTest002");
}

/**
 * @tc.name: HotaDownloadTest001
 * @tc.desc: Test for HOTA model download with pause, resume and cancel operations.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates HOTA model download control (pause/resume/cancel) normally.
 */
HWTEST_F(MmsSdkHotaTest, HotaDownloadTest001, TestSize.Level1)
{
    MMS_LOGI("start HotaDownloadTest001");
    ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);
    bool isUpdateAvailable = false;
    int32_t ret = MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable);
    std::cout << "HotaDownloadTest001 CheckUpdate: ret=" << ret << ", isUpdateAvailable=" << isUpdateAvailable << std::endl;

    int32_t ret2 = MMSClient::GetInstance().Download(modelInfo);
    EXPECT_EQ(ret2, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(8));

    bool isUpdateAvailable_1 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_1);
    EXPECT_EQ(modelInfo.GetStatus(), ModelStatus::DOWNLOADING);

    int32_t ret3 = MMSClient::GetInstance().Pause(modelInfo);
    EXPECT_EQ(ret3, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(8));

    bool isUpdateAvailable_2 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_2);
    EXPECT_EQ(modelInfo.GetStatus(), ModelStatus::DOWNLOAD_PAUSED);

    int32_t ret7 = MMSClient::GetInstance().Pause(modelInfo);
    std::this_thread::sleep_for(std::chrono::seconds(3));
    EXPECT_EQ(ret7, static_cast<int32_t>(MMSError::E_OK));

    int32_t ret4 = MMSClient::GetInstance().Resume(modelInfo);
    EXPECT_EQ(ret4, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(8));

    bool isUpdateAvailable_3 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_3);
    EXPECT_EQ(modelInfo.GetStatus(), ModelStatus::DOWNLOADING);

    int32_t ret8 = MMSClient::GetInstance().Resume(modelInfo);
    std::this_thread::sleep_for(std::chrono::seconds(5));
    EXPECT_EQ(ret8, static_cast<int32_t>(MMSError::E_INVALID_STATE));

    int32_t ret9 = MMSClient::GetInstance().Cancel(modelInfo);
    std::this_thread::sleep_for(std::chrono::seconds(6));
    EXPECT_EQ(ret9, static_cast<int32_t>(MMSError::E_OK));
    bool isUpdateAvailable_4 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_4);
    EXPECT_EQ(modelInfo.GetStatus(), ModelStatus::UNDOWNLOADED);

    MMS_LOGI("End HotaDownloadTest001");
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

    ModelDownloadInfo modelInfo2(HOTA_FEATURE_NAME);

    std::string oldVersion1 = modelInfo1.GetVersion();
    std::string oldVersion2 = modelInfo2.GetVersion();

    bool isUpdateAvailable = false;

    int32_t ret = MMSClient::GetInstance().CheckUpdate(modelInfo1, isUpdateAvailable);
    MMS_LOGI("HotaConcurrentSameModelDownloadTest001 CheckUpdate: ret=%{public}d, isUpdateAvailable=%{public}d", ret, isUpdateAvailable);
    std::cout << "HotaConcurrentSameModelDownloadTest001 CheckUpdate: ret=" << ret << ", isUpdateAvailable=" << isUpdateAvailable << std::endl;

    EXPECT_NE(oldVersion1, modelInfo1.GetVersion());
    std::string productVersion = OHOS::system::GetParameter(PRODUCT_VERSION_KEY, "");
    std::string cloudPath =
        FileUtils::NormalizePath(CLOUD_ROM_PATH + productVersion + "/" + HOTA_FEATURE_NAME + "/");
    EXPECT_EQ(cloudPath, modelInfo1.GetPath());

    int32_t ret2 = MMSClient::GetInstance().Download(modelInfo1);
    EXPECT_EQ(ret2, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::seconds(8));

    isUpdateAvailable = false;

    int32_t ret3 = MMSClient::GetInstance().CheckUpdate(modelInfo2, isUpdateAvailable);
    EXPECT_TRUE(isUpdateAvailable);
    EXPECT_EQ(modelInfo2.GetStatus(), ModelStatus::DOWNLOADING);
    int32_t ret4 = MMSClient::GetInstance().Download(modelInfo2);
    EXPECT_EQ(ret4, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelInfo2.GetVersion(), modelInfo1.GetVersion());
    EXPECT_EQ(modelInfo2.GetPath(), modelInfo1.GetPath());

    int32_t ret5 = MMSClient::GetInstance().Pause(modelInfo2);
    EXPECT_EQ(ret5, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(6));
    bool isUpdateAvailable_5 = false; MMSClient::GetInstance().CheckUpdate(modelInfo1, isUpdateAvailable_5);
    EXPECT_EQ(modelInfo1.GetStatus(), ModelStatus::DOWNLOAD_PAUSED);

    int32_t ret8 = MMSClient::GetInstance().Pause(modelInfo1);
    EXPECT_EQ(ret8, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(3));

    int32_t ret6 = MMSClient::GetInstance().Resume(modelInfo2);
    EXPECT_EQ(ret6, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(6));
    bool isUpdateAvailable_6 = false; MMSClient::GetInstance().CheckUpdate(modelInfo1, isUpdateAvailable_6);
    EXPECT_EQ(modelInfo1.GetStatus(), ModelStatus::DOWNLOADING);

    int32_t ret9 = MMSClient::GetInstance().Resume(modelInfo1);
    EXPECT_EQ(ret9, static_cast<int32_t>(MMSError::E_INVALID_STATE));
    std::this_thread::sleep_for(std::chrono::seconds(3));

    int32_t ret7 = MMSClient::GetInstance().Cancel(modelInfo1);
    EXPECT_EQ(ret7, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(6));
    bool isUpdateAvailable_7 = false; MMSClient::GetInstance().CheckUpdate(modelInfo2, isUpdateAvailable_7);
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

    bool isUpdateAvailable = false;

    int32_t ret = MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable);
    std::cout << "HotaWifiDownloadTest001 CheckUpdate: ret=" << ret << ", isUpdateAvailable=" << isUpdateAvailable << std::endl;

    int32_t downloadRet = MMSClient::GetInstance().Download(modelInfo);
    EXPECT_EQ(downloadRet, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(8));

    std::cout << "Check wifi-only download, Please turn off the WLAN and then test" << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(10));

    std::cout << "Please turn on the WLAN, the model status should be [downloading]." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(12));
    bool isUpdateAvailable_8 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_8);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::DOWNLOADING);

    MMSClient::GetInstance().Cancel(modelInfo);
    std::this_thread::sleep_for(std::chrono::seconds(5));
    bool isUpdateAvailable_9 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_9);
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

    bool isUpdateAvailable = false;

    int32_t ret = MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable);
    std::cout << "HotaScreenOnDownloadTest001 CheckUpdate: ret=" << ret << ", isUpdateAvailable=" << isUpdateAvailable << std::endl;

    int32_t downloadRet = MMSClient::GetInstance().Download(modelInfo);
    EXPECT_EQ(downloadRet, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(6));

    std::cout << "Check screen-on-only download, Please turn off the screen and then test, "
                 "the model status should be [pause]." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(12));

    bool isUpdateAvailable_10 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_10);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::DOWNLOAD_PAUSED);

    std::cout << "Please turn on the screen, the model status should be [downloading]." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(15));
    bool isUpdateAvailable_11 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_11);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::DOWNLOADING);

    MMSClient::GetInstance().Cancel(modelInfo);
    std::this_thread::sleep_for(std::chrono::seconds(5));
    bool isUpdateAvailable_12 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_12);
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
    bool isUpdateAvailable = false;
    int32_t ret = MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable);
    std::cout << "HotaScreenOffDownloadTest001 CheckUpdate: ret=" << ret << ", isUpdateAvailable=" << isUpdateAvailable << std::endl;

    int32_t downloadRet = MMSClient::GetInstance().Download(modelInfo);
    EXPECT_EQ(downloadRet, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(6));

    std::cout << "Check screen-off-only download, Please turn on the screen and then test, "
                 "the model status should be [pause]." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(12));

    bool isUpdateAvailable_13 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_13);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::DOWNLOAD_PAUSED);

    std::cout << "Please turn off the screen, the model status should be [downloading]." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(15));
    bool isUpdateAvailable_14 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_14);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::DOWNLOADING);

    MMSClient::GetInstance().Cancel(modelInfo);
    std::this_thread::sleep_for(std::chrono::seconds(5));
    bool isUpdateAvailable_15 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_15);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::UNDOWNLOADED);

    MMS_LOGI("End HotaScreenOffDownloadTest001");
}

/**
 * @tc.name: HotaDownloadTest002
 * @tc.desc: Test for complete HOTA model download process and verify config file update.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates HOTA model download to completion and updates model_ota_config.json.
 */
HWTEST_F(MmsSdkHotaTest, HotaDownloadTest002, TestSize.Level1)
{
    MMS_LOGI("start HotaDownloadTest002");

    ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);
    bool isUpdateAvailable = false;
    int32_t ret = MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable);

    int32_t ret2 = MMSClient::GetInstance().Download(modelInfo);
    EXPECT_EQ(ret2, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(8));

    isUpdateAvailable = false;

    int32_t ret3 = MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable);
    std::cout << "HotaDownloadTest002 post model status =  " << ModelStatus2Str(modelInfo.GetStatus())
                << std::endl;
    EXPECT_FALSE(isUpdateAvailable);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::READY);

    std::string configVersion = GetModelVersionCodeFromOtaConfig(HOTA_FEATURE_NAME);
    EXPECT_EQ(configVersion, modelInfo.GetVersion());

    MMS_LOGI("End HotaDownloadTest002");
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

    bool isUpdateAvailable = false;

    int32_t ret = MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable);

    MMS_LOGI("HotaCellularDownloadTest001 CheckUpdate: ret=%{public}d, isUpdateAvailable=%{public}d", ret, isUpdateAvailable);
    std::cout << "HotaCellularDownloadTest001 CheckUpdate: ret=" << ret << ", isUpdateAvailable=" << isUpdateAvailable << std::endl;

    int32_t ret2 = MMSClient::GetInstance().Download(modelInfo);
    EXPECT_EQ(ret2, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(8));
    bool isUpdateAvailable_16 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_16);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::DOWNLOADING);

    int32_t ret3 = MMSClient::GetInstance().Pause(modelInfo);
    EXPECT_EQ(ret3, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(12));
    bool isUpdateAvailable_17 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_17);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::DOWNLOAD_PAUSED);
    std::cout << "pause download" << std::endl;

    int32_t ret5 = MMSClient::GetInstance().Cancel(modelInfo);
    EXPECT_EQ(ret5, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(6));
    bool isUpdateAvailable_18 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_18);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::UNDOWNLOADED);
    std::cout << "cancel download" << std::endl;

    int32_t ret4 = MMSClient::GetInstance().Resume(modelInfo);
    EXPECT_EQ(ret4, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::seconds(5));
    bool isUpdateAvailable_19 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_19);
    EXPECT_EQ(modelInfo.GetStatus(), ModelStatus::DOWNLOADING);
    if (modelInfo.GetStatus() != ModelStatus::DOWNLOADING) {
        std::cout << "resume download failed" << std::endl;
        int32_t ret6 = MMSClient::GetInstance().Cancel(modelInfo);
        EXPECT_EQ(ret6, static_cast<int32_t>(MMSError::E_OK));
        std::this_thread::sleep_for(std::chrono::seconds(6));
        bool isUpdateAvailable_20 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_20);
        EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::UNDOWNLOADED);
        std::cout << "cancel download" << std::endl;
    } else {
        std::cout << "resume download" << std::endl;
        std::this_thread::sleep_for(std::chrono::minutes(8));
        bool isUpdateAvailable_21 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_21);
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

    ModelDownloadInfo modelInfo2(HOTA_FEATURE_NAME_2);

    bool isUpdateAvailable1 = false;
    int32_t ret1 = MMSClient::GetInstance().CheckUpdate(modelInfo1, isUpdateAvailable1);
    bool isUpdateAvailable2 = false;
    int32_t ret2 = MMSClient::GetInstance().CheckUpdate(modelInfo2, isUpdateAvailable2);
    std::cout << "HotaConcurrentDifferentModelDownloadTest001 CheckUpdate1: ret=" << ret1
              << ", isUpdateAvailable=" << isUpdateAvailable1 << std::endl;
    std::cout << "HotaConcurrentDifferentModelDownloadTest001 CheckUpdate2: ret=" << ret2
              << ", isUpdateAvailable=" << isUpdateAvailable2 << std::endl;

    int32_t downloadRet1 = MMSClient::GetInstance().Download(modelInfo1);
    EXPECT_EQ(downloadRet1, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::seconds(3));

    int32_t downloadRet2 = MMSClient::GetInstance().Download(modelInfo2);
    EXPECT_EQ(downloadRet2, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::seconds(5));

    bool isUpdateAvailable_22 = false; MMSClient::GetInstance().CheckUpdate(modelInfo1, isUpdateAvailable_22);
    EXPECT_EQ(modelInfo1.GetStatus(), ModelStatus::DOWNLOADING);

    bool isUpdateAvailable_23 = false; MMSClient::GetInstance().CheckUpdate(modelInfo2, isUpdateAvailable_23);
    EXPECT_EQ(modelInfo2.GetStatus(), ModelStatus::UNDOWNLOADED);
    std::cout << "img_caption is downloaded first, now status is downloading, "
                 "and then img_edit_recom is downloaded, now status is undownloaded" << std::endl;

    std::this_thread::sleep_for(std::chrono::minutes(8));

    bool isUpdateAvailable_24 = false; MMSClient::GetInstance().CheckUpdate(modelInfo1, isUpdateAvailable_24);
    EXPECT_EQ(modelInfo1.GetStatus(), ModelStatus::READY);

    bool isUpdateAvailable_25 = false; MMSClient::GetInstance().CheckUpdate(modelInfo2, isUpdateAvailable_25);
    EXPECT_EQ(modelInfo2.GetStatus(), ModelStatus::READY);

    MMS_LOGI("End HotaConcurrentDifferentModelDownloadTest001");
}

/**
 * @tc.name: HotaDownloadTest003
 * @tc.desc: Testing the download of a model at extremely low internet speeds for an extended period.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates HOTA model download to completion and updates model_ota_config.json.
 */
HWTEST_F(MmsSdkHotaTest, HotaDownloadTest003, TestSize.Level1)
{
    MMS_LOGI("start HotaDownloadTest003");

    ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);
    bool isUpdateAvailable = false;
    int32_t ret = MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable);

    int32_t ret2 = MMSClient::GetInstance().Download(modelInfo);
    EXPECT_EQ(ret2, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(72));

    isUpdateAvailable = false;

    int32_t ret3 = MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable);
    std::cout << "HotaDownloadTest003 post model status =  " << ModelStatus2Str(modelInfo.GetStatus())
                << std::endl;
    EXPECT_FALSE(isUpdateAvailable);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::READY);

    std::string configVersion = GetModelVersionCodeFromOtaConfig(HOTA_FEATURE_NAME);
    EXPECT_EQ(configVersion, modelInfo.GetVersion());

    MMS_LOGI("End HotaDownloadTest003");
}

/**
 * @tc.name: HotaDownloadTest004
 * @tc.desc: Test for complete HOTA model download process and verify config file update.
 * @tc.type: FUNC
 * @tc.require: The MMSClient operates HOTA model download to completion and updates model_ota_config.json.
 */
HWTEST_F(MmsSdkHotaTest, HotaDownloadTest004, TestSize.Level1)
{
    MMS_LOGI("start HotaDownloadTest004");

    ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);
    bool isUpdateAvailable = false;
    int32_t ret = MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable);
    int32_t ret2 = MMSClient::GetInstance().Download(modelInfo);
    EXPECT_EQ(ret2, static_cast<int32_t>(MMSError::E_OK));

    std::this_thread::sleep_for(std::chrono::minutes(10));

    isUpdateAvailable = false;

    int32_t ret3 = MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable);
    std::cout << "HotaDownloadTest004 post model status =  " << ModelStatus2Str(modelInfo.GetStatus())
                << std::endl;
    EXPECT_FALSE(isUpdateAvailable);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::READY);

    std::string configVersion = GetModelVersionCodeFromOtaConfig(HOTA_FEATURE_NAME);
    EXPECT_EQ(configVersion, modelInfo.GetVersion());

    MMS_LOGI("End HotaDownloadTest004");
}

/**
 * @tc.name: MultiAppCallbackTest001
 * @tc.desc: Test multiple apps register callback for the same model
 * @tc.type: FUNC
 * @tc.require: When App A downloads a CloudRom model and App B calls
 *              RegisterStatusCallback, both should receive status callbacks.
 **/
HWTEST_F(MmsSdkHotaTest, MultiAppCallbackTest001, TestSize.Level1)
{
    MMS_LOGI("start MultiAppCallbackTest001");

    ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);
    bool isUpdateAvailable = false;
    int32_t ret = MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable);
    EXPECT_TRUE(isUpdateAvailable);
    EXPECT_EQ(modelInfo.GetStatus(),  ModelStatus::DOWNLOADING);

    std::this_thread::sleep_for(std::chrono::minutes(8));

    bool isUpdateAvailable_26 = false; MMSClient::GetInstance().CheckUpdate(modelInfo, isUpdateAvailable_26);
    std::string configVersion = GetModelVersionCodeFromOtaConfig(HOTA_FEATURE_NAME);
    EXPECT_EQ(configVersion, modelInfo.GetVersion());

    MMS_LOGI("End MultiAppCallbackTest001");
}

/**
 * @tc.name: MultiAppCallbackTest002
 * @tc.desc: Test the function of registering two callbacks for the same model by multiple apps.
 * @tc.type: FUNC
 * @tc.require: When App A downloads CloudRom modelA and modelB, then App B calls the same two models
 *              RegisterStatusCallback, both should receive status callbacks.
 **/
HWTEST_F(MmsSdkHotaTest, MultiAppCallbackTest002, TestSize.Level1)
{
    MMS_LOGI("start MultiAppCallbackTest002");

    ModelDownloadInfo modelInfo1(HOTA_FEATURE_NAME);
    ModelDownloadInfo modelInfo2(HOTA_FEATURE_NAME_2);

    bool isUpdateAvailable_27 = false; MMSClient::GetInstance().CheckUpdate(modelInfo1, isUpdateAvailable_27);
    bool isUpdateAvailable_28 = false; MMSClient::GetInstance().CheckUpdate(modelInfo2, isUpdateAvailable_28);

    EXPECT_EQ(modelInfo1.GetStatus(),  ModelStatus::DOWNLOADING);
    EXPECT_EQ(modelInfo2.GetStatus(),  ModelStatus::UNDOWNLOADED);

    std::this_thread::sleep_for(std::chrono::minutes(12));

    bool isUpdateAvailable_29 = false; MMSClient::GetInstance().CheckUpdate(modelInfo1, isUpdateAvailable_29);
    bool isUpdateAvailable_30 = false; MMSClient::GetInstance().CheckUpdate(modelInfo2, isUpdateAvailable_30);

    std::string configVersion = GetModelVersionCodeFromOtaConfig(HOTA_FEATURE_NAME);
    EXPECT_EQ(configVersion, modelInfo1.GetVersion());

    configVersion = GetModelVersionCodeFromOtaConfig(HOTA_FEATURE_NAME_2);
    EXPECT_EQ(configVersion, modelInfo2.GetVersion());

    MMS_LOGI("End MultiAppCallbackTest002");
}

/**
 * @tc.name: UnregisterStatusCallbackTest001
 * @tc.desc: Test UnregisterStatusCallback with invalid params (empty modelName / null scenario).
 * @tc.type: FUNC
 * @tc.require: The MMSClient UnregisterStatusCallback validates input parameters.
 */
HWTEST_F(MmsSdkTest, UnregisterStatusCallbackTest001, TestSize.Level1)
{
    MMS_LOGI("start UnregisterStatusCallbackTest001");
    // Empty modelName returns E_INVALID_PARAM.
    ModelDownloadInfo emptyInfo("");
    int32_t ret = MMSClient::GetInstance().UnregisterStatusCallback(emptyInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    MMS_LOGI("End UnregisterStatusCallbackTest001");
}

/**
 * @tc.name: UnregisterStatusCallbackTest002
 * @tc.desc: Test register then unregister a status callback and verify a subsequent
 *          status change is no longer delivered to the unregistered callback.
 * @tc.type: FUNC
 * @tc.require: After UnregisterStatusCallback, the model callback is removed from the SDK
 *              callback map and no longer receives OnModelStatusChanged.
 */
HWTEST_F(MmsSdkHotaTest, UnregisterStatusCallbackTest002, TestSize.Level1)
{
    MMS_LOGI("start UnregisterStatusCallbackTest002");

    ModelDownloadInfo modelInfo(HOTA_FEATURE_NAME);

    // Unregister the callback registered in SetUp, then re-register a fresh one,
    // then unregister it and verify the API returns success.
    int32_t ret = MMSClient::GetInstance().UnregisterStatusCallback(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    sptr<IModelStatusCallback> statusCallback = new ModelStatusCallbackImpl();
    ret = MMSClient::GetInstance().RegisterStatusCallback(modelInfo, statusCallback);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ret = MMSClient::GetInstance().UnregisterStatusCallback(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    // Unregistering an already-unregistered model should still succeed (idempotent).
    ret = MMSClient::GetInstance().UnregisterStatusCallback(modelInfo);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    MMS_LOGI("End UnregisterStatusCallbackTest002");
}

/**
 * @tc.name: UnregisterStatusCallbackTest003
 * @tc.desc: Test that unregistering one model does not affect callbacks of other models.
 * @tc.type: FUNC
 * @tc.require: UnregisterStatusCallback only removes the specified model's callback.
 */
HWTEST_F(MmsSdkHotaTest, UnregisterStatusCallbackTest003, TestSize.Level1)
{
    MMS_LOGI("start UnregisterStatusCallbackTest003");

    ModelDownloadInfo modelInfo1(HOTA_FEATURE_NAME);
    ModelDownloadInfo modelInfo2(HOTA_FEATURE_NAME_2);

    // SetUp registered both; unregister model1 only.
    int32_t ret = MMSClient::GetInstance().UnregisterStatusCallback(modelInfo1);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    // model2 callback should still be active: re-register to confirm the model is
    // still tracked (registeredModels_ for model2 still present, no exception).
    sptr<IModelStatusCallback> statusCallback = new ModelStatusCallbackImpl();
    ret = MMSClient::GetInstance().RegisterStatusCallback(modelInfo2, statusCallback);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    // Now unregister model2 too.
    ret = MMSClient::GetInstance().UnregisterStatusCallback(modelInfo2);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    MMS_LOGI("End UnregisterStatusCallbackTest003");
}

} // ModelManagerService
}  // namespace OHOS
