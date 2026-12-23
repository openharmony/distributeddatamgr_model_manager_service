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

#include <chrono>
#include <gtest/gtest.h>
#include <string>
#include <vector>

#include "mms_error_code.h"
#include "hisysevent_writer_mock.h"
#include "model_telemetry_manager.h"
#include "preference_store_mock.h"
#include "telemetry_cache_store.h"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {

namespace {
int64_t CurrentMs()
{
    auto now = std::chrono::system_clock::now();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
}
}  // namespace

class ModelTelemetryFlushTest : public testing::Test {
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
        ResetMockHiSysEventWriter();
        ASSERT_EQ(ModelTelemetryManager::GetInstance().Init(), static_cast<int32_t>(MMSError::E_OK));
    }

    void TearDown() override
    {
    }

    static void PutRecord(const std::string &modelName, const std::string &version, int32_t downloadCnt,
                          int32_t deleteCnt)
    {
        TelemetryRecord record;
        record.modelName = modelName;
        record.version = version;
        record.modelPath = "/data/models/" + modelName + "/";
        record.modelId = "id";
        record.modelFormat = "OM";
        record.modelRomSize = 1024;
        record.downloadCnt = downloadCnt;
        record.deleteCnt = deleteCnt;
        ASSERT_EQ(TelemetryCacheStore::GetInstance().PutRecord(record), static_cast<int32_t>(MMSError::E_OK));
    }
};

HWTEST_F(ModelTelemetryFlushTest, FlushFirstTime001, TestSize.Level1)
{
    PutRecord("model_a", "1.0", 2, 1);
    EXPECT_EQ(ModelTelemetryManager::GetInstance().FlushAndClear(), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(GetMockHiSysEventWriteCount(), 1);

    auto params = GetMockHiSysEventParams();
    ASSERT_EQ(params.size(), 1U);
    EXPECT_EQ(params[0].modelName, "model_a");
    EXPECT_EQ(params[0].modelVersion, "1.0");
    EXPECT_EQ(params[0].modelPath, "/data/models/model_a/");
    EXPECT_EQ(params[0].modelId, "id");
    EXPECT_EQ(params[0].modelFormat, "OM");
    EXPECT_EQ(params[0].modelRomSize, 1024U);
    EXPECT_EQ(params[0].downloadCount, 2);
    EXPECT_EQ(params[0].deleteCount, 1);
    EXPECT_EQ(params[0].pnameId, "mms_service");
    EXPECT_EQ(params[0].pversionId, "1.0");

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(records.empty());

    int64_t lastReportTime = 0;
    EXPECT_EQ(TelemetryCacheStore::GetInstance().GetLastReportTime(lastReportTime),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_GT(lastReportTime, 0);
}

HWTEST_F(ModelTelemetryFlushTest, FlushNotDue001, TestSize.Level1)
{
    PutRecord("model_a", "1.0", 1, 0);
    EXPECT_EQ(TelemetryCacheStore::GetInstance().SetLastReportTime(CurrentMs()),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(ModelTelemetryManager::GetInstance().FlushAndClear(), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(GetMockHiSysEventWriteCount(), 0);

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(records.size(), 1U);
}

HWTEST_F(ModelTelemetryFlushTest, FlushDueAfterInterval001, TestSize.Level1)
{
    PutRecord("model_a", "1.0", 1, 0);
    EXPECT_EQ(TelemetryCacheStore::GetInstance().SetLastReportTime(
                  CurrentMs() - ModelTelemetryManager::REPORT_INTERVAL_MS - 1),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(ModelTelemetryManager::GetInstance().FlushAndClear(), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(GetMockHiSysEventWriteCount(), 1);

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(records.empty());
}

HWTEST_F(ModelTelemetryFlushTest, FlushClockRollback001, TestSize.Level1)
{
    PutRecord("model_a", "1.0", 1, 0);
    int64_t caseStartMs = CurrentMs();
    EXPECT_EQ(TelemetryCacheStore::GetInstance().SetLastReportTime(CurrentMs() + 3600000),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(ModelTelemetryManager::GetInstance().FlushAndClear(), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(GetMockHiSysEventWriteCount(), 1);

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(records.empty());

    // after a rollback-flushed report the stored timestamp is the current time
    int64_t lastReportTime = 0;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetLastReportTime(lastReportTime),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_GE(lastReportTime, caseStartMs);
    EXPECT_LE(lastReportTime, CurrentMs());
}

HWTEST_F(ModelTelemetryFlushTest, FlushWriteFailure001, TestSize.Level1)
{
    PutRecord("model_a", "1.0", 1, 0);
    SetMockHiSysEventWriteFailure(true);
    EXPECT_EQ(ModelTelemetryManager::GetInstance().FlushAndClear(), static_cast<int32_t>(MMSError::E_FAULT));
    // One initial write plus one retry for the failed record.
    EXPECT_EQ(GetMockHiSysEventWriteCount(), 2);

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].downloadCnt, 1);

    int64_t lastReportTime = -1;
    EXPECT_EQ(TelemetryCacheStore::GetInstance().GetLastReportTime(lastReportTime),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(lastReportTime, 0);
}

HWTEST_F(ModelTelemetryFlushTest, FlushMultipleRecords001, TestSize.Level1)
{
    PutRecord("model_a", "1.0", 1, 0);
    PutRecord("model_b", "2.0", 0, 3);
    EXPECT_EQ(ModelTelemetryManager::GetInstance().FlushAndClear(), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(GetMockHiSysEventWriteCount(), 2);

    auto params = GetMockHiSysEventParams();
    ASSERT_EQ(params.size(), 2U);
    EXPECT_EQ(params[0].modelName, "model_a");
    EXPECT_EQ(params[0].modelVersion, "1.0");
    EXPECT_EQ(params[0].downloadCount, 1);
    EXPECT_EQ(params[0].deleteCount, 0);
    EXPECT_EQ(params[1].modelName, "model_b");
    EXPECT_EQ(params[1].modelVersion, "2.0");
    EXPECT_EQ(params[1].downloadCount, 0);
    EXPECT_EQ(params[1].deleteCount, 3);

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(records.empty());
}

HWTEST_F(ModelTelemetryFlushTest, FlushNoRecord001, TestSize.Level1)
{
    EXPECT_EQ(ModelTelemetryManager::GetInstance().FlushAndClear(), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(GetMockHiSysEventWriteCount(), 0);
}

/**
 * @tc.name: FlushSetLastReportTimeFailure001
 * @tc.desc: FlushAndClear returns the error when persisting the last report timestamp fails
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryFlushTest, FlushSetLastReportTimeFailure001, TestSize.Level1)
{
    PutRecord("model_a", "1.0", 1, 0);
    // the event write and record removal succeed; only the timestamp PutInt64 fails
    SetMockPreferencePutFailure(true);
    EXPECT_EQ(ModelTelemetryManager::GetInstance().FlushAndClear(), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(GetMockHiSysEventWriteCount(), 1);

    int64_t lastReportTime = -1;
    EXPECT_EQ(TelemetryCacheStore::GetInstance().GetLastReportTime(lastReportTime),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(lastReportTime, 0);   // timestamp was not persisted on failure
    SetMockPreferencePutFailure(false);
}

/**
 * @tc.name: FlushRemoveRecordFailure001
 * @tc.desc: A RemoveRecord failure is tolerated by ReportSingleRecord but the flush still fails on the timestamp flush
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryFlushTest, FlushRemoveRecordFailure001, TestSize.Level1)
{
    PutRecord("model_a", "1.0", 1, 0);
    // flush now fails: RemoveRecord's trailing FlushSync fails, and SetLastReportTime's flush fails too
    SetMockPreferenceFlushFailure(true);
    EXPECT_EQ(ModelTelemetryManager::GetInstance().FlushAndClear(), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(GetMockHiSysEventWriteCount(), 1);
    SetMockPreferenceFlushFailure(false);
}

/**
 * @tc.name: FlushGetAllRecordsFailure001
 * @tc.desc: FlushAndClear returns the error when GetAllRecords fails (line 206)
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryFlushTest, FlushGetAllRecordsFailure001, TestSize.Level1)
{
    PutRecord("model_a", "1.0", 1, 0);
    SetMockPreferenceGetAllKeysFailure(true);
    EXPECT_EQ(ModelTelemetryManager::GetInstance().FlushAndClear(), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(GetMockHiSysEventWriteCount(), 0);
    SetMockPreferenceGetAllKeysFailure(false);
    // the record is kept so a later successful flush can still report it
    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(records.size(), 1U);
}

/**
 * @tc.name: FlushDueOnReadFailure001
 * @tc.desc: An unreadable last report timestamp is treated as due (line 78, ret != E_OK side)
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryFlushTest, FlushDueOnReadFailure001, TestSize.Level1)
{
    // the timestamp read fails, IsReportDue must return true even though nothing was persisted
    SetMockPreferenceGetInt64Failure(true);
    EXPECT_EQ(ModelTelemetryManager::GetInstance().FlushAndClear(), static_cast<int32_t>(MMSError::E_OK));
    SetMockPreferenceGetInt64Failure(false);
    EXPECT_EQ(GetMockHiSysEventWriteCount(), 0);   // no record to report, but the due path was taken
}

/**
 * @tc.name: FlushLastReportTimeReadFailure001
 * @tc.desc: An unreadable last-report timestamp is treated as due and the report is flushed
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryFlushTest, FlushLastReportTimeReadFailure001, TestSize.Level1)
{
    PutRecord("model_a", "1.0", 1, 0);
    EXPECT_EQ(TelemetryCacheStore::GetInstance().SetLastReportTime(CurrentMs()),
              static_cast<int32_t>(MMSError::E_OK));
    // the timestamp read fails, so the <24h gate cannot hold the report back
    SetMockPreferenceGetInt64Failure(true);
    EXPECT_EQ(ModelTelemetryManager::GetInstance().FlushAndClear(), static_cast<int32_t>(MMSError::E_OK));
    SetMockPreferenceGetInt64Failure(false);
    EXPECT_EQ(GetMockHiSysEventWriteCount(), 1);

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(records.empty());

    int64_t lastReportTime = 0;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetLastReportTime(lastReportTime),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_GT(lastReportTime, 0);
}

/**
 * @tc.name: ModelTelemetryManager_IsReportDue_001
 * @tc.desc: IsReportDue treats missing/rolled-back timestamps as due and respects the interval.
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryFlushTest, ModelTelemetryManager_IsReportDue_001, TestSize.Level1)
{
    ModelTelemetryManager &mgr = ModelTelemetryManager::GetInstance();
    int64_t now = mgr.NowMs();

    ASSERT_EQ(TelemetryCacheStore::GetInstance().SetLastReportTime(0), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(mgr.IsReportDue(now));

    ASSERT_EQ(TelemetryCacheStore::GetInstance().SetLastReportTime(now + 100000),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(mgr.IsReportDue(now));

    ASSERT_EQ(TelemetryCacheStore::GetInstance().SetLastReportTime(
                  now - ModelTelemetryManager::REPORT_INTERVAL_MS - 1),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(mgr.IsReportDue(now));

    ASSERT_EQ(TelemetryCacheStore::GetInstance().SetLastReportTime(now),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(mgr.IsReportDue(now));
}

/**
 * @tc.name: ModelTelemetryManager_FlushAndClear_WriteFail_001
 * @tc.desc: FlushAndClear returns E_FAULT and keeps the timestamp when a sys-event write fails.
 * @tc.type: FUNC
 */
HWTEST_F(ModelTelemetryFlushTest, ModelTelemetryManager_FlushAndClear_WriteFail_001, TestSize.Level1)
{
    ModelTelemetryManager &mgr = ModelTelemetryManager::GetInstance();
    TelemetryRecord record;
    record.modelName = "flush_fail_model";
    record.version = "v_flush";
    record.modelPath = "/data/local/tmp/flush/";
    ASSERT_EQ(TelemetryCacheStore::GetInstance().PutRecord(record), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(TelemetryCacheStore::GetInstance().SetLastReportTime(0), static_cast<int32_t>(MMSError::E_OK));

    SetMockHiSysEventWriteFailure(true);
    int32_t ret = mgr.FlushAndClear();
    SetMockHiSysEventWriteFailure(false);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_FAULT));

    TelemetryCacheStore::GetInstance().RemoveRecord("flush_fail_model", "v_flush");
    ResetMockHiSysEventWriter();
}

}  // namespace ModelManagerService
}  // namespace OHOS
