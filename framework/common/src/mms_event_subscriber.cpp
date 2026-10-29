/*
 * Copyright (C) 2026 Huawei Device Co., Ltd.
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
#include "mms_event_subscriber.h"

#include "mms_error_code.h"
#include "os_account_manager.h"
#include "power_mgr_client.h"
#include "wifi_msg.h"

namespace OHOS {
namespace ModelManagerService {

static const std::string SCREEN_OFF_TASK = "mms_screen_off_task";
static const std::string SCREEN_ON_TASK = "mms_screen_on_task";
static const std::string WIFI_STATE_TASK = "mms_wifi_state_task";
static const std::string USER_SWITCH_TASK = "mms_user_switch_task";
static constexpr int32_t DELAY_TIME = 1;  // 1ms
// WIFI 事件处理延迟：WiFi 连接回调先于 NetManager 网络类型更新，立即触发下载时
// DUE 侧查询网络类型仍为蜂窝网络而拒绝下载。延迟等待网络状态同步后再触发，规避竞态。
static constexpr int32_t WIFI_STATE_DELAY_TIME = 1000;  // 1s

MmsCommonEvent GetWifiStateEvent(int32_t code)
{
    switch (code) {
        case static_cast<int32_t>(OHOS::Wifi::ConnState::CONNECTED):
            return MmsCommonEvent::EVENT_WIFI_CONNECTED;
        case static_cast<int32_t>(OHOS::Wifi::ConnState::DISCONNECTED):
            return MmsCommonEvent::EVENT_WIFI_DISCONNECTED;
        default:
            MMS_LOGW("Mms received unknown wifi code: %{public}d", code);
            return MmsCommonEvent::EVENT_WIFI_DISCONNECTED;
    }
}

void MmsSubscriber::OnReceiveEvent(const EventFwk::CommonEventData &data)
{
    std::string action = data.GetWant().GetAction();
    if (action == EventFwk::CommonEventSupport::COMMON_EVENT_SCREEN_OFF) {
        MMSTimer::GetInstance().CancelTimer(SCREEN_ON_TASK);
        auto task = [](const std::string &) {
            MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_SCREEN_OFF);
        };
        MMSTimer::GetInstance().StartTimer(SCREEN_OFF_TASK, DELAY_TIME, task);
    } else if (action == EventFwk::CommonEventSupport::COMMON_EVENT_SCREEN_ON) {
        MMSTimer::GetInstance().CancelTimer(SCREEN_OFF_TASK);
        auto task = [](const std::string &) {
            MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_SCREEN_ON);
        };
        MMSTimer::GetInstance().StartTimer(SCREEN_ON_TASK, DELAY_TIME, task);
    } else if (action == EventFwk::CommonEventSupport::COMMON_EVENT_WIFI_CONN_STATE) {
        int32_t code = data.GetCode();
        MmsCommonEvent wifiEvent = GetWifiStateEvent(code);
        auto task = [wifiEvent](const std::string &) {
            MmsCommonEventManager::GetInstance().OnReceiveEventInner(wifiEvent);
        };
        MMSTimer::GetInstance().StartTimer(WIFI_STATE_TASK, WIFI_STATE_DELAY_TIME, task);
    } else if (action == EventFwk::CommonEventSupport::COMMON_EVENT_USER_SWITCHED) {
        int32_t userId = data.GetCode();
        auto task = [userId](const std::string &) {
            MmsCommonEventManager::GetInstance().UpdateActiveUserId(userId);
        };
        MMSTimer::GetInstance().StartTimer(USER_SWITCH_TASK, DELAY_TIME, task);
    } else {
        MMS_LOGW("Mms received unknown action: %{public}s", action.c_str());
    }
};

MmsCommonEventManager &MmsCommonEventManager::GetInstance()
{
    static MmsCommonEventManager instance;
    return instance;
}

MmsCommonEventManager::~MmsCommonEventManager()
{
    UnSubscribe();
    eventCallbacks_.clear();
}

bool MmsCommonEventManager::IsScreenOn()
{
    return isScreenOn_.load();
}

int32_t MmsCommonEventManager::GetActiveUserId()
{
    std::vector<int32_t> ids;
    auto errCode = AccountSA::OsAccountManager::QueryActiveOsAccountIds(ids);
    if (errCode == 0 && !ids.empty()) {
        activeUserId_.store(ids[0]);
        return ids[0];
    }
    return activeUserId_.load();
}

void MmsCommonEventManager::UpdateActiveUserId(int32_t userId)
{
    activeUserId_.store(userId);
    std::vector<EventCallbackFunc> callbacks;
    {
        std::lock_guard<std::mutex> lock(callbackMutex_);
        auto it = eventCallbacks_.find(MmsCommonEvent::EVENT_USER_SWITCHED);
        if (it != eventCallbacks_.end()) {
            for (const auto &callback : it->second) {
                if (callback) {
                    callbacks.push_back(callback);
                }
            }
        }
    }
    for (const auto &callback : callbacks) {
        callback(MmsCommonEvent::EVENT_USER_SWITCHED);
    }
}

void MmsCommonEventManager::Subscribe()
{
    std::lock_guard<std::mutex> lock(callbackMutex_);
    EventFwk::MatchingSkills matchingSkills;
    matchingSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_SCREEN_OFF);
    matchingSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_SCREEN_ON);
    matchingSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_WIFI_CONN_STATE);
    matchingSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_USER_SWITCHED);
    EventFwk::CommonEventSubscribeInfo subscribeInfo(matchingSkills);

    instance_ = std::make_shared<MmsSubscriber>(subscribeInfo);

    if (!EventFwk::CommonEventManager::SubscribeCommonEvent(instance_)) {
        MMS_LOGE("Subscribe common event failed, retry subscribing to common events");
        EventFwk::MatchingSkills fallbackSkills;
        fallbackSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_SCREEN_OFF);
        fallbackSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_SCREEN_ON);
        fallbackSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_WIFI_CONN_STATE);
        fallbackSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_USER_SWITCHED);
        EventFwk::CommonEventSubscribeInfo fallbackInfo(fallbackSkills);
        instance_ = std::make_shared<MmsSubscriber>(fallbackInfo);
        if (!EventFwk::CommonEventManager::SubscribeCommonEvent(instance_)) {
            MMS_LOGE("Subscribe screen event failed");
            instance_ = nullptr;
            return;
        }
    }
    MMS_LOGI("Successfully subscribed to common events");

    bool currentScreenState = PowerMgr::PowerMgrClient::GetInstance().IsScreenOn();
    isScreenOn_.store(currentScreenState);
    MMS_LOGI("Init screen state: %{public}s", currentScreenState ? "ON" : "OFF");

    std::vector<int32_t> ids;
    auto errCode = AccountSA::OsAccountManager::QueryActiveOsAccountIds(ids);
    if (errCode == 0 && !ids.empty()) {
        activeUserId_.store(ids[0]);
    } else {
        MMS_LOGW("QueryActiveOsAccountIds failed, errCode=%{public}d", errCode);
    }
}

void MmsCommonEventManager::UnSubscribe()
{
    std::lock_guard<std::mutex> lock(callbackMutex_);
    if (instance_ != nullptr) {
        EventFwk::CommonEventManager::UnSubscribeCommonEvent(instance_);
        instance_ = nullptr;
    }
}

void MmsCommonEventManager::OnReceiveEventInner(const MmsCommonEvent &event)
{
    switch (event) {
        case MmsCommonEvent::EVENT_SCREEN_OFF:
            isScreenOn_.store(false);
            MMS_LOGI("Mms receive SCREEN_OFF");
            break;
        case MmsCommonEvent::EVENT_SCREEN_ON:
            isScreenOn_.store(true);
            MMS_LOGI("Mms receive SCREEN_ON");
            break;
        case MmsCommonEvent::EVENT_USER_SWITCHED:
            break;
        default:
            break;
    }
    std::vector<EventCallbackFunc> callbacks;
    {
        std::lock_guard<std::mutex> lock(callbackMutex_);
        auto it = eventCallbacks_.find(event);
        if (it == eventCallbacks_.end()) {
            MMS_LOGI("Not find callback");
            return;
        }
        for (const auto &callback : it->second) {
            if (callback) {
                callbacks.push_back(callback);
            }
        }
    }
    for (const auto &callback : callbacks) {
        callback(event);
    }
}

void MmsCommonEventManager::RegisterEvent(MmsCommonEvent event, const EventCallbackFunc &callback)
{
    std::lock_guard<std::mutex> lock(callbackMutex_);
    if (!instance_) {
        MMS_LOGE("Mms subscriber not init");
        return;
    }
    if (!callback) {
        MMS_LOGW("Attempt to register null callback");
        return;
    }
    eventCallbacks_[event].push_back(callback);
    MMS_LOGI("Registered callback for event: %{public}u", static_cast<uint32_t>(event));
}

void MmsCommonEventManager::UnRegisterAllEvent()
{
    std::lock_guard<std::mutex> lock(callbackMutex_);
    eventCallbacks_.clear();
}
}  // namespace ModelManagerService
}  // namespace OHOS
