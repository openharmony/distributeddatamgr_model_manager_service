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

#ifndef MMS_SCHEDULED_TIMER_H
#define MMS_SCHEDULED_TIMER_H

#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <memory>

#include "mms_timer_info.h"

using TimerServiceCallback = std::function<void()>;
namespace OHOS {
namespace ModelManagerService {
class MmsScheduledTimer {
public:
    static MmsScheduledTimer &GetInstance();

    int32_t StartTimer(const std::string &name, uint64_t timeoutMs, const TimerServiceCallback &callback);
    int32_t CancelTimer(const std::string &name);
    void CancelAllTimer();

private:
    MmsScheduledTimer() = default;
    ~MmsScheduledTimer();
    int32_t CancelInternal(const std::string &name);
    uint64_t GetCurrentTimeMs();
    std::unordered_map<std::string, std::uint64_t> timerMap_;
    std::mutex mapMutex_;
};
}
}
#endif // MMS_SCHEDULED_TIMER_H
