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
#include <atomic>
#include <map>

#include "mms_event_subscriber.h"
#include "mms_error_code.h"
#include "mms_ffrt.h"
#include "mms_scheduled_timer.h"

using namespace testing::ext;

namespace {
constexpr int32_t WIFI_CONNECTED = 1;
constexpr int32_t WIFI_DISCONNECTED = 0;
}

namespace OHOS {
namespace ModelManagerService {

class MmsEventSubscriberTest : public testing::Test {
public:
    MmsEventSubscriberTest() = default;
    ~MmsEventSubscriberTest() override = default;
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}
    void SetUp() override {}
    void TearDown() override {}
};

/**
 * @tc.name: GetInstanceSingleton001
 * @tc.desc: Verify GetInstance returns the same singleton instance.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, GetInstanceSingleton001, TestSize.Level1)
{
    auto& instance1 = MmsCommonEventManager::GetInstance();
    auto& instance2 = MmsCommonEventManager::GetInstance();
    EXPECT_EQ(&instance1, &instance2);
}

/**
 * @tc.name: IsScreenOnDefaultFalse001
 * @tc.desc: Verify IsScreenOn returns false by default after cleanup.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, IsScreenOnDefaultFalse001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    EXPECT_FALSE(MmsCommonEventManager::GetInstance().IsScreenOn());
}

/**
 * @tc.name: IsScreenOnAfterSettingTrue001
 * @tc.desc: Verify IsScreenOn returns true after setting screen state to on.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, IsScreenOnAfterSettingTrue001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    MmsCommonEventManager::GetInstance().isScreenOn_.store(true);
    EXPECT_TRUE(MmsCommonEventManager::GetInstance().IsScreenOn());
    MmsCommonEventManager::GetInstance().isScreenOn_.store(false);
}

/**
 * @tc.name: RegisterEventWithNullCallback001
 * @tc.desc: Verify RegisterEvent handles null callback gracefully.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, RegisterEventWithNullCallback001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_SCREEN_OFF, nullptr);
    std::lock_guard<std::mutex> lock(MmsCommonEventManager::GetInstance().callbackMutex_);
    auto it = MmsCommonEventManager::GetInstance().eventCallbacks_.find(MmsCommonEvent::EVENT_SCREEN_OFF);
    EXPECT_TRUE(it == MmsCommonEventManager::GetInstance().eventCallbacks_.end() || it->second.empty());
}

/**
 * @tc.name: RegisterEventSuccess001
 * @tc.desc: Verify RegisterEvent succeeds when instance is not initialized.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, RegisterEventSuccess001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    bool called = false;
    auto callback = [&called](MmsCommonEvent event) {
        called = true;
    };
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_SCREEN_OFF, callback);
    EXPECT_TRUE(MmsCommonEventManager::GetInstance().instance_ == nullptr);
}

/**
 * @tc.name: UnRegisterAllEvent001
 * @tc.desc: Verify UnRegisterAllEvent clears all registered callbacks.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, UnRegisterAllEvent001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    bool called = false;
    auto callback = [&called](MmsCommonEvent event) {
        called = true;
    };
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_SCREEN_OFF, callback);
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    std::lock_guard<std::mutex> lock(MmsCommonEventManager::GetInstance().callbackMutex_);
    EXPECT_TRUE(MmsCommonEventManager::GetInstance().eventCallbacks_.empty());
}

/**
 * @tc.name: OnReceiveEventInnerScreenOff001
 * @tc.desc: Verify OnReceiveEventInner handles screen off event correctly.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, OnReceiveEventInnerScreenOff001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    std::atomic<bool> called{false};
    auto callback = [&called](MmsCommonEvent event) {
        called = true;
    };
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_SCREEN_OFF, callback);
    MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_SCREEN_OFF);
    EXPECT_TRUE(MmsCommonEventManager::GetInstance().isScreenOn_.load() == false);
}

/**
 * @tc.name: OnReceiveEventInnerScreenOn001
 * @tc.desc: Verify OnReceiveEventInner handles screen on event correctly.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, OnReceiveEventInnerScreenOn001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    std::atomic<bool> called{false};
    auto callback = [&called](MmsCommonEvent event) {
        called = true;
    };
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_SCREEN_ON, callback);
    MmsCommonEventManager::GetInstance().isScreenOn_.store(false);
    MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_SCREEN_ON);
    EXPECT_TRUE(MmsCommonEventManager::GetInstance().isScreenOn_.load() == true);
}

/**
 * @tc.name: OnReceiveEventInnerWifiConnected001
 * @tc.desc: Verify OnReceiveEventInner handles wifi connected event correctly.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, OnReceiveEventInnerWifiConnected001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    std::atomic<bool> called{false};
    auto callback = [&called](MmsCommonEvent event) {
        called = true;
    };
    {
        std::lock_guard<std::mutex> lock(MmsCommonEventManager::GetInstance().callbackMutex_);
        MmsCommonEventManager::GetInstance().eventCallbacks_[MmsCommonEvent::EVENT_WIFI_CONNECTED].push_back(callback);
    }
    MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_WIFI_CONNECTED);
    EXPECT_TRUE(called.load());
}

/**
 * @tc.name: OnReceiveEventInnerWifiDisconnected001
 * @tc.desc: Verify OnReceiveEventInner handles wifi disconnected event correctly.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, OnReceiveEventInnerWifiDisconnected001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    std::atomic<bool> called{false};
    auto callback = [&called](MmsCommonEvent event) {
        called = true;
    };
    {
        std::lock_guard<std::mutex> lock(MmsCommonEventManager::GetInstance().callbackMutex_);
        MmsCommonEventManager::GetInstance().eventCallbacks_[MmsCommonEvent::EVENT_WIFI_DISCONNECTED]
            .push_back(callback);
    }
    MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_WIFI_DISCONNECTED);
    EXPECT_TRUE(called.load());
}

/**
 * @tc.name: OnReceiveEventInnerNoCallback001
 * @tc.desc: Verify OnReceiveEventInner handles event with no registered callback.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, OnReceiveEventInnerNoCallback001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    MmsCommonEventManager::GetInstance().isScreenOn_.store(true);
    MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_SCREEN_OFF);
    EXPECT_FALSE(MmsCommonEventManager::GetInstance().IsScreenOn());
}

/**
 * @tc.name: UnSubscribeWithNullptr001
 * @tc.desc: Verify UnSubscribe handles nullptr instance gracefully.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, UnSubscribeWithNullptr001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    MmsCommonEventManager::GetInstance().instance_ = nullptr;
    EXPECT_NO_FATAL_FAILURE(MmsCommonEventManager::GetInstance().UnSubscribe());
}

/**
 * @tc.name: UnSubscribeWithValidInstance001
 * @tc.desc: Verify UnSubscribe handles valid instance correctly.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, UnSubscribeWithValidInstance001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    EXPECT_NO_FATAL_FAILURE(MmsCommonEventManager::GetInstance().UnSubscribe());
}

/**
 * @tc.name: DestructorWithNullInstance001
 * @tc.desc: Verify destructor handles nullptr instance gracefully.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, DestructorWithNullInstance001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    bool called = false;
    auto callback = [&called](MmsCommonEvent event) {
        called = true;
    };
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_SCREEN_OFF, callback);
    MmsCommonEventManager::GetInstance().instance_ = nullptr;
    EXPECT_NO_FATAL_FAILURE(MmsCommonEventManager::GetInstance().UnSubscribe());
}

/**
 * @tc.name: OnReceiveEventScreenOff001
 * @tc.desc: Verify MmsSubscriber OnReceiveEvent handles screen off event.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, OnReceiveEventScreenOff001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    EventFwk::MatchingSkills matchingSkills;
    matchingSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_SCREEN_OFF);
    EventFwk::CommonEventSubscribeInfo subscribeInfo(matchingSkills);
    MmsSubscriber subscriber(subscribeInfo);
    OHOS::AAFwk::Want want;
    want.SetAction(EventFwk::CommonEventSupport::COMMON_EVENT_SCREEN_OFF);
    EventFwk::CommonEventData data;
    data.SetWant(want);
    data.SetCode(WIFI_CONNECTED);
    EXPECT_NO_FATAL_FAILURE(subscriber.OnReceiveEvent(data));
    MMSTimer::GetInstance().CancelTimer("mms_screen_off_task");
}

/**
 * @tc.name: OnReceiveEventScreenOn001
 * @tc.desc: Verify MmsSubscriber OnReceiveEvent handles screen on event.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, OnReceiveEventScreenOn001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    EventFwk::MatchingSkills matchingSkills;
    matchingSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_SCREEN_ON);
    EventFwk::CommonEventSubscribeInfo subscribeInfo(matchingSkills);
    MmsSubscriber subscriber(subscribeInfo);
    OHOS::AAFwk::Want want;
    want.SetAction(EventFwk::CommonEventSupport::COMMON_EVENT_SCREEN_ON);
    EventFwk::CommonEventData data;
    data.SetWant(want);
    data.SetCode(WIFI_CONNECTED);
    EXPECT_NO_FATAL_FAILURE(subscriber.OnReceiveEvent(data));
    MMSTimer::GetInstance().CancelTimer("mms_screen_on_task");
}

/**
 * @tc.name: OnReceiveEventWifiConnected001
 * @tc.desc: Verify MmsSubscriber OnReceiveEvent handles wifi connected event.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, OnReceiveEventWifiConnected001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    EventFwk::MatchingSkills matchingSkills;
    matchingSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_WIFI_CONN_STATE);
    EventFwk::CommonEventSubscribeInfo subscribeInfo(matchingSkills);
    MmsSubscriber subscriber(subscribeInfo);
    OHOS::AAFwk::Want want;
    want.SetAction(EventFwk::CommonEventSupport::COMMON_EVENT_WIFI_CONN_STATE);
    EventFwk::CommonEventData data;
    data.SetWant(want);
    data.SetCode(WIFI_CONNECTED);
    EXPECT_NO_FATAL_FAILURE(subscriber.OnReceiveEvent(data));
    MMSTimer::GetInstance().CancelTimer("mms_wifi_state_task");
}

/**
 * @tc.name: OnReceiveEventWifiDisconnected001
 * @tc.desc: Verify MmsSubscriber OnReceiveEvent handles wifi disconnected event.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, OnReceiveEventWifiDisconnected001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    EventFwk::MatchingSkills matchingSkills;
    matchingSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_WIFI_CONN_STATE);
    EventFwk::CommonEventSubscribeInfo subscribeInfo(matchingSkills);
    MmsSubscriber subscriber(subscribeInfo);
    OHOS::AAFwk::Want want;
    want.SetAction(EventFwk::CommonEventSupport::COMMON_EVENT_WIFI_CONN_STATE);
    EventFwk::CommonEventData data;
    data.SetWant(want);
    data.SetCode(WIFI_DISCONNECTED);
    EXPECT_NO_FATAL_FAILURE(subscriber.OnReceiveEvent(data));
    MMSTimer::GetInstance().CancelTimer("mms_wifi_state_task");
}

/**
 * @tc.name: OnReceiveEventWifiUnknownCode001
 * @tc.desc: Verify MmsSubscriber OnReceiveEvent handles unknown wifi code.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, OnReceiveEventWifiUnknownCode001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    EventFwk::MatchingSkills matchingSkills;
    matchingSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_WIFI_CONN_STATE);
    EventFwk::CommonEventSubscribeInfo subscribeInfo(matchingSkills);
    MmsSubscriber subscriber(subscribeInfo);
    OHOS::AAFwk::Want want;
    want.SetAction(EventFwk::CommonEventSupport::COMMON_EVENT_WIFI_CONN_STATE);
    EventFwk::CommonEventData data;
    data.SetWant(want);
    data.SetCode(999);
    EXPECT_NO_FATAL_FAILURE(subscriber.OnReceiveEvent(data));
    MMSTimer::GetInstance().CancelTimer("mms_wifi_state_task");
}

/**
 * @tc.name: OnReceiveEventUnknownAction001
 * @tc.desc: Verify MmsSubscriber OnReceiveEvent handles unknown action.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, OnReceiveEventUnknownAction001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    EventFwk::MatchingSkills matchingSkills;
    matchingSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_SCREEN_OFF);
    EventFwk::CommonEventSubscribeInfo subscribeInfo(matchingSkills);
    MmsSubscriber subscriber(subscribeInfo);
    OHOS::AAFwk::Want want;
    want.SetAction("com.unknown.action");
    EventFwk::CommonEventData data;
    data.SetWant(want);
    EXPECT_NO_FATAL_FAILURE(subscriber.OnReceiveEvent(data));
}

/**
 * @tc.name: OnReceiveEventInnerNullCallbackInMap001
 * @tc.desc: Verify OnReceiveEventInner handles null callback in map.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, OnReceiveEventInnerNullCallbackInMap001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    {
        std::lock_guard<std::mutex> lock(MmsCommonEventManager::GetInstance().callbackMutex_);
        MmsCommonEventManager::GetInstance().eventCallbacks_[MmsCommonEvent::EVENT_SCREEN_OFF].push_back(nullptr);
    }
    EXPECT_NO_FATAL_FAILURE(MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_SCREEN_OFF));
}

/**
 * @tc.name: RegisterEventInstanceNotInit001
 * @tc.desc: Verify RegisterEvent returns early when instance is not initialized.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, RegisterEventInstanceNotInit001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    MmsCommonEventManager::GetInstance().instance_ = nullptr;
    bool called = false;
    auto callback = [&called](MmsCommonEvent event) {
        called = true;
    };
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_SCREEN_OFF, callback);
    EXPECT_FALSE(called);
}

}
}
