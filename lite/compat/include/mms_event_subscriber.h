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

// Lite (liteos_a) replacement for the standard CommonEvent-based event
// manager. It keeps the same MmsCommonEventManager API used by the business
// core, but sources Wi-Fi connect/disconnect from a platform port instead
// of the Common Event Service. There is no multi-user on the small system,
// so the active user is always 0.

#ifndef MMS_LITE_EVENT_SUBSCRIBER_H
#define MMS_LITE_EVENT_SUBSCRIBER_H

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "mms_logger.h"
#include "common.h"

namespace OHOS {
namespace ModelManagerService {

enum class MmsCommonEvent {
    EVENT_WIFI_CONNECTED = 0,
    EVENT_WIFI_DISCONNECTED,
    EVENT_USER_SWITCHED,
};

using EventCallbackFunc = std::function<void(MmsCommonEvent event)>;

class MmsCommonEventManager {
public:
    static MmsCommonEventManager &GetInstance();

    void RegisterEvent(MmsCommonEvent event, const EventCallbackFunc &callback);
    int32_t GetActiveUserId();
    void UpdateActiveUserId(int32_t userId);
    void OnReceiveEventInner(const MmsCommonEvent &event);
    void Subscribe();
    void UnSubscribe();
    void UnRegisterAllEvent();

    // Platform-port entry: the lite network monitor calls this when the
    // underlying connectivity state changes.
    void NotifyWifiState(bool connected);

private:
    MmsCommonEventManager() = default;
    ~MmsCommonEventManager() = default;

    std::atomic<int32_t> activeUserId_{0};
    mutable std::mutex callbackMutex_;
    std::map<MmsCommonEvent, std::vector<EventCallbackFunc>> eventCallbacks_;
};

} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_LITE_EVENT_SUBSCRIBER_H
