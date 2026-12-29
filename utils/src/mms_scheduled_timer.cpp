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

#include <cinttypes>

#include "mms_error_code.h"
#include "mms_logger.h"
#include "mms_scheduled_timer.h"
namespace OHOS {
namespace ModelManagerService {
namespace {
constexpr uint64_t MIN_TIMEOUT = 1;                    // 1 ms
constexpr uint64_t MAX_TIMEOUT = 24 * 60 * 60 * 1000;  // 24 h
}
MmsScheduledTimer &MmsScheduledTimer::GetInstance()
{
    static MmsScheduledTimer instance;
    return instance;
}

MmsScheduledTimer::~MmsScheduledTimer()
{
}

uint64_t MmsScheduledTimer::GetCurrentTimeMs()
{
    int64_t currentTime = 0;
    const auto &client = OHOS::MiscServices::TimeServiceClient::GetInstance();
    client->GetWallTimeMs(currentTime);
    if (currentTime <= 0) {
        MMS_LOGE("Invalid wall time obtained: %{public}" PRId64 " (must be positive)", currentTime);
        return 0;
    }
    uint64_t time = static_cast<uint64_t>(currentTime);
    return time;
}

int32_t MmsScheduledTimer::StartTimer(const std::string &name, uint64_t timeoutMs,
    const TimerServiceCallback &callback)
{
    if (name.empty()) {
        MMS_LOGW("Timer name is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    if (timeoutMs < MIN_TIMEOUT || timeoutMs > MAX_TIMEOUT) {
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    std::lock_guard<std::mutex> lock(mapMutex_);
    int32_t ret = ResetTimerLocked(name);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    // The id is shared with the trigger callback, which drops the record once
    // the timer has fired. Both sides hold mapMutex_.
    auto timerIdHolder = std::make_shared<uint64_t>(0);
    auto timerInfo = CreateTimerInfo(MakeTriggerCallback(name, callback, timerIdHolder));
    const auto &client = OHOS::MiscServices::TimeServiceClient::GetInstance();
    uint64_t timerId = client->CreateTimer(timerInfo);
    MMS_LOGI("Timer created with ID: %{public}" PRIu64, timerId);
    if (timerId == 0) {
        MMS_LOGE("Failed to create timer: zero returned");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    timerMap_[name] = timerId;
    *timerIdHolder = timerId;
    ret = StartTimerInService(timerId, timeoutMs);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        CancelInternal(name);
    }
    return ret;
}

// Called with mapMutex_ held.
int32_t MmsScheduledTimer::ResetTimerLocked(const std::string &name)
{
    if (timerMap_.find(name) == timerMap_.end()) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    // Same name: the timer is reset. A timer that cannot be destroyed keeps
    // its record so that it can be destroyed later; overwriting the id would
    // leave the old timer alive in the time service with no way left to
    // destroy it.
    int32_t ret = CancelInternal(name);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Reset timer failed, name: %{public}s, ret=%{public}d", name.c_str(), ret);
    }
    return ret;
}

std::shared_ptr<MmsTimerInfo> MmsScheduledTimer::CreateTimerInfo(const TimerServiceCallback &triggerCallback)
{
    auto timerInfo = std::make_shared<MmsTimerInfo>();
    // Type 1 (RTC): the trigger time is a wall-clock time in ms.
    timerInfo->SetType(1);
    timerInfo->SetRepeat(false);
    timerInfo->SetInterval(0);
    timerInfo->SetCallbackInfo(triggerCallback);
    auto wantAgent = std::shared_ptr<OHOS::AbilityRuntime::WantAgent::WantAgent>();
    timerInfo->SetWantAgent(wantAgent);
    return timerInfo;
}

TimerServiceCallback MmsScheduledTimer::MakeTriggerCallback(const std::string &name,
    const TimerServiceCallback &callback, const std::shared_ptr<uint64_t> &timerId)
{
    return [this, name, callback, timerId]() {
        DropFiredTimerRecord(name, *timerId);
        // The callback runs without mapMutex_: it may start or cancel a timer
        // itself.
        callback();
    };
}

void MmsScheduledTimer::DropFiredTimerRecord(const std::string &name, uint64_t timerId)
{
    std::lock_guard<std::mutex> lock(mapMutex_);
    // The timer does not repeat: once it has fired it is spent and the time
    // service destroys it by itself. Dropping the record here lets a restart
    // under the same name create a new timer, instead of failing on the
    // destroy of a timer that no longer exists. The id is compared so that the
    // record of a newer timer started under the same name is never dropped by
    // mistake.
    auto it = timerMap_.find(name);
    if (it != timerMap_.end() && it->second == timerId) {
        timerMap_.erase(it);
    }
}

// Computes the trigger time and starts the timer in the time service.
// Called with mapMutex_ held.
int32_t MmsScheduledTimer::StartTimerInService(uint64_t timerId, uint64_t timeoutMs)
{
    uint64_t currentTime = GetCurrentTimeMs();
    if (currentTime == 0) {
        MMS_LOGE("Failed to get current time");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    if (timeoutMs > UINT64_MAX - currentTime) {
        return static_cast<int32_t>(MMSError::E_TIMEOUT_OVERFLOW);
    }
    uint64_t triggerTime = currentTime + timeoutMs;
    const auto &client = OHOS::MiscServices::TimeServiceClient::GetInstance();
    bool isStarted = client->StartTimer(timerId, triggerTime);
    if (!isStarted) {
        MMS_LOGE("Failed to start timer: %{public}" PRIu64, timerId);
        return static_cast<int32_t>(MMSError::E_START_TIMER_FAILED);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MmsScheduledTimer::CancelTimer(const std::string &name)
{
    std::lock_guard<std::mutex> lock(mapMutex_);
    return CancelInternal(name);
}

void MmsScheduledTimer::CancelAllTimer()
{
    std::lock_guard<std::mutex> lock(mapMutex_);
    if (timerMap_.empty()) {
        MMS_LOGI("timer map is empty");
        return;
    }

    std::vector<std::string> timerNames;
    timerNames.reserve(timerMap_.size());
    for (const auto &pair : timerMap_) {
        timerNames.push_back(pair.first);
    }

    for (const auto &name : timerNames) {
        int32_t ret = CancelInternal(name);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            // A timer that could not be destroyed keeps its record here, so
            // that a later cancel can still find and destroy it.
            MMS_LOGW("CancelTimer %{public}s failed, ret=%{public}d", name.c_str(), ret);
        }
    }
}

int32_t MmsScheduledTimer::CancelInternal(const std::string &name)
{
    auto it = timerMap_.find(name);
    if (it == timerMap_.end()) {
        MMS_LOGE("Not found the timer task: %{public}s", name.c_str());
        return static_cast<int32_t>(MMSError::E_TIMER_TASK_NOT_FOUND);
    }
    uint64_t timerId = it->second;
    const auto &client = OHOS::MiscServices::TimeServiceClient::GetInstance();
    bool isDestroy = client->DestroyTimer(timerId);
    if (!isDestroy) {
        MMS_LOGE("Destroy timer failed, timerId:%{public}" PRIu64, timerId);
        return static_cast<int32_t>(MMSError::E_DESTROY_TIMER_FAILED);
    }

    timerMap_.erase(it);
    return static_cast<int32_t>(MMSError::E_OK);
}
}  // namespace ModelManagerService
}  // namespace OHOS
