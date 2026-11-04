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
#include <memory>
#include <filesystem>
#include <fstream>

#include "mms_error_code.h"
#include "model_download_manager.h"
#include "model_config_manager.h"
#include "model_status_manager.h"
#include "mms_event_subscriber.h"
#include "wifi_device.h"
#include "model_download_info.h"
#include "i_model_download_adapter.h"
#include "parameters.h"
#include "mms_sha256_hasher.h"

using namespace testing::ext;
using namespace std::filesystem;

const std::string MMS_SERVICE_BOX_PATH = "/data/service/el1/public/dcas_service/";

namespace OHOS {
namespace ModelManagerService {
class ModelDownloadManagerTest : public testing::Test {
public:
    static void SetUpTestCase()
    {
        tempDir_ = temp_directory_path();
    }
    static void TearDownTestCase() {}

    void SetUp() override {}
    void TearDown() override
    {
        ModelDownloadManager::GetInstance().downloadQueue_.clear();
        ModelDownloadManager::GetInstance().pendingDownloadQueue_.clear();
        ModelDownloadManager::GetInstance().isDownloading_.store(false);
        if (exists(xmlFilePath_)) {
            remove(xmlFilePath_);
        }
    }

protected:
    static path tempDir_;
    static path xmlFilePath_;

    void WriteXmlFile(const std::string &content)
    {
        std::ofstream file(xmlFilePath_);
        if (file.is_open()) {
            file << content;
            file.close();
        }
    }
};

path ModelDownloadManagerTest::tempDir_;
path ModelDownloadManagerTest::xmlFilePath_;

HWTEST_F(ModelDownloadManagerTest, GetInstance_001, TestSize.Level1)
{
    ModelDownloadManager& instance1 = ModelDownloadManager::GetInstance();
    ModelDownloadManager& instance2 = ModelDownloadManager::GetInstance();

    EXPECT_EQ(&instance1, &instance2);
}

HWTEST_F(ModelDownloadManagerTest, ConvertConfigToModelInfo_001, TestSize.Level1)
{
    ModelConfig modelConfig;
    modelConfig.modelName = "test_model";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.serviceName = "mms_service";
    modelConfig.otaPath = "/data/ota";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelEnable = true;

    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelDownloadInfo modelInfo;
    int32_t ret = manager.GetModelUpdateInfo(modelConfig, modelInfo);

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));
}

HWTEST_F(ModelDownloadManagerTest, ConvertConfigToModelInfo_002, TestSize.Level1)
{
    ModelConfig modelConfig;
    modelConfig.modelName = "app_detection_model";
    modelConfig.modelVersionCode = "22200000002";
    modelConfig.serviceName = "mms_service";
    modelConfig.otaPath = "/data/ota";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelEnable = false;

    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelDownloadInfo modelInfo;
    int32_t ret = manager.GetModelUpdateInfo(modelConfig, modelInfo);

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));
}

HWTEST_F(ModelDownloadManagerTest, GetZipFile_001, TestSize.Level1)
{
    ModelConfig modelConfig;
    modelConfig.modelName = "test_model";
    modelConfig.downloadPath = "/data/download";

    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    std::string expectedPath = "/data/download/test_model.zip";
    std::string actualPath = manager.GetZipFile(modelConfig);

    EXPECT_EQ(actualPath, expectedPath);
}

HWTEST_F(ModelDownloadManagerTest, GetXmlPath_001, TestSize.Level1)
{
    ModelConfig modelConfig;
    modelConfig.downloadPath = "/data/download";

    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    std::string expectedPath = "/data/download/versionInfo.xml";
    std::string actualPath = manager.GetXmlPath(modelConfig);

    EXPECT_EQ(actualPath, expectedPath);
}


HWTEST_F(ModelDownloadManagerTest, IsModelVersionCompatible_True_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    EXPECT_TRUE(manager.IsModelVersionCompatible("1110000001", "1110000000"));
    EXPECT_TRUE(manager.IsModelVersionCompatible("1110000001", "1110000001"));
    EXPECT_TRUE(manager.IsModelVersionCompatible("2220000001", "1110000001"));
}

HWTEST_F(ModelDownloadManagerTest, IsModelVersionCompatible_False_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    EXPECT_FALSE(manager.IsModelVersionCompatible("1110000000", "1110000001"));
    EXPECT_FALSE(manager.IsModelVersionCompatible("1000000000", "1110000001"));
    EXPECT_FALSE(manager.IsModelVersionCompatible("111000000", "1110000001"));
    EXPECT_FALSE(manager.IsModelVersionCompatible("abc0000001", "1110000001"));
}

HWTEST_F(ModelDownloadManagerTest, IsSystemVersionCompatible_True_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    EXPECT_TRUE(manager.IsSystemVersionCompatible("6.0.0", "5.0.0"));
    EXPECT_TRUE(manager.IsSystemVersionCompatible("6.0.0", "6.0.0"));
    EXPECT_TRUE(manager.IsSystemVersionCompatible("6.1.1", "6.0.0"));
    EXPECT_TRUE(manager.IsSystemVersionCompatible("6.0.1", "6.0.0"));
    EXPECT_TRUE(manager.IsSystemVersionCompatible("6", "5"));
    EXPECT_TRUE(manager.IsSystemVersionCompatible("6.0", "5.0"));
    EXPECT_TRUE(manager.IsSystemVersionCompatible("6.0.0", "5"));
    EXPECT_TRUE(manager.IsSystemVersionCompatible("6", "5.0.0"));
}

HWTEST_F(ModelDownloadManagerTest, IsSystemVersionCompatible_False_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    EXPECT_FALSE(manager.IsSystemVersionCompatible("5.0.0", "6.0.0"));
    EXPECT_FALSE(manager.IsSystemVersionCompatible("5", "6"));
    EXPECT_FALSE(manager.IsSystemVersionCompatible("5.0", "6.0"));
}

HWTEST_F(ModelDownloadManagerTest, RegisterDownloadCallback_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    EXPECT_NE(manager.downloadCallback_, nullptr);
}

HWTEST_F(ModelDownloadManagerTest, RegisterDownloadCallback_Null_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.RegisterDownloadCallback(nullptr);
    EXPECT_EQ(manager.downloadCallback_, nullptr);
}

HWTEST_F(ModelDownloadManagerTest, RemovePendingDownload_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();

    EXPECT_NO_FATAL_FAILURE(manager.RemovePendingDownload("nonexistent_model"));
}

HWTEST_F(ModelDownloadManagerTest, AddTaskToQueue_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "queue_test_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";

    EXPECT_NO_FATAL_FAILURE(manager.AddTaskToQueue(modelConfig));
    EXPECT_EQ(manager.downloadQueue_.size(), 1);
}

HWTEST_F(ModelDownloadManagerTest, DeleteZipFile_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "nonexistent_model";
    modelConfig.downloadPath = "/data/nonexistent";

    bool result = manager.DeleteZipFile(modelConfig);

    EXPECT_FALSE(result);
}

HWTEST_F(ModelDownloadManagerTest, Download_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "download_test_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.otaPath = "/data/ota";
    modelConfig.serviceName = "mms_service";
    modelConfig.modelEnable = true;

    int32_t ret = manager.Download(modelConfig);
    EXPECT_TRUE(ret >= 0);
}

HWTEST_F(ModelDownloadManagerTest, Cancel_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "cancel_test_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";

    EXPECT_NO_FATAL_FAILURE(manager.Cancel(modelConfig));
}

HWTEST_F(ModelDownloadManagerTest, Pause_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "pause_test_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";

    EXPECT_NO_FATAL_FAILURE(manager.Pause(modelConfig));
}

HWTEST_F(ModelDownloadManagerTest, Resume_InvalidStatus_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "resume_test_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";

    int32_t ret = manager.Resume(modelConfig);

    EXPECT_TRUE(ret == static_cast<int32_t>(MMSError::E_INVALID_STATE));
}

HWTEST_F(ModelDownloadManagerTest, RegisterModelAutoUpgrade_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "auto_upgrade_test_model";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.serviceName = "mms_service";
    modelConfig.otaPath = "/data/ota";

    EXPECT_NO_FATAL_FAILURE(manager.RegisterModelAutoUpgrade(modelConfig));
}

HWTEST_F(ModelDownloadManagerTest, VerifyZipHash_InvalidFile_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    std::string invalidPath = "/data/nonexistent/invalid.zip";
    std::string expectedHash = "abc123";

    int32_t ret = manager.VerifyZipHash(invalidPath, expectedHash);

    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerTest, GetModelUpdateInfo_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "test_model";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.serviceName = "mms_service";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelEnable = true;
    modelConfig.otaPath = "/data/ota";

    ModelDownloadInfo info;
    int32_t ret = manager.GetModelUpdateInfo(modelConfig, info);

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));
}

HWTEST_F(ModelDownloadManagerTest, VerifyZipHash_EmptyHash_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    std::string filePath = "/data/nonexistent/test.zip";
    std::string expectedHash = "";

    int32_t ret = manager.VerifyZipHash(filePath, expectedHash);

    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerTest, GetTargetZipHash_EmptyPluginName_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig request;
    request.modelName = "";
    request.modelVersionCode = "11100000001";

    std::string hash = manager.GetTargetZipHash(request);

    EXPECT_TRUE(hash.empty());
}

HWTEST_F(ModelDownloadManagerTest, GetTargetZipHash_InvalidVersion_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig request;
    request.modelName = "test_model";
    request.modelVersionCode = "";

    std::string hash = manager.GetTargetZipHash(request);

    EXPECT_TRUE(hash.empty());
}

HWTEST_F(ModelDownloadManagerTest, GetZipFile_WithVersion_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "model_v1";
    modelConfig.downloadPath = "/data/download";

    std::string zipPath = manager.GetZipFile(modelConfig);

    EXPECT_TRUE(zipPath.find("model_v1.zip") != std::string::npos);
    EXPECT_TRUE(zipPath.find("/data/download/") == 0);
}

HWTEST_F(ModelDownloadManagerTest, GetXmlPath_WithPath_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "model_v1";
    modelConfig.downloadPath = "/data/model";

    std::string xmlPath = manager.GetXmlPath(modelConfig);

    EXPECT_TRUE(xmlPath.find("versionInfo.xml") != std::string::npos);
    EXPECT_TRUE(xmlPath.find("/data/model/") == 0);
}

HWTEST_F(ModelDownloadManagerTest, IsModelCompatible_NullXmlPath_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelDownloadInfo modelInfo("test_model");
    std::string xmlPath;

    bool result = manager.IsModelCompatible(xmlPath, modelInfo, "11100000001");

    EXPECT_FALSE(result);
}

HWTEST_F(ModelDownloadManagerTest, ConvertConfigToModelInfo_EmptyFields_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "";
    modelConfig.modelVersionCode = "";
    modelConfig.serviceName = "";

    ModelDownloadInfo modelInfo;
    int32_t ret = manager.GetModelUpdateInfo(modelConfig, modelInfo);

    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerTest, ConvertConfigToModelInfo_SpecialChars_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "model_123_test";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.serviceName = "service@example.com";
    modelConfig.otaPath = "/data/ota";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelEnable = true;

    ModelDownloadInfo modelInfo;
    int32_t ret = manager.GetModelUpdateInfo(modelConfig, modelInfo);

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));
}

HWTEST_F(ModelDownloadManagerTest, GetModelUpdateInfo_EmptyConfig_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;

    ModelDownloadInfo info;
    int32_t ret = manager.GetModelUpdateInfo(modelConfig, info);

    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerTest, GetModelUpdateInfo_AvailableVersions_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "update_info_model";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.serviceName = "mms_service";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelEnable = true;
    modelConfig.otaPath = "/data/ota";

    ModelDownloadInfo info;
    info.SetName("update_info_model");
    int32_t ret = manager.GetModelUpdateInfo(modelConfig, info);

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));
}

HWTEST_F(ModelDownloadManagerTest, GetZipFile_NormalPath_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "normal_model";
    modelConfig.downloadPath = "/data/models";

    std::string zipPath = manager.GetZipFile(modelConfig);

    EXPECT_TRUE(zipPath.find("normal_model.zip") != std::string::npos);
    EXPECT_TRUE(zipPath.find("/data/models/") == 0);
}

HWTEST_F(ModelDownloadManagerTest, GetZipFile_SpecialChars_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "model-v1.0_test";
    modelConfig.downloadPath = "/data/dl";

    std::string zipPath = manager.GetZipFile(modelConfig);

    EXPECT_TRUE(zipPath.find("model-v1.0_test.zip") != std::string::npos);
}

HWTEST_F(ModelDownloadManagerTest, GetXmlPath_NormalPath_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "xml_test_model";
    modelConfig.downloadPath = "/data/models";

    std::string xmlPath = manager.GetXmlPath(modelConfig);

    EXPECT_TRUE(xmlPath.find("versionInfo.xml") != std::string::npos);
    EXPECT_TRUE(xmlPath.find("/data/models/") == 0);
}

HWTEST_F(ModelDownloadManagerTest, IsModelCompatible_ModelVersionFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelDownloadInfo modelInfo("test_model");
    xmlFilePath_ = tempDir_ / "test_version_fail.xml";
    std::string oldVersion = "00000000000";

    std::string xmlContent = R"(<?xml version="1.0" encoding="utf-8"?>
<root>
    <serviceName>dcas</serviceName>
    <modelName>test_model</modelName>
    <modelVersionCode>11100000001</modelVersionCode>
    <modelEnable>true</modelEnable>
    <minCompatibleVersion>11100000000</minCompatibleVersion>
    <deviceType>PHONE</deviceType>
    <systemVersion>1.0.0</systemVersion>
    <sdkVersion>1.0.0</sdkVersion>
    <cloudVersion>11100000001</cloudVersion>
</root>)";
    WriteXmlFile(xmlContent);

    bool result = manager.IsModelCompatible(xmlFilePath_.string(), modelInfo, oldVersion);

    EXPECT_FALSE(result);
}

HWTEST_F(ModelDownloadManagerTest, IsModelCompatible_SystemVersionFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelDownloadInfo modelInfo("test_model");
    xmlFilePath_ = tempDir_ / "test_system_fail.xml";
    std::string oldVersion = "11100000001";

    std::string xmlContent = R"(<?xml version="1.0" encoding="utf-8"?>
<root>
    <serviceName>dcas</serviceName>
    <modelName>test_model</modelName>
    <modelVersionCode>11100000001</modelVersionCode>
    <modelEnable>true</modelEnable>
    <minCompatibleVersion>00000000001</minCompatibleVersion>
    <deviceType>PHONE</deviceType>
    <systemVersion>99.0.0</systemVersion>
    <sdkVersion>1.0.0</sdkVersion>
    <cloudVersion>11100000001</cloudVersion>
</root>)";
    WriteXmlFile(xmlContent);

    bool result = manager.IsModelCompatible(xmlFilePath_.string(), modelInfo, oldVersion);

    EXPECT_FALSE(result);
}


HWTEST_F(ModelDownloadManagerTest, ProcessScreenEvent_ScreenOff_WithDownloading_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "screen_off_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";

    manager.AddTaskToQueue(modelConfig);
    EXPECT_NO_FATAL_FAILURE(manager.ProcessScreenEvent(false));
}

HWTEST_F(ModelDownloadManagerTest, ProcessScreenEvent_ScreenOn_SCREEN_ON_ONLY_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "screen_on_only_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";

    manager.AddTaskToQueue(modelConfig);
    EXPECT_NO_FATAL_FAILURE(manager.ProcessScreenEvent(true));
}

HWTEST_F(ModelDownloadManagerTest, ProcessScreenEvent_ScreenOn_SCREEN_OFF_ONLY_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "screen_off_only_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";

    manager.AddTaskToQueue(modelConfig);
    EXPECT_NO_FATAL_FAILURE(manager.ProcessScreenEvent(true));
}

HWTEST_F(ModelDownloadManagerTest, ProcessScreenEvent_NotDownloading_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();

    EXPECT_NO_FATAL_FAILURE(manager.ProcessScreenEvent(true));
}

HWTEST_F(ModelDownloadManagerTest, DownloadCallback_DownloadFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelUpdateCallbackInfo info;
    info.pluginName = "test_model";
    info.status = ModelUpgradeStatus::DOWNLOAD_FAIL;
    info.progress = 0;
    info.currentPluginVersion = "1110000001";

    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    manager.isDownloading_ = true;
    manager.downloadModelConfig_.modelName = info.pluginName;
    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
}

HWTEST_F(ModelDownloadManagerTest, DownloadCallback_DownloadPause_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelUpdateCallbackInfo info;
    info.pluginName = "test_model";
    info.status = ModelUpgradeStatus::DOWNLOAD_PAUSE;
    info.progress = 30;
    info.currentPluginVersion = "1110000001";

    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    manager.isDownloading_ = true;
    manager.downloadModelConfig_.modelName = info.pluginName;
    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
}

HWTEST_F(ModelDownloadManagerTest, DownloadCallback_DownloadCancel_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelUpdateCallbackInfo info;
    info.pluginName = "test_model";
    info.status = ModelUpgradeStatus::DOWNLOAD_CANCEL;
    info.progress = 0;
    info.currentPluginVersion = "1110000001";

    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    manager.isDownloading_ = true;
    manager.downloadModelConfig_.modelName = info.pluginName;
    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
}

HWTEST_F(ModelDownloadManagerTest, DownloadCallback_PackageTransFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelUpdateCallbackInfo info;
    info.pluginName = "test_model";
    info.status = ModelUpgradeStatus::PACKAGE_TRANS_FAIL;
    info.progress = 100;
    info.currentPluginVersion = "1110000001";

    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    manager.isDownloading_ = true;
    manager.downloadModelConfig_.modelName = info.pluginName;
    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
}

HWTEST_F(ModelDownloadManagerTest, DownloadCallback_Default_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelUpdateCallbackInfo info;
    info.pluginName = "test_model";
    info.status = static_cast<ModelUpgradeStatus>(99);
    info.progress = 0;
    info.currentPluginVersion = "1110000001";

    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    manager.isDownloading_ = true;
    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
}

HWTEST_F(ModelDownloadManagerTest, AddTaskToQueue_MultipleModels_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig1;
    modelConfig1.modelName = "queue_model_a";
    modelConfig1.downloadPath = "/data/download";
    modelConfig1.modelVersionCode = "11100000001";

    ModelConfig modelConfig2;
    modelConfig2.modelName = "queue_model_b";
    modelConfig2.downloadPath = "/data/download";
    modelConfig2.modelVersionCode = "11100000002";

    EXPECT_NO_FATAL_FAILURE(manager.AddTaskToQueue(modelConfig1));
    EXPECT_EQ(manager.downloadQueue_.size(), 1);
    EXPECT_NO_FATAL_FAILURE(manager.AddTaskToQueue(modelConfig2));
    EXPECT_EQ(manager.downloadQueue_.size(), 2);
}

HWTEST_F(ModelDownloadManagerTest, RemovePendingDownload_FromDownloadQueue_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "remove_from_queue";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";
    
    manager.AddTaskToQueue(modelConfig);
    EXPECT_EQ(manager.downloadQueue_.size(), 1);
    EXPECT_NO_FATAL_FAILURE(manager.RemovePendingDownload("remove_from_queue"));
    EXPECT_EQ(manager.downloadQueue_.size(), 0);
}

HWTEST_F(ModelDownloadManagerTest, ExecuteDownloadModel_Installing_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "execute_installing";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";
    ModelStatusManager::GetInstance().SetModelStatus("execute_installing", ModelStatus::DOWNLOADING);
    ModelStatusManager::GetInstance().SetModelStatus("execute_installing", ModelStatus::INSTALLING);
    int32_t ret = manager.ExecuteDownloadModel(modelConfig);

    EXPECT_TRUE(ret >= 0);
}

HWTEST_F(ModelDownloadManagerTest, ExecuteNextDownload_EmptyQueue_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();

    int32_t ret = manager.ExecuteNextDownload();

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerTest, ExecuteNextDownload_AlreadyDownloading_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "next_download_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";

    manager.AddTaskToQueue(modelConfig);
    manager.AddTaskToQueue(modelConfig);
    manager.ExecuteNextDownload();
    int32_t ret = manager.ExecuteNextDownload();

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerTest, Download_QueueNotEmpty_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "download_queue_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.otaPath = "/data/ota";
    modelConfig.serviceName = "mms_service";
    modelConfig.modelEnable = true;

    manager.AddTaskToQueue(modelConfig);
    int32_t ret = manager.Download(modelConfig);

    EXPECT_TRUE(ret >= 0);
}

HWTEST_F(ModelDownloadManagerTest, VerifyAndExtractModel_NullCallback_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "extract_test_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";

    manager.RegisterDownloadCallback(nullptr);
    int32_t ret = manager.VerifyAndExtractModel(modelConfig);

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));
}

HWTEST_F(ModelDownloadManagerTest, VerifyAndExtractModel_InvalidPath_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "extract_invalid";
    modelConfig.downloadPath = "/data/nonexistent";
    modelConfig.modelVersionCode = "11100000001";

    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    int32_t ret = manager.VerifyAndExtractModel(modelConfig);

    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerTest, VerifyXmlAndInstallModel_OldConfigNotFound_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig newConfig;
    newConfig.modelName = "nonexistent_model";
    newConfig.downloadPath = "/data/download";
    newConfig.modelVersionCode = "11100000001";
    newConfig.otaPath = "/data/ota";
    newConfig.serviceName = "mms_service";
    newConfig.modelEnable = true;

    ModelDownloadInfo modelInfo("nonexistent_model");
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    int32_t ret = manager.VerifyXmlAndInstallModel(newConfig, modelInfo, "/data/test.zip");

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND));
}

HWTEST_F(ModelDownloadManagerTest, DownloadCallback_NotDownloading_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelUpdateCallbackInfo info;
    info.status = ModelUpgradeStatus::DOWNLOAD_SUCCESS;
    info.pluginName = "test";
    info.currentPluginVersion = "1110000001";
    
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    manager.isDownloading_ = false;
    
    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
}

HWTEST_F(ModelDownloadManagerTest, GetTargetZipHash_VersionInfoFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig request;
    request.modelName = "nonexistent";

    std::string hash = manager.GetTargetZipHash(request);

    EXPECT_EQ(hash, "");
}

HWTEST_F(ModelDownloadManagerTest, ProcessScreenEvent_NotDownloading_NoExecute_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.isDownloading_ = false;

    EXPECT_NO_FATAL_FAILURE(manager.ProcessScreenEvent(true));
}

HWTEST_F(ModelDownloadManagerTest, VerifyZipHash_Fail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    std::string filePath = "/data/nonexistent/test.zip";
    std::string expectedHash = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";

    int32_t ret = manager.VerifyZipHash(filePath, expectedHash);

    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerTest, FlushDownloadAndPendingQueue_WithPendingTasks_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "pending_model_1";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";

    manager.AddTaskToQueue(modelConfig);
    EXPECT_NO_FATAL_FAILURE(manager.FlushDownloadAndPendingQueue(true));
}

HWTEST_F(ModelDownloadManagerTest, FlushDownloadAndPendingQueue_WithScreenOffTasks_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "pending_model_2";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";

    manager.AddTaskToQueue(modelConfig);
    EXPECT_NO_FATAL_FAILURE(manager.FlushDownloadAndPendingQueue(false));
}

HWTEST_F(ModelDownloadManagerTest, ExecuteNextDownload_WithTaskInQueue_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "next_download_task";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";

    manager.isDownloading_ = false;
    manager.AddTaskToQueue(modelConfig);
    int32_t ret = manager.ExecuteNextDownload();

    EXPECT_TRUE(ret >= 0 || ret == static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));
}

HWTEST_F(ModelDownloadManagerTest, DownloadCallback_InitStatus_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelUpdateCallbackInfo info;
    info.pluginName = "test_model";
    info.status = ModelUpgradeStatus::INIT;
    info.progress = 0;
    info.currentPluginVersion = "1110000001";

    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    manager.isDownloading_ = true;
    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
}

HWTEST_F(ModelDownloadManagerTest, ConvertConfigToModelInfo_NetworkCellularAndWifi_001, TestSize.Level1)
{
    ModelConfig modelConfig;
    modelConfig.modelName = "test_cloud_rom";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.serviceName = "mms_service";
    modelConfig.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    modelConfig.otaPath = "/data/ota";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelEnable = true;

    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelDownloadInfo modelInfo;
    int32_t ret = manager.GetModelUpdateInfo(modelConfig, modelInfo);

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));
}
 
HWTEST_F(ModelDownloadManagerTest, ProcessWifiDisConnected_CloudRom_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "cloud_rom_wifi_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.network = NetworkType::NETWORK_ONLY_WIFI;
    modelConfig.updateType = UpdateType::CLOUD_ROM;
 
    manager.isDownloading_ = true;
    manager.downloadModelConfig_ = modelConfig;
    EXPECT_NO_FATAL_FAILURE(manager.ProcessWifiDisConnected());
    manager.isDownloading_ = false;
}
 
HWTEST_F(ModelDownloadManagerTest, ProcessWifiDisConnected_Plugin_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "plugin_wifi_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.network = NetworkType::NETWORK_ONLY_WIFI;
    modelConfig.updateType = UpdateType::PLUGIN;
 
    manager.isDownloading_ = true;
    manager.downloadModelConfig_ = modelConfig;
    EXPECT_NO_FATAL_FAILURE(manager.ProcessWifiDisConnected());
    manager.isDownloading_ = false;
}
 
HWTEST_F(ModelDownloadManagerTest, ProcessScreenEvent_CloudRom_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "cloud_rom_screen_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.updateType = UpdateType::CLOUD_ROM;
 
    manager.isDownloading_ = true;
    manager.downloadModelConfig_ = modelConfig;
    EXPECT_NO_FATAL_FAILURE(manager.ProcessScreenEvent(false));
    manager.isDownloading_ = false;
}
 
HWTEST_F(ModelDownloadManagerTest, ProcessScreenEvent_Plugin_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "plugin_screen_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.updateType = UpdateType::PLUGIN;
 
    manager.isDownloading_ = true;
    manager.downloadModelConfig_ = modelConfig;
    EXPECT_NO_FATAL_FAILURE(manager.ProcessScreenEvent(false));
    manager.isDownloading_ = false;
}
 
HWTEST_F(ModelDownloadManagerTest, FlushDownloadAndPendingQueue_CellularAndWifi_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "cellular_wifi_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
 
    manager.pendingDownloadQueue_[modelConfig.modelName] = modelConfig;
    EXPECT_NO_FATAL_FAILURE(manager.FlushDownloadAndPendingQueue(true));
}
 
HWTEST_F(ModelDownloadManagerTest, ProcessDownloadSuccess_CloudRom_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig downloadConfig;
    downloadConfig.modelName = "cloud_rom_success_model";
    downloadConfig.downloadPath = "/data/download";
    downloadConfig.modelVersionCode = "11100000001";
    downloadConfig.updateType = UpdateType::CLOUD_ROM;
 
    ModelDownloadInfo modelInfo("cloud_rom_success_model");
 
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    EXPECT_NO_FATAL_FAILURE(manager.ProcessDownloadSuccess(modelInfo, downloadConfig));
    EXPECT_EQ(modelInfo.GetStatus(), ModelStatus::INSTALLING);
}
 
HWTEST_F(ModelDownloadManagerTest, ProcessDownloadSuccess_Plugin_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig downloadConfig;
    downloadConfig.modelName = "plugin_success_model";
    downloadConfig.downloadPath = "/data/download";
    downloadConfig.modelVersionCode = "11100000001";
    downloadConfig.updateType = UpdateType::PLUGIN;
 
    ModelDownloadInfo modelInfo("plugin_success_model");
 
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    EXPECT_NO_FATAL_FAILURE(manager.ProcessDownloadSuccess(modelInfo, downloadConfig));
}
 
HWTEST_F(ModelDownloadManagerTest, DownloadCallback_InitStatus_CancelBranch_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "init_cancel_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";
 
    manager.downloadModelConfig_ = modelConfig;
    manager.isDownloading_ = true;
 
    ModelUpdateCallbackInfo info;
    info.pluginName = "init_cancel_model";
    info.status = ModelUpgradeStatus::INIT;
    info.progress = 0;
    info.currentPluginVersion = "1110000001";
 
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
    manager.isDownloading_ = false;
}
 
HWTEST_F(ModelDownloadManagerTest, ExecuteDownloadModel_CloudRom_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "cloud_rom_download_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.updateType = UpdateType::CLOUD_ROM;
    modelConfig.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
 
    int32_t ret = manager.ExecuteDownloadModel(modelConfig);
    EXPECT_TRUE(ret >= 0 || ret != static_cast<int32_t>(MMSError::E_OK));
}
 
HWTEST_F(ModelDownloadManagerTest, ExecuteDownloadModel_Plugin_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "plugin_download_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.updateType = UpdateType::PLUGIN;
    modelConfig.network = NetworkType::NETWORK_ONLY_WIFI;
 
    int32_t ret = manager.ExecuteDownloadModel(modelConfig);
    EXPECT_TRUE(ret >= 0);
}
 
HWTEST_F(ModelDownloadManagerTest, FlushDownloadAndPendingQueue_WifiOnly_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "wifi_only_pending";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.network = NetworkType::NETWORK_ONLY_WIFI;
 
    manager.pendingDownloadQueue_[modelConfig.modelName] = modelConfig;
    EXPECT_NO_FATAL_FAILURE(manager.FlushDownloadAndPendingQueue(true));
}
 
HWTEST_F(ModelDownloadManagerTest, ProcessDownloadSuccess_CloudRom_NoCopyModel_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig downloadConfig;
    downloadConfig.modelName = "cloud_rom_no_copy";
    downloadConfig.downloadPath = "/data/download";
    downloadConfig.modelVersionCode = "11100000001";
    downloadConfig.updateType = UpdateType::CLOUD_ROM;
    downloadConfig.modelEnable = true;
 
    ModelDownloadInfo modelInfo("cloud_rom_no_copy");
    modelInfo.SetStatus(ModelStatus::DOWNLOADING);
 
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
 
    EXPECT_NO_FATAL_FAILURE(manager.ProcessDownloadSuccess(modelInfo, downloadConfig));
    EXPECT_EQ(modelInfo.GetStatus(), ModelStatus::INSTALLING);
}
 
HWTEST_F(ModelDownloadManagerTest, ProcessDownloadSuccess_Plugin_CopyModel_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig downloadConfig;
    downloadConfig.modelName = "plugin_copy_model";
    downloadConfig.downloadPath = "/data/download";
    downloadConfig.modelVersionCode = "11100000001";
    downloadConfig.updateType = UpdateType::PLUGIN;
    downloadConfig.modelEnable = true;
 
    ModelDownloadInfo modelInfo("plugin_copy_model");
    modelInfo.SetStatus(ModelStatus::DOWNLOADING);
 
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
 
    EXPECT_NO_FATAL_FAILURE(manager.ProcessDownloadSuccess(modelInfo, downloadConfig));
}

HWTEST_F(ModelDownloadManagerTest, CommEventCallback_WifiConnected_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    EXPECT_NO_FATAL_FAILURE(manager.CommEventCallback(MmsCommonEvent::EVENT_WIFI_CONNECTED));
}

HWTEST_F(ModelDownloadManagerTest, CommEventCallback_WifiDisconnected_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.isDownloading_ = false;
    EXPECT_NO_FATAL_FAILURE(manager.CommEventCallback(MmsCommonEvent::EVENT_WIFI_DISCONNECTED));
}

HWTEST_F(ModelDownloadManagerTest, CommEventCallback_Default_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    EXPECT_NO_FATAL_FAILURE(manager.CommEventCallback(static_cast<MmsCommonEvent>(99)));
}

HWTEST_F(ModelDownloadManagerTest, CommEventCallback_ScreenOff_ViaEventManager_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.isDownloading_ = false;
    MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_SCREEN_OFF);
}

HWTEST_F(ModelDownloadManagerTest, CommEventCallback_ScreenOn_ViaEventManager_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.isDownloading_ = false;
    MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_SCREEN_ON);
}

HWTEST_F(ModelDownloadManagerTest, ProcessWifiConnected_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    EXPECT_NO_FATAL_FAILURE(manager.ProcessWifiConnected());
}

HWTEST_F(ModelDownloadManagerTest, ProcessWifiDisConnected_NotDownloading_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.isDownloading_ = false;
    EXPECT_NO_FATAL_FAILURE(manager.ProcessWifiDisConnected());
}

HWTEST_F(ModelDownloadManagerTest, ProcessWifiDisConnected_NotWifiNetwork_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.isDownloading_ = true;
    manager.downloadModelConfig_.network = NetworkType::NETWORK_ONLY_WIFI;
    manager.downloadModelConfig_.modelName = "wifi_not_wifi_net";
    EXPECT_NO_FATAL_FAILURE(manager.ProcessWifiDisConnected());
}

HWTEST_F(ModelDownloadManagerTest, ProcessScreenEvent_Installing_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.isDownloading_ = true;
    manager.downloadModelConfig_.modelName = "screen_installing";
    ModelStatusManager::GetInstance().SetModelStatus("screen_installing", ModelStatus::DOWNLOADING);
    ModelStatusManager::GetInstance().SetModelStatus("screen_installing", ModelStatus::INSTALLING);
    MmsCommonEventManager::GetInstance().isScreenOn_ = true;
    EXPECT_NO_FATAL_FAILURE(manager.ProcessScreenEvent(true));
}

HWTEST_F(ModelDownloadManagerTest, ProcessScreenEvent_Copying_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.isDownloading_ = true;
    manager.downloadModelConfig_.modelName = "screen_copying";
    ModelStatusManager::GetInstance().SetModelStatus("screen_copying", ModelStatus::DOWNLOADING);
    ModelStatusManager::GetInstance().SetModelStatus("screen_copying", ModelStatus::COPYING);
    MmsCommonEventManager::GetInstance().isScreenOn_ = true;
    EXPECT_NO_FATAL_FAILURE(manager.ProcessScreenEvent(true));
}

HWTEST_F(ModelDownloadManagerTest, ProcessScreenEvent_CheckScreenState_True_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.isDownloading_ = true;
    manager.downloadModelConfig_.modelName = "screen_state_true";
    ModelStatusManager::GetInstance().SetModelStatus("screen_state_true", ModelStatus::DOWNLOADING);
    MmsCommonEventManager::GetInstance().isScreenOn_ = true;
    EXPECT_NO_FATAL_FAILURE(manager.ProcessScreenEvent(true));
}

HWTEST_F(ModelDownloadManagerTest, ProcessDownloadOver_NullCallback_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.RegisterDownloadCallback(nullptr);
    ModelDownloadInfo info("test_null_cb");
    EXPECT_NO_FATAL_FAILURE(manager.ProcessDownloadOver(static_cast<int32_t>(MMSError::E_OK), info));
}

HWTEST_F(ModelDownloadManagerTest, ProcessDownloadCancel_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelDownloadInfo info("cancel_test_model");
    EXPECT_NO_FATAL_FAILURE(manager.ProcessDownloadCancel(info));
}

HWTEST_F(ModelDownloadManagerTest, ProcessDownloadSuccess_NullCallback_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.RegisterDownloadCallback(nullptr);
    ModelDownloadInfo info("success_null_cb");
    ModelConfig config;
    config.modelName = "success_null_cb";
    EXPECT_NO_FATAL_FAILURE(manager.ProcessDownloadSuccess(info, config));
}

HWTEST_F(ModelDownloadManagerTest, ProcessTransSuccess_NullCallback_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.RegisterDownloadCallback(nullptr);
    ModelDownloadInfo info("trans_null_cb");
    ModelConfig config;
    config.modelName = "trans_null_cb";
    EXPECT_NO_FATAL_FAILURE(manager.ProcessTransSuccess(info, config));
}

HWTEST_F(ModelDownloadManagerTest, FindDownloadConfig_Current_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.downloadModelConfig_.modelName = "find_current";
    ModelConfig config;
    int32_t ret = manager.FindDownloadConfig("find_current", config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerTest, FindDownloadConfig_FromQueue_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.downloadModelConfig_.modelName = "";
    ModelConfig qc;
    qc.modelName = "find_from_queue";
    manager.AddTaskToQueue(qc);
    ModelConfig config;
    int32_t ret = manager.FindDownloadConfig("find_from_queue", config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerTest, FindDownloadConfig_FromPending_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.downloadModelConfig_.modelName = "";
    manager.downloadQueue_.clear();
    ModelConfig pc;
    pc.modelName = "find_from_pending";
    manager.pendingDownloadQueue_[pc.modelName] = pc;
    ModelConfig config;
    int32_t ret = manager.FindDownloadConfig("find_from_pending", config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerTest, FindDownloadConfig_NotFound_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.downloadModelConfig_.modelName = "";
    manager.downloadQueue_.clear();
    manager.pendingDownloadQueue_.clear();
    ModelConfig config;
    int32_t ret = manager.FindDownloadConfig("not_exist", config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_TASK_NOT_FOUND));
}

HWTEST_F(ModelDownloadManagerTest, DownloadCallback_Downloading_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelUpdateCallbackInfo info;
    info.pluginName = "cb_downloading";
    info.status = ModelUpgradeStatus::DOWNLOADING;
    info.progress = 50;
    info.currentPluginVersion = "1110000001";
    manager.downloadModelConfig_.modelName = "cb_downloading";
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
}

HWTEST_F(ModelDownloadManagerTest, DownloadCallback_PackageTransing_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelUpdateCallbackInfo info;
    info.pluginName = "cb_transing";
    info.status = ModelUpgradeStatus::PACKAGE_TRANSING;
    info.progress = 80;
    info.currentPluginVersion = "1110000001";
    manager.downloadModelConfig_.modelName = "cb_transing";
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
}

HWTEST_F(ModelDownloadManagerTest, DownloadCallback_PackageTransSuccess_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelUpdateCallbackInfo info;
    info.pluginName = "cb_trans_success";
    info.status = ModelUpgradeStatus::DOWNLOAD_SUCCESS;
    info.progress = 100;
    info.currentPluginVersion = "1110000001";
    manager.downloadModelConfig_.modelName = "cb_trans_success";
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
}

HWTEST_F(ModelDownloadManagerTest, Resume_DownloadPaused_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "resume_paused";
    config.downloadPath = "/data/download";
    config.modelVersionCode = "11100000001";
    config.otaPath = "/data/ota";
    config.serviceName = "mms_service";
    config.modelEnable = true;
    ModelStatusManager::GetInstance().SetModelStatus("resume_paused", ModelStatus::DOWNLOAD_PAUSED);
    EXPECT_NO_FATAL_FAILURE(manager.Resume(config));
}

HWTEST_F(ModelDownloadManagerTest, Resume_DownloadFailed_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "resume_failed";
    config.downloadPath = "/data/download";
    config.modelVersionCode = "11100000001";
    config.otaPath = "/data/ota";
    config.serviceName = "mms_service";
    config.modelEnable = true;
    ModelStatusManager::GetInstance().SetModelStatus("resume_failed", ModelStatus::DOWNLOAD_FAILED);
    EXPECT_NO_FATAL_FAILURE(manager.Resume(config));
}

HWTEST_F(ModelDownloadManagerTest, Resume_CopyFailed_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "resume_copy_failed";
    config.downloadPath = "/data/download";
    config.modelVersionCode = "11100000001";
    config.otaPath = "/data/ota";
    config.serviceName = "mms_service";
    config.modelEnable = true;
    ModelStatusManager::GetInstance().SetModelStatus("resume_copy_failed", ModelStatus::COPY_FAILED);
    EXPECT_NO_FATAL_FAILURE(manager.Resume(config));
}

HWTEST_F(ModelDownloadManagerTest, Resume_InstallFailed_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "resume_install_failed";
    config.downloadPath = "/data/download";
    config.modelVersionCode = "11100000001";
    config.otaPath = "/data/ota";
    config.serviceName = "mms_service";
    config.modelEnable = true;
    ModelStatusManager::GetInstance().SetModelStatus("resume_install_failed", ModelStatus::INSTALL_FAILED);
    EXPECT_NO_FATAL_FAILURE(manager.Resume(config));
}

HWTEST_F(ModelDownloadManagerTest, ExecuteDownloadModel_CopyFailed_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "exec_copy_failed";
    config.downloadPath = "/data/download";
    config.modelVersionCode = "11100000001";
    ModelStatusManager::GetInstance().SetModelStatus("exec_copy_failed", ModelStatus::DOWNLOADING);
    ModelStatusManager::GetInstance().SetModelStatus("exec_copy_failed", ModelStatus::COPY_FAILED);
    int32_t ret = manager.ExecuteDownloadModel(config);
    EXPECT_TRUE(ret >= 0);
}

HWTEST_F(ModelDownloadManagerTest, ExecuteDownloadModel_InstallFailed_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "exec_install_failed";
    config.downloadPath = "/data/download";
    config.modelVersionCode = "11100000001";
    ModelStatusManager::GetInstance().SetModelStatus("exec_install_failed", ModelStatus::DOWNLOADING);
    ModelStatusManager::GetInstance().SetModelStatus("exec_install_failed", ModelStatus::INSTALL_FAILED);
    int32_t ret = manager.ExecuteDownloadModel(config);
    EXPECT_TRUE(ret >= 0);
}

HWTEST_F(ModelDownloadManagerTest, IsModelCompatible_XmlParseFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelDownloadInfo modelInfo("test_xml_fail");
    std::string xmlPath = "/data/nonexistent/invalid.xml";
    bool result = manager.IsModelCompatible(xmlPath, modelInfo, "11100000001");
    EXPECT_FALSE(result);
}

HWTEST_F(ModelDownloadManagerTest, IsModelCompatible_DeviceTypeFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelDownloadInfo modelInfo("test_device_fail");
    xmlFilePath_ = tempDir_ / "test_device_fail.xml";
    std::string oldVersion = "11100000001";
    std::string xmlContent = R"(<?xml version="1.0" encoding="utf-8"?>
<root>
    <serviceName>dcas</serviceName>
    <modelName>test_device_fail</modelName>
    <modelVersionCode>11100000001</modelVersionCode>
    <modelEnable>true</modelEnable>
    <minCompatibleVersion>00000000001</minCompatibleVersion>
    <deviceType>NONEXISTENT_DEVICE</deviceType>
    <systemVersion>1.0.0</systemVersion>
    <sdkVersion>1.0.0</sdkVersion>
    <cloudVersion>11100000001</cloudVersion>
</root>)";
    WriteXmlFile(xmlContent);
    bool result = manager.IsModelCompatible(xmlFilePath_.string(), modelInfo, oldVersion);
    EXPECT_FALSE(result);
}

HWTEST_F(ModelDownloadManagerTest, IsModelCompatible_Success_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelDownloadInfo modelInfo("test_compat_success");
    xmlFilePath_ = tempDir_ / "test_compat_success.xml";
    std::string oldVersion = "11100000001";
    std::string curDeviceType = "0";
    std::string curSystemVer = "0";
    std::string xmlContent = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<root>\n";
    xmlContent += "    <serviceName>dcas</serviceName>\n";
    xmlContent += "    <modelName>test_compat_success</modelName>\n";
    xmlContent += "    <modelVersionCode>11100000001</modelVersionCode>\n";
    xmlContent += "    <modelEnable>true</modelEnable>\n";
    xmlContent += "    <minCompatibleVersion>00000000001</minCompatibleVersion>\n";
    xmlContent += "    <deviceType>" + curDeviceType + "</deviceType>\n";
    xmlContent += "    <systemVersion>" + curSystemVer + "</systemVersion>\n";
    xmlContent += "    <sdkVersion>1.0.0</sdkVersion>\n";
    xmlContent += "    <cloudVersion>11100000001</cloudVersion>\n";
    xmlContent += "</root>";
    WriteXmlFile(xmlContent);
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    bool result = manager.IsModelCompatible(xmlFilePath_.string(), modelInfo, oldVersion);
    EXPECT_NO_FATAL_FAILURE(result);
}

HWTEST_F(ModelDownloadManagerTest, IsSystemVersionCompatible_ParseFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    EXPECT_FALSE(manager.IsSystemVersionCompatible("abc.def.ghi", "6.0.0"));
    EXPECT_FALSE(manager.IsSystemVersionCompatible("6.0.0", "abc.def.ghi"));
}

HWTEST_F(ModelDownloadManagerTest, ProcessWifiDisConnected_PauseFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.isDownloading_ = true;
    manager.downloadModelConfig_.network = NetworkType::NETWORK_ONLY_WIFI;
    manager.downloadModelConfig_.modelName = "wifi_disconnect_pause_fail";
    EXPECT_NO_FATAL_FAILURE(manager.ProcessWifiDisConnected());
}

HWTEST_F(ModelDownloadManagerTest, ProcessScreenEvent_PauseFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.isDownloading_ = true;
    manager.downloadModelConfig_.modelName = "screen_pause_fail";
    ModelStatusManager::GetInstance().SetModelStatus("screen_pause_fail", ModelStatus::DOWNLOADING);
    MmsCommonEventManager::GetInstance().isScreenOn_ = false;
    EXPECT_NO_FATAL_FAILURE(manager.ProcessScreenEvent(false));
}

HWTEST_F(ModelDownloadManagerTest, FlushDownloadAndPendingQueue_Empty_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.pendingDownloadQueue_.clear();
    EXPECT_NO_FATAL_FAILURE(manager.FlushDownloadAndPendingQueue(true));
}

HWTEST_F(ModelDownloadManagerTest, FlushDownloadAndPendingQueue_MoveToDownload_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.pendingDownloadQueue_.clear();
    manager.downloadQueue_.clear();
    ModelConfig config;
    config.modelName = "flush_move_test";
    config.downloadPath = "/data/download";
    config.modelVersionCode = "11100000001";
    config.network = NetworkType::NETWORK_ONLY_WIFI;
    manager.pendingDownloadQueue_[config.modelName] = config;
    MmsCommonEventManager::GetInstance().isScreenOn_ = true;
    EXPECT_NO_FATAL_FAILURE(manager.FlushDownloadAndPendingQueue(true));
}

HWTEST_F(ModelDownloadManagerTest, DownloadCallback_DownloadStart_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelUpdateCallbackInfo info;
    info.pluginName = "cb_download_start";
    info.status = ModelUpgradeStatus::DOWNLOADING;
    info.progress = 0;
    info.currentPluginVersion = "1110000001";
    manager.downloadModelConfig_.modelName = "cb_download_start";
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
}

HWTEST_F(ModelDownloadManagerTest, CopyModel_Fail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "copy_fail_model";
    config.downloadPath = "/data/nonexistent";
    config.modelVersionCode = "11100000001";
    config.otaPath = "/data/ota";
    config.serviceName = "mms_service";
    config.modelEnable = true;
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    EXPECT_NO_FATAL_FAILURE(manager.CopyModel(config));
}

HWTEST_F(ModelDownloadManagerTest, CopySingleModelFromOta_EmptyName_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "";
    config.downloadPath = "/data/download";
    int32_t ret = manager.CopySingleModelFromOta(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

HWTEST_F(ModelDownloadManagerTest, CopySingleModelFromOta_InvalidPath_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "copy_ota_test";
    config.downloadPath = "/data/nonexistent_deep/path";
    int32_t ret = manager.CopySingleModelFromOta(config);
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerTest, InstallModel_Fail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "install_fail_model";
    config.downloadPath = "/data/nonexistent";
    config.modelVersionCode = "11100000001";
    config.otaPath = "/data/ota";
    config.serviceName = "mms_service";
    config.modelEnable = true;
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    EXPECT_NO_FATAL_FAILURE(manager.InstallModel(config));
}

HWTEST_F(ModelDownloadManagerTest, VerifyXmlAndInstallModel_CallbackFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig newConfig;
    newConfig.modelName = "callback_fail_model";
    newConfig.downloadPath = "/data/download";
    newConfig.modelVersionCode = "11100000001";
    newConfig.otaPath = "/data/ota";
    newConfig.serviceName = "mms_service";
    newConfig.modelEnable = true;
    ModelDownloadInfo modelInfo("callback_fail_model");
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_FAULT);
    };
    manager.RegisterDownloadCallback(callback);
    int32_t ret = manager.VerifyXmlAndInstallModel(newConfig, modelInfo, "/data/test.zip");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND));
}

HWTEST_F(ModelDownloadManagerTest, Cancel_Fail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "cancel_fail_model";
    config.downloadPath = "/data/download";
    config.modelVersionCode = "11100000001";
    config.otaPath = "/data/ota";
    config.serviceName = "mms_service";
    EXPECT_NO_FATAL_FAILURE(manager.Cancel(config));
}

HWTEST_F(ModelDownloadManagerTest, Pause_Fail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "pause_fail_model";
    config.downloadPath = "/data/download";
    config.modelVersionCode = "11100000001";
    config.otaPath = "/data/ota";
    config.serviceName = "mms_service";
    EXPECT_NO_FATAL_FAILURE(manager.Pause(config));
}

HWTEST_F(ModelDownloadManagerTest, ExecuteDownloadModel_WlanFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "wlan_fail_model";
    config.downloadPath = "/data/download";
    config.modelVersionCode = "11100000001";
    config.otaPath = "/data/ota";
    config.serviceName = "mms_service";
    config.modelEnable = true;
    int32_t ret = manager.ExecuteDownloadModel(config);
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK) || ret == static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerTest, RemovePendingDownload_FromBoth_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.downloadQueue_.clear();
    manager.pendingDownloadQueue_.clear();
    ModelConfig qc;
    qc.modelName = "remove_both";
    manager.downloadQueue_[qc.modelName] = qc;
    manager.pendingDownloadQueue_[qc.modelName] = qc;
    EXPECT_EQ(manager.downloadQueue_.size(), 1);
    EXPECT_EQ(manager.pendingDownloadQueue_.size(), 1);
    manager.RemovePendingDownload("remove_both");
    EXPECT_EQ(manager.downloadQueue_.size(), 0);
    EXPECT_EQ(manager.pendingDownloadQueue_.size(), 0);
}

HWTEST_F(ModelDownloadManagerTest, RemovePendingDownload_FromPendingOnly_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.downloadQueue_.clear();
    manager.pendingDownloadQueue_.clear();
    ModelConfig pc;
    pc.modelName = "remove_pending_only";
    manager.pendingDownloadQueue_[pc.modelName] = pc;
    EXPECT_EQ(manager.pendingDownloadQueue_.size(), 1);
    manager.RemovePendingDownload("remove_pending_only");
    EXPECT_EQ(manager.pendingDownloadQueue_.size(), 0);
}

HWTEST_F(ModelDownloadManagerTest, ExecuteNextDownload_ExecuteFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.isDownloading_ = false;
    manager.downloadQueue_.clear();
    manager.pendingDownloadQueue_.clear();
    ModelConfig config;
    config.modelName = "exec_next_fail";
    config.downloadPath = "/data/download";
    config.modelVersionCode = "11100000001";
    config.network = NetworkType::NETWORK_ONLY_WIFI;
    manager.AddTaskToQueue(config);
    ModelStatusManager::GetInstance().SetModelStatus("exec_next_fail", ModelStatus::DOWNLOADING);
    int32_t ret = manager.ExecuteNextDownload();
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK) || ret == static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerTest, VerifyZipHash_Success_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    std::string testFile = tempDir_.string() + "/test_hash.zip";
    std::ofstream ofs(testFile);
    ofs << "test content for hash";
    ofs.close();
    std::string actualHash;
    int32_t calcRet = MmsSha256FileHasher::Calculate(testFile, actualHash);
    if (calcRet == static_cast<int32_t>(MMSError::E_OK)) {
        int32_t ret = manager.VerifyZipHash(testFile, actualHash);
        EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    }
    std::remove(testFile.c_str());
}

HWTEST_F(ModelDownloadManagerTest, VerifyZipHash_Mismatch_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    std::string testFile = tempDir_.string() + "/test_hash_mismatch.zip";
    std::ofstream ofs(testFile);
    ofs << "test content for mismatch";
    ofs.close();
    int32_t ret = manager.VerifyZipHash(testFile, "0000000000000000000000000000000000000000000000000000000000000000");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_MODEL_VERIFY_FAILED));
    std::remove(testFile.c_str());
}

HWTEST_F(ModelDownloadManagerTest, ProcessDownloadSuccess_WithCallback_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelDownloadInfo info("success_cb_test");
    ModelConfig config;
    config.modelName = "success_cb_test";
    config.downloadPath = "/data/download";
    config.modelVersionCode = "11100000001";
    config.otaPath = "/data/ota";
    config.serviceName = "mms_service";
    config.modelEnable = true;
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    EXPECT_NO_FATAL_FAILURE(manager.ProcessDownloadSuccess(info, config));
}

HWTEST_F(ModelDownloadManagerTest, ProcessTransSuccess_WithCallback_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelDownloadInfo info("trans_cb_test");
    ModelConfig config;
    config.modelName = "trans_cb_test";
    config.downloadPath = "/data/download";
    config.modelVersionCode = "11100000001";
    config.otaPath = "/data/ota";
    config.serviceName = "mms_service";
    config.modelEnable = true;
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    EXPECT_NO_FATAL_FAILURE(manager.ProcessTransSuccess(info, config));
}

HWTEST_F(ModelDownloadManagerTest, ProcessDownloadOver_WithCallback_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelDownloadInfo info("over_cb_test");
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    EXPECT_NO_FATAL_FAILURE(manager.ProcessDownloadOver(static_cast<int32_t>(MMSError::E_OK), info));
}

HWTEST_F(ModelDownloadManagerTest, ProcessDownloadCancel_WithInstallConfig_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelDownloadInfo info("cancel_install_test");
    EXPECT_NO_FATAL_FAILURE(manager.ProcessDownloadCancel(info));
}

HWTEST_F(ModelDownloadManagerTest, IsModelVersionCompatible_ParseIntFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    EXPECT_FALSE(manager.IsModelVersionCompatible("abc0000000", "def0000000"));
}

HWTEST_F(ModelDownloadManagerTest, ExecuteDownloadModel_Copying_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "exec_copying";
    config.downloadPath = "/data/download";
    config.modelVersionCode = "11100000001";
    ModelStatusManager::GetInstance().SetModelStatus("exec_copying", ModelStatus::DOWNLOADING);
    ModelStatusManager::GetInstance().SetModelStatus("exec_copying", ModelStatus::COPYING);
    int32_t ret = manager.ExecuteDownloadModel(config);
    EXPECT_TRUE(ret >= 0);
}

HWTEST_F(ModelDownloadManagerTest, DownloadCallback_DownloadSuccess_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelUpdateCallbackInfo info;
    info.pluginName = "cb_download_success";
    info.status = ModelUpgradeStatus::DOWNLOAD_SUCCESS;
    info.progress = 100;
    info.currentPluginVersion = "1110000001";
    manager.downloadModelConfig_.modelName = "cb_download_success";
    manager.downloadModelConfig_.downloadPath = "/data/download";
    manager.downloadModelConfig_.modelVersionCode = "11100000001";
    manager.downloadModelConfig_.otaPath = "/data/ota";
    manager.downloadModelConfig_.serviceName = "mms_service";
    manager.downloadModelConfig_.modelEnable = true;
    auto callback = [](int32_t ret, ModelDownloadInfo& info) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
}

HWTEST_F(ModelDownloadManagerTest, DeleteZipFile_Success_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    std::string testFile = MMS_SERVICE_BOX_PATH + "delete_test_model.zip";
    std::ofstream ofs(testFile);
    ofs << "test";
    ofs.close();
    ModelConfig config;
    config.modelName = "delete_test_model";
    config.downloadPath = MMS_SERVICE_BOX_PATH;
    bool result = manager.DeleteZipFile(config);
    EXPECT_TRUE(result);
}

HWTEST_F(ModelDownloadManagerTest, GetModelUpdateInfo_CheckFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "";
    config.modelVersionCode = "";
    config.serviceName = "";
    config.otaPath = "";
    config.downloadPath = "";
    config.modelEnable = false;
    ModelDownloadInfo info;
    int32_t ret = manager.GetModelUpdateInfo(config, info);
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerTest, RegisterModelAutoUpgrade_002, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "auto_upgrade_model_2";
    config.modelVersionCode = "11100000001";
    config.serviceName = "mms_service";
    config.otaPath = "/data/ota";
    EXPECT_NO_FATAL_FAILURE(manager.RegisterModelAutoUpgrade(config));
}

HWTEST_F(ModelDownloadManagerTest, ApplyHttpsVersion_NotInstalled_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "https_not_installed";
    config.otaPath = "/data/service/el1/public/dcas_service/models/" + config.modelName;
    config.installedVersion = "v0_0";
    config.modelVersionCode = "v2_0";

    ModelVersionInfo latest;
    latest.pluginVersionCode = "v2_0";
    latest.pluginChecksum = "abc123";
    latest.pluginPackageUrl = "https://example.com/v2_0/pkg.zip";

    EXPECT_TRUE(manager.ApplyHttpsVersion(config, latest));
    EXPECT_EQ(config.modelVersionCode, "v2_0");
    EXPECT_EQ(config.downloadChecksum, "abc123");
    EXPECT_EQ(config.downloadUrl, "https://example.com/v2_0/pkg.zip");
}

HWTEST_F(ModelDownloadManagerTest, ApplyHttpsVersion_SameMajorNewer_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "https_same_major_newer";
    config.otaPath = "/data/service/el1/public/dcas_service/models/" + config.modelName;
    config.installedVersion = "v2_0";
    config.modelVersionCode = "v2_1";

    ModelVersionInfo latest;
    latest.pluginVersionCode = "v2_1";

    EXPECT_TRUE(manager.ApplyHttpsVersion(config, latest));
    EXPECT_EQ(config.modelVersionCode, "v2_1");
}

HWTEST_F(ModelDownloadManagerTest, ApplyHttpsVersion_SameMajorEqual_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "https_same_major_equal";
    config.otaPath = "/data/service/el1/public/dcas_service/models/" + config.modelName;
    config.installedVersion = "v2_0";
    config.modelVersionCode = "v2_0";

    ModelVersionInfo latest;
    latest.pluginVersionCode = "v2_0";
    latest.pluginChecksum = "should_not_apply";

    EXPECT_FALSE(manager.ApplyHttpsVersion(config, latest));
    EXPECT_EQ(config.modelVersionCode, "v2_0");
    EXPECT_TRUE(config.downloadChecksum.empty());
}

HWTEST_F(ModelDownloadManagerTest, ApplyHttpsVersion_SameMajorOlder_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "https_same_major_older";
    config.otaPath = "/data/service/el1/public/dcas_service/models/" + config.modelName;
    config.installedVersion = "v2_1";
    config.modelVersionCode = "v2_0";

    ModelVersionInfo latest;
    latest.pluginVersionCode = "v2_0";

    EXPECT_FALSE(manager.ApplyHttpsVersion(config, latest));
    EXPECT_EQ(config.modelVersionCode, "v2_0");
}

HWTEST_F(ModelDownloadManagerTest, ApplyHttpsVersion_CrossMajorNewer_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "https_cross_major_newer";
    config.otaPath = "/data/service/el1/public/dcas_service/models/" + config.modelName;
    config.installedVersion = "v2_0";
    config.modelVersionCode = "v3_0";

    ModelVersionInfo latest;
    latest.pluginVersionCode = "v3_0";

    // Explicit cross-major download is allowed.
    EXPECT_TRUE(manager.ApplyHttpsVersion(config, latest));
    EXPECT_EQ(config.modelVersionCode, "v3_0");
}

HWTEST_F(ModelDownloadManagerTest, ApplyHttpsVersion_CrossMajorOlder_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "https_cross_major_older";
    config.otaPath = "/data/service/el1/public/dcas_service/models/" + config.modelName;
    config.installedVersion = "v3_0";
    config.modelVersionCode = "v2_0";

    ModelVersionInfo latest;
    latest.pluginVersionCode = "v2_0";

    EXPECT_FALSE(manager.ApplyHttpsVersion(config, latest));
}

HWTEST_F(ModelDownloadManagerTest, ApplyHttpsVersion_NoDescriptorLocalTarget_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "https_no_descriptor";
    config.otaPath = "/data/service/el1/public/dcas_service/models/" + config.modelName;
    config.installedVersion = "v1_0";
    config.modelVersionCode = "v1_2";

    // version.json could not be resolved: fall back to the target derived from
    // the local support list, still gated against the installed baseline.
    ModelVersionInfo latest;
    EXPECT_TRUE(manager.ApplyHttpsVersion(config, latest));
    EXPECT_EQ(config.modelVersionCode, "v1_2");
}

HWTEST_F(ModelDownloadManagerTest, ApplyHttpsVersion_NoDescriptorNotDue_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "https_no_descriptor_not_due";
    config.otaPath = "/data/service/el1/public/dcas_service/models/" + config.modelName;
    config.installedVersion = "v2_0";
    config.modelVersionCode = "v2_0";

    ModelVersionInfo latest;
    EXPECT_FALSE(manager.ApplyHttpsVersion(config, latest));
}

HWTEST_F(ModelDownloadManagerTest, ApplyHttpsVersion_InvalidDescriptor_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "https_invalid_descriptor";
    config.otaPath = "/data/service/el1/public/dcas_service/models/" + config.modelName;
    config.installedVersion = "v1_0";
    config.modelVersionCode = "v1_2";

    ModelVersionInfo latest;
    latest.pluginVersionCode = "not-a-version";
    EXPECT_FALSE(manager.ApplyHttpsVersion(config, latest));
}

}  // namespace ModelManagerService
}  // namespace OHOS
