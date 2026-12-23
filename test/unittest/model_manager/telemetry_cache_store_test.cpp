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
#include <string>
#include <vector>

#include "mms_error_code.h"
#include "preference_store_mock.h"
#include "telemetry_cache_store.h"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {

class TelemetryCacheStoreTest : public testing::Test {
public:
    static void SetUpTestCase()
    {
        TelemetryCacheStore::GetInstance().Init();
    }

    static void TearDownTestCase()
    {
        TelemetryCacheStore::GetInstance().Deinit();
    }

    void SetUp() override
    {
        ResetMockPreferenceStore();
        TelemetryCacheStore::GetInstance().Init();
    }

    void TearDown() override
    {
    }
};

HWTEST_F(TelemetryCacheStoreTest, MakeFieldKey001, TestSize.Level1)
{
    EXPECT_EQ(TelemetryCacheStore::MakeFieldKey("model", "1.0", TelemetryField::PATH), "model__1.0__path");
    EXPECT_EQ(TelemetryCacheStore::MakeFieldKey("model", "", TelemetryField::DOWNLOAD_CNT),
              "model____downloadCnt");
}

HWTEST_F(TelemetryCacheStoreTest, PutAndGetRecord001, TestSize.Level1)
{
    TelemetryRecord record;
    record.modelName = "model_a";
    record.version = "1.0";
    record.modelPath = "/data/models/model_a/";
    record.modelId = "id_001";
    record.modelFormat = "OM";
    record.modelRomSize = 1024;
    record.downloadCnt = 2;
    record.deleteCnt = 1;
    EXPECT_EQ(TelemetryCacheStore::GetInstance().PutRecord(record), static_cast<int32_t>(MMSError::E_OK));

    std::vector<TelemetryRecord> records;
    EXPECT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].modelName, "model_a");
    EXPECT_EQ(records[0].version, "1.0");
    EXPECT_EQ(records[0].modelPath, "/data/models/model_a/");
    EXPECT_EQ(records[0].modelId, "id_001");
    EXPECT_EQ(records[0].modelFormat, "OM");
    EXPECT_EQ(records[0].modelRomSize, 1024);
    EXPECT_EQ(records[0].downloadCnt, 2);
    EXPECT_EQ(records[0].deleteCnt, 1);
}

HWTEST_F(TelemetryCacheStoreTest, InvalidKey001, TestSize.Level1)
{
    TelemetryRecord record;
    record.modelName = "model__a";
    record.version = "1.0";
    EXPECT_EQ(TelemetryCacheStore::GetInstance().PutRecord(record),
              static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    record.modelName = "model_a";
    record.version = "1__0";
    EXPECT_EQ(TelemetryCacheStore::GetInstance().PutRecord(record),
              static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    record.modelName = "";
    record.version = "1.0";
    EXPECT_EQ(TelemetryCacheStore::GetInstance().PutRecord(record),
              static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

HWTEST_F(TelemetryCacheStoreTest, RemoveRecord001, TestSize.Level1)
{
    TelemetryRecord record;
    record.modelName = "model_a";
    record.version = "1.0";
    EXPECT_EQ(TelemetryCacheStore::GetInstance().PutRecord(record), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(TelemetryCacheStore::GetInstance().RemoveRecord("model_a", "1.0"),
              static_cast<int32_t>(MMSError::E_OK));

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(records.empty());
}

HWTEST_F(TelemetryCacheStoreTest, ClearField001, TestSize.Level1)
{
    TelemetryRecord record;
    record.modelName = "model_a";
    record.version = "1.0";
    record.downloadCnt = 5;
    record.deleteCnt = 5;
    EXPECT_EQ(TelemetryCacheStore::GetInstance().PutRecord(record), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(TelemetryCacheStore::GetInstance().ClearField("model_a", "1.0", TelemetryField::DOWNLOAD_CNT),
              static_cast<int32_t>(MMSError::E_OK));

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].downloadCnt, 0);
    EXPECT_EQ(records[0].deleteCnt, 5);
}

HWTEST_F(TelemetryCacheStoreTest, LastReportTime001, TestSize.Level1)
{
    int64_t lastReportTime = -1;
    EXPECT_EQ(TelemetryCacheStore::GetInstance().GetLastReportTime(lastReportTime),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(lastReportTime, 0);
    EXPECT_EQ(TelemetryCacheStore::GetInstance().SetLastReportTime(123456789),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(TelemetryCacheStore::GetInstance().GetLastReportTime(lastReportTime),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(lastReportTime, 123456789);
}

HWTEST_F(TelemetryCacheStoreTest, PutFailure001, TestSize.Level1)
{
    SetMockPreferencePutFailure(true);
    TelemetryRecord record;
    record.modelName = "model_a";
    record.version = "1.0";
    EXPECT_EQ(TelemetryCacheStore::GetInstance().PutRecord(record), static_cast<int32_t>(MMSError::E_FAULT));
    SetMockPreferencePutFailure(false);
}

/**
 * @tc.name: PutRecordFlushFailure001
 * @tc.desc: PutRecord surfaces the flush error when the backend flush fails after all fields are written
 * @tc.type: FUNC
 */
HWTEST_F(TelemetryCacheStoreTest, PutRecordFlushFailure001, TestSize.Level1)
{
    // all PutString/PutInt64 succeed; only the trailing flush fails
    SetMockPreferenceFlushFailure(true);
    TelemetryRecord record;
    record.modelName = "model_flush";
    record.version = "1.0";
    EXPECT_EQ(TelemetryCacheStore::GetInstance().PutRecord(record), static_cast<int32_t>(MMSError::E_FAULT));
    SetMockPreferenceFlushFailure(false);
}

/**
 * @tc.name: GetAllRecordsSkipsKeyWithoutSeparator001
 * @tc.desc: GetAllRecords ignores a raw key that lacks the "__" field separator (firstPos == npos)
 * @tc.type: FUNC
 */
HWTEST_F(TelemetryCacheStoreTest, GetAllRecordsSkipsKeyWithoutSeparator001, TestSize.Level1)
{
    ASSERT_EQ(TelemetryCacheStore::GetInstance().store_->PutString("noSeparatorKey", "v"),
              static_cast<int32_t>(MMSError::E_OK));
    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(records.empty());
}

/**
 * @tc.name: GetAllRecordsSkipsKeyWithSingleSeparator001
 * @tc.desc: GetAllRecords ignores a key that contains only one "__" (secondPos == npos)
 * @tc.type: FUNC
 */
HWTEST_F(TelemetryCacheStoreTest, GetAllRecordsSkipsKeyWithSingleSeparator001, TestSize.Level1)
{
    ASSERT_EQ(TelemetryCacheStore::GetInstance().store_->PutString("model__onlyone", "v"),
              static_cast<int32_t>(MMSError::E_OK));
    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(records.empty());
}

/**
 * @tc.name: RemoveRecordInvalidKey001
 * @tc.desc: RemoveRecord rejects a model name/version containing the separator with E_INVALID_PARAM
 * @tc.type: FUNC
 */
HWTEST_F(TelemetryCacheStoreTest, RemoveRecordInvalidKey001, TestSize.Level1)
{
    EXPECT_EQ(TelemetryCacheStore::GetInstance().RemoveRecord("model__a", "1.0"),
              static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(TelemetryCacheStore::GetInstance().RemoveRecord("model_a", "1__0"),
              static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: ClearFieldInvalidKey001
 * @tc.desc: ClearField rejects an empty model name with E_INVALID_PARAM
 * @tc.type: FUNC
 */
HWTEST_F(TelemetryCacheStoreTest, ClearFieldInvalidKey001, TestSize.Level1)
{
    EXPECT_EQ(TelemetryCacheStore::GetInstance().ClearField("", "1.0", TelemetryField::PATH),
              static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: SetLastReportTimePutFailure001
 * @tc.desc: SetLastReportTime returns the backend put error when the timestamp write fails
 * @tc.type: FUNC
 */
HWTEST_F(TelemetryCacheStoreTest, SetLastReportTimePutFailure001, TestSize.Level1)
{
    SetMockPreferencePutFailure(true);
    EXPECT_EQ(TelemetryCacheStore::GetInstance().SetLastReportTime(123456789),
              static_cast<int32_t>(MMSError::E_FAULT));
    SetMockPreferencePutFailure(false);
}

/**
 * @tc.name: GetAllRecordsSkipsMetaKey001
 * @tc.desc: GetAllRecords skips the reserved last-report-time metadata key instead of
 *           turning it into a phantom record (line 171 true / line 172).
 * @tc.type: FUNC
 */
HWTEST_F(TelemetryCacheStoreTest, GetAllRecordsSkipsMetaKey001, TestSize.Level1)
{
    // seed only the reserved metadata key (no model record)
    ASSERT_EQ(TelemetryCacheStore::GetInstance().SetLastReportTime(123456789),
              static_cast<int32_t>(MMSError::E_OK));
    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(records.empty());
}

/**
 * @tc.name: GetAllRecordsKeysFailure001
 * @tc.desc: GetAllRecords propagates the error when the backend GetAllKeys fails (line 166)
 * @tc.type: FUNC
 */
HWTEST_F(TelemetryCacheStoreTest, GetAllRecordsKeysFailure001, TestSize.Level1)
{
    TelemetryRecord record;
    record.modelName = "model_a";
    record.version = "1.0";
    ASSERT_EQ(TelemetryCacheStore::GetInstance().PutRecord(record), static_cast<int32_t>(MMSError::E_OK));

    SetMockPreferenceGetAllKeysFailure(true);
    std::vector<TelemetryRecord> records;
    EXPECT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records),
              static_cast<int32_t>(MMSError::E_FAULT));
    SetMockPreferenceGetAllKeysFailure(false);
}

/**
 * @tc.name: RemoveRecordDeleteFailure001
 * @tc.desc: RemoveRecord keeps deleting the remaining fields after a delete failure and
 *           returns E_FAULT (lines 210-216)
 * @tc.type: FUNC
 */
HWTEST_F(TelemetryCacheStoreTest, RemoveRecordDeleteFailure001, TestSize.Level1)
{
    TelemetryRecord record;
    record.modelName = "model_a";
    record.version = "1.0";
    ASSERT_EQ(TelemetryCacheStore::GetInstance().PutRecord(record), static_cast<int32_t>(MMSError::E_OK));

    SetMockPreferenceDeleteFailure(true);
    EXPECT_EQ(TelemetryCacheStore::GetInstance().RemoveRecord("model_a", "1.0"),
              static_cast<int32_t>(MMSError::E_FAULT));
    SetMockPreferenceDeleteFailure(false);

    // the record is still readable because the deletes did not take effect
    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].modelName, "model_a");
}

/**
 * @tc.name: ClearFieldDeleteFailure001
 * @tc.desc: ClearField propagates the error when the backend delete fails (line 229)
 * @tc.type: FUNC
 */
HWTEST_F(TelemetryCacheStoreTest, ClearFieldDeleteFailure001, TestSize.Level1)
{
    TelemetryRecord record;
    record.modelName = "model_a";
    record.version = "1.0";
    ASSERT_EQ(TelemetryCacheStore::GetInstance().PutRecord(record), static_cast<int32_t>(MMSError::E_OK));

    SetMockPreferenceDeleteFailure(true);
    EXPECT_EQ(TelemetryCacheStore::GetInstance().ClearField("model_a", "1.0", TelemetryField::DOWNLOAD_CNT),
              static_cast<int32_t>(MMSError::E_FAULT));
    SetMockPreferenceDeleteFailure(false);

    // the field is still present because the delete did not take effect
    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].downloadCnt, 0);   // PutRecord default, the field was never cleared to a new value
}

}  // namespace ModelManagerService
}  // namespace OHOS
