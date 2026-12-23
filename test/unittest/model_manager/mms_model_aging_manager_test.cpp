/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.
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

#include <chrono>
#include <string>
#include <vector>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include <gtest/gtest.h>
#include "mms_error_code.h"
#include "file_utils.h"
#include "model_aging_manager.h"
#include "model_config_manager.h"
#include "local_model_config_manager.h"
#include "model_status_manager.h"
#include "preference_manager.h"
#include "last_used_time_store.h"
#include "mms_base_rdb_helper.h"
#include "auto_clear_switch_testing.h"
#include "model_telemetry_manager.h"
#include "preference_store_mock.h"
#include "telemetry_cache_store.h"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {

constexpr const char* MMS_MODEL_ROOT = "/data/service/el1/public/dcas_service/models/";
constexpr int64_t MS_PER_DAY = 24 * 60 * 60 * 1000;
// Base time follows the real system clock: RunAgingScan()/ShouldRunScan() read the
// wall clock internally, so a fixed NOW would make every "recent" record look months
// old on a real device and break the end-to-end cases.
static int64_t TestNowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}
static const int64_t NOW = TestNowMs();

class ModelAgingManagerTest : public ::testing::Test {
protected:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}

    // model names whose models/<name> dir was created by MakeModelDir; swept in TearDown
    static std::vector<std::string> createdModelNames_;

    static ModelConfig MakeConfig(const std::string &name, int32_t agingDays)
    {
        ModelConfig config;
        config.modelName = name;
        // mirrored download layout: sandbox models/<name>/ as otaPath
        config.otaPath = std::string(MMS_MODEL_ROOT) + name + "/";
        config.romPath = "/system/usr/mms";
        config.modelVersionCode = "1110001000";
        config.modelFiles = {"file1.bin"};
        config.serviceName = "dcas_service";
        config.cloudVersion = "1.0";
        config.modelEnable = true;
        config.romInstall = false;
        config.agingDays = agingDays;
        return config;
    }

    static std::string MakeModelDir(const std::string &name)
    {
        // install dir is otaPath/<modelVersionCode>, matching the download layout
        std::string dir = std::string(MMS_MODEL_ROOT) + name + "/1110001000";
        FileUtils::DeleteDir(dir);
        FileUtils::DeleteDir(std::string(MMS_MODEL_ROOT) + name);
        if (!FileUtils::IsExistPath(dir)) {
            FileUtils::CreateDirectory(dir, 0700);
            // CreateDirectory may only create the last component when parent exists
        }
        // register for TearDown: in-test cleanups delete only the version-level dir, which
        // would leave an empty models/<name>/ behind in the sandbox
        createdModelNames_.push_back(name);
        return dir;
    }

    void SetUp() override
    {
        // SetModelStatus persists via PreferenceManager; it must be initialized first
        ASSERT_TRUE(PreferenceManager::GetInstance().InitPreference());
        // like the real service (ModelFileManager::Init), create model_ota_config.json in a
        // fresh sandbox: FlushModelConfig's backup step fails on a missing config file, which
        // would make the OTA-record-removal cases fail on a first run after sandbox wipe
        ModelConfigManager::GetInstance().InitModelConfig();
        LastUsedTimeStore::ResetForTesting();
        ResetAutoClearSwitchForTesting();
        SetAutoClearSwitchForTesting(AutoClearSwitchState::ON);
        ResetMockPreferenceStore();
        ASSERT_EQ(ModelTelemetryManager::GetInstance().Init(), static_cast<int32_t>(MMSError::E_OK));
    }
    void TearDown() override
    {
        LastUsedTimeStore::ResetForTesting();
        ResetAutoClearSwitchForTesting();
        ResetMockPreferenceStore();
        // remove the whole models/<name> dir so no empty dirs are left in the sandbox
        for (const std::string &name : createdModelNames_) {
            FileUtils::DeleteDir(std::string(MMS_MODEL_ROOT) + name);
        }
        createdModelNames_.clear();
    }
};

std::vector<std::string> ModelAgingManagerTest::createdModelNames_;

/**
 * @tc.name: SwitchOffNoDelete001
 * @tc.desc: Global switch off prevents any aging deletion (AC-1.1)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, SwitchOffNoDelete001, TestSize.Level1)
{
    SetAutoClearSwitchForTesting(AutoClearSwitchState::OFF);
    std::string dir = MakeModelDir("aging_switchoff_model");
    ModelConfig config = MakeConfig("aging_switchoff_model", 30);
    LastUsedTimeStore::lastUsedMap_["aging_switchoff_model"] = NOW - 100 * MS_PER_DAY;

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    manager.RunAgingScan();
    EXPECT_TRUE(FileUtils::IsExistPath(dir));
    FileUtils::DeleteDir(dir);
}

/**
 * @tc.name: AutoClearSwitchQueryFail001
 * @tc.desc: Global switch query failure is treated as off and prevents any
 *           aging deletion, even for an otherwise expired model (AC-1.6/EX-1)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, AutoClearSwitchQueryFail001, TestSize.Level1)
{
    SetAutoClearSwitchForTesting(AutoClearSwitchState::QUERY_ERROR);
    std::string dir = MakeModelDir("aging_switchfail_model");
    ModelConfig config = MakeConfig("aging_switchfail_model", 30);
    LastUsedTimeStore::lastUsedMap_["aging_switchfail_model"] = NOW - 100 * MS_PER_DAY;

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    manager.RunAgingScan();
    // query failure must be treated as switch off: nothing gets deleted
    EXPECT_TRUE(FileUtils::IsExistPath(dir));
    FileUtils::DeleteDir(dir);
}

/**
 * @tc.name: AgingDaysMisconfiguredDefault90001
 * @tc.desc: Misconfigured agingDays expires against the default 90 days (AC-1.2)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, AgingDaysMisconfiguredDefault90001, TestSize.Level1)
{
    std::string dir = MakeModelDir("aging_misconf_model");
    ModelConfig config = MakeConfig("aging_misconf_model", 0);
    config.agingDaysMisconfigured = true;

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    // 89 days: still inside the default 90-day window, keep
    LastUsedTimeStore::lastUsedMap_["aging_misconf_model"] = NOW - 89 * MS_PER_DAY;
    int32_t ret = manager.ProcessModel(config, NOW);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(FileUtils::IsExistPath(dir));

    // 100 days: beyond the default 90 days, delete
    LastUsedTimeStore::lastUsedMap_["aging_misconf_model"] = NOW - 100 * MS_PER_DAY;
    ret = manager.ProcessModel(config, NOW);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(FileUtils::IsExistPath(dir));
}

/**
 * @tc.name: AgingDaysMissingSkip001
 * @tc.desc: Missing agingDays config never ages the model (AC-1.2)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, AgingDaysMissingSkip001, TestSize.Level1)
{
    std::string dir = MakeModelDir("aging_missing_model");
    ModelConfig config = MakeConfig("aging_missing_model", 0);
    LastUsedTimeStore::lastUsedMap_["aging_missing_model"] = NOW - 365 * MS_PER_DAY;

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    int32_t ret = manager.ProcessModel(config, NOW);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(FileUtils::IsExistPath(dir));
    FileUtils::DeleteDir(dir);
}

/**
 * @tc.name: SystemBasicNoDelete001
 * @tc.desc: isSystemBasic models are never deleted even when expired (AC-1.4)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, SystemBasicNoDelete001, TestSize.Level1)
{
    std::string dir = MakeModelDir("aging_systembasic_model");
    ModelConfig config = MakeConfig("aging_systembasic_model", 30);
    config.isSystemBasic = true;
    LastUsedTimeStore::lastUsedMap_["aging_systembasic_model"] = NOW - 365 * MS_PER_DAY;

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    int32_t ret = manager.ProcessModel(config, NOW);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(FileUtils::IsExistPath(dir));
    FileUtils::DeleteDir(dir);
}

/**
 * @tc.name: RomInstallSkip001
 * @tc.desc: ROM preinstalled models live on the read-only system partition and are never aged
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, RomInstallSkip001, TestSize.Level1)
{
    std::string dir = MakeModelDir("aging_rom_model");
    ModelConfig config = MakeConfig("aging_rom_model", 30);
    config.romInstall = true;
    LastUsedTimeStore::lastUsedMap_["aging_rom_model"] = NOW - 365 * MS_PER_DAY;

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    int32_t ret = manager.ProcessModel(config, NOW);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(FileUtils::IsExistPath(dir));
    FileUtils::DeleteDir(dir);
}

/**
 * @tc.name: ExpiredModelDeleted001
 * @tc.desc: Expired model with a free lock is deleted by ProcessModel (AC-1.3/AC-2.2)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, ExpiredModelDeleted001, TestSize.Level1)
{
    std::string dir = MakeModelDir("aging_expired_model");
    ModelConfig config = MakeConfig("aging_expired_model", 30);
    LastUsedTimeStore::lastUsedMap_["aging_expired_model"] = NOW - 31 * MS_PER_DAY;

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    int32_t ret = manager.ProcessModel(config, NOW);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(FileUtils::IsExistPath(dir));
    // the whole model dir (models/<name>/) is removed, not only the version-level dir
    EXPECT_FALSE(FileUtils::IsExistPath(std::string(MMS_MODEL_ROOT) + "aging_expired_model"));
}

/**
 * @tc.name: AgingDeleteRecordsTelemetry001
 * @tc.desc: A successful aging delete records one delete telemetry entry (BR-5)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, AgingDeleteRecordsTelemetry001, TestSize.Level1)
{
    const std::string name = "aging_telemetry_model";
    std::string dir = MakeModelDir(name);
    ModelConfig config = MakeConfig(name, 30);
    LastUsedTimeStore::lastUsedMap_[name] = NOW - 31 * MS_PER_DAY;

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    EXPECT_EQ(manager.ProcessModel(config, NOW), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(FileUtils::IsExistPath(dir));

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].modelName, name);
    EXPECT_EQ(records[0].version, "1110001000");
    EXPECT_EQ(records[0].modelPath, std::string(MMS_MODEL_ROOT) + name);
    EXPECT_EQ(records[0].deleteCnt, 1);
    EXPECT_EQ(records[0].downloadCnt, 0);
    EXPECT_GE(records[0].modelRomSize, 0);
}

/**
 * @tc.name: OtaConfigRecordRemoved001
 * @tc.desc: Aging delete also removes the model record from model_ota_config.json (V6)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, OtaConfigRecordRemoved001, TestSize.Level1)
{
    std::string dir = MakeModelDir("aging_ota_removed_model");
    ModelConfig config = MakeConfig("aging_ota_removed_model", 30);
    LastUsedTimeStore::lastUsedMap_["aging_ota_removed_model"] = NOW - 100 * MS_PER_DAY;

    // seed the data-partition download record like a previous download would
    LocalModelConfigManager &configManager = LocalModelConfigManager::GetInstance();
    configManager.otaModelConfigs_["aging_ota_removed_model"] = config;
    ASSERT_EQ(configManager.otaModelConfigs_.count("aging_ota_removed_model"), 1U);

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    // simulate a previously downloaded model: status READY
    ModelStatusManager &statusManager = ModelStatusManager::GetInstance();
    statusManager.SetModelStatus("aging_ota_removed_model", ModelStatus::READY);
    ASSERT_EQ(statusManager.GetModelStatus("aging_ota_removed_model"), ModelStatus::READY);
    int32_t ret = manager.ProcessModel(config, NOW);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(FileUtils::IsExistPath(dir));
    // the download record went with the dir: next download sees the model as not installed
    EXPECT_EQ(configManager.otaModelConfigs_.count("aging_ota_removed_model"), 0U);
    // the stale READY status is reset so a deleted model is not advertised as usable (V7)
    EXPECT_EQ(statusManager.GetModelStatus("aging_ota_removed_model"), ModelStatus::UNDOWNLOADED);
    configManager.otaModelConfigs_.erase("aging_ota_removed_model");
}

/**
 * @tc.name: NotExpiredKeep001
 * @tc.desc: Model inside its agingDays window is kept (AC-2.1)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, NotExpiredKeep001, TestSize.Level1)
{
    std::string dir = MakeModelDir("aging_fresh_model");
    ModelConfig config = MakeConfig("aging_fresh_model", 30);
    LastUsedTimeStore::lastUsedMap_["aging_fresh_model"] = NOW - 29 * MS_PER_DAY;

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    int32_t ret = manager.ProcessModel(config, NOW);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(FileUtils::IsExistPath(dir));
    FileUtils::DeleteDir(dir);
}

/**
 * @tc.name: AgingDaysPerModel001
 * @tc.desc: Different models use their own agingDays thresholds (AC-2.1)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, AgingDaysPerModel001, TestSize.Level1)
{
    std::string dirA = MakeModelDir("aging_days_a");
    std::string dirB = MakeModelDir("aging_days_b");
    ModelConfig configA = MakeConfig("aging_days_a", 7);
    ModelConfig configB = MakeConfig("aging_days_b", 180);
    // both used 10 days ago
    LastUsedTimeStore::lastUsedMap_["aging_days_a"] = NOW - 10 * MS_PER_DAY;
    LastUsedTimeStore::lastUsedMap_["aging_days_b"] = NOW - 10 * MS_PER_DAY;

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    manager.ProcessModel(configA, NOW);
    manager.ProcessModel(configB, NOW);
    EXPECT_FALSE(FileUtils::IsExistPath(dirA));   // 10d > 7d: deleted
    EXPECT_TRUE(FileUtils::IsExistPath(dirB));    // 10d < 180d: kept
    FileUtils::DeleteDir(dirB);
}

/**
 * @tc.name: EmptyRecordNoDelete001
 * @tc.desc: Empty usage record is skipped without delete and without timestamp update (AC-1.5)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, EmptyRecordNoDelete001, TestSize.Level1)
{
    std::string dir = MakeModelDir("aging_empty_record_model");
    ModelConfig config = MakeConfig("aging_empty_record_model", 30);
    // no record in the map: isEmpty path

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    int32_t ret = manager.ProcessModel(config, NOW);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(FileUtils::IsExistPath(dir));
    // empty record stays untouched: still empty after the scan
    int64_t value = -1;
    bool isEmpty = false;
    LastUsedTimeStore::GetInstance().GetLastUsedTime("aging_empty_record_model", value, isEmpty);
    EXPECT_TRUE(isEmpty);
    EXPECT_EQ(value, 0);
    FileUtils::DeleteDir(dir);
}

/**
 * @tc.name: RecordReadFailIsolated001
 * @tc.desc: Last-used record read failure skips only that model, scan continues (AC-4.1)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, RecordReadFailIsolated001, TestSize.Level1)
{
    std::string dirFail = MakeModelDir("aging_readfail_model");
    std::string dirOk = MakeModelDir("aging_readok_model");
    ModelConfig configFail = MakeConfig("aging_readfail_model", 30);
    ModelConfig configOk = MakeConfig("aging_readok_model", 30);
    LastUsedTimeStore::lastUsedErrorOverride_ = static_cast<int32_t>(MMSError::MANAGE_E_FILE_READ_FAILED);
    LastUsedTimeStore::lastUsedMap_["aging_readok_model"] = NOW - 60 * MS_PER_DAY;

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    int32_t ret = manager.ProcessModel(configFail, NOW);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(FileUtils::IsExistPath(dirFail));   // read failure never deletes

    LastUsedTimeStore::lastUsedErrorOverride_ = static_cast<int32_t>(MMSError::E_OK);
    ret = manager.ProcessModel(configOk, NOW);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(FileUtils::IsExistPath(dirOk));    // scan continues for other models
    FileUtils::DeleteDir(dirFail);
}

/**
 * @tc.name: StoreFileMissingNoDelete001
 * @tc.desc: Store file missing (FILE_NOT_FOUND) never triggers deletion (AC-5.2/EX-8)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, StoreFileMissingNoDelete001, TestSize.Level1)
{
    std::string dir = MakeModelDir("aging_storemissing_model");
    ModelConfig config = MakeConfig("aging_storemissing_model", 30);
    LastUsedTimeStore::lastUsedErrorOverride_ = static_cast<int32_t>(MMSError::MANAGE_E_FILE_NOT_FOUND);

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    int32_t ret = manager.ProcessModel(config, NOW);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(FileUtils::IsExistPath(dir));
    FileUtils::DeleteDir(dir);
}

/**
 * @tc.name: LockBusySkip001
 * @tc.desc: A dir externally locked via flock is skipped by aging (AC-4.3/EX-10)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, LockBusySkip001, TestSize.Level1)
{
    std::string dir = MakeModelDir("aging_locked_model");
    std::string lockFile = dir + "/.lock";
    int fd = open(lockFile.c_str(), O_CREAT | O_RDWR, 0644);
    ASSERT_GE(fd, 0);
    ASSERT_EQ(flock(fd, LOCK_EX | LOCK_NB), 0);

    ModelConfig config = MakeConfig("aging_locked_model", 30);
    LastUsedTimeStore::lastUsedMap_["aging_locked_model"] = NOW - 100 * MS_PER_DAY;

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    int32_t ret = manager.ProcessModel(config, NOW);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(FileUtils::IsExistPath(dir));      // locked: kept, next scan retries

    flock(fd, LOCK_UN);
    close(fd);
    FileUtils::DeleteDir(dir);
}

/**
 * @tc.name: ShouldRunScanGate001
 * @tc.desc: 24h gate: >24h runs, <24h skips (AC-3.1/AC-3.2/EX-14)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, ShouldRunScanGate001, TestSize.Level1)
{
    ModelAgingManager &manager = ModelAgingManager::GetInstance();

    // last scan 25h ago: run
    LastUsedTimeStore::lastScanEmpty_ = false;
    LastUsedTimeStore::lastScanTime_ = NOW - 25 * 60 * 60 * 1000;
    EXPECT_TRUE(manager.ShouldRunScan(NOW));

    // last scan 1h ago: skip
    LastUsedTimeStore::lastScanTime_ = NOW - 1 * 60 * 60 * 1000;
    EXPECT_FALSE(manager.ShouldRunScan(NOW));

    // scan time missing: treated as overdue, run
    LastUsedTimeStore::lastScanEmpty_ = true;
    LastUsedTimeStore::lastScanTime_ = 0;
    EXPECT_TRUE(manager.ShouldRunScan(NOW));

    // scan time unreadable: treated as overdue, run (AC-3.3)
    LastUsedTimeStore::lastScanErrorOverride_ = static_cast<int32_t>(MMSError::MANAGE_E_FILE_READ_FAILED);
    EXPECT_TRUE(manager.ShouldRunScan(NOW));
    LastUsedTimeStore::lastScanErrorOverride_ = static_cast<int32_t>(MMSError::E_OK);
}

/**
 * @tc.name: ShouldRunScanClockRollback001
 * @tc.desc: Clock rollback keeps the old scan time and skips this round (AC-3.3/EX-13)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, ShouldRunScanClockRollback001, TestSize.Level1)
{
    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    int64_t lastScan = NOW + 10 * 60 * 60 * 1000;   // ahead of now: clock rolled back
    LastUsedTimeStore::lastScanEmpty_ = false;
    LastUsedTimeStore::lastScanTime_ = lastScan;
    EXPECT_FALSE(manager.ShouldRunScan(NOW));
    // old value preserved
    int64_t gotScan = 0;
    bool isEmpty = true;
    LastUsedTimeStore::GetInstance().GetLastScanTime(gotScan, isEmpty);
    EXPECT_FALSE(isEmpty);
    EXPECT_EQ(gotScan, lastScan);
}

/**
 * @tc.name: ClockRollbackLastUsed001
 * @tc.desc: Last-used time ahead of now keeps the value and skips aging (EX-13)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, ClockRollbackLastUsed001, TestSize.Level1)
{
    std::string dir = MakeModelDir("aging_rollback_model");
    ModelConfig config = MakeConfig("aging_rollback_model", 30);
    LastUsedTimeStore::lastUsedMap_["aging_rollback_model"] = NOW + 10 * 60 * 60 * 1000;

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    int32_t ret = manager.ProcessModel(config, NOW);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(FileUtils::IsExistPath(dir));
    // old value preserved
    int64_t value = 0;
    bool isEmpty = true;
    LastUsedTimeStore::GetInstance().GetLastUsedTime("aging_rollback_model", value, isEmpty);
    EXPECT_FALSE(isEmpty);
    EXPECT_EQ(value, NOW + 10 * 60 * 60 * 1000);
    FileUtils::DeleteDir(dir);
}

/**
 * @tc.name: ModelDirNotExistSkip001
 * @tc.desc: Config without an installed model dir is skipped silently (EX-12)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, ModelDirNotExistSkip001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("aging_no_dir_model", 30);
    LastUsedTimeStore::lastUsedMap_["aging_no_dir_model"] = NOW - 365 * MS_PER_DAY;

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    int32_t ret = manager.ProcessModel(config, NOW);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: RunAgingScanEndToEnd001
 * @tc.desc: RunAgingScan deletes only the expired model and persists the scan time (AC-5.1)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, RunAgingScanEndToEnd001, TestSize.Level1)
{
    std::string dirExpired = MakeModelDir("aging_e2e_expired");
    std::string dirFresh = MakeModelDir("aging_e2e_fresh");
    ModelConfig expired = MakeConfig("aging_e2e_expired", 7);
    ModelConfig fresh = MakeConfig("aging_e2e_fresh", 90);
    LastUsedTimeStore::lastUsedMap_["aging_e2e_expired"] = NOW - 30 * MS_PER_DAY;
    LastUsedTimeStore::lastUsedMap_["aging_e2e_fresh"] = NOW - 10 * MS_PER_DAY;

    LocalModelConfigManager &configManager = LocalModelConfigManager::GetInstance();
    configManager.romModelConfigs_[expired.modelName] = expired;
    configManager.romModelConfigs_[fresh.modelName] = fresh;

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    int32_t ret = manager.RunAgingScan();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(FileUtils::IsExistPath(dirExpired));
    EXPECT_TRUE(FileUtils::IsExistPath(dirFresh));
    // scan time persisted
    int64_t gotScan = 0;
    bool isEmpty = true;
    LastUsedTimeStore::GetInstance().GetLastScanTime(gotScan, isEmpty);
    EXPECT_FALSE(isEmpty);
    EXPECT_GT(gotScan, 0);

    configManager.romModelConfigs_.erase(expired.modelName);
    configManager.romModelConfigs_.erase(fresh.modelName);
    FileUtils::DeleteDir(dirFresh);
}

/**
 * @tc.name: RunAgingScanWithinGateSkip001
 * @tc.desc: RunAgingScan within 24h of the last scan does not delete (AC-3.2)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, RunAgingScanWithinGateSkip001, TestSize.Level1)
{
    std::string dir = MakeModelDir("aging_gate_model");
    ModelConfig config = MakeConfig("aging_gate_model", 7);
    LastUsedTimeStore::lastUsedMap_["aging_gate_model"] = NOW - 30 * MS_PER_DAY;
    LastUsedTimeStore::lastScanEmpty_ = false;
    LastUsedTimeStore::lastScanTime_ = NOW - 1 * 60 * 60 * 1000;   // 1h ago

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    int32_t ret = manager.RunAgingScan();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(FileUtils::IsExistPath(dir));
    FileUtils::DeleteDir(dir);
}

/**
 * @tc.name: RunAgingScanAlreadyRunning001
 * @tc.desc: A second concurrent RunAgingScan is rejected by the CAS guard and skips (re-entry guard)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, RunAgingScanAlreadyRunning001, TestSize.Level1)
{
    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    // hold the running_ flag like an in-flight scan would; re-entry must skip
    manager.running_.store(true);
    LastUsedTimeStore::lastScanTime_ = 0;
    LastUsedTimeStore::lastScanEmpty_ = true;
    int32_t ret = manager.RunAgingScan();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    // skipped before any scan-time write: the record stays empty
    int64_t gotScan = 1;
    bool isEmpty = false;
    LastUsedTimeStore::GetInstance().GetLastScanTime(gotScan, isEmpty);
    EXPECT_TRUE(isEmpty);
    manager.running_.store(false);
}

/**
 * @tc.name: RunAgingScanPersistFailTolerated001
 * @tc.desc: Unreadable/persist-failing scan time is tolerated: scan still runs and returns OK (EX-3 / AC-3.3)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, RunAgingScanPersistFailTolerated001, TestSize.Level1)
{
    std::string dir = MakeModelDir("aging_persistfail_model");
    ModelConfig config = MakeConfig("aging_persistfail_model", 7);
    LastUsedTimeStore::lastUsedMap_["aging_persistfail_model"] = NOW - 30 * MS_PER_DAY;
    LocalModelConfigManager &configManager = LocalModelConfigManager::GetInstance();
    configManager.romModelConfigs_[config.modelName] = config;

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    // read fails -> treated as overdue; write of the new scan time also fails -> only logged
    LastUsedTimeStore::lastScanErrorOverride_ = static_cast<int32_t>(MMSError::MANAGE_E_FILE_READ_FAILED);
    LastUsedTimeStore::setScanErrorOverride_ = static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED);
    int32_t ret = manager.RunAgingScan();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    // the scan itself still processed models despite persist failure
    EXPECT_FALSE(FileUtils::IsExistPath(dir));
    configManager.romModelConfigs_.erase(config.modelName);
}

/**
 * @tc.name: MalformedOtaPathFallback001
 * @tc.desc: A malformed otaPath (not ending with /<modelName>) falls back to deleting the version dir,
 *           never wiping unrelated dirs (defensive guard)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, MalformedOtaPathFallback001, TestSize.Level1)
{
    std::string dir = MakeModelDir("aging_fallback_model");
    ModelConfig config = MakeConfig("aging_fallback_model", 30);
    // malformed otaPath: version-level only, does not end with /<modelName>;
    // CLOUD_ROM keeps modelDir == otaPath so the dir exists and the guard branch is reachable
    config.updateType = UpdateType::CLOUD_ROM;
    config.otaPath = dir + "/";
    LastUsedTimeStore::lastUsedMap_["aging_fallback_model"] = NOW - 100 * MS_PER_DAY;

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    int32_t ret = manager.ProcessModel(config, NOW);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    // fallback deleted the version-level dir (modelDir), the models root is untouched
    EXPECT_FALSE(FileUtils::IsExistPath(dir));
    EXPECT_TRUE(FileUtils::IsExistPath(MMS_MODEL_ROOT));
}

/**
 * @tc.name: RemoveRecordAndStatusFailures001
 * @tc.desc: Failures to flush the OTA record or reset the status are contained: dir deletion already happened (EX-11)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, RemoveRecordAndStatusFailures001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("aging_removefail_model", 30);
    // READY so the status reset performs a real READY->UNDOWNLOADED transition below
    ModelStatusManager &statusManager = ModelStatusManager::GetInstance();
    statusManager.SetModelStatus("aging_removefail_model", ModelStatus::READY);
    // close the preference storage both FlushModelConfig (backup pref write) and
    // ModelStatusManager (status persist) depend on -> both fail internally
    ASSERT_TRUE(PreferenceManager::GetInstance().ClosePreferences());

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    // must not crash and must not throw; both failure branches only log
    manager.RemoveModelRecordAndStatus(config);

    ASSERT_TRUE(PreferenceManager::GetInstance().InitPreference());
    statusManager.modelStatus_.erase("aging_removefail_model");
}

/**
 * @tc.name: RecordAgingDeleteTelemetry_EmptyModelName_002
 * @tc.desc: A telemetry write failure is contained and only logged (line 281 true):
 *           an empty model name makes RecordDelete reject the record, so the scan
 *           must not add any telemetry entry and must not crash.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, RecordAgingDeleteTelemetry_EmptyModelName_002, TestSize.Level1)
{
    std::vector<TelemetryRecord> before;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(before), static_cast<int32_t>(MMSError::E_OK));

    ModelConfig config = MakeConfig("", 30);
    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    // RecordDelete rejects an empty model name -> RecordAgingDeleteTelemetry only logs
    manager.RecordAgingDeleteTelemetry(config, std::string(MMS_MODEL_ROOT) + "aging_telemetry_fail", 0);

    std::vector<TelemetryRecord> after;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(after), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(after.size(), before.size());
}

/**
 * @tc.name: ResolveDeleteDirEmptyOtaPath001
 * @tc.desc: An empty otaPath normalizes to an empty delete dir, so the guard falls back
 *           to the version-level dir (lines 259/265, empty branch)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, ResolveDeleteDirEmptyOtaPath001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("aging_resolve_empty", 30);
    config.otaPath = "";
    const std::string versionDir = "/data/service/el1/public/dcas_service/models/aging_resolve_empty/1";

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    // must never return an empty string: the fallback keeps the delete at version level
    EXPECT_EQ(manager.ResolveDeleteDir(config, versionDir), versionDir);
}

/**
 * @tc.name: ResolveDeleteDirTrailingSlash001
 * @tc.desc: A trailing-slash otaPath is trimmed by the while loop and resolves to the
 *           model-name-level dir (line 259, pop branch)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, ResolveDeleteDirTrailingSlash001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("aging_resolve_slash", 30);
    config.otaPath = "/data/service/el1/public/dcas_service/models/aging_resolve_slash/";
    const std::string versionDir = "/data/service/el1/public/dcas_service/models/aging_resolve_slash/1";

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    EXPECT_EQ(manager.ResolveDeleteDir(config, versionDir),
        "/data/service/el1/public/dcas_service/models/aging_resolve_slash");
}

/**
 * @tc.name: ResolveDeleteDirShortPath001
 * @tc.desc: A delete dir shorter than the "/<modelName>" suffix falls back to the
 *           version-level dir (line 265, size branch)
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, ResolveDeleteDirShortPath001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("aging_resolve_short_long_name", 30);
    config.otaPath = "/m";   // far shorter than "/aging_resolve_short_long_name"
    const std::string versionDir = "/data/service/el1/public/dcas_service/models/somewhere/1";

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    EXPECT_EQ(manager.ResolveDeleteDir(config, versionDir), versionDir);
}

/**
 * @tc.name: ResolveDeleteDirSuffixMismatch001
 * @tc.desc: A delete dir not ending with "/<modelName>" falls back to the version-level
 *           dir (line 265, compare branch), direct deterministic call
 * @tc.type: FUNC
 */
HWTEST_F(ModelAgingManagerTest, ResolveDeleteDirSuffixMismatch001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("aging_resolve_suffix", 30);
    config.otaPath = "/data/service/el1/public/dcas_service/models/someother_model";
    const std::string versionDir = "/data/service/el1/public/dcas_service/models/someother_model/1";

    ModelAgingManager &manager = ModelAgingManager::GetInstance();
    EXPECT_EQ(manager.ResolveDeleteDir(config, versionDir), versionDir);
}

}  // namespace ModelManagerService
}  // namespace OHOS
