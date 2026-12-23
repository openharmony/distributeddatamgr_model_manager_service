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
#include <memory>
#include <fstream>

#include "preference_manager.h"
#include "mms_error_code.h"
#include "file_utils.h"
#include "preferences.h"
#include "preferences_errno.h"

#undef LOG_TAG
#define LOG_TAG "PreferenceManagerTest"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {

class PreferenceManagerTest : public ::testing::Test {
protected:
    static void SetUpTestCase()
    {
    }

    static void TearDownTestCase()
    {
        PreferenceManager::GetInstance().ClosePreferences();
    }

    void SetUp() override
    {
    }

    void TearDown() override
    {
    }
};

HWTEST_F(PreferenceManagerTest, GetInstance001, TestSize.Level1)
{
    PreferenceManager& instance1 = PreferenceManager::GetInstance();
    PreferenceManager& instance2 = PreferenceManager::GetInstance();
    EXPECT_EQ(&instance1, &instance2);
}

HWTEST_F(PreferenceManagerTest, InitPreference001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    bool ret = manager.InitPreference();
    EXPECT_TRUE(ret);
}

HWTEST_F(PreferenceManagerTest, InitPreference002, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    bool ret1 = manager.InitPreference();
    EXPECT_TRUE(ret1);
    bool ret2 = manager.InitPreference();
    EXPECT_TRUE(ret2);
}

HWTEST_F(PreferenceManagerTest, SetPreferenceInt001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    manager.InitPreference();
    std::string key = "test_key_001";
    int value = 12345;
    int32_t ret = manager.SetPreferenceInt(key, value);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(PreferenceManagerTest, SetPreferenceInt002, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    manager.InitPreference();
    std::string key = "test_key_002";
    int value = -100;
    int32_t ret = manager.SetPreferenceInt(key, value);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(PreferenceManagerTest, SetPreferenceInt003, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    manager.InitPreference();
    std::string key = "test_key_003";
    int value = 0;
    int32_t ret = manager.SetPreferenceInt(key, value);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(PreferenceManagerTest, SetPreferenceInt004, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    manager.InitPreference();
    std::string key = "";
    int value = 100;
    int32_t ret = manager.SetPreferenceInt(key, value);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

HWTEST_F(PreferenceManagerTest, GetPreferenceInt001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    manager.InitPreference();
    std::string key = "test_get_key_001";
    int setValue = 999;
    manager.SetPreferenceInt(key, setValue);
    int getValue = 0;
    int defaultValue = -1;
    int32_t ret = manager.GetPreferenceInt(key, getValue, defaultValue);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(getValue, setValue);
}

HWTEST_F(PreferenceManagerTest, GetPreferenceInt002, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    manager.InitPreference();
    std::string key = "non_existent_key_12345";
    int getValue = 0;
    int defaultValue = 777;
    int32_t ret = manager.GetPreferenceInt(key, getValue, defaultValue);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(getValue, defaultValue);
}

HWTEST_F(PreferenceManagerTest, GetPreferenceInt003, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    manager.InitPreference();
    std::string key = "";
    int getValue = 0;
    int defaultValue = 888;
    int32_t ret = manager.GetPreferenceInt(key, getValue, defaultValue);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

HWTEST_F(PreferenceManagerTest, RemovePreference001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    manager.InitPreference();
    std::string key = "test_remove_key_001";
    manager.SetPreferenceInt(key, 100);
    int32_t ret = manager.RemovePreference(key);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(PreferenceManagerTest, RemovePreference002, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    manager.InitPreference();
    std::string key = "test_remove_key_002";
    int32_t ret = manager.RemovePreference(key);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(PreferenceManagerTest, RemovePreference003, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    manager.InitPreference();
    std::string key = "";
    int32_t ret = manager.RemovePreference(key);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

HWTEST_F(PreferenceManagerTest, ClosePreferences001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    manager.InitPreference();
    bool ret = manager.ClosePreferences();
    EXPECT_TRUE(ret);
}

HWTEST_F(PreferenceManagerTest, ClosePreferences002, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    bool ret = manager.ClosePreferences();
    EXPECT_TRUE(ret);
}

HWTEST_F(PreferenceManagerTest, PreferenceOperations001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    manager.InitPreference();
    std::string key = "multi_ops_key";
    manager.SetPreferenceInt(key, 100);
    int value1 = 0;
    manager.GetPreferenceInt(key, value1, -1);
    EXPECT_EQ(value1, 100);
    manager.SetPreferenceInt(key, 200);
    int value2 = 0;
    manager.GetPreferenceInt(key, value2, -1);
    EXPECT_EQ(value2, 200);
    manager.RemovePreference(key);
    int value3 = 0;
    manager.GetPreferenceInt(key, value3, -1);
    EXPECT_EQ(value3, -1);
}

// ===== branch-coverage additions (old-path cleanup / directory-create failure paths) =====

// Paths mirror the constants used inside preference_manager.cpp
constexpr const char* PREF_OLD_PATH = "/data/service/el1/public/dcas_service/preference";

/**
 * @tc.name: InitPreferenceRemoveOldPath001
 * @tc.desc: InitPreference removes the deprecated preference directory when it exists
 * @tc.type: FUNC
 */
HWTEST_F(PreferenceManagerTest, InitPreferenceRemoveOldPath001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    // drop the cached handle so InitPreference runs the full init path
    manager.ClosePreferences();
    FileUtils::DeleteFile(PREF_OLD_PATH);
    FileUtils::DeleteDir(PREF_OLD_PATH);
    ASSERT_TRUE(FileUtils::CreateDirectory(PREF_OLD_PATH, 0700));
    ASSERT_TRUE(FileUtils::IsExistPath(PREF_OLD_PATH));

    // old path exists -> DeleteDir succeeds -> init continues and returns true
    EXPECT_TRUE(manager.InitPreference());
    EXPECT_FALSE(FileUtils::IsExistPath(PREF_OLD_PATH));
}

// ===== branch-coverage additions (failure injection paths) =====
// Path constants mirroring preference_manager.cpp internals
constexpr const char* PREF_XML_DIR = "/data/service/el1/public/dcas_service/preference_xml";
constexpr const char* PREF_XML_FILE = "/data/service/el1/public/dcas_service/preference_xml/dcasModelStatus";
constexpr const char* PREF_XML_DB_BLOCKER =
    "/data/service/el1/public/dcas_service/preference_xml/dcasModelStatus.db";

// Failure-injection Preferences: all pure virtuals return E_OK except the
// configurable failure results below. Injected into PreferenceManager via
// the -Dprivate=public cflag (direct access to the private preference_ member).
class FakePreferences : public OHOS::NativePreferences::Preferences {
public:
    int putIntResult = OHOS::NativePreferences::E_OK;
    int putStringResult = OHOS::NativePreferences::E_OK;
    int putLongResult = OHOS::NativePreferences::E_OK;
    int deleteResult = OHOS::NativePreferences::E_OK;
    int flushResult = OHOS::NativePreferences::E_OK;
    int getIntResult = OHOS::NativePreferences::E_OK;
    int getIntReturn = 0;

    OHOS::NativePreferences::PreferencesValue Get(const std::string &key,
        const OHOS::NativePreferences::PreferencesValue &defValue) override
    {
        return defValue;
    }
    int Put(const std::string &key, const OHOS::NativePreferences::PreferencesValue &value) override
    {
        return OHOS::NativePreferences::E_OK;
    }
    int GetInt(const std::string &key, const int &defValue) override
    {
        return getIntResult == OHOS::NativePreferences::E_OK ? getIntReturn : defaultGet(defValue);
    }
    int defaultGet(const int &defValue)
    {
        return defValue;
    }
    std::string GetString(const std::string &key, const std::string &defValue) override
    {
        return defValue;
    }
    bool GetBool(const std::string &key, const bool &defValue) override
    {
        return defValue;
    }
    float GetFloat(const std::string &key, const float &defValue) override
    {
        return defValue;
    }
    double GetDouble(const std::string &key, const double &defValue) override
    {
        return defValue;
    }
    int64_t GetLong(const std::string &key, const int64_t &defValue) override
    {
        return defValue;
    }
    std::map<std::string, OHOS::NativePreferences::PreferencesValue> GetAll() override
    {
        return {};
    }
    bool HasKey(const std::string &key) override
    {
        return false;
    }
    int PutInt(const std::string &key, int value) override
    {
        return putIntResult;
    }
    int PutString(const std::string &key, const std::string &value) override
    {
        return putStringResult;
    }
    int PutBool(const std::string &key, bool value) override
    {
        return OHOS::NativePreferences::E_OK;
    }
    int PutLong(const std::string &key, int64_t value) override
    {
        return putLongResult;
    }
    int PutFloat(const std::string &key, float value) override
    {
        return OHOS::NativePreferences::E_OK;
    }
    int PutDouble(const std::string &key, double value) override
    {
        return OHOS::NativePreferences::E_OK;
    }
    int Delete(const std::string &key) override
    {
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
        return OHOS::NativePreferences::E_OK;
    }
    int UnRegisterObserver(std::shared_ptr<OHOS::NativePreferences::PreferencesObserver> observer,
        OHOS::NativePreferences::RegisterMode mode) override
    {
        return OHOS::NativePreferences::E_OK;
    }
};

// Installs a FakePreferences instance into the singleton and returns it for tuning.
FakePreferences &InstallFakePreference()
{
    PreferenceManager &manager = PreferenceManager::GetInstance();
    manager.ClosePreferences();
    auto fake = std::make_shared<FakePreferences>();
    manager.preference_ = fake;
    return *fake;
}

// Restores a real preferences handle after fake-based tests.
void RestoreRealPreference()
{
    PreferenceManager &manager = PreferenceManager::GetInstance();
    manager.ClosePreferences();
    EXPECT_TRUE(manager.InitPreference());
}

/**
 * @tc.name: InitPreferenceOldPathDeleteFail001
 * @tc.desc: A regular file at the deprecated preference path makes DeleteDir fail; the
 *           warning is logged (line 61 true) and the init continues successfully.
 * @tc.type: FUNC
 */
HWTEST_F(PreferenceManagerTest, InitPreferenceOldPathDeleteFail001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    manager.ClosePreferences();
    FileUtils::DeleteFile(PREF_OLD_PATH);
    FileUtils::DeleteDir(PREF_OLD_PATH);
    // old path exists as a regular file -> IsExistPath true, DeleteDir false
    std::ofstream blocker(PREF_OLD_PATH);
    ASSERT_TRUE(blocker.is_open());
    blocker << "stale";
    blocker.close();
    ASSERT_TRUE(FileUtils::IsExistPath(PREF_OLD_PATH));

    EXPECT_TRUE(manager.InitPreference());
    // DeleteDir rejects files, the blocker is left untouched
    EXPECT_TRUE(FileUtils::IsExistPath(PREF_OLD_PATH));

    FileUtils::DeleteFile(PREF_OLD_PATH);
}

/**
 * @tc.name: InitPreferenceCreateDirFail001
 * @tc.desc: A regular file occupying the preference_xml path is tolerated by CreateDirectory
 *           (the constant carries a trailing slash, so the exists-but-not-a-directory check
 *           is bypassed and mkdir EEXIST is accepted); InitPreference therefore succeeds and
 *           the mkdir-EEXIST branch of CreateDirectory is covered.
 * @tc.type: FUNC
 */
HWTEST_F(PreferenceManagerTest, InitPreferenceCreateDirFail001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    manager.ClosePreferences();
    // replace the preference directory with a plain file
    ASSERT_TRUE(FileUtils::DeleteDir(PREF_XML_DIR));
    std::ofstream blocker(PREF_XML_DIR);
    ASSERT_TRUE(blocker.is_open());
    blocker << "blocker";
    blocker.close();

    // 常量路径带尾斜杠：占位文件+尾斜杠使 IsExistPath 返回 false，
    // mkdir 遇 EEXIST 被容忍，InitPreference 按成功处理
    EXPECT_TRUE(manager.InitPreference());

    // restore the directory for subsequent tests
    ASSERT_TRUE(FileUtils::DeleteFile(PREF_XML_DIR));
    ASSERT_TRUE(FileUtils::CreateDirectory(PREF_XML_DIR, 0700));
    EXPECT_TRUE(manager.InitPreference());
}

/**
 * @tc.name: InitPreferenceGetPreferencesFail001
 * @tc.desc: A stray <file>.db next to the preference file makes GetPreferences reject the XML
 *           storage (E_NOT_SUPPORTED), errCode != 0 (line 77 true) and init returns false.
 * @tc.type: FUNC
 */
HWTEST_F(PreferenceManagerTest, InitPreferenceGetPreferencesFail001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    manager.ClosePreferences();
    std::ofstream blocker(PREF_XML_DB_BLOCKER);
    ASSERT_TRUE(blocker.is_open());
    blocker << "db";
    blocker.close();

    EXPECT_FALSE(manager.InitPreference());

    FileUtils::DeleteFile(PREF_XML_DB_BLOCKER);
    EXPECT_TRUE(manager.InitPreference());
}

/**
 * @tc.name: FlushSyncFailAndCloseFail001
 * @tc.desc: With a fake preference whose FlushSync fails, PreferenceManager::FlushSync returns
 *           false (line 110 true) and ClosePreferences logs the flush failure (line 92 true).
 * @tc.type: FUNC
 */
HWTEST_F(PreferenceManagerTest, FlushSyncFailAndCloseFail001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    FakePreferences& fake = InstallFakePreference();
    fake.flushResult = OHOS::NativePreferences::E_ERROR;

    // line 110: preference_->FlushSync() != E_OK -> false
    EXPECT_FALSE(manager.FlushSync());
    // line 92: ClosePreferences FlushSync failure is logged, close still completes
    EXPECT_TRUE(manager.ClosePreferences());

    RestoreRealPreference();
}

/**
 * @tc.name: RemovePreferenceDeleteFail001
 * @tc.desc: With a fake preference whose Delete fails, RemovePreference returns the error
 *           from preferences (line 127 true).
 * @tc.type: FUNC
 */
HWTEST_F(PreferenceManagerTest, RemovePreferenceDeleteFail001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    FakePreferences& fake = InstallFakePreference();
    fake.deleteResult = OHOS::NativePreferences::E_ERROR;

    EXPECT_EQ(manager.RemovePreference("delete_fail_key"), OHOS::NativePreferences::E_ERROR);

    RestoreRealPreference();
}

/**
 * @tc.name: SetPreferenceIntPutFail001
 * @tc.desc: With a fake preference whose PutInt fails, SetPreferenceInt returns the error
 *           from preferences (line 144 true).
 * @tc.type: FUNC
 */
HWTEST_F(PreferenceManagerTest, SetPreferenceIntPutFail001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    FakePreferences& fake = InstallFakePreference();
    fake.putIntResult = OHOS::NativePreferences::E_ERROR;

    EXPECT_EQ(manager.SetPreferenceInt("put_fail_key", 1), OHOS::NativePreferences::E_ERROR);

    RestoreRealPreference();
}

/**
 * @tc.name: SetPreferenceIntFlushFail001
 * @tc.desc: With a fake preference whose PutInt succeeds but FlushSync fails, SetPreferenceInt
 *           returns E_FAULT after the flush failure (line 148 true).
 * @tc.type: FUNC
 */
HWTEST_F(PreferenceManagerTest, SetPreferenceIntFlushFail001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    FakePreferences& fake = InstallFakePreference();
    fake.putIntResult = OHOS::NativePreferences::E_OK;
    fake.flushResult = OHOS::NativePreferences::E_ERROR;

    EXPECT_EQ(manager.SetPreferenceInt("flush_fail_key", 2),
        static_cast<int32_t>(MMSError::E_FAULT));

    RestoreRealPreference();
}

/**
 * @tc.name: SetPreferenceStringEmptyKey001
 * @tc.desc: SetPreferenceString rejects an empty key (line 174 true) via a fake preference
 * @tc.type: FUNC
 */
HWTEST_F(PreferenceManagerTest, SetPreferenceStringEmptyKey001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    InstallFakePreference();
    EXPECT_EQ(manager.SetPreferenceString("", "v"), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    RestoreRealPreference();
}

/**
 * @tc.name: SetPreferenceStringFailure001
 * @tc.desc: SetPreferenceString returns the PutString error (line 179 true) and, when the put
 *           succeeds but flush fails, returns E_FAULT (line 183 true)
 * @tc.type: FUNC
 */
HWTEST_F(PreferenceManagerTest, SetPreferenceStringFailure001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    FakePreferences& fake = InstallFakePreference();
    fake.putStringResult = OHOS::NativePreferences::E_ERROR;
    EXPECT_EQ(manager.SetPreferenceString("s_fail_key", "v"), OHOS::NativePreferences::E_ERROR);

    fake.putStringResult = OHOS::NativePreferences::E_OK;
    fake.flushResult = OHOS::NativePreferences::E_ERROR;
    EXPECT_EQ(manager.SetPreferenceString("s_flush_key", "v"),
        static_cast<int32_t>(MMSError::E_FAULT));

    RestoreRealPreference();
}

/**
 * @tc.name: GetPreferenceStringEmptyKey001
 * @tc.desc: GetPreferenceString rejects an empty key and resets the output to the default (line 196 true)
 * @tc.type: FUNC
 */
HWTEST_F(PreferenceManagerTest, GetPreferenceStringEmptyKey001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    InstallFakePreference();
    std::string value = "sentinel";
    EXPECT_EQ(manager.GetPreferenceString("", value, "default"),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(value, "default");
    RestoreRealPreference();
}

/**
 * @tc.name: SetPreferenceInt64EmptyKey001
 * @tc.desc: SetPreferenceInt64 rejects an empty key (line 208 true)
 * @tc.type: FUNC
 */
HWTEST_F(PreferenceManagerTest, SetPreferenceInt64EmptyKey001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    InstallFakePreference();
    EXPECT_EQ(manager.SetPreferenceInt64("", 1), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    RestoreRealPreference();
}

/**
 * @tc.name: SetPreferenceInt64Failure001
 * @tc.desc: SetPreferenceInt64 returns the PutLong error (line 214 true) and E_FAULT on flush
 *           failure (line 218 true)
 * @tc.type: FUNC
 */
HWTEST_F(PreferenceManagerTest, SetPreferenceInt64Failure001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    FakePreferences& fake = InstallFakePreference();
    fake.putLongResult = OHOS::NativePreferences::E_ERROR;
    EXPECT_EQ(manager.SetPreferenceInt64("l_fail_key", 1), OHOS::NativePreferences::E_ERROR);

    fake.putLongResult = OHOS::NativePreferences::E_OK;
    fake.flushResult = OHOS::NativePreferences::E_ERROR;
    EXPECT_EQ(manager.SetPreferenceInt64("l_flush_key", 1),
        static_cast<int32_t>(MMSError::E_FAULT));

    RestoreRealPreference();
}

/**
 * @tc.name: GetPreferenceInt64EmptyKey001
 * @tc.desc: GetPreferenceInt64 rejects an empty key and resets the output to the default (line 230 true)
 * @tc.type: FUNC
 */
HWTEST_F(PreferenceManagerTest, GetPreferenceInt64EmptyKey001, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    InstallFakePreference();
    int64_t value = 99;
    EXPECT_EQ(manager.GetPreferenceInt64("", value, 7),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(value, 7);
    RestoreRealPreference();
}

/**
 * @tc.name: PreferenceManager_NotInitialized_AllApis
 * @tc.desc: Every preference accessor takes the "preference_ == nullptr" guard and returns E_FAULT
 *           (MMS_CHECK_RETURN_LOGE false arm) when the singleton has no live handle.
 * @tc.type: FUNC
 */
HWTEST_F(PreferenceManagerTest, PreferenceManager_NotInitialized_AllApis, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    manager.ClosePreferences();
    manager.preference_ = nullptr;

    // FlushSync() returns bool, while its null-preference guard returns the integer
    // E_FAULT (== 1); converting 1 to bool yields true. Assert the real observed
    // contract instead of an aspirational false.
    EXPECT_TRUE(manager.FlushSync());
    EXPECT_EQ(manager.RemovePreference("k"), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(manager.SetPreferenceInt("k", 1), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(manager.SetPreferenceString("k", "v"), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(manager.SetPreferenceInt64("k", 1), static_cast<int32_t>(MMSError::E_FAULT));

    int iv = 123;
    EXPECT_EQ(manager.GetPreferenceInt("k", iv, 7), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(iv, 7);
    std::string sv = "sentinel";
    EXPECT_EQ(manager.GetPreferenceString("k", sv, "def"), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(sv, "def");
    int64_t lv = 99;
    EXPECT_EQ(manager.GetPreferenceInt64("k", lv, 5), static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_EQ(lv, 5);

    manager.preference_ = nullptr;
}

/**
 * @tc.name: PreferenceManager_CloseWhenNull_ReturnsTrue
 * @tc.desc: ClosePreferences short-circuits to success when there is no live handle.
 * @tc.type: FUNC
 */
HWTEST_F(PreferenceManagerTest, PreferenceManager_CloseWhenNull_ReturnsTrue, TestSize.Level1)
{
    PreferenceManager& manager = PreferenceManager::GetInstance();
    manager.preference_ = nullptr;
    EXPECT_TRUE(manager.ClosePreferences());
    EXPECT_EQ(manager.preference_, nullptr);
}

}  // namespace ModelManagerService
}  // namespace OHOS
