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

#define private public  // NOLINT
#include <fstream>
#include <string>
#include <vector>
#include <gtest/gtest.h>
#include "file_utils.h"
#include "local_model_config_manager.h"
#include "mms_error_code.h"
#include "model_config_manager.h"
#include "model_download_info.h"
#include "model_file_manager.h"
#include "model_install_size_store.h"
#include "model_lock_guard.h"
#include "model_status_manager.h"
#include "preference_manager.h"
#undef private

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {

constexpr const char* MMS_MODEL_ROOT = "/data/service/el1/public/dcas_service/models/";
constexpr const char* CLEAN_TEST_VERSION = "1110001000";
constexpr int CLEAN_TEST_DIR_PERMISSION = 0700;

// CleanModel / GetModelList behaviour tests (SR20261008072054). Real filesystem
// with the real ModelConfigManager/ModelStatusManager/ModelInstallSizeStore so
// the delete -> config/status convergence path is exercised end to end.
class ModelFileManagerCleanTest : public ::testing::Test {
protected:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}

    static std::vector<std::string> createdModelDirs_;
    static std::vector<std::string> seededModelNames_;

    static ModelConfig MakeConfig(const std::string &name, UpdateType updateType = UpdateType::PLUGIN,
        bool romInstall = false)
    {
        ModelConfig config;
        config.modelName = name;
        config.otaPath = std::string(MMS_MODEL_ROOT) + name + "/";
        config.romPath = "/system/usr/dcas";
        config.modelVersionCode = CLEAN_TEST_VERSION;
        config.modelId = "modelId_" + name;
        config.modelFiles = {"file1.bin"};
        config.serviceName = "dcas_service";
        config.cloudVersion = "1.0";
        config.modelEnable = true;
        config.romInstall = romInstall;
        config.updateType = updateType;
        return config;
    }

    static void SeedOtaRecord(const ModelConfig &config)
    {
        LocalModelConfigManager::GetInstance().otaModelConfigs_[config.modelName] = config;
        seededModelNames_.push_back(config.modelName);
    }

    static void MakeModelDirTree(const std::string &name)
    {
        std::string versionDir = std::string(MMS_MODEL_ROOT) + name + "/" + CLEAN_TEST_VERSION;
        FileUtils::DeleteDir(std::string(MMS_MODEL_ROOT) + name);
        FileUtils::CreateDirectory(versionDir, CLEAN_TEST_DIR_PERMISSION);
        createdModelDirs_.push_back(std::string(MMS_MODEL_ROOT) + name);
    }

    static bool TouchFile(const std::string &path)
    {
        std::ofstream file(path);
        if (!file.is_open()) {
            return false;
        }
        file << "clean-test-payload";
        return true;
    }

    static std::string InstallDirOf(const ModelConfig &config)
    {
        return FileUtils::NormalizePath(config.otaPath + "/" + config.modelVersionCode);
    }

    static size_t OtaRecordCount(const std::string &name)
    {
        return LocalModelConfigManager::GetInstance().otaModelConfigs_.count(name);
    }

    void SetUp() override
    {
        ASSERT_TRUE(PreferenceManager::GetInstance().InitPreference());
        ModelConfigManager::GetInstance().InitModelConfig();
        ASSERT_EQ(ModelInstallSizeStore::GetInstance().Init(), static_cast<int32_t>(MMSError::E_OK));
    }

    void TearDown() override
    {
        for (const std::string &dir : createdModelDirs_) {
            FileUtils::DeleteDir(dir);
        }
        createdModelDirs_.clear();
        for (const std::string &name : seededModelNames_) {
            LocalModelConfigManager::GetInstance().otaModelConfigs_.erase(name);
            ModelInstallSizeStore::GetInstance().RemoveInstallSize(name);
        }
        seededModelNames_.clear();
        ModelInstallSizeStore::GetInstance().Deinit();
    }

    // Drives the status machine along a legal path to DELETE_FAILED.
    static void DriveToDeleteFailed(const std::string &name)
    {
        ModelStatusManager &statusManager = ModelStatusManager::GetInstance();
        (void)statusManager.SetModelStatus(name, ModelStatus::INSTALL_FAILED);
        (void)statusManager.SetModelStatus(name, ModelStatus::DELETING);
        (void)statusManager.SetModelStatus(name, ModelStatus::DELETE_FAILED);
    }
};

std::vector<std::string> ModelFileManagerCleanTest::createdModelDirs_;
std::vector<std::string> ModelFileManagerCleanTest::seededModelNames_;

/**
 * @tc.name: CleanDeletesModel001
 * @tc.desc: A READY model whose dir exists is deleted, its config/status converge
 *           to UNDOWNLOADED and its install-size record is invalidated (AC-2.1)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCleanTest, CleanDeletesModel001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("clean_delete_model");
    SeedOtaRecord(config);
    MakeModelDirTree(config.modelName);
    ASSERT_TRUE(TouchFile(InstallDirOf(config) + "/file1.bin"));
    ASSERT_EQ(ModelStatusManager::GetInstance().SetModelStatus(config.modelName, ModelStatus::READY),
        static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(ModelInstallSizeStore::GetInstance().SetInstallSize(config.modelName, 4096),
        static_cast<int32_t>(MMSError::E_OK));

    ModelDownloadInfo info(config.modelName);
    EXPECT_EQ(ModelFileManager::GetInstance().CleanModel(info), static_cast<int32_t>(MMSError::E_OK));

    EXPECT_FALSE(FileUtils::IsExistPath(InstallDirOf(config)));
    EXPECT_EQ(OtaRecordCount(config.modelName), 0U);
    EXPECT_EQ(ModelStatusManager::GetInstance().GetModelStatus(config.modelName), ModelStatus::UNDOWNLOADED);

    uint64_t size = 0;
    bool hasRecord = true;
    EXPECT_EQ(ModelInstallSizeStore::GetInstance().GetInstallSize(config.modelName, size, hasRecord),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(hasRecord);
}

/**
 * @tc.name: CleanInUseReturnsInvalidState001
 * @tc.desc: A model directory held under a shared lock by a loaded runtime cannot
 *           be cleaned and returns E_MODEL_IN_USE (AC-2.2)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCleanTest, CleanInUseReturnsInvalidState001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("clean_inuse_model");
    SeedOtaRecord(config);
    MakeModelDirTree(config.modelName);
    ASSERT_TRUE(TouchFile(InstallDirOf(config) + "/file1.bin"));
    ASSERT_EQ(ModelStatusManager::GetInstance().SetModelStatus(config.modelName, ModelStatus::READY),
        static_cast<int32_t>(MMSError::E_OK));

    ModelLockGuard *holder = nullptr;
    ASSERT_EQ(ModelLockGuard::TryLockShared(InstallDirOf(config) + "/", holder),
        static_cast<int32_t>(MMSError::E_OK));
    ASSERT_NE(holder, nullptr);

    ModelDownloadInfo info(config.modelName);
    EXPECT_EQ(ModelFileManager::GetInstance().CleanModel(info),
        static_cast<int32_t>(MMSError::E_MODEL_IN_USE));
    // the directory and the record survive a refused clean
    EXPECT_TRUE(FileUtils::IsExistPath(InstallDirOf(config)));
    EXPECT_EQ(OtaRecordCount(config.modelName), 1U);

    delete holder;
}

/**
 * @tc.name: CleanDirGoneConverges001
 * @tc.desc: A DELETE_FAILED model whose dir is already gone converges to
 *           UNDOWNLOADED on retry without re-acquiring the directory lock (AC-2.7)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCleanTest, CleanDirGoneConverges001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("clean_dirgone_model");
    SeedOtaRecord(config);
    // install dir deliberately absent (already deleted by a previous attempt)
    DriveToDeleteFailed(config.modelName);
    ASSERT_EQ(ModelStatusManager::GetInstance().GetModelStatus(config.modelName), ModelStatus::DELETE_FAILED);

    ModelDownloadInfo info(config.modelName);
    EXPECT_EQ(ModelFileManager::GetInstance().CleanModel(info), static_cast<int32_t>(MMSError::E_OK));

    EXPECT_EQ(OtaRecordCount(config.modelName), 0U);
    EXPECT_EQ(ModelStatusManager::GetInstance().GetModelStatus(config.modelName), ModelStatus::UNDOWNLOADED);
}

/**
 * @tc.name: CleanInvalidStatusRejected001
 * @tc.desc: A model outside the clean status whitelist (DOWNLOADING) is rejected
 *           with E_INVALID_STATE and keeps its record (AC-2.2 / BR-10)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCleanTest, CleanInvalidStatusRejected001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("clean_invalid_status_model");
    SeedOtaRecord(config);
    MakeModelDirTree(config.modelName);
    ModelStatusManager &statusManager = ModelStatusManager::GetInstance();
    ASSERT_EQ(statusManager.SetModelStatus(config.modelName, ModelStatus::UNDOWNLOADED),
        static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(statusManager.SetModelStatus(config.modelName, ModelStatus::DOWNLOADING),
        static_cast<int32_t>(MMSError::E_OK));

    ModelDownloadInfo info(config.modelName);
    EXPECT_EQ(ModelFileManager::GetInstance().CleanModel(info),
        static_cast<int32_t>(MMSError::E_INVALID_STATE));
    EXPECT_EQ(OtaRecordCount(config.modelName), 1U);
}

/**
 * @tc.name: CleanNameTooLongRejected001
 * @tc.desc: A model name longer than 256 characters is rejected with E_INVALID_PARAM
 *           at the Inner entry (AC-2.4 / CP-6)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCleanTest, CleanNameTooLongRejected001, TestSize.Level1)
{
    std::string longName(257, 'a');
    ModelDownloadInfo info(longName);
    EXPECT_EQ(ModelFileManager::GetInstance().CleanModel(info),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: CleanUnknownModelRejected001
 * @tc.desc: Cleaning a model with no OTA record returns MANAGE_E_MODEL_TYPE_NOT_FOUND (AC-2.3)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCleanTest, CleanUnknownModelRejected001, TestSize.Level1)
{
    ModelDownloadInfo info("clean_unknown_model");
    EXPECT_EQ(ModelFileManager::GetInstance().CleanModel(info),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND));
}

/**
 * @tc.name: GetModelListOnlyPlugin001
 * @tc.desc: GetModelList returns only OTA PLUGIN models, excluding HTTPS, CLOUD_ROM
 *           and romInstall records, and reports modelId/modelSize (AC-3.1)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCleanTest, GetModelListOnlyPlugin001, TestSize.Level1)
{
    ModelConfig pluginConfig = MakeConfig("infos_plugin_model");
    SeedOtaRecord(pluginConfig);
    MakeModelDirTree(pluginConfig.modelName);
    ASSERT_TRUE(TouchFile(InstallDirOf(pluginConfig) + "/file1.bin"));
    // The query path reads the store only; the size is filled by the SA startup refresh.
    ASSERT_EQ(ModelInstallSizeStore::GetInstance().SetInstallSize(pluginConfig.modelName, 4096),
        static_cast<int32_t>(MMSError::E_OK));

    SeedOtaRecord(MakeConfig("infos_https_model", UpdateType::HTTPS));
    SeedOtaRecord(MakeConfig("infos_cloud_model", UpdateType::CLOUD_ROM));
    SeedOtaRecord(MakeConfig("infos_rom_model", UpdateType::PLUGIN, true));

    std::vector<ModelDownloadInfo> infos;
    ASSERT_EQ(ModelFileManager::GetInstance().GetModelList(infos), static_cast<int32_t>(MMSError::E_OK));

    const ModelDownloadInfo *found = nullptr;
    for (const auto &info : infos) {
        // HTTPS / CLOUD_ROM / romInstall records must never appear in the result
        EXPECT_NE(info.GetName(), "infos_https_model");
        EXPECT_NE(info.GetName(), "infos_cloud_model");
        EXPECT_NE(info.GetName(), "infos_rom_model");
        if (info.GetName() == pluginConfig.modelName) {
            found = &info;
        }
    }
    ASSERT_NE(found, nullptr);
    EXPECT_EQ(found->GetModelId(), pluginConfig.modelId);
    EXPECT_GT(found->GetModelSize(), 0U);
}

/**
 * @tc.name: GetModelListUndownloadSizeZero001
 * @tc.desc: UNDOWNLOADED models are reported with modelSize 0 even when a stale
 *           install-size record is still present in the store (AC-3.1)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCleanTest, GetModelListUndownloadSizeZero001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("infos_undownload_model");
    SeedOtaRecord(config);
    // No model directory is created: the model has never been downloaded.
    // Seed a stale size record as if a previous install/clean left a residue.
    ASSERT_EQ(ModelInstallSizeStore::GetInstance().SetInstallSize(config.modelName, 4096),
        static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(ModelStatusManager::GetInstance().SetModelStatus(config.modelName, ModelStatus::UNDOWNLOADED),
        static_cast<int32_t>(MMSError::E_OK));

    std::vector<ModelDownloadInfo> infos;
    ASSERT_EQ(ModelFileManager::GetInstance().GetModelList(infos), static_cast<int32_t>(MMSError::E_OK));

    const ModelDownloadInfo *found = nullptr;
    for (const auto &info : infos) {
        if (info.GetName() == config.modelName) {
            found = &info;
        }
    }
    ASSERT_NE(found, nullptr);
    // 未下载模型即使存储里残留旧值也必须上报 0
    EXPECT_EQ(found->GetStatus(), ModelStatus::UNDOWNLOADED);
    EXPECT_EQ(found->GetModelSize(), 0U);
}

/**
 * @tc.name: CleanReclaimsResidualVersionDirs001
 * @tc.desc: CleanModel removes the whole models/<modelName>/ root, reclaiming
 *           residual version directories left by interrupted installs (AC-2.1)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCleanTest, CleanReclaimsResidualVersionDirs001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("clean_residual_model");
    SeedOtaRecord(config);
    MakeModelDirTree(config.modelName);
    // A residual version directory not referenced by the config (for example from
    // an interrupted install) must also be reclaimed by the root deletion.
    std::string residualDir = std::string(MMS_MODEL_ROOT) + config.modelName + "/9999999999";
    ASSERT_TRUE(FileUtils::CreateDirectory(residualDir, CLEAN_TEST_DIR_PERMISSION));
    ASSERT_TRUE(TouchFile(InstallDirOf(config) + "/file1.bin"));
    ASSERT_EQ(ModelStatusManager::GetInstance().SetModelStatus(config.modelName, ModelStatus::READY),
        static_cast<int32_t>(MMSError::E_OK));

    ModelDownloadInfo info(config.modelName);
    EXPECT_EQ(ModelFileManager::GetInstance().CleanModel(info), static_cast<int32_t>(MMSError::E_OK));

    // The whole model root must be gone, including the residual version dir.
    EXPECT_FALSE(FileUtils::IsExistPath(InstallDirOf(config)));
    EXPECT_FALSE(FileUtils::IsExistPath(residualDir));
    EXPECT_FALSE(FileUtils::IsExistPath(std::string(MMS_MODEL_ROOT) + config.modelName));
    EXPECT_EQ(OtaRecordCount(config.modelName), 0U);
    EXPECT_EQ(ModelStatusManager::GetInstance().GetModelStatus(config.modelName), ModelStatus::UNDOWNLOADED);
}

}  // namespace ModelManagerService
}  // namespace OHOS
