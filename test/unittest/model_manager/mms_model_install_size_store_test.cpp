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

#include "mms_error_code.h"
#include "model_install_size_store.h"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {

class ModelInstallSizeStoreTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        ASSERT_EQ(ModelInstallSizeStore::GetInstance().Init(), static_cast<int32_t>(MMSError::E_OK));
    }
    void TearDown() override
    {
        ModelInstallSizeStore::GetInstance().Deinit();
    }
};

HWTEST_F(ModelInstallSizeStoreTest, MissingRecord001, TestSize.Level1)
{
    uint64_t size = 123;
    bool hasRecord = true;
    EXPECT_EQ(ModelInstallSizeStore::GetInstance().GetInstallSize("mms_store_missing", size, hasRecord),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(hasRecord);
    EXPECT_EQ(size, 0U);
}

HWTEST_F(ModelInstallSizeStoreTest, SetGetCache001, TestSize.Level1)
{
    ASSERT_EQ(ModelInstallSizeStore::GetInstance().SetInstallSize("mms_store_model_a", 4096),
        static_cast<int32_t>(MMSError::E_OK));

    uint64_t size = 0;
    bool hasRecord = false;
    EXPECT_EQ(ModelInstallSizeStore::GetInstance().GetInstallSize("mms_store_model_a", size, hasRecord),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(hasRecord);
    EXPECT_EQ(size, 4096U);
}

HWTEST_F(ModelInstallSizeStoreTest, RemoveInvalidatesCache001, TestSize.Level1)
{
    ASSERT_EQ(ModelInstallSizeStore::GetInstance().SetInstallSize("mms_store_model_b", 8192),
        static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(ModelInstallSizeStore::GetInstance().RemoveInstallSize("mms_store_model_b"),
        static_cast<int32_t>(MMSError::E_OK));

    uint64_t size = 0;
    bool hasRecord = true;
    EXPECT_EQ(ModelInstallSizeStore::GetInstance().GetInstallSize("mms_store_model_b", size, hasRecord),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(hasRecord);
    EXPECT_EQ(size, 0U);
}

HWTEST_F(ModelInstallSizeStoreTest, EmptyModelName001, TestSize.Level1)
{
    uint64_t size = 0;
    bool hasRecord = false;
    EXPECT_EQ(ModelInstallSizeStore::GetInstance().GetInstallSize("", size, hasRecord),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(ModelInstallSizeStore::GetInstance().SetInstallSize("", 1),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(ModelInstallSizeStore::GetInstance().RemoveInstallSize(""),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}
}  // namespace ModelManagerService
}  // namespace OHOS
