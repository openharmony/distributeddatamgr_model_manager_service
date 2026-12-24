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

#define private public
#include <fstream>
#include <string>
#include <vector>
#include <gtest/gtest.h>
#include "file_utils.h"
#include "local_model_config_manager.h"
#include "model_config_manager.h"
#include "model_file_manager.h"
#include "model_status_manager.h"
#include "preference_manager.h"
#undef private

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {

constexpr const char* MMS_MODEL_ROOT = "/data/service/el1/public/dcas_service/models/";

// Startup stale-record reconciliation (EX-15/AC-4.4/AC-4.5): the reconciliation
// must clear only records whose install dir is unambiguously gone, and never
// delete any file. Seeding goes
// through the real LocalModelConfigManager map (the facade selects it when no
// cloud server descriptor exists in the test sandbox).
class MmsModelStaleRecordTest : public ::testing::Test {
protected:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}

    // model names whose models/<name> dir was created by MakeDir; swept in TearDown
    static std::vector<std::string> createdModelNames_;

    static ModelConfig MakeConfig(const std::string &name)
    {
        ModelConfig config;
        config.modelName = name;
        // mirrored download layout: sandbox models/<name>/ as otaPath
        config.otaPath = std::string(MMS_MODEL_ROOT) + name + "/";
        config.romPath = "/system/usr/dcas";
        config.modelVersionCode = "1110001000";
        config.modelFiles = {"file1.bin"};
        config.serviceName = "dcas_service";
        config.cloudVersion = "1.0";
        config.modelEnable = true;
        config.romInstall = false;
        return config;
    }

    static std::string MakeDir(const std::string &path)
    {
        FileUtils::DeleteDir(path);
        if (!FileUtils::IsExistPath(path)) {
            FileUtils::CreateDirectory(path, 0700);
        }
        registeredDirs_.push_back(path);
        return path;
    }

    static bool TouchFile(const std::string &path)
    {
        std::ofstream file(path);
        return file.is_open();
    }

    static std::string InstallDirOf(const ModelConfig &config)
    {
        return FileUtils::NormalizePath(config.otaPath + "/" + config.modelVersionCode);
    }

    void SetUp() override
    {
        // SetModelStatus persists via PreferenceManager; it must be initialized first
        ASSERT_TRUE(PreferenceManager::GetInstance().InitPreference());
        // like the real service (ModelFileManager::Init), create model_ota_config.json in
        // a fresh sandbox: FlushModelConfig would fail on a missing config file
        ModelConfigManager::GetInstance().InitModelConfig();
    }
    void TearDown() override
    {
        for (const std::string &name : createdModelNames_) {
            FileUtils::DeleteDir(std::string(MMS_MODEL_ROOT) + name);
        }
        createdModelNames_.clear();
        for (const std::string &dir : registeredDirs_) {
            FileUtils::DeleteDir(dir);
        }
        registeredDirs_.clear();
        for (const std::string &name : seededModelNames_) {
            LocalModelConfigManager::GetInstance().otaModelConfigs_.erase(name);
            // leave a clean UNDOWNLOADED status behind; failing states stay but with a
            // per-case unique name they cannot collide with later cases
        }
        seededModelNames_.clear();
    }

    // registers a record for teardown; like the OTA flow, the record lives in otaModelConfigs_
    static void SeedOtaRecord(const ModelConfig &config)
    {
        LocalModelConfigManager::GetInstance().otaModelConfigs_[config.modelName] = config;
        seededModelNames_.push_back(config.modelName);
    }

    static void MakeModelDirTree(const std::string &name)
    {
        MakeDir(std::string(MMS_MODEL_ROOT) + name + "/1110001000");
        createdModelNames_.push_back(name);
    }

    static size_t OtaRecordCount(const std::string &name)
    {
        return LocalModelConfigManager::GetInstance().otaModelConfigs_.count(name);
    }

    static std::vector<std::string> registeredDirs_;
    static std::vector<std::string> seededModelNames_;
};

std::vector<std::string> MmsModelStaleRecordTest::createdModelNames_;
std::vector<std::string> MmsModelStaleRecordTest::registeredDirs_;
std::vector<std::string> MmsModelStaleRecordTest::seededModelNames_;

/**
 * @tc.name: StaleOtaRecordCleaned001
 * @tc.desc: A record whose install dir is unambiguously gone is cleaned and the
 *           status reset to UNDOWNLOADED (EX-15/AC-4.4)
 * @tc.type: FUNC
 */
HWTEST_F(MmsModelStaleRecordTest, StaleOtaRecordCleaned001, TestSize.Level1)
{
    ModelConfig staleConfig = MakeConfig("stale_cleaned_model");
    SeedOtaRecord(staleConfig);
    // no dir is created for the stale model at all

    // healthy record for another model: must not be touched
    ModelConfig healthyConfig = MakeConfig("stale_cleaned_healthy_model");
    SeedOtaRecord(healthyConfig);
    MakeModelDirTree("stale_cleaned_healthy_model");
    std::string healthyFile = InstallDirOf(healthyConfig) + "/file1.bin";
    ASSERT_TRUE(TouchFile(healthyFile));

    ModelFileManager::GetInstance().CleanStaleOtaRecords();

    EXPECT_EQ(OtaRecordCount("stale_cleaned_model"), 0U);
    EXPECT_EQ(OtaRecordCount("stale_cleaned_healthy_model"), 1U);
    EXPECT_EQ(ModelStatusManager::GetInstance().GetModelStatus("stale_cleaned_model"),
        ModelStatus::UNDOWNLOADED);
    // reconciliation never deletes files: the healthy model's file survives
    EXPECT_TRUE(FileUtils::IsExistPath(healthyFile));
}

/**
 * @tc.name: StaleOtaRecordRomSkip001
 * @tc.desc: ROM preinstalled records (empty install dir) are never reconciled (EX-15)
 * @tc.type: FUNC
 */
HWTEST_F(MmsModelStaleRecordTest, StaleOtaRecordRomSkip001, TestSize.Level1)
{
    ModelConfig romConfig = MakeConfig("stale_rom_model");
    romConfig.romInstall = true;
    SeedOtaRecord(romConfig);

    ModelFileManager::GetInstance().CleanStaleOtaRecords();

    EXPECT_EQ(OtaRecordCount("stale_rom_model"), 1U);
}

/**
 * @tc.name: StaleOtaRecordDirPresentSkip001
 * @tc.desc: A record whose install dir and files are all present is untouched (EX-15)
 * @tc.type: FUNC
 */
HWTEST_F(MmsModelStaleRecordTest, StaleOtaRecordDirPresentSkip001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("stale_present_model");
    SeedOtaRecord(config);
    MakeModelDirTree("stale_present_model");
    ASSERT_TRUE(TouchFile(InstallDirOf(config) + "/file1.bin"));

    ModelFileManager::GetInstance().CleanStaleOtaRecords();

    EXPECT_EQ(OtaRecordCount("stale_present_model"), 1U);
}

/**
 * @tc.name: StaleOtaRecordFilesMissingKeep001
 * @tc.desc: Install dir present but declared files missing: record kept, only WARN (EX-15/AC-4.5)
 * @tc.type: FUNC
 */
HWTEST_F(MmsModelStaleRecordTest, StaleOtaRecordFilesMissingKeep001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("stale_files_missing_model");
    SeedOtaRecord(config);
    MakeModelDirTree("stale_files_missing_model");
    // dir exists, file1.bin deliberately not created

    ModelFileManager::GetInstance().CleanStaleOtaRecords();

    // conservative branch: the partially damaged record must be kept
    EXPECT_EQ(OtaRecordCount("stale_files_missing_model"), 1U);
}

/**
 * @tc.name: StaleOtaRecordSiblingVersionKeep001
 * @tc.desc: Recorded version dir missing but a sibling version dir exists under the same
 *           models/<name>/: ambiguous state, record kept (EX-15/AC-4.5)
 * @tc.type: FUNC
 */
HWTEST_F(MmsModelStaleRecordTest, StaleOtaRecordSiblingVersionKeep001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("stale_sibling_model");
    SeedOtaRecord(config);
    // only a sibling version dir (not the recorded 1110001000) exists
    MakeDir(std::string(MMS_MODEL_ROOT) + "stale_sibling_model/9990000000");
    createdModelNames_.push_back("stale_sibling_model");

    ModelFileManager::GetInstance().CleanStaleOtaRecords();

    EXPECT_EQ(OtaRecordCount("stale_sibling_model"), 1U);
}

/**
 * @tc.name: StaleOtaRecordNonDirEntryCleaned001
 * @tc.desc: A non-directory entry under models/<name>/ is not a sibling version dir: the
 *           record is unambiguously stale and cleaned (EX-15)
 * @tc.type: FUNC
 */
HWTEST_F(MmsModelStaleRecordTest, StaleOtaRecordNonDirEntryCleaned001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("stale_nondir_model");
    SeedOtaRecord(config);
    std::string modelRoot = std::string(MMS_MODEL_ROOT) + "stale_nondir_model/";
    MakeDir(modelRoot);
    ASSERT_TRUE(TouchFile(modelRoot + "not_a_version_dir.txt"));

    ModelFileManager::GetInstance().CleanStaleOtaRecords();

    EXPECT_EQ(OtaRecordCount("stale_nondir_model"), 0U);
    EXPECT_EQ(ModelStatusManager::GetInstance().GetModelStatus("stale_nondir_model"),
        ModelStatus::UNDOWNLOADED);
}

/**
 * @tc.name: StaleOtaRecordInstallingStatusSkip001
 * @tc.desc: A record in a mid-install status (INSTALLING) is skipped even if the dir is
 *           missing: the layout may still be settling (EX-15/AC-4.5)
 * @tc.type: FUNC
 */
HWTEST_F(MmsModelStaleRecordTest, StaleOtaRecordInstallingStatusSkip001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("stale_installing_model");
    SeedOtaRecord(config);
    // drive the status machine along a valid path to INSTALLING
    ModelStatusManager &statusManager = ModelStatusManager::GetInstance();
    (void)statusManager.SetModelStatus(config.modelName, ModelStatus::INSTALL_FAILED);
    (void)statusManager.SetModelStatus(config.modelName, ModelStatus::INSTALLING);
    ASSERT_EQ(statusManager.GetModelStatus(config.modelName), ModelStatus::INSTALLING);

    ModelFileManager::GetInstance().CleanStaleOtaRecords();

    EXPECT_EQ(OtaRecordCount("stale_installing_model"), 1U);
}

}  // namespace ModelManagerService
}  // namespace OHOS
