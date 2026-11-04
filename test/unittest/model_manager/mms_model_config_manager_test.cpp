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
#ifdef MMS_USE_CLOUD_CONFIG
#include "cloud_config_manager.h"
#endif
#include "file_utils.h"
#include "mms_error_code.h"
#include "preference_manager.h"
#include "cJSON.h"
#include <fstream>
#include <sstream>
#include <vector>
#include <map>
#include <string>
#include <thread>
#include <future>

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {

class ModelConfigManagerCommonTest : public ::testing::Test {
protected:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}
    void SetUp() override
    {
        PreferenceManager::GetInstance().InitPreference();
    }
    void TearDown() override {}
};

HWTEST_F(ModelConfigManagerCommonTest, GetInstance001, TestSize.Level1)
{
    ModelConfigManager& instance1 = ModelConfigManager::GetInstance();
    ModelConfigManager& instance2 = ModelConfigManager::GetInstance();
    EXPECT_EQ(&instance1, &instance2);
}

HWTEST_F(ModelConfigManagerCommonTest, GetInstanceConcurrent001, TestSize.Level1)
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

HWTEST_F(ModelConfigManagerCommonTest, GetModelConfigUnknown001, TestSize.Level1)
{
    ModelConfig modelConfig;
    int32_t ret = ModelConfigManager::GetInstance().GetModelConfig("testModel", modelConfig);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelConfigManagerCommonTest, IsModelSupportedUnknown001, TestSize.Level1)
{
    ModelConfig config;
    bool result = ModelConfigManager::GetInstance().IsModelSupported("testModel", config);
    EXPECT_FALSE(result);
}

HWTEST_F(ModelConfigManagerCommonTest, GetInstallModelConfigUnknown001, TestSize.Level1)
{
    ModelConfig modelConfig;
    int32_t ret = ModelConfigManager::GetInstance().GetInstallModelConfig("testModel", modelConfig);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelConfigManagerCommonTest, GetAllModelConfig001, TestSize.Level1)
{
    std::vector<ModelConfig> modelConfigs;
    ASSERT_NO_FATAL_FAILURE(ModelConfigManager::GetInstance().GetAllModelConfig(modelConfigs));
}

#ifdef MMS_USE_CLOUD_CONFIG
// ---------------------------------------------------------------------------
// HTTPS cloud configuration tests
// ---------------------------------------------------------------------------
class CloudModelConfigManagerTest : public ModelConfigManagerCommonTest {
protected:
    void SetUp() override
    {
        PreferenceManager::GetInstance().InitPreference();
    }
};

HWTEST_F(CloudModelConfigManagerTest, ParseModelVersionValid001, TestSize.Level1)
{
    ModelVersion v = ParseModelVersion("v1_2");
    EXPECT_TRUE(v.valid);
    EXPECT_EQ(v.major, 1);
    EXPECT_EQ(v.minor, 2);
}

HWTEST_F(CloudModelConfigManagerTest, ParseModelVersionInvalid001, TestSize.Level1)
{
    EXPECT_FALSE(ParseModelVersion("").valid);
    EXPECT_FALSE(ParseModelVersion("1_2").valid);
    EXPECT_FALSE(ParseModelVersion("v1").valid);
    EXPECT_FALSE(ParseModelVersion("v1_").valid);
    EXPECT_FALSE(ParseModelVersion("v_a").valid);
    EXPECT_FALSE(ParseModelVersion("v10_2x").valid);
}

HWTEST_F(CloudModelConfigManagerTest, FormatModelVersion001, TestSize.Level1)
{
    EXPECT_EQ(FormatModelVersion(0, 0), "v0_0");
    EXPECT_EQ(FormatModelVersion(3, 11), "v3_11");
}

HWTEST_F(CloudModelConfigManagerTest, GetLatestVersion001, TestSize.Level1)
{
    std::vector<std::string> versions = {"v1_0", "v1_3", "v2_1", "v2_0"};
    ModelVersion latest = GetLatestVersion(versions);
    EXPECT_TRUE(latest.valid);
    EXPECT_EQ(latest.major, 2);
    EXPECT_EQ(latest.minor, 1);
}

HWTEST_F(CloudModelConfigManagerTest, GetLatestVersionForMajor001, TestSize.Level1)
{
    std::vector<std::string> versions = {"v1_0", "v1_5", "v2_1"};
    ModelVersion v = GetLatestVersionForMajor(versions, 1);
    EXPECT_TRUE(v.valid);
    EXPECT_EQ(v.major, 1);
    EXPECT_EQ(v.minor, 5);
    EXPECT_FALSE(GetLatestVersionForMajor(versions, 9).valid);
}

HWTEST_F(CloudModelConfigManagerTest, IsSameMajorUpdate001, TestSize.Level1)
{
    std::vector<std::string> versions = {"v1_0", "v1_5", "v2_1"};
    EXPECT_TRUE(IsSameMajorUpdate(ParseModelVersion("v1_2"), versions));
    EXPECT_FALSE(IsSameMajorUpdate(ParseModelVersion("v1_5"), versions));
    // A newer major alone is not an automatic same-major update.
    EXPECT_FALSE(IsSameMajorUpdate(ParseModelVersion("v2_1"), versions));
    EXPECT_FALSE(IsSameMajorUpdate(ParseModelVersion("v0_0"), versions));
}

HWTEST_F(CloudModelConfigManagerTest, MergeSupportList001, TestSize.Level1)
{
    const std::string body = R"({"modellist":[
        {"modelName": "cloud_model_a", "enable": true, "supportVersions": ["v1_0", "v1_1"], "updateType": "HTTPS"},
        {"modelName": "cloud_model_b", "enable": false, "supportVersions": ["v2_0"], "updateType": "HTTPS"}
    ]})";
    std::vector<std::string> newModels;
    int32_t ret = CloudConfigManager::GetInstance().MergeSupportList(body, newModels);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ModelConfig configA;
    ASSERT_EQ(ModelConfigManager::GetInstance().GetModelConfig("cloud_model_a", configA),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(configA.supportVersions.size(), 2u);
    EXPECT_TRUE(configA.modelEnable);
    EXPECT_EQ(configA.updateType, UpdateType::HTTPS);
}

HWTEST_F(CloudModelConfigManagerTest, MergeSupportListInvalid001, TestSize.Level1)
{
    std::vector<std::string> newModels;
    EXPECT_NE(CloudConfigManager::GetInstance().MergeSupportList("not json", newModels),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_NE(CloudConfigManager::GetInstance().MergeSupportList(R"({"foo":1})", newModels),
        static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(CloudModelConfigManagerTest, MergePreservesInstallVersion001, TestSize.Level1)
{
    const std::string first = R"({"modellist":[
        {"modelName": "keep_ver_model", "enable": true, "supportVersions": ["v1_0"], "updateType": "HTTPS"}
    ]})";
    std::vector<std::string> newModels;
    ASSERT_EQ(CloudConfigManager::GetInstance().MergeSupportList(first, newModels),
        static_cast<int32_t>(MMSError::E_OK));

    // Simulate an installed baseline through the flush/add path.
    ModelConfig installed;
    ASSERT_EQ(ModelConfigManager::GetInstance().GetModelConfig("keep_ver_model", installed),
        static_cast<int32_t>(MMSError::E_OK));
    installed.modelVersionCode = "v1_0";
    EXPECT_EQ(ModelConfigManager::GetInstance().FlushModelConfig({installed}, true),
        static_cast<int32_t>(MMSError::E_OK));

    // Re-merge with newer supportVersions; installed baseline must survive.
    const std::string second = R"({"modellist":[
        {"modelName": "keep_ver_model", "enable": true, "supportVersions": ["v1_0", "v1_2"], "updateType": "HTTPS"}
    ]})";
    ASSERT_EQ(CloudConfigManager::GetInstance().MergeSupportList(second, newModels),
        static_cast<int32_t>(MMSError::E_OK));
    ModelConfig after;
    ASSERT_EQ(ModelConfigManager::GetInstance().GetModelConfig("keep_ver_model", after),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(after.modelVersionCode, "v1_0");
    EXPECT_EQ(after.supportVersions.size(), 2u);
}

HWTEST_F(CloudModelConfigManagerTest, FlushModelConfigEmpty001, TestSize.Level1)
{
    std::vector<ModelConfig> modelConfigs;
    EXPECT_EQ(ModelConfigManager::GetInstance().FlushModelConfig(modelConfigs, true),
        static_cast<int32_t>(MMSError::E_OK));
}

#else
// ---------------------------------------------------------------------------
// ROM/OTA local configuration tests
// ---------------------------------------------------------------------------
constexpr const char* MMS_MODEL_LIST_PATH = "/system/etc/dcas/dcas_model_list.json";
constexpr const char* OTA_MODEL_LIST = "model_ota_config.json";
constexpr const char* OTA_MODEL_LIST_BACKUP = "model_ota_config_backup.json";
constexpr const char* LOCAL_BOX_PATH = "/data/service/el1/public/dcas_service/";
constexpr const char* MODEL_CONFIG_PREFERENCE = "dcas_model_config_list";
constexpr const char* MODEL_CONFIG_PREFERENCE_BACKUP = "dcas_model_config_list_backup";

class ModelConfigManagerTest : public ModelConfigManagerCommonTest {
protected:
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
};

HWTEST_F(ModelConfigManagerTest, InitModelConfig001, TestSize.Level1)
{
    int32_t ret = ModelConfigManager::GetInstance().InitModelConfig();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelConfigManagerTest, HandleOtaConfigFile001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    FileUtils::DeleteFile(std::string(LOCAL_BOX_PATH) + OTA_MODEL_LIST);
    FileUtils::DeleteFile(std::string(LOCAL_BOX_PATH) + OTA_MODEL_LIST_BACKUP);
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE_BACKUP,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    int32_t ret = manager.HandleOtaConfigFile();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    std::string targetPath = std::string(LOCAL_BOX_PATH) + OTA_MODEL_LIST;
    ASSERT_TRUE(FileUtils::IsExistPath(targetPath));
}

HWTEST_F(ModelConfigManagerTest, BackupAndRestore001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    int32_t ret = manager.BackupCurrentConfig();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    std::string backupPath = std::string(LOCAL_BOX_PATH) + OTA_MODEL_LIST_BACKUP;
    ASSERT_TRUE(FileUtils::IsExistPath(backupPath));
    bool result = FileUtils::DeleteFile(std::string(LOCAL_BOX_PATH) + OTA_MODEL_LIST);
    EXPECT_TRUE(result);
    ret = manager.HandleOtaConfigFile();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelConfigManagerTest, CheckConfigFileStatus001, TestSize.Level1)
{
    std::string path = std::string(LOCAL_BOX_PATH) + OTA_MODEL_LIST;
    bool status = ModelConfigManager::GetInstance().CheckConfigFileStatus(path, MODEL_CONFIG_PREFERENCE);
    EXPECT_TRUE(status);
}

HWTEST_F(ModelConfigManagerTest, CreateOtaJsonConfig001, TestSize.Level1)
{
    bool result = ModelConfigManager::GetInstance().CreateOtaJsonConfig();
    EXPECT_TRUE(result);
}

HWTEST_F(ModelConfigManagerTest, ParseModelListJsonFile001, TestSize.Level1)
{
    std::string testPath = std::string(LOCAL_BOX_PATH) + "test_parse_list.json";
    std::string jsonContent = R"({"modellist":[{"modelName":"m1","modelVersionCode":"1110000001"}]})";
    std::ofstream ofs(testPath);
    ofs << jsonContent;
    ofs.close();
    std::map<std::string, ModelConfig> configs;
    int32_t ret = ModelConfigManager::GetInstance().ParseModelListJsonFile(testPath, configs);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    FileUtils::DeleteFile(testPath);
}

HWTEST_F(ModelConfigManagerTest, ReadAndParseJsonFile001, TestSize.Level1)
{
    std::string testPath = std::string(LOCAL_BOX_PATH) + "test_read_parse.json";
    std::string jsonContent = R"({"modellist":[]})";
    std::ofstream ofs(testPath);
    ofs << jsonContent;
    ofs.close();
    cJSON* rootJson = nullptr;
    int32_t ret = ModelConfigManager::GetInstance().ReadAndParseJsonFile(testPath, rootJson);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ASSERT_NE(rootJson, nullptr);
    cJSON_Delete(rootJson);
    FileUtils::DeleteFile(testPath);
}

HWTEST_F(ModelConfigManagerTest, ParseModelList001, TestSize.Level1)
{
    std::map<std::string, ModelConfig> configs;
    cJSON* rootJson = cJSON_Parse(R"({"modellist":[{"modelName":"m1","modelVersionCode":"1110000001"}]})");
    ASSERT_NE(rootJson, nullptr);
    int32_t ret = ModelConfigManager::GetInstance().ParseModelList(rootJson, configs);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    cJSON_Delete(rootJson);
}

HWTEST_F(ModelConfigManagerTest, ParseSingleModel001, TestSize.Level1)
{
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
    int32_t ret = ModelConfigManager::GetInstance().ParseSingleModel(modelItemJson, model);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(model.modelName, "single_test_model");
    cJSON_Delete(modelItemJson);
}

HWTEST_F(ModelConfigManagerTest, ParseStringArray001, TestSize.Level1)
{
    cJSON* array = cJSON_Parse("[\"file1\", \"file2\"]");
    std::vector<std::string> result;
    ModelConfigManager::GetInstance().ParseStringArray(array, result);
    EXPECT_EQ(result.size(), 2u);
    cJSON_Delete(array);
}

HWTEST_F(ModelConfigManagerTest, FlushModelConfig001, TestSize.Level1)
{
    std::vector<ModelConfig> modelConfigs;
    int32_t ret = ModelConfigManager::GetInstance().FlushModelConfig(modelConfigs, true);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelConfigManagerTest, BackupCurrentConfig001, TestSize.Level1)
{
    int32_t ret = ModelConfigManager::GetInstance().BackupCurrentConfig();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelConfigManagerTest, ConvertModelConfigsToJson001, TestSize.Level1)
{
    cJSON* rootJson = ModelConfigManager::GetInstance().ConvertModelConfigsToJson();
    EXPECT_NE(rootJson, nullptr);
    cJSON_Delete(rootJson);
}

HWTEST_F(ModelConfigManagerTest, WriteJsonConfigFile001, TestSize.Level1)
{
    cJSON* rootJson = ModelConfigManager::GetInstance().ConvertModelConfigsToJson();
    int32_t ret = ModelConfigManager::GetInstance().WriteJsonConfigFile(rootJson);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    cJSON_Delete(rootJson);
}

HWTEST_F(ModelConfigManagerTest, CleanupBackupFile001, TestSize.Level1)
{
    int32_t ret = ModelConfigManager::GetInstance().CleanupBackupFile();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelConfigManagerTest, CreateJsonStringArray001, TestSize.Level1)
{
    std::vector<std::string> strings = {"file1", "file2"};
    cJSON* array = ModelConfigManager::GetInstance().CreateJsonStringArray(strings);
    EXPECT_NE(array, nullptr);
    cJSON_Delete(array);
}

HWTEST_F(ModelConfigManagerTest, AddModelFieldsToJson001, TestSize.Level1)
{
    ModelConfig model;
    cJSON* modelJson = cJSON_CreateObject();
    ModelConfigManager::GetInstance().AddModelFieldsToJson(modelJson, model);
    EXPECT_NE(modelJson, nullptr);
    cJSON_Delete(modelJson);
}

HWTEST_F(ModelConfigManagerTest, CreateModelJson001, TestSize.Level1)
{
    ModelConfig model;
    cJSON* modelJson = ModelConfigManager::GetInstance().CreateModelJson(model);
    EXPECT_NE(modelJson, nullptr);
    cJSON_Delete(modelJson);
}

HWTEST_F(ModelConfigManagerTest, UpdateModelConfigsInternal001, TestSize.Level1)
{
    std::vector<ModelConfig> modelConfigs;
    ModelConfigManager::GetInstance().UpdateModelConfigsInternal(modelConfigs, true);
    EXPECT_EQ(modelConfigs.size(), 0u);
}

HWTEST_F(ModelConfigManagerTest, ParseModelParameters001, TestSize.Level1)
{
    cJSON* paramJson = cJSON_Parse("{ \"key1\": \"value1\", \"key2\": 123 }");
    ModelParamMap params;
    int32_t ret = ModelConfigManager::GetInstance().ParseModelParameters(paramJson, params);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    cJSON_Delete(paramJson);
}

HWTEST_F(ModelConfigManagerTest, ConvertCJSONValueToString001, TestSize.Level1)
{
    cJSON* value = cJSON_CreateString("test");
    std::string result = ModelConfigManager::GetInstance().ConvertCJSONValueToString(value);
    EXPECT_EQ(result, "test");
    cJSON_Delete(value);
}

HWTEST_F(ModelConfigManagerTest, ParseSingleModelUpdateTypeCloudRom001, TestSize.Level1)
{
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
    cJSON* item = cJSON_Parse(jsonStr);
    ASSERT_NE(item, nullptr);
    ModelConfig modelConfig;
    int32_t ret = ModelConfigManager::GetInstance().ParseSingleModel(item, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.updateType, UpdateType::CLOUD_ROM);
    cJSON_Delete(item);
}

HWTEST_F(ModelConfigManagerTest, ParseSingleModelUpdateTypePlugin001, TestSize.Level1)
{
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
    cJSON* item = cJSON_Parse(jsonStr);
    ASSERT_NE(item, nullptr);
    ModelConfig modelConfig;
    int32_t ret = ModelConfigManager::GetInstance().ParseSingleModel(item, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.updateType, UpdateType::PLUGIN);
    cJSON_Delete(item);
}

HWTEST_F(ModelConfigManagerTest, ParseSingleModelUpdateTypeDefault001, TestSize.Level1)
{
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
    cJSON* item = cJSON_Parse(jsonStr);
    ASSERT_NE(item, nullptr);
    ModelConfig modelConfig;
    int32_t ret = ModelConfigManager::GetInstance().ParseSingleModel(item, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.updateType, UpdateType::PLUGIN);
    cJSON_Delete(item);
}
#endif

}  // namespace ModelManagerService
}  // namespace OHOS
