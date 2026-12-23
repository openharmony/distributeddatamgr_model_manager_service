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
#include <set>

#include "mms_event_subscriber.h"
#include "network_manager.h"
#include "mms_error_code.h"
#include "mms_ffrt.h"

using namespace testing::ext;

namespace {
constexpr int32_t WIFI_CONNECTED = 1;
constexpr int32_t WIFI_DISCONNECTED = 0;
constexpr int32_t USER_ID = 100;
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
 * @tc.name: RegisterEventWithNullCallback001
 * @tc.desc: Verify RegisterEvent handles null callback gracefully.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, RegisterEventWithNullCallback001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_NETWORK_CONNECTED, nullptr);
    std::lock_guard<std::mutex> lock(MmsCommonEventManager::GetInstance().callbackMutex_);
    auto it = MmsCommonEventManager::GetInstance().eventCallbacks_.find(MmsCommonEvent::EVENT_NETWORK_CONNECTED);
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
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_NETWORK_CONNECTED, callback);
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
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_NETWORK_CONNECTED, callback);
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    std::lock_guard<std::mutex> lock(MmsCommonEventManager::GetInstance().callbackMutex_);
    EXPECT_TRUE(MmsCommonEventManager::GetInstance().eventCallbacks_.empty());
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
        MmsCommonEventManager::GetInstance().eventCallbacks_[MmsCommonEvent::EVENT_NETWORK_CONNECTED]
            .push_back(callback);
    }
    MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_NETWORK_CONNECTED);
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
        MmsCommonEventManager::GetInstance().eventCallbacks_[MmsCommonEvent::EVENT_NETWORK_DISCONNECTED]
            .push_back(callback);
    }
    MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_NETWORK_DISCONNECTED);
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
    EXPECT_NO_FATAL_FAILURE(
        MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_NETWORK_CONNECTED));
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
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_NETWORK_CONNECTED, callback);
    MmsCommonEventManager::GetInstance().instance_ = nullptr;
    EXPECT_NO_FATAL_FAILURE(MmsCommonEventManager::GetInstance().UnSubscribe());
}

/**
 * @tc.name: UnSubscribeWithNonNullInstance002
 * @tc.desc: Verify UnSubscribe clears a non-null subscriber instance (line 116 true)
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, UnSubscribeWithNonNullInstance002, TestSize.Level1)
{
    auto &manager = MmsCommonEventManager::GetInstance();
    manager.UnSubscribe();
    manager.UnRegisterAllEvent();
    EventFwk::MatchingSkills matchingSkills;
    matchingSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_USER_SWITCHED);
    EventFwk::CommonEventSubscribeInfo subscribeInfo(matchingSkills);
    manager.instance_ = std::make_shared<MmsSubscriber>(subscribeInfo);
    ASSERT_TRUE(manager.instance_ != nullptr);
    // A null callback is rejected once the subscriber is initialised (line 150 true).
    EXPECT_NO_FATAL_FAILURE(
        manager.RegisterEvent(MmsCommonEvent::EVENT_NETWORK_CONNECTED, EventCallbackFunc()));
    EXPECT_NO_FATAL_FAILURE(manager.UnSubscribe());
    EXPECT_TRUE(manager.instance_ == nullptr);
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
    matchingSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_WIFI_CONN_STATE);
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
        MmsCommonEventManager::GetInstance().eventCallbacks_[MmsCommonEvent::EVENT_NETWORK_CONNECTED]
            .push_back(nullptr);
    }
    EXPECT_NO_FATAL_FAILURE(
        MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_NETWORK_CONNECTED));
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
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_NETWORK_CONNECTED, callback);
    EXPECT_FALSE(called);
}

/**
 * @tc.name: OnReceiveEventInnerNetworkConnected001
 * @tc.desc: Verify OnReceiveEventInner handles network connected event correctly.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, OnReceiveEventInnerNetworkConnected001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    std::atomic<bool> called{false};
    auto callback = [&called](MmsCommonEvent event) {
        called = true;
    };
    {
        std::lock_guard<std::mutex> lock(MmsCommonEventManager::GetInstance().callbackMutex_);
        MmsCommonEventManager::GetInstance().eventCallbacks_[MmsCommonEvent::EVENT_NETWORK_CONNECTED]
            .push_back(callback);
    }
    MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_NETWORK_CONNECTED);
    EXPECT_TRUE(called.load());
}

/**
 * @tc.name: OnReceiveEventInnerNetworkDisconnected001
 * @tc.desc: Verify OnReceiveEventInner handles network disconnected event correctly.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, OnReceiveEventInnerNetworkDisconnected001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    std::atomic<bool> called{false};
    auto callback = [&called](MmsCommonEvent event) {
        called = true;
    };
    {
        std::lock_guard<std::mutex> lock(MmsCommonEventManager::GetInstance().callbackMutex_);
        MmsCommonEventManager::GetInstance().eventCallbacks_[MmsCommonEvent::EVENT_NETWORK_DISCONNECTED]
            .push_back(callback);
    }
    MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_NETWORK_DISCONNECTED);
    EXPECT_TRUE(called.load());
}

/**
 * @tc.name: OnReceiveEventInnerUserSwitched001
 * @tc.desc: Verify UpdateActiveUserId triggers user switched callbacks.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, OnReceiveEventInnerUserSwitched001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    std::atomic<bool> called{false};
    auto callback = [&called](MmsCommonEvent event) {
        called = true;
    };
    {
        std::lock_guard<std::mutex> lock(MmsCommonEventManager::GetInstance().callbackMutex_);
        MmsCommonEventManager::GetInstance().eventCallbacks_[MmsCommonEvent::EVENT_USER_SWITCHED].push_back(callback);
    }
    MmsCommonEventManager::GetInstance().UpdateActiveUserId(USER_ID);
    EXPECT_TRUE(called.load());
    EXPECT_EQ(MmsCommonEventManager::GetInstance().activeUserId_.load(), USER_ID);
}

/**
 * @tc.name: UpdateActiveUserIdNoCallback001
 * @tc.desc: Verify UpdateActiveUserId with no registered callback only updates user id.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, UpdateActiveUserIdNoCallback001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    MmsCommonEventManager::GetInstance().UpdateActiveUserId(USER_ID);
    EXPECT_EQ(MmsCommonEventManager::GetInstance().activeUserId_.load(), USER_ID);
}

/**
 * @tc.name: OnReceiveEventWifiActionIgnored001
 * @tc.desc: Verify MmsSubscriber ignores wifi conn state action, as network
 *           events now come from netmanager callbacks.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, OnReceiveEventWifiActionIgnored001, TestSize.Level1)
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
    data.SetCode(WIFI_DISCONNECTED);
    EXPECT_NO_FATAL_FAILURE(subscriber.OnReceiveEvent(data));
    data.SetCode(999);
    EXPECT_NO_FATAL_FAILURE(subscriber.OnReceiveEvent(data));
}

/**
 * @tc.name: OnReceiveEventUserSwitched001
 * @tc.desc: Verify MmsSubscriber OnReceiveEvent handles user switched event.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, OnReceiveEventUserSwitched001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    EventFwk::MatchingSkills matchingSkills;
    matchingSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_USER_SWITCHED);
    EventFwk::CommonEventSubscribeInfo subscribeInfo(matchingSkills);
    MmsSubscriber subscriber(subscribeInfo);
    OHOS::AAFwk::Want want;
    want.SetAction(EventFwk::CommonEventSupport::COMMON_EVENT_USER_SWITCHED);
    EventFwk::CommonEventData data;
    data.SetWant(want);
    data.SetCode(USER_ID);
    EXPECT_NO_FATAL_FAILURE(subscriber.OnReceiveEvent(data));
    MMSTimer::GetInstance().CancelTimer("mms_user_switch_task");
}

/**
 * @tc.name: UpdateActiveUserIdNullCallbackSkipped001
 * @tc.desc: A null callback stored for EVENT_USER_SWITCHED is skipped during dispatch, but the
 *           active user id is still updated.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, UpdateActiveUserIdNullCallbackSkipped001, TestSize.Level1)
{
    MmsCommonEventManager::GetInstance().UnSubscribe();
    MmsCommonEventManager::GetInstance().UnRegisterAllEvent();
    {
        std::lock_guard<std::mutex> lock(MmsCommonEventManager::GetInstance().callbackMutex_);
        MmsCommonEventManager::GetInstance().eventCallbacks_[MmsCommonEvent::EVENT_USER_SWITCHED]
            .push_back(nullptr);
    }
    MmsCommonEventManager::GetInstance().UpdateActiveUserId(USER_ID);
    EXPECT_EQ(MmsCommonEventManager::GetInstance().activeUserId_.load(), USER_ID);
}

/**
 * @tc.name: RegisterEventNullCallbackWithInstance001
 * @tc.desc: When the subscriber instance is initialized, a null callback is rejected and no entry
 *           is stored for the event.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, RegisterEventNullCallbackWithInstance001, TestSize.Level1)
{
    auto &mgr = MmsCommonEventManager::GetInstance();
    mgr.UnRegisterAllEvent();
    EventFwk::MatchingSkills matchingSkills;
    matchingSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_USER_SWITCHED);
    EventFwk::CommonEventSubscribeInfo subscribeInfo(matchingSkills);
    mgr.instance_ = std::make_shared<MmsSubscriber>(subscribeInfo);

    mgr.RegisterEvent(MmsCommonEvent::EVENT_NETWORK_CONNECTED, nullptr);
    {
        std::lock_guard<std::mutex> lock(mgr.callbackMutex_);
        auto it = mgr.eventCallbacks_.find(MmsCommonEvent::EVENT_NETWORK_CONNECTED);
        EXPECT_TRUE(it == mgr.eventCallbacks_.end() || it->second.empty());
    }
    mgr.instance_ = nullptr;
}

/**
 * @tc.name: NetworkManagerConvertCapabilitiesWifi001
 * @tc.desc: A bearer set containing WIFI maps to NET_WIFI.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, NetworkManagerConvertCapabilitiesWifi001, TestSize.Level1)
{
    std::set<NetManagerStandard::NetBearType> bearerTypes;
    bearerTypes.insert(NetManagerStandard::BEARER_WIFI);
    EXPECT_EQ(NetworkManager::ConvertCapabilitiesToNetState(bearerTypes), MmsNetState::NET_WIFI);
}

/**
 * @tc.name: NetworkManagerConvertCapabilitiesCellular001
 * @tc.desc: A bearer set with only CELLULAR maps to NET_CELLULAR.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, NetworkManagerConvertCapabilitiesCellular001, TestSize.Level1)
{
    std::set<NetManagerStandard::NetBearType> bearerTypes;
    bearerTypes.insert(NetManagerStandard::BEARER_CELLULAR);
    EXPECT_EQ(NetworkManager::ConvertCapabilitiesToNetState(bearerTypes), MmsNetState::NET_CELLULAR);
}

/**
 * @tc.name: NetworkManagerConvertCapabilitiesUnavailable001
 * @tc.desc: An empty bearer set maps to NET_UNAVAILABLE.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, NetworkManagerConvertCapabilitiesUnavailable001, TestSize.Level1)
{
    std::set<NetManagerStandard::NetBearType> bearerTypes;
    EXPECT_EQ(NetworkManager::ConvertCapabilitiesToNetState(bearerTypes), MmsNetState::NET_UNAVAILABLE);
}

/**
 * @tc.name: NetworkManagerRegisterNetCallbackIdempotent001
 * @tc.desc: When a callback is already registered, RegisterNetCallback returns early without
 *           resetting the registered flag.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, NetworkManagerRegisterNetCallbackIdempotent001, TestSize.Level1)
{
    auto &mgr = NetworkManager::GetInstance();
    bool original = mgr.isCallbackRegistered_.load();
    mgr.isCallbackRegistered_.store(true);
    EXPECT_NO_FATAL_FAILURE(mgr.RegisterNetCallback());
    EXPECT_TRUE(mgr.isCallbackRegistered_.load());
    mgr.isCallbackRegistered_.store(original);
}

/**
 * @tc.name: NetworkManagerProcessNetworkChangeSameState001
 * @tc.desc: Re-applying the same network state is a no-op (dedup branch).
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, NetworkManagerProcessNetworkChangeSameState001, TestSize.Level1)
{
    auto &mgr = NetworkManager::GetInstance();
    mgr.netState_ = MmsNetState::NET_WIFI;
    EXPECT_NO_FATAL_FAILURE(mgr.ProcessNetworkChange(MmsNetState::NET_WIFI));
    EXPECT_EQ(mgr.netState_, MmsNetState::NET_WIFI);
}

/**
 * @tc.name: NetworkManagerProcessNetworkChangeUnavailable001
 * @tc.desc: Switching to NET_UNAVAILABLE dispatches the disconnected event.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, NetworkManagerProcessNetworkChangeUnavailable001, TestSize.Level1)
{
    auto &mgr = NetworkManager::GetInstance();
    mgr.netState_ = MmsNetState::NET_WIFI;
    EXPECT_NO_FATAL_FAILURE(mgr.ProcessNetworkChange(MmsNetState::NET_UNAVAILABLE));
    EXPECT_EQ(mgr.netState_, MmsNetState::NET_UNAVAILABLE);
}

/**
 * @tc.name: NetworkManagerProcessNetworkChangeConnected001
 * @tc.desc: Switching to a non-unavailable state dispatches the connected event.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, NetworkManagerProcessNetworkChangeConnected001, TestSize.Level1)
{
    auto &mgr = NetworkManager::GetInstance();
    mgr.netState_ = MmsNetState::NET_UNAVAILABLE;
    EXPECT_NO_FATAL_FAILURE(mgr.ProcessNetworkChange(MmsNetState::NET_CELLULAR));
    EXPECT_EQ(mgr.netState_, MmsNetState::NET_CELLULAR);
}

/**
 * @tc.name: GetActiveUserIdConsistentWithStore001
 * @tc.desc: GetActiveUserId queries the account service. Whether the query succeeds
 *           (caching ids[0]) or fails (keeping the previous cache), the returned value must stay
 *           consistent with the cached activeUserId_.
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, GetActiveUserIdConsistentWithStore001, TestSize.Level1)
{
    auto &mgr = MmsCommonEventManager::GetInstance();
    int32_t id = mgr.GetActiveUserId();
    EXPECT_EQ(id, mgr.activeUserId_.load());
}

// ==================== round4 NetworkManager remaining arms ====================

/**
 * @tc.name: NetworkManagerGetNetState001
 * @tc.desc: GetNetState consults the netmanager default network and returns a valid state
 *           (exercises both the success and the GetDefaultNet-failure return paths).
 * @tc.type: FUNC
 */
HWTEST_F(MmsEventSubscriberTest, NetworkManagerGetNetState001, TestSize.Level1)
{
    auto &mgr = NetworkManager::GetInstance();
    MmsNetState state = mgr.GetNetState();
    EXPECT_TRUE(state == MmsNetState::NET_WIFI || state == MmsNetState::NET_CELLULAR ||
        state == MmsNetState::NET_UNAVAILABLE);
}

/**
 * @tc.name: NetworkManagerRegisterFromUnregistered001
 * @tc.desc: RegisterNetCallback from the unregistered state runs the allocation/registration
 *           body; the registered flag tracks the netmanager result.
 * @tc.type: FUNC
 */
HWTEST_F(MmsEventSubscriberTest, NetworkManagerRegisterFromUnregistered001, TestSize.Level1)
{
    auto &mgr = NetworkManager::GetInstance();
    bool original = mgr.isCallbackRegistered_.load();
    mgr.isCallbackRegistered_.store(false);
    EXPECT_NO_FATAL_FAILURE(mgr.RegisterNetCallback());
    bool afterFirst = mgr.isCallbackRegistered_.load();
    // A second invocation must keep the same registration state (early return when registered,
    // or the same rolled-back state when netmanager rejected the registration).
    EXPECT_NO_FATAL_FAILURE(mgr.RegisterNetCallback());
    EXPECT_EQ(mgr.isCallbackRegistered_.load(), afterFirst);
    mgr.isCallbackRegistered_.store(original);
}

/**
 * @tc.name: NetworkManagerCallbackBodies001
 * @tc.desc: Invoke the callback bodies that do no network query (properties/block/asobject/unavailable).
 * @tc.type: FUNC
 */
HWTEST_F(MmsEventSubscriberTest, NetworkManagerCallbackBodies001, TestSize.Level1)
{
    auto cb = sptr<NetworkManager::NetConnCallback>::MakeSptr();
    ASSERT_NE(cb, nullptr);

    sptr<NetManagerStandard::NetHandle> handle;
    sptr<NetManagerStandard::NetLinkInfo> linkInfo;
    EXPECT_EQ(cb->NetConnectionPropertiesChange(handle, linkInfo), 0);
    EXPECT_EQ(cb->NetBlockStatusChange(handle, true), 0);
    EXPECT_EQ(cb->AsObject(), nullptr);
    EXPECT_EQ(cb->NetUnavailable(), 0);
}

/**
 * @tc.name: RegisterEventNonEmptyCallbackWithInstance001
 * @tc.desc: R7B: with the subscriber instance initialized, a non-null callback is stored for
 *           the event (the !callback early-return branch is skipped).
 * @tc.type: FUNC
 * @tc.require:
 */
HWTEST_F(MmsEventSubscriberTest, RegisterEventNonEmptyCallbackWithInstance001, TestSize.Level1)
{
    auto &mgr = MmsCommonEventManager::GetInstance();
    mgr.UnRegisterAllEvent();
    EventFwk::MatchingSkills matchingSkills;
    matchingSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_USER_SWITCHED);
    EventFwk::CommonEventSubscribeInfo subscribeInfo(matchingSkills);
    mgr.instance_ = std::make_shared<MmsSubscriber>(subscribeInfo);

    bool invoked = false;
    EventCallbackFunc callback = [&invoked](MmsCommonEvent) { invoked = true; };
    mgr.RegisterEvent(MmsCommonEvent::EVENT_USER_SWITCHED, callback);
    {
        std::lock_guard<std::mutex> lock(mgr.callbackMutex_);
        auto it = mgr.eventCallbacks_.find(MmsCommonEvent::EVENT_USER_SWITCHED);
        ASSERT_TRUE(it != mgr.eventCallbacks_.end());
        EXPECT_EQ(it->second.size(), static_cast<size_t>(1));
    }
    mgr.instance_ = nullptr;
    mgr.UnRegisterAllEvent();
    EXPECT_FALSE(invoked);
}

}
}
