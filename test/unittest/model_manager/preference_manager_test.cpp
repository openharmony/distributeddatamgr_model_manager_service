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

#include "preference_manager.h"
#include "mms_error_code.h"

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

}  // namespace ModelManagerService
}  // namespace OHOS
