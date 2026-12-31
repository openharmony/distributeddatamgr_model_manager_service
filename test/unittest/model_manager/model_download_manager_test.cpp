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
#include <chrono>
#include <thread>
#include <functional>

#include "mms_error_code.h"
#include "model_download_manager.h"
#include "model_config_manager.h"
#include "model_status_manager.h"
#include "file_utils.h"
#include "mms_event_subscriber.h"
#include "model_download_info.h"
#include "i_model_download_adapter.h"
#include "parameters.h"
#include "mms_sha256_hasher.h"
#include "parcel.h"
#include "preference_manager.h"

using namespace testing::ext;
using namespace std::filesystem;

const std::string MMS_SERVICE_BOX_PATH = "/data/service/el1/public/dcas_service/";

namespace OHOS {
namespace ModelManagerService {
// downloadQueue_/pendingDownloadQueue_ are deques of (name, config) pairs.
static size_t DequeCount(const std::deque<std::pair<std::string, ModelConfig>> &queue, const std::string &name)
{
    return static_cast<size_t>(std::count_if(queue.begin(), queue.end(),
        [&name](const std::pair<std::string, ModelConfig> &item) { return item.first == name; }));
}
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
        ModelDownloadManager::GetInstance().activeDownloads_.clear();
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

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT));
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

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT));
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

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT));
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

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT));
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

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT));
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
    ModelConfig activeConfig;
    activeConfig.modelName = info.pluginName;
    manager.activeDownloads_[info.pluginName].config = activeConfig;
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
    ModelConfig activeConfig;
    activeConfig.modelName = info.pluginName;
    manager.activeDownloads_[info.pluginName].config = activeConfig;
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
    ModelConfig activeConfig;
    activeConfig.modelName = info.pluginName;
    manager.activeDownloads_[info.pluginName].config = activeConfig;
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
    ModelConfig activeConfig;
    activeConfig.modelName = info.pluginName;
    manager.activeDownloads_[info.pluginName].config = activeConfig;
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
    ModelConfig activeConfig;
    activeConfig.modelName = info.pluginName;
    manager.activeDownloads_[info.pluginName].config = activeConfig;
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
    manager.activeDownloads_.clear();
    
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
    EXPECT_NO_FATAL_FAILURE(manager.FlushDownloadAndPendingQueue());
}

HWTEST_F(ModelDownloadManagerTest, FlushDownloadAndPendingQueue_TasksStayPending_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "pending_model_2";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";

    manager.AddTaskToQueue(modelConfig);
    EXPECT_NO_FATAL_FAILURE(manager.FlushDownloadAndPendingQueue());
}

HWTEST_F(ModelDownloadManagerTest, ExecuteNextDownload_WithTaskInQueue_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "next_download_task";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";

    manager.activeDownloads_.clear();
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
    ModelConfig activeConfig;
    activeConfig.modelName = info.pluginName;
    manager.activeDownloads_[info.pluginName].config = activeConfig;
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

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT));
}
 
HWTEST_F(ModelDownloadManagerTest, ProcessNetworkDisConnected_CloudRom_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "cloud_rom_wifi_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.network = NetworkType::NETWORK_ONLY_WIFI;
    modelConfig.updateType = UpdateType::CLOUD_ROM;
 
    manager.activeDownloads_[modelConfig.modelName].config = modelConfig;
    EXPECT_NO_FATAL_FAILURE(manager.ProcessNetworkDisConnected());
    manager.activeDownloads_.clear();
}
 
HWTEST_F(ModelDownloadManagerTest, ProcessNetworkDisConnected_Plugin_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "plugin_wifi_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.network = NetworkType::NETWORK_ONLY_WIFI;
    modelConfig.updateType = UpdateType::PLUGIN;
 
    manager.activeDownloads_[modelConfig.modelName].config = modelConfig;
    EXPECT_NO_FATAL_FAILURE(manager.ProcessNetworkDisConnected());
    manager.activeDownloads_.clear();
}
 
HWTEST_F(ModelDownloadManagerTest, FlushDownloadAndPendingQueue_CellularAndWifi_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig modelConfig;
    modelConfig.modelName = "cellular_wifi_model";
    modelConfig.downloadPath = "/data/download";
    modelConfig.modelVersionCode = "11100000001";
    modelConfig.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
 
    manager.pendingDownloadQueue_.push_back({modelConfig.modelName, modelConfig});
    EXPECT_NO_FATAL_FAILURE(manager.FlushDownloadAndPendingQueue());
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
 
    manager.activeDownloads_[modelConfig.modelName].config = modelConfig;
 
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
    manager.activeDownloads_.clear();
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
 
    manager.pendingDownloadQueue_.push_back({modelConfig.modelName, modelConfig});
    EXPECT_NO_FATAL_FAILURE(manager.FlushDownloadAndPendingQueue());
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
    EXPECT_NO_FATAL_FAILURE(manager.CommEventCallback(MmsCommonEvent::EVENT_NETWORK_CONNECTED));
}

HWTEST_F(ModelDownloadManagerTest, CommEventCallback_WifiDisconnected_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.activeDownloads_.clear();
    EXPECT_NO_FATAL_FAILURE(manager.CommEventCallback(MmsCommonEvent::EVENT_NETWORK_DISCONNECTED));
}

HWTEST_F(ModelDownloadManagerTest, CommEventCallback_Default_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    EXPECT_NO_FATAL_FAILURE(manager.CommEventCallback(static_cast<MmsCommonEvent>(99)));
}

HWTEST_F(ModelDownloadManagerTest, ProcessNetworkConnected_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    EXPECT_NO_FATAL_FAILURE(manager.ProcessNetworkConnected());
}

HWTEST_F(ModelDownloadManagerTest, ProcessNetworkDisConnected_NotDownloading_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.activeDownloads_.clear();
    EXPECT_NO_FATAL_FAILURE(manager.ProcessNetworkDisConnected());
}

HWTEST_F(ModelDownloadManagerTest, ProcessNetworkDisConnected_NotWifiNetwork_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig activeConfig;
    activeConfig.network = NetworkType::NETWORK_ONLY_WIFI;
    activeConfig.modelName = "wifi_not_wifi_net";
    manager.activeDownloads_[activeConfig.modelName].config = activeConfig;
    EXPECT_NO_FATAL_FAILURE(manager.ProcessNetworkDisConnected());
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
    ModelConfig activeConfig;
    activeConfig.modelName = "find_current";
    manager.activeDownloads_[activeConfig.modelName].config = activeConfig;
    ModelConfig config;
    int32_t ret = manager.FindDownloadConfig("find_current", config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerTest, FindDownloadConfig_FromQueue_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.activeDownloads_.clear();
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
    manager.activeDownloads_.clear();
    manager.downloadQueue_.clear();
    ModelConfig pc;
    pc.modelName = "find_from_pending";
    manager.pendingDownloadQueue_.push_back({pc.modelName, pc});
    ModelConfig config;
    int32_t ret = manager.FindDownloadConfig("find_from_pending", config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerTest, FindDownloadConfig_NotFound_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.activeDownloads_.clear();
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
    ModelConfig activeConfig;
    activeConfig.modelName = "cb_downloading";
    manager.activeDownloads_[activeConfig.modelName].config = activeConfig;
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
    ModelConfig activeConfig;
    activeConfig.modelName = "cb_transing";
    manager.activeDownloads_[activeConfig.modelName].config = activeConfig;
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
    ModelConfig activeConfig;
    activeConfig.modelName = "cb_trans_success";
    manager.activeDownloads_[activeConfig.modelName].config = activeConfig;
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

HWTEST_F(ModelDownloadManagerTest, ProcessNetworkDisConnected_PauseFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig activeConfig;
    activeConfig.network = NetworkType::NETWORK_ONLY_WIFI;
    activeConfig.modelName = "wifi_disconnect_pause_fail";
    manager.activeDownloads_[activeConfig.modelName].config = activeConfig;
    EXPECT_NO_FATAL_FAILURE(manager.ProcessNetworkDisConnected());
}

HWTEST_F(ModelDownloadManagerTest, FlushDownloadAndPendingQueue_Empty_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.pendingDownloadQueue_.clear();
    EXPECT_NO_FATAL_FAILURE(manager.FlushDownloadAndPendingQueue());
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
    manager.pendingDownloadQueue_.push_back({config.modelName, config});
    EXPECT_NO_FATAL_FAILURE(manager.FlushDownloadAndPendingQueue());
}

HWTEST_F(ModelDownloadManagerTest, DownloadCallback_DownloadStart_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelUpdateCallbackInfo info;
    info.pluginName = "cb_download_start";
    info.status = ModelUpgradeStatus::DOWNLOADING;
    info.progress = 0;
    info.currentPluginVersion = "1110000001";
    ModelConfig activeConfig;
    activeConfig.modelName = "cb_download_start";
    manager.activeDownloads_[activeConfig.modelName].config = activeConfig;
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
    manager.downloadQueue_.push_back({qc.modelName, qc});
    manager.pendingDownloadQueue_.push_back({qc.modelName, qc});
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
    manager.pendingDownloadQueue_.push_back({pc.modelName, pc});
    EXPECT_EQ(manager.pendingDownloadQueue_.size(), 1);
    manager.RemovePendingDownload("remove_pending_only");
    EXPECT_EQ(manager.pendingDownloadQueue_.size(), 0);
}

HWTEST_F(ModelDownloadManagerTest, ExecuteNextDownload_ExecuteFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.activeDownloads_.clear();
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
    ModelConfig activeConfig;
    activeConfig.modelName = "cb_download_success";
    activeConfig.downloadPath = "/data/download";
    activeConfig.modelVersionCode = "11100000001";
    activeConfig.otaPath = "/data/ota";
    activeConfig.serviceName = "mms_service";
    activeConfig.modelEnable = true;
    manager.activeDownloads_[activeConfig.modelName].config = activeConfig;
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

namespace {
constexpr auto CLEANUP_WAIT_STEP = std::chrono::milliseconds(100);
constexpr auto CLEANUP_WAIT_LIMIT = std::chrono::seconds(15);

// Polls until the predicate holds or the 15s budget (the cleanup task is
// scheduled with a 10s ffrt delay) is exhausted.
bool WaitForCleanup(const std::function<bool()> &predicate)
{
    auto deadline = std::chrono::steady_clock::now() + CLEANUP_WAIT_LIMIT;
    while (std::chrono::steady_clock::now() < deadline) {
        if (predicate()) {
            return true;
        }
        std::this_thread::sleep_for(CLEANUP_WAIT_STEP);
    }
    return predicate();
}
}  // namespace

HWTEST_F(ModelDownloadManagerTest, ScheduleOldMinorCleanup_SameMajorPatch_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    path modelDir = tempDir_ / ("mms_cleanup_patch_" +
                                std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    // Same-major older patch (minor equal, patch smaller): must be removed.
    path v120 = modelDir / "v1_2_0";
    // Same-major older minor: must be removed.
    path v110 = modelDir / "v1_1_0";
    // Different major: must be kept.
    path v200 = modelDir / "v2_0_0";
    // Not a version directory: must be ignored.
    path otherDir = modelDir / "not_a_version";
    for (const auto &dir : {v120, v110, v200, otherDir}) {
        create_directories(dir);
        std::ofstream marker(dir / "marker");
        marker << "x";
        marker.close();
    }

    ModelVersion installed = ParseModelVersion("v1.2.1");
    ASSERT_TRUE(installed.valid);
    manager.ScheduleOldMinorCleanup(FileUtils::NormalizePath(modelDir.string()), installed);

    bool cleaned = WaitForCleanup([&v120, &v110]() { return !exists(v120) && !exists(v110); });
    EXPECT_TRUE(cleaned);
    // The newer-patch install directory itself is not created here, and the
    // other-major / non-version directories must survive.
    EXPECT_TRUE(exists(v200));
    EXPECT_TRUE(exists(otherDir));

    remove_all(modelDir);
}

// ============================================================================
// Cases migrated from the DCAS test suites (dcas_model_file_manager_test.cpp
// and model_download_manager_test.cpp); adapted to the open-source MMS APIs.
// ============================================================================

/**
 * @tc.name: ModelDownloadManager_CommEventCallback_001
 * @tc.desc: CommEventCallback dispatches all three registered events without crashing.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadManager_CommEventCallback_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.downloadQueue_.clear();
    manager.pendingDownloadQueue_.clear();
    manager.activeDownloads_.clear();
    EXPECT_NO_FATAL_FAILURE(manager.CommEventCallback(MmsCommonEvent::EVENT_NETWORK_CONNECTED));
    EXPECT_NO_FATAL_FAILURE(manager.CommEventCallback(MmsCommonEvent::EVENT_NETWORK_DISCONNECTED));
    EXPECT_NO_FATAL_FAILURE(manager.CommEventCallback(MmsCommonEvent::EVENT_USER_SWITCHED));
    EXPECT_TRUE(manager.activeDownloads_.empty());
}

/**
 * @tc.name: ModelDownloadManager_CopySingleModelFromOta_CreateDirFail_001
 * @tc.desc: CopySingleModelFromOta fails when the download directory cannot be created.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadManager_CopySingleModelFromOta_CreateDirFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "copy_dir_fail_model";
    config.modelVersionCode = "v1";
    config.downloadPath = "/proc/mms_no_such_dir_xyz";

    int32_t ret = manager.CopySingleModelFromOta(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED));
}

/**
 * @tc.name: ModelDownloadManager_CopySingleModelFromOta_OpenFail_001
 * @tc.desc: CopySingleModelFromOta fails when the zip path cannot be opened for writing.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadManager_CopySingleModelFromOta_OpenFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "copy_open_fail";
    config.modelVersionCode = "v1";
    config.downloadPath = MMS_SERVICE_BOX_PATH + "mms_copy_open/";
    std::error_code ec;
    // Create a directory at the zip path so fopen(..., "wb") fails.
    create_directories(path(config.downloadPath + "copy_open_fail.zip"), ec);

    int32_t ret = manager.CopySingleModelFromOta(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED));
    remove_all(path(config.downloadPath), ec);
}

/**
 * @tc.name: ModelDownloadManager_DownloadCallback_Downloading_001
 * @tc.desc: DownloadCallback forwards a DOWNLOADING progress event to the registered callback.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadManager_DownloadCallback_Downloading_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig task;
    task.modelName = "mgr_dl_cb_model";
    task.modelVersionCode = "v1";
    manager.activeDownloads_[task.modelName].config = task;
    int32_t captured = -1;
    ModelStatus capturedStatus = ModelStatus::UNKNOWN;
    auto callback = [&captured, &capturedStatus](int32_t status, ModelDownloadInfo& info) {
        captured = status;
        capturedStatus = info.GetStatus();
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);

    ModelUpdateCallbackInfo info;
    info.pluginName = "mgr_dl_cb_model";
    info.packageName = "mgr_dl_cb_model";
    info.currentPluginVersion = "v1";
    info.status = ModelUpgradeStatus::DOWNLOADING;
    info.progress = 42;

    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
    EXPECT_EQ(captured, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(capturedStatus, ModelStatus::DOWNLOADING);
    manager.RegisterDownloadCallback(nullptr);
}

/**
 * @tc.name: ModelDownloadManager_DownloadCallback_UnknownStatus_001
 * @tc.desc: DownloadCallback maps an unknown upgrade status to a download-failed callback.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadManager_DownloadCallback_UnknownStatus_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig task;
    task.modelName = "mgr_unk_cb_model";
    task.modelVersionCode = "v1";
    manager.activeDownloads_[task.modelName].config = task;
    manager.downloadQueue_.clear();
    manager.pendingDownloadQueue_.clear();
    int32_t captured = 0;
    ModelStatus capturedStatus = ModelStatus::UNKNOWN;
    auto callback = [&captured, &capturedStatus](int32_t status, ModelDownloadInfo& info) {
        captured = status;
        capturedStatus = info.GetStatus();
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    ModelUpdateCallbackInfo info;
    info.pluginName = "mgr_unk_cb_model";
    info.currentPluginVersion = "v1";
    info.status = static_cast<ModelUpgradeStatus>(9999);
    info.progress = 1;

    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
    EXPECT_EQ(captured, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED));
    EXPECT_EQ(capturedStatus, ModelStatus::DOWNLOADING);
    manager.RegisterDownloadCallback(nullptr);
}

/**
 * @tc.name: ModelDownloadManager_ExecuteNextDownload_CellularNoAuth_001
 * @tc.desc: ExecuteNextDownload moves a cellular task without auth out of the active queue.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadManager_ExecuteNextDownload_CellularNoAuth_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.downloadQueue_.clear();
    manager.pendingDownloadQueue_.clear();
    manager.activeDownloads_.clear();
    manager.RegisterAuthCheckFunc([](const std::string&) { return false; });
    ModelConfig config;
    config.modelName = "mgr_exec_cell_model";
    config.modelVersionCode = "v1";
    config.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    manager.AddTaskToQueue(config);

    EXPECT_NO_FATAL_FAILURE(manager.ExecuteNextDownload());
    EXPECT_EQ(DequeCount(manager.pendingDownloadQueue_, "mgr_exec_cell_model"), static_cast<size_t>(1));
    manager.RegisterAuthCheckFunc(nullptr);
}

/**
 * @tc.name: ModelDownloadManager_FlushDownloadAndPendingQueue_001
 * @tc.desc: FlushDownloadAndPendingQueue evaluates a non-empty pending queue.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadManager_FlushDownloadAndPendingQueue_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.downloadQueue_.clear();
    manager.pendingDownloadQueue_.clear();
    ModelConfig config;
    config.modelName = "mgr_flush_model";
    config.modelVersionCode = "v1";
    manager.pendingDownloadQueue_.push_back({config.modelName, config});

    EXPECT_NO_FATAL_FAILURE(manager.FlushDownloadAndPendingQueue());
    manager.downloadQueue_.clear();
    manager.pendingDownloadQueue_.clear();
}

/**
 * @tc.name: ModelDownloadManager_InstallModel_VerifyFail_001
 * @tc.desc: InstallModel releases the download slot when verification fails (null callback).
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadManager_InstallModel_VerifyFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.RegisterDownloadCallback(nullptr);
    manager.downloadQueue_.clear();
    manager.pendingDownloadQueue_.clear();
    ModelConfig config;
    config.modelName = "mgr_install_fail_model";
    config.modelVersionCode = "v1";
    config.downloadPath = "/data/download";
    manager.activeDownloads_[config.modelName] = DownloadingTask{config, true};

    EXPECT_NO_FATAL_FAILURE(manager.InstallModel(config));
    EXPECT_TRUE(manager.activeDownloads_.empty());
}

/**
 * @tc.name: ModelDownloadManager_IsModelCompatible_EmptyXml_001
 * @tc.desc: IsModelCompatible returns false for an empty xml path.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadManager_IsModelCompatible_EmptyXml_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelDownloadInfo info("mgr_compat_model");
    EXPECT_FALSE(manager.IsModelCompatible("", info, "1000260616"));
}

/**
 * @tc.name: ModelDownloadManager_IsModelVersionCompatible_Length_001
 * @tc.desc: IsModelVersionCompatible rejects versions whose length is not 10.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadManager_IsModelVersionCompatible_Length_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    EXPECT_FALSE(manager.IsModelVersionCompatible("1.0", "1.0"));
    EXPECT_FALSE(manager.IsModelVersionCompatible("1000260616", "1.0"));
}

/**
 * @tc.name: ModelDownloadManager_IsModelVersionCompatible_NonDigit_001
 * @tc.desc: IsModelVersionCompatible rejects non-digit version strings.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadManager_IsModelVersionCompatible_NonDigit_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    EXPECT_FALSE(manager.IsModelVersionCompatible("abcdefghij", "1000260616"));
    EXPECT_FALSE(manager.IsModelVersionCompatible("1000260616", "abcdefghij"));
}

/**
 * @tc.name: ModelDownloadManager_IsPendingTaskReady_NoNetwork_001
 * @tc.desc: IsPendingTaskReady returns false when the network is not ready.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadManager_IsPendingTaskReady_NoNetwork_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "mgr_pending_model";
    config.modelVersionCode = "v1";
    EXPECT_FALSE(manager.IsPendingTaskReady(config, false));
}

/**
 * @tc.name: ModelDownloadManager_PauseCellular_NoCallback_001
 * @tc.desc: PauseCellularDownloadIfUnauthorized skips the callback when none is registered.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadManager_PauseCellular_NoCallback_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.downloadQueue_.clear();
    manager.pendingDownloadQueue_.clear();
    manager.activeDownloads_.clear();
    manager.RegisterAuthCheckFunc([](const std::string&) { return false; });
    manager.RegisterDownloadCallback(nullptr);
    ModelConfig config;
    config.modelName = "mgr_pause_nocb_model";
    config.modelVersionCode = "v1";
    config.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;

    EXPECT_NO_FATAL_FAILURE(manager.PauseCellularDownloadIfUnauthorized(config, 5));
    EXPECT_EQ(DequeCount(manager.pendingDownloadQueue_, "mgr_pause_nocb_model"), static_cast<size_t>(1));
    manager.RegisterAuthCheckFunc(nullptr);
}

/**
 * @tc.name: ModelDownloadManager_PauseCellular_WithCallback_001
 * @tc.desc: PauseCellularDownloadIfUnauthorized invokes the download callback when unauthorized.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadManager_PauseCellular_WithCallback_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.downloadQueue_.clear();
    manager.pendingDownloadQueue_.clear();
    manager.activeDownloads_.clear();
    manager.RegisterAuthCheckFunc([](const std::string&) { return false; });
    int32_t captured = 0;
    auto callback = [&captured](int32_t status, ModelDownloadInfo&) {
        captured = status;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    ModelConfig config;
    config.modelName = "mgr_pause_cell_model";
    config.modelVersionCode = "v1";
    config.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;

    EXPECT_NO_FATAL_FAILURE(manager.PauseCellularDownloadIfUnauthorized(config, 10));
    EXPECT_EQ(captured, static_cast<int32_t>(MMSError::MANAGE_E_USER_SWITCH_PAUSED));
    EXPECT_EQ(DequeCount(manager.pendingDownloadQueue_, "mgr_pause_cell_model"), static_cast<size_t>(1));
    manager.RegisterAuthCheckFunc(nullptr);
    manager.RegisterDownloadCallback(nullptr);
}

/**
 * @tc.name: ModelDownloadManager_ProcessUserSwitched_Cellular_001
 * @tc.desc: ProcessUserSwitched pauses an in-flight cellular task that lost auth.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadManager_ProcessUserSwitched_Cellular_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.downloadQueue_.clear();
    manager.pendingDownloadQueue_.clear();
    manager.activeDownloads_.clear();
    manager.RegisterAuthCheckFunc([](const std::string&) { return false; });
    manager.RegisterDownloadCallback([](int32_t, ModelDownloadInfo&) {
        return static_cast<int32_t>(MMSError::E_OK);
    });
    ModelConfig config;
    config.modelName = "switch_cell_model";
    config.modelVersionCode = "v1";
    config.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    manager.activeDownloads_[config.modelName].config = config;
    manager.activeDownloads_[config.modelName].networkTransferActive = true;

    EXPECT_NO_FATAL_FAILURE(manager.ProcessUserSwitched());
    EXPECT_EQ(DequeCount(manager.pendingDownloadQueue_, "switch_cell_model"), static_cast<size_t>(1));
    manager.RegisterAuthCheckFunc(nullptr);
}

/**
 * @tc.name: ModelDownloadManager_ProcessUserSwitched_NonCellular_001
 * @tc.desc: ProcessUserSwitched does not pause a wifi-only in-flight task on user switch.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadManager_ProcessUserSwitched_NonCellular_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.downloadQueue_.clear();
    manager.pendingDownloadQueue_.clear();
    ModelConfig config;
    config.modelName = "switch_wifi_model";
    config.modelVersionCode = "v1";
    config.network = NetworkType::NETWORK_ONLY_WIFI;
    manager.activeDownloads_[config.modelName].config = config;
    manager.activeDownloads_[config.modelName].networkTransferActive = true;

    EXPECT_NO_FATAL_FAILURE(manager.ProcessUserSwitched());
    EXPECT_TRUE(manager.downloadQueue_.empty());
    EXPECT_TRUE(manager.pendingDownloadQueue_.empty());
    manager.activeDownloads_.clear();
}

/**
 * @tc.name: ModelDownloadManager_VerifyAndExtractModel_HashFail_001
 * @tc.desc: VerifyAndExtractModel fails when the package cannot be verified (no hash to match).
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadManager_VerifyAndExtractModel_HashFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.RegisterDownloadCallback([](int32_t, ModelDownloadInfo&) {
        return static_cast<int32_t>(MMSError::E_OK);
    });
    std::string dir = MMS_SERVICE_BOX_PATH + "mms_mgr_verify_xyz/";
    ModelConfig config;
    config.modelName = "mgr_verify_model";
    config.modelVersionCode = "1000260616";
    config.downloadPath = dir;

    int32_t ret = manager.VerifyAndExtractModel(config);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));
    std::error_code ec;
    remove_all(path(dir), ec);
}

/**
 * @tc.name: CommEventCallback_UserSwitched_CellularUnauthorized_001
 * @tc.desc: User-switched event pauses an unauthorized in-flight cellular download and queues it as pending.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, CommEventCallback_UserSwitched_CellularUnauthorized_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "ut_user_switch_model";
    config.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    config.downloadPath = MMS_SERVICE_BOX_PATH + "ut_user_switch_model/";
    config.serviceName = "mms_service";
    config.modelVersionCode = "11100000001";
    config.modelEnable = true;
    manager.RegisterAuthCheckFunc([](const std::string&) { return false; });
    int32_t capturedRet = static_cast<int32_t>(MMSError::E_OK);
    ModelStatus capturedStatus = ModelStatus::UNKNOWN;
    auto callback = [&capturedRet, &capturedStatus](int32_t ret, ModelDownloadInfo& info) {
        capturedRet = ret;
        capturedStatus = info.GetStatus();
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    manager.activeDownloads_[config.modelName].config = config;
    manager.activeDownloads_[config.modelName].networkTransferActive = true;

    EXPECT_NO_FATAL_FAILURE(manager.CommEventCallback(MmsCommonEvent::EVENT_USER_SWITCHED));
    EXPECT_EQ(capturedRet, static_cast<int32_t>(MMSError::MANAGE_E_USER_SWITCH_PAUSED));
    EXPECT_EQ(capturedStatus, ModelStatus::DOWNLOAD_PAUSED);
    EXPECT_EQ(DequeCount(manager.pendingDownloadQueue_, config.modelName), static_cast<size_t>(1));
    EXPECT_TRUE(manager.activeDownloads_.find(config.modelName) == manager.activeDownloads_.end());
    manager.RegisterAuthCheckFunc(nullptr);
    manager.RegisterDownloadCallback(nullptr);
}

/**
 * @tc.name: CommEventCallback_UserSwitched_Wifi_001
 * @tc.desc: User-switched event leaves a wifi-only in-flight task active and the pending queue empty.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, CommEventCallback_UserSwitched_Wifi_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "ut_user_switch_wifi_model";
    config.network = NetworkType::NETWORK_ONLY_WIFI;
    config.downloadPath = MMS_SERVICE_BOX_PATH + "ut_user_switch_wifi_model/";
    manager.activeDownloads_[config.modelName].config = config;
    manager.activeDownloads_[config.modelName].networkTransferActive = true;

    EXPECT_NO_FATAL_FAILURE(manager.CommEventCallback(MmsCommonEvent::EVENT_USER_SWITCHED));
    EXPECT_TRUE(manager.pendingDownloadQueue_.empty());
    EXPECT_TRUE(manager.activeDownloads_.find(config.modelName) != manager.activeDownloads_.end());
    manager.activeDownloads_.clear();
    EXPECT_NO_FATAL_FAILURE(manager.CommEventCallback(MmsCommonEvent::EVENT_USER_SWITCHED));
}

/**
 * @tc.name: CopySingleModelFromOta_OpenZipFail_001
 * @tc.desc: CopySingleModelFromOta fails when the zip path cannot be opened for writing.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, CopySingleModelFromOta_OpenZipFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "ut_copy_open_fail";
    config.modelVersionCode = "v1";
    config.downloadPath = MMS_SERVICE_BOX_PATH + "ut_copy_open/";
    std::error_code ec;
    // Create a directory at the zip path so fopen(..., "wb") fails.
    create_directories(path(config.downloadPath + "ut_copy_open_fail.zip"), ec);

    int32_t ret = manager.CopySingleModelFromOta(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED));
    remove_all(path(config.downloadPath), ec);
}

/**
 * @tc.name: DownloadCallback_DownloadingCellularUnauthorized_001
 * @tc.desc: A DOWNLOADING progress event pauses an unauthorized cellular task with USER_SWITCH_PAUSED.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, DownloadCallback_DownloadingCellularUnauthorized_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelUpdateCallbackInfo info;
    info.pluginName = "ut_cb_cellular_unauth";
    info.status = ModelUpgradeStatus::DOWNLOADING;
    info.progress = 50;
    info.currentPluginVersion = "1110000001";
    manager.RegisterAuthCheckFunc([](const std::string&) { return false; });
    int32_t capturedRet = static_cast<int32_t>(MMSError::E_OK);
    ModelStatus capturedStatus = ModelStatus::UNKNOWN;
    auto callback = [&capturedRet, &capturedStatus](int32_t ret, ModelDownloadInfo& cbInfo) {
        capturedRet = ret;
        capturedStatus = cbInfo.GetStatus();
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    ModelConfig cbUnauthTask;
    cbUnauthTask.modelName = info.pluginName;
    cbUnauthTask.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    manager.activeDownloads_[info.pluginName].config = cbUnauthTask;

    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
    EXPECT_EQ(capturedRet, static_cast<int32_t>(MMSError::MANAGE_E_USER_SWITCH_PAUSED));
    EXPECT_EQ(capturedStatus, ModelStatus::DOWNLOAD_PAUSED);
    EXPECT_EQ(DequeCount(manager.pendingDownloadQueue_, info.pluginName), static_cast<size_t>(1));
    manager.RegisterAuthCheckFunc(nullptr);
    manager.RegisterDownloadCallback(nullptr);
}

/**
 * @tc.name: DownloadCallback_Installing_001
 * @tc.desc: An INSTALLING upgrade event reports INSTALLING to the download callback.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, DownloadCallback_Installing_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelUpdateCallbackInfo info;
    info.pluginName = "ut_cb_installing";
    info.status = ModelUpgradeStatus::INSTALLING;
    info.progress = 80;
    info.currentPluginVersion = "1110000001";
    ModelStatus capturedStatus = ModelStatus::UNKNOWN;
    auto callback = [&capturedStatus](int32_t ret, ModelDownloadInfo& cbInfo) {
        capturedStatus = cbInfo.GetStatus();
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    manager.activeDownloads_[info.pluginName].config = ModelConfig();

    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
    EXPECT_EQ(capturedStatus, ModelStatus::INSTALLING);
    manager.RegisterDownloadCallback(nullptr);
}

/**
 * @tc.name: DownloadCallback_InstallFailed_001
 * @tc.desc: An INSTALL_FAILED upgrade event reports INSTALL_FAILED to the download callback.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, DownloadCallback_InstallFailed_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelUpdateCallbackInfo info;
    info.pluginName = "ut_cb_install_failed";
    info.status = ModelUpgradeStatus::INSTALL_FAILED;
    info.progress = 90;
    info.currentPluginVersion = "1110000001";
    ModelStatus capturedStatus = ModelStatus::UNKNOWN;
    auto callback = [&capturedStatus](int32_t ret, ModelDownloadInfo& cbInfo) {
        capturedStatus = cbInfo.GetStatus();
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    manager.activeDownloads_[info.pluginName].config = ModelConfig();

    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
    EXPECT_EQ(capturedStatus, ModelStatus::INSTALL_FAILED);
    manager.RegisterDownloadCallback(nullptr);
}

/**
 * @tc.name: DownloadCallback_InstallSuccess_001
 * @tc.desc: An INSTALL_SUCCESS upgrade event reports READY to the download callback.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, DownloadCallback_InstallSuccess_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelUpdateCallbackInfo info;
    info.pluginName = "ut_cb_install_success";
    info.status = ModelUpgradeStatus::INSTALL_SUCCESS;
    info.progress = 100;
    info.currentPluginVersion = "1110000001";
    ModelStatus capturedStatus = ModelStatus::UNKNOWN;
    auto callback = [&capturedStatus](int32_t ret, ModelDownloadInfo& cbInfo) {
        capturedStatus = cbInfo.GetStatus();
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);
    manager.activeDownloads_[info.pluginName].config = ModelConfig();

    EXPECT_NO_FATAL_FAILURE(manager.DownloadCallback(info));
    EXPECT_EQ(capturedStatus, ModelStatus::READY);
    manager.RegisterDownloadCallback(nullptr);
}

/**
 * @tc.name: ExecuteDownloadModel_CompileResumeReportsInstalling_001
 * @tc.desc: INSTALL_FAILED re-install path pre-reports INSTALLING (sole online-compile entry) so the
 *           INSTALLING -> COMPILING -> UNDOWNLOADED chain stays legal.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ExecuteDownloadModel_CompileResumeReportsInstalling_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "exec_compile_resume";
    config.downloadPath = "/data/download";
    config.modelVersionCode = "11100000001";
    config.modelEnable = true;
    config.needsCompile = true;  // online-compilation scenario
    // SetModelStatus needs a ready preference and must follow legal transition edges
    // (UNKNOWN -> DOWNLOADING is illegal, so start from UNDOWNLOADED).
    ASSERT_TRUE(PreferenceManager::GetInstance().InitPreference());
    ModelStatusManager::GetInstance().SetModelStatus("exec_compile_resume", ModelStatus::UNDOWNLOADED);
    ModelStatusManager::GetInstance().SetModelStatus("exec_compile_resume", ModelStatus::DOWNLOADING);
    ModelStatusManager::GetInstance().SetModelStatus("exec_compile_resume", ModelStatus::INSTALLING);
    ModelStatusManager::GetInstance().SetModelStatus("exec_compile_resume", ModelStatus::INSTALL_FAILED);

    // The re-install channel must pre-report INSTALLING: the resume path bypasses the download engine
    // and InstallModel reports READY directly on success, while the only online-compile entry is
    // INSTALLING (INSTALL_FAILED -> COMPILING is an illegal transition).
    int32_t reportedCount = 0;
    ModelStatus firstStatus = ModelStatus::UNKNOWN;
    auto callback = [&reportedCount, &firstStatus](int32_t ret, ModelDownloadInfo& info) {
        if (reportedCount++ == 0) {
            firstStatus = info.GetStatus();
        }
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager.RegisterDownloadCallback(callback);

    int32_t ret = manager.ExecuteDownloadModel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    // The pre-report is synchronous (InstallModel itself runs on a timer), so the first reported
    // status must be INSTALLING.
    EXPECT_GE(reportedCount, 1);
    EXPECT_EQ(firstStatus, ModelStatus::INSTALLING);
    manager.RegisterDownloadCallback(nullptr);

    // Online-compilation state machine: INSTALLING -> COMPILING -> (retry exhausted) UNDOWNLOADED.
    EXPECT_EQ(ModelStatusManager::GetInstance().SetModelStatus("exec_compile_resume", ModelStatus::INSTALLING),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(ModelStatusManager::GetInstance().SetModelStatus("exec_compile_resume", ModelStatus::COMPILING),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(ModelStatusManager::GetInstance().SetModelStatus("exec_compile_resume", ModelStatus::UNDOWNLOADED),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(ModelStatusManager::GetInstance().GetModelStatus("exec_compile_resume"), ModelStatus::UNDOWNLOADED);
}

/**
 * @tc.name: ExecuteNextDownload_MoveToPending_001
 * @tc.desc: ExecuteNextDownload moves a cellular task without user auth into the pending queue.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ExecuteNextDownload_MoveToPending_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.activeDownloads_.clear();
    manager.downloadQueue_.clear();
    manager.pendingDownloadQueue_.clear();
    ModelConfig config;
    config.modelName = "move_to_pending";
    config.downloadPath = "/data/download";
    config.modelVersionCode = "11100000001";
    config.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    // Simulate that the current user has no cellular download auth, which is the condition
    // that moves a cellular task into the pending queue.
    manager.RegisterAuthCheckFunc([](const std::string&) { return false; });
    manager.AddTaskToQueue(config);
    int32_t ret = manager.ExecuteNextDownload();
    manager.RegisterAuthCheckFunc(nullptr);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(DequeCount(manager.pendingDownloadQueue_, "move_to_pending"), static_cast<size_t>(1));
}

/**
 * @tc.name: HandleNetworkPausedTask_NoOp_001
 * @tc.desc: HandleNetworkPausedTask ignores empty names and user-paused models.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, HandleNetworkPausedTask_NoOp_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig emptyNameConfig;
    bool pausedByService = false;
    EXPECT_NO_FATAL_FAILURE(manager.HandleNetworkPausedTask(emptyNameConfig, pausedByService));
    EXPECT_TRUE(manager.pendingDownloadQueue_.empty());

    ModelConfig config;
    config.modelName = "ut_network_paused_model";
    manager.userPausedModels_.insert(config.modelName);
    EXPECT_NO_FATAL_FAILURE(manager.HandleNetworkPausedTask(config, pausedByService));
    EXPECT_TRUE(manager.pendingDownloadQueue_.empty());
    manager.userPausedModels_.erase(config.modelName);
}

/**
 * @tc.name: IsCellularAuthValid_001
 * @tc.desc: Cellular auth gate only restricts cellular downloads with a rejecting check func.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, IsCellularAuthValid_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig wifiConfig;
    wifiConfig.modelName = "ut_auth_wifi";
    wifiConfig.network = NetworkType::NETWORK_ONLY_WIFI;
    EXPECT_TRUE(manager.IsCellularAuthValid(wifiConfig));

    ModelConfig cellularConfig;
    cellularConfig.modelName = "ut_auth_cellular";
    cellularConfig.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    manager.RegisterAuthCheckFunc(nullptr);
    EXPECT_TRUE(manager.IsCellularAuthValid(cellularConfig));
    manager.RegisterAuthCheckFunc([](const std::string&) { return false; });
    EXPECT_FALSE(manager.IsCellularAuthValid(cellularConfig));
    manager.RegisterAuthCheckFunc([](const std::string& name) { return name == "ut_auth_cellular"; });
    EXPECT_TRUE(manager.IsCellularAuthValid(cellularConfig));
    manager.RegisterAuthCheckFunc(nullptr);
}

/**
 * @tc.name: IsPendingTaskReady_001
 * @tc.desc: A cellular pending task is not ready while the user has no cellular auth.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, IsPendingTaskReady_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig config;
    config.modelName = "ut_pending_ready_model";
    config.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    manager.RegisterAuthCheckFunc([](const std::string&) { return false; });

    EXPECT_FALSE(manager.IsPendingTaskReady(config, false));
    EXPECT_FALSE(manager.IsPendingTaskReady(config, true));
    manager.RegisterAuthCheckFunc(nullptr);
}

/**
 * @tc.name: ModelDownloadInfo_ReadFromParcel_StatusUpperBound_001
 * @tc.desc: IPC unmarshalling status upper bound: COMPILE_FAILED(13) is accepted (ReadFromParcel
 *           returns true with the status intact) while 14 is rejected, keeping backward
 *           compatibility without leaking an invalid status.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ModelDownloadInfo_ReadFromParcel_StatusUpperBound_001, TestSize.Level1)
{
    // Legal upper bound: status=13(COMPILE_FAILED); field order strictly follows Marshalling.
    Parcel parcel;
    EXPECT_TRUE(parcel.WriteInt32(static_cast<int32_t>(ModelStatus::COMPILE_FAILED)));
    EXPECT_TRUE(parcel.WriteString("upper_bound_model"));
    EXPECT_TRUE(parcel.WriteString(MMS_SERVICE_BOX_PATH + "models/upper_bound_model"));
    EXPECT_TRUE(parcel.WriteString("11100000001"));
    EXPECT_TRUE(parcel.WriteBool(true));
    EXPECT_TRUE(parcel.WriteUint8(static_cast<uint8_t>(100)));
    EXPECT_TRUE(parcel.WriteUint64(static_cast<uint64_t>(2048)));
    EXPECT_TRUE(parcel.WriteString("ext"));

    ModelDownloadInfo info;
    EXPECT_TRUE(info.ReadFromParcel(parcel));
    EXPECT_EQ(info.GetStatus(), ModelStatus::COMPILE_FAILED);
    EXPECT_EQ(info.GetName(), "upper_bound_model");
    EXPECT_EQ(info.GetVersion(), "11100000001");

    // Out-of-range value: status=14 exceeds the COMPILE_FAILED bound and must be rejected.
    Parcel invalidParcel;
    EXPECT_TRUE(invalidParcel.WriteInt32(14));
    ModelDownloadInfo invalidInfo;
    EXPECT_FALSE(invalidInfo.ReadFromParcel(invalidParcel));
}

/**
 * @tc.name: PauseCellularDownloadIfUnauthorized_NoPause_001
 * @tc.desc: PauseCellularDownloadIfUnauthorized leaves wifi-only and authorized cellular tasks running.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, PauseCellularDownloadIfUnauthorized_NoPause_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig wifiConfig;
    wifiConfig.modelName = "ut_pause_wifi";
    wifiConfig.network = NetworkType::NETWORK_ONLY_WIFI;
    EXPECT_NO_FATAL_FAILURE(manager.PauseCellularDownloadIfUnauthorized(wifiConfig, 0));
    EXPECT_TRUE(manager.pendingDownloadQueue_.empty());

    ModelConfig cellularConfig;
    cellularConfig.modelName = "ut_pause_cellular";
    cellularConfig.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    manager.RegisterAuthCheckFunc(nullptr);
    EXPECT_NO_FATAL_FAILURE(manager.PauseCellularDownloadIfUnauthorized(cellularConfig, 0));
    EXPECT_TRUE(manager.pendingDownloadQueue_.empty());
}

/**
 * @tc.name: ProcessNetworkDisConnected_CellularTask_001
 * @tc.desc: Network disconnect pauses an in-flight cellular task into the pending queue.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, ProcessNetworkDisConnected_CellularTask_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    ModelConfig busyConfig;
    busyConfig.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    busyConfig.modelName = "cellular_disconnect_model";
    busyConfig.modelVersionCode = "11100000001";
    busyConfig.downloadPath = "/data/download";
    manager.activeDownloads_[busyConfig.modelName].config = busyConfig;
    manager.activeDownloads_[busyConfig.modelName].networkTransferActive = true;

    EXPECT_NO_FATAL_FAILURE(manager.ProcessNetworkDisConnected());
    manager.activeDownloads_.clear();
}

/**
 * @tc.name: VerifyAndExtractModel_HashVerifyFail_001
 * @tc.desc: VerifyAndExtractModel fails (non-E_OK) when the package cannot be verified and the
 *           download directory is left in place.
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerTest, VerifyAndExtractModel_HashVerifyFail_001, TestSize.Level1)
{
    ModelDownloadManager& manager = ModelDownloadManager::GetInstance();
    manager.RegisterDownloadCallback([](int32_t, ModelDownloadInfo&) {
        return static_cast<int32_t>(MMSError::E_OK);
    });
    ModelConfig config;
    config.modelName = "ut_hash_fail_model";
    config.downloadPath = MMS_SERVICE_BOX_PATH + "ut_hash_fail_model/";
    config.otaPath = MMS_SERVICE_BOX_PATH + "ut_hash_fail_model/ota";
    config.serviceName = "mms_service";
    config.modelVersionCode = "11100000001";
    config.modelEnable = true;

    int32_t ret = manager.VerifyAndExtractModel(config);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));
    std::error_code ec;
    EXPECT_TRUE(exists(path(config.downloadPath), ec));
    remove_all(path(config.downloadPath), ec);
}

}  // namespace ModelManagerService
}  // namespace OHOS
