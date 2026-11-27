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

// Lite (liteos_a) implementation of MMSTimer. Same header/signatures as the
// standard build; uses the ffrt shim (std::thread based). On the small system
// there is no on-demand SystemAbility unload, so DelayUnloadSA is a no-op.

#include "mms_ffrt.h"

#include "mms_error_code.h"
#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {
static const int64_t MILLISECOND_TO_MICROSECOND = 1000;
static const int32_t MIN_TIME_OUT = 0;
static const int32_t MAX_TIME_OUT = 300 * 1000;
static constexpr const char *TIMER_TASK = "MMSTimerTask";

MMSTimer &MMSTimer::GetInstance()
{
    static MMSTimer instance;
    return instance;
}

MMSTimer::MMSTimer()
{
    if (queue_ != nullptr) {
        MMS_LOGI("Timer is already init.");
        return;
    }
    queue_ = std::make_shared<ffrt::queue>(TIMER_TASK);
}

MMSTimer::~MMSTimer()
{
    CancelAllTimer();
}

int32_t MMSTimer::StartTimer(const std::string &name, int32_t timeoutMs, TimerCallback callback)
{
    if (name.empty() || timeoutMs < MIN_TIME_OUT || timeoutMs > MAX_TIME_OUT || callback == nullptr) {
        MMS_LOGE("MMSTimer StartTimer input value invalid");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    if (queue_ == nullptr) {
        MMS_LOGE("Ffrt queue is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    MMS_LOGI("MMSTimer start name: %{public}s", name.c_str());
    std::lock_guard<ffrt::mutex> locker(timerMutex_);
    auto taskFunc = [callback, name]() { callback(name); };
    ffrt::task_handle handle =
        queue_->submit_h(taskFunc, ffrt::task_attr().delay(timeoutMs * MILLISECOND_TO_MICROSECOND));
    timerMap_[name] = std::move(handle);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSTimer::CancelTimer(const std::string &name)
{
    if (name.empty()) {
        MMS_LOGE("Timer name is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    MMS_LOGI("Cancel timer name: %{public}s", name.c_str());
    std::lock_guard<ffrt::mutex> locker(timerMutex_);
    auto item = timerMap_.find(name);
    if (item == timerMap_.end()) {
        MMS_LOGW("Task not found, name: %{public}s", name.c_str());
        return static_cast<int32_t>(MMSError::E_TIMER_TASK_NOT_FOUND);
    }
    if (item->second.Flag() != nullptr && queue_ != nullptr) {
        queue_->cancel(item->second);
    }
    timerMap_.erase(item);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSTimer::CancelAllTimer()
{
    MMS_LOGI("Cancel all timer start");
    std::lock_guard<ffrt::mutex> locker(timerMutex_);
    for (const auto &item : timerMap_) {
        if (item.second.Flag() != nullptr && queue_ != nullptr) {
            queue_->cancel(item.second);
        }
    }
    timerMap_.clear();
    return static_cast<int32_t>(MMSError::E_OK);
}

void MMSTimer::DelayUnloadSA()
{
    // No on-demand SystemAbility unload on the small system.
}

void MMSTimer::SetKeepAliveChecker(KeepAliveChecker checker)
{
    std::lock_guard<ffrt::mutex> lock(timerMutex_);
    keepAliveChecker_ = checker;
}

} // namespace ModelManagerService
} // namespace OHOS
