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
    // Destroy all system timers so a trigger cannot call back into an unloaded module.
    CancelAllTimer();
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
    {
        std::lock_guard<std::mutex> lock(mapMutex_);
        if (timerMap_.find(name) != timerMap_.end()) {
            CancelInternal(name);  // 重名，重置定时器
        }
        auto timerInfo = std::make_shared<MmsTimerInfo>();
        timerInfo->SetType(1);  // 系统启动时间定时器
        timerInfo->SetRepeat(false);
        timerInfo->SetInterval(0);
        timerInfo->SetCallbackInfo(callback);
        auto wantAgent = std::shared_ptr<OHOS::AbilityRuntime::WantAgent::WantAgent>();
        timerInfo->SetWantAgent(wantAgent);

        const auto &client = OHOS::MiscServices::TimeServiceClient::GetInstance();
        uint64_t timerId = client->CreateTimer(timerInfo);
        MMS_LOGI("Timer created with ID: %{public}" PRIu64, timerId);
        if (timerId == 0) {
            MMS_LOGE("Failed to create timer: zero returned");
            return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
        }
        timerMap_[name] = timerId;
        uint64_t currentTime = GetCurrentTimeMs();
        if (currentTime == 0) {
            MMS_LOGE("Failed to get current time");
            CancelInternal(name);
            return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
        }
        if (timeoutMs > UINT64_MAX - currentTime) {
            CancelInternal(name);
            return static_cast<int32_t>(MMSError::E_TIMEOUT_OVERFLOW);
        }
        uint64_t triggerTime = currentTime + timeoutMs;
        bool isStarted = client->StartTimer(timerId, triggerTime);
        if (!isStarted) {
            CancelInternal(name);
            MMS_LOGE("Failed to start timer: %{public}" PRIu64, timerId);
            return static_cast<int32_t>(MMSError::E_START_TIMER_FAILED);
        }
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
            MMS_LOGW("CancelTimer %{public}s failed", name.c_str());
        }
    }
    timerMap_.clear();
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
