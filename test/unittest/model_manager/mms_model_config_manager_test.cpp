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
#include "file_utils.h"
#include "mms_error_code.h"
#include "preference_manager.h"
#include "cJSON.h"
#include <filesystem>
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

/**
 * @tc.name: ConvertModelTypeToStrAllCases001
 * @tc.desc: Every AdapterFrameworkType maps to its string name, unknown values fall back to UNKNOWN.
 * @tc.type: FUNC
 */
HWTEST_F(ModelConfigManagerCommonTest, ConvertModelTypeToStrAllCases001, TestSize.Level1)
{
    ModelConfigManager& manager = ModelConfigManager::GetInstance();
    EXPECT_EQ(manager.ConvertModelTypeToStr(AdapterFrameworkType::FRAMEWORK_CANN_OMC), "OMC");
    EXPECT_EQ(manager.ConvertModelTypeToStr(AdapterFrameworkType::FRAMEWORK_CANN_OM), "OM");
    EXPECT_EQ(manager.ConvertModelTypeToStr(AdapterFrameworkType::FRAMEWORK_MSL), "MSL");
    EXPECT_EQ(manager.ConvertModelTypeToStr(static_cast<AdapterFrameworkType>(999)), "UNKNOWN");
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
    EXPECT_EQ(CloudConfigManager::GetInstance().FlushModelConfig(modelConfigs, true),
        static_cast<int32_t>(MMSError::E_OK));
}
#endif // MMS_USE_CLOUD_CONFIG


// ---------------------------------------------------------------------------
// Migrated from config-manager suite: backend-independent
// install-dir resolution exposed through the facade's public static API.
// ---------------------------------------------------------------------------

/**
 * @tc.name: GetInstallModelDirBranches001
 * @tc.desc: GetInstallModelDir returns "" for ROM installs, otaPath for cloudRom, version dir for plugin
 * @tc.type: FUNC
 */
HWTEST_F(ModelConfigManagerCommonTest, GetInstallModelDirBranches001, TestSize.Level1)
{
    ModelConfig config;
    config.modelName = "dirmodel";
    config.otaPath = "/data/service/el1/public/dcas_service/models/dirmodel/";
    config.modelVersionCode = "1000";
    // ROM preinstalled: never an aging target
    config.romInstall = true;
    EXPECT_EQ(ModelConfigManager::GetInstallModelDir(config), "");
    // CLOUD_ROM: install dir is the otaPath itself
    config.romInstall = false;
    config.updateType = UpdateType::CLOUD_ROM;
    std::string cloudDir = ModelConfigManager::GetInstallModelDir(config);
    EXPECT_NE(cloudDir.find("dirmodel"), std::string::npos);
    EXPECT_EQ(cloudDir.find("1000"), std::string::npos);
    // plugin: install dir adds the version level
    config.updateType = UpdateType::PLUGIN;
    std::string pluginDir = ModelConfigManager::GetInstallModelDir(config);
    EXPECT_NE(pluginDir.find("dirmodel/1000"), std::string::npos);
}

/**
 * @tc.name: ModelConfigManager_GetInstallModelDir_001
 * @tc.desc: GetInstallModelDir returns empty for ROM installs and otaPath for CloudROM.
 * @tc.type: FUNC
 */
HWTEST_F(ModelConfigManagerCommonTest, ModelConfigManager_GetInstallModelDir_001, TestSize.Level1)
{
    ModelConfig romCfg;
    romCfg.modelName = "dir_rom_model";
    romCfg.otaPath = "/data/local/tmp/dir/";
    romCfg.modelVersionCode = "v1";
    romCfg.modelEnable = true;
    romCfg.romInstall = true;
    romCfg.updateType = UpdateType::PLUGIN;
    romCfg.network = NetworkType::NETWORK_ONLY_WIFI;
    EXPECT_TRUE(ModelConfigManager::GetInstallModelDir(romCfg).empty());

    ModelConfig cloudCfg;
    cloudCfg.modelName = "dir_cloud_model";
    cloudCfg.otaPath = "/data/local/tmp/cloud/";
    cloudCfg.modelVersionCode = "v1";
    cloudCfg.modelEnable = true;
    cloudCfg.romInstall = false;
    cloudCfg.updateType = UpdateType::CLOUD_ROM;
    cloudCfg.network = NetworkType::NETWORK_ONLY_WIFI;
    std::string dir = ModelConfigManager::GetInstallModelDir(cloudCfg);
    EXPECT_NE(dir.find("cloud"), std::string::npos);
}

// ---------------------------------------------------------------------------
// model_version_utils coverage: these helpers are also referenced by the closed
// cloud-config suite, but that suite is guarded by MMS_USE_CLOUD_CONFIG and does
// not run in the default UT build, leaving the whole functions unexecuted.
// Duplicate them here unconditionally so the pure version logic is exercised.
// ---------------------------------------------------------------------------

/**
 * @tc.name: VersionUtils_GetLatestVersion_002
 * @tc.desc: GetLatestVersion skips invalid entries and picks the greatest major/minor/patch
 * @tc.type: FUNC
 */
HWTEST_F(ModelConfigManagerCommonTest, VersionUtils_GetLatestVersion_002, TestSize.Level1)
{
    // invalid entries are skipped (v.valid == false)
    std::vector<std::string> versions = {"garbage", "1.2.3", "v1.0.0", "v1.0.5", "v1.2.0", "v2.0.0"};
    ModelVersion latest = GetLatestVersion(versions);
    EXPECT_TRUE(latest.valid);
    EXPECT_EQ(latest.major, 2);
    EXPECT_EQ(latest.minor, 0);
    EXPECT_EQ(latest.patch, 0);

    // equal major, larger minor wins
    ModelVersion minorWin = GetLatestVersion({"v1.1.0", "v1.3.0", "v1.2.9"});
    EXPECT_TRUE(minorWin.valid);
    EXPECT_EQ(minorWin.minor, 3);
    EXPECT_EQ(minorWin.patch, 0);

    // equal major and minor, larger patch wins
    ModelVersion patchWin = GetLatestVersion({"v1.2.3", "v1.2.7", "v1.2.5"});
    EXPECT_TRUE(patchWin.valid);
    EXPECT_EQ(patchWin.patch, 7);
}

/**
 * @tc.name: VersionUtils_GetLatestVersion_003
 * @tc.desc: GetLatestVersion returns an invalid version for empty/all-invalid input and never
 *           downgrades (lower candidate after the best is kept)
 * @tc.type: FUNC
 */
HWTEST_F(ModelConfigManagerCommonTest, VersionUtils_GetLatestVersion_003, TestSize.Level1)
{
    EXPECT_FALSE(GetLatestVersion({}).valid);
    EXPECT_FALSE(GetLatestVersion({"bad", "v", "v1.x.0"}).valid);

    // first valid initialises best, following lower candidates keep the best unchanged
    ModelVersion kept = GetLatestVersion({"v2.1.0", "v1.9.9", "v2.0.0"});
    EXPECT_TRUE(kept.valid);
    EXPECT_EQ(kept.major, 2);
    EXPECT_EQ(kept.minor, 1);
    EXPECT_EQ(kept.patch, 0);
}

/**
 * @tc.name: VersionUtils_GetLatestVersionForMajor_002
 * @tc.desc: GetLatestVersionForMajor filters by major and applies minor/patch tie-breaking
 * @tc.type: FUNC
 */
HWTEST_F(ModelConfigManagerCommonTest, VersionUtils_GetLatestVersionForMajor_002, TestSize.Level1)
{
    std::vector<std::string> versions = {"bad", "v1.0.0", "v1.5.2", "v2.1.0", "v1.5.9"};
    ModelVersion v1 = GetLatestVersionForMajor(versions, 1);
    EXPECT_TRUE(v1.valid);
    EXPECT_EQ(v1.minor, 5);
    EXPECT_EQ(v1.patch, 9);

    // equal minor, larger patch wins explicitly
    ModelVersion patchWin = GetLatestVersionForMajor({"v1.5.1", "v1.5.4"}, 1);
    EXPECT_TRUE(patchWin.valid);
    EXPECT_EQ(patchWin.patch, 4);

    // no matching major -> invalid
    EXPECT_FALSE(GetLatestVersionForMajor(versions, 9).valid);
    EXPECT_FALSE(GetLatestVersionForMajor({}, 1).valid);
}

/**
 * @tc.name: VersionUtils_IsSameMajorUpdate_002
 * @tc.desc: IsSameMajorUpdate handles invalid installed, minor bump, patch bump, no-update and
 *           unknown-major cases
 * @tc.type: FUNC
 */
HWTEST_F(ModelConfigManagerCommonTest, VersionUtils_IsSameMajorUpdate_002, TestSize.Level1)
{
    std::vector<std::string> versions = {"v1.0.0", "v1.5.0", "v2.1.0"};
    // invalid installed -> false (short-circuit before querying)
    EXPECT_FALSE(IsSameMajorUpdate(ModelVersion(), versions));
    // newer minor within the same major
    EXPECT_TRUE(IsSameMajorUpdate(ParseModelVersion("v1.2.0"), versions));
    // equal minor but newer patch
    EXPECT_TRUE(IsSameMajorUpdate(ParseModelVersion("v1.5.0"), {"v1.5.3"}));
    // already newest -> no update
    EXPECT_FALSE(IsSameMajorUpdate(ParseModelVersion("v1.5.3"), {"v1.5.0", "v1.5.3"}));
    // no version for that major -> latest invalid -> false
    EXPECT_FALSE(IsSameMajorUpdate(ParseModelVersion("v3.0.0"), versions));
}

/**
 * @tc.name: ResolveLatestVersion_SkipsNonOm_501
 * @tc.desc: non-.om model files are skipped while a version dir with .om is selected (line 166 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelConfigManagerCommonTest, ResolveLatestVersion_SkipsNonOm_501, TestSize.Level1)
{
    namespace fs = std::filesystem;
    std::string root = "/data/local/tmp/mms_r5_verdir/";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root + "1", ec);
    ASSERT_FALSE(ec);
    {
        std::ofstream ofs(root + "1/model.om", std::ios::out | std::ios::trunc);
        ofs << "dummy";
    }
    ModelConfig config;
    config.otaPath = root;
    config.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    // The first entry is not an .om source file and exercises the skip branch.
    config.modelFiles = { "readme.txt", "model.om" };

    std::string version;
    EXPECT_TRUE(ModelConfigManager::ResolveLatestVersionFromInstallDir(config, version));
    EXPECT_EQ(version, "1");
    fs::remove_all(root, ec);
}

/**
 * @tc.name: ResolveLatestVersion_IterError_502
 * @tc.desc: a non-directory otaPath makes the directory iteration fail (line 187 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelConfigManagerCommonTest, ResolveLatestVersion_IterError_502, TestSize.Level1)
{
    std::string filePath = "/data/local/tmp/mms_r5_verfile.txt";
    {
        std::ofstream ofs(filePath, std::ios::out | std::ios::trunc);
        ofs << "dummy";
    }
    ModelConfig config;
    config.otaPath = filePath;  // regular file, not a directory
    config.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    config.modelFiles = { "model.om" };

    std::string version;
    EXPECT_FALSE(ModelConfigManager::ResolveLatestVersionFromInstallDir(config, version));
    std::error_code ec;
    std::filesystem::remove(filePath, ec);
}

// ---------------------------------------------------------------------------
// Round 6: operand-level coverage of ResolveLatestVersionFromInstallDir.
// ---------------------------------------------------------------------------
namespace {
void MakeVersionDir(const std::string &root, const std::string &name, bool withOm = true)
{
    std::error_code ec;
    std::filesystem::create_directories(root + name, ec);
    if (withOm) {
        std::ofstream ofs(root + name + "/model.om", std::ios::out | std::ios::trunc);
        ofs << "dummy";
    }
}
}  // namespace

/**
 * @tc.name: ResolveLatestVersion_OtaPathEmpty_503
 * @tc.desc: an empty otaPath short-circuits the validity check (line 181 first operand)
 * @tc.type: FUNC
 */
HWTEST_F(ModelConfigManagerCommonTest, ResolveLatestVersion_OtaPathEmpty_503, TestSize.Level1)
{
    ModelConfig config;
    config.otaPath.clear();
    config.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    config.modelFiles = { "model.om" };
    std::string version;
    EXPECT_FALSE(ModelConfigManager::ResolveLatestVersionFromInstallDir(config, version));
}

/**
 * @tc.name: ResolveLatestVersion_NonOmType_504
 * @tc.desc: a non-CANN_OM model type short-circuits (line 181 second operand)
 * @tc.type: FUNC
 */
HWTEST_F(ModelConfigManagerCommonTest, ResolveLatestVersion_NonOmType_504, TestSize.Level1)
{
    ModelConfig config;
    config.otaPath = "/data/local/tmp";
    config.modelType = AdapterFrameworkType::FRAMEWORK_MSL;
    config.modelFiles = { "model.om" };
    std::string version;
    EXPECT_FALSE(ModelConfigManager::ResolveLatestVersionFromInstallDir(config, version));
}

/**
 * @tc.name: ResolveLatestVersion_ModelFilesEmpty_505
 * @tc.desc: an empty modelFiles list short-circuits (line 181 third operand)
 * @tc.type: FUNC
 */
HWTEST_F(ModelConfigManagerCommonTest, ResolveLatestVersion_ModelFilesEmpty_505, TestSize.Level1)
{
    ModelConfig config;
    config.otaPath = "/data/local/tmp";
    config.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    config.modelFiles.clear();
    std::string version;
    EXPECT_FALSE(ModelConfigManager::ResolveLatestVersionFromInstallDir(config, version));
}

/**
 * @tc.name: ResolveLatestVersion_HiddenDirSkipped_506
 * @tc.desc: hidden directories are skipped while a valid version dir is selected (line 199)
 * @tc.type: FUNC
 */
HWTEST_F(ModelConfigManagerCommonTest, ResolveLatestVersion_HiddenDirSkipped_506, TestSize.Level1)
{
    std::string root = "/data/local/tmp/mms_r6_hidden/";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    MakeVersionDir(root, ".hidden");
    MakeVersionDir(root, "1");
    ModelConfig config;
    config.otaPath = root;
    config.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    config.modelFiles = { "model.om" };
    std::string version;
    EXPECT_TRUE(ModelConfigManager::ResolveLatestVersionFromInstallDir(config, version));
    EXPECT_EQ(version, "1");
    std::filesystem::remove_all(root, ec);
}

/**
 * @tc.name: ResolveLatestVersion_RegularFileEntrySkipped_507
 * @tc.desc: a regular file entry is skipped by the directory check (line 195)
 * @tc.type: FUNC
 */
HWTEST_F(ModelConfigManagerCommonTest, ResolveLatestVersion_RegularFileEntrySkipped_507, TestSize.Level1)
{
    std::string root = "/data/local/tmp/mms_r6_fileentry/";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root, ec);
    {
        std::ofstream ofs(root + "not_a_dir", std::ios::out | std::ios::trunc);
        ofs << "x";
    }
    MakeVersionDir(root, "1");
    ModelConfig config;
    config.otaPath = root;
    config.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    config.modelFiles = { "model.om" };
    std::string version;
    EXPECT_TRUE(ModelConfigManager::ResolveLatestVersionFromInstallDir(config, version));
    EXPECT_EQ(version, "1");
    std::filesystem::remove_all(root, ec);
}

/**
 * @tc.name: ResolveLatestVersion_NumericCompare_508
 * @tc.desc: numeric version dirs compare by value (10 > 2) (line 154/211)
 * @tc.type: FUNC
 */
HWTEST_F(ModelConfigManagerCommonTest, ResolveLatestVersion_NumericCompare_508, TestSize.Level1)
{
    std::string root = "/data/local/tmp/mms_r6_numeric/";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    MakeVersionDir(root, "2");
    MakeVersionDir(root, "10");
    ModelConfig config;
    config.otaPath = root;
    config.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    config.modelFiles = { "model.om" };
    std::string version;
    EXPECT_TRUE(ModelConfigManager::ResolveLatestVersionFromInstallDir(config, version));
    EXPECT_EQ(version, "10");
    std::filesystem::remove_all(root, ec);
}

/**
 * @tc.name: ResolveLatestVersion_NonNumericMtimeFallback_509
 * @tc.desc: non-numeric version dirs fall back to mtime/lexical tie-break (line 154 first operand)
 * @tc.type: FUNC
 */
HWTEST_F(ModelConfigManagerCommonTest, ResolveLatestVersion_NonNumericMtimeFallback_509, TestSize.Level1)
{
    std::string root = "/data/local/tmp/mms_r6_nonnum/";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    MakeVersionDir(root, "v1");
    MakeVersionDir(root, "v2");
    ModelConfig config;
    config.otaPath = root;
    config.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    config.modelFiles = { "model.om" };
    std::string version;
    EXPECT_TRUE(ModelConfigManager::ResolveLatestVersionFromInstallDir(config, version));
    EXPECT_FALSE(version.empty());
    std::filesystem::remove_all(root, ec);
}

}  // namespace ModelManagerService
}  // namespace OHOS
