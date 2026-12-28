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
#include "cloud_config_manager.h"
#include "common.h"
#include "file_utils.h"
#include "local_model_config_manager.h"
#include "mms_error_code.h"
#include "preference_manager.h"
#include "cJSON.h"
#include <ctime>
#include <fstream>
#include <sstream>
#include <vector>
#include <map>
#include <mutex>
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
namespace {
// Names of the entries of the cloud install table, in table order.
std::vector<std::string> TableEntryNames()
{
    std::vector<ModelConfig> configs;
    CloudConfigManager::GetInstance().GetAllModelConfig(configs);
    std::vector<std::string> names;
    for (const ModelConfig &config : configs) {
        names.push_back(config.modelName);
    }
    return names;
}

// Takes the entries a case merged out of the table again, so that the table
// holds the same entries after the case as before it.
void RemoveTableEntries(const std::vector<std::string> &names)
{
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    std::lock_guard<std::mutex> lock(manager.configMutex_);
    for (const std::string &name : names) {
        manager.installModelConfigs_.erase(name);
    }
}
}  // namespace
#endif

// ---------------------------------------------------------------------------
// HTTPS cloud configuration tests
// ---------------------------------------------------------------------------
#ifdef MMS_USE_CLOUD_CONFIG
class CloudConfigManagerTest : public ModelConfigManagerCommonTest {
protected:
    void SetUp() override
    {
        PreferenceManager::GetInstance().InitPreference();
    }
};

HWTEST_F(CloudConfigManagerTest, ParseModelVersionValid001, TestSize.Level1)
{
    ModelVersion v = ParseModelVersion("v1.2.3");
    EXPECT_TRUE(v.valid);
    EXPECT_EQ(v.major, 1);
    EXPECT_EQ(v.minor, 2);
    EXPECT_EQ(v.patch, 3);
    // Install-directory underscore spelling is also accepted.
    ModelVersion u = ParseModelVersion("v1_2_0");
    EXPECT_TRUE(u.valid);
    EXPECT_EQ(u.major, 1);
    EXPECT_EQ(u.minor, 2);
    EXPECT_EQ(u.patch, 0);
    // Two-segment spelling is accepted with patch defaulting to 0.
    ModelVersion w = ParseModelVersion("v1.2");
    EXPECT_TRUE(w.valid);
    EXPECT_EQ(w.major, 1);
    EXPECT_EQ(w.minor, 2);
    EXPECT_EQ(w.patch, 0);
}

HWTEST_F(CloudConfigManagerTest, ParseModelVersionInvalid001, TestSize.Level1)
{
    EXPECT_FALSE(ParseModelVersion("").valid);
    EXPECT_FALSE(ParseModelVersion("1.2.0").valid);
    EXPECT_FALSE(ParseModelVersion("v1").valid);
    // Mixed separators within one string are rejected.
    EXPECT_FALSE(ParseModelVersion("v1.2_0").valid);
    EXPECT_FALSE(ParseModelVersion("v1..0").valid);
    EXPECT_FALSE(ParseModelVersion("v.a.0").valid);
    EXPECT_FALSE(ParseModelVersion("v1.2.x").valid);
}

HWTEST_F(CloudConfigManagerTest, FormatModelVersion001, TestSize.Level1)
{
    EXPECT_EQ(FormatModelVersion(0, 0, 0), "v0.0.0");
    EXPECT_EQ(FormatModelVersion(3, 11, 7), "v3.11.7");
    EXPECT_EQ(FormatModelVersionDir(1, 2, 0), "v1_2_0");
}

HWTEST_F(CloudConfigManagerTest, GetLatestVersion001, TestSize.Level1)
{
    std::vector<std::string> versions = {"v1.0.0", "v1.3.0", "v2.1.0", "v2.0.5"};
    ModelVersion latest = GetLatestVersion(versions);
    EXPECT_TRUE(latest.valid);
    EXPECT_EQ(latest.major, 2);
    EXPECT_EQ(latest.minor, 1);
    EXPECT_EQ(latest.patch, 0);
}

HWTEST_F(CloudConfigManagerTest, GetLatestVersionForMajor001, TestSize.Level1)
{
    std::vector<std::string> versions = {"v1.0.0", "v1.5.2", "v2.1.0"};
    ModelVersion v = GetLatestVersionForMajor(versions, 1);
    EXPECT_TRUE(v.valid);
    EXPECT_EQ(v.major, 1);
    EXPECT_EQ(v.minor, 5);
    EXPECT_EQ(v.patch, 2);
    EXPECT_FALSE(GetLatestVersionForMajor(versions, 9).valid);
}

HWTEST_F(CloudConfigManagerTest, IsSameMajorUpdate001, TestSize.Level1)
{
    std::vector<std::string> versions = {"v1.0.0", "v1.5.0", "v2.1.0"};
    EXPECT_TRUE(IsSameMajorUpdate(ParseModelVersion("v1.2.0"), versions));
    // A newer patch within the same minor also counts.
    EXPECT_TRUE(IsSameMajorUpdate(ParseModelVersion("v1.5.0"), {"v1.5.3"}));
    EXPECT_FALSE(IsSameMajorUpdate(ParseModelVersion("v1.5.3"), versions));
    // A newer major alone is not an automatic same-major update.
    EXPECT_FALSE(IsSameMajorUpdate(ParseModelVersion("v2.1.0"), versions));
    EXPECT_FALSE(IsSameMajorUpdate(ParseModelVersion("v0.0.0"), versions));
}

HWTEST_F(CloudConfigManagerTest, MergeSupportList001, TestSize.Level1)
{
    const std::string body = R"({"modellist":[
        {"modelName": "cloud_model_a", "enable": true, "supportVersions": ["v1.0.0", "v1.1.0"], "updateType": "HTTPS"},
        {"modelName": "cloud_model_b", "enable": false, "supportVersions": ["v2.0.0"], "updateType": "HTTPS"}
    ]})";
    std::vector<std::string> newModels;
    int32_t ret = CloudConfigManager::GetInstance().MergeSupportList(body, newModels);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ModelConfig configA;
    ASSERT_EQ(CloudConfigManager::GetInstance().GetModelConfig("cloud_model_a", configA),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(configA.supportVersions.size(), 2u);
    EXPECT_TRUE(configA.modelEnable);
    EXPECT_EQ(configA.updateType, UpdateType::HTTPS);
}

HWTEST_F(CloudConfigManagerTest, MergeSupportListInvalid001, TestSize.Level1)
{
    std::vector<std::string> newModels;
    EXPECT_NE(CloudConfigManager::GetInstance().MergeSupportList("not json", newModels),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_NE(CloudConfigManager::GetInstance().MergeSupportList(R"({"foo":1})", newModels),
        static_cast<int32_t>(MMSError::E_OK));
}

// ---------------------------------------------------------------------------
// Invalid support lists (case B-05 of the manual test) and entries with a
// wrong field type or a type this service cannot download (case B-06).
// Neither the cloud nor its cooperation delivers such a list, so the
// behaviour is verified here.
// ---------------------------------------------------------------------------

// A body that is not a JSON document is rejected with the parse error: the
// output is empty and the install table is left as it was.
HWTEST_F(CloudConfigManagerTest, MergeSupportListInvalid_ErrorCodeAndOutputUntouched, TestSize.Level1)
{
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    std::vector<std::string> namesBefore = TableEntryNames();
    std::vector<std::string> newModels;
    newModels.push_back("left over from an earlier merge");
    int32_t ret = manager.MergeSupportList("not json", newModels);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR));
    EXPECT_TRUE(newModels.empty());
    EXPECT_EQ(TableEntryNames(), namesBefore);
}

// A support list cut off before its end (an interrupted transfer) is
// rejected as a whole: none of its entries reaches the table.
HWTEST_F(CloudConfigManagerTest, MergeSupportListTruncatedJson_RejectedExistingEntriesKept, TestSize.Level1)
{
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    const std::string complete = R"({"modellist":[
        {"modelName": "cut_off_first", "enable": true, "supportVersions": ["v1.0.0"], "updateType": "HTTPS"},
        {"modelName": "cut_off_second", "enable": true, "supportVersions": ["v1.0.0"], "updateType": "HTTPS"}
    ]})";
    const std::string cutOff = complete.substr(0, complete.find("cut_off_second"));
    std::vector<std::string> namesBefore = TableEntryNames();
    std::vector<std::string> newModels;
    int32_t ret = manager.MergeSupportList(cutOff, newModels);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR));
    EXPECT_TRUE(newModels.empty());
    EXPECT_EQ(TableEntryNames(), namesBefore);
    ModelConfig config;
    EXPECT_NE(manager.GetModelConfig("cut_off_first", config), static_cast<int32_t>(MMSError::E_OK));
}

// A JSON document whose root is not an object carries no support list.
HWTEST_F(CloudConfigManagerTest, MergeSupportListRootNotObject_Rejected, TestSize.Level1)
{
    std::vector<std::string> namesBefore = TableEntryNames();
    for (const std::string &body : std::vector<std::string>{ "[]", "\"modellist\"", "123", "null" }) {
        std::vector<std::string> newModels;
        int32_t ret = CloudConfigManager::GetInstance().MergeSupportList(body, newModels);
        EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR)) << "body: " << body;
        EXPECT_TRUE(newModels.empty()) << "body: " << body;
    }
    EXPECT_EQ(TableEntryNames(), namesBefore);
}

// "modellist" is present but is not an array.
HWTEST_F(CloudConfigManagerTest, MergeSupportListModelListNotArray_Rejected, TestSize.Level1)
{
    std::vector<std::string> namesBefore = TableEntryNames();
    for (const std::string &body : std::vector<std::string>{
             R"({"modellist": {}})", R"({"modellist": "model"})", R"({"modellist": null})" }) {
        std::vector<std::string> newModels;
        int32_t ret = CloudConfigManager::GetInstance().MergeSupportList(body, newModels);
        EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR)) << "body: " << body;
        EXPECT_TRUE(newModels.empty()) << "body: " << body;
    }
    EXPECT_EQ(TableEntryNames(), namesBefore);
}

// An entry whose type is not HTTPS cannot be downloaded by this service: it
// is left out of the table, the other entries of the same list are merged.
HWTEST_F(CloudConfigManagerTest, MergeSupportListEntryNotHttps_IgnoredOthersMerged, TestSize.Level1)
{
    const std::string body = R"({"modellist":[
        {"modelName": "type_plugin_model", "enable": true, "supportVersions": ["v1.0.0"], "updateType": "PLUGIN"},
        {"modelName": "type_cloud_rom_model", "enable": true, "supportVersions": ["v1.0.0"], "updateType": "CLOUD_ROM"},
        {"modelName": "type_no_type_model", "enable": true, "supportVersions": ["v1.0.0"]},
        {"modelName": "type_https_model", "enable": true, "supportVersions": ["v1.0.0"], "updateType": "HTTPS"}
    ]})";
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    std::vector<std::string> newModels;
    int32_t ret = manager.MergeSupportList(body, newModels);
    ASSERT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(newModels.size(), 1u);
    EXPECT_EQ(newModels[0], "type_https_model");
    ModelConfig config;
    EXPECT_NE(manager.GetModelConfig("type_plugin_model", config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_NE(manager.GetModelConfig("type_cloud_rom_model", config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_NE(manager.GetModelConfig("type_no_type_model", config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager.GetModelConfig("type_https_model", config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(config.updateType, UpdateType::HTTPS);
    RemoveTableEntries(newModels);
}

// An entry without a usable model name is left out without disturbing the
// rest of the list.
HWTEST_F(CloudConfigManagerTest, MergeSupportListEntryWithoutName_SilentlyIgnored, TestSize.Level1)
{
    const std::string body = R"({"modellist":[
        {"enable": true, "supportVersions": ["v1.0.0"], "updateType": "HTTPS"},
        {"modelName": "", "enable": true, "supportVersions": ["v1.0.0"], "updateType": "HTTPS"},
        {"modelName": 123, "enable": true, "supportVersions": ["v1.0.0"], "updateType": "HTTPS"}
    ]})";
    std::vector<std::string> namesBefore = TableEntryNames();
    std::vector<std::string> newModels;
    int32_t ret = CloudConfigManager::GetInstance().MergeSupportList(body, newModels);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(newModels.empty());
    EXPECT_EQ(TableEntryNames(), namesBefore);
}

// An entry whose supportVersions is not an array is still a model of the
// cloud: it is merged, with no supported version.
HWTEST_F(CloudConfigManagerTest, MergeSupportListEntrySupportVersionsNotArray_AcceptedNoVersions, TestSize.Level1)
{
    const std::string body = R"({"modellist":[
        {"modelName": "type_versions_model", "enable": true, "supportVersions": "v1.0.0", "updateType": "HTTPS"}
    ]})";
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    std::vector<std::string> newModels;
    int32_t ret = manager.MergeSupportList(body, newModels);
    ASSERT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(newModels.size(), 1u);
    ModelConfig config;
    ASSERT_EQ(manager.GetModelConfig("type_versions_model", config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(config.supportVersions.empty());
    RemoveTableEntries(newModels);
}

// An entry whose enable flag is not a boolean is merged as a disabled
// model: only the boolean true enables a model.
HWTEST_F(CloudConfigManagerTest, MergeSupportListEntryEnableWrongType_AcceptedAsDisabled, TestSize.Level1)
{
    const std::string body = R"({"modellist":[
        {"modelName": "type_enable_model", "enable": "true", "supportVersions": ["v1.0.0"], "updateType": "HTTPS"}
    ]})";
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    std::vector<std::string> newModels;
    int32_t ret = manager.MergeSupportList(body, newModels);
    ASSERT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(newModels.size(), 1u);
    ModelConfig config;
    ASSERT_EQ(manager.GetModelConfig("type_enable_model", config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(config.modelEnable);
    RemoveTableEntries(newModels);
}

HWTEST_F(CloudConfigManagerTest, MergePreservesInstallVersion001, TestSize.Level1)
{
    const std::string first = R"({"modellist":[
        {"modelName": "keep_ver_model", "enable": true, "supportVersions": ["v1.0.0"], "updateType": "HTTPS"}
    ]})";
    std::vector<std::string> newModels;
    ASSERT_EQ(CloudConfigManager::GetInstance().MergeSupportList(first, newModels),
        static_cast<int32_t>(MMSError::E_OK));

    // Simulate an installed baseline through the flush/add path.
    ModelConfig installed;
    ASSERT_EQ(CloudConfigManager::GetInstance().GetModelConfig("keep_ver_model", installed),
        static_cast<int32_t>(MMSError::E_OK));
    installed.modelVersionCode = "v1.0.0";
    EXPECT_EQ(CloudConfigManager::GetInstance().FlushModelConfig({installed}, true),
        static_cast<int32_t>(MMSError::E_OK));

    // Re-merge with newer supportVersions; installed baseline must survive.
    const std::string second = R"({"modellist":[
        {"modelName": "keep_ver_model", "enable": true, "supportVersions": ["v1.0.0", "v1.2.0"], "updateType": "HTTPS"}
    ]})";
    ASSERT_EQ(CloudConfigManager::GetInstance().MergeSupportList(second, newModels),
        static_cast<int32_t>(MMSError::E_OK));
    ModelConfig after;
    ASSERT_EQ(CloudConfigManager::GetInstance().GetModelConfig("keep_ver_model", after),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(after.modelVersionCode, "v1.0.0");
    EXPECT_EQ(after.supportVersions.size(), 2u);
}

HWTEST_F(CloudConfigManagerTest, FlushModelConfigEmpty001, TestSize.Level1)
{
    std::vector<ModelConfig> modelConfigs;
    EXPECT_EQ(ModelConfigManager::GetInstance().FlushModelConfig(modelConfigs, true),
        static_cast<int32_t>(MMSError::E_OK));
}

// ---------------------------------------------------------------------------
// Baseline seed: before the first support-list fetch the cloud install table
// is filled from the built-in ROM/OTA list.
// ---------------------------------------------------------------------------
namespace {
constexpr int32_t SEED_OK = static_cast<int32_t>(MMSError::E_OK);
const std::string SEED_TARGET_PATH = MMS_SERVICE_BOX_PATH + MMS_INSTALL_MODEL_LIST;
const std::string SEED_BACKUP_PATH = MMS_SERVICE_BOX_PATH + "install_models_backup.json";
constexpr const char *SEED_STATUS_KEY = "dcas_model_install_list";
constexpr const char *SEED_BACKUP_STATUS_KEY = "dcas_model_install_list_backup";
constexpr const char *SEED_MARKER_NAME = "zz_cloud_only_marker_seed_test";

std::string SeedReadFile(const std::string &path)
{
    std::ifstream in(path, std::ios::in | std::ios::binary);
    if (!in.is_open()) {
        return "";
    }
    std::stringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

void SeedWriteFile(const std::string &path, const std::string &content)
{
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    out << content;
    out.flush();
}

void SeedRemoveSandboxFiles()
{
    if (FileUtils::IsExistPath(SEED_TARGET_PATH)) {
        FileUtils::DeleteFile(SEED_TARGET_PATH);
    }
    if (FileUtils::IsExistPath(SEED_BACKUP_PATH)) {
        FileUtils::DeleteFile(SEED_BACKUP_PATH);
    }
}

ModelConfig SeedMakeEntry(const std::string &name, UpdateType type, const std::string &version)
{
    ModelConfig config;
    config.modelName = name;
    config.modelEnable = true;
    config.supportVersions = { "v1.0.0" };
    config.updateType = type;
    config.modelVersionCode = version;
    return config;
}

// The version spelling of the built-in model list (not "v<major>.<minor>").
constexpr const char *SEED_BUILT_IN_VERSION = "1000260616";

// A built-in entry with every descriptor field set, the way the local backend
// reports it from the ROM list.
ModelConfig SeedMakeBuiltInEntry(const std::string &name, UpdateType type)
{
    ModelConfig config = SeedMakeEntry(name, type, SEED_BUILT_IN_VERSION);
    config.romInstall = true;
    config.romPath = "/system/etc/models/" + name;
    config.otaPath = "/data/service/el1/public/dcas_service/ota/" + name;
    config.modelFiles = { name + ".ms", name + ".cfg" };
    config.serviceName = name + "_service";
    config.cloudVersion = "1000260617";
    config.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    config.modelType = AdapterFrameworkType::FRAMEWORK_MSL;
    return config;
}

// The install version of a model is kept in the preferences; reset the keys
// the seed tests write so that a case never sees the state of another one.
void SeedClearInstallVersions()
{
    for (const char *name : { "builtin_installed", "builtin_rom", "builtin_plugin" }) {
        PreferenceManager::GetInstance().SetPreferenceString(
            std::string(PREF_KEY_INSTALL_VERSION_PREFIX) + name, MMS_MODEL_VERSION_UNINSTALLED);
    }
}
}  // namespace

class CloudConfigSeedBaselineTest : public ::testing::Test {
protected:
    static void SetUpTestCase()
    {
        PreferenceManager::GetInstance().InitPreference();
        originalTargetExisted_ = FileUtils::IsExistPath(SEED_TARGET_PATH);
        originalTarget_ = SeedReadFile(SEED_TARGET_PATH);
        int64_t refreshTime = 0;
        PreferenceManager::GetInstance().GetPreferenceInt64(PREF_KEY_CLOUD_REFRESH_TIME, refreshTime, 0);
        originalRefreshTime_ = refreshTime;
    }

    static void TearDownTestCase()
    {
        SeedRemoveSandboxFiles();
        if (originalTargetExisted_) {
            SeedWriteFile(SEED_TARGET_PATH, originalTarget_);
        }
        PreferenceManager::GetInstance().SetPreferenceInt64(PREF_KEY_CLOUD_REFRESH_TIME, originalRefreshTime_);
    }

    void SetUp() override
    {
        PreferenceManager::GetInstance().InitPreference();
        SeedRemoveSandboxFiles();
        PreferenceManager::GetInstance().SetPreferenceInt(SEED_STATUS_KEY,
            static_cast<int32_t>(ConfigFileStatus::NOEXIST));
        PreferenceManager::GetInstance().SetPreferenceInt(SEED_BACKUP_STATUS_KEY,
            static_cast<int32_t>(ConfigFileStatus::NOEXIST));
        // Gate the background refresh started by InitModelConfig: with a fresh
        // timestamp it is skipped, so no network fetch interferes with the test.
        PreferenceManager::GetInstance().SetPreferenceInt64(PREF_KEY_CLOUD_REFRESH_TIME,
            static_cast<int64_t>(std::time(nullptr)));
        // The timestamp does not gate a FORCED refresh: InitModelConfig forces
        // one whenever the install table is empty (no built-in model list on a
        // test device, or a broken sandbox file). A forced refresh runs curl
        // on a background queue, and one that is still running when the
        // process exits crashes in the OpenSSL exit cleanup. Marking a refresh
        // as in progress makes every task InitModelConfig submits return at
        // BeginRefresh without touching the network. It deliberately stays set
        // for the rest of the process.
        {
            std::lock_guard<std::mutex> lock(CloudConfigManager::GetInstance().refreshMutex_);
            CloudConfigManager::GetInstance().refreshing_ = true;
        }
        CloudConfigManager::GetInstance().installModelConfigs_.clear();
        SeedClearInstallVersions();
    }

    void TearDown() override
    {
        SeedRemoveSandboxFiles();
        CloudConfigManager::GetInstance().installModelConfigs_.clear();
        SeedClearInstallVersions();
    }

    static bool originalTargetExisted_;
    static std::string originalTarget_;
    static int64_t originalRefreshTime_;
};

bool CloudConfigSeedBaselineTest::originalTargetExisted_ = false;
std::string CloudConfigSeedBaselineTest::originalTarget_;
int64_t CloudConfigSeedBaselineTest::originalRefreshTime_ = 0;

// SeedBaseline itself: installed built-in entries keep their version, all
// others are seeded as not installed, and the built-in type is kept.
HWTEST_F(CloudConfigSeedBaselineTest, SeedBaselineFillsEmptyTableWithMapping001, TestSize.Level1)
{
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    ASSERT_TRUE(manager.installModelConfigs_.empty());
    std::vector<ModelConfig> baseline = {
        SeedMakeEntry("builtin_installed", UpdateType::PLUGIN, "1000260616"),
        SeedMakeEntry("builtin_missing", UpdateType::HTTPS, MMS_MODEL_VERSION_UNINSTALLED),
        SeedMakeEntry("builtin_no_version", UpdateType::CLOUD_ROM, ""),
    };
    ASSERT_EQ(manager.SeedBaseline(baseline), SEED_OK);
    ASSERT_EQ(manager.installModelConfigs_.size(), 3u);

    ModelConfig installed;
    ASSERT_EQ(manager.GetModelConfig("builtin_installed", installed), SEED_OK);
    EXPECT_EQ(installed.modelVersionCode, "1000260616");
    EXPECT_EQ(installed.updateType, UpdateType::PLUGIN);
    EXPECT_EQ(manager.GetInstallModelConfig("builtin_installed", installed), SEED_OK);

    ModelConfig missing;
    ASSERT_EQ(manager.GetModelConfig("builtin_missing", missing), SEED_OK);
    EXPECT_EQ(missing.modelVersionCode, MMS_MODEL_VERSION_UNINSTALLED);
    EXPECT_EQ(missing.updateType, UpdateType::HTTPS);
    EXPECT_EQ(manager.GetInstallModelConfig("builtin_missing", missing),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL));

    ModelConfig noVersion;
    ASSERT_EQ(manager.GetModelConfig("builtin_no_version", noVersion), SEED_OK);
    EXPECT_EQ(noVersion.modelVersionCode, MMS_MODEL_VERSION_UNINSTALLED);
    EXPECT_EQ(noVersion.updateType, UpdateType::CLOUD_ROM);
    // The seed writes no sandbox file; the installed version goes to the
    // install-version preferences.
    EXPECT_FALSE(FileUtils::IsExistPath(SEED_TARGET_PATH));
}

// A table that already has entries (loaded from a previous fetch) is never
// replaced by the baseline.
HWTEST_F(CloudConfigSeedBaselineTest, SeedBaselineKeepsNonEmptyTable001, TestSize.Level1)
{
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    manager.installModelConfigs_ = { { "fetched_model", SeedMakeEntry("fetched_model",
        UpdateType::HTTPS, "v2.0.0") } };
    std::vector<ModelConfig> baseline = { SeedMakeEntry("builtin_model", UpdateType::PLUGIN, "1.0.0") };
    ASSERT_EQ(manager.SeedBaseline(baseline), SEED_OK);
    ASSERT_EQ(manager.installModelConfigs_.size(), 1u);
    ModelConfig fetched;
    ASSERT_EQ(manager.GetModelConfig("fetched_model", fetched), SEED_OK);
    EXPECT_EQ(fetched.modelVersionCode, "v2.0.0");
    ModelConfig builtin;
    EXPECT_NE(manager.GetModelConfig("builtin_model", builtin), SEED_OK);
}

HWTEST_F(CloudConfigSeedBaselineTest, SeedBaselineEmptyListKeepsTableEmpty001, TestSize.Level1)
{
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    ASSERT_EQ(manager.SeedBaseline({}), SEED_OK);
    EXPECT_TRUE(manager.installModelConfigs_.empty());
}

// The installed version of a seeded built-in entry is kept in the
// preferences like every installed version, so it survives the first
// support-list merge. Before the fix the merge re-read the version through the
// strict "v<major>.<minor>.<patch>" check, which turned the built-in spelling
// into "not installed".
HWTEST_F(CloudConfigSeedBaselineTest, SeedBaselineInstalledVersionSurvivesMerge001, TestSize.Level1)
{
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    ASSERT_EQ(manager.SeedBaseline(
        { SeedMakeEntry("builtin_installed", UpdateType::PLUGIN, SEED_BUILT_IN_VERSION) }), SEED_OK);
    std::vector<std::string> newModels;
    ASSERT_EQ(manager.MergeSupportList(R"({"modellist":[
        {"modelName":"cloud_new", "enable":true, "supportVersions":["v1.0.0"], "updateType":"HTTPS"}
    ]})", newModels), SEED_OK);

    ModelConfig seeded;
    ASSERT_EQ(manager.GetModelConfig("builtin_installed", seeded), SEED_OK);
    EXPECT_EQ(seeded.modelVersionCode, SEED_BUILT_IN_VERSION);
    EXPECT_EQ(manager.GetInstallModelConfig("builtin_installed", seeded), SEED_OK);
}

// The same after a restart: the table is rebuilt from install_models.json and
// the install version comes back from the preferences.
HWTEST_F(CloudConfigSeedBaselineTest, SeedBaselineInstalledVersionSurvivesReload001, TestSize.Level1)
{
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    ASSERT_EQ(manager.SeedBaseline(
        { SeedMakeEntry("builtin_installed", UpdateType::PLUGIN, SEED_BUILT_IN_VERSION) }), SEED_OK);
    std::vector<std::string> newModels;
    ASSERT_EQ(manager.MergeSupportList(R"({"modellist":[
        {"modelName":"cloud_new", "enable":true, "supportVersions":["v1.0.0"], "updateType":"HTTPS"}
    ]})", newModels), SEED_OK);

    manager.installModelConfigs_.clear();
    ASSERT_EQ(manager.LoadInstallModelsFile(), SEED_OK);
    ModelConfig reloaded;
    ASSERT_EQ(manager.GetModelConfig("builtin_installed", reloaded), SEED_OK);
    EXPECT_EQ(reloaded.modelVersionCode, SEED_BUILT_IN_VERSION);
    EXPECT_EQ(manager.GetInstallModelConfig("builtin_installed", reloaded), SEED_OK);
}

// A seeded entry carries the descriptor of the built-in list (paths, files,
// pre-install flag, network, framework), and the HTTPS runtime fill does not
// replace its paths with cloud package paths.
HWTEST_F(CloudConfigSeedBaselineTest, SeedBaselineCopiesBuiltInDescriptor001, TestSize.Level1)
{
    const ModelConfig builtIn = SeedMakeBuiltInEntry("builtin_rom", UpdateType::CLOUD_ROM);
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    ASSERT_EQ(manager.SeedBaseline({ builtIn }), SEED_OK);

    ModelConfig seeded;
    ASSERT_EQ(manager.GetModelConfig("builtin_rom", seeded), SEED_OK);
    EXPECT_TRUE(seeded.romInstall);
    EXPECT_EQ(seeded.romPath, builtIn.romPath);
    EXPECT_EQ(seeded.otaPath, builtIn.otaPath);
    EXPECT_EQ(seeded.modelFiles, builtIn.modelFiles);
    EXPECT_EQ(seeded.serviceName, builtIn.serviceName);
    EXPECT_EQ(seeded.cloudVersion, builtIn.cloudVersion);
    EXPECT_EQ(seeded.network, builtIn.network);
    EXPECT_EQ(seeded.modelType, builtIn.modelType);
    EXPECT_EQ(seeded.updateType, UpdateType::CLOUD_ROM);
    // No cloud endpoint is derived for a built-in entry.
    EXPECT_TRUE(seeded.downloadUrl.empty());
    EXPECT_TRUE(seeded.versionUrl.empty());
}

// install_models.json carries no descriptor fields, so after a restart a
// carried-over built-in entry takes its descriptor back from the built-in
// list. An entry the cloud lists is an HTTPS entry and is left untouched.
HWTEST_F(CloudConfigSeedBaselineTest, ReattachBuiltInDescriptorAfterReload001, TestSize.Level1)
{
    const ModelConfig romEntry = SeedMakeBuiltInEntry("builtin_rom", UpdateType::CLOUD_ROM);
    const ModelConfig pluginEntry = SeedMakeBuiltInEntry("builtin_plugin", UpdateType::PLUGIN);
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    ASSERT_EQ(manager.SeedBaseline({ romEntry, pluginEntry }), SEED_OK);
    std::vector<std::string> newModels;
    ASSERT_EQ(manager.MergeSupportList(R"({"modellist":[
        {"modelName":"builtin_rom", "enable":true, "supportVersions":["v1.0.0"], "updateType":"HTTPS"}
    ]})", newModels), SEED_OK);

    manager.installModelConfigs_.clear();
    ASSERT_EQ(manager.LoadInstallModelsFile(), SEED_OK);
    ModelConfig plugin;
    ASSERT_EQ(manager.GetModelConfig("builtin_plugin", plugin), SEED_OK);
    // The file alone does not bring the descriptor back.
    ASSERT_FALSE(plugin.romInstall);
    ASSERT_NE(plugin.otaPath, pluginEntry.otaPath);

    ASSERT_EQ(manager.ReattachBuiltInDescriptors({ romEntry, pluginEntry }), SEED_OK);
    ASSERT_EQ(manager.GetModelConfig("builtin_plugin", plugin), SEED_OK);
    EXPECT_TRUE(plugin.romInstall);
    EXPECT_EQ(plugin.romPath, pluginEntry.romPath);
    EXPECT_EQ(plugin.otaPath, pluginEntry.otaPath);
    EXPECT_EQ(plugin.modelFiles, pluginEntry.modelFiles);
    EXPECT_EQ(plugin.updateType, UpdateType::PLUGIN);
    EXPECT_EQ(plugin.modelVersionCode, SEED_BUILT_IN_VERSION);

    // Listed by the cloud: HTTPS now, with the cloud runtime values.
    ModelConfig listed;
    ASSERT_EQ(manager.GetModelConfig("builtin_rom", listed), SEED_OK);
    EXPECT_EQ(listed.updateType, UpdateType::HTTPS);
    EXPECT_FALSE(listed.romInstall);
    EXPECT_FALSE(listed.downloadUrl.empty());
}

// An install flushed for a carried-over built-in entry keeps the built-in
// version spelling as well; the strict version check only applies to HTTPS
// entries. Before the fix the flush was ignored and the entry fell back to
// the version it was seeded with.
HWTEST_F(CloudConfigSeedBaselineTest, FlushKeepsBuiltInVersionOfCarriedOverEntry001, TestSize.Level1)
{
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    ASSERT_EQ(manager.SeedBaseline(
        { SeedMakeEntry("builtin_plugin", UpdateType::PLUGIN, SEED_BUILT_IN_VERSION) }), SEED_OK);
    ModelConfig installed;
    ASSERT_EQ(manager.GetModelConfig("builtin_plugin", installed), SEED_OK);
    installed.modelVersionCode = "1000260617";
    ASSERT_EQ(manager.FlushModelConfig({ installed }, true), SEED_OK);

    ModelConfig flushed;
    ASSERT_EQ(manager.GetModelConfig("builtin_plugin", flushed), SEED_OK);
    EXPECT_EQ(flushed.modelVersionCode, "1000260617");
    // Persisted like every installed version.
    manager.installModelConfigs_.clear();
    ASSERT_EQ(manager.LoadInstallModelsFile(), SEED_OK);
    ASSERT_EQ(manager.GetModelConfig("builtin_plugin", flushed), SEED_OK);
    EXPECT_EQ(flushed.modelVersionCode, "1000260617");
}

// A flush that carries an empty version (for example a callback without one)
// does not overwrite the version of a carried-over built-in entry. Before the
// fix the empty string was written to the preferences and to the memory
// table: the entry read as installed in memory and as not installed after a
// reload.
HWTEST_F(CloudConfigSeedBaselineTest, FlushIgnoresEmptyVersionOfCarriedOverEntry001, TestSize.Level1)
{
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    ASSERT_EQ(manager.SeedBaseline(
        { SeedMakeEntry("builtin_plugin", UpdateType::PLUGIN, SEED_BUILT_IN_VERSION) }), SEED_OK);
    ModelConfig installed;
    ASSERT_EQ(manager.GetModelConfig("builtin_plugin", installed), SEED_OK);
    installed.modelVersionCode = "";
    ASSERT_EQ(manager.FlushModelConfig({ installed }, true), SEED_OK);

    ModelConfig flushed;
    ASSERT_EQ(manager.GetModelConfig("builtin_plugin", flushed), SEED_OK);
    EXPECT_EQ(flushed.modelVersionCode, SEED_BUILT_IN_VERSION);
    manager.installModelConfigs_.clear();
    ASSERT_EQ(manager.LoadInstallModelsFile(), SEED_OK);
    ASSERT_EQ(manager.GetModelConfig("builtin_plugin", flushed), SEED_OK);
    EXPECT_EQ(flushed.modelVersionCode, SEED_BUILT_IN_VERSION);
}

// A built-in entry that the cloud lists becomes an ordinary cloud (HTTPS)
// entry in the same merge, not only after the next reload: the built-in
// descriptor (ROM path, files, pre-install flag) is dropped and the entry is
// reported like a new cloud model, so that its status is initialised as "not
// downloaded". Before the fix the descriptor stayed in memory until the
// process restarted.
HWTEST_F(CloudConfigSeedBaselineTest, MergeDropsBuiltInDescriptorOfCloudListedEntry001, TestSize.Level1)
{
    const ModelConfig romEntry = SeedMakeBuiltInEntry("builtin_rom", UpdateType::CLOUD_ROM);
    const ModelConfig pluginEntry = SeedMakeBuiltInEntry("builtin_plugin", UpdateType::PLUGIN);
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    ASSERT_EQ(manager.SeedBaseline({ romEntry, pluginEntry }), SEED_OK);
    std::vector<std::string> newModels;
    ASSERT_EQ(manager.MergeSupportList(R"({"modellist":[
        {"modelName":"builtin_rom", "enable":true, "supportVersions":["v1.0.0"], "updateType":"HTTPS"}
    ]})", newModels), SEED_OK);

    ModelConfig listed;
    ASSERT_EQ(manager.GetModelConfig("builtin_rom", listed), SEED_OK);
    EXPECT_EQ(listed.updateType, UpdateType::HTTPS);
    EXPECT_FALSE(listed.romInstall);
    EXPECT_TRUE(listed.romPath.empty());
    EXPECT_TRUE(listed.modelFiles.empty());
    EXPECT_FALSE(listed.downloadUrl.empty());
    // The version follows the HTTPS rule: the built-in spelling is not a cloud version.
    EXPECT_EQ(listed.modelVersionCode, MMS_MODEL_VERSION_UNINSTALLED);
    // Reported like a new cloud model: only the listed entry, nothing else.
    ASSERT_EQ(newModels.size(), 1u);
    EXPECT_EQ(newModels[0], "builtin_rom");

    // The entry the cloud did not list keeps its built-in descriptor.
    ModelConfig plugin;
    ASSERT_EQ(manager.GetModelConfig("builtin_plugin", plugin), SEED_OK);
    EXPECT_EQ(plugin.updateType, UpdateType::PLUGIN);
    EXPECT_TRUE(plugin.romInstall);
    EXPECT_EQ(plugin.romPath, pluginEntry.romPath);
    EXPECT_EQ(plugin.modelVersionCode, SEED_BUILT_IN_VERSION);

    // The same state a reload produces: nothing is left to the next start.
    manager.installModelConfigs_.clear();
    ASSERT_EQ(manager.LoadInstallModelsFile(), SEED_OK);
    ModelConfig reloaded;
    ASSERT_EQ(manager.GetModelConfig("builtin_rom", reloaded), SEED_OK);
    EXPECT_EQ(reloaded.updateType, listed.updateType);
    EXPECT_EQ(reloaded.romInstall, listed.romInstall);
    EXPECT_EQ(reloaded.romPath, listed.romPath);
    EXPECT_EQ(reloaded.modelFiles, listed.modelFiles);
    EXPECT_EQ(reloaded.modelVersionCode, listed.modelVersionCode);
    EXPECT_EQ(reloaded.downloadUrl, listed.downloadUrl);
}

// Through the facade: InitModelConfig seeds an empty cloud table from the
// built-in list, mapping the installed state the way the local backend
// reports it.
HWTEST_F(CloudConfigSeedBaselineTest, SeedBaselineInitSeedsFromBuiltInList001, TestSize.Level1)
{
    if (!FileUtils::IsExistPath(MMS_CLOUD_SERVER_CONFIG_PATH)) {
        GTEST_SKIP() << "cloud config descriptor not present, cloud backend inactive";
    }
    ASSERT_EQ(ModelConfigManager::GetInstance().InitModelConfig(), SEED_OK);

    std::vector<ModelConfig> builtIn;
    LocalModelConfigManager::GetInstance().GetAllModelConfig(builtIn);
    if (builtIn.empty()) {
        GTEST_SKIP() << "no built-in model list on this device";
    }
    std::vector<ModelConfig> cloud;
    CloudConfigManager::GetInstance().GetAllModelConfig(cloud);
    ASSERT_EQ(cloud.size(), builtIn.size());
    for (const auto &local : builtIn) {
        ModelConfig seeded;
        ASSERT_EQ(CloudConfigManager::GetInstance().GetModelConfig(local.modelName, seeded), SEED_OK) <<
            local.modelName;
        EXPECT_EQ(seeded.updateType, local.updateType) << local.modelName;
        ModelConfig installed;
        bool isInstalled = LocalModelConfigManager::GetInstance().GetInstallModelConfig(
            local.modelName, installed) == SEED_OK;
        if (isInstalled) {
            EXPECT_EQ(seeded.modelVersionCode, installed.modelVersionCode) << local.modelName;
            EXPECT_EQ(CloudConfigManager::GetInstance().GetInstallModelConfig(local.modelName, seeded), SEED_OK) <<
                local.modelName;
        } else {
            EXPECT_EQ(seeded.modelVersionCode, MMS_MODEL_VERSION_UNINSTALLED) << local.modelName;
            EXPECT_EQ(CloudConfigManager::GetInstance().GetInstallModelConfig(local.modelName, seeded),
                static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)) << local.modelName;
        }
    }
    // The seed writes no sandbox file.
    EXPECT_FALSE(FileUtils::IsExistPath(SEED_TARGET_PATH));
}

// Restart after a successful fetch: the table loads from the sandbox file and
// the baseline is not merged into it.
HWTEST_F(CloudConfigSeedBaselineTest, SeedBaselineInitKeepsLoadedTable001, TestSize.Level1)
{
    if (!FileUtils::IsExistPath(MMS_CLOUD_SERVER_CONFIG_PATH)) {
        GTEST_SKIP() << "cloud config descriptor not present, cloud backend inactive";
    }
    SeedWriteFile(SEED_TARGET_PATH, R"({"modellist":[{"modelName":")" + std::string(SEED_MARKER_NAME) +
        R"(", "enable":true, "supportVersions":["v1.0.0"], "updateType":"HTTPS"}]})");
    ASSERT_EQ(ModelConfigManager::GetInstance().InitModelConfig(), SEED_OK);

    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    ModelConfig marker;
    ASSERT_EQ(manager.GetModelConfig(SEED_MARKER_NAME, marker), SEED_OK);
    EXPECT_EQ(marker.updateType, UpdateType::HTTPS);
    std::vector<ModelConfig> builtIn;
    LocalModelConfigManager::GetInstance().GetAllModelConfig(builtIn);
    for (const auto &local : builtIn) {
        ModelConfig notSeeded;
        EXPECT_NE(manager.GetModelConfig(local.modelName, notSeeded), SEED_OK) << local.modelName;
    }
    // Nothing was written either.
    EXPECT_NE(SeedReadFile(SEED_TARGET_PATH).find(SEED_MARKER_NAME), std::string::npos);
}

// Through the facade after a restart: a carried-over built-in entry takes its
// descriptor back from the built-in list during InitModelConfig. Needs the
// cloud descriptor and a PLUGIN/CLOUD_ROM model in the built-in list.
HWTEST_F(CloudConfigSeedBaselineTest, InitReattachesBuiltInDescriptorAfterReload001, TestSize.Level1)
{
    if (!FileUtils::IsExistPath(MMS_CLOUD_SERVER_CONFIG_PATH)) {
        GTEST_SKIP() << "cloud config descriptor not present, cloud backend inactive";
    }
    ASSERT_EQ(LocalModelConfigManager::GetInstance().InitModelConfig(), SEED_OK);
    std::vector<ModelConfig> builtIn;
    LocalModelConfigManager::GetInstance().GetAllModelConfig(builtIn);
    ModelConfig carried;
    for (const auto &entry : builtIn) {
        if (entry.updateType != UpdateType::HTTPS) {
            carried = entry;
            break;
        }
    }
    if (carried.modelName.empty()) {
        GTEST_SKIP() << "no PLUGIN/CLOUD_ROM model in the built-in list on this device";
    }
    SeedWriteFile(SEED_TARGET_PATH, R"({"modellist":[{"modelName":")" + carried.modelName +
        R"(", "enable":true, "supportVersions":[], "updateType":")" +
        (carried.updateType == UpdateType::CLOUD_ROM ? "CLOUD_ROM" : "PLUGIN") + R"("}]})");

    ASSERT_EQ(ModelConfigManager::GetInstance().InitModelConfig(), SEED_OK);

    ModelConfig seeded;
    ASSERT_EQ(CloudConfigManager::GetInstance().GetModelConfig(carried.modelName, seeded), SEED_OK);
    EXPECT_EQ(seeded.updateType, carried.updateType);
    EXPECT_TRUE(seeded.romInstall) << carried.modelName;
    EXPECT_EQ(seeded.romPath, carried.romPath) << carried.modelName;
    EXPECT_EQ(seeded.modelFiles, carried.modelFiles) << carried.modelName;
    // The file itself is not rewritten by the init.
    EXPECT_NE(SeedReadFile(SEED_TARGET_PATH).find(carried.modelName), std::string::npos);
}

// Restart with a broken sandbox file: the load is rejected, the table is empty
// again and the baseline is seeded once more (idempotent fallback).
HWTEST_F(CloudConfigSeedBaselineTest, SeedBaselineInvalidFileReseedsOnRestart001, TestSize.Level1)
{
    if (!FileUtils::IsExistPath(MMS_CLOUD_SERVER_CONFIG_PATH)) {
        GTEST_SKIP() << "cloud config descriptor not present, cloud backend inactive";
    }
    const std::string broken = "{\"modellist\":[{\"modelName\":\"bro";
    SeedWriteFile(SEED_TARGET_PATH, broken);
    ASSERT_EQ(ModelConfigManager::GetInstance().InitModelConfig(), SEED_OK);

    std::vector<ModelConfig> builtIn;
    LocalModelConfigManager::GetInstance().GetAllModelConfig(builtIn);
    std::vector<ModelConfig> cloud;
    CloudConfigManager::GetInstance().GetAllModelConfig(cloud);
    ASSERT_EQ(cloud.size(), builtIn.size());
    // The broken file is left as is: the seed never writes to disk.
    EXPECT_EQ(SeedReadFile(SEED_TARGET_PATH), broken);
}

// After a seed the list is no longer "missing", so the first fetch is not
// forced; it still runs because no refresh has ever been recorded.
HWTEST_F(CloudConfigSeedBaselineTest, SeedBaselineFirstFetchStillDueAfterSeed001, TestSize.Level1)
{
    if (!FileUtils::IsExistPath(MMS_CLOUD_SERVER_CONFIG_PATH)) {
        GTEST_SKIP() << "cloud config descriptor not present, cloud backend inactive";
    }
    ASSERT_EQ(ModelConfigManager::GetInstance().InitModelConfig(), SEED_OK);
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    // Init used a fresh timestamp above: the daily gate is closed.
    EXPECT_FALSE(manager.IsRefreshDue());
    // First start after a data wipe: no timestamp yet, the fetch is due.
    PreferenceManager::GetInstance().SetPreferenceInt64(PREF_KEY_CLOUD_REFRESH_TIME, 0);
    EXPECT_TRUE(manager.IsRefreshDue());
}
#endif // MMS_USE_CLOUD_CONFIG


}  // namespace ModelManagerService
}  // namespace OHOS
