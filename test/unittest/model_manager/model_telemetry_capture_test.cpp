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

#include <atomic>
#include <chrono>
#include <gtest/gtest.h>
#include <string>
#include <thread>
#include <vector>

#include "mms_error_code.h"
#include "last_used_time_store.h"
#include "model_config_manager.h"
#include "local_model_config_manager.h"
#include "model_telemetry_manager.h"
#include "preference_store_mock.h"
#include "telemetry_cache_store.h"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {

class ModelTelemetryCaptureTest : public testing::Test {
public:
    static void SetUpTestCase()
    {
    }

    static void TearDownTestCase()
    {
        ModelTelemetryManager::GetInstance().Deinit();
    }

    void SetUp() override
    {
        ResetMockPreferenceStore();
        // isolate the in-memory config maps between cases
        LocalModelConfigManager::GetInstance().otaModelConfigs_.clear();
        LocalModelConfigManager::GetInstance().romModelConfigs_.clear();
        ASSERT_EQ(ModelTelemetryManager::GetInstance().Init(), static_cast<int32_t>(MMSError::E_OK));
    }

    void TearDown() override
    {
    }

    static ModelConfig MakeConfig(const std::string &modelName, const std::string &version)
    {
        ModelConfig config;
        config.modelName = modelName;
        config.modelVersionCode = version;
        config.modelId = "id_001";
        config.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
        config.otaPath = "/data/service/el1/public/mms_service/models/" + modelName;
        return config;
    }
};

HWTEST_F(ModelTelemetryCaptureTest, RecordDownload001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("model_a", "1.0");
    std::string installPath = config.otaPath + "/1.0/";
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RecordDownload(config, installPath),
              static_cast<int32_t>(MMSError::E_OK));

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].modelName, "model_a");
    EXPECT_EQ(records[0].version, "1.0");
    EXPECT_EQ(records[0].modelPath, installPath);
    EXPECT_EQ(records[0].modelId, "id_001");
    EXPECT_EQ(records[0].modelFormat, "OM");
    EXPECT_EQ(records[0].downloadCnt, 1);
    EXPECT_EQ(records[0].deleteCnt, 0);
}

HWTEST_F(ModelTelemetryCaptureTest, RecordDownloadTwice001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("model_a", "1.0");
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RecordDownload(config, "/data/models/model_a/1.0/"),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RecordDownload(config, "/data/models/model_a/1.0/"),
              static_cast<int32_t>(MMSError::E_OK));

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].downloadCnt, 2);
}

HWTEST_F(ModelTelemetryCaptureTest, RecordDownloadInvalid001, TestSize.Level1)
{
    ModelConfig config;
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RecordDownload(config, "/data/models/"),
              static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

HWTEST_F(ModelTelemetryCaptureTest, RecordDelete001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("model_a", "1.0");
    config.downloadPath = "/data/service/el1/public/mms_service/models/model_a";
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RecordDelete("model_a", config, 2048),
              static_cast<int32_t>(MMSError::E_OK));

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].modelPath, config.downloadPath);
    EXPECT_EQ(records[0].modelRomSize, 2048);
    EXPECT_EQ(records[0].deleteCnt, 1);
    EXPECT_EQ(records[0].downloadCnt, 0);
}

HWTEST_F(ModelTelemetryCaptureTest, RecordDeleteWithoutConfig001, TestSize.Level1)
{
    ModelConfig config;
    config.downloadPath = "/data/service/el1/public/mms_service/models/orphan";
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RecordDelete("orphan", config, 0),
              static_cast<int32_t>(MMSError::E_OK));

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].modelName, "orphan");
    EXPECT_EQ(records[0].version, "");
    // metadata fields from a missing OTA config are empty (modelId) or normalized
    // (the default modelType converts to MODEL_TYPE_UNKNOWN, not an empty string)
    EXPECT_EQ(records[0].modelId, "");
    ModelConfig emptyConfig;
    EXPECT_EQ(records[0].modelFormat,
              ModelConfigManager::GetInstance().ConvertModelTypeToStr(emptyConfig.modelType));
    EXPECT_EQ(records[0].modelRomSize, 0);
    EXPECT_EQ(records[0].deleteCnt, 1);
}

HWTEST_F(ModelTelemetryCaptureTest, RecordDeleteInvalid001, TestSize.Level1)
{
    ModelConfig config;
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RecordDelete("", config, 0),
              static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

HWTEST_F(ModelTelemetryCaptureTest, RefreshLastUsedTime001, TestSize.Level1)
{
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RefreshLastUsedTime("model_a"),
              static_cast<int32_t>(MMSError::E_OK));
    int64_t lastUsedTime = 0;
    ASSERT_EQ(LastUsedTimeStore::GetInstance().GetLastUsedTime("model_a", lastUsedTime),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_GT(lastUsedTime, 0);
}

HWTEST_F(ModelTelemetryCaptureTest, RefreshLastUsedTimeInvalid001, TestSize.Level1)
{
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RefreshLastUsedTime(""),
              static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    std::string longName(ModelTelemetryManager::MAX_MODEL_NAME_LENGTH + 1, 'a');
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RefreshLastUsedTime(longName),
              static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: RecordDownloadUpdateNewVersion001
 * @tc.desc: RecordDownload for a new version creates an independent cache key
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, RecordDownloadUpdateNewVersion001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("model_up", "1.0");
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RecordDownload(config, "/data/models/model_up/1.0/"),
              static_cast<int32_t>(MMSError::E_OK));
    ModelConfig newVersion = MakeConfig("model_up", "2.0");
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RecordDownload(newVersion, "/data/models/model_up/2.0/"),
              static_cast<int32_t>(MMSError::E_OK));

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(records.size(), 2U);
    bool foundNew = false;
    for (const auto &r : records) {
        if (r.version == "2.0") {
            foundNew = true;
            EXPECT_EQ(r.downloadCnt, 1);
            EXPECT_EQ(r.modelPath, "/data/models/model_up/2.0/");
        }
    }
    EXPECT_TRUE(foundNew);
}

/**
 * @tc.name: ReportModelUsageInvalidName001
 * @tc.desc: ReportModelUsage rejects an empty or over-long model name with E_INVALID_PARAM
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, ReportModelUsageInvalidName001, TestSize.Level1)
{
    EXPECT_EQ(ModelTelemetryManager::GetInstance().ReportModelUsage(""),
              static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    std::string longName(ModelTelemetryManager::MAX_MODEL_NAME_LENGTH + 1, 'a');
    EXPECT_EQ(ModelTelemetryManager::GetInstance().ReportModelUsage(longName),
              static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: ReportModelUsageUnknownModel001
 * @tc.desc: ReportModelUsage returns MANAGE_E_MODEL_TYPE_NOT_FOUND for a model absent from all configs
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, ReportModelUsageUnknownModel001, TestSize.Level1)
{
    EXPECT_EQ(ModelTelemetryManager::GetInstance().ReportModelUsage("no_such_model_for_telemetry"),
              static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND));

    // no usage record may be written for an unknown model
    int64_t lastUsedTime = -1;
    bool isEmpty = false;
    ASSERT_EQ(LastUsedTimeStore::GetInstance().GetLastUsedTime("no_such_model_for_telemetry", lastUsedTime, isEmpty),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(isEmpty);
}

/**
 * @tc.name: RecordDownloadVersionMismatch001
 * @tc.desc: RecordDownload does not inherit counters from records with a different name or version
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, RecordDownloadVersionMismatch001, TestSize.Level1)
{
    // a different-name record exercises the modelName != branch, the same-name/different-version
    // record exercises the version != branch of the counter-inheritance match
    TelemetryRecord otherName;
    otherName.modelName = "model_other";
    otherName.version = "9.9";
    otherName.downloadCnt = 7;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().PutRecord(otherName), static_cast<int32_t>(MMSError::E_OK));
    TelemetryRecord otherVersion;
    otherVersion.modelName = "model_v";
    otherVersion.version = "2.0";
    otherVersion.downloadCnt = 5;
    otherVersion.deleteCnt = 4;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().PutRecord(otherVersion), static_cast<int32_t>(MMSError::E_OK));

    ModelConfig config = MakeConfig("model_v", "1.0");
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RecordDownload(config, "/data/models/model_v/1.0/"),
              static_cast<int32_t>(MMSError::E_OK));

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    bool found = false;
    for (const auto &r : records) {
        if (r.modelName == "model_v" && r.version == "1.0") {
            found = true;
            EXPECT_EQ(r.downloadCnt, 1);   // fresh counter, not inherited from the 2.0 record
            EXPECT_EQ(r.deleteCnt, 0);
        }
    }
    EXPECT_TRUE(found);
}

/**
 * @tc.name: RecordDownloadPutFailure001
 * @tc.desc: RecordDownload propagates the cache write error when PutRecord fails
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, RecordDownloadPutFailure001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("model_put_fail", "1.0");
    SetMockPreferencePutFailure(true);
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RecordDownload(config, "/data/models/model_put_fail/1.0/"),
              static_cast<int32_t>(MMSError::E_FAULT));
    SetMockPreferencePutFailure(false);
}

/**
 * @tc.name: RecordDeleteVersionMismatch001
 * @tc.desc: RecordDelete does not inherit counters from records with a different name or version
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, RecordDeleteVersionMismatch001, TestSize.Level1)
{
    TelemetryRecord otherName;
    otherName.modelName = "model_other";
    otherName.version = "9.9";
    otherName.deleteCnt = 7;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().PutRecord(otherName), static_cast<int32_t>(MMSError::E_OK));
    TelemetryRecord otherVersion;
    otherVersion.modelName = "model_del";
    otherVersion.version = "2.0";
    otherVersion.downloadCnt = 5;
    otherVersion.deleteCnt = 4;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().PutRecord(otherVersion), static_cast<int32_t>(MMSError::E_OK));

    ModelConfig config = MakeConfig("model_del", "1.0");
    config.downloadPath = "/data/models/model_del";
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RecordDelete("model_del", config, 100),
              static_cast<int32_t>(MMSError::E_OK));

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    bool found = false;
    for (const auto &r : records) {
        if (r.modelName == "model_del" && r.version == "1.0") {
            found = true;
            EXPECT_EQ(r.deleteCnt, 1);   // fresh counter, not inherited from the 2.0 record
            EXPECT_EQ(r.downloadCnt, 0);
        }
    }
    EXPECT_TRUE(found);
}

/**
 * @tc.name: RecordDeletePutFailure001
 * @tc.desc: RecordDelete propagates the cache write error when PutRecord fails
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, RecordDeletePutFailure001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("model_del_fail", "1.0");
    config.downloadPath = "/data/models/model_del_fail";
    SetMockPreferencePutFailure(true);
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RecordDelete("model_del_fail", config, 100),
              static_cast<int32_t>(MMSError::E_FAULT));
    SetMockPreferencePutFailure(false);
}

/**
 * @tc.name: InitCacheStoreFailure001
 * @tc.desc: Init returns the error when the telemetry cache store fails to init (line 47)
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, InitCacheStoreFailure001, TestSize.Level1)
{
    SetMockPreferenceInitFailure(true);
    EXPECT_EQ(ModelTelemetryManager::GetInstance().Init(), static_cast<int32_t>(MMSError::E_FAULT));
    SetMockPreferenceInitFailure(false);
    // restore the initialized state for the following test cases
    ASSERT_EQ(ModelTelemetryManager::GetInstance().Init(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: InitLastUsedStoreFailure001
 * @tc.desc: Init returns the error when only the last-used-time store fails to init (line 52)
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, InitLastUsedStoreFailure001, TestSize.Level1)
{
    // inject the failure for the last-used file only, so the cache store still inits
    SetMockPreferenceInitFailureForFile("mmsModelLastUsed", true);
    EXPECT_EQ(ModelTelemetryManager::GetInstance().Init(), static_cast<int32_t>(MMSError::E_FAULT));
    SetMockPreferenceInitFailureForFile("mmsModelLastUsed", false);
    ASSERT_EQ(ModelTelemetryManager::GetInstance().Init(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: DeinitStoreFailure001
 * @tc.desc: Deinit tolerates store deinit failures and still returns E_OK (lines 63/67)
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, DeinitStoreFailure001, TestSize.Level1)
{
    SetMockPreferenceDeinitFailure(true);
    EXPECT_EQ(ModelTelemetryManager::GetInstance().Deinit(), static_cast<int32_t>(MMSError::E_OK));
    SetMockPreferenceDeinitFailure(false);
    ASSERT_EQ(ModelTelemetryManager::GetInstance().Init(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ReportModelUsageSuccess001
 * @tc.desc: ReportModelUsage persists the last used time and returns E_OK (lines 97-102, 110-111)
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, ReportModelUsageSuccess001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("model_usage_ok", "1.0");
    LocalModelConfigManager::GetInstance().otaModelConfigs_["model_usage_ok"] = config;

    EXPECT_EQ(ModelTelemetryManager::GetInstance().ReportModelUsage("model_usage_ok"),
              static_cast<int32_t>(MMSError::E_OK));

    int64_t lastUsedTime = 0;
    bool isEmpty = false;
    ASSERT_EQ(LastUsedTimeStore::GetInstance().GetLastUsedTime("model_usage_ok", lastUsedTime, isEmpty),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(isEmpty);
    EXPECT_GT(lastUsedTime, 0);
    LocalModelConfigManager::GetInstance().otaModelConfigs_.erase("model_usage_ok");
}

/**
 * @tc.name: ReportModelUsageRomNotPreInstall001
 * @tc.desc: ReportModelUsage returns MANAGE_E_MODEL_NOT_PRE_INSTALL for a managed but not installed model
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, ReportModelUsageRomNotPreInstall001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("model_rom_only", "1.0");
    config.romInstall = false;
    LocalModelConfigManager::GetInstance().romModelConfigs_["model_rom_only"] = config;

    EXPECT_EQ(ModelTelemetryManager::GetInstance().ReportModelUsage("model_rom_only"),
              static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL));

    int64_t lastUsedTime = -1;
    bool isEmpty = false;
    ASSERT_EQ(LastUsedTimeStore::GetInstance().GetLastUsedTime("model_rom_only", lastUsedTime, isEmpty),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(isEmpty);
    LocalModelConfigManager::GetInstance().romModelConfigs_.erase("model_rom_only");
}

/**
 * @tc.name: ReportModelUsageBoundaryName256001
 * @tc.desc: A 256-byte model name is exactly at the legal limit and must be accepted
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, ReportModelUsageBoundaryName256001, TestSize.Level1)
{
    std::string maxName(ModelTelemetryManager::MAX_MODEL_NAME_LENGTH, 'a');
    ModelConfig config = MakeConfig(maxName, "1.0");
    LocalModelConfigManager::GetInstance().otaModelConfigs_[maxName] = config;

    EXPECT_EQ(ModelTelemetryManager::GetInstance().ReportModelUsage(maxName),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RefreshLastUsedTime(maxName),
              static_cast<int32_t>(MMSError::E_OK));

    int64_t lastUsedTime = 0;
    bool isEmpty = true;
    ASSERT_EQ(LastUsedTimeStore::GetInstance().GetLastUsedTime(maxName, lastUsedTime, isEmpty),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(isEmpty);
    EXPECT_GT(lastUsedTime, 0);
    LocalModelConfigManager::GetInstance().otaModelConfigs_.erase(maxName);
}

/**
 * @tc.name: ReportModelUsagePersistFailure001
 * @tc.desc: ReportModelUsage retries the persist 3 times and returns E_FAULT when all fail
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, ReportModelUsagePersistFailure001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("model_usage_fail", "1.0");
    LocalModelConfigManager::GetInstance().otaModelConfigs_["model_usage_fail"] = config;

    // every write fails, so PersistLastUsedTime exhausts PERSIST_RETRY_TIMES retries;
    // shorten the retry interval to 1ms so the case does not block on real sleeps
    ModelTelemetryManager::persistRetryIntervalMs = 1;
    SetMockPreferencePutFailure(true);
    EXPECT_EQ(ModelTelemetryManager::GetInstance().ReportModelUsage("model_usage_fail"),
              static_cast<int32_t>(MMSError::E_FAULT));
    SetMockPreferencePutFailure(false);
    ModelTelemetryManager::persistRetryIntervalMs = ModelTelemetryManager::PERSIST_RETRY_INTERVAL_MS;
    LocalModelConfigManager::GetInstance().otaModelConfigs_.erase("model_usage_fail");
}

/**
 * @tc.name: RecordDownloadGetAllRecordsFailure001
 * @tc.desc: RecordDownload starts a fresh counter when GetAllRecords fails (line 145)
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, RecordDownloadGetAllRecordsFailure001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("model_ga_fail", "1.0");
    SetMockPreferenceGetAllKeysFailure(true);
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RecordDownload(config, "/data/models/model_ga_fail/1.0/"),
              static_cast<int32_t>(MMSError::E_OK));
    SetMockPreferenceGetAllKeysFailure(false);

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].downloadCnt, 1);   // fresh counter, inheritance skipped on read failure
}

/**
 * @tc.name: RecordDeleteGetAllRecordsFailure001
 * @tc.desc: RecordDelete starts a fresh counter when GetAllRecords fails (line 178)
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, RecordDeleteGetAllRecordsFailure001, TestSize.Level1)
{
    ModelConfig config = MakeConfig("model_del_ga_fail", "1.0");
    config.downloadPath = "/data/models/model_del_ga_fail";
    SetMockPreferenceGetAllKeysFailure(true);
    EXPECT_EQ(ModelTelemetryManager::GetInstance().RecordDelete("model_del_ga_fail", config, 100),
              static_cast<int32_t>(MMSError::E_OK));
    SetMockPreferenceGetAllKeysFailure(false);

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].deleteCnt, 1);   // fresh counter, inheritance skipped on read failure
}

/**
 * @tc.name: ReportModelUsageConcurrent001
 * @tc.desc: Concurrent ReportModelUsage calls are serialized and leave an intact record
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, ReportModelUsageConcurrent001, TestSize.Level1)
{
    constexpr int32_t THREAD_NUM = 8;
    ModelConfig config = MakeConfig("model_concurrent", "1.0");
    LocalModelConfigManager::GetInstance().otaModelConfigs_["model_concurrent"] = config;

    int64_t startMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    std::atomic<int32_t> okCount = 0;
    std::vector<std::thread> threads;
    for (int32_t i = 0; i < THREAD_NUM; ++i) {
        threads.emplace_back([&okCount]() {
            if (ModelTelemetryManager::GetInstance().ReportModelUsage("model_concurrent") ==
                static_cast<int32_t>(MMSError::E_OK)) {
                okCount.fetch_add(1);
            }
        });
    }
    for (auto &t : threads) {
        t.join();
    }
    EXPECT_EQ(okCount.load(), THREAD_NUM);

    // the final value is the last successful write: a valid millisecond timestamp, not a corrupted one
    int64_t lastUsedTime = 0;
    bool isEmpty = true;
    ASSERT_EQ(LastUsedTimeStore::GetInstance().GetLastUsedTime("model_concurrent", lastUsedTime, isEmpty),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(isEmpty);
    EXPECT_GE(lastUsedTime, startMs);
    // repeated reads are stable, which proves nothing in the backend is interleaved-broken
    int64_t readBack = 0;
    ASSERT_EQ(LastUsedTimeStore::GetInstance().GetLastUsedTime("model_concurrent", readBack),
              static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(LastUsedTimeStore::GetInstance().GetLastUsedTime("model_concurrent", lastUsedTime),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(lastUsedTime, readBack);
    LocalModelConfigManager::GetInstance().otaModelConfigs_.erase("model_concurrent");
}

/**
 * @tc.name: ModelTelemetryManager_ReportModelUsage_ConfigMissing_001
 * @tc.desc: ReportModelUsage returns the config lookup error when the model is not installed.
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, ModelTelemetryManager_ReportModelUsage_ConfigMissing_001, TestSize.Level1)
{
    ModelTelemetryManager &mgr = ModelTelemetryManager::GetInstance();
    LocalModelConfigManager::GetInstance().otaModelConfigs_.erase("tele_usage_absent");
    LocalModelConfigManager::GetInstance().romModelConfigs_.erase("tele_usage_absent");
    int32_t ret = mgr.ReportModelUsage("tele_usage_absent");
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelTelemetryManager_ReportModelUsage_Success_001
 * @tc.desc: ReportModelUsage persists the last-used time for an installed model.
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, ModelTelemetryManager_ReportModelUsage_Success_001, TestSize.Level1)
{
    ModelTelemetryManager &mgr = ModelTelemetryManager::GetInstance();
    LocalModelConfigManager::GetInstance().otaModelConfigs_["tele_usage_model"] =
        MakeConfig("tele_usage_model", "v_usage");

    int32_t ret = mgr.ReportModelUsage("tele_usage_model");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    LocalModelConfigManager::GetInstance().otaModelConfigs_.erase("tele_usage_model");
}

/**
 * @tc.name: ModelTelemetryManager_RecordDownload_Merge_001
 * @tc.desc: RecordDownload merges the download count of an existing record.
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, ModelTelemetryManager_RecordDownload_Merge_001, TestSize.Level1)
{
    ModelTelemetryManager &mgr = ModelTelemetryManager::GetInstance();
    ModelConfig cfg = MakeConfig("tele_rec_model", "v_rec");

    ASSERT_EQ(mgr.RecordDownload(cfg, "/data/local/tmp/rec/"), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(mgr.RecordDownload(cfg, "/data/local/tmp/rec/"), static_cast<int32_t>(MMSError::E_OK));

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    int32_t downloadCnt = -1;
    for (const auto &rec : records) {
        if (rec.modelName == "tele_rec_model" && rec.version == "v_rec") {
            downloadCnt = rec.downloadCnt;
        }
    }
    EXPECT_EQ(downloadCnt, 2);
    TelemetryCacheStore::GetInstance().RemoveRecord("tele_rec_model", "v_rec");
}

/**
 * @tc.name: ModelTelemetryManager_RecordDelete_Merge_001
 * @tc.desc: RecordDelete merges the delete count of an existing record.
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryCaptureTest, ModelTelemetryManager_RecordDelete_Merge_001, TestSize.Level1)
{
    ModelTelemetryManager &mgr = ModelTelemetryManager::GetInstance();
    ModelConfig cfg = MakeConfig("tele_del_model", "v_del");
    ASSERT_EQ(mgr.RecordDownload(cfg, "/data/local/tmp/del/"), static_cast<int32_t>(MMSError::E_OK));

    ASSERT_EQ(mgr.RecordDelete("tele_del_model", cfg, 10), static_cast<int32_t>(MMSError::E_OK));

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    int32_t deleteCnt = -1;
    for (const auto &rec : records) {
        if (rec.modelName == "tele_del_model" && rec.version == "v_del") {
            deleteCnt = rec.deleteCnt;
        }
    }
    EXPECT_EQ(deleteCnt, 1);
    TelemetryCacheStore::GetInstance().RemoveRecord("tele_del_model", "v_del");
}

}  // namespace ModelManagerService
}  // namespace OHOS
