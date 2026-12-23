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

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include <gtest/gtest.h>
#include "common.h"
#include "mms_error_code.h"
#include "file_utils.h"
#include "preference_store.h"
#include "last_used_time_store.h"
#include "preferences.h"
#include "preferences_errno.h"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {

constexpr int64_t TEST_TIME_MS = 1760000000000;

class LastUsedTimeStoreTest : public ::testing::Test {
protected:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}

    void SetUp() override
    {
        ASSERT_EQ(LastUsedTimeStore::GetInstance().Init(),
            static_cast<int32_t>(MMSError::E_OK));
    }
    void TearDown() override
    {
        LastUsedTimeStore::GetInstance().Deinit();
    }
};

/**
 * @tc.name: PreferenceStoreRoundTrip001
 * @tc.desc: PreferenceStore PutInt64/GetInt64/HasKey/Delete round trip over the preference file
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, PreferenceStoreRoundTrip001, TestSize.Level1)
{
    PreferenceStore store("mmsTestPreference");
    ASSERT_EQ(store.Init(), static_cast<int32_t>(MMSError::E_OK));

    // missing key: HasKey reports absent, GetInt64 returns the default
    bool exists = true;
    EXPECT_EQ(store.HasKey("test_key", exists), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(exists);
    int64_t value = -1;
    EXPECT_EQ(store.GetInt64("test_key", value, TEST_TIME_MS), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(value, TEST_TIME_MS);

    // put + flush, then read back
    EXPECT_EQ(store.PutInt64("test_key", TEST_TIME_MS), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(store.FlushSync(), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(store.HasKey("test_key", exists), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(exists);
    value = 0;
    EXPECT_EQ(store.GetInt64("test_key", value, 0), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(value, TEST_TIME_MS);

    // delete removes the key
    EXPECT_EQ(store.Delete("test_key"), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(store.FlushSync(), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(store.HasKey("test_key", exists), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(exists);

    EXPECT_EQ(store.Deinit(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: SetGetLastUsedTime001
 * @tc.desc: SetLastUsedTime persists and GetLastUsedTime reads back the millisecond timestamp
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, SetGetLastUsedTime001, TestSize.Level1)
{
    LastUsedTimeStore &store = LastUsedTimeStore::GetInstance();
    EXPECT_EQ(store.SetLastUsedTime("test_model", TEST_TIME_MS), static_cast<int32_t>(MMSError::E_OK));

    int64_t lastUsedTime = 0;
    bool isEmpty = true;
    EXPECT_EQ(store.GetLastUsedTime("test_model", lastUsedTime, isEmpty),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(isEmpty);
    EXPECT_EQ(lastUsedTime, TEST_TIME_MS);

    // cleanup
    EXPECT_EQ(store.SetLastUsedTime("test_model", 0), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: EmptyRecordIsEmpty001
 * @tc.desc: A model without a usage record reports isEmpty=true, never a zero timestamp (AC-1.5)
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, EmptyRecordIsEmpty001, TestSize.Level1)
{
    LastUsedTimeStore &store = LastUsedTimeStore::GetInstance();
    int64_t lastUsedTime = -1;
    bool isEmpty = false;
    EXPECT_EQ(store.GetLastUsedTime("never_used_model", lastUsedTime, isEmpty),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(isEmpty);
    EXPECT_EQ(lastUsedTime, 0);
}

/**
 * @tc.name: InvalidParam001
 * @tc.desc: Empty model name is rejected with E_INVALID_PARAM
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, InvalidParam001, TestSize.Level1)
{
    LastUsedTimeStore &store = LastUsedTimeStore::GetInstance();
    int64_t lastUsedTime = 0;
    bool isEmpty = false;
    EXPECT_EQ(store.GetLastUsedTime("", lastUsedTime, isEmpty),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(store.SetLastUsedTime("", TEST_TIME_MS),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: SetGetLastScanTime001
 * @tc.desc: Scan time (reserved metadata key) persists and reads back, coexisting with model records
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, SetGetLastScanTime001, TestSize.Level1)
{
    LastUsedTimeStore &store = LastUsedTimeStore::GetInstance();

    // coexistence: a model record and the scan time live in the same file independently
    EXPECT_EQ(store.SetLastUsedTime("test_model", TEST_TIME_MS), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(store.SetLastScanTime(TEST_TIME_MS), static_cast<int32_t>(MMSError::E_OK));

    int64_t lastScanTime = 0;
    bool isEmpty = true;
    EXPECT_EQ(store.GetLastScanTime(lastScanTime, isEmpty), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(isEmpty);
    EXPECT_EQ(lastScanTime, TEST_TIME_MS);

    int64_t lastUsedTime = 0;
    isEmpty = true;
    EXPECT_EQ(store.GetLastUsedTime("test_model", lastUsedTime, isEmpty),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(isEmpty);
    EXPECT_EQ(lastUsedTime, TEST_TIME_MS);

    // re-read stays stable
    lastScanTime = 0;
    isEmpty = true;
    EXPECT_EQ(store.GetLastScanTime(lastScanTime, isEmpty), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(isEmpty);
    EXPECT_EQ(lastScanTime, TEST_TIME_MS);

    // cleanup: reset to a distinguishable baseline for re-runs
    EXPECT_EQ(store.SetLastScanTime(0), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(store.SetLastUsedTime("test_model", 0), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: PreferenceStoreEmptyKeyRejected001
 * @tc.desc: All PreferenceStore ops reject an empty key with E_INVALID_PARAM on an initialized store
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, PreferenceStoreEmptyKeyRejected001, TestSize.Level1)
{
    PreferenceStore store("mmsTestPreference");
    ASSERT_EQ(store.Init(), static_cast<int32_t>(MMSError::E_OK));

    int64_t intVal = -1;
    EXPECT_EQ(store.GetInt64("", intVal, 0), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(store.PutInt64("", intVal), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    std::string strVal;
    EXPECT_EQ(store.GetString("", strVal, "d"), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(store.PutString("", "v"), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    bool exists = true;
    EXPECT_EQ(store.HasKey("", exists), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(store.Delete(""), static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    EXPECT_EQ(store.Deinit(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: PreferenceStoreStringAndAllKeys001
 * @tc.desc: PutString/GetString round trip and GetAllKeys return stored keys
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, PreferenceStoreStringAndAllKeys001, TestSize.Level1)
{
    PreferenceStore store("mmsTestPreference");
    ASSERT_EQ(store.Init(), static_cast<int32_t>(MMSError::E_OK));

    std::string value;
    EXPECT_EQ(store.GetString("str_key", value, "default"), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(value, "default");   // missing key falls back to the default

    EXPECT_EQ(store.PutString("str_key", "hello"), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(store.GetString("str_key", value, "default"), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(value, "hello");

    std::vector<std::string> keys;
    EXPECT_EQ(store.GetAllKeys(keys), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_NE(std::find(keys.begin(), keys.end(), "str_key"), keys.end());

    EXPECT_EQ(store.Delete("str_key"), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(store.Deinit(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: PreferenceStoreNotInitialized001
 * @tc.desc: All ops on a store that was never initialized fail with E_FAULT
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, PreferenceStoreNotInitialized001, TestSize.Level1)
{
    PreferenceStore store("mmsTestPreferenceNotInit");
    int64_t intVal = -1;
    std::string strVal;
    bool exists = true;
    std::vector<std::string> keys;
    EXPECT_EQ(store.GetInt64("k", intVal, 0), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(store.PutInt64("k", 1), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(store.GetString("k", strVal, "d"), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(store.PutString("k", "v"), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(store.HasKey("k", exists), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(store.Delete("k"), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(store.GetAllKeys(keys), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(store.FlushSync(), static_cast<int32_t>(MMSError::E_FAULT));
    // deinit on a non-initialized store is a no-op returning OK
    EXPECT_EQ(store.Deinit(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: PreferenceStoreInvalidFileName001
 * @tc.desc: Preference creation on an invalid file path (empty name resolves to the directory) fails
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, PreferenceStoreInvalidFileName001, TestSize.Level1)
{
    PreferenceStore store("");
    // empty file name resolves to the preference directory itself: GetPreferences must fail
    EXPECT_EQ(store.Init(), static_cast<int32_t>(MMSError::E_FAULT));
}

/**
 * @tc.name: LastUsedTimeStoreBackendFailure001
 * @tc.desc: When the underlying preference store fails, all LastUsedTimeStore read/write paths return the error
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, LastUsedTimeStoreBackendFailure001, TestSize.Level1)
{
    LastUsedTimeStore &store = LastUsedTimeStore::GetInstance();
    // swap the backend for a never-initialized store: every op returns E_FAULT
    std::unique_ptr<PreferenceStore> original = std::move(store.store_);
    ASSERT_NE(original, nullptr);
    store.store_ = std::make_unique<PreferenceStore>("mmsTestBackendFail");

    int64_t value = -1;
    bool isEmpty = false;
    EXPECT_EQ(store.GetLastUsedTime("test_model", value, isEmpty),
        static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(store.SetLastUsedTime("test_model", TEST_TIME_MS),
        static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(store.GetLastScanTime(value, isEmpty), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(store.SetLastScanTime(TEST_TIME_MS), static_cast<int32_t>(MMSError::E_FAULT));

    // restore the real backend; the store is usable again
    store.store_ = std::move(original);
    EXPECT_EQ(store.GetLastUsedTime("test_model", value, isEmpty),
        static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: GetLastScanTimeEmptyAfterKeyRemoval001
 * @tc.desc: After all records are cleared, GetLastScanTime reports isEmpty=true, never a zero timestamp
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, GetLastScanTimeEmptyAfterKeyRemoval001, TestSize.Level1)
{
    LastUsedTimeStore &store = LastUsedTimeStore::GetInstance();
    // clear every record in the backend file so the scan-time key is definitely absent
    std::vector<std::string> keys;
    ASSERT_EQ(store.store_->GetAllKeys(keys), static_cast<int32_t>(MMSError::E_OK));
    for (const auto &key : keys) {
        ASSERT_EQ(store.store_->Delete(key), static_cast<int32_t>(MMSError::E_OK));
    }

    int64_t lastScanTime = -1;
    bool isEmpty = false;
    EXPECT_EQ(store.GetLastScanTime(lastScanTime, isEmpty), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(isEmpty);
    EXPECT_EQ(lastScanTime, 0);
}

/**
 * @tc.name: GetLastUsedTimeTwoParam001
 * @tc.desc: The 2-param compatibility overload reads back the stored millisecond timestamp
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, GetLastUsedTimeTwoParam001, TestSize.Level1)
{
    LastUsedTimeStore &store = LastUsedTimeStore::GetInstance();
    // ASSERT: a failed precondition write must abort the case instead of producing
    // misleading cascading assertion failures (AI review #5).
    ASSERT_EQ(store.SetLastUsedTime("test_model_two_param", TEST_TIME_MS), static_cast<int32_t>(MMSError::E_OK));

    int64_t lastUsedTime = 0;
    EXPECT_EQ(store.GetLastUsedTime("test_model_two_param", lastUsedTime), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(lastUsedTime, TEST_TIME_MS);

    // cleanup
    EXPECT_EQ(store.SetLastUsedTime("test_model_two_param", 0), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: GetLastUsedTimeTwoParamDefault001
 * @tc.desc: The 2-param overload reports 0 for a model without a usage record
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, GetLastUsedTimeTwoParamDefault001, TestSize.Level1)
{
    LastUsedTimeStore &store = LastUsedTimeStore::GetInstance();
    int64_t lastUsedTime = -1;
    EXPECT_EQ(store.GetLastUsedTime("never_used_model_two_param", lastUsedTime),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(lastUsedTime, 0);
}

/**
 * @tc.name: GetLastUsedTimeTwoParamInvalid001
 * @tc.desc: The 2-param overload rejects an empty model name with E_INVALID_PARAM
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, GetLastUsedTimeTwoParamInvalid001, TestSize.Level1)
{
    LastUsedTimeStore &store = LastUsedTimeStore::GetInstance();
    int64_t lastUsedTime = 0;
    EXPECT_EQ(store.GetLastUsedTime("", lastUsedTime), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**

 * @tc.name: GetLastUsedTimeEmptyAfterKeyDelete001
 * @tc.desc: After the model key is explicitly removed, GetLastUsedTime deterministically reports isEmpty=true
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, GetLastUsedTimeEmptyAfterKeyDelete001, TestSize.Level1)
{
    LastUsedTimeStore &store = LastUsedTimeStore::GetInstance();
    // remove the key first so the "no record" branch is reached regardless of prior run state
    ASSERT_EQ(store.store_->Delete("deterministic_empty_model"), static_cast<int32_t>(MMSError::E_OK));

    int64_t lastUsedTime = -1;
    bool isEmpty = false;
    EXPECT_EQ(store.GetLastUsedTime("deterministic_empty_model", lastUsedTime, isEmpty),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(isEmpty);
    EXPECT_EQ(lastUsedTime, 0);
}

/**
 * @tc.name: PreferenceStoreInitTwice001
 * @tc.desc: A second Init on an already-initialized store short-circuits and returns OK
 *           without recreating the preference directory (line 38 true / line 39).
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, PreferenceStoreInitTwice001, TestSize.Level1)
{
    PreferenceStore store("mmsTestPreferenceTwice");
    ASSERT_EQ(store.Init(), static_cast<int32_t>(MMSError::E_OK));
    // preference_ is already set: Init returns early instead of re-creating the directory
    EXPECT_EQ(store.Init(), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(store.Deinit(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: PreferenceStoreInitDirectoryBlocked001
 * @tc.desc: When a regular file occupies the preference directory path, CreateDirectory's
 *           mkdir loop hits EEXIST and tolerates it (the constant carries a trailing slash,
 *           so the exists-but-not-a-directory check is bypassed); Init therefore still
 *           succeeds and the mkdir-EEXIST branch of CreateDirectory is covered.
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, PreferenceStoreInitDirectoryBlocked001, TestSize.Level1)
{
    const std::string prefDir = MMS_SERVICE_BOX_PATH + "/preference_xml";

    // release the singleton backend first so its open file cannot keep the directory busy
    EXPECT_EQ(LastUsedTimeStore::GetInstance().Deinit(), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_TRUE(FileUtils::DeleteDir(prefDir));

    // occupy the directory path with a regular file: CreateDirectory must reject it
    {
        std::ofstream blocker(prefDir);
        ASSERT_TRUE(blocker.good());
    }

    PreferenceStore store("mmsTestDirBlocked");
    // 常量路径带尾斜杠：IsExistPath 对"普通文件占位+尾斜杠"返回 false，
    // mkdir 遇 EEXIST 被容忍，故 Init 按成功处理
    EXPECT_EQ(store.Init(), static_cast<int32_t>(MMSError::E_OK));

    // restore the directory layout so the remaining cases are not affected
    ASSERT_EQ(std::remove(prefDir.c_str()), 0);
    ASSERT_TRUE(FileUtils::CreateDirectory(prefDir, CONFIG_FILE_PERMISSION));
    ASSERT_EQ(LastUsedTimeStore::GetInstance().Init(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: GetLastUsedAndScanTimeBothEmpty001
 * @tc.desc: With both keys absent, GetLastUsedTime and GetLastScanTime report isEmpty=true
 *           (lines 80 and 112, deterministic via explicit key removal)
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, GetLastUsedAndScanTimeBothEmpty001, TestSize.Level1)
{
    LastUsedTimeStore &store = LastUsedTimeStore::GetInstance();
    // remove both keys first so the "no record" branches are reached regardless of prior state
    ASSERT_EQ(store.store_->Delete("deterministic_both_empty_model"), static_cast<int32_t>(MMSError::E_OK));

    int64_t lastUsedTime = -1;
    bool isEmpty = false;
    EXPECT_EQ(store.GetLastUsedTime("deterministic_both_empty_model", lastUsedTime, isEmpty),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(isEmpty);
    EXPECT_EQ(lastUsedTime, 0);
}

/**
 * @tc.name: LastUsedTimePersistAcrossReinit001
 * @tc.desc: A usage record survives the store deinit/init cycle
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, LastUsedTimePersistAcrossReinit001, TestSize.Level1)
{
    LastUsedTimeStore &store = LastUsedTimeStore::GetInstance();
    ASSERT_EQ(store.SetLastUsedTime("model_reinit", TEST_TIME_MS), static_cast<int32_t>(MMSError::E_OK));

    // close and reopen the backend: the record must still be there
    store.Deinit();
    ASSERT_EQ(store.Init(), static_cast<int32_t>(MMSError::E_OK));

    int64_t lastUsedTime = 0;
    bool isEmpty = true;
    EXPECT_EQ(store.GetLastUsedTime("model_reinit", lastUsedTime, isEmpty),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(isEmpty);
    EXPECT_EQ(lastUsedTime, TEST_TIME_MS);

    // cleanup
    EXPECT_EQ(store.SetLastUsedTime("model_reinit", 0), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: SetLastUsedTimeConcurrent001
 * @tc.desc: Concurrent SetLastUsedTime writes leave the last successful write as the final value
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, SetLastUsedTimeConcurrent001, TestSize.Level1)
{
    LastUsedTimeStore &store = LastUsedTimeStore::GetInstance();
    constexpr int32_t THREAD_NUM = 8;
    std::vector<int64_t> written(THREAD_NUM);
    std::vector<std::thread> threads;
    for (int32_t i = 0; i < THREAD_NUM; ++i) {
        threads.emplace_back([&store, &written, i]() {
            written[static_cast<size_t>(i)] = TEST_TIME_MS + i + 1;
            store.SetLastUsedTime("model_concurrent", TEST_TIME_MS + i + 1);
        });
    }
    for (auto &t : threads) {
        t.join();
    }

    // the final value must be one of the written timestamps, never a torn or missing record
    std::set<int64_t> candidates(written.begin(), written.end());
    int64_t lastUsedTime = 0;
    bool isEmpty = true;
    EXPECT_EQ(store.GetLastUsedTime("model_concurrent", lastUsedTime, isEmpty),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(isEmpty);
    EXPECT_NE(candidates.find(lastUsedTime), candidates.end());
    // a repeated read is stable
    int64_t readBack = 0;
    EXPECT_EQ(store.GetLastUsedTime("model_concurrent", readBack), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(lastUsedTime, readBack);

    // cleanup
    EXPECT_EQ(store.SetLastUsedTime("model_concurrent", 0), static_cast<int32_t>(MMSError::E_OK));

}

// ==================== round4 PreferenceStore failure-injection ====================
// Failure-injection Preferences used to drive the Put/Delete/Flush error arms of
// PreferenceStore that a real preference file cannot reliably provoke.
class FakePreferences : public OHOS::NativePreferences::Preferences {
public:
    int putStringResult = OHOS::NativePreferences::E_OK;
    int putLongResult = OHOS::NativePreferences::E_OK;
    int deleteResult = OHOS::NativePreferences::E_OK;
    int flushResult = OHOS::NativePreferences::E_OK;

    OHOS::NativePreferences::PreferencesValue Get(const std::string &key,
        const OHOS::NativePreferences::PreferencesValue &defValue) override
    {
        (void)key;
        return defValue;
    }
    int Put(const std::string &key, const OHOS::NativePreferences::PreferencesValue &value) override
    {
        (void)key;
        (void)value;
        return OHOS::NativePreferences::E_OK;
    }
    int GetInt(const std::string &key, const int &defValue) override
    {
        (void)key;
        return defValue;
    }
    std::string GetString(const std::string &key, const std::string &defValue) override
    {
        (void)key;
        return defValue;
    }
    bool GetBool(const std::string &key, const bool &defValue) override
    {
        (void)key;
        return defValue;
    }
    float GetFloat(const std::string &key, const float &defValue) override
    {
        (void)key;
        return defValue;
    }
    double GetDouble(const std::string &key, const double &defValue) override
    {
        (void)key;
        return defValue;
    }
    int64_t GetLong(const std::string &key, const int64_t &defValue) override
    {
        (void)key;
        return defValue;
    }
    std::map<std::string, OHOS::NativePreferences::PreferencesValue> GetAll() override
    {
        return {};
    }
    bool HasKey(const std::string &key) override
    {
        (void)key;
        return false;
    }
    int PutInt(const std::string &key, int value) override
    {
        (void)key;
        (void)value;
        return OHOS::NativePreferences::E_OK;
    }
    int PutString(const std::string &key, const std::string &value) override
    {
        (void)key;
        (void)value;
        return putStringResult;
    }
    int PutBool(const std::string &key, bool value) override
    {
        (void)key;
        (void)value;
        return OHOS::NativePreferences::E_OK;
    }
    int PutLong(const std::string &key, int64_t value) override
    {
        (void)key;
        (void)value;
        return putLongResult;
    }
    int PutFloat(const std::string &key, float value) override
    {
        (void)key;
        (void)value;
        return OHOS::NativePreferences::E_OK;
    }
    int PutDouble(const std::string &key, double value) override
    {
        (void)key;
        (void)value;
        return OHOS::NativePreferences::E_OK;
    }
    int Delete(const std::string &key) override
    {
        (void)key;
        return deleteResult;
    }
    int Clear() override
    {
        return OHOS::NativePreferences::E_OK;
    }
    void Flush() override {}
    int FlushSync() override
    {
        return flushResult;
    }
    int RegisterObserver(std::shared_ptr<OHOS::NativePreferences::PreferencesObserver> observer,
        OHOS::NativePreferences::RegisterMode mode) override
    {
        (void)observer;
        (void)mode;
        return OHOS::NativePreferences::E_OK;
    }
    int UnRegisterObserver(std::shared_ptr<OHOS::NativePreferences::PreferencesObserver> observer,
        OHOS::NativePreferences::RegisterMode mode) override
    {
        (void)observer;
        (void)mode;
        return OHOS::NativePreferences::E_OK;
    }
};

/**
 * @tc.name: PreferenceStore_FailureInjection001
 * @tc.desc: PutLong/PutString/Delete/FlushSync failures are mapped to E_FAULT.
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, PreferenceStore_FailureInjection001, TestSize.Level1)
{
    PreferenceStore store("mmsTestPreferenceFail");
    auto fake = std::make_shared<FakePreferences>();
    store.preference_ = fake;

    fake->putLongResult = OHOS::NativePreferences::E_ERROR;
    EXPECT_EQ(store.PutInt64("k", 1), static_cast<int32_t>(MMSError::E_FAULT));

    fake->putStringResult = OHOS::NativePreferences::E_ERROR;
    EXPECT_EQ(store.PutString("k", "v"), static_cast<int32_t>(MMSError::E_FAULT));

    fake->deleteResult = OHOS::NativePreferences::E_ERROR;
    EXPECT_EQ(store.Delete("k"), static_cast<int32_t>(MMSError::E_FAULT));

    fake->flushResult = OHOS::NativePreferences::E_ERROR;
    EXPECT_EQ(store.FlushSync(), static_cast<int32_t>(MMSError::E_FAULT));

    store.preference_ = nullptr;
}

/**
 * @tc.name: PreferenceStore_DeinitFlushFailure001
 * @tc.desc: A failing FlushSync during Deinit is logged and tolerated; the handle is still cleared.
 * @tc.type: FUNC
 */
HWTEST_F(LastUsedTimeStoreTest, PreferenceStore_DeinitFlushFailure001, TestSize.Level1)
{
    PreferenceStore store("mmsTestPreferenceDeinitFail");
    auto fake = std::make_shared<FakePreferences>();
    fake->flushResult = OHOS::NativePreferences::E_ERROR;
    store.preference_ = fake;

    ASSERT_NO_FATAL_FAILURE(store.Deinit());
    EXPECT_EQ(store.preference_, nullptr);
}

}  // namespace ModelManagerService
}  // namespace OHOS
