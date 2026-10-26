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
#include <memory>
#include <string>

#include "mms_scheduled_timer.h"
#include "mms_timer_info.h"
#include "mms_logger.h"
#include "mms_error_code.h"

using namespace testing::ext;

namespace {
constexpr uint64_t MIN_TIMEOUT = 1;
constexpr uint64_t MAX_TIMEOUT = 24 * 60 * 60 * 1000;
}

namespace OHOS {
namespace ModelManagerService {

class MmsScheduledTimerTest : public testing::Test {
public:
    MmsScheduledTimerTest() = default;
    ~MmsScheduledTimerTest() override = default;
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}
    void SetUp() override {}
    void TearDown() override {}
};

HWTEST_F(MmsScheduledTimerTest, StartTimer_InvalidName_ReturnInvalidParam, TestSize.Level1)
{
    auto& timer = MmsScheduledTimer::GetInstance();
    int32_t ret = timer.StartTimer("", 1000, []() {});
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

HWTEST_F(MmsScheduledTimerTest, StartTimer_TimeoutTooSmall_ReturnInvalidParam, TestSize.Level1)
{
    auto& timer = MmsScheduledTimer::GetInstance();
    int32_t ret = timer.StartTimer("test_timer", MIN_TIMEOUT - 1, []() {});
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

HWTEST_F(MmsScheduledTimerTest, TimerTest003, TestSize.Level1)
{
    auto& timer = MmsScheduledTimer::GetInstance();
    int32_t ret = timer.StartTimer("test_timer_edge", 0, []() {});
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    ret = timer.StartTimer("test_timer_edge2", 1, []() {});
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    timer.CancelTimer("test_timer_edge2");
}

HWTEST_F(MmsScheduledTimerTest, TimerTest004, TestSize.Level1)
{
    auto& timer = MmsScheduledTimer::GetInstance();
    int32_t ret = timer.StartTimer("test_timer_edge3", 24 * 60 * 60 * 1000, []() {});
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    timer.CancelTimer("test_timer_edge3");

    ret = timer.StartTimer("test_timer_edge4", 24 * 60 * 60 * 1000 + 1, []() {});
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

HWTEST_F(MmsScheduledTimerTest, TimerTest005, TestSize.Level1)
{
    auto& timer = MmsScheduledTimer::GetInstance();
    int32_t ret = timer.StartTimer("test_cancel_all_1", 60000, []() {});
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ret = timer.StartTimer("test_cancel_all_2", 60000, []() {});
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    timer.CancelAllTimer();
    ret = timer.CancelTimer("test_cancel_all_1");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_TIMER_TASK_NOT_FOUND));
    ret = timer.CancelTimer("test_cancel_all_2");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_TIMER_TASK_NOT_FOUND));
}

HWTEST_F(MmsScheduledTimerTest, TimerTest006, TestSize.Level1)
{
    auto& timer = MmsScheduledTimer::GetInstance();
    int32_t ret = timer.CancelTimer("nonexistent_timer");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_TIMER_TASK_NOT_FOUND));
}

HWTEST_F(MmsScheduledTimerTest, TimerTest007, TestSize.Level1)
{
    auto& timer = MmsScheduledTimer::GetInstance();
    int32_t ret = timer.StartTimer("test_timer_reset", 5000, []() {});
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ret = timer.StartTimer("test_timer_reset", 5000, []() {});
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    timer.CancelTimer("test_timer_reset");
}

HWTEST_F(MmsScheduledTimerTest, StartTimer_TimeoutTooLarge_ReturnInvalidParam, TestSize.Level1)
{
    auto& timer = MmsScheduledTimer::GetInstance();
    int32_t ret = timer.StartTimer("test_timer", MAX_TIMEOUT + 1, []() {});
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

HWTEST_F(MmsScheduledTimerTest, StartTimer_ValidParams_ReturnOk, TestSize.Level1)
{
    auto& timer = MmsScheduledTimer::GetInstance();
    int32_t ret = timer.StartTimer("test_timer_valid", 1000, []() {});
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    timer.CancelTimer("test_timer_valid");
}

HWTEST_F(MmsScheduledTimerTest, CancelTimer_NotExist_ReturnTimerTaskNotFound, TestSize.Level1)
{
    auto& timer = MmsScheduledTimer::GetInstance();
    int32_t ret = timer.CancelTimer("non_exist_timer");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_TIMER_TASK_NOT_FOUND));
}

HWTEST_F(MmsScheduledTimerTest, CancelTimer_Exist_ReturnOk, TestSize.Level1)
{
    auto& timer = MmsScheduledTimer::GetInstance();
    timer.StartTimer("test_cancel_timer", 1000, []() {});
    EXPECT_EQ(timer.timerMap_.size(), 1);
    int32_t ret = timer.CancelTimer("test_cancel_timer");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(timer.timerMap_.size(), 0);
}

HWTEST_F(MmsScheduledTimerTest, CancelAllTimer_Empty_ReturnOk, TestSize.Level1)
{
    auto& timer = MmsScheduledTimer::GetInstance();
    EXPECT_NO_FATAL_FAILURE(timer.CancelAllTimer());
    EXPECT_EQ(timer.timerMap_.size(), 0);
}

HWTEST_F(MmsScheduledTimerTest, CancelAllTimer_WithTimers_ReturnOk, TestSize.Level1)
{
    auto& timer = MmsScheduledTimer::GetInstance();
    timer.StartTimer("test_cancel_all_1", 1000, []() {});
    timer.StartTimer("test_cancel_all_2", 1000, []() {});
    EXPECT_EQ(timer.timerMap_.size(), 2);
    EXPECT_NO_FATAL_FAILURE(timer.CancelAllTimer());
    EXPECT_EQ(timer.timerMap_.size(), 0);
}

HWTEST_F(MmsScheduledTimerTest, StartTimer_DuplicateName_ResetTimer, TestSize.Level1)
{
    auto& timer = MmsScheduledTimer::GetInstance();
    timer.StartTimer("test_duplicate", 1000, []() {});
    EXPECT_EQ(timer.timerMap_.size(), 1);
    int32_t ret = timer.StartTimer("test_duplicate", 2000, []() {});
    EXPECT_EQ(timer.timerMap_.size(), 1);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    timer.CancelTimer("test_duplicate");
}

HWTEST_F(MmsScheduledTimerTest, MmsTimerInfo_OnTrigger_WithCallback_001, TestSize.Level1)
{
    auto timerInfo = std::make_shared<MmsTimerInfo>();
    bool called = false;
    timerInfo->SetCallbackInfo([&called]() { called = true; });
    EXPECT_NO_FATAL_FAILURE(timerInfo->OnTrigger());
    EXPECT_TRUE(called);
}

HWTEST_F(MmsScheduledTimerTest, MmsTimerInfo_OnTrigger_NullCallback_001, TestSize.Level1)
{
    auto timerInfo = std::make_shared<MmsTimerInfo>();
    timerInfo->SetCallbackInfo(nullptr);
    EXPECT_NO_FATAL_FAILURE(timerInfo->OnTrigger());
}

} // namespace ModelManagerService
} // namespace OHOS
