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
#include <csignal>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/resource.h>
#include <vector>

#include "cJSON.h"
#include "cloud_config_manager.h"
#include "common.h"
#include "file_utils.h"
#include "mms_error_code.h"
#include "preference_manager.h"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {
namespace {
// Same spelling as the manager (the constants are file-local there).
constexpr const char *INSTALL_MODEL_LIST_BACKUP = "install_models_backup.json";
constexpr const char *INSTALL_LIST_STATUS_KEY = "dcas_model_install_list";
constexpr const char *INSTALL_LIST_BACKUP_STATUS_KEY = "dcas_model_install_list_backup";

constexpr int32_t OK = static_cast<int32_t>(MMSError::E_OK);
const std::string TARGET_PATH = MMS_SERVICE_BOX_PATH + MMS_INSTALL_MODEL_LIST;
const std::string BACKUP_PATH = MMS_SERVICE_BOX_PATH + INSTALL_MODEL_LIST_BACKUP;
// Room for every other file the process writes while the limit is active
// (the preferences file); the bulk content below is far larger than this.
constexpr rlim_t LIMIT_HEADROOM = 1024 * 1024;
constexpr int32_t BULK_ENTRY_COUNT = 20000;

std::string ReadFileContent(const std::string &path)
{
    std::ifstream in(path, std::ios::in | std::ios::binary);
    if (!in.is_open()) {
        return "";
    }
    std::stringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

void WriteFileContent(const std::string &path, const std::string &content)
{
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    out << content;
    out.flush();
}

bool IsParsableJson(const std::string &content)
{
    cJSON *root = cJSON_Parse(content.c_str());
    if (root == nullptr) {
        return false;
    }
    cJSON_Delete(root);
    return true;
}

int32_t GetStatus(const char *key)
{
    int32_t value = static_cast<int32_t>(ConfigFileStatus::NOEXIST);
    PreferenceManager::GetInstance().GetPreferenceInt(key, value, value);
    return value;
}

void SetStatus(const char *key, ConfigFileStatus status)
{
    PreferenceManager::GetInstance().SetPreferenceInt(key, static_cast<int32_t>(status));
}

ModelConfig MakeEntry(const std::string &name, UpdateType type)
{
    ModelConfig config;
    config.modelName = name;
    config.modelEnable = true;
    config.supportVersions = { "v1.0.0", "v1.1.0" };
    config.updateType = type;
    config.modelVersionCode = MMS_MODEL_VERSION_UNINSTALLED;
    return config;
}

// Shrinks the maximum file size the process may write while it lives. A write
// past the limit stops at the limit (the kernel would also raise SIGXFSZ,
// which is ignored for the duration), which is how a disk-full style partial
// write is injected without any test hook in production code.
class FileSizeLimitGuard {
public:
    explicit FileSizeLimitGuard(rlim_t limit) : previousHandler_(std::signal(SIGXFSZ, SIG_IGN))
    {
        struct rlimit current {};
        if (getrlimit(RLIMIT_FSIZE, &current) != 0) {
            return;
        }
        original_ = current;
        current.rlim_cur = limit;
        applied_ = setrlimit(RLIMIT_FSIZE, &current) == 0;
    }

    ~FileSizeLimitGuard()
    {
        if (applied_) {
            setrlimit(RLIMIT_FSIZE, &original_);
        }
        std::signal(SIGXFSZ, previousHandler_);
    }

    bool Applied() const
    {
        return applied_;
    }

private:
    using SignalHandler = void (*)(int);
    SignalHandler previousHandler_ = nullptr;
    struct rlimit original_ {};
    bool applied_ = false;
};

// Makes every copy to the target path fail: the file helpers can neither
// delete nor overwrite a directory. Used to inject a failing restore.
void BlockTargetWithDirectory()
{
    std::error_code ec;
    std::filesystem::remove_all(TARGET_PATH, ec);
    ASSERT_TRUE(std::filesystem::create_directory(TARGET_PATH));
}
}  // namespace

// Atomic write of install_models.json: backup -> write -> restore/cleanup,
// plus the updateType round trip through the file. The sandbox files that the
// device may hold are saved for the whole suite and restored afterwards.
class CloudConfigManagerAtomicWriteTest : public ::testing::Test {
protected:
    static void SetUpTestCase()
    {
        PreferenceManager::GetInstance().InitPreference();
        originalTargetExisted_ = FileUtils::IsExistPath(TARGET_PATH);
        originalTarget_ = ReadFileContent(TARGET_PATH);
        originalBackupExisted_ = FileUtils::IsExistPath(BACKUP_PATH);
        originalBackup_ = ReadFileContent(BACKUP_PATH);
        originalStatus_ = GetStatus(INSTALL_LIST_STATUS_KEY);
        originalBackupStatus_ = GetStatus(INSTALL_LIST_BACKUP_STATUS_KEY);
    }

    static void TearDownTestCase()
    {
        RemoveSandboxFiles();
        if (originalTargetExisted_) {
            WriteFileContent(TARGET_PATH, originalTarget_);
        }
        if (originalBackupExisted_) {
            WriteFileContent(BACKUP_PATH, originalBackup_);
        }
        PreferenceManager::GetInstance().SetPreferenceInt(INSTALL_LIST_STATUS_KEY, originalStatus_);
        PreferenceManager::GetInstance().SetPreferenceInt(INSTALL_LIST_BACKUP_STATUS_KEY,
            originalBackupStatus_);
    }

    static void RemoveSandboxFiles()
    {
        if (FileUtils::IsExistPath(TARGET_PATH)) {
            FileUtils::DeleteFile(TARGET_PATH);
        }
        // Also removes a directory a test parked at a path for the duration of
        // a failing copy.
        std::error_code ec;
        std::filesystem::remove_all(TARGET_PATH, ec);
        std::filesystem::remove_all(BACKUP_PATH, ec);
    }

    void SetUp() override
    {
        PreferenceManager::GetInstance().InitPreference();
        RemoveSandboxFiles();
        SetStatus(INSTALL_LIST_STATUS_KEY, ConfigFileStatus::NOEXIST);
        SetStatus(INSTALL_LIST_BACKUP_STATUS_KEY, ConfigFileStatus::NOEXIST);
        CloudConfigManager::GetInstance().installModelConfigs_.clear();
    }

    void TearDown() override
    {
        RemoveSandboxFiles();
        SetStatus(INSTALL_LIST_STATUS_KEY, ConfigFileStatus::NOEXIST);
        SetStatus(INSTALL_LIST_BACKUP_STATUS_KEY, ConfigFileStatus::NOEXIST);
        CloudConfigManager::GetInstance().installModelConfigs_.clear();
    }

    static bool originalTargetExisted_;
    static std::string originalTarget_;
    static bool originalBackupExisted_;
    static std::string originalBackup_;
    static int32_t originalStatus_;
    static int32_t originalBackupStatus_;
};

bool CloudConfigManagerAtomicWriteTest::originalTargetExisted_ = false;
std::string CloudConfigManagerAtomicWriteTest::originalTarget_;
bool CloudConfigManagerAtomicWriteTest::originalBackupExisted_ = false;
std::string CloudConfigManagerAtomicWriteTest::originalBackup_;
int32_t CloudConfigManagerAtomicWriteTest::originalStatus_ = 0;
int32_t CloudConfigManagerAtomicWriteTest::originalBackupStatus_ = 0;

// The file must store the type each entry actually has; before the fix every
// entry was written as HTTPS and a PLUGIN/CLOUD_ROM entry came back changed.
HWTEST_F(CloudConfigManagerAtomicWriteTest, UpdateTypeRoundTrip001, TestSize.Level1)
{
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    manager.installModelConfigs_ = {
        { "cloud_model", MakeEntry("cloud_model", UpdateType::HTTPS) },
        { "plugin_model", MakeEntry("plugin_model", UpdateType::PLUGIN) },
        { "rom_model", MakeEntry("rom_model", UpdateType::CLOUD_ROM) },
    };
    ASSERT_EQ(manager.WriteInstallModelsFile(), OK);

    std::string content = ReadFileContent(TARGET_PATH);
    ASSERT_TRUE(IsParsableJson(content));
    EXPECT_NE(content.find("\"updateType\":\"HTTPS\""), std::string::npos);
    EXPECT_NE(content.find("\"updateType\":\"PLUGIN\""), std::string::npos);
    EXPECT_NE(content.find("\"updateType\":\"CLOUD_ROM\""), std::string::npos);

    manager.installModelConfigs_.clear();
    ASSERT_EQ(manager.LoadInstallModelsFile(), OK);
    for (const auto &[name, expected] : std::vector<std::pair<std::string, UpdateType>> {
            { "cloud_model", UpdateType::HTTPS },
            { "plugin_model", UpdateType::PLUGIN },
            { "rom_model", UpdateType::CLOUD_ROM },
        }) {
        ModelConfig loaded;
        ASSERT_EQ(manager.GetModelConfig(name, loaded), OK) << name;
        EXPECT_EQ(loaded.updateType, expected) << name;
        EXPECT_EQ(loaded.supportVersions.size(), 2u) << name;
    }
}

// A legacy spelling that is not known keeps the historical PLUGIN reading.
HWTEST_F(CloudConfigManagerAtomicWriteTest, UpdateTypeLegacyValueReadsAsPlugin001, TestSize.Level1)
{
    WriteFileContent(TARGET_PATH, R"({"modellist":[
        {"modelName":"legacy_model", "enable":true, "supportVersions":["v1.0.0"], "updateType":"LEGACY"},
        {"modelName":"typed_model", "enable":true, "supportVersions":["v1.0.0"]}
    ]})");
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    ASSERT_EQ(manager.LoadInstallModelsFile(), OK);
    ModelConfig legacy;
    ASSERT_EQ(manager.GetModelConfig("legacy_model", legacy), OK);
    EXPECT_EQ(legacy.updateType, UpdateType::PLUGIN);
    ModelConfig typed;
    ASSERT_EQ(manager.GetModelConfig("typed_model", typed), OK);
    // No type in the file keeps the HTTPS default.
    EXPECT_EQ(typed.updateType, UpdateType::HTTPS);
}

HWTEST_F(CloudConfigManagerAtomicWriteTest, AtomicWriteSuccessCleansBackup001, TestSize.Level1)
{
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    manager.installModelConfigs_ = { { "first_model", MakeEntry("first_model", UpdateType::HTTPS) } };
    ASSERT_EQ(manager.WriteInstallModelsFile(), OK);
    std::string first = ReadFileContent(TARGET_PATH);
    ASSERT_TRUE(IsParsableJson(first));

    // The second write replaces the first one completely and leaves no backup.
    manager.installModelConfigs_ = { { "second_model", MakeEntry("second_model", UpdateType::HTTPS) } };
    ASSERT_EQ(manager.WriteInstallModelsFile(), OK);
    std::string second = ReadFileContent(TARGET_PATH);
    EXPECT_TRUE(IsParsableJson(second));
    EXPECT_NE(second.find("second_model"), std::string::npos);
    EXPECT_EQ(second.find("first_model"), std::string::npos);
    EXPECT_FALSE(FileUtils::IsExistPath(BACKUP_PATH));
    EXPECT_EQ(GetStatus(INSTALL_LIST_STATUS_KEY), static_cast<int32_t>(ConfigFileStatus::READY));
    EXPECT_EQ(GetStatus(INSTALL_LIST_BACKUP_STATUS_KEY), static_cast<int32_t>(ConfigFileStatus::NOEXIST));
}

// A write that stops half way must leave the previous complete version in
// place, not the partial content.
HWTEST_F(CloudConfigManagerAtomicWriteTest, AtomicWritePartialWriteRestoresPreviousVersion001, TestSize.Level1)
{
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    manager.installModelConfigs_ = { { "kept_model", MakeEntry("kept_model", UpdateType::HTTPS) } };
    ASSERT_EQ(manager.WriteInstallModelsFile(), OK);
    std::string first = ReadFileContent(TARGET_PATH);
    ASSERT_FALSE(first.empty());
    ASSERT_TRUE(IsParsableJson(first));

    // Far more content than the limit allows; the backup and the restore copy
    // of the small first version both stay below it.
    manager.installModelConfigs_.clear();
    for (int32_t i = 0; i < BULK_ENTRY_COUNT; ++i) {
        std::string name = "bulk_model_" + std::to_string(i);
        manager.installModelConfigs_[name] = MakeEntry(name, UpdateType::HTTPS);
    }
    {
        FileSizeLimitGuard limit(static_cast<rlim_t>(first.size()) + LIMIT_HEADROOM);
        ASSERT_TRUE(limit.Applied());
        EXPECT_NE(manager.WriteInstallModelsFile(), OK);
    }

    EXPECT_EQ(ReadFileContent(TARGET_PATH), first);
    EXPECT_FALSE(FileUtils::IsExistPath(BACKUP_PATH));
    EXPECT_EQ(GetStatus(INSTALL_LIST_STATUS_KEY), static_cast<int32_t>(ConfigFileStatus::READY));
    // The write reached the file step (not aborted while backing up).
    EXPECT_EQ(GetStatus(INSTALL_LIST_BACKUP_STATUS_KEY), static_cast<int32_t>(ConfigFileStatus::NOEXIST));
}

// The first ever write has nothing to fall back to: on failure the partial
// file is removed so the next load sees "not fetched yet".
HWTEST_F(CloudConfigManagerAtomicWriteTest, AtomicWriteFailedFirstWriteDropsPartialFile001, TestSize.Level1)
{
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    for (int32_t i = 0; i < BULK_ENTRY_COUNT; ++i) {
        std::string name = "bulk_model_" + std::to_string(i);
        manager.installModelConfigs_[name] = MakeEntry(name, UpdateType::HTTPS);
    }
    {
        FileSizeLimitGuard limit(LIMIT_HEADROOM);
        ASSERT_TRUE(limit.Applied());
        EXPECT_NE(manager.WriteInstallModelsFile(), OK);
    }
    EXPECT_FALSE(FileUtils::IsExistPath(TARGET_PATH));
    EXPECT_FALSE(FileUtils::IsExistPath(BACKUP_PATH));
    EXPECT_EQ(GetStatus(INSTALL_LIST_STATUS_KEY), static_cast<int32_t>(ConfigFileStatus::NOEXIST));
}

// When the backup cannot be created the current file is not touched at all.
HWTEST_F(CloudConfigManagerAtomicWriteTest, AtomicWriteBackupFailureLeavesTargetUntouched001, TestSize.Level1)
{
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    manager.installModelConfigs_ = { { "kept_model", MakeEntry("kept_model", UpdateType::HTTPS) } };
    ASSERT_EQ(manager.WriteInstallModelsFile(), OK);
    std::string first = ReadFileContent(TARGET_PATH);

    // A directory cannot be deleted or overwritten by the file helpers.
    ASSERT_TRUE(std::filesystem::create_directory(BACKUP_PATH));
    manager.installModelConfigs_ = { { "new_model", MakeEntry("new_model", UpdateType::HTTPS) } };
    EXPECT_NE(manager.WriteInstallModelsFile(), OK);
    EXPECT_EQ(ReadFileContent(TARGET_PATH), first);
    std::error_code ec;
    std::filesystem::remove_all(BACKUP_PATH, ec);
}

// Restart after a crash in the middle of a rewrite: the file is restored from
// the backup taken before that rewrite.
HWTEST_F(CloudConfigManagerAtomicWriteTest, RecoverInterruptedWriteRestoresFromBackup001, TestSize.Level1)
{
    const std::string complete = R"({"modellist":[{"modelName":"recover_model", "enable":true,
        "supportVersions":["v1.0.0"], "updateType":"HTTPS"}]})";
    WriteFileContent(TARGET_PATH, "{\"modellist\":[{\"modelName\":\"rec");
    WriteFileContent(BACKUP_PATH, complete);
    SetStatus(INSTALL_LIST_STATUS_KEY, ConfigFileStatus::MODIFYING);
    SetStatus(INSTALL_LIST_BACKUP_STATUS_KEY, ConfigFileStatus::READY);

    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    manager.RecoverInstallModelsFile();
    EXPECT_EQ(ReadFileContent(TARGET_PATH), complete);
    EXPECT_FALSE(FileUtils::IsExistPath(BACKUP_PATH));
    EXPECT_EQ(GetStatus(INSTALL_LIST_STATUS_KEY), static_cast<int32_t>(ConfigFileStatus::READY));
    EXPECT_EQ(GetStatus(INSTALL_LIST_BACKUP_STATUS_KEY), static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    ASSERT_EQ(manager.LoadInstallModelsFile(), OK);
    ModelConfig loaded;
    EXPECT_EQ(manager.GetModelConfig("recover_model", loaded), OK);
}

HWTEST_F(CloudConfigManagerAtomicWriteTest, RecoverInterruptedFirstWriteDropsPartialFile001, TestSize.Level1)
{
    WriteFileContent(TARGET_PATH, "{\"modellist\":[{\"mo");
    SetStatus(INSTALL_LIST_STATUS_KEY, ConfigFileStatus::MODIFYING);
    SetStatus(INSTALL_LIST_BACKUP_STATUS_KEY, ConfigFileStatus::NOEXIST);

    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    manager.RecoverInstallModelsFile();
    EXPECT_FALSE(FileUtils::IsExistPath(TARGET_PATH));
    EXPECT_EQ(GetStatus(INSTALL_LIST_STATUS_KEY), static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    EXPECT_NE(manager.LoadInstallModelsFile(), OK);
    EXPECT_TRUE(manager.installModelConfigs_.empty());
}

// A crash while the backup was being created never touched the file itself.
HWTEST_F(CloudConfigManagerAtomicWriteTest, RecoverInterruptedBackupDiscardsPartialBackup001, TestSize.Level1)
{
    const std::string complete = R"({"modellist":[{"modelName":"kept_model", "enable":true,
        "supportVersions":["v1.0.0"], "updateType":"HTTPS"}]})";
    WriteFileContent(TARGET_PATH, complete);
    WriteFileContent(BACKUP_PATH, "{\"mod");
    SetStatus(INSTALL_LIST_STATUS_KEY, ConfigFileStatus::READY);
    SetStatus(INSTALL_LIST_BACKUP_STATUS_KEY, ConfigFileStatus::MODIFYING);

    CloudConfigManager::GetInstance().RecoverInstallModelsFile();
    EXPECT_EQ(ReadFileContent(TARGET_PATH), complete);
    EXPECT_FALSE(FileUtils::IsExistPath(BACKUP_PATH));
    EXPECT_EQ(GetStatus(INSTALL_LIST_STATUS_KEY), static_cast<int32_t>(ConfigFileStatus::READY));
    EXPECT_EQ(GetStatus(INSTALL_LIST_BACKUP_STATUS_KEY), static_cast<int32_t>(ConfigFileStatus::NOEXIST));
}

HWTEST_F(CloudConfigManagerAtomicWriteTest, RecoverCleanStateLeavesFileUntouched001, TestSize.Level1)
{
    const std::string complete = R"({"modellist":[{"modelName":"kept_model", "enable":true,
        "supportVersions":["v1.0.0"], "updateType":"HTTPS"}]})";
    WriteFileContent(TARGET_PATH, complete);
    SetStatus(INSTALL_LIST_STATUS_KEY, ConfigFileStatus::READY);
    SetStatus(INSTALL_LIST_BACKUP_STATUS_KEY, ConfigFileStatus::NOEXIST);

    CloudConfigManager::GetInstance().RecoverInstallModelsFile();
    EXPECT_EQ(ReadFileContent(TARGET_PATH), complete);
    EXPECT_EQ(GetStatus(INSTALL_LIST_STATUS_KEY), static_cast<int32_t>(ConfigFileStatus::READY));
}

// Restart after an interrupted rewrite whose restore cannot be completed: the
// backup is then the only complete copy of the previous list. It is kept,
// together with the MODIFYING status, so that the restore is retried on the
// next init or before the next write. Before the fix it was deleted and the
// service came up with no list at all.
HWTEST_F(CloudConfigManagerAtomicWriteTest, RecoverKeepsBackupWhenRestoreFails001, TestSize.Level1)
{
    const std::string complete = R"({"modellist":[{"modelName":"kept_model", "enable":true,
        "supportVersions":["v1.0.0"], "updateType":"HTTPS"}]})";
    WriteFileContent(BACKUP_PATH, complete);
    SetStatus(INSTALL_LIST_STATUS_KEY, ConfigFileStatus::MODIFYING);
    SetStatus(INSTALL_LIST_BACKUP_STATUS_KEY, ConfigFileStatus::READY);
    BlockTargetWithDirectory();

    CloudConfigManager::GetInstance().RecoverInstallModelsFile();
    EXPECT_EQ(ReadFileContent(BACKUP_PATH), complete);
    EXPECT_EQ(GetStatus(INSTALL_LIST_STATUS_KEY), static_cast<int32_t>(ConfigFileStatus::MODIFYING));
    EXPECT_EQ(GetStatus(INSTALL_LIST_BACKUP_STATUS_KEY), static_cast<int32_t>(ConfigFileStatus::READY));
}

// A write that starts while the list is still marked MODIFYING (an earlier
// restore failed) retries the restore first. While that still fails the write
// is refused and the kept backup is not rebuilt from the partial file.
HWTEST_F(CloudConfigManagerAtomicWriteTest, WriteRefusedWhileKeptBackupCannotBeRestored001, TestSize.Level1)
{
    const std::string complete = R"({"modellist":[{"modelName":"kept_model", "enable":true,
        "supportVersions":["v1.0.0"], "updateType":"HTTPS"}]})";
    WriteFileContent(BACKUP_PATH, complete);
    SetStatus(INSTALL_LIST_STATUS_KEY, ConfigFileStatus::MODIFYING);
    SetStatus(INSTALL_LIST_BACKUP_STATUS_KEY, ConfigFileStatus::READY);
    BlockTargetWithDirectory();

    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    manager.installModelConfigs_ = { { "new_model", MakeEntry("new_model", UpdateType::HTTPS) } };
    EXPECT_NE(manager.WriteInstallModelsFile(), OK);
    EXPECT_EQ(ReadFileContent(BACKUP_PATH), complete);
    EXPECT_EQ(GetStatus(INSTALL_LIST_STATUS_KEY), static_cast<int32_t>(ConfigFileStatus::MODIFYING));
}

// The restore succeeds this time: the complete version is put back before the
// new write starts, so a write that fails half way still leaves the complete
// version in place. Before the fix the partial file was taken as the backup.
HWTEST_F(CloudConfigManagerAtomicWriteTest, FailedWriteAfterPendingRestoreKeepsCompleteVersion001, TestSize.Level1)
{
    const std::string complete = R"({"modellist":[{"modelName":"kept_model", "enable":true,
        "supportVersions":["v1.0.0"], "updateType":"HTTPS"}]})";
    WriteFileContent(TARGET_PATH, "{\"modellist\":[{\"modelName\":\"kee");
    WriteFileContent(BACKUP_PATH, complete);
    SetStatus(INSTALL_LIST_STATUS_KEY, ConfigFileStatus::MODIFYING);
    SetStatus(INSTALL_LIST_BACKUP_STATUS_KEY, ConfigFileStatus::READY);

    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    for (int32_t i = 0; i < BULK_ENTRY_COUNT; ++i) {
        std::string name = "bulk_model_" + std::to_string(i);
        manager.installModelConfigs_[name] = MakeEntry(name, UpdateType::HTTPS);
    }
    {
        FileSizeLimitGuard limit(static_cast<rlim_t>(complete.size()) + LIMIT_HEADROOM);
        ASSERT_TRUE(limit.Applied());
        EXPECT_NE(manager.WriteInstallModelsFile(), OK);
    }
    EXPECT_EQ(ReadFileContent(TARGET_PATH), complete);
    EXPECT_EQ(GetStatus(INSTALL_LIST_STATUS_KEY), static_cast<int32_t>(ConfigFileStatus::READY));
    EXPECT_FALSE(FileUtils::IsExistPath(BACKUP_PATH));
}

// The first fetch after a seed: a seeded model the cloud lists takes the
// cloud result (HTTPS), a seeded built-in model the cloud does not list keeps
// its own type, and a new cloud model is added.
HWTEST_F(CloudConfigManagerAtomicWriteTest, MergeAfterSeedKeepsBuiltInTypeOfUnlistedModels001, TestSize.Level1)
{
    CloudConfigManager &manager = CloudConfigManager::GetInstance();
    std::vector<ModelConfig> baseline = {
        MakeEntry("seeded_plugin", UpdateType::PLUGIN),
        MakeEntry("seeded_rom", UpdateType::CLOUD_ROM),
        MakeEntry("seeded_cloud", UpdateType::HTTPS),
    };
    for (const auto &entry : baseline) {
        manager.installModelConfigs_[entry.modelName] = entry;
    }

    std::vector<std::string> newModels;
    ASSERT_EQ(manager.MergeSupportList(R"({"modellist":[
        {"modelName":"seeded_cloud", "enable":false, "supportVersions":["v2.0.0"], "updateType":"HTTPS"},
        {"modelName":"brand_new", "enable":true, "supportVersions":["v1.0.0"], "updateType":"HTTPS"}
    ]})", newModels), OK);
    ASSERT_EQ(newModels.size(), 1u);
    EXPECT_EQ(newModels[0], "brand_new");
    ASSERT_EQ(manager.installModelConfigs_.size(), 4u);

    ModelConfig config;
    ASSERT_EQ(manager.GetModelConfig("seeded_cloud", config), OK);
    EXPECT_EQ(config.updateType, UpdateType::HTTPS);
    EXPECT_FALSE(config.modelEnable);
    ASSERT_EQ(config.supportVersions.size(), 1u);
    EXPECT_EQ(config.supportVersions[0], "v2.0.0");

    ASSERT_EQ(manager.GetModelConfig("seeded_plugin", config), OK);
    EXPECT_EQ(config.updateType, UpdateType::PLUGIN);
    ASSERT_EQ(manager.GetModelConfig("seeded_rom", config), OK);
    EXPECT_EQ(config.updateType, UpdateType::CLOUD_ROM);

    ASSERT_EQ(manager.GetModelConfig("brand_new", config), OK);
    EXPECT_EQ(config.updateType, UpdateType::HTTPS);
    EXPECT_EQ(config.modelVersionCode, MMS_MODEL_VERSION_UNINSTALLED);

    // The merged table is what the file holds, types included.
    manager.installModelConfigs_.clear();
    ASSERT_EQ(manager.LoadInstallModelsFile(), OK);
    ASSERT_EQ(manager.GetModelConfig("seeded_plugin", config), OK);
    EXPECT_EQ(config.updateType, UpdateType::PLUGIN);
    ASSERT_EQ(manager.GetModelConfig("brand_new", config), OK);
    EXPECT_EQ(config.updateType, UpdateType::HTTPS);
}
}  // namespace ModelManagerService
}  // namespace OHOS
