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

#ifndef MMS_EVENT_SUBSCRIBER_H
#define MMS_EVENT_SUBSCRIBER_H

#include "common_event_support.h"
#include "common_event_subscriber.h"
#include "common_event_manager.h"
#include "mms_logger.h"
#include "mms_ffrt.h"
#include "common.h"

namespace OHOS {
namespace ModelManagerService {

enum class MmsCommonEvent {
    EVENT_SCREEN_ON = 0,
    EVENT_SCREEN_OFF,
    EVENT_WIFI_CONNECTED,
    EVENT_WIFI_DISCONNECTED,
    EVENT_USER_SWITCHED,
};

using EventCallbackFunc = std::function<void(MmsCommonEvent event)>;

class MmsSubscriber : public EventFwk::CommonEventSubscriber {
public:
    MmsSubscriber(const EventFwk::CommonEventSubscribeInfo &subscribeInfo)
        : EventFwk::CommonEventSubscriber(subscribeInfo)
    {
    }
    ~MmsSubscriber() = default;

    void OnReceiveEvent(const EventFwk::CommonEventData &data) override;
};

class MmsCommonEventManager {
public:
    static MmsCommonEventManager& GetInstance();

    void RegisterEvent(MmsCommonEvent event, const EventCallbackFunc &callback);
    bool IsScreenOn();
    int32_t GetActiveUserId();
    void UpdateActiveUserId(int32_t userId);
    void OnReceiveEventInner(const MmsCommonEvent &event);
    void Subscribe();
    void UnSubscribe();
    void UnRegisterAllEvent();

private:
    MmsCommonEventManager() = default;
    ~MmsCommonEventManager();

    std::atomic<bool> isScreenOn_{false};
    std::atomic<int32_t> activeUserId_{ERROR_USERID};
    mutable std::mutex callbackMutex_;
    std::map<MmsCommonEvent, std::vector<EventCallbackFunc>> eventCallbacks_;
    std::shared_ptr<MmsSubscriber> instance_ = nullptr;
};

}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // MMS_EVENT_SUBSCRIBER_H
