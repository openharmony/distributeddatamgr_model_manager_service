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

// Lite implementation of MmsCommonEventManager. Wi-Fi connectivity events are
// delivered from the platform network monitor via NotifyWifiState().

#include "mms_event_subscriber.h"

#include <algorithm>

namespace OHOS {
namespace ModelManagerService {

MmsCommonEventManager &MmsCommonEventManager::GetInstance()
{
    static MmsCommonEventManager instance;
    return instance;
}

void MmsCommonEventManager::RegisterEvent(MmsCommonEvent event, const EventCallbackFunc &callback)
{
    if (callback == nullptr) {
        return;
    }
    std::lock_guard<std::mutex> lock(callbackMutex_);
    eventCallbacks_[event].push_back(callback);
}

int32_t MmsCommonEventManager::GetActiveUserId()
{
    return 0;
}

void MmsCommonEventManager::UpdateActiveUserId(int32_t userId)
{
    activeUserId_.store(userId);
}

void MmsCommonEventManager::OnReceiveEventInner(const MmsCommonEvent &event)
{
    std::vector<EventCallbackFunc> callbacks;
    {
        std::lock_guard<std::mutex> lock(callbackMutex_);
        callbacks = eventCallbacks_[event];
    }
    for (const auto &cb : callbacks) {
        if (cb != nullptr) {
            cb(event);
        }
    }
}

void MmsCommonEventManager::Subscribe()
{
    // The lite platform monitor is wired up in the service entry; nothing to
    // subscribe to via the Common Event Service here.
}

void MmsCommonEventManager::UnSubscribe()
{
}

void MmsCommonEventManager::UnRegisterAllEvent()
{
    std::lock_guard<std::mutex> lock(callbackMutex_);
    eventCallbacks_.clear();
}

void MmsCommonEventManager::NotifyWifiState(bool connected)
{
    MMS_LOGI("Wi-Fi state changed, connected=%{public}d", connected);
    OnReceiveEventInner(connected ? MmsCommonEvent::EVENT_WIFI_CONNECTED
                                   : MmsCommonEvent::EVENT_WIFI_DISCONNECTED);
}

} // namespace ModelManagerService
} // namespace OHOS
