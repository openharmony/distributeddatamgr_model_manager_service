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
#include <cstdio>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "cJSON.h"
#include "common.h"
#include "file_utils.h"
#include "local_model_config_manager.h"
#include "mms_error_code.h"
#include "preference_manager.h"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {

namespace {
constexpr const char *OTA_MODEL_LIST = "model_ota_config.json";
constexpr const char *OTA_MODEL_LIST_BACKUP = "model_ota_config_backup.json";
const std::string LOCAL_BOX_PATH = MMS_SERVICE_BOX_PATH;
constexpr const char *MODEL_CONFIG_PREFERENCE = "dcas_model_config_list";
constexpr const char *MODEL_CONFIG_PREFERENCE_BACKUP = "dcas_model_config_list_backup";
}  // namespace

class LocalModelConfigManagerTest : public ::testing::Test {
protected:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}
    void SetUp() override
    {
        PreferenceManager::GetInstance().InitPreference();
        LocalModelConfigManager::GetInstance().InitModelConfig();
        ModelConfig config;
        config.modelName = "msdp_bert";
        config.otaPath = "/data/service/el1/public/mms_service/models/msdp_bert/";
        config.romPath = "/data/local/tmp/";
        config.modelVersionCode = "1000260616";
        config.modelFiles = {"/data/local/tmp/test.om"};
        config.modelEnable = true;
        config.romInstall = true;
        LocalModelConfigManager::GetInstance().romModelConfigs_.emplace("msdp_bert", config);
    }
    void TearDown() override {}
};

HWTEST_F(LocalModelConfigManagerTest, InitModelConfig001, TestSize.Level1)
{
    int32_t ret = LocalModelConfigManager::GetInstance().InitModelConfig();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(LocalModelConfigManagerTest, HandleOtaConfigFile001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    FileUtils::DeleteFile(LOCAL_BOX_PATH + OTA_MODEL_LIST);
    FileUtils::DeleteFile(LOCAL_BOX_PATH + OTA_MODEL_LIST_BACKUP);
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE_BACKUP,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    int32_t ret = manager.HandleOtaConfigFile();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    std::string targetPath = LOCAL_BOX_PATH + OTA_MODEL_LIST;
    ASSERT_TRUE(FileUtils::IsExistPath(targetPath));
}

HWTEST_F(LocalModelConfigManagerTest, BackupAndRestore001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    int32_t ret = manager.BackupCurrentConfig();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    std::string backupPath = LOCAL_BOX_PATH + OTA_MODEL_LIST_BACKUP;
    ASSERT_TRUE(FileUtils::IsExistPath(backupPath));
    bool result = FileUtils::DeleteFile(LOCAL_BOX_PATH + OTA_MODEL_LIST);
    EXPECT_TRUE(result);
    ret = manager.HandleOtaConfigFile();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(LocalModelConfigManagerTest, CheckConfigFileStatus001, TestSize.Level1)
{
    std::string path = LOCAL_BOX_PATH + OTA_MODEL_LIST;
    bool status = LocalModelConfigManager::GetInstance().CheckConfigFileStatus(path, MODEL_CONFIG_PREFERENCE);
    EXPECT_TRUE(status);
}

HWTEST_F(LocalModelConfigManagerTest, CreateOtaJsonConfig001, TestSize.Level1)
{
    bool result = LocalModelConfigManager::GetInstance().CreateOtaJsonConfig();
    EXPECT_TRUE(result);
}

HWTEST_F(LocalModelConfigManagerTest, ParseModelListJsonFile001, TestSize.Level1)
{
    std::string testPath = LOCAL_BOX_PATH + "test_parse_list.json";
    std::string jsonContent = R"({"modellist":[{"modelName":"m1","modelVersionCode":"1110000001"}]})";
    std::ofstream ofs(testPath);
    ofs << jsonContent;
    ofs.close();
    std::map<std::string, ModelConfig> configs;
    int32_t ret = LocalModelConfigManager::GetInstance().ParseModelListJsonFile(testPath, configs);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    FileUtils::DeleteFile(testPath);
}

HWTEST_F(LocalModelConfigManagerTest, ReadAndParseJsonFile001, TestSize.Level1)
{
    std::string testPath = LOCAL_BOX_PATH + "test_read_parse.json";
    std::string jsonContent = R"({"modellist":[]})";
    std::ofstream ofs(testPath);
    ofs << jsonContent;
    ofs.close();
    cJSON *rootJson = nullptr;
    int32_t ret = LocalModelConfigManager::GetInstance().ReadAndParseJsonFile(testPath, rootJson);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ASSERT_NE(rootJson, nullptr);
    cJSON_Delete(rootJson);
    FileUtils::DeleteFile(testPath);
}

HWTEST_F(LocalModelConfigManagerTest, ParseModelList001, TestSize.Level1)
{
    std::map<std::string, ModelConfig> configs;
    cJSON *rootJson = cJSON_Parse(R"({"modellist":[{"modelName":"m1","modelVersionCode":"1110000001"}]})");
    ASSERT_NE(rootJson, nullptr);
    int32_t ret = LocalModelConfigManager::GetInstance().ParseModelList(rootJson, configs);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    cJSON_Delete(rootJson);
}

HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel001, TestSize.Level1)
{
    const char *jsonStr = R"({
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
    cJSON *modelItemJson = cJSON_Parse(jsonStr);
    ASSERT_NE(modelItemJson, nullptr);
    ModelConfig model;
    int32_t ret = LocalModelConfigManager::GetInstance().ParseSingleModel(modelItemJson, model);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(model.modelName, "single_test_model");
    cJSON_Delete(modelItemJson);
}

HWTEST_F(LocalModelConfigManagerTest, ParseStringArray001, TestSize.Level1)
{
    cJSON *array = cJSON_Parse("[\"file1\", \"file2\"]");
    std::vector<std::string> result;
    LocalModelConfigManager::GetInstance().ParseStringArray(array, result);
    EXPECT_EQ(result.size(), 2u);
    cJSON_Delete(array);
}

HWTEST_F(LocalModelConfigManagerTest, FlushModelConfig001, TestSize.Level1)
{
    std::vector<ModelConfig> modelConfigs;
    int32_t ret = LocalModelConfigManager::GetInstance().FlushModelConfig(modelConfigs, true);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(LocalModelConfigManagerTest, BackupCurrentConfig001, TestSize.Level1)
{
    int32_t ret = LocalModelConfigManager::GetInstance().BackupCurrentConfig();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(LocalModelConfigManagerTest, ConvertModelConfigsToJson001, TestSize.Level1)
{
    cJSON *rootJson = LocalModelConfigManager::GetInstance().ConvertModelConfigsToJson();
    EXPECT_NE(rootJson, nullptr);
    cJSON_Delete(rootJson);
}

HWTEST_F(LocalModelConfigManagerTest, WriteJsonConfigFile001, TestSize.Level1)
{
    cJSON *rootJson = LocalModelConfigManager::GetInstance().ConvertModelConfigsToJson();
    int32_t ret = LocalModelConfigManager::GetInstance().WriteJsonConfigFile(rootJson);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    cJSON_Delete(rootJson);
}

HWTEST_F(LocalModelConfigManagerTest, CleanupBackupFile001, TestSize.Level1)
{
    int32_t ret = LocalModelConfigManager::GetInstance().CleanupBackupFile();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(LocalModelConfigManagerTest, CreateJsonStringArray001, TestSize.Level1)
{
    std::vector<std::string> strings = {"file1", "file2"};
    cJSON *array = LocalModelConfigManager::GetInstance().CreateJsonStringArray(strings);
    EXPECT_NE(array, nullptr);
    cJSON_Delete(array);
}

HWTEST_F(LocalModelConfigManagerTest, AddModelFieldsToJson001, TestSize.Level1)
{
    ModelConfig model;
    cJSON *modelJson = cJSON_CreateObject();
    LocalModelConfigManager::GetInstance().AddModelFieldsToJson(modelJson, model);
    EXPECT_NE(modelJson, nullptr);
    cJSON_Delete(modelJson);
}

HWTEST_F(LocalModelConfigManagerTest, CreateModelJson001, TestSize.Level1)
{
    ModelConfig model;
    cJSON *modelJson = LocalModelConfigManager::GetInstance().CreateModelJson(model);
    EXPECT_NE(modelJson, nullptr);
    cJSON_Delete(modelJson);
}

HWTEST_F(LocalModelConfigManagerTest, UpdateModelConfigsInternal001, TestSize.Level1)
{
    std::vector<ModelConfig> modelConfigs;
    LocalModelConfigManager::GetInstance().UpdateModelConfigsInternal(modelConfigs, true);
    EXPECT_EQ(modelConfigs.size(), 0u);
}

HWTEST_F(LocalModelConfigManagerTest, ParseModelParameters001, TestSize.Level1)
{
    cJSON *paramJson = cJSON_Parse("{ \"key1\": \"value1\", \"key2\": 123 }");
    ModelParamMap params;
    int32_t ret = LocalModelConfigManager::GetInstance().ParseModelParameters(paramJson, params);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    cJSON_Delete(paramJson);
}

HWTEST_F(LocalModelConfigManagerTest, ConvertCJSONValueToString001, TestSize.Level1)
{
    cJSON *value = cJSON_CreateString("test");
    std::string result = LocalModelConfigManager::GetInstance().ConvertCJSONValueToString(value);
    EXPECT_EQ(result, "test");
    cJSON_Delete(value);
}

HWTEST_F(LocalModelConfigManagerTest, ParseSingleModelUpdateTypeCloudRom001, TestSize.Level1)
{
    const char *jsonStr = R"({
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
    cJSON *item = cJSON_Parse(jsonStr);
    ASSERT_NE(item, nullptr);
    ModelConfig modelConfig;
    int32_t ret = LocalModelConfigManager::GetInstance().ParseSingleModel(item, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.updateType, UpdateType::CLOUD_ROM);
    cJSON_Delete(item);
}

HWTEST_F(LocalModelConfigManagerTest, ParseSingleModelUpdateTypePlugin001, TestSize.Level1)
{
    const char *jsonStr = R"({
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
    cJSON *item = cJSON_Parse(jsonStr);
    ASSERT_NE(item, nullptr);
    ModelConfig modelConfig;
    int32_t ret = LocalModelConfigManager::GetInstance().ParseSingleModel(item, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.updateType, UpdateType::PLUGIN);
    cJSON_Delete(item);
}

HWTEST_F(LocalModelConfigManagerTest, ParseSingleModelUpdateTypeDefault001, TestSize.Level1)
{
    const char *jsonStr = R"({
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
    cJSON *item = cJSON_Parse(jsonStr);
    ASSERT_NE(item, nullptr);
    ModelConfig modelConfig;
    int32_t ret = LocalModelConfigManager::GetInstance().ParseSingleModel(item, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.updateType, UpdateType::PLUGIN);
    cJSON_Delete(item);
}

}  // namespace ModelManagerService
}  // namespace OHOS
