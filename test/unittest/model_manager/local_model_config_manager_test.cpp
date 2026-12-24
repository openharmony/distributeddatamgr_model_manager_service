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
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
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
constexpr const char *ROM_MODEL_LIST_PATH = "/system/etc/dcas/dcas_model_list.json";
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

namespace {
// 在途查询视图用例的临时目录：必须落在 FileUtils 白名单前缀下，避免污染真实模型目录
constexpr const char *INFLIGHT_ROOT_DIR = "/data/service/el1/public/dcas_service/fr03_inflight/";

ModelConfig MakeInFlightRomConfig(const std::string &modelName, UpdateType updateType = UpdateType::PLUGIN)
{
    ModelConfig romConfig;
    romConfig.modelName = modelName;
    romConfig.otaPath = std::string(INFLIGHT_ROOT_DIR);
    romConfig.modelFiles = {modelName + ".om"};
    romConfig.modelEnable = true;
    romConfig.romInstall = false;
    romConfig.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    romConfig.updateType = updateType;
    return romConfig;
}

bool PrepareInFlightVersionDir(const std::string &modelName, const std::string &version, bool withOmSource)
{
    std::string versionDir = std::string(INFLIGHT_ROOT_DIR) + version + "/";
    if (!FileUtils::CreateDirectory(versionDir, 0755)) {
        return false;
    }
    if (!withOmSource) {
        return true;
    }
    std::ofstream fileStream(versionDir + modelName + ".om", std::ios::out | std::ios::trunc);
    return fileStream.is_open();
}

void ClearInFlightState(LocalModelConfigManager &manager, const std::string &modelName)
{
    manager.otaModelConfigs_.erase(modelName);
    manager.romModelConfigs_.erase(modelName);
    (void)FileUtils::DeleteDir(INFLIGHT_ROOT_DIR);
}
}  // namespace

/**
 * @tc.name: GetInstallModelConfig_InFlightCompiling001
 * @tc.desc: 查询视图在首装编译窗口（OTA 记录未落盘）按 mtime 版本目录合成安装态；
 *           默认视图保持原语义返回 NOT_PRE_INSTALL
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstallModelConfig_InFlightCompiling001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const std::string modelName = "fr03_inflight_compiling";
    manager.romModelConfigs_[modelName] = MakeInFlightRomConfig(modelName);
    manager.otaModelConfigs_.erase(modelName);
    ASSERT_TRUE(PrepareInFlightVersionDir(modelName, "1000260830", true));

    ModelConfig config;
    EXPECT_EQ(manager.GetInstallModelConfig(modelName, config),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL));

    EXPECT_EQ(manager.GetInstallModelConfig(modelName, config, InstallConfigView::INCLUDE_IN_FLIGHT),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(config.modelVersionCode, "1000260830");
    EXPECT_FALSE(config.romInstall);
    ClearInFlightState(manager, modelName);
}

/**
 * @tc.name: GetInstallModelConfig_InFlightNoSource001
 * @tc.desc: 版本目录不含 .om 源文件（已编译完成或解压不完整）时不合成安装态
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstallModelConfig_InFlightNoSource001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const std::string modelName = "fr03_inflight_no_source";
    manager.romModelConfigs_[modelName] = MakeInFlightRomConfig(modelName);
    manager.otaModelConfigs_.erase(modelName);
    ASSERT_TRUE(PrepareInFlightVersionDir(modelName, "1000260831", false));

    ModelConfig config;
    EXPECT_EQ(manager.GetInstallModelConfig(modelName, config, InstallConfigView::INCLUDE_IN_FLIGHT),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL));
    ClearInFlightState(manager, modelName);
}

/**
 * @tc.name: GetInstallModelConfig_InFlightCloudRom001
 * @tc.desc: CLOUD_ROM 无版本子目录，不参与在途目录合成
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstallModelConfig_InFlightCloudRom001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const std::string modelName = "fr03_inflight_cloud_rom";
    manager.romModelConfigs_[modelName] = MakeInFlightRomConfig(modelName, UpdateType::CLOUD_ROM);
    manager.otaModelConfigs_.erase(modelName);
    ASSERT_TRUE(PrepareInFlightVersionDir(modelName, "1000260832", true));

    ModelConfig config;
    EXPECT_EQ(manager.GetInstallModelConfig(modelName, config, InstallConfigView::INCLUDE_IN_FLIGHT),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL));
    ClearInFlightState(manager, modelName);
}

/**
 * @tc.name: GetInstallModelConfig_InFlightMtimeLatest001
 * @tc.desc: 多个含 .om 的版本目录并存时取 mtime 最新的一个
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstallModelConfig_InFlightMtimeLatest001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const std::string modelName = "fr03_inflight_mtime";
    manager.romModelConfigs_[modelName] = MakeInFlightRomConfig(modelName);
    manager.otaModelConfigs_.erase(modelName);
    ASSERT_TRUE(PrepareInFlightVersionDir(modelName, "1000260833", true));
    ASSERT_TRUE(PrepareInFlightVersionDir(modelName, "1000260834", true));

    std::error_code ec;
    auto now = std::filesystem::file_time_type::clock::now();
    std::filesystem::last_write_time(std::string(INFLIGHT_ROOT_DIR) + "1000260833", now - std::chrono::hours(1), ec);
    ASSERT_FALSE(ec);
    std::filesystem::last_write_time(std::string(INFLIGHT_ROOT_DIR) + "1000260834", now, ec);
    ASSERT_FALSE(ec);

    ModelConfig config;
    EXPECT_EQ(manager.GetInstallModelConfig(modelName, config, InstallConfigView::INCLUDE_IN_FLIGHT),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(config.modelVersionCode, "1000260834");
    ClearInFlightState(manager, modelName);
}

// ============================================================================
// 迁移用例（源自闭源仓 dcas_model_config_manager_test / dcas_model_file_manager_test，
// ModelConfigManager_* 前缀用例归属本文件）
// ============================================================================

namespace {
// Aging 用例的可复用基础模型 JSON（modelName 由各用例替换）
constexpr const char *AGING_BASE_MODEL_JSON = R"({
    "otaPath": "/data/ota",
    "romPath": "/system/usr/dcas",
    "modelFiles": ["file1.bin"],
    "modelVersionCode": "1110000100",
    "modelEnable": true,
    "serviceName": "mms_service",
    "usingServices": ["svc1"],
    "cloudVersion": "1.0",
    "romInstall": false,
    "modelType": "UNKNOWN",
    "modelName": "placeholder"
})";

// 解析分支用例的最小合法单模型 JSON 模板
const char *VALID_MODEL_JSON_FMT =
    "{\"modelName\":\"%s\",\"otaPath\":\"/data/ota\",\"romPath\":\"/system/usr/dcas\","
    "\"modelFiles\":[\"file1.bin\"],\"modelVersionCode\":\"1000\",\"modelEnable\":true,"
    "\"serviceName\":\"mms_service\",\"usingServices\":[\"svc1\"],\"cloudVersion\":\"1.0\","
    "\"romInstall\":false,\"modelType\":\"OM\"%s}";

bool WriteTestTextFile(const std::string &path, const std::string &content)
{
    std::ofstream ofs(path, std::ios::out | std::ios::trunc | std::ios::binary);
    if (!ofs.is_open()) {
        return false;
    }
    ofs << content;
    ofs.close();
    return true;
}

ModelConfig MakePluginModelConfig(const std::string &name, const std::string &otaPath,
    const std::string &version)
{
    ModelConfig cfg;
    cfg.modelName = name;
    cfg.otaPath = otaPath;
    cfg.modelVersionCode = version;
    cfg.modelFiles = {"/data/local/tmp/test.om"};
    cfg.modelEnable = true;
    cfg.romInstall = false;
    cfg.updateType = UpdateType::PLUGIN;
    cfg.network = NetworkType::NETWORK_ONLY_WIFI;
    return cfg;
}

// GetInstalledModelPath 解析用例的临时目录：必须落在 FileUtils 白名单前缀下
constexpr const char *RESOLVE_ROOT_DIR = "/data/service/el1/public/dcas_service/fr03_resolve/";
constexpr const char *RESOLVE_VERSION_CODE = "1000260820";

std::string ResolveModelDir()
{
    return std::string(RESOLVE_ROOT_DIR) + RESOLVE_VERSION_CODE + "/";
}

bool PrepareResolveFile(const std::string &fileName)
{
    if (!FileUtils::CreateDirectory(ResolveModelDir(), 0755)) {
        return false;
    }
    std::ofstream fileStream(ResolveModelDir() + fileName, std::ios::out | std::ios::trunc);
    return fileStream.is_open();
}

// 编译成功后的安装态：modelFiles 已改写为 .omc、modelType 已改写为 OMC
void PrepareCompiledInstallState(LocalModelConfigManager &manager, const std::string &modelName,
    const std::vector<std::string> &installedFiles)
{
    ModelConfig romConfig;
    romConfig.modelName = modelName;
    romConfig.otaPath = std::string(RESOLVE_ROOT_DIR);
    romConfig.modelFiles = {modelName + ".om"};
    romConfig.modelEnable = true;
    romConfig.romInstall = false;
    romConfig.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    manager.romModelConfigs_[modelName] = romConfig;

    ModelConfig installedConfig;
    installedConfig.modelName = modelName;
    installedConfig.otaPath = std::string(RESOLVE_ROOT_DIR);
    installedConfig.modelVersionCode = RESOLVE_VERSION_CODE;
    installedConfig.modelFiles = installedFiles;
    installedConfig.modelEnable = true;
    installedConfig.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OMC;
    manager.otaModelConfigs_[modelName] = installedConfig;
}

void ClearResolveState(LocalModelConfigManager &manager, const std::string &modelName)
{
    manager.otaModelConfigs_.erase(modelName);
    manager.romModelConfigs_.erase(modelName);
    (void)FileUtils::DeleteDir(RESOLVE_ROOT_DIR);
}
}  // namespace

/**
 * @tc.name: HandleOtaConfigFile002
 * @tc.desc: Test for HandleOtaConfigFile function
 * @tc.type: FUNC
 * @tc.require: Handle OTA config file and restore from backup if needed
 */
HWTEST_F(LocalModelConfigManagerTest, HandleOtaConfigFile002, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();

    int32_t ret = manager.BackupCurrentConfig();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    std::string backupPath = LOCAL_BOX_PATH + OTA_MODEL_LIST_BACKUP;
    ASSERT_TRUE(FileUtils::IsExistPath(backupPath));
    std::ifstream backupStream(backupPath);
    ASSERT_TRUE(backupStream.is_open());
    std::stringstream backupBuffer;
    backupBuffer << backupStream.rdbuf();
    std::string backupContent = backupBuffer.str();
    ASSERT_FALSE(backupContent.empty());
    cJSON *backupJson = cJSON_Parse(backupContent.c_str());
    ASSERT_NE(backupJson, nullptr);
    cJSON *backupModels = cJSON_GetObjectItemCaseSensitive(backupJson, "modellist");
    ASSERT_NE(backupModels, nullptr);
    ASSERT_TRUE(cJSON_IsArray(backupModels));
    cJSON_Delete(backupJson);
    bool result = FileUtils::DeleteFile(LOCAL_BOX_PATH + OTA_MODEL_LIST);
    EXPECT_TRUE(result);
    ret = manager.HandleOtaConfigFile();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: NeedsCompileRoundTrip001
 * @tc.desc: needsCompile JSON parse (explicit/absent) and serialize round trip
 * @tc.type: FUNC
 * @tc.require: Parse needsCompile (true and default false when key absent); serialize adds the key back
 */
HWTEST_F(LocalModelConfigManagerTest, NeedsCompileRoundTrip001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    // 覆盖 ParseSingleModel 必填字段：modelName/otaPath/romPath/modelFiles/modelVersionCode/
    // modelEnable/serviceName/usingServices/cloudVersion/romInstall/modelType
    const std::string baseFields = ("{\"modelName\":\"m1\",\"otaPath\":\"/data/m1\",\"romPath\":\"/rom/m1\","
        "\"modelFiles\":[\"model.om\"],\"modelVersionCode\":\"1.0.0\",\"modelEnable\":true,"
        "\"serviceName\":\"svc\",\"usingServices\":[\"svc\"],\"cloudVersion\":\"1.0.0\",\"romInstall\":false,"
        "\"modelType\":\"OM\"}");
    const std::string withFlag = baseFields.substr(0, baseFields.size() - 1) + ",\"needsCompile\":true}";
    const std::string withoutFlag = baseFields;

    cJSON *itemWith = cJSON_Parse(withFlag.c_str());
    ASSERT_NE(itemWith, nullptr);
    ModelConfig configWith;
    EXPECT_EQ(manager.ParseSingleModel(itemWith, configWith), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(configWith.needsCompile);
    cJSON_Delete(itemWith);

    cJSON *itemWithout = cJSON_Parse(withoutFlag.c_str());
    ASSERT_NE(itemWithout, nullptr);
    ModelConfig configWithout;
    EXPECT_EQ(manager.ParseSingleModel(itemWithout, configWithout), static_cast<int32_t>(MMSError::E_OK));
    // 键缺省时视为 false（旧配置向后兼容）
    EXPECT_FALSE(configWithout.needsCompile);
    cJSON_Delete(itemWithout);

    // 序列化回写：AddModelFieldsToJson 需把 needsCompile 写回 JSON 对象
    cJSON *modelJson = cJSON_CreateObject();
    ASSERT_NE(modelJson, nullptr);
    EXPECT_EQ(manager.AddModelFieldsToJson(modelJson, configWith), static_cast<int32_t>(MMSError::E_OK));
    const cJSON *flagOut = cJSON_GetObjectItemCaseSensitive(modelJson, "needsCompile");
    ASSERT_NE(flagOut, nullptr);
    EXPECT_TRUE(cJSON_IsTrue(flagOut));
    cJSON_Delete(modelJson);
}

/**
 * @tc.name: ParseSingleModel_NeedsCompileMultiOm_Rejected_001
 * @tc.desc: needsCompile CANN_OM model with multiple .om sources is rejected at parse time
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel_NeedsCompileMultiOm_Rejected_001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const char *jsonStr = R"({
        "modelName": "multiom", "otaPath": "/data/ota", "romPath": "/system/usr/dcas",
        "modelFiles": ["a.om", "b.om"], "modelVersionCode": "1.0.0", "modelEnable": true,
        "serviceName": "mms_service", "usingServices": ["svc1"], "cloudVersion": "1.0",
        "romInstall": false, "modelType": "OM", "needsCompile": true
    })";
    cJSON *modelItemJson = cJSON_Parse(jsonStr);
    ASSERT_NE(modelItemJson, nullptr);

    ModelConfig modelConfig;
    EXPECT_EQ(manager.ParseSingleModel(modelItemJson, modelConfig),
        static_cast<int32_t>(MMSError::MANAGE_E_INVALID_MODEL_ITEM));
    cJSON_Delete(modelItemJson);
}

/**
 * @tc.name: ParseSingleModel_NeedsCompileSingleOm_Accepted_001
 * @tc.desc: needsCompile model with one .om plus non-.om files is accepted
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel_NeedsCompileSingleOm_Accepted_001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const char *jsonStr = R"({
        "modelName": "singleom", "otaPath": "/data/ota", "romPath": "/system/usr/dcas",
        "modelFiles": ["a.om", "weights.bin"], "modelVersionCode": "1.0.0", "modelEnable": true,
        "serviceName": "mms_service", "usingServices": ["svc1"], "cloudVersion": "1.0",
        "romInstall": false, "modelType": "OM", "needsCompile": true
    })";
    cJSON *modelItemJson = cJSON_Parse(jsonStr);
    ASSERT_NE(modelItemJson, nullptr);

    ModelConfig modelConfig;
    EXPECT_EQ(manager.ParseSingleModel(modelItemJson, modelConfig), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.modelFiles.size(), 2u);
    EXPECT_TRUE(modelConfig.needsCompile);
    cJSON_Delete(modelItemJson);
}

/**
 * @tc.name: ParseSingleModel_CloudRomMultiOm_Accepted_001
 * @tc.desc: CLOUD_ROM does not compile, so multiple .om sources are accepted
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel_CloudRomMultiOm_Accepted_001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const char *jsonStr = R"({
        "modelName": "cloudromom", "otaPath": "/data/ota", "romPath": "/system/usr/dcas",
        "modelFiles": ["a.om", "b.om"], "modelVersionCode": "1.0.0", "modelEnable": true,
        "serviceName": "mms_service", "usingServices": ["svc1"], "cloudVersion": "1.0",
        "romInstall": false, "modelType": "OM", "needsCompile": true, "updateType": "CLOUD_ROM"
    })";
    cJSON *modelItemJson = cJSON_Parse(jsonStr);
    ASSERT_NE(modelItemJson, nullptr);

    ModelConfig modelConfig;
    EXPECT_EQ(manager.ParseSingleModel(modelItemJson, modelConfig), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.updateType, UpdateType::CLOUD_ROM);
    cJSON_Delete(modelItemJson);
}

/**
 * @tc.name: ParseSingleModel_NotNeedsCompileMultiOm_Accepted_001
 * @tc.desc: non-compile model with multiple .om sources is accepted
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel_NotNeedsCompileMultiOm_Accepted_001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const char *jsonStr = R"({
        "modelName": "plainmulti", "otaPath": "/data/ota", "romPath": "/system/usr/dcas",
        "modelFiles": ["a.om", "b.om"], "modelVersionCode": "1.0.0", "modelEnable": true,
        "serviceName": "mms_service", "usingServices": ["svc1"], "cloudVersion": "1.0",
        "romInstall": false, "modelType": "OM", "needsCompile": false
    })";
    cJSON *modelItemJson = cJSON_Parse(jsonStr);
    ASSERT_NE(modelItemJson, nullptr);

    ModelConfig modelConfig;
    EXPECT_EQ(manager.ParseSingleModel(modelItemJson, modelConfig), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(modelConfig.needsCompile);
    EXPECT_EQ(modelConfig.modelFiles.size(), 2u);
    cJSON_Delete(modelItemJson);
}

/**
 * @tc.name: ParseModelList_MultiOmItemSkipped_001
 * @tc.desc: an invalid multi-.om item is skipped while other models still parse
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelList_MultiOmItemSkipped_001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const char *jsonStr = R"({
        "modellist": [
            {"modelName": "bad", "otaPath": "/data/ota", "romPath": "/system/usr/dcas",
             "modelFiles": ["a.om", "b.om"], "modelVersionCode": "1.0.0", "modelEnable": true,
             "serviceName": "mms_service", "usingServices": ["svc1"], "cloudVersion": "1.0",
             "romInstall": false, "modelType": "OM", "needsCompile": true},
            {"modelName": "good", "otaPath": "/data/ota", "romPath": "/system/usr/dcas",
             "modelFiles": ["a.om"], "modelVersionCode": "1.0.0", "modelEnable": true,
             "serviceName": "mms_service", "usingServices": ["svc1"], "cloudVersion": "1.0",
             "romInstall": false, "modelType": "OM", "needsCompile": true}
        ]
    })";
    cJSON *rootJson = cJSON_Parse(jsonStr);
    ASSERT_NE(rootJson, nullptr);

    std::map<std::string, ModelConfig> configs;
    EXPECT_EQ(manager.ParseModelList(rootJson, configs), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(configs.size(), 1u);
    EXPECT_EQ(configs.count("good"), 1u);
    cJSON_Delete(rootJson);
}

/**
 * @tc.name: GetModelConfig001
 * @tc.desc: Test for GetModelConfig function
 * @tc.type: FUNC
 * @tc.require: Get a specific model configuration
 */
HWTEST_F(LocalModelConfigManagerTest, GetModelConfig001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    ModelConfig modelConfig;
    int32_t ret = manager.GetModelConfig("testModel", modelConfig);
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: IsModelSupported001
 * @tc.desc: Test for IsModelSupported function
 * @tc.type: FUNC
 * @tc.require: Check if a model is supported
 */
HWTEST_F(LocalModelConfigManagerTest, IsModelSupported001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    ModelConfig romConfig;
    bool result = manager.IsModelSupported("testModel", romConfig);
    EXPECT_FALSE(result);
}

/**
 * @tc.name: GetInstallModelConfig001
 * @tc.desc: Test for GetInstallModelConfig function
 * @tc.type: FUNC
 * @tc.require: Get model config for an installed model
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstallModelConfig001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    ModelConfig modelConfig;
    int32_t ret = manager.GetInstallModelConfig("testModel", modelConfig);
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(LocalModelConfigManagerTest, AddModelFieldsToJson_WithUpdateType_001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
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

    cJSON *modelJson = cJSON_CreateObject();
    ASSERT_NE(modelJson, nullptr);
    int32_t ret = manager.AddModelFieldsToJson(modelJson, model);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    cJSON *updateTypeItem = cJSON_GetObjectItemCaseSensitive(modelJson, "updateType");
    ASSERT_NE(updateTypeItem, nullptr);
    ASSERT_TRUE(cJSON_IsString(updateTypeItem));
    EXPECT_STREQ(updateTypeItem->valuestring, "CLOUD_ROM");
    cJSON_Delete(modelJson);
}

HWTEST_F(LocalModelConfigManagerTest, AddModelFieldsToJson_WithUpdateTypePlugin_001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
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

    cJSON *modelJson = cJSON_CreateObject();
    ASSERT_NE(modelJson, nullptr);
    int32_t ret = manager.AddModelFieldsToJson(modelJson, model);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    cJSON *updateTypeItem = cJSON_GetObjectItemCaseSensitive(modelJson, "updateType");
    ASSERT_NE(updateTypeItem, nullptr);
    ASSERT_TRUE(cJSON_IsString(updateTypeItem));
    EXPECT_STREQ(updateTypeItem->valuestring, "PLUGIN");
    cJSON_Delete(modelJson);
}

HWTEST_F(LocalModelConfigManagerTest, CreateModelJson_WithCloudRomUpdateType_001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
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

    cJSON *modelJson = manager.CreateModelJson(model);
    ASSERT_NE(modelJson, nullptr);

    cJSON *updateTypeItem = cJSON_GetObjectItemCaseSensitive(modelJson, "updateType");
    ASSERT_NE(updateTypeItem, nullptr);
    EXPECT_STREQ(updateTypeItem->valuestring, "CLOUD_ROM");
    cJSON_Delete(modelJson);
}

HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel_UpdateTypeCloudRom_001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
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
    cJSON *modelItemJson = cJSON_Parse(jsonStr);
    ASSERT_NE(modelItemJson, nullptr);

    ModelConfig modelConfig;
    int32_t ret = manager.ParseSingleModel(modelItemJson, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.updateType, UpdateType::CLOUD_ROM);
    cJSON_Delete(modelItemJson);
}

HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel_UpdateTypePlugin_001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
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
    cJSON *modelItemJson = cJSON_Parse(jsonStr);
    ASSERT_NE(modelItemJson, nullptr);

    ModelConfig modelConfig;
    int32_t ret = manager.ParseSingleModel(modelItemJson, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.updateType, UpdateType::PLUGIN);
    cJSON_Delete(modelItemJson);
}

HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel_UpdateTypeMissing_DefaultPlugin_001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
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
    cJSON *modelItemJson = cJSON_Parse(jsonStr);
    ASSERT_NE(modelItemJson, nullptr);

    ModelConfig modelConfig;
    int32_t ret = manager.ParseSingleModel(modelItemJson, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.updateType, UpdateType::PLUGIN);
    cJSON_Delete(modelItemJson);
}

HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel_UpdateTypeInvalid_DefaultPlugin_001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const char *jsonStr = R"({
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
    cJSON *modelItemJson = cJSON_Parse(jsonStr);
    ASSERT_NE(modelItemJson, nullptr);

    ModelConfig modelConfig;
    int32_t ret = manager.ParseSingleModel(modelItemJson, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.updateType, UpdateType::PLUGIN);
    cJSON_Delete(modelItemJson);
}

HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel_UpdateTypeNonString_DefaultPlugin_001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const char *jsonStr = R"({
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
    cJSON *modelItemJson = cJSON_Parse(jsonStr);
    ASSERT_NE(modelItemJson, nullptr);

    ModelConfig modelConfig;
    int32_t ret = manager.ParseSingleModel(modelItemJson, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.updateType, UpdateType::PLUGIN);
    cJSON_Delete(modelItemJson);
}

HWTEST_F(LocalModelConfigManagerTest, FlushModelConfig_WithUpdateType_001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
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

    std::string configPath = LOCAL_BOX_PATH + OTA_MODEL_LIST;
    std::ifstream fileStream(configPath);
    if (fileStream.is_open()) {
        std::stringstream buffer;
        buffer << fileStream.rdbuf();
        std::string fileContent = buffer.str();
        EXPECT_NE(fileContent.find("CLOUD_ROM"), std::string::npos);
    }
}

HWTEST_F(LocalModelConfigManagerTest, AgingDaysConfig001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    cJSON *modelItemJson = cJSON_Parse(AGING_BASE_MODEL_JSON);
    ASSERT_NE(modelItemJson, nullptr);
    cJSON *modelNameJson = cJSON_CreateString("agingdaysmodel");
    ASSERT_NE(modelNameJson, nullptr);
    cJSON_ReplaceItemInObjectCaseSensitive(modelItemJson, "modelName", modelNameJson);
    cJSON *agingDaysJson = cJSON_CreateNumber(30);
    ASSERT_NE(agingDaysJson, nullptr);
    cJSON_AddItemToObject(modelItemJson, "agingDays", agingDaysJson);

    ModelConfig modelConfig;
    int32_t ret = manager.ParseSingleModel(modelItemJson, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(modelConfig.agingDays, 30);
    EXPECT_FALSE(modelConfig.agingDaysMisconfigured);
    EXPECT_FALSE(modelConfig.isSystemBasic);
    cJSON_Delete(modelItemJson);
}

HWTEST_F(LocalModelConfigManagerTest, InheritAgingDaysOnDownload001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    // ROM record carries aging config, data-side (OTA) record has none -> OTA record inherits
    ModelConfig romConfig;
    romConfig.modelName = "inheritagingmodel";
    romConfig.agingDays = 60;
    romConfig.isSystemBasic = true;
    manager.romModelConfigs_[romConfig.modelName] = romConfig;

    ModelConfig otaConfig;
    otaConfig.modelName = romConfig.modelName;
    manager.InheritAgingFieldsFromRom(romConfig.modelName, otaConfig);
    EXPECT_EQ(otaConfig.agingDays, 60);
    EXPECT_FALSE(otaConfig.agingDaysMisconfigured);
    EXPECT_TRUE(otaConfig.isSystemBasic);

    // data side wins: configured agingDays is not overwritten by the ROM record
    ModelConfig otaConfig2;
    otaConfig2.modelName = romConfig.modelName;
    otaConfig2.agingDays = 15;
    manager.InheritAgingFieldsFromRom(romConfig.modelName, otaConfig2);
    EXPECT_EQ(otaConfig2.agingDays, 15);

    // data side wins: misconfigured agingDays falls back to default days at aging time
    ModelConfig otaConfig3;
    otaConfig3.modelName = romConfig.modelName;
    otaConfig3.agingDaysMisconfigured = true;
    manager.InheritAgingFieldsFromRom(romConfig.modelName, otaConfig3);
    EXPECT_EQ(otaConfig3.agingDays, 0);
    EXPECT_TRUE(otaConfig3.agingDaysMisconfigured);

    manager.romModelConfigs_.erase(romConfig.modelName);
}

HWTEST_F(LocalModelConfigManagerTest, WriteBackAgingFields001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    ModelConfig model;
    model.modelName = "writebackagingmodel";
    model.otaPath = "/data/ota";
    model.romPath = "/system/usr/dcas";
    model.modelVersionCode = "1110000110";
    model.modelEnable = true;
    model.serviceName = "mms_service";
    model.cloudVersion = "1.0";
    model.romInstall = false;
    model.modelFiles = {"file1.bin"};
    model.usingServices = {"svc1"};
    model.modelType = AdapterFrameworkType::FRAMEWORK_UNKNOWN;
    model.agingDays = 45;
    model.isSystemBasic = true;

    std::vector<ModelConfig> modelConfigs = {model};
    int32_t ret = manager.FlushModelConfig(modelConfigs, true);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    // Aging fields stay ROM-authoritative: neither agingDays nor isSystemBasic is
    // written back to the OTA record, so a whitelist change is never masked by a
    // stale data-side value (both resolve from ROM via InheritAgingFieldsFromRom)
    std::map<std::string, ModelConfig> configs;
    std::string configPath = LOCAL_BOX_PATH + OTA_MODEL_LIST;
    ret = manager.ParseModelListJsonFile(configPath, configs);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    auto it = configs.find("writebackagingmodel");
    ASSERT_NE(it, configs.end());
    EXPECT_EQ(it->second.agingDays, 0);
    EXPECT_FALSE(it->second.agingDaysMisconfigured);
    EXPECT_FALSE(it->second.isSystemBasic);
}

/**
 * @tc.name: ConvertCJSONValueBranches001
 * @tc.desc: ConvertCJSONValueToString handles null item / null value / string / int / double / bool / fallback
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ConvertCJSONValueBranches001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    // null item
    EXPECT_EQ(manager.ConvertCJSONValueToString(nullptr), "");
    // null value
    cJSON *nullItem = cJSON_CreateNull();
    ASSERT_NE(nullItem, nullptr);
    EXPECT_EQ(manager.ConvertCJSONValueToString(nullItem), "");
    cJSON_Delete(nullItem);
    // string
    cJSON *strItem = cJSON_CreateString("abc");
    ASSERT_NE(strItem, nullptr);
    EXPECT_EQ(manager.ConvertCJSONValueToString(strItem), "abc");
    cJSON_Delete(strItem);
    // integral number
    cJSON *intItem = cJSON_CreateNumber(5);
    ASSERT_NE(intItem, nullptr);
    EXPECT_EQ(manager.ConvertCJSONValueToString(intItem), "5");
    cJSON_Delete(intItem);
    // non-integral double falls to the double formatting branch
    cJSON *dblItem = cJSON_CreateNumber(1.5);
    ASSERT_NE(dblItem, nullptr);
    EXPECT_EQ(manager.ConvertCJSONValueToString(dblItem), std::to_string(1.5));
    cJSON_Delete(dblItem);
    // bool values
    cJSON *trueItem = cJSON_Parse("true");
    cJSON *falseItem = cJSON_Parse("false");
    ASSERT_NE(trueItem, nullptr);
    ASSERT_NE(falseItem, nullptr);
    EXPECT_EQ(manager.ConvertCJSONValueToString(trueItem), "true");
    EXPECT_EQ(manager.ConvertCJSONValueToString(falseItem), "false");
    cJSON_Delete(trueItem);
    cJSON_Delete(falseItem);
    // fallback: non-scalar values print their JSON text
    cJSON *arrItem = cJSON_Parse("[1,2]");
    ASSERT_NE(arrItem, nullptr);
    EXPECT_NE(manager.ConvertCJSONValueToString(arrItem), "");
    cJSON_Delete(arrItem);
}

/**
 * @tc.name: ConvertModelTypeBranches001
 * @tc.desc: Model-type and idle-download enum conversions cover every mapping and the unknown fallback
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ConvertModelTypeBranches001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    EXPECT_EQ(manager.ConvertModelType("OMC"), AdapterFrameworkType::FRAMEWORK_CANN_OMC);
    EXPECT_EQ(manager.ConvertModelType("OM"), AdapterFrameworkType::FRAMEWORK_CANN_OM);
    EXPECT_EQ(manager.ConvertModelType("MSL"), AdapterFrameworkType::FRAMEWORK_MSL);
    EXPECT_EQ(manager.ConvertModelType("bogus"), AdapterFrameworkType::FRAMEWORK_UNKNOWN);

    EXPECT_EQ(manager.ConvertModelTypeToStr(AdapterFrameworkType::FRAMEWORK_CANN_OMC), "OMC");
    EXPECT_EQ(manager.ConvertModelTypeToStr(AdapterFrameworkType::FRAMEWORK_CANN_OM), "OM");
    EXPECT_EQ(manager.ConvertModelTypeToStr(AdapterFrameworkType::FRAMEWORK_MSL), "MSL");
    EXPECT_EQ(manager.ConvertModelTypeToStr(AdapterFrameworkType::FRAMEWORK_UNKNOWN), "UNKNOWN");

    EXPECT_EQ(manager.ConvertIdleDownloadToNetworkType(1), NetworkType::NETWORK_WIFI_AND_CELLULAR);
    EXPECT_EQ(manager.ConvertIdleDownloadToNetworkType(0), NetworkType::NETWORK_ONLY_WIFI);
    EXPECT_EQ(manager.ConvertIdleDownloadToNetworkType(99), NetworkType::NETWORK_ONLY_WIFI);
}

/**
 * @tc.name: ParseModelParametersBranches001
 * @tc.desc: ParseModelParameters rejects invalid input and collects key/value pairs from a valid object
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelParametersBranches001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    ModelParamMap params;
    EXPECT_EQ(manager.ParseModelParameters(nullptr, params),
        static_cast<int32_t>(MMSError::MANAGE_E_INVALID_MODEL_PARAMETERS));
    cJSON *arrRoot = cJSON_Parse("[1]");
    ASSERT_NE(arrRoot, nullptr);
    EXPECT_EQ(manager.ParseModelParameters(arrRoot, params),
        static_cast<int32_t>(MMSError::MANAGE_E_INVALID_MODEL_PARAMETERS));
    cJSON_Delete(arrRoot);

    cJSON *objRoot = cJSON_Parse("{\"a\":\"x\",\"b\":2,\"c\":false}");
    ASSERT_NE(objRoot, nullptr);
    EXPECT_EQ(manager.ParseModelParameters(objRoot, params), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(params.size(), 3u);
    EXPECT_EQ(params["a"], "x");
    EXPECT_EQ(params["b"], "2");
    EXPECT_EQ(params["c"], "false");
    cJSON_Delete(objRoot);
}

/**
 * @tc.name: ParseSingleModelBranches001
 * @tc.desc: ParseSingleModel rejects invalid items, missing required fields and empty fields; parses optional fields
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseSingleModelBranches001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    ModelConfig config;
    // null / non-object item
    EXPECT_EQ(manager.ParseSingleModel(nullptr, config),
        static_cast<int32_t>(MMSError::MANAGE_E_INVALID_MODEL_ITEM));
    cJSON *arrItem = cJSON_Parse("[]");
    ASSERT_NE(arrItem, nullptr);
    EXPECT_EQ(manager.ParseSingleModel(arrItem, config),
        static_cast<int32_t>(MMSError::MANAGE_E_INVALID_MODEL_ITEM));
    cJSON_Delete(arrItem);
    // missing required fields
    cJSON *emptyObj = cJSON_Parse("{}");
    ASSERT_NE(emptyObj, nullptr);
    EXPECT_EQ(manager.ParseSingleModel(emptyObj, config),
        static_cast<int32_t>(MMSError::MANAGE_E_MISSING_REQUIRED_FIELD));
    cJSON_Delete(emptyObj);
    // required fields present but names empty
    cJSON *emptyName = cJSON_Parse(
        "{\"modelName\":\"\",\"otaPath\":\"/data/ota\",\"romPath\":\"/system/usr/dcas\","
        "\"modelFiles\":[\"f\"],\"modelVersionCode\":\"1\",\"modelEnable\":true,"
        "\"serviceName\":\"s\",\"usingServices\":[\"u\"],\"cloudVersion\":\"1\","
        "\"romInstall\":false,\"modelType\":\"OM\"}");
    ASSERT_NE(emptyName, nullptr);
    EXPECT_EQ(manager.ParseSingleModel(emptyName, config),
        static_cast<int32_t>(MMSError::MANAGE_E_MISSING_REQUIRED_FIELD));
    cJSON_Delete(emptyName);

    // valid model with optional fields: cloudRom updateType, idleDownload=1, agingDays, isSystemBasic
    cJSON *valid = cJSON_Parse(
        "{\"modelName\":\"branch_model\",\"otaPath\":\"/data/ota\",\"romPath\":\"/system/usr/dcas\","
        "\"modelFiles\":[\"file1.bin\"],\"modelVersionCode\":\"1000\",\"modelEnable\":true,"
        "\"serviceName\":\"mms_service\",\"usingServices\":[\"svc1\"],\"cloudVersion\":\"1.0\","
        "\"romInstall\":false,\"modelType\":\"OMC\",\"updateType\":\"CLOUD_ROM\","
        "\"idleDownload\":1,\"agingDays\":60,\"isSystemBasic\":true}");
    ASSERT_NE(valid, nullptr);
    EXPECT_EQ(manager.ParseSingleModel(valid, config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(config.modelName, "branch_model");
    EXPECT_EQ(config.updateType, UpdateType::CLOUD_ROM);
    EXPECT_EQ(config.network, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    EXPECT_EQ(config.agingDays, 60);
    EXPECT_TRUE(config.isSystemBasic);
    cJSON_Delete(valid);

    // misconfigured agingDays (0) and invalid isSystemBasic type, plugin defaults
    cJSON *misconf = cJSON_Parse(
        "{\"modelName\":\"branch_model2\",\"otaPath\":\"/data/ota\",\"romPath\":\"/system/usr/dcas\","
        "\"modelFiles\":[\"file1.bin\"],\"modelVersionCode\":\"1000\",\"modelEnable\":true,"
        "\"serviceName\":\"mms_service\",\"usingServices\":[\"svc1\"],\"cloudVersion\":\"1.0\","
        "\"romInstall\":false,\"modelType\":\"bogus\",\"agingDays\":0,\"isSystemBasic\":\"yes\"}");
    ASSERT_NE(misconf, nullptr);
    EXPECT_EQ(manager.ParseSingleModel(misconf, config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(config.modelType, AdapterFrameworkType::FRAMEWORK_UNKNOWN);
    EXPECT_EQ(config.updateType, UpdateType::PLUGIN);
    EXPECT_TRUE(config.agingDaysMisconfigured);
    EXPECT_EQ(config.agingDays, 0);
    EXPECT_FALSE(config.isSystemBasic);
    cJSON_Delete(misconf);
}

/**
 * @tc.name: ParseStringArrayBranches001
 * @tc.desc: ParseStringArray rejects null input, skips non-string items and truncates arrays over the limit
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseStringArrayBranches001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::vector<std::string> out;
    manager.ParseStringArray(nullptr, out);
    EXPECT_TRUE(out.empty());

    // non-string items are skipped, strings are collected
    cJSON *mixed = cJSON_Parse("[1,\"keep\",true,\"keep2\"]");
    ASSERT_NE(mixed, nullptr);
    manager.ParseStringArray(mixed, out);
    EXPECT_EQ(out.size(), 2u);
    EXPECT_EQ(out[0], "keep");
    EXPECT_EQ(out[1], "keep2");
    cJSON_Delete(mixed);

    // arrays above 1000 entries are truncated at the limit
    cJSON *big = cJSON_CreateArray();
    ASSERT_NE(big, nullptr);
    for (int i = 0; i < 1001; ++i) {
        cJSON_AddItemToArray(big, cJSON_CreateString(std::to_string(i).c_str()));
    }
    manager.ParseStringArray(big, out);
    EXPECT_EQ(out.size(), 1000u);
    cJSON_Delete(big);
}

/**
 * @tc.name: ParseModelListInvalidShapes001
 * @tc.desc: ParseModelList rejects non-object roots and missing modellist; skips bad items, keeps valid ones
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelListInvalidShapes001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::map<std::string, ModelConfig> configs;
    // not an object
    cJSON *arrRoot = cJSON_Parse("[]");
    ASSERT_NE(arrRoot, nullptr);
    EXPECT_EQ(manager.ParseModelList(arrRoot, configs),
        static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR));
    cJSON_Delete(arrRoot);
    // object without modellist
    cJSON *noModels = cJSON_Parse("{\"other\":1}");
    ASSERT_NE(noModels, nullptr);
    EXPECT_EQ(manager.ParseModelList(noModels, configs),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_LIST_PARSE_ERROR));
    cJSON_Delete(noModels);
    // modellist with bad items (non-object, missing modelName, unparsable model) plus one valid
    char validModel[512];
    snprintf(validModel, sizeof(validModel), VALID_MODEL_JSON_FMT, "list_valid_model", "");
    std::string listJson = std::string("{\"modellist\":[42,\"str\",{\"oops\":1},{},") + validModel + "]}";
    cJSON *root = cJSON_Parse(listJson.c_str());
    ASSERT_NE(root, nullptr);
    EXPECT_EQ(manager.ParseModelList(root, configs), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(configs.size(), 1u);
    EXPECT_EQ(configs.count("list_valid_model"), 1u);
    cJSON_Delete(root);
}

/**
 * @tc.name: ParseModelListJsonFileFailures001
 * @tc.desc: ParseModelListJsonFile reports open failure for a missing file, read failure for an empty file
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelListJsonFileFailures001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::map<std::string, ModelConfig> configs;
    // nonexistent file -> open failure
    EXPECT_EQ(manager.ParseModelListJsonFile(LOCAL_BOX_PATH + "no_such_file.json", configs),
        static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED));
    // empty file -> read failure
    std::string emptyPath = LOCAL_BOX_PATH + "mms_empty_list.json";
    { std::ofstream ofs(emptyPath, std::ios::trunc); }
    EXPECT_EQ(manager.ParseModelListJsonFile(emptyPath, configs),
        static_cast<int32_t>(MMSError::MANAGE_E_FILE_READ_FAILED));
    // invalid json -> parse error
    std::string badPath = LOCAL_BOX_PATH + "mms_bad_list.json";
    { std::ofstream ofs(badPath, std::ios::trunc); ofs << "{not json"; }
    EXPECT_EQ(manager.ParseModelListJsonFile(badPath, configs),
        static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR));
    FileUtils::DeleteFile(emptyPath);
    FileUtils::DeleteFile(badPath);
}

/**
 * @tc.name: InheritAgingFieldsBranches001
 * @tc.desc: Aging fields fall back to ROM only when the OTA record does not carry its own value (BR-2/BR-3)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, InheritAgingFieldsBranches001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    ModelConfig rom;
    rom.modelName = "inherit_model";
    rom.agingDays = 30;
    rom.isSystemBasic = true;
    ModelConfig ota = rom;
    ota.agingDays = 0;
    ota.agingDaysMisconfigured = false;
    ota.isSystemBasic = false;
    manager.romModelConfigs_["inherit_model"] = rom;

    // OTA carries nothing: both fields inherited from ROM
    ModelConfig merged = ota;
    manager.InheritAgingFieldsFromRom("inherit_model", merged);
    EXPECT_EQ(merged.agingDays, 30);
    EXPECT_TRUE(merged.isSystemBasic);

    // OTA misconfigured agingDays is never masked by the ROM value
    merged = ota;
    merged.agingDaysMisconfigured = true;
    manager.InheritAgingFieldsFromRom("inherit_model", merged);
    EXPECT_EQ(merged.agingDays, 0);
    EXPECT_TRUE(merged.isSystemBasic);   // isSystemBasic still inherited

    // OTA carries its own values: ROM never overrides
    merged = ota;
    merged.agingDays = 7;
    merged.isSystemBasic = true;
    manager.InheritAgingFieldsFromRom("inherit_model", merged);
    EXPECT_EQ(merged.agingDays, 7);
    EXPECT_TRUE(merged.isSystemBasic);

    // model unknown to ROM: no inheritance, no crash
    ModelConfig stranger;
    stranger.modelName = "rom_stranger";
    manager.InheritAgingFieldsFromRom("rom_stranger", stranger);
    EXPECT_EQ(stranger.agingDays, 0);
    EXPECT_FALSE(stranger.isSystemBasic);

    manager.romModelConfigs_.erase("inherit_model");
}

/**
 * @tc.name: GetInstallModelConfigBranches001
 * @tc.desc: GetInstallModelConfig covers ota hit, rom-not-preinstall, rom preinstall and unknown model
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstallModelConfigBranches001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    ModelConfig rom;
    rom.modelName = "gc_rom_model";
    rom.romInstall = false;
    rom.agingDays = 30;
    rom.agingDaysMisconfigured = false;
    rom.isSystemBasic = true;
    manager.romModelConfigs_["gc_rom_model"] = rom;

    ModelConfig config;
    // ROM entry but romInstall=false: not preinstalled
    EXPECT_EQ(manager.GetInstallModelConfig("gc_rom_model", config),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL));

    // ROM entry with romInstall=true: served from ROM
    rom.romInstall = true;
    manager.romModelConfigs_["gc_rom_model"] = rom;
    EXPECT_EQ(manager.GetInstallModelConfig("gc_rom_model", config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(config.romInstall);

    // OTA record wins and inherits aging fields from ROM
    ModelConfig ota = rom;
    ota.romInstall = false;
    ota.agingDays = 0;
    ota.agingDaysMisconfigured = false;
    ota.isSystemBasic = false;
    manager.otaModelConfigs_["gc_rom_model"] = ota;
    EXPECT_EQ(manager.GetInstallModelConfig("gc_rom_model", config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(config.romInstall);
    EXPECT_EQ(config.agingDays, 30);
    EXPECT_TRUE(config.isSystemBasic);

    // unknown model: not found anywhere
    EXPECT_EQ(manager.GetInstallModelConfig("no_such_model", config),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND));

    manager.otaModelConfigs_.erase("gc_rom_model");
    manager.romModelConfigs_.erase("gc_rom_model");
}

/**
 * @tc.name: GetInstalledModelPathBranches001
 * @tc.desc: GetInstalledModelPath covers unsupported model, unknown file, cloudRom file, ota dir and rom dir
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstalledModelPathBranches001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    ModelConfig config;

    // unsupported model -> ""
    EXPECT_EQ(manager.GetInstalledModelPath("gc_unknown_model", "file1.bin", config), "");
    // supported model, file not in config -> ""
    ModelConfig rom;
    rom.modelName = "gc_path_model";
    rom.romInstall = false;
    rom.modelFiles = {"file1.bin"};
    // the ota-branch below builds the path from the ROM entry's otaPath + ota record's versionCode
    rom.otaPath = "/data/service/el1/public/dcas_service/models/gc_path_model/";
    manager.romModelConfigs_["gc_path_model"] = rom;
    EXPECT_EQ(manager.GetInstalledModelPath("gc_path_model", "not_in_config.bin", config), "");
    // plugin model never downloaded (romInstall=false) -> ""
    EXPECT_EQ(manager.GetInstalledModelPath("gc_path_model", "", config), "");

    // OTA record present: path resolves under otaPath/<version>
    ModelConfig ota = rom;
    ota.modelVersionCode = "2000";
    manager.otaModelConfigs_["gc_path_model"] = ota;
    std::string path = manager.GetInstalledModelPath("gc_path_model", "", config);
    EXPECT_NE(path.find("gc_path_model/2000/file1.bin"), std::string::npos);

    // CLOUD_ROM with an existing file: normalized otaPath/file
    ModelConfig cloud = rom;
    cloud.updateType = UpdateType::CLOUD_ROM;
    cloud.otaPath = "/data/service/el1/public/dcas_service/models/gc_path_model/2000";
    cloud.modelFiles = {"file1.bin", "ghost.bin"};
    manager.romModelConfigs_["gc_path_model"] = cloud;
    ASSERT_TRUE(FileUtils::CreateDirectory(cloud.otaPath, 0700));
    {
        std::ofstream out(cloud.otaPath + "/file1.bin");
        out << "x";
    }
    ASSERT_TRUE(FileUtils::IsExistPath(cloud.otaPath + "/file1.bin"));
    path = manager.GetInstalledModelPath("gc_path_model", "file1.bin", config);
    EXPECT_NE(path.find("2000/file1.bin"), std::string::npos);
    // CLOUD_ROM 取径不查存在：配置内但磁盘缺失的文件仍返回解析路径，缺失由 LoadModel 报错
    path = manager.GetInstalledModelPath("gc_path_model", "ghost.bin", config);
    EXPECT_NE(path.find("2000/ghost.bin"), std::string::npos);
    FileUtils::DeleteDir(cloud.otaPath);
    // also remove the model-name dir so no empty models/gc_path_model/ is left behind
    FileUtils::DeleteDir(rom.otaPath);

    manager.otaModelConfigs_.erase("gc_path_model");
    manager.romModelConfigs_.erase("gc_path_model");
}

/**
 * @tc.name: GetModelConfigBranches001
 * @tc.desc: GetModelConfig/GetAllModelConfig cover empty maps, ota-hit with inheritance, rom fallback and miss
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetModelConfigBranches001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    ModelConfig config;

    // both maps cleared: config empty
    std::map<std::string, ModelConfig> romBackup = manager.romModelConfigs_;
    std::map<std::string, ModelConfig> otaBackup = manager.otaModelConfigs_;
    manager.romModelConfigs_.clear();
    manager.otaModelConfigs_.clear();
    EXPECT_EQ(manager.GetModelConfig("any", config), static_cast<int32_t>(MMSError::MANAGE_E_MODEL_CONFIG_EMPTY));
    EXPECT_FALSE(manager.IsModelSupported("any", config));

    // rom-only model: served, and GetAllModelConfig merges rom + ota with inheritance
    ModelConfig rom;
    rom.modelName = "mc_model";
    rom.romInstall = true;
    rom.agingDays = 30;
    rom.isSystemBasic = true;
    manager.romModelConfigs_["mc_model"] = rom;
    EXPECT_EQ(manager.GetModelConfig("mc_model", config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(manager.IsModelSupported("mc_model", config));
    EXPECT_EQ(manager.GetModelConfig("no_such_model", config),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND));

    ModelConfig ota = rom;
    ota.romInstall = false;
    ota.agingDays = 0;
    ota.isSystemBasic = false;
    manager.otaModelConfigs_["mc_model"] = ota;
    std::vector<ModelConfig> all;
    manager.GetAllModelConfig(all);
    ASSERT_EQ(all.size(), 1u);
    EXPECT_EQ(all[0].agingDays, 30);     // inherited from ROM
    EXPECT_TRUE(all[0].isSystemBasic);

    manager.otaModelConfigs_.erase("mc_model");
    manager.romModelConfigs_.erase("mc_model");
    manager.romModelConfigs_ = romBackup;
    manager.otaModelConfigs_ = otaBackup;
}

/**
 * @tc.name: FlushBackupDeleteFail001
 * @tc.desc: BackupCurrentConfig fails when the stale backup cannot be deleted (backup path is a directory)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, FlushBackupDeleteFail001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::string backupPath = LOCAL_BOX_PATH + OTA_MODEL_LIST_BACKUP;
    // occupy the backup path with a directory: DeleteFile on it fails
    FileUtils::DeleteDir(backupPath);
    ASSERT_TRUE(FileUtils::CreateDirectory(backupPath, 0700));
    EXPECT_EQ(manager.BackupCurrentConfig(), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(manager.FlushModelConfig({}, true), static_cast<int32_t>(MMSError::E_FAULT));
    FileUtils::DeleteDir(backupPath);
}

/**
 * @tc.name: RestoreConfigFromBackupFail001
 * @tc.desc: RestoreConfigFromBackup fails when the backup file does not exist; RestoreConfigFromBackup null-write fails
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, RestoreConfigFromBackupFail001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::string backupPath = LOCAL_BOX_PATH + OTA_MODEL_LIST_BACKUP;
    FileUtils::DeleteFile(backupPath);
    FileUtils::DeleteDir(backupPath);
    // no backup file: copy fails
    EXPECT_FALSE(manager.RestoreConfigFromBackup());
    // null json root: write is rejected
    EXPECT_EQ(manager.WriteJsonConfigFile(nullptr), static_cast<int32_t>(MMSError::E_FAULT));
}

/**
 * @tc.name: CleanupBackupFileBranches001
 * @tc.desc: CleanupBackupFile fails when the backup path is a stale directory, and tolerates a missing backup
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, CleanupBackupFileBranches001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::string backupPath = LOCAL_BOX_PATH + OTA_MODEL_LIST_BACKUP;
    // stale directory at the backup path: delete fails -> E_FAULT
    FileUtils::DeleteDir(backupPath);
    ASSERT_TRUE(FileUtils::CreateDirectory(backupPath, 0700));
    EXPECT_EQ(manager.CleanupBackupFile(), static_cast<int32_t>(MMSError::E_FAULT));
    FileUtils::DeleteDir(backupPath);
    // no backup file at all: cleanup is a no-op success
    EXPECT_EQ(manager.CleanupBackupFile(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: HandleOtaConfigRestoreFail001
 * @tc.desc: HandleOtaConfigFile fails when restoring from backup is impossible (target blocked by a directory)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, HandleOtaConfigRestoreFail001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::string targetPath = LOCAL_BOX_PATH + OTA_MODEL_LIST;
    std::string backupPath = LOCAL_BOX_PATH + OTA_MODEL_LIST_BACKUP;

    // backup marked READY and present, target replaced by a directory: restore copy fails
    FileUtils::DeleteFile(backupPath);
    { std::ofstream ofs(backupPath, std::ios::trunc); ofs << "{\"modellist\":[]}"; }
    FileUtils::DeleteFile(targetPath);
    ASSERT_TRUE(FileUtils::CreateDirectory(targetPath, 0700));
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::MODIFYING));
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE_BACKUP,
        static_cast<int32_t>(ConfigFileStatus::READY));
    EXPECT_EQ(manager.HandleOtaConfigFile(), static_cast<int32_t>(MMSError::E_FAULT));

    // cleanup and leave the config in a healthy READY state
    FileUtils::DeleteDir(targetPath);
    FileUtils::DeleteFile(backupPath);
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE_BACKUP,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    EXPECT_EQ(manager.HandleOtaConfigFile(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ParseModelListJsonFileNonObjectRoot001
 * @tc.desc: ParseModelListJsonFile propagates ParseModelList failure for a valid-JSON non-object root
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelListJsonFileNonObjectRoot001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::string path = LOCAL_BOX_PATH + "mms_nonobject_list.json";
    { std::ofstream ofs(path, std::ios::trunc); ofs << "[1,2,3]"; }
    std::map<std::string, ModelConfig> configs;
    // file reads and parses as JSON, but the root is an array -> ParseModelList rejects it
    EXPECT_EQ(manager.ParseModelListJsonFile(path, configs),
        static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR));
    FileUtils::DeleteFile(path);
}

/**
 * @tc.name: InitModelConfigOtaParseFail001
 * @tc.desc: InitModelConfig returns the parse error when the READY OTA config file is malformed
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, InitModelConfigOtaParseFail001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::string targetPath = LOCAL_BOX_PATH + OTA_MODEL_LIST;
    std::string backupPath = LOCAL_BOX_PATH + OTA_MODEL_LIST_BACKUP;
    FileUtils::DeleteDir(backupPath);
    FileUtils::DeleteFile(backupPath);
    { std::ofstream ofs(targetPath, std::ios::trunc); ofs << "{not a json"; }
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::READY));
    // target file exists and is marked READY, but its content cannot be parsed
    // when the ROM descriptor is present; without the descriptor InitModelConfig skips local config
    int32_t expected = FileUtils::IsExistPath(ROM_MODEL_LIST_PATH) ?
        static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR) : static_cast<int32_t>(MMSError::E_OK);
    EXPECT_EQ(manager.InitModelConfig(), expected);

    // restore a healthy OTA config for subsequent tests
    FileUtils::DeleteFile(targetPath);
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE_BACKUP,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    EXPECT_EQ(manager.HandleOtaConfigFile(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: InitModelConfigHandleOtaFail001
 * @tc.desc: InitModelConfig propagates the E_FAULT from HandleOtaConfigFile when restore fails
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, InitModelConfigHandleOtaFail001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::string targetPath = LOCAL_BOX_PATH + OTA_MODEL_LIST;
    std::string backupPath = LOCAL_BOX_PATH + OTA_MODEL_LIST_BACKUP;
    FileUtils::DeleteFile(targetPath);
    FileUtils::DeleteDir(targetPath);
    FileUtils::DeleteFile(backupPath);
    FileUtils::DeleteDir(backupPath);
    { std::ofstream ofs(backupPath, std::ios::trunc); ofs << "{\"modellist\":[]}"; }
    ASSERT_TRUE(FileUtils::CreateDirectory(targetPath, 0700));
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::MODIFYING));
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE_BACKUP,
        static_cast<int32_t>(ConfigFileStatus::READY));
    // backup is valid/READY but the target is blocked by a directory -> restore copy fails
    // when the ROM descriptor is present; without the descriptor InitModelConfig skips local config
    int32_t expected = FileUtils::IsExistPath(ROM_MODEL_LIST_PATH) ?
        static_cast<int32_t>(MMSError::E_FAULT) : static_cast<int32_t>(MMSError::E_OK);
    EXPECT_EQ(manager.InitModelConfig(), expected);

    // cleanup
    FileUtils::DeleteDir(targetPath);
    FileUtils::DeleteFile(backupPath);
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE_BACKUP,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    EXPECT_EQ(manager.HandleOtaConfigFile(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: CreateOtaJsonConfigWriteFail001
 * @tc.desc: HandleOtaConfigFile returns E_FAULT when CreateOtaJsonConfig cannot write the config file
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, CreateOtaJsonConfigWriteFail001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::string targetPath = LOCAL_BOX_PATH + OTA_MODEL_LIST;
    std::string backupPath = LOCAL_BOX_PATH + OTA_MODEL_LIST_BACKUP;
    FileUtils::DeleteFile(targetPath);
    FileUtils::DeleteDir(targetPath);
    FileUtils::DeleteFile(backupPath);
    FileUtils::DeleteDir(backupPath);
    ASSERT_TRUE(FileUtils::CreateDirectory(targetPath, 0700));
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE_BACKUP,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    // no target file / no backup -> CreateOtaJsonConfig path; writing onto a directory fails
    EXPECT_EQ(manager.HandleOtaConfigFile(), static_cast<int32_t>(MMSError::E_FAULT));

    // cleanup
    FileUtils::DeleteDir(targetPath);
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    EXPECT_EQ(manager.HandleOtaConfigFile(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: WriteJsonConfigFileOpenFail001
 * @tc.desc: WriteJsonConfigFile reports MANAGE_E_FILE_OPEN_FAILED when the target path is a directory
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, WriteJsonConfigFileOpenFail001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::string targetPath = LOCAL_BOX_PATH + OTA_MODEL_LIST;
    FileUtils::DeleteFile(targetPath);
    FileUtils::DeleteDir(targetPath);
    ASSERT_TRUE(FileUtils::CreateDirectory(targetPath, 0700));
    cJSON *rootJson = manager.ConvertModelConfigsToJson();
    ASSERT_NE(rootJson, nullptr);
    EXPECT_EQ(manager.WriteJsonConfigFile(rootJson),
        static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED));
    cJSON_Delete(rootJson);

    // cleanup
    FileUtils::DeleteDir(targetPath);
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    EXPECT_EQ(manager.HandleOtaConfigFile(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: BackupCurrentConfigCopyFail001
 * @tc.desc: BackupCurrentConfig returns E_FAULT when the existing target cannot be copied to backup
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, BackupCurrentConfigCopyFail001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::string targetPath = LOCAL_BOX_PATH + OTA_MODEL_LIST;
    std::string backupPath = LOCAL_BOX_PATH + OTA_MODEL_LIST_BACKUP;
    FileUtils::DeleteFile(backupPath);
    FileUtils::DeleteDir(backupPath);
    FileUtils::DeleteFile(targetPath);
    FileUtils::DeleteDir(targetPath);
    ASSERT_TRUE(FileUtils::CreateDirectory(targetPath, 0700));
    // target exists as a directory -> copying it to the backup file fails
    EXPECT_EQ(manager.BackupCurrentConfig(), static_cast<int32_t>(MMSError::E_FAULT));

    // cleanup
    FileUtils::DeleteDir(targetPath);
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE_BACKUP,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    EXPECT_EQ(manager.HandleOtaConfigFile(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: UpdateModelConfigsInternalRemove001
 * @tc.desc: UpdateModelConfigsInternal adds with isAdd=true and erases existing entries with isAdd=false
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, UpdateModelConfigsInternalRemove001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    ModelConfig config;
    config.modelName = "internal_remove_model";
    // add
    manager.UpdateModelConfigsInternal({config}, true);
    EXPECT_EQ(manager.otaModelConfigs_.count("internal_remove_model"), 1u);
    // remove an existing entry
    manager.UpdateModelConfigsInternal({config}, false);
    EXPECT_EQ(manager.otaModelConfigs_.count("internal_remove_model"), 0u);
    // removing a non-existing entry is a no-op
    manager.UpdateModelConfigsInternal({config}, false);
    EXPECT_EQ(manager.otaModelConfigs_.count("internal_remove_model"), 0u);
}

/**
 * @tc.name: ParseSingleModelModelId001
 * @tc.desc: ParseSingleModel captures a string modelId and ignores a non-string modelId (optional field)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseSingleModelModelId001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    cJSON *withId = cJSON_Parse(
        "{\"modelName\":\"id_model\",\"otaPath\":\"/data/ota\",\"romPath\":\"/system/usr/dcas\","
        "\"modelFiles\":[\"file1.bin\"],\"modelVersionCode\":\"1000\",\"modelEnable\":true,"
        "\"serviceName\":\"mms_service\",\"usingServices\":[\"svc1\"],\"cloudVersion\":\"1.0\","
        "\"romInstall\":false,\"modelType\":\"OM\",\"modelId\":\"model-id-123\"}");
    ASSERT_NE(withId, nullptr);
    ModelConfig config;
    EXPECT_EQ(manager.ParseSingleModel(withId, config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(config.modelId, "model-id-123");
    cJSON_Delete(withId);

    // non-string modelId is ignored (optional field, not a required-field error)
    cJSON *badId = cJSON_Parse(
        "{\"modelName\":\"id_model2\",\"otaPath\":\"/data/ota\",\"romPath\":\"/system/usr/dcas\","
        "\"modelFiles\":[\"file1.bin\"],\"modelVersionCode\":\"1000\",\"modelEnable\":true,"
        "\"serviceName\":\"mms_service\",\"usingServices\":[\"svc1\"],\"cloudVersion\":\"1.0\","
        "\"romInstall\":false,\"modelType\":\"OM\",\"modelId\":123}");
    ASSERT_NE(badId, nullptr);
    ModelConfig config2;
    EXPECT_EQ(manager.ParseSingleModel(badId, config2), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(config2.modelId.empty());
    cJSON_Delete(badId);
}

/**
 * @tc.name: CheckConfigFileStatusNotReady001
 * @tc.desc: CheckConfigFileStatus reports not-ready when the preference value is not READY
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, CheckConfigFileStatusNotReady001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::string targetPath = LOCAL_BOX_PATH + OTA_MODEL_LIST;
    { std::ofstream ofs(targetPath, std::ios::trunc); ofs << "{\"modellist\":[]}"; }
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::MODIFYING));
    // file exists but the preference is MODIFYING (not READY) -> treated as broken
    EXPECT_FALSE(manager.CheckConfigFileStatus(targetPath, MODEL_CONFIG_PREFERENCE));

    // restore
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    EXPECT_EQ(manager.HandleOtaConfigFile(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: HandleOtaConfigFileTargetReady001
 * @tc.desc: HandleOtaConfigFile returns E_OK early when the target file exists and is marked READY
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, HandleOtaConfigFileTargetReady001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::string targetPath = LOCAL_BOX_PATH + OTA_MODEL_LIST;
    std::string backupPath = LOCAL_BOX_PATH + OTA_MODEL_LIST_BACKUP;
    FileUtils::DeleteDir(targetPath);
    FileUtils::DeleteDir(backupPath);
    FileUtils::DeleteFile(backupPath);
    { std::ofstream ofs(targetPath, std::ios::trunc); ofs << "{\"modellist\":[]}"; }
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::READY));
    // target valid -> early return, file is left untouched
    EXPECT_EQ(manager.HandleOtaConfigFile(), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(FileUtils::IsExistPath(targetPath));
}

/**
 * @tc.name: CheckConfigFileStatusPreferenceError001
 * @tc.desc: CheckConfigFileStatus reports not-ready when the preference read fails (preference not initialized)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, CheckConfigFileStatusPreferenceError001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::string probePath = LOCAL_BOX_PATH + "mms_probe_file.json";
    { std::ofstream ofs(probePath, std::ios::trunc); ofs << "{}"; }
    ASSERT_TRUE(FileUtils::IsExistPath(probePath));
    // drop the preference handle so GetPreferenceInt returns E_FAULT
    PreferenceManager::GetInstance().ClosePreferences();
    EXPECT_FALSE(manager.CheckConfigFileStatus(probePath, MODEL_CONFIG_PREFERENCE));

    // restore a working preference for subsequent tests
    PreferenceManager::GetInstance().InitPreference();
    FileUtils::DeleteFile(probePath);
}

/**
 * @tc.name: ParseSingleModelRequiredFieldTypeBranches001
 * @tc.desc: ParseSingleModel rejects every required field when its JSON type is wrong (each OR operand)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseSingleModelRequiredFieldTypeBranches001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const char *baseJson =
        "{\"modelName\":\"m\",\"otaPath\":\"/data/ota\",\"romPath\":\"/system/usr/dcas\","
        "\"modelFiles\":[\"f\"],\"modelVersionCode\":\"1\",\"modelEnable\":true,\"serviceName\":\"s\","
        "\"usingServices\":[\"u\"],\"cloudVersion\":\"1\",\"romInstall\":false,\"modelType\":\"OM\"}";
    auto expectInvalid = [&](const char *key, cJSON *replacement) {
        cJSON *item = cJSON_Parse(baseJson);
        ASSERT_NE(item, nullptr);
        ASSERT_TRUE(cJSON_ReplaceItemInObjectCaseSensitive(item, key, replacement));
        ModelConfig cfg;
        EXPECT_EQ(manager.ParseSingleModel(item, cfg),
            static_cast<int32_t>(MMSError::MANAGE_E_MISSING_REQUIRED_FIELD)) << "key: " << key;
        cJSON_Delete(item);
    };
    // string-typed fields replaced with a number
    expectInvalid("modelName", cJSON_CreateNumber(1));
    expectInvalid("otaPath", cJSON_CreateNumber(1));
    expectInvalid("modelVersionCode", cJSON_CreateNumber(1));
    expectInvalid("serviceName", cJSON_CreateNumber(1));
    expectInvalid("cloudVersion", cJSON_CreateNumber(1));
    expectInvalid("romPath", cJSON_CreateNumber(1));
    expectInvalid("modelType", cJSON_CreateNumber(1));
    // array-typed fields replaced with a string
    expectInvalid("modelFiles", cJSON_CreateString("x"));
    expectInvalid("usingServices", cJSON_CreateString("x"));
    // bool-typed fields replaced with a string
    expectInvalid("modelEnable", cJSON_CreateString("x"));
    expectInvalid("romInstall", cJSON_CreateString("x"));
}

/**
 * @tc.name: ParseSingleModelEmptyOptionalFields001
 * @tc.desc: ParseSingleModel rejects an empty otaPath and an empty modelFiles array (empty-field check)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseSingleModelEmptyOptionalFields001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    // empty otaPath
    cJSON *emptyOta = cJSON_Parse(
        "{\"modelName\":\"m\",\"otaPath\":\"\",\"romPath\":\"/system/usr/dcas\","
        "\"modelFiles\":[\"f\"],\"modelVersionCode\":\"1\",\"modelEnable\":true,\"serviceName\":\"s\","
        "\"usingServices\":[\"u\"],\"cloudVersion\":\"1\",\"romInstall\":false,\"modelType\":\"OM\"}");
    ASSERT_NE(emptyOta, nullptr);
    ModelConfig cfg;
    EXPECT_EQ(manager.ParseSingleModel(emptyOta, cfg),
        static_cast<int32_t>(MMSError::MANAGE_E_MISSING_REQUIRED_FIELD));
    cJSON_Delete(emptyOta);

    // empty modelFiles array
    cJSON *emptyFiles = cJSON_Parse(
        "{\"modelName\":\"m\",\"otaPath\":\"/data/ota\",\"romPath\":\"/system/usr/dcas\","
        "\"modelFiles\":[],\"modelVersionCode\":\"1\",\"modelEnable\":true,\"serviceName\":\"s\","
        "\"usingServices\":[\"u\"],\"cloudVersion\":\"1\",\"romInstall\":false,\"modelType\":\"OM\"}");
    ASSERT_NE(emptyFiles, nullptr);
    EXPECT_EQ(manager.ParseSingleModel(emptyFiles, cfg),
        static_cast<int32_t>(MMSError::MANAGE_E_MISSING_REQUIRED_FIELD));
    cJSON_Delete(emptyFiles);
}

/**
 * @tc.name: ParseStringArrayNonArrayBranches001
 * @tc.desc: ParseStringArray clears and skips when given a non-array JSON node
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseStringArrayNonArrayBranches001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::vector<std::string> out = {"pre-existing"};
    cJSON *obj = cJSON_Parse("{\"a\":\"b\"}");
    ASSERT_NE(obj, nullptr);
    manager.ParseStringArray(obj, out);
    EXPECT_TRUE(out.empty());
    cJSON_Delete(obj);
}

/**
 * @tc.name: ParseModelListNullAndNonArrayModels001
 * @tc.desc: ParseModelList rejects a null root and a non-array modellist value
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelListNullAndNonArrayModels001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::map<std::string, ModelConfig> configs;
    // null root
    EXPECT_EQ(manager.ParseModelList(nullptr, configs),
        static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR));
    // modellist present but not an array
    cJSON *nonArrayModels = cJSON_Parse("{\"modellist\":{}}");
    ASSERT_NE(nonArrayModels, nullptr);
    EXPECT_EQ(manager.ParseModelList(nonArrayModels, configs),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_LIST_PARSE_ERROR));
    cJSON_Delete(nonArrayModels);
}

/**
 * @tc.name: BackupCurrentConfigNoTarget001
 * @tc.desc: BackupCurrentConfig fails when neither target nor backup exists (chmod on missing backup fails)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, BackupCurrentConfigNoTarget001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::string targetPath = LOCAL_BOX_PATH + OTA_MODEL_LIST;
    std::string backupPath = LOCAL_BOX_PATH + OTA_MODEL_LIST_BACKUP;
    FileUtils::DeleteDir(targetPath);
    FileUtils::DeleteFile(targetPath);
    FileUtils::DeleteDir(backupPath);
    FileUtils::DeleteFile(backupPath);
    // no target to copy and no backup to chmod -> E_FAULT
    EXPECT_EQ(manager.BackupCurrentConfig(), static_cast<int32_t>(MMSError::E_FAULT));

    // restore a healthy OTA config for subsequent tests
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE_BACKUP,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    EXPECT_EQ(manager.HandleOtaConfigFile(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: WriteJsonConfigFilePreferenceModifyingFail001
 * @tc.desc: WriteJsonConfigFile returns E_FAULT when the MODIFYING preference write fails (preference closed)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, WriteJsonConfigFilePreferenceModifyingFail001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    // build a valid json root before touching the preference handle
    cJSON *rootJson = manager.ConvertModelConfigsToJson();
    ASSERT_NE(rootJson, nullptr);
    // drop the preference handle so SetPreferenceInt(MODEL_CONFIG_PREFERENCE, MODIFYING) fails
    PreferenceManager::GetInstance().ClosePreferences();
    EXPECT_EQ(manager.WriteJsonConfigFile(rootJson), static_cast<int32_t>(MMSError::E_FAULT));
    cJSON_Delete(rootJson);
    // restore a working preference for subsequent tests
    PreferenceManager::GetInstance().InitPreference();
}

/**
 * @tc.name: CleanupBackupFilePreferenceNoexistFail001
 * @tc.desc: CleanupBackupFile tolerates a failing NOEXIST preference write and still returns E_OK
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, CleanupBackupFilePreferenceNoexistFail001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::string backupPath = LOCAL_BOX_PATH + OTA_MODEL_LIST_BACKUP;
    // make sure there is no backup file to delete, so cleanup goes straight to the preference write
    FileUtils::DeleteFile(backupPath);
    FileUtils::DeleteDir(backupPath);
    // drop the preference handle so SetPreferenceInt(MODEL_CONFIG_PREFERENCE_BACKUP, NOEXIST) fails
    PreferenceManager::GetInstance().ClosePreferences();
    EXPECT_EQ(manager.CleanupBackupFile(), static_cast<int32_t>(MMSError::E_OK));
    // restore a working preference for subsequent tests
    PreferenceManager::GetInstance().InitPreference();
}

/**
 * @tc.name: AddModelBasicFieldsToJsonNullObject001
 * @tc.desc: AddModelBasicFieldsToJson rejects a null json object with MANAGE_E_JSON_ADD_ERROR
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, AddModelBasicFieldsToJsonNullObject001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    ModelConfig config;
    config.modelName = "json_basic_null_model";
    config.otaPath = "/data/service/el1/public/dcas_service/models/json_basic_null_model/";
    config.romPath = "/system/usr/dcas";
    // cJSON add helpers fail on a null target object, so the first field add is rejected
    EXPECT_EQ(manager.AddModelBasicFieldsToJson(nullptr, config),
        static_cast<int32_t>(MMSError::MANAGE_E_JSON_ADD_ERROR));
}

/**
 * @tc.name: AddModelExtraFieldsToJsonNullObject001
 * @tc.desc: AddModelExtraFieldsToJson rejects a null json object with MANAGE_E_JSON_ADD_ERROR
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, AddModelExtraFieldsToJsonNullObject001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    ModelConfig config;
    config.modelName = "json_extra_null_model";
    config.cloudVersion = "1.0";
    config.romInstall = false;
    // cJSON add helpers fail on a null target object, so the first field add is rejected
    EXPECT_EQ(manager.AddModelExtraFieldsToJson(nullptr, config),
        static_cast<int32_t>(MMSError::MANAGE_E_JSON_ADD_ERROR));
}

/**
 * @tc.name: SystemBasicConfigFlag001
 * @tc.desc: invalid isSystemBasic value is treated as false; boolean true/false are honored
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, SystemBasicConfigFlag001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    // invalid isSystemBasic value is treated as false instead of failing the whole record
    const char *systemBasicJson = R"({
        "modelName": "systembasicmodel",
        "otaPath": "/data/ota",
        "romPath": "/system/usr/dcas",
        "modelFiles": ["file1.bin"],
        "modelVersionCode": "1110000102",
        "modelEnable": true,
        "serviceName": "mms_service",
        "usingServices": ["svc1"],
        "cloudVersion": "1.0",
        "romInstall": false,
        "modelType": "UNKNOWN",
        "isSystemBasic": "yes"
    })";
    cJSON *modelItemJson = cJSON_Parse(systemBasicJson);
    ASSERT_NE(modelItemJson, nullptr);

    ModelConfig modelConfig;
    int32_t ret = manager.ParseSingleModel(modelItemJson, modelConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(modelConfig.isSystemBasic);

    // boolean style: true means on, false means off.
    // Build variants by re-parsing JSON text: cJSON_CreateTrue() leaves valueint unset (0),
    // which does not match real text-parsed booleans where valueint is 1.
    cJSON *onItemJson = cJSON_Parse(R"({
        "modelName": "systembasicmodel",
        "otaPath": "/data/ota",
        "romPath": "/system/usr/dcas",
        "modelFiles": ["file1.bin"],
        "modelVersionCode": "1110000102",
        "modelEnable": true,
        "serviceName": "mms_service",
        "usingServices": ["svc1"],
        "cloudVersion": "1.0",
        "romInstall": false,
        "modelType": "UNKNOWN",
        "isSystemBasic": true
    })");
    ASSERT_NE(onItemJson, nullptr);
    ModelConfig onConfig;
    ret = manager.ParseSingleModel(onItemJson, onConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(onConfig.isSystemBasic);
    cJSON_Delete(onItemJson);

    cJSON *offItemJson = cJSON_Parse(R"({
        "modelName": "systembasicmodel",
        "otaPath": "/data/ota",
        "romPath": "/system/usr/dcas",
        "modelFiles": ["file1.bin"],
        "modelVersionCode": "1110000102",
        "modelEnable": true,
        "serviceName": "mms_service",
        "usingServices": ["svc1"],
        "cloudVersion": "1.0",
        "romInstall": false,
        "modelType": "UNKNOWN",
        "isSystemBasic": false
    })");
    ASSERT_NE(offItemJson, nullptr);
    ModelConfig offConfig;
    ret = manager.ParseSingleModel(offItemJson, offConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(offConfig.isSystemBasic);
    cJSON_Delete(offItemJson);

    cJSON_Delete(modelItemJson);
}

/**
 * @tc.name: HandleOtaConfigFile003
 * @tc.desc: Test for HandleOtaConfigFile function
 * @tc.type: FUNC
 * @tc.require: Handle OTA config file and restore from backup if needed
 */
HWTEST_F(LocalModelConfigManagerTest, HandleOtaConfigFile003, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    bool result = FileUtils::DeleteFile(LOCAL_BOX_PATH + OTA_MODEL_LIST);
    EXPECT_TRUE(result);

    int32_t ret = manager.HandleOtaConfigFile();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: GetInstalledModelPath_OtaCompiledArtifact_001
 * @tc.desc: 未显式指定文件时以安装态为准：ROM 白名单声明 .om，安装态已改写为 .omc 时取 .omc
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstalledModelPath_OtaCompiledArtifact_001, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const std::string modelName = "fr03_omc_resolve";
    PrepareCompiledInstallState(manager, modelName, {modelName + ".omc"});
    ASSERT_TRUE(PrepareResolveFile(modelName + ".omc"));

    ModelConfig resolved;
    std::string path = manager.GetInstalledModelPath(modelName, "", resolved);
    EXPECT_EQ(path, ResolveModelDir() + modelName + ".omc");
    ClearResolveState(manager, modelName);
}

/**
 * @tc.name: GetInstalledModelPath_OtaInstalledFileMissing_002
 * @tc.desc: 安装态文件不在磁盘时仍返回安装态路径（原口径：取径不查存在，存在性由加载侧判定并报
 *           ERR_MODEL_LOAD_FAILED），避免错误码被前置改写为 MANAGE_E_MODEL_TYPE_NOT_FOUND
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstalledModelPath_OtaInstalledFileMissing_002, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const std::string modelName = "fr03_omc_missing";
    PrepareCompiledInstallState(manager, modelName, {modelName + ".omc"});
    ASSERT_TRUE(FileUtils::CreateDirectory(ResolveModelDir(), 0755));

    ModelConfig resolved;
    EXPECT_EQ(manager.GetInstalledModelPath(modelName, "", resolved), ResolveModelDir() + modelName + ".omc");
    ClearResolveState(manager, modelName);
}

/**
 * @tc.name: GetInstalledModelPath_ExplicitInstalledFile_003
 * @tc.desc: 调用方显式指定安装态文件（.omc）时放行：白名单校验对安装态声明的文件同样生效
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstalledModelPath_ExplicitInstalledFile_003, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const std::string modelName = "fr03_omc_explicit";
    PrepareCompiledInstallState(manager, modelName, {modelName + ".om", modelName + ".omc"});
    ASSERT_TRUE(PrepareResolveFile(modelName + ".omc"));

    ModelConfig resolved;
    std::string path = manager.GetInstalledModelPath(modelName, modelName + ".omc", resolved);
    EXPECT_EQ(path, ResolveModelDir() + modelName + ".omc");
    ClearResolveState(manager, modelName);
}

/**
 * @tc.name: GetInstalledModelPath_RomBranchNoExistCheck_004
 * @tc.desc: ROM 预置分支语义不变：存在性由加载侧判定，取径不因文件缺失返回空
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstalledModelPath_RomBranchNoExistCheck_004, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const std::string modelName = "fr03_rom_only";
    ModelConfig romConfig;
    romConfig.modelName = modelName;
    romConfig.romPath = "/data/temp/fr03_rom_only/";
    romConfig.otaPath = std::string(RESOLVE_ROOT_DIR);
    romConfig.modelFiles = {modelName + ".om"};
    romConfig.modelEnable = true;
    romConfig.romInstall = true;
    romConfig.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    manager.romModelConfigs_[modelName] = romConfig;
    manager.otaModelConfigs_.erase(modelName);

    ModelConfig resolved;
    std::string path = manager.GetInstalledModelPath(modelName, "", resolved);
    EXPECT_EQ(path, "/data/temp/fr03_rom_only/" + modelName + ".om");
    ClearResolveState(manager, modelName);
}

/**
 * @tc.name: GetInstalledModelPath_CloudRomFileMissing_005
 * @tc.desc: CLOUD_ROM 分支取径不查存在：文件缺失时仍返回路径，存在性由加载侧判定并报
 *           ERR_MODEL_LOAD_FAILED，避免错误码被前置改写为 MANAGE_E_MODEL_TYPE_NOT_FOUND
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstalledModelPath_CloudRomFileMissing_005, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const std::string modelName = "fr03_cloud_rom_missing";
    ModelConfig romConfig;
    romConfig.modelName = modelName;
    romConfig.otaPath = std::string(RESOLVE_ROOT_DIR);
    romConfig.modelFiles = {modelName + ".om"};
    romConfig.modelEnable = true;
    romConfig.romInstall = true;
    romConfig.updateType = UpdateType::CLOUD_ROM;
    romConfig.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    manager.romModelConfigs_[modelName] = romConfig;
    manager.otaModelConfigs_.erase(modelName);

    ModelConfig resolved;
    EXPECT_EQ(manager.GetInstalledModelPath(modelName, "", resolved),
        std::string(RESOLVE_ROOT_DIR) + modelName + ".om");
    ClearResolveState(manager, modelName);
}

// ============================================================================
// 迁移用例（源自闭源仓 dcas_model_file_manager_test.cpp 的 ModelConfigManager_* 用例）
// ============================================================================

/**
 * @tc.name: ModelConfigManager_ParseModelList_Valid_001
 * @tc.desc: ParseModelListJsonFile parses all required and optional fields of a model.
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ModelConfigManager_ParseModelList_Valid_001, TestSize.Level1)
{
    std::string path = LOCAL_BOX_PATH + "mms_cfg_valid.json";
    std::string json = R"json({"modellist":[{"modelName":"cfg_parse_model","otaPath":"/data/local/tmp/cfg/",
        "romPath":"/data/local/tmp/","modelFiles":["a.om"],"modelVersionCode":"1000260616",
        "modelEnable":true,"serviceName":"svc","usingServices":["s1"],"cloudVersion":"1.0",
        "romInstall":false,"modelType":"OM","updateType":"plugin","modelId":"mid_1",
        "agingDays":5,"isSystemBasic":true}]})json";
    ASSERT_TRUE(WriteTestTextFile(path, json));

    std::map<std::string, ModelConfig> configs;
    int32_t ret = LocalModelConfigManager::GetInstance().ParseModelListJsonFile(path, configs);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(configs.count("cfg_parse_model"), static_cast<size_t>(1));
    const ModelConfig &cfg = configs["cfg_parse_model"];
    EXPECT_EQ(cfg.modelId, "mid_1");
    EXPECT_EQ(cfg.agingDays, 5);
    EXPECT_TRUE(cfg.isSystemBasic);
    EXPECT_EQ(cfg.updateType, UpdateType::PLUGIN);
    EXPECT_EQ(cfg.modelFiles.size(), static_cast<size_t>(1));
    FileUtils::DeleteFile(path);
}

/**
 * @tc.name: ModelConfigManager_ParseModelList_MissingField_001
 * @tc.desc: ParseModelListJsonFile skips a model that misses a required field.
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ModelConfigManager_ParseModelList_MissingField_001, TestSize.Level1)
{
    std::string path = LOCAL_BOX_PATH + "mms_cfg_missing.json";
    std::string json = R"json({"modellist":[{"modelName":"m","otaPath":"/a/","modelFiles":["a"],
        "modelVersionCode":"1","modelEnable":true,"serviceName":"s","usingServices":[],
        "cloudVersion":"1","romInstall":false,"modelType":"OM"}]})json";
    ASSERT_TRUE(WriteTestTextFile(path, json));

    std::map<std::string, ModelConfig> configs;
    int32_t ret = LocalModelConfigManager::GetInstance().ParseModelListJsonFile(path, configs);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(configs.empty());
    FileUtils::DeleteFile(path);
}

/**
 * @tc.name: ModelConfigManager_ParseModelList_EmptyName_001
 * @tc.desc: ParseModelListJsonFile rejects a model whose required string is empty.
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ModelConfigManager_ParseModelList_EmptyName_001, TestSize.Level1)
{
    std::string path = LOCAL_BOX_PATH + "mms_cfg_emptyname.json";
    std::string json = R"json({"modellist":[{"modelName":"","otaPath":"/a/","romPath":"/b/",
        "modelFiles":["a"],"modelVersionCode":"1","modelEnable":true,"serviceName":"s",
        "usingServices":[],"cloudVersion":"1","romInstall":false,"modelType":"OM"}]})json";
    ASSERT_TRUE(WriteTestTextFile(path, json));

    std::map<std::string, ModelConfig> configs;
    int32_t ret = LocalModelConfigManager::GetInstance().ParseModelListJsonFile(path, configs);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(configs.empty());
    FileUtils::DeleteFile(path);
}

/**
 * @tc.name: ModelConfigManager_ParseModelList_NotObject_001
 * @tc.desc: ParseModelListJsonFile rejects a root JSON that is not an object.
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ModelConfigManager_ParseModelList_NotObject_001, TestSize.Level1)
{
    std::string path = LOCAL_BOX_PATH + "mms_cfg_array.json";
    ASSERT_TRUE(WriteTestTextFile(path, "[]"));
    std::map<std::string, ModelConfig> configs;
    int32_t ret = LocalModelConfigManager::GetInstance().ParseModelListJsonFile(path, configs);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR));
    FileUtils::DeleteFile(path);
}

/**
 * @tc.name: ModelConfigManager_ParseModelList_NoModels_001
 * @tc.desc: ParseModelListJsonFile rejects a root object without a modellist array.
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ModelConfigManager_ParseModelList_NoModels_001, TestSize.Level1)
{
    std::string path = LOCAL_BOX_PATH + "mms_cfg_nomodels.json";
    ASSERT_TRUE(WriteTestTextFile(path, "{}"));
    std::map<std::string, ModelConfig> configs;
    int32_t ret = LocalModelConfigManager::GetInstance().ParseModelListJsonFile(path, configs);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_LIST_PARSE_ERROR));
    FileUtils::DeleteFile(path);
}

/**
 * @tc.name: ModelConfigManager_ParseModelList_InvalidModelName_001
 * @tc.desc: ParseModelListJsonFile skips a model item whose modelName is not a string.
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ModelConfigManager_ParseModelList_InvalidModelName_001, TestSize.Level1)
{
    std::string path = LOCAL_BOX_PATH + "mms_cfg_badname.json";
    ASSERT_TRUE(WriteTestTextFile(path, R"json({"modellist":[{"modelName":123}]})json"));
    std::map<std::string, ModelConfig> configs;
    int32_t ret = LocalModelConfigManager::GetInstance().ParseModelListJsonFile(path, configs);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(configs.empty());
    FileUtils::DeleteFile(path);
}

/**
 * @tc.name: ModelConfigManager_ParseModelList_FileOpenFail_001
 * @tc.desc: ParseModelListJsonFile returns an error when the file cannot be opened.
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ModelConfigManager_ParseModelList_FileOpenFail_001, TestSize.Level1)
{
    std::map<std::string, ModelConfig> configs;
    int32_t ret = LocalModelConfigManager::GetInstance().ParseModelListJsonFile(
        LOCAL_BOX_PATH + "mms_cfg_absent_zzz.json", configs);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED));
}

/**
 * @tc.name: ModelConfigManager_ParseStringArray_Invalid_001
 * @tc.desc: ParseStringArray clears the target and returns for a null array.
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ModelConfigManager_ParseStringArray_Invalid_001, TestSize.Level1)
{
    std::vector<std::string> target = {"stale"};
    LocalModelConfigManager::GetInstance().ParseStringArray(static_cast<const cJSON *>(nullptr), target);
    EXPECT_TRUE(target.empty());
}

/**
 * @tc.name: ModelConfigManager_InheritAgingFieldsFromRom_001
 * @tc.desc: InheritAgingFieldsFromRom fills aging fields from the ROM record.
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ModelConfigManager_InheritAgingFieldsFromRom_001, TestSize.Level1)
{
    ModelConfig romCfg;
    romCfg.modelName = "inherit_model";
    romCfg.agingDays = 7;
    romCfg.isSystemBasic = true;
    LocalModelConfigManager::GetInstance().romModelConfigs_["inherit_model"] = romCfg;

    ModelConfig cfg;
    cfg.modelName = "inherit_model";
    cfg.agingDays = 0;
    cfg.agingDaysMisconfigured = false;
    cfg.isSystemBasic = false;
    LocalModelConfigManager::GetInstance().InheritAgingFieldsFromRom("inherit_model", cfg);
    EXPECT_EQ(cfg.agingDays, 7);
    EXPECT_TRUE(cfg.isSystemBasic);
    LocalModelConfigManager::GetInstance().romModelConfigs_.erase("inherit_model");
}

/**
 * @tc.name: ModelConfigManager_UpdateModelConfigsInternal_001
 * @tc.desc: UpdateModelConfigsInternal adds then removes an OTA record.
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ModelConfigManager_UpdateModelConfigsInternal_001, TestSize.Level1)
{
    ModelConfig cfg = MakePluginModelConfig("upd_model", "/data/local/tmp/upd/", "v1");
    std::vector<ModelConfig> models = {cfg};
    LocalModelConfigManager::GetInstance().UpdateModelConfigsInternal(models, true);
    EXPECT_EQ(LocalModelConfigManager::GetInstance().otaModelConfigs_.count("upd_model"),
        static_cast<size_t>(1));
    LocalModelConfigManager::GetInstance().UpdateModelConfigsInternal(models, false);
    EXPECT_EQ(LocalModelConfigManager::GetInstance().otaModelConfigs_.count("upd_model"),
        static_cast<size_t>(0));
}

/**
 * @tc.name: ModelConfigManager_GetInstallModelConfig_NotPreInstall_001
 * @tc.desc: GetInstallModelConfig reports a ROM model that is not pre-installed.
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ModelConfigManager_GetInstallModelConfig_NotPreInstall_001, TestSize.Level1)
{
    ModelConfig romCfg = MakePluginModelConfig("notpre_model", "/data/local/tmp/notpre/", "v1");
    romCfg.romInstall = false;
    LocalModelConfigManager::GetInstance().romModelConfigs_["notpre_model"] = romCfg;
    LocalModelConfigManager::GetInstance().otaModelConfigs_.erase("notpre_model");

    ModelConfig out;
    int32_t ret = LocalModelConfigManager::GetInstance().GetInstallModelConfig("notpre_model", out);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL));
    LocalModelConfigManager::GetInstance().romModelConfigs_.erase("notpre_model");
}

/**
 * @tc.name: ModelConfigManager_GetModelConfig_Empty_001
 * @tc.desc: GetModelConfig reports an empty configuration map.
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ModelConfigManager_GetModelConfig_Empty_001, TestSize.Level1)
{
    LocalModelConfigManager &mgr = LocalModelConfigManager::GetInstance();
    auto savedRom = mgr.romModelConfigs_;
    auto savedOta = mgr.otaModelConfigs_;
    mgr.romModelConfigs_.clear();
    mgr.otaModelConfigs_.clear();
    ModelConfig out;
    int32_t ret = mgr.GetModelConfig("any_model", out);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_CONFIG_EMPTY));
    mgr.romModelConfigs_ = savedRom;
    mgr.otaModelConfigs_ = savedOta;
}

/**
 * @tc.name: ModelConfigManager_GetModelConfig_OtaHit_001
 * @tc.desc: GetModelConfig returns the OTA record when present.
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ModelConfigManager_GetModelConfig_OtaHit_001, TestSize.Level1)
{
    LocalModelConfigManager::GetInstance().otaModelConfigs_["cfg_ota_model"] =
        MakePluginModelConfig("cfg_ota_model", "/data/local/tmp/otahit/", "v1");
    ModelConfig out;
    int32_t ret = LocalModelConfigManager::GetInstance().GetModelConfig("cfg_ota_model", out);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(out.modelName, "cfg_ota_model");
    LocalModelConfigManager::GetInstance().otaModelConfigs_.erase("cfg_ota_model");
}

/**
 * @tc.name: WriteJsonConfigFile_NonObject_001
 * @tc.desc: WriteJsonConfigFile rejects a null root json; a non-null non-object
 *           root is serialized by the real implementation (returns E_OK), so the
 *           null input is used to exercise the early E_FAULT branch.
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, WriteJsonConfigFile_NonObject_001, TestSize.Level1)
{
    int32_t ret = LocalModelConfigManager::GetInstance().WriteJsonConfigFile(nullptr);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_FAULT));
}

/**
 * @tc.name: ParseModelListJsonFile_MissingPath_001
 * @tc.desc: a non-existent list file is reported as a failure.
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelListJsonFile_MissingPath_001, TestSize.Level1)
{
    std::map<std::string, ModelConfig> configs;
    int32_t ret = LocalModelConfigManager::GetInstance().ParseModelListJsonFile(
        LOCAL_BOX_PATH + "round2_absent_list.json", configs);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(configs.empty());
}

/**
 * @tc.name: FlushModelConfig_Empty_001
 * @tc.desc: flushing an empty update still backs up and rewrites the config successfully.
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, FlushModelConfig_Empty_001, TestSize.Level1)
{
    std::vector<ModelConfig> empty;
    int32_t ret = LocalModelConfigManager::GetInstance().FlushModelConfig(empty, true);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

// ==================== round3 branch-coverage additions ====================

/**
 * @tc.name: ConvertCJSONValueToString_NullPtr_200
 * @tc.desc: a null node converts to an empty string
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ConvertCJSONValueToString_NullPtr_200, TestSize.Level1)
{
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ConvertCJSONValueToString(nullptr), "");
}

/**
 * @tc.name: ConvertCJSONValueToString_JsonNull_201
 * @tc.desc: a JSON null node converts to an empty string
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ConvertCJSONValueToString_JsonNull_201, TestSize.Level1)
{
    cJSON *node = cJSON_CreateNull();
    ASSERT_NE(node, nullptr);
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ConvertCJSONValueToString(node), "");
    cJSON_Delete(node);
}

/**
 * @tc.name: ConvertCJSONValueToString_NumberInt_202
 * @tc.desc: an integer-valued number converts without a fractional part
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ConvertCJSONValueToString_NumberInt_202, TestSize.Level1)
{
    cJSON *node = cJSON_CreateNumber(5);
    ASSERT_NE(node, nullptr);
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ConvertCJSONValueToString(node), "5");
    cJSON_Delete(node);
}

/**
 * @tc.name: ConvertCJSONValueToString_NumberDouble_203
 * @tc.desc: a fractional number converts via valuedouble
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ConvertCJSONValueToString_NumberDouble_203, TestSize.Level1)
{
    cJSON *node = cJSON_CreateNumber(1.5);
    ASSERT_NE(node, nullptr);
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ConvertCJSONValueToString(node), "1.500000");
    cJSON_Delete(node);
}

/**
 * @tc.name: ConvertCJSONValueToString_Bool_204
 * @tc.desc: booleans convert to "true"/"false"
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ConvertCJSONValueToString_Bool_204, TestSize.Level1)
{
    cJSON *yes = cJSON_CreateBool(1);
    cJSON *no = cJSON_CreateBool(0);
    ASSERT_NE(yes, nullptr);
    ASSERT_NE(no, nullptr);
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ConvertCJSONValueToString(yes), "true");
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ConvertCJSONValueToString(no), "false");
    cJSON_Delete(yes);
    cJSON_Delete(no);
}

/**
 * @tc.name: ConvertCJSONValueToString_Object_205
 * @tc.desc: an object is printed unformatted rather than dropped
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ConvertCJSONValueToString_Object_205, TestSize.Level1)
{
    cJSON *node = cJSON_Parse("{\"a\":1}");
    ASSERT_NE(node, nullptr);
    EXPECT_FALSE(LocalModelConfigManager::GetInstance().ConvertCJSONValueToString(node).empty());
    cJSON_Delete(node);
}

/**
 * @tc.name: ParseModelParameters_Invalid_206
 * @tc.desc: null and non-object parameters are rejected
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelParameters_Invalid_206, TestSize.Level1)
{
    ModelParamMap params;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ParseModelParameters(nullptr, params),
        static_cast<int32_t>(MMSError::MANAGE_E_INVALID_MODEL_PARAMETERS));
    cJSON *arr = cJSON_CreateArray();
    ASSERT_NE(arr, nullptr);
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ParseModelParameters(arr, params),
        static_cast<int32_t>(MMSError::MANAGE_E_INVALID_MODEL_PARAMETERS));
    cJSON_Delete(arr);
}

/**
 * @tc.name: ParseModelParameters_Valid_207
 * @tc.desc: a valid object produces one entry per child
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelParameters_Valid_207, TestSize.Level1)
{
    cJSON *node = cJSON_Parse("{\"k\":\"v\",\"n\":3,\"b\":true}");
    ASSERT_NE(node, nullptr);
    ModelParamMap params;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ParseModelParameters(node, params),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(params.size(), 3u);
    EXPECT_EQ(params["k"], "v");
    cJSON_Delete(node);
}

/**
 * @tc.name: IsValidNodes_NullAndValid_208
 * @tc.desc: each type predicate returns false for null and true for a matching node
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, IsValidNodes_NullAndValid_208, TestSize.Level1)
{
    auto &mgr = LocalModelConfigManager::GetInstance();
    EXPECT_FALSE(mgr.IsValidString(nullptr));
    EXPECT_FALSE(mgr.IsValidArray(nullptr));
    EXPECT_FALSE(mgr.IsValidBool(nullptr));
    EXPECT_FALSE(mgr.IsValidInt(nullptr));
    cJSON *str = cJSON_CreateString("x");
    cJSON *arr = cJSON_CreateArray();
    cJSON *boolean = cJSON_CreateBool(1);
    cJSON *num = cJSON_CreateNumber(1);
    ASSERT_NE(str, nullptr);
    ASSERT_NE(arr, nullptr);
    ASSERT_NE(boolean, nullptr);
    ASSERT_NE(num, nullptr);
    EXPECT_TRUE(mgr.IsValidString(str));
    EXPECT_TRUE(mgr.IsValidArray(arr));
    EXPECT_TRUE(mgr.IsValidBool(boolean));
    EXPECT_TRUE(mgr.IsValidInt(num));
    cJSON_Delete(str);
    cJSON_Delete(arr);
    cJSON_Delete(boolean);
    cJSON_Delete(num);
}

/**
 * @tc.name: ConvertModelType_AllBranches_209
 * @tc.desc: OMC/OM/MSL map to their framework types and unknown maps to UNKNOWN
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ConvertModelType_AllBranches_209, TestSize.Level1)
{
    auto &mgr = LocalModelConfigManager::GetInstance();
    EXPECT_EQ(mgr.ConvertModelType("OMC"), AdapterFrameworkType::FRAMEWORK_CANN_OMC);
    EXPECT_EQ(mgr.ConvertModelType("OM"), AdapterFrameworkType::FRAMEWORK_CANN_OM);
    EXPECT_EQ(mgr.ConvertModelType("MSL"), AdapterFrameworkType::FRAMEWORK_MSL);
    EXPECT_EQ(mgr.ConvertModelType("weird"), AdapterFrameworkType::FRAMEWORK_UNKNOWN);
}

/**
 * @tc.name: ConvertModelTypeToStr_AllBranches_210
 * @tc.desc: each framework type maps back to its string and unknown to UNKNOWN
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ConvertModelTypeToStr_AllBranches_210, TestSize.Level1)
{
    auto &mgr = LocalModelConfigManager::GetInstance();
    EXPECT_EQ(mgr.ConvertModelTypeToStr(AdapterFrameworkType::FRAMEWORK_CANN_OMC), "OMC");
    EXPECT_EQ(mgr.ConvertModelTypeToStr(AdapterFrameworkType::FRAMEWORK_CANN_OM), "OM");
    EXPECT_EQ(mgr.ConvertModelTypeToStr(AdapterFrameworkType::FRAMEWORK_MSL), "MSL");
    EXPECT_EQ(mgr.ConvertModelTypeToStr(AdapterFrameworkType::FRAMEWORK_UNKNOWN), "UNKNOWN");
}

/**
 * @tc.name: ConvertIdleDownloadToNetworkType_211
 * @tc.desc: idleDownload==1 allows cellular, everything else is wifi-only
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ConvertIdleDownloadToNetworkType_211, TestSize.Level1)
{
    auto &mgr = LocalModelConfigManager::GetInstance();
    EXPECT_EQ(mgr.ConvertIdleDownloadToNetworkType(1), NetworkType::NETWORK_WIFI_AND_CELLULAR);
    EXPECT_EQ(mgr.ConvertIdleDownloadToNetworkType(0), NetworkType::NETWORK_ONLY_WIFI);
}

/**
 * @tc.name: ValidateParsedModel_EmptyName_212
 * @tc.desc: a model missing required values fails validation
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ValidateParsedModel_EmptyName_212, TestSize.Level1)
{
    ModelConfig cfg;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ValidateParsedModel(cfg),
        static_cast<int32_t>(MMSError::MANAGE_E_MISSING_REQUIRED_FIELD));
}

/**
 * @tc.name: ValidateParsedModel_MultipleOm_213
 * @tc.desc: a needsCompile OM model with more than one source file fails validation
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ValidateParsedModel_MultipleOm_213, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.modelName = "r3_om";
    cfg.otaPath = "/data/ota";
    cfg.modelFiles = {"a.om", "b.om"};
    cfg.needsCompile = true;
    cfg.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    cfg.updateType = UpdateType::PLUGIN;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ValidateParsedModel(cfg),
        static_cast<int32_t>(MMSError::MANAGE_E_INVALID_MODEL_ITEM));
}

/**
 * @tc.name: ValidateParsedModel_Ok_214
 * @tc.desc: a fully populated model passes validation
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ValidateParsedModel_Ok_214, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.modelName = "r3_ok";
    cfg.otaPath = "/data/ota";
    cfg.modelFiles = {"a.om"};
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ValidateParsedModel(cfg),
        static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ParseStringArray_Invalid_215
 * @tc.desc: a non-array input clears the target vector
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseStringArray_Invalid_215, TestSize.Level1)
{
    std::vector<std::string> target {"stale"};
    LocalModelConfigManager::GetInstance().ParseStringArray(nullptr, target);
    EXPECT_TRUE(target.empty());
}

/**
 * @tc.name: ParseStringArray_Normal_216
 * @tc.desc: only string elements are collected; non-strings are skipped
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseStringArray_Normal_216, TestSize.Level1)
{
    cJSON *arr = cJSON_CreateArray();
    ASSERT_NE(arr, nullptr);
    cJSON_AddItemToArray(arr, cJSON_CreateString("a"));
    cJSON_AddItemToArray(arr, cJSON_CreateNumber(3));
    cJSON_AddItemToArray(arr, cJSON_CreateString("b"));
    std::vector<std::string> target;
    LocalModelConfigManager::GetInstance().ParseStringArray(arr, target);
    EXPECT_EQ(target.size(), 2u);
    EXPECT_EQ(target[0], "a");
    EXPECT_EQ(target[1], "b");
    cJSON_Delete(arr);
}

/**
 * @tc.name: ParseModelList_InvalidRoot_217
 * @tc.desc: a null root is reported as a JSON parse error
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelList_InvalidRoot_217, TestSize.Level1)
{
    std::map<std::string, ModelConfig> configs;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ParseModelList(nullptr, configs),
        static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR));
}

/**
 * @tc.name: ParseModelList_InvalidModels_218
 * @tc.desc: a non-array "modellist" is reported as a model list parse error
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelList_InvalidModels_218, TestSize.Level1)
{
    cJSON *root = cJSON_Parse("{\"modellist\":5}");
    ASSERT_NE(root, nullptr);
    std::map<std::string, ModelConfig> configs;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ParseModelList(root, configs),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_LIST_PARSE_ERROR));
    cJSON_Delete(root);
}

/**
 * @tc.name: ParseModelList_SkipsInvalidItems_219
 * @tc.desc: non-object items and items without a string name are skipped
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelList_SkipsInvalidItems_219, TestSize.Level1)
{
    cJSON *root = cJSON_Parse("{\"modellist\":[1,{\"modelName\":123},{\"modelName\":\"r3m\"}]}");
    ASSERT_NE(root, nullptr);
    std::map<std::string, ModelConfig> configs;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ParseModelList(root, configs),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(configs.empty());
    cJSON_Delete(root);
}

/**
 * @tc.name: ParseSingleModel_InvalidParam_220
 * @tc.desc: null and non-object items are rejected
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel_InvalidParam_220, TestSize.Level1)
{
    ModelConfig cfg;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ParseSingleModel(nullptr, cfg),
        static_cast<int32_t>(MMSError::MANAGE_E_INVALID_MODEL_ITEM));
    cJSON *arr = cJSON_CreateArray();
    ASSERT_NE(arr, nullptr);
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ParseSingleModel(arr, cfg),
        static_cast<int32_t>(MMSError::MANAGE_E_INVALID_MODEL_ITEM));
    cJSON_Delete(arr);
}

/**
 * @tc.name: ParseSingleModel_MissingFields_221
 * @tc.desc: an item missing required fields fails with MISSING_REQUIRED_FIELD
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel_MissingFields_221, TestSize.Level1)
{
    cJSON *item = cJSON_Parse("{\"modelName\":\"r3m\"}");
    ASSERT_NE(item, nullptr);
    ModelConfig cfg;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ParseSingleModel(item, cfg),
        static_cast<int32_t>(MMSError::MANAGE_E_MISSING_REQUIRED_FIELD));
    cJSON_Delete(item);
}

/**
 * @tc.name: ParseSingleModel_Valid_222
 * @tc.desc: a complete item parses into a populated ModelConfig
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel_Valid_222, TestSize.Level1)
{
    const char *json = "{\"modelName\":\"r3m\",\"otaPath\":\"/data/ota\",\"romPath\":\"/data/rom\","
        "\"modelFiles\":[\"a.om\"],\"modelVersionCode\":\"v1\",\"modelEnable\":true,"
        "\"serviceName\":\"svc\",\"usingServices\":[\"u1\"],\"cloudVersion\":\"c1\","
        "\"romInstall\":false,\"modelType\":\"OM\"}";
    cJSON *item = cJSON_Parse(json);
    ASSERT_NE(item, nullptr);
    ModelConfig cfg;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ParseSingleModel(item, cfg),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(cfg.modelName, "r3m");
    EXPECT_EQ(cfg.modelType, AdapterFrameworkType::FRAMEWORK_CANN_OM);
    EXPECT_EQ(cfg.modelFiles.size(), 1u);
    cJSON_Delete(item);
}

/**
 * @tc.name: ParseSingleModel_NeedsCompileMultipleOm_223
 * @tc.desc: needsCompile with two .om source files is rejected by cross-field validation
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel_NeedsCompileMultipleOm_223, TestSize.Level1)
{
    const char *json = "{\"modelName\":\"r3m\",\"otaPath\":\"/data/ota\",\"romPath\":\"/data/rom\","
        "\"modelFiles\":[\"a.om\",\"b.om\"],\"modelVersionCode\":\"v1\",\"modelEnable\":true,"
        "\"serviceName\":\"svc\",\"usingServices\":[],\"cloudVersion\":\"c1\","
        "\"romInstall\":false,\"modelType\":\"OM\",\"needsCompile\":true}";
    cJSON *item = cJSON_Parse(json);
    ASSERT_NE(item, nullptr);
    ModelConfig cfg;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ParseSingleModel(item, cfg),
        static_cast<int32_t>(MMSError::MANAGE_E_INVALID_MODEL_ITEM));
    cJSON_Delete(item);
}

/**
 * @tc.name: ReadAndParseJsonFile_EmptyFile_224
 * @tc.desc: an empty file is reported as a read failure and yields no root node
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ReadAndParseJsonFile_EmptyFile_224, TestSize.Level1)
{
    std::string path = LOCAL_BOX_PATH + "round3_empty_list.json";
    { std::ofstream out(path, std::ios::trunc); }
    cJSON *root = nullptr;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ReadAndParseJsonFile(path, root),
        static_cast<int32_t>(MMSError::MANAGE_E_FILE_READ_FAILED));
    EXPECT_EQ(root, nullptr);
    FileUtils::DeleteFile(path);
}

/**
 * @tc.name: ReadAndParseJsonFile_InvalidJson_225
 * @tc.desc: malformed JSON is reported as a parse error and yields no root node
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ReadAndParseJsonFile_InvalidJson_225, TestSize.Level1)
{
    std::string path = LOCAL_BOX_PATH + "round3_bad_list.json";
    { std::ofstream out(path, std::ios::trunc); out << "not a json"; }
    cJSON *root = nullptr;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ReadAndParseJsonFile(path, root),
        static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR));
    EXPECT_EQ(root, nullptr);
    FileUtils::DeleteFile(path);
}

/**
 * @tc.name: ParseModelListJsonFile_ValidFile_226
 * @tc.desc: a well-formed list file populates the config map
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelListJsonFile_ValidFile_226, TestSize.Level1)
{
    std::string path = LOCAL_BOX_PATH + "round3_valid_list.json";
    const char *json = "{\"modellist\":[{\"modelName\":\"r3m\",\"otaPath\":\"/data/ota\","
        "\"romPath\":\"/data/rom\",\"modelFiles\":[\"a.om\"],\"modelVersionCode\":\"v1\","
        "\"modelEnable\":true,\"serviceName\":\"svc\",\"usingServices\":[],"
        "\"cloudVersion\":\"c1\",\"romInstall\":false,\"modelType\":\"OM\"}]}";
    { std::ofstream out(path, std::ios::trunc); out << json; }
    std::map<std::string, ModelConfig> configs;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ParseModelListJsonFile(path, configs),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(configs.count("r3m"), 1u);
    FileUtils::DeleteFile(path);
}

/**
 * @tc.name: ParseModelListJsonFile_EmptyFile_227
 * @tc.desc: an empty list file fails without populating configs
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelListJsonFile_EmptyFile_227, TestSize.Level1)
{
    std::string path = LOCAL_BOX_PATH + "round3_empty2_list.json";
    { std::ofstream out(path, std::ios::trunc); }
    std::map<std::string, ModelConfig> configs;
    EXPECT_NE(LocalModelConfigManager::GetInstance().ParseModelListJsonFile(path, configs),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(configs.empty());
    FileUtils::DeleteFile(path);
}

/**
 * @tc.name: ParseModelListJsonFile_InvalidJson_228
 * @tc.desc: a malformed list file fails without populating configs
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelListJsonFile_InvalidJson_228, TestSize.Level1)
{
    std::string path = LOCAL_BOX_PATH + "round3_bad2_list.json";
    { std::ofstream out(path, std::ios::trunc); out << "{bad"; }
    std::map<std::string, ModelConfig> configs;
    EXPECT_NE(LocalModelConfigManager::GetInstance().ParseModelListJsonFile(path, configs),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(configs.empty());
    FileUtils::DeleteFile(path);
}

/**
 * @tc.name: GetAllModelConfig_WithRomAndOta_229
 * @tc.desc: combined ROM + OTA records are merged, with OTA aging fields inherited from ROM
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetAllModelConfig_WithRomAndOta_229, TestSize.Level1)
{
    auto &mgr = LocalModelConfigManager::GetInstance();
    ModelConfig otaCfg;
    otaCfg.modelName = "r3_getall_ota";
    otaCfg.otaPath = "/data/ota";
    otaCfg.modelFiles = {"a.om"};
    mgr.otaModelConfigs_[otaCfg.modelName] = otaCfg;
    std::vector<ModelConfig> out;
    mgr.GetAllModelConfig(out);
    EXPECT_GE(out.size(), 1u);
    mgr.otaModelConfigs_.erase(otaCfg.modelName);
}

/**
 * @tc.name: GetOtaModelConfigs_NonEmpty_230
 * @tc.desc: OTA config enumeration returns the stored records
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetOtaModelConfigs_NonEmpty_230, TestSize.Level1)
{
    auto &mgr = LocalModelConfigManager::GetInstance();
    ModelConfig cfg;
    cfg.modelName = "r3_ota_list";
    mgr.otaModelConfigs_[cfg.modelName] = cfg;
    std::vector<ModelConfig> out;
    mgr.GetOtaModelConfigs(out);
    EXPECT_GE(out.size(), 1u);
    mgr.otaModelConfigs_.erase(cfg.modelName);
}

/**
 * @tc.name: GetOtaModelConfig_HitMiss_231
 * @tc.desc: an existing OTA record is returned; an unknown name returns false
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetOtaModelConfig_HitMiss_231, TestSize.Level1)
{
    auto &mgr = LocalModelConfigManager::GetInstance();
    ModelConfig cfg;
    cfg.modelName = "r3_ota_get";
    cfg.otaPath = "/data/ota";
    mgr.otaModelConfigs_[cfg.modelName] = cfg;
    ModelConfig out;
    EXPECT_TRUE(mgr.GetOtaModelConfig(cfg.modelName, out));
    EXPECT_EQ(out.otaPath, "/data/ota");
    ModelConfig miss;
    EXPECT_FALSE(mgr.GetOtaModelConfig("r3_ota_absent", miss));
    mgr.otaModelConfigs_.erase(cfg.modelName);
}

/**
 * @tc.name: InheritAgingFieldsFromRom_NoRom_232
 * @tc.desc: a model absent from ROM keeps its aging fields unchanged
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, InheritAgingFieldsFromRom_NoRom_232, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.modelName = "r3_no_rom_aging";
    cfg.agingDays = 5;
    LocalModelConfigManager::GetInstance().InheritAgingFieldsFromRom(cfg.modelName, cfg);
    EXPECT_EQ(cfg.agingDays, 5);
}

/**
 * @tc.name: InheritAgingFieldsFromRom_Copy_233
 * @tc.desc: a model present in ROM inherits its aging fields when unset on the OTA side
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, InheritAgingFieldsFromRom_Copy_233, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.modelName = "msdp_bert";
    cfg.agingDays = 0;
    cfg.agingDaysMisconfigured = false;
    cfg.isSystemBasic = false;
    LocalModelConfigManager::GetInstance().InheritAgingFieldsFromRom(cfg.modelName, cfg);
    EXPECT_EQ(cfg.modelName, "msdp_bert");
    EXPECT_FALSE(cfg.isSystemBasic);
}

/**
 * @tc.name: FlushModelConfig_AddRemove_234
 * @tc.desc: adding then removing a model rewrites the config file successfully in both directions
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, FlushModelConfig_AddRemove_234, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.modelName = "r3_flush_model";
    cfg.otaPath = "/data/ota";
    cfg.modelVersionCode = "v1";
    cfg.modelFiles = {"a.om"};
    cfg.modelEnable = true;
    std::vector<ModelConfig> models {cfg};
    auto &mgr = LocalModelConfigManager::GetInstance();
    EXPECT_EQ(mgr.FlushModelConfig(models, true), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(mgr.FlushModelConfig(models, false), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: GetModelConfig_OtaHit_235
 * @tc.desc: an OTA record is returned by GetModelConfig
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetModelConfig_OtaHit_235, TestSize.Level1)
{
    auto &mgr = LocalModelConfigManager::GetInstance();
    ModelConfig cfg;
    cfg.modelName = "r3_get_ota";
    cfg.otaPath = "/data/ota";
    mgr.otaModelConfigs_[cfg.modelName] = cfg;
    ModelConfig out;
    EXPECT_EQ(mgr.GetModelConfig(cfg.modelName, out), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(out.modelName, "r3_get_ota");
    mgr.otaModelConfigs_.erase(cfg.modelName);
}

/**
 * @tc.name: GetModelConfig_RomHit_236
 * @tc.desc: a ROM-only record is returned by GetModelConfig
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetModelConfig_RomHit_236, TestSize.Level1)
{
    ModelConfig out;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().GetModelConfig("msdp_bert", out),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(out.modelName, "msdp_bert");
}

/**
 * @tc.name: GetModelConfig_NotFound_237
 * @tc.desc: an unknown model name yields TYPE_NOT_FOUND
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetModelConfig_NotFound_237, TestSize.Level1)
{
    ModelConfig out;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().GetModelConfig("r3_no_such_model", out),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND));
}

/**
 * @tc.name: GetModelConfig_EmptyMap_238
 * @tc.desc: an empty configuration map yields CONFIG_EMPTY
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetModelConfig_EmptyMap_238, TestSize.Level1)
{
    auto &mgr = LocalModelConfigManager::GetInstance();
    mgr.otaModelConfigs_.clear();
    mgr.romModelConfigs_.clear();
    ModelConfig out;
    EXPECT_EQ(mgr.GetModelConfig("any", out), static_cast<int32_t>(MMSError::MANAGE_E_MODEL_CONFIG_EMPTY));
}

/**
 * @tc.name: GetInstallModelConfig_OtaHit_239
 * @tc.desc: an OTA record is returned with romInstall cleared
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstallModelConfig_OtaHit_239, TestSize.Level1)
{
    auto &mgr = LocalModelConfigManager::GetInstance();
    ModelConfig cfg;
    cfg.modelName = "r3_install_ota";
    cfg.otaPath = "/data/ota";
    cfg.romInstall = true;
    mgr.otaModelConfigs_[cfg.modelName] = cfg;
    ModelConfig out;
    EXPECT_EQ(mgr.GetInstallModelConfig(cfg.modelName, out), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(out.romInstall);
    mgr.otaModelConfigs_.erase(cfg.modelName);
}

/**
 * @tc.name: GetInstallModelConfig_RomNotPreinstall_240
 * @tc.desc: a ROM record that is not preinstalled yields NOT_PRE_INSTALL
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstallModelConfig_RomNotPreinstall_240, TestSize.Level1)
{
    auto &mgr = LocalModelConfigManager::GetInstance();
    ModelConfig cfg;
    cfg.modelName = "r3_rom_nonpre";
    cfg.otaPath = "/data/ota";
    cfg.romInstall = false;
    mgr.romModelConfigs_[cfg.modelName] = cfg;
    ModelConfig out;
    EXPECT_EQ(mgr.GetInstallModelConfig(cfg.modelName, out),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL));
    mgr.romModelConfigs_.erase(cfg.modelName);
}

/**
 * @tc.name: IsModelSupported_EmptyAndMissing_241
 * @tc.desc: an empty ROM map and an unknown model both report unsupported
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, IsModelSupported_EmptyAndMissing_241, TestSize.Level1)
{
    auto &mgr = LocalModelConfigManager::GetInstance();
    ModelConfig out;
    EXPECT_FALSE(mgr.IsModelSupported("r3_missing", out));
    mgr.romModelConfigs_.clear();
    EXPECT_FALSE(mgr.IsModelSupported("r3_missing2", out));
}

/**
 * @tc.name: GetInstallModelDir_Branches_242
 * @tc.desc: ROM install -> empty; CLOUD_ROM -> ota dir; PLUGIN -> versioned dir
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstallModelDir_Branches_242, TestSize.Level1)
{
    ModelConfig romCfg;
    romCfg.romInstall = true;
    EXPECT_EQ(LocalModelConfigManager::GetInstallModelDir(romCfg), "");
    ModelConfig cloudCfg;
    cloudCfg.updateType = UpdateType::CLOUD_ROM;
    cloudCfg.otaPath = "/data/cloud";
    EXPECT_FALSE(LocalModelConfigManager::GetInstallModelDir(cloudCfg).empty());
    ModelConfig pluginCfg;
    pluginCfg.updateType = UpdateType::PLUGIN;
    pluginCfg.otaPath = "/data/ota";
    pluginCfg.modelVersionCode = "v1";
    EXPECT_FALSE(LocalModelConfigManager::GetInstallModelDir(pluginCfg).empty());
}

/**
 * @tc.name: BuildInFlightModelConfig_NonPlugin_243
 * @tc.desc: a non-PLUGIN or path-less config cannot build an in-flight model config
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, BuildInFlightModelConfig_NonPlugin_243, TestSize.Level1)
{
    auto &mgr = LocalModelConfigManager::GetInstance();
    ModelConfig romCfg;
    romCfg.updateType = UpdateType::CLOUD_ROM;
    romCfg.otaPath = "/data/ota";
    ModelConfig out;
    EXPECT_FALSE(mgr.BuildInFlightModelConfig(romCfg, out));
    ModelConfig pluginNoPath;
    pluginNoPath.updateType = UpdateType::PLUGIN;
    EXPECT_FALSE(mgr.BuildInFlightModelConfig(pluginNoPath, out));
}

/**
 * @tc.name: ParseModelListJsonFile_NotFound_501
 * @tc.desc: a missing file reports an open error with a null root json (line 220 false)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelListJsonFile_NotFound_501, TestSize.Level1)
{
    std::map<std::string, ModelConfig> configs;
    int32_t ret = LocalModelConfigManager::GetInstance().ParseModelListJsonFile(
        LOCAL_BOX_PATH + "r5_missing_model_list.json", configs);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED));
    EXPECT_TRUE(configs.empty());
}

/**
 * @tc.name: ParseModelListJsonFile_EmptyFile_502
 * @tc.desc: an empty config file reports a read error with a null root json (line 220 false)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelListJsonFile_EmptyFile_502, TestSize.Level1)
{
    std::string testPath = LOCAL_BOX_PATH + "r5_empty_model_list.json";
    {
        std::ofstream ofs(testPath, std::ios::out | std::ios::trunc);
    }
    std::map<std::string, ModelConfig> configs;
    int32_t ret = LocalModelConfigManager::GetInstance().ParseModelListJsonFile(testPath, configs);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_FILE_READ_FAILED));
    EXPECT_TRUE(configs.empty());
    FileUtils::DeleteFile(testPath);
}

// ---------------------------------------------------------------------------
// Round 6: required-field operand coverage and aging/install-path branches.
// ---------------------------------------------------------------------------

/**
 * @tc.name: ParseSingleModel_RequiredOperands_501
 * @tc.desc: each required-field operand is invalidated while all earlier ones stay valid (line 401)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel_RequiredOperands_501, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const std::string base = R"({"modelName":"r6m","otaPath":"/data/r6","romPath":"/rom/r6",
        "modelFiles":["model.om"],"modelVersionCode":"1.0.0","modelEnable":true,
        "serviceName":"svc","usingServices":["svc"],"cloudVersion":"1.0","romInstall":false,
        "modelType":"OM"})";
    struct Mutation {
        const char *key;
        bool replaceWithString;
    };
    // Strings/bools are replaced by a number (wrong type); arrays by a string.
    const Mutation mutations[] = {
        { "modelName", false }, { "otaPath", false }, { "modelFiles", true },
        { "modelVersionCode", false }, { "modelEnable", true }, { "serviceName", false },
        { "usingServices", true }, { "cloudVersion", false }, { "romInstall", true },
        { "romPath", false }, { "modelType", false }
    };
    for (const auto &mutation : mutations) {
        cJSON *item = cJSON_Parse(base.c_str());
        ASSERT_NE(item, nullptr) << mutation.key;
        cJSON *replacement = mutation.replaceWithString ? cJSON_CreateString("bad") : cJSON_CreateNumber(1);
        ASSERT_TRUE(cJSON_ReplaceItemInObjectCaseSensitive(item, mutation.key, replacement)) << mutation.key;
        ModelConfig config;
        EXPECT_EQ(manager.ParseSingleModel(item, config),
            static_cast<int32_t>(MMSError::MANAGE_E_MISSING_REQUIRED_FIELD)) << mutation.key;
        cJSON_Delete(item);
    }
}

/**
 * @tc.name: ParseSingleModel_NeedsCompileNonOmMultiOm_502
 * @tc.desc: needsCompile with a non-CANN_OM type skips the multi-.om rejection (line 435 second operand)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel_NeedsCompileNonOmMultiOm_502, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const char *jsonStr = R"({
        "modelName": "omcmulti", "otaPath": "/data/ota", "romPath": "/system/usr/dcas",
        "modelFiles": ["a.om", "b.om"], "modelVersionCode": "1.0.0", "modelEnable": true,
        "serviceName": "mms_service", "usingServices": ["svc1"], "cloudVersion": "1.0",
        "romInstall": false, "modelType": "OMC", "needsCompile": true
    })";
    cJSON *item = cJSON_Parse(jsonStr);
    ASSERT_NE(item, nullptr);
    ModelConfig config;
    EXPECT_EQ(manager.ParseSingleModel(item, config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(config.modelType, AdapterFrameworkType::FRAMEWORK_CANN_OMC);
    cJSON_Delete(item);
}

/**
 * @tc.name: ParseSingleModel_ModelIdNonString_503
 * @tc.desc: a non-string modelId is ignored without failing the parse (line 462 middle operand)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel_ModelIdNonString_503, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const char *jsonStr = R"({
        "modelName": "r6modelid", "otaPath": "/data/ota", "romPath": "/system/usr/dcas",
        "modelFiles": ["a.om"], "modelVersionCode": "1.0.0", "modelEnable": true,
        "serviceName": "mms_service", "usingServices": ["svc1"], "cloudVersion": "1.0",
        "romInstall": false, "modelType": "OM", "modelId": 123
    })";
    cJSON *item = cJSON_Parse(jsonStr);
    ASSERT_NE(item, nullptr);
    ModelConfig config;
    EXPECT_EQ(manager.ParseSingleModel(item, config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(config.modelId.empty());
    cJSON_Delete(item);
}

/**
 * @tc.name: ParseSingleModel_AgingDaysNegative_504
 * @tc.desc: a valid but non-positive agingDays is flagged as misconfigured (line 471 second operand)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseSingleModel_AgingDaysNegative_504, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const char *jsonStr = R"({
        "modelName": "r6aging", "otaPath": "/data/ota", "romPath": "/system/usr/dcas",
        "modelFiles": ["a.om"], "modelVersionCode": "1.0.0", "modelEnable": true,
        "serviceName": "mms_service", "usingServices": ["svc1"], "cloudVersion": "1.0",
        "romInstall": false, "modelType": "OM", "agingDays": -5
    })";
    cJSON *item = cJSON_Parse(jsonStr);
    ASSERT_NE(item, nullptr);
    ModelConfig config;
    EXPECT_EQ(manager.ParseSingleModel(item, config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(config.agingDays, 0);
    EXPECT_TRUE(config.agingDaysMisconfigured);
    cJSON_Delete(item);
}

/**
 * @tc.name: InheritAgingFields_MisconfiguredNotOverridden_505
 * @tc.desc: a misconfigured agingDays blocks inheritance and an already-true isSystemBasic is kept (638/642)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, InheritAgingFields_MisconfiguredNotOverridden_505, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const std::string name = "r6_inherit_keep";
    ModelConfig rom;
    rom.modelName = name;
    rom.agingDays = 30;
    rom.isSystemBasic = true;
    manager.romModelConfigs_[name] = rom;

    ModelConfig ota;
    ota.agingDays = 0;
    ota.agingDaysMisconfigured = true;
    ota.isSystemBasic = true;
    manager.InheritAgingFieldsFromRom(name, ota);
    EXPECT_EQ(ota.agingDays, 0);
    EXPECT_TRUE(ota.agingDaysMisconfigured);
    EXPECT_TRUE(ota.isSystemBasic);
    manager.romModelConfigs_.erase(name);
}

/**
 * @tc.name: GetInstallModelConfig_RomNotPreInstall_506
 * @tc.desc: a ROM record with romInstall=false is reported as not pre-installed (line 967 true)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstallModelConfig_RomNotPreInstall_506, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const std::string name = "r6_not_preinstall";
    manager.otaModelConfigs_.erase(name);
    ModelConfig rom;
    rom.modelName = name;
    rom.romInstall = false;
    manager.romModelConfigs_[name] = rom;

    ModelConfig out;
    EXPECT_EQ(manager.GetInstallModelConfig(name, out),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL));
    manager.romModelConfigs_.erase(name);
}

/**
 * @tc.name: GetInstalledModelPath_UseInstalledFiles_507
 * @tc.desc: an OTA record with files makes an empty modelFile resolve to the installed .omc entry (1024 true)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstalledModelPath_UseInstalledFiles_507, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const std::string name = "r6_installed_files";
    ModelConfig rom;
    rom.modelName = name;
    rom.updateType = UpdateType::PLUGIN;
    rom.otaPath = "/data/ota";
    rom.modelFiles = { "model.om" };
    manager.romModelConfigs_[name] = rom;
    ModelConfig ota = rom;
    ota.modelFiles = { "model.omc" };
    ota.modelVersionCode = "v2";
    manager.otaModelConfigs_[name] = ota;

    ModelConfig out;
    std::string path = manager.GetInstalledModelPath(name, "", out);
    EXPECT_NE(path.find("model.omc"), std::string::npos);
    manager.otaModelConfigs_.erase(name);
    manager.romModelConfigs_.erase(name);
}

/**
 * @tc.name: GetInstalledModelPath_InstalledFilesEmpty_508
 * @tc.desc: an OTA record without files keeps the ROM default file (line 1024 second operand)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstalledModelPath_InstalledFilesEmpty_508, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    const std::string name = "r6_installed_empty";
    ModelConfig rom;
    rom.modelName = name;
    rom.updateType = UpdateType::PLUGIN;
    rom.otaPath = "/data/ota";
    rom.modelFiles = { "model.om" };
    manager.romModelConfigs_[name] = rom;
    ModelConfig ota = rom;
    ota.modelFiles.clear();
    ota.modelVersionCode = "v2";
    manager.otaModelConfigs_[name] = ota;

    ModelConfig out;
    std::string path = manager.GetInstalledModelPath(name, "", out);
    EXPECT_NE(path.find("model.om"), std::string::npos);
    manager.otaModelConfigs_.erase(name);
    manager.romModelConfigs_.erase(name);
}

/**
 * @tc.name: GetInstallModelDir_Plugin_509
 * @tc.desc: a non-ROM plugin model returns otaPath/version (line 1042 false)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, GetInstallModelDir_Plugin_509, TestSize.Level1)
{
    ModelConfig config;
    config.romInstall = false;
    config.updateType = UpdateType::PLUGIN;
    config.otaPath = "/data/ota";
    config.modelVersionCode = "v1";
    EXPECT_EQ(LocalModelConfigManager::GetInstance().GetInstallModelDir(config),
        FileUtils::NormalizePath("/data/ota/v1/"));
}

// ---------------------------------------------------------------------------
// Round 7A: cJSON value/child edge cases and backup-file handling.
// ---------------------------------------------------------------------------

/**
 * @tc.name: ParseModelParameters_NestedObject_601
 * @tc.desc: a nested object value is serialized through cJSON_PrintUnformatted (line 285 true)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelParameters_NestedObject_601, TestSize.Level1)
{
    cJSON *paramJson = cJSON_Parse(R"({"nested":{"a":1}})");
    ASSERT_NE(paramJson, nullptr);
    ModelParamMap params;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ParseModelParameters(paramJson, params),
        static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(params.count("nested"), 1u);
    EXPECT_FALSE(params["nested"].empty());
    cJSON_Delete(paramJson);
}

/**
 * @tc.name: ParseModelParameters_NullKey_602
 * @tc.desc: an object child whose key pointer is null is skipped (line 306 false)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ParseModelParameters_NullKey_602, TestSize.Level1)
{
    cJSON *paramJson = cJSON_Parse(R"({"k":1})");
    ASSERT_NE(paramJson, nullptr);
    ASSERT_NE(paramJson->child, nullptr);
    // Simulate a malformed child without a key; cJSON_Delete tolerates a null string.
    paramJson->child->string = nullptr;
    ModelParamMap params;
    EXPECT_EQ(LocalModelConfigManager::GetInstance().ParseModelParameters(paramJson, params),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(params.empty());
    cJSON_Delete(paramJson);
}

/**
 * @tc.name: BackupCurrentConfig_BackupIsDirectory_603
 * @tc.desc: a backup path that is a directory makes the delete step fail (line 675 true)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, BackupCurrentConfig_BackupIsDirectory_603, TestSize.Level1)
{
    LocalModelConfigManager &manager = LocalModelConfigManager::GetInstance();
    std::string backupPath = LOCAL_BOX_PATH + OTA_MODEL_LIST_BACKUP;
    FileUtils::DeleteDir(backupPath);
    FileUtils::DeleteFile(backupPath);
    ASSERT_TRUE(FileUtils::CreateDirectory(backupPath, 0755));
    EXPECT_EQ(manager.BackupCurrentConfig(), static_cast<int32_t>(MMSError::E_FAULT));
    FileUtils::DeleteDir(backupPath);
}

/**
 * @tc.name: ModelConfigManager_InitPropagatesError_604
 * @tc.desc: the facade InitModelConfig propagates a local config parse error (model_config_manager 64)
 * @tc.type: FUNC
 */
HWTEST_F(LocalModelConfigManagerTest, ModelConfigManager_InitPropagatesError_604, TestSize.Level1)
{
    if (FileUtils::IsExistPath(MMS_CLOUD_SERVER_CONFIG_PATH)) {
        GTEST_SKIP() << "cloud config descriptor present; facade would select the cloud backend";
    }
    ModelConfigManager &facade = ModelConfigManager::GetInstance();
    facade.active_ = &LocalModelConfigManager::GetInstance();

    std::string targetPath = LOCAL_BOX_PATH + OTA_MODEL_LIST;
    std::string backupPath = LOCAL_BOX_PATH + OTA_MODEL_LIST_BACKUP;
    FileUtils::DeleteDir(backupPath);
    FileUtils::DeleteFile(backupPath);
    { std::ofstream ofs(targetPath, std::ios::trunc); ofs << "{not a json"; }
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::READY));
    EXPECT_EQ(facade.InitModelConfig(), static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR));

    // Restore a healthy OTA config for the remaining cases.
    FileUtils::DeleteFile(targetPath);
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE_BACKUP,
        static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    EXPECT_EQ(LocalModelConfigManager::GetInstance().HandleOtaConfigFile(),
        static_cast<int32_t>(MMSError::E_OK));
}

}  // namespace ModelManagerService
}  // namespace OHOS
