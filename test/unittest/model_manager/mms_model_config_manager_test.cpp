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
#include "model_config_manager.h"
#include "file_utils.h"
#include "mms_error_code.h"
#include "file_utils.h"
#include "preference_manager.h"
#include "cJSON.h"
#include <fstream>
#include <sstream>
#include <vector>
#include <map>
#include <string>
#include <string_view>
#include <thread>
#include <future>

constexpr const char* MMS_MODEL_LIST_PATH = "/system/etc/dcas/dcas_model_list.json";
constexpr const char* OTA_MODEL_LIST = "model_ota_config.json";
constexpr const char* OTA_MODEL_LIST_BACKUP = "model_ota_config_backup.json";
constexpr const char* MMS_SERVICE_BOX_PATH = "/data/service/el1/public/dcas_service/";
constexpr const char* MODEL_CONFIG_PREFERENCE = "dcas_model_config_list";
constexpr const char* MODEL_CONFIG_PREFERENCE_BACKUP = "dcas_model_config_list_backup";

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {

class ModelConfigManagerTest : public ::testing::Test {
protected:
    static void SetUpTestCase() {}

    static void TearDownTestCase() {}
    void SetUp() override
    {
        PreferenceManager::GetInstance().InitPreference();
        ModelConfigManager::GetInstance().InitModelConfig();
        ModelConfig config = {.modelName = "msdp_bert",
                              .otaPath = "/data/service/el1/public/mms_service/models/msdp_bert/",
                              .romPath = "/data/local/tmp/",
                              .modelVersionCode = "1000260616",
                              .modelFiles = {"/data/local/tmp/test.om"},
                              .modelEnable = true,
                              .romInstall = true};

        ModelConfigManager::GetInstance().romModelConfigs_.emplace("msdp_bert", config);
    }
    void TearDown() override {}
};

/**
 * @tc.name: ModelConfigManagerGetInstance001
 * @tc.desc: Test for GetInstance function
 * @tc.type: FUNC
 * @tc.require: Ensure singleton instance is created correctly
 */
HWTEST_F(ModelConfigManagerTest, GetInstance001, TestSize.Level1)
{
    ModelConfigManager& instance1 = ModelConfigManager::GetInstance();
    ModelConfigManager& instance2 = ModelConfigManager::GetInstance();
    EXPECT_EQ(&instance1, &instance2);
}

HWTEST_F(ModelConfigManagerTest, GetInstanceConcurrent001, TestSize.Level1)
{
    constexpr int threadCount = 10;
    std::vector<std::future<ModelConfigManager*>> futures;
    for (int i = 0; i < threadCount; ++i) {
        futures.emplace_back(std::async(std::launch::async, []() -> ModelConfigManager* {
            return &ModelConfigManager::GetInstance();
        }));
    }
    std::vector<ModelConfigManager*> instances;
    for (auto& future : futures) {
        instances.push_back(future.get());
    }
    ModelConfigManager* firstInstance = instances[0];
    for (int i = 1; i < threadCount; ++i) {
        EXPECT_EQ(instances[i], firstInstance);
    }
}

/**
 * @tc.name: ModelConfigManagerInitModelConfig001
 * @tc.desc: Test for InitModelConfig function
 * @tc.type: FUNC
 * @tc.require: Parse model list from ROM and OTA config files
 */
HWTEST_F(ModelConfigManagerTest, InitModelConfig001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    int32_t ret = manager.InitModelConfig();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelConfigManagerHandleOtaConfigFile001
 * @tc.desc: Test for HandleOtaConfigFile function
 * @tc.type: FUNC
 * @tc.require: Handle OTA config file and restore from backup if needed
 */
HWTEST_F(ModelConfigManagerTest, HandleOtaConfigFile001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    FileUtils::DeleteFile(std::string(MMS_SERVICE_BOX_PATH) + OTA_MODEL_LIST);
    FileUtils::DeleteFile(std::string(MMS_SERVICE_BOX_PATH) + OTA_MODEL_LIST_BACKUP);
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE_BACKUP,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    int32_t ret = manager.HandleOtaConfigFile();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    std::string targetPath = std::string(MMS_SERVICE_BOX_PATH) + OTA_MODEL_LIST;
    ASSERT_TRUE(FileUtils::IsExistPath(targetPath));
    std::ifstream fileStream(targetPath);
    ASSERT_TRUE(fileStream.is_open());
    std::stringstream buffer;
    buffer << fileStream.rdbuf();
    std::string fileContent = buffer.str();
    ASSERT_FALSE(fileContent.empty());
    cJSON* rootJson = cJSON_Parse(fileContent.c_str());
    ASSERT_NE(rootJson, nullptr);
    cJSON* models = cJSON_GetObjectItemCaseSensitive(rootJson, "modellist");
    ASSERT_NE(models, nullptr);
    ASSERT_TRUE(cJSON_IsArray(models));
    cJSON_Delete(rootJson);
    int prefValue = 0;
    int32_t prefRet = PreferenceManager::GetInstance().GetPreferenceInt(MODEL_CONFIG_PREFERENCE, prefValue, -1);
    EXPECT_EQ(prefRet, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(prefValue, static_cast<int32_t>(ConfigFileStatus::READY));
}


/**
 * @tc.name: ModelConfigManagerHandleOtaConfigFile002
 * @tc.desc: Test for HandleOtaConfigFile function
 * @tc.type: FUNC
 * @tc.require: Handle OTA config file and restore from backup if needed
 */
HWTEST_F(ModelConfigManagerTest, HandleOtaConfigFile002, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();

    int32_t ret = manager.BackupCurrentConfig();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    std::string backupPath = std::string(MMS_SERVICE_BOX_PATH) + OTA_MODEL_LIST_BACKUP;
    ASSERT_TRUE(FileUtils::IsExistPath(backupPath));
    std::ifstream backupStream(backupPath);
    ASSERT_TRUE(backupStream.is_open());
    std::stringstream backupBuffer;
    backupBuffer << backupStream.rdbuf();
    std::string backupContent = backupBuffer.str();
    ASSERT_FALSE(backupContent.empty());
    cJSON* backupJson = cJSON_Parse(backupContent.c_str());
    ASSERT_NE(backupJson, nullptr);
    cJSON* backupModels = cJSON_GetObjectItemCaseSensitive(backupJson, "modellist");
    ASSERT_NE(backupModels, nullptr);
    ASSERT_TRUE(cJSON_IsArray(backupModels));
    cJSON_Delete(backupJson);
    bool result = FileUtils::DeleteFile(std::string(MMS_SERVICE_BOX_PATH) + OTA_MODEL_LIST);
    EXPECT_TRUE(result);
    ret = manager.HandleOtaConfigFile();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelConfigManagerHandleOtaConfigFile003
 * @tc.desc: Test for HandleOtaConfigFile function
 * @tc.type: FUNC
 * @tc.require: Handle OTA config file and restore from backup if needed
 */
HWTEST_F(ModelConfigManagerTest, HandleOtaConfigFile003, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    bool result = FileUtils::DeleteFile(std::string(MMS_SERVICE_BOX_PATH) + OTA_MODEL_LIST);
    EXPECT_TRUE(result);

    int32_t ret = manager.HandleOtaConfigFile();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelConfigManagerCheckConfigFileStatus001
 * @tc.desc: Test for CheckConfigFileStatus function
 * @tc.type: FUNC
 * @tc.require: Check if config file is valid and ready
 */
HWTEST_F(ModelConfigManagerTest, CheckConfigFileStatus001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    std::string path = std::string(MMS_SERVICE_BOX_PATH) + OTA_MODEL_LIST;
    std::string perfName = MODEL_CONFIG_PREFERENCE;
    bool status = manager.CheckConfigFileStatus(path, perfName);
    EXPECT_TRUE(status);
}

/**
 * @tc.name: ModelConfigManagerCreateOtaJsonConfig001
 * @tc.desc: Test for CreateOtaJsonConfig function
 * @tc.type: FUNC
 * @tc.require: Create a new OTA config file
 */
HWTEST_F(ModelConfigManagerTest, CreateOtaJsonConfig001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    bool result = manager.CreateOtaJsonConfig();
    EXPECT_TRUE(result);
    std::string filePath = std::string(MMS_SERVICE_BOX_PATH) + OTA_MODEL_LIST;
    std::ifstream fileStream(filePath);
    ASSERT_TRUE(fileStream.is_open());
    std::stringstream buffer;
    buffer << fileStream.rdbuf();
    std::string fileContent = buffer.str();
    ASSERT_FALSE(fileContent.empty());
    cJSON* rootJson = cJSON_Parse(fileContent.c_str());
    ASSERT_NE(rootJson, nullptr);
    cJSON* models = cJSON_GetObjectItemCaseSensitive(rootJson, "modellist");
    ASSERT_NE(models, nullptr);
    ASSERT_TRUE(cJSON_IsArray(models));
    cJSON_Delete(rootJson);
    int prefValue = 0;
    int32_t ret = PreferenceManager::GetInstance().GetPreferenceInt(MODEL_CONFIG_PREFERENCE, prefValue, -1);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(prefValue, static_cast<int32_t>(ConfigFileStatus::READY));
}

/**
 * @tc.name: ModelConfigManagerParseModelListJsonFile001
 * @tc.desc: Test for ParseModelListJsonFile function
 * @tc.type: FUNC
 * @tc.require: Parse model list from a JSON file
 */
HWTEST_F(ModelConfigManagerTest, ParseModelListJsonFile001, TestSize.Level1)
{
    std::string testPath = std::string(MMS_SERVICE_BOX_PATH) + "test_parse_list.json";
    std::string jsonContent = R"({"modellist":[{"modelName":"m1","modelVersionCode":"1110000001"}]})";
    std::ofstream ofs(testPath);
    ofs << jsonContent;
    ofs.close();

    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    std::map<std::string, ModelConfig> configs;
    int32_t ret = manager.ParseModelListJsonFile(testPath, configs);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    FileUtils::DeleteFile(testPath);
}

/**
 * @tc.name: ModelConfigManagerReadAndParseJsonFile001
 * @tc.desc: Test for ReadAndParseJsonFile function
 * @tc.type: FUNC
 * @tc.require: Read and parse a JSON file
 */
HWTEST_F(ModelConfigManagerTest, ReadAndParseJsonFile001, TestSize.Level1)
{
    std::string testPath = std::string(MMS_SERVICE_BOX_PATH) + "test_read_parse.json";
    std::string jsonContent = R"({"modellist":[]})";
    std::ofstream ofs(testPath);
    ofs << jsonContent;
    ofs.close();

    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    cJSON* rootJson = nullptr;
    int32_t ret = manager.ReadAndParseJsonFile(testPath, rootJson);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ASSERT_NE(rootJson, nullptr);
    cJSON* models = cJSON_GetObjectItemCaseSensitive(rootJson, "modellist");
    ASSERT_NE(models, nullptr);
    ASSERT_TRUE(cJSON_IsArray(models));
    cJSON_Delete(rootJson);
    FileUtils::DeleteFile(testPath);
}

/**
 * @tc.name: ModelConfigManagerParseModelList001
 * @tc.desc: Test for ParseModelList function
 * @tc.type: FUNC
 * @tc.require: Parse model list from JSON object
 */
HWTEST_F(ModelConfigManagerTest, ParseModelList001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    std::map<std::string, ModelConfig> configs;
    cJSON* rootJson = cJSON_Parse(R"({"modellist":[{"modelName":"m1","modelVersionCode":"1110000001"}]})");
    ASSERT_NE(rootJson, nullptr);
    int32_t ret = manager.ParseModelList(rootJson, configs);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    cJSON_Delete(rootJson);
}

/**
 * @tc.name: ModelConfigManagerParseSingleModel001
 * @tc.desc: Test for ParseSingleModel function
 * @tc.type: FUNC
 * @tc.require: Parse a single model from JSON object
 */
HWTEST_F(ModelConfigManagerTest, ParseSingleModel001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    const char* jsonStr = R"({
        "modelName": "single_test_model",
        "modelVersionCode": "1110000001",
        "otaPath": "/data/ota",
        "romPath": "/system/usr/dcas",
        "modelFiles": ["file1.om"],
        "modelEnable": true,
        "serviceName": "mms_service",
        "usingServices": ["svc1"],
        "cloudVersion": "1.0",
        "romInstall": false,
        "modelType": "UNKNOWN"
    })";
    cJSON* modelItemJson = cJSON_Parse(jsonStr);
    ASSERT_NE(modelItemJson, nullptr);

    ModelConfig model;
    int32_t ret = manager.ParseSingleModel(modelItemJson, model);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(model.modelName, "single_test_model");
    cJSON_Delete(modelItemJson);
}

/**
 * @tc.name: ModelConfigManagerParseStringArray001
 * @tc.desc: Test for ParseStringArray function
 * @tc.type: FUNC
 * @tc.require: Parse a string array from JSON
 */
HWTEST_F(ModelConfigManagerTest, ParseStringArray001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    cJSON* array = cJSON_Parse("[\"file1\", \"file2\"]");
    std::vector<std::string> result;
    manager.ParseStringArray(array, result);
    EXPECT_EQ(result.size(), 2);
    cJSON_Delete(array);
}

/**
 * @tc.name: ModelConfigManagerFlushModelConfig001
 * @tc.desc: Test for FlushModelConfig function
 * @tc.type: FUNC
 * @tc.require: Flush model config to file
 */
HWTEST_F(ModelConfigManagerTest, FlushModelConfig001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    std::vector<ModelConfig> modelConfigs;
    int32_t ret = manager.FlushModelConfig(modelConfigs, true);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelConfigManagerGetAllModelConfig001
 * @tc.desc: Test for GetAllModelConfig function
 * @tc.type: FUNC
 * @tc.require: Get all model configurations
 */
HWTEST_F(ModelConfigManagerTest, GetAllModelConfig001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    std::vector<ModelConfig> modelConfigs;
    ASSERT_NO_FATAL_FAILURE(manager.GetAllModelConfig(modelConfigs));
}

/**
 * @tc.name: ModelConfigManagerGetModelConfig001
 * @tc.desc: Test for GetModelConfig function
 * @tc.type: FUNC
 * @tc.require: Get a specific model configuration
 */
HWTEST_F(ModelConfigManagerTest, GetModelConfig001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    ModelConfig modelConfig;
    int32_t ret = manager.GetModelConfig("testModel", modelConfig);
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelConfigManagerIsModelSupported001
 * @tc.desc: Test for IsModelSupported function
 * @tc.type: FUNC
 * @tc.require: Check if a model is supported
 */
HWTEST_F(ModelConfigManagerTest, IsModelSupported001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    ModelConfig romConfig;
    bool result = manager.IsModelSupported("testModel", romConfig);
    EXPECT_FALSE(result);
}

/**
 * @tc.name: ModelConfigManagerGetInstallModelConfig001
 * @tc.desc: Test for GetInstallModelConfig function
 * @tc.type: FUNC
 * @tc.require: Get model config for an installed model
 */
HWTEST_F(ModelConfigManagerTest, GetInstallModelConfig001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    ModelConfig modelConfig;
    int32_t ret = manager.GetInstallModelConfig("testModel", modelConfig);
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelConfigManagerBackupCurrentConfig001
 * @tc.desc: Test for BackupCurrentConfig function
 * @tc.type: FUNC
 * @tc.require: Backup current config to a backup file
 */
HWTEST_F(ModelConfigManagerTest, BackupCurrentConfig001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    int32_t ret = manager.BackupCurrentConfig();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ret = manager.BackupCurrentConfig();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelConfigManagerConvertModelConfigsToJson001
 * @tc.desc: Test for ConvertModelConfigsToJson function
 * @tc.type: FUNC
 * @tc.require: Convert model configs to JSON
 */
HWTEST_F(ModelConfigManagerTest, ConvertModelConfigsToJson001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    cJSON* rootJson = manager.ConvertModelConfigsToJson();
    EXPECT_NE(rootJson, nullptr);
    cJSON_Delete(rootJson);
}

/**
 * @tc.name: ModelConfigManagerWriteJsonConfigFile001
 * @tc.desc: Test for WriteJsonConfigFile function
 * @tc.type: FUNC
 * @tc.require: Write JSON config to file
 */
HWTEST_F(ModelConfigManagerTest, WriteJsonConfigFile001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    cJSON* rootJson = manager.ConvertModelConfigsToJson();
    int32_t ret = manager.WriteJsonConfigFile(rootJson);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    cJSON_Delete(rootJson);

    ret = manager.WriteJsonConfigFile(NULL);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_FAULT));
}

/**
 * @tc.name: ModelConfigManagerCleanupBackupFile001
 * @tc.desc: Test for CleanupBackupFile function
 * @tc.type: FUNC
 * @tc.require: Clean up backup config file
 */
HWTEST_F(ModelConfigManagerTest, CleanupBackupFile001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    int32_t ret = manager.CleanupBackupFile();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelConfigManagerCreateJsonStringArray001
 * @tc.desc: Test for CreateJsonStringArray function
 * @tc.type: FUNC
 * @tc.require: Create a JSON array from a string vector
 */
HWTEST_F(ModelConfigManagerTest, CreateJsonStringArray001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    std::vector<std::string> strings = {"file1", "file2"};
    cJSON* array = manager.CreateJsonStringArray(strings);
    EXPECT_NE(array, nullptr);
    cJSON_Delete(array);
}

/**
 * @tc.name: ModelConfigManagerAddModelFieldsToJson001
 * @tc.desc: Test for AddModelFieldsToJson function
 * @tc.type: FUNC
 * @tc.require: Add model fields to a JSON object
 */
HWTEST_F(ModelConfigManagerTest, AddModelFieldsToJson001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    ModelConfig model;
    cJSON* modelJson = cJSON_CreateObject();
    manager.AddModelFieldsToJson(modelJson, model);
    EXPECT_NE(modelJson, nullptr);
    cJSON_Delete(modelJson);
}

/**
 * @tc.name: ModelConfigManagerCreateModelJson001
 * @tc.desc: Test for CreateModelJson function
 * @tc.type: FUNC
 * @tc.require: Create a JSON object for a model
 */
HWTEST_F(ModelConfigManagerTest, CreateModelJson001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    ModelConfig model;
    cJSON* modelJson = manager.CreateModelJson(model);
    EXPECT_NE(modelJson, nullptr);
    cJSON_Delete(modelJson);
}

/**
 * @tc.name: ModelConfigManagerUpdateModelConfigsInternal001
 * @tc.desc: Test for UpdateModelConfigsInternal function
 * @tc.type: FUNC
 * @tc.require: Update model configs internally
 */
HWTEST_F(ModelConfigManagerTest, UpdateModelConfigsInternal001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    std::vector<ModelConfig> modelConfigs;
    manager.UpdateModelConfigsInternal(modelConfigs, true);
    EXPECT_EQ(modelConfigs.size(), 0);
}

/**
 * @tc.name: ModelConfigManagerParseModelParameters001
 * @tc.desc: Test for ParseModelParameters function
 * @tc.type: FUNC
 * @tc.require: Parse model parameters from JSON
 */
HWTEST_F(ModelConfigManagerTest, ParseModelParameters001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    cJSON* paramJson = cJSON_Parse("{ \"key1\": \"value1\", \"key2\": 123 }");
    ModelParamMap params;
    int32_t ret = manager.ParseModelParameters(paramJson, params);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    cJSON_Delete(paramJson);
}

/**
 * @tc.name: ModelConfigManagerConvertCJSONValueToString001
 * @tc.desc: Test for ConvertCJSONValueToString function
 * @tc.type: FUNC
 * @tc.require: Convert cJSON value to string
 */
HWTEST_F(ModelConfigManagerTest, ConvertCJSONValueToString001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    cJSON* value = cJSON_CreateString("test");
    std::string result = manager.ConvertCJSONValueToString(value);
    EXPECT_EQ(result, "test");
    cJSON_Delete(value);
}

HWTEST_F(ModelConfigManagerTest, AddModelFieldsToJson_WithUpdateType_001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    ModelConfig model;
    model.modelName = "test_model";
    model.otaPath = "/data/ota";
    model.romPath = "/system/usr/dcas";
    model.modelVersionCode = "1110000001";
    model.modelEnable = true;
    model.serviceName = "mms_service";
    model.cloudVersion = "1.0";
    model.romInstall = false;
    model.modelFiles = {"file1.bin"};
    model.usingServices = {"svc1"};
    model.updateType = UpdateType::CLOUD_ROM;
    model.modelType = AdapterFrameworkType::FRAMEWORK_UNKNOWN;
 
    cJSON* modelJson = cJSON_CreateObject();
    ASSERT_NE(modelJson, nullptr);
    int32_t ret = manager.AddModelFieldsToJson(modelJson, model);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
 
    cJSON* updateTypeItem = cJSON_GetObjectItemCaseSensitive(modelJson, "updateType");
    ASSERT_NE(updateTypeItem, nullptr);
    ASSERT_TRUE(cJSON_IsString(updateTypeItem));
    EXPECT_STREQ(updateTypeItem->valuestring, "CLOUD_ROM");
    cJSON_Delete(modelJson);
}
 
HWTEST_F(ModelConfigManagerTest, AddModelFieldsToJson_WithUpdateTypePlugin_001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    ModelConfig model;
    model.modelName = "test_model_plugin";
    model.otaPath = "/data/ota";
    model.romPath = "/system/usr/dcas";
    model.modelVersionCode = "1110000002";
    model.modelEnable = true;
    model.serviceName = "mms_service";
    model.cloudVersion = "1.0";
    model.romInstall = false;
    model.modelFiles = {"file1.bin"};
    model.usingServices = {"svc1"};
    model.updateType = UpdateType::PLUGIN;
    model.modelType = AdapterFrameworkType::FRAMEWORK_UNKNOWN;
 
    cJSON* modelJson = cJSON_CreateObject();
    ASSERT_NE(modelJson, nullptr);
    int32_t ret = manager.AddModelFieldsToJson(modelJson, model);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
 
    cJSON* updateTypeItem = cJSON_GetObjectItemCaseSensitive(modelJson, "updateType");
    ASSERT_NE(updateTypeItem, nullptr);
    ASSERT_TRUE(cJSON_IsString(updateTypeItem));
    EXPECT_STREQ(updateTypeItem->valuestring, "PLUGIN");
    cJSON_Delete(modelJson);
}
 
HWTEST_F(ModelConfigManagerTest, CreateModelJson_WithCloudRomUpdateType_001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    ModelConfig model;
    model.modelName = "cloud_rom_model";
    model.otaPath = "/data/ota";
    model.romPath = "/system/usr/dcas";
    model.modelVersionCode = "1110000003";
    model.modelEnable = true;
    model.serviceName = "mms_service";
    model.cloudVersion = "2.0";
    model.romInstall = false;
    model.modelFiles = {"file1.bin", "file2.bin"};
    model.usingServices = {"svc1"};
    model.updateType = UpdateType::CLOUD_ROM;
    model.modelType = AdapterFrameworkType::FRAMEWORK_UNKNOWN;
 
    cJSON* modelJson = manager.CreateModelJson(model);
    ASSERT_NE(modelJson, nullptr);
 
    cJSON* updateTypeItem = cJSON_GetObjectItemCaseSensitive(modelJson, "updateType");
    ASSERT_NE(updateTypeItem, nullptr);
    EXPECT_STREQ(updateTypeItem->valuestring, "CLOUD_ROM");
    cJSON_Delete(modelJson);
}
 
HWTEST_F(ModelConfigManagerTest, ParseSingleModel_UpdateTypeCloudRom_001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    const char* jsonStr = R"({
        "modelName": "hotamodel",
        "otaPath": "/data/ota",
        "romPath": "/system/usr/dcas",
        "modelFiles": ["file1.bin"],
        "modelVersionCode": "1110000001",
        "modelEnable": true,
        "serviceName": "mms_service",
        "usingServices": ["svc1"],
        "cloudVersion": "1.0",
        "romInstall": false,
        "modelType": "UNKNOWN",
        "updateType": "CLOUD_ROM"
    })";
    cJSON* modelItemJson = cJSON_Parse(jsonStr);
    ASSERT_NE(modelItemJson, nullptr);
 
    ModelConfig modelConfig;
    int32_t ret = manager.ParseSingleModel(modelItemJson, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.updateType, UpdateType::CLOUD_ROM);
    cJSON_Delete(modelItemJson);
}
 
HWTEST_F(ModelConfigManagerTest, ParseSingleModel_UpdateTypePlugin_001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    const char* jsonStr = R"({
        "modelName": "pluginmodel",
        "otaPath": "/data/ota",
        "romPath": "/system/usr/dcas",
        "modelFiles": ["file1.bin"],
        "modelVersionCode": "1110000002",
        "modelEnable": true,
        "serviceName": "mms_service",
        "usingServices": ["svc1"],
        "cloudVersion": "1.0",
        "romInstall": false,
        "modelType": "UNKNOWN",
        "updateType": "PLUGIN"
    })";
    cJSON* modelItemJson = cJSON_Parse(jsonStr);
    ASSERT_NE(modelItemJson, nullptr);
 
    ModelConfig modelConfig;
    int32_t ret = manager.ParseSingleModel(modelItemJson, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.updateType, UpdateType::PLUGIN);
    cJSON_Delete(modelItemJson);
}
 
HWTEST_F(ModelConfigManagerTest, ParseSingleModel_UpdateTypeMissing_DefaultPlugin_001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    const char* jsonStr = R"({
        "modelName": "defaultmodel",
        "otaPath": "/data/ota",
        "romPath": "/system/usr/dcas",
        "modelFiles": ["file1.bin"],
        "modelVersionCode": "1110000003",
        "modelEnable": true,
        "serviceName": "mms_service",
        "usingServices": ["svc1"],
        "cloudVersion": "1.0",
        "romInstall": false,
        "modelType": "UNKNOWN"
    })";
    cJSON* modelItemJson = cJSON_Parse(jsonStr);
    ASSERT_NE(modelItemJson, nullptr);
 
    ModelConfig modelConfig;
    int32_t ret = manager.ParseSingleModel(modelItemJson, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.updateType, UpdateType::PLUGIN);
    cJSON_Delete(modelItemJson);
}
 
HWTEST_F(ModelConfigManagerTest, ParseSingleModel_UpdateTypeInvalid_DefaultPlugin_001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    const char* jsonStr = R"({
        "modelName": "invalidupdatetypemodel",
        "otaPath": "/data/ota",
        "romPath": "/system/usr/dcas",
        "modelFiles": ["file1.bin"],
        "modelVersionCode": "1110000004",
        "modelEnable": true,
        "serviceName": "mms_service",
        "usingServices": ["svc1"],
        "cloudVersion": "1.0",
        "romInstall": false,
        "modelType": "UNKNOWN",
        "updateType": "INVALID_TYPE"
    })";
    cJSON* modelItemJson = cJSON_Parse(jsonStr);
    ASSERT_NE(modelItemJson, nullptr);
 
    ModelConfig modelConfig;
    int32_t ret = manager.ParseSingleModel(modelItemJson, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.updateType, UpdateType::PLUGIN);
    cJSON_Delete(modelItemJson);
}
 
HWTEST_F(ModelConfigManagerTest, ParseSingleModel_UpdateTypeNonString_DefaultPlugin_001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    const char* jsonStr = R"({
        "modelName": "nonstringupdatemodel",
        "otaPath": "/data/ota",
        "romPath": "/system/usr/dcas",
        "modelFiles": ["file1.bin"],
        "modelVersionCode": "1110000005",
        "modelEnable": true,
        "serviceName": "mms_service",
        "usingServices": ["svc1"],
        "cloudVersion": "1.0",
        "romInstall": false,
        "modelType": "UNKNOWN",
        "updateType": 123
    })";
    cJSON* modelItemJson = cJSON_Parse(jsonStr);
    ASSERT_NE(modelItemJson, nullptr);
 
    ModelConfig modelConfig;
    int32_t ret = manager.ParseSingleModel(modelItemJson, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.updateType, UpdateType::PLUGIN);
    cJSON_Delete(modelItemJson);
}
 
HWTEST_F(ModelConfigManagerTest, FlushModelConfig_WithUpdateType_001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    ModelConfig model;
    model.modelName = "flush_cloud_rom";
    model.otaPath = "/data/ota";
    model.romPath = "/system/usr/dcas";
    model.modelVersionCode = "1110000010";
    model.modelEnable = true;
    model.serviceName = "mms_service";
    model.cloudVersion = "1.0";
    model.romInstall = false;
    model.modelFiles = {"file1.bin"};
    model.usingServices = {"svc1"};
    model.updateType = UpdateType::CLOUD_ROM;
    model.modelType = AdapterFrameworkType::FRAMEWORK_UNKNOWN;
 
    std::vector<ModelConfig> modelConfigs = {model};
    int32_t ret = manager.FlushModelConfig(modelConfigs, true);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
 
    std::string configPath = std::string(MMS_SERVICE_BOX_PATH) + OTA_MODEL_LIST;
    std::ifstream fileStream(configPath);
    if (fileStream.is_open()) {
        std::stringstream buffer;
        buffer << fileStream.rdbuf();
        std::string fileContent = buffer.str();
        EXPECT_NE(fileContent.find("CLOUD_ROM"), std::string::npos);
    }
}

}  // namespace ModelManagerService
}  // namespace OHOS
