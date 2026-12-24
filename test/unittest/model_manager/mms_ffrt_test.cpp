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

#include "mms_ffrt.h"

#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <mutex>
#include <condition_variable>

#include "gtest/gtest.h"
#include "mms_logger.h"
#include "mms_error_code.h"

using namespace testing::ext;

#define private public

namespace OHOS {
namespace ModelManagerService {

class MmsFfrtTest : public testing::Test {
public:
    MmsFfrtTest() = default;
    ~MmsFfrtTest() override = default;
    void SetUp() override
    {}

    void TearDown() override
    {}
};

HWTEST_F(MmsFfrtTest, MmsFfrtTest000, TestSize.Level1)
{
    MMS_LOGI("MmsFfrtTest000 begin");
    auto& timer1 = MMSTimer::GetInstance();
    EXPECT_TRUE(timer1.queue_ != nullptr);
    auto& timer2 = MMSTimer::GetInstance();
    EXPECT_TRUE(timer2.queue_ != nullptr);
    MMS_LOGI("MmsFfrtTest000 end");
}

HWTEST_F(MmsFfrtTest, MmsFfrtTest001, TestSize.Level1)
{
    MMS_LOGI("MmsFfrtTest001 begin");
    auto& timer = MMSTimer::GetInstance();
    std::atomic<bool> callbackExecuted{false};
    std::mutex mtx;
    std::condition_variable cv;

    int32_t ret = timer.StartTimer("test_timer_001", 100, [&callbackExecuted, &cv](const std::string& name) {
        MMS_LOGI("Timer callback executed, name: %{public}s", name.c_str());
        callbackExecuted = true;
        cv.notify_one();
    });
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::unique_lock<std::mutex> lock(mtx);
    cv.wait_for(lock, std::chrono::milliseconds(500), [&callbackExecuted]() {
        return callbackExecuted.load();
    });
    EXPECT_TRUE(callbackExecuted.load());
    MMS_LOGI("MmsFfrtTest001 end");
}

HWTEST_F(MmsFfrtTest, MmsFfrtTest002, TestSize.Level1)
{
    MMS_LOGI("MmsFfrtTest002 begin");
    auto& timer = MMSTimer::GetInstance();
    std::atomic<int> callbackCount{0};
    std::mutex mtx;
    std::condition_variable cv;

    int32_t ret = timer.StartTimer("test_timer_002", 50, [&callbackCount, &cv](const std::string& name) {
        callbackCount++;
        MMS_LOGI("Timer callback executed, count: %{public}d", callbackCount.load());
        cv.notify_one();
    });
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::unique_lock<std::mutex> lock(mtx);
    cv.wait_for(lock, std::chrono::milliseconds(500), [&callbackCount]() {
        return callbackCount.load() >= 1;
    });
    EXPECT_GE(callbackCount.load(), 1);
    MMS_LOGI("MmsFfrtTest002 end");
}

HWTEST_F(MmsFfrtTest, MmsFfrtTest003, TestSize.Level1)
{
    MMS_LOGI("MmsFfrtTest003 begin");
    auto& timer = MMSTimer::GetInstance();
    int32_t ret = timer.CancelAllTimer();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    MMS_LOGI("MmsFfrtTest003 end");
}

HWTEST_F(MmsFfrtTest, MmsFfrtTest004, TestSize.Level1)
{
    MMS_LOGI("MmsFfrtTest004 begin");
    auto& timer = MMSTimer::GetInstance();

    timer.StartTimer("test_timer_004", 100, [](const std::string& name) {
        MMS_LOGI("Timer callback: %{public}s", name.c_str());
    });

    int32_t ret = timer.CancelTimer("test_timer_004");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    MMS_LOGI("MmsFfrtTest004 end");
}

HWTEST_F(MmsFfrtTest, MmsFfrtTest005, TestSize.Level1)
{
    MMS_LOGI("MmsFfrtTest005 begin");
    auto& timer = MMSTimer::GetInstance();

    int32_t ret = timer.CancelTimer("");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    MMS_LOGI("MmsFfrtTest005 end");
}

HWTEST_F(MmsFfrtTest, MmsFfrtTest006, TestSize.Level1)
{
    MMS_LOGI("MmsFfrtTest006 begin");
    auto& timer = MMSTimer::GetInstance();

    int32_t ret = timer.StartTimer("", 100, [](const std::string& name) {});
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    ret = timer.StartTimer("test_timer_006", -1, [](const std::string& name) {});
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    ret = timer.StartTimer("test_timer_006", 400000, [](const std::string& name) {});
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    MMS_LOGI("MmsFfrtTest006 end");
}

HWTEST_F(MmsFfrtTest, MmsFfrtTest007, TestSize.Level1)
{
    MMS_LOGI("MmsFfrtTest007 begin");
    auto& timer = MMSTimer::GetInstance();

    int32_t ret = timer.StartTimer("test_timer_007", 100, nullptr);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    MMS_LOGI("MmsFfrtTest007 end");
}

HWTEST_F(MmsFfrtTest, MmsFfrtTest008, TestSize.Level1)
{
    MMS_LOGI("MmsFfrtTest008 begin");
    MMSTimer timer;
    timer.queue_ = nullptr;
    int32_t ret = timer.StartTimer("test_timer_008", 100, [](const std::string& name) {});
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));
    MMS_LOGI("MmsFfrtTest008 end");
}

HWTEST_F(MmsFfrtTest, MmsFfrtTest009, TestSize.Level1)
{
    MMS_LOGI("MmsFfrtTest009 begin");
    auto& timer = MMSTimer::GetInstance();
    int32_t ret = timer.CancelTimer("nonexistent_timer_009");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_TIMER_TASK_NOT_FOUND));
    MMS_LOGI("MmsFfrtTest009 end");
}

HWTEST_F(MmsFfrtTest, MmsFfrtTest010, TestSize.Level1)
{
    MMS_LOGI("MmsFfrtTest010 begin");
    MMSTimer timer;
    timer.StartTimer("test_timer_010", 100, [](const std::string& name) {});
    timer.queue_ = nullptr;
    int32_t ret = timer.CancelTimer("test_timer_010");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    MMS_LOGI("MmsFfrtTest010 end");
}

HWTEST_F(MmsFfrtTest, MmsFfrtTest011, TestSize.Level1)
{
    MMS_LOGI("MmsFfrtTest011 begin");
    MMSTimer timer;
    ffrt::task_handle nullHandle = nullptr;
    timer.timerMap_["test_timer_011"] = nullHandle;
    int32_t ret = timer.CancelTimer("test_timer_011");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    MMS_LOGI("MmsFfrtTest011 end");
}

HWTEST_F(MmsFfrtTest, MmsFfrtTest012, TestSize.Level1)
{
    MMS_LOGI("MmsFfrtTest012 begin");
    MMSTimer timer;
    timer.StartTimer("test_timer_012_a", 100, [](const std::string& name) {});
    timer.StartTimer("test_timer_012_b", 100, [](const std::string& name) {});
    int32_t ret = timer.CancelAllTimer();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    MMS_LOGI("MmsFfrtTest012 end");
}

HWTEST_F(MmsFfrtTest, MmsFfrtTest013, TestSize.Level1)
{
    MMS_LOGI("MmsFfrtTest013 begin");
    MMSTimer timer;
    timer.StartTimer("test_timer_013", 100, [](const std::string& name) {});
    timer.queue_ = nullptr;
    int32_t ret = timer.CancelAllTimer();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    MMS_LOGI("MmsFfrtTest013 end");
}

HWTEST_F(MmsFfrtTest, MmsFfrtTest014, TestSize.Level1)
{
    MMS_LOGI("MmsFfrtTest014 begin");
    MMSTimer timer;
    ffrt::task_handle nullHandle = nullptr;
    timer.timerMap_["test_timer_014_a"] = nullHandle;
    timer.timerMap_["test_timer_014_b"] = nullHandle;
    int32_t ret = timer.CancelAllTimer();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    MMS_LOGI("MmsFfrtTest014 end");
}

HWTEST_F(MmsFfrtTest, MmsFfrtTest015, TestSize.Level1)
{
    MMS_LOGI("MmsFfrtTest015 begin");
    auto& timer = MMSTimer::GetInstance();
    timer.DelayUnloadSA();
    int32_t ret = timer.CancelTimer("mms_unload_task");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    MMS_LOGI("MmsFfrtTest015 end");
}

/**
 * @tc.name: MmsFfrtTest016
 * @tc.desc: Cancel a timer whose task has already fired. Depending on ffrt, queue cancel may
 *           report a non-zero error (exercising the cancel-failure branch) or succeed. Verify
 *           the invariant: on success the entry is erased, on failure it is retained.
 * @tc.type: FUNC
 */
HWTEST_F(MmsFfrtTest, MmsFfrtTest016, TestSize.Level1)
{
    MMS_LOGI("MmsFfrtTest016 begin");
    MMSTimer timer;
    std::atomic<bool> fired{false};
    int32_t startRet = timer.StartTimer("test_timer_016", 1, [&fired](const std::string &) {
        fired = true;
    });
    EXPECT_EQ(startRet, static_cast<int32_t>(MMSError::E_OK));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    int32_t ret = timer.CancelTimer("test_timer_016");
    auto it = timer.timerMap_.find("test_timer_016");
    if (ret == static_cast<int32_t>(MMSError::E_OK)) {
        EXPECT_EQ(it, timer.timerMap_.end());
    } else {
        EXPECT_NE(it, timer.timerMap_.end());
    }
    timer.CancelAllTimer();
    MMS_LOGI("MmsFfrtTest016 end");
}
}
}
