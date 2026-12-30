/*
 * Copyright (c) 2025-2026 Huawei Device Co., Ltd.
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

#include "mms_ffrt.h"

#include "mms_error_code.h"
#include "mms_logger.h"
#include "if_system_ability_manager.h"
#include "iremote_object.h"
#include "iservice_registry.h"
#include "system_ability_definition.h"

namespace OHOS {
namespace ModelManagerService {
static const int64_t MILLISECOND_TO_MICROSECOND  = 1000;
static const int32_t MIN_TIME_OUT = 0;
static const int32_t MAX_TIME_OUT = 300 * 1000;
static constexpr const char* TIMER_TASK = "MMSTimerTask";
static constexpr int32_t DELAY_TIME = 30 * 1000;
static constexpr const char* MMS_UNLOAD_TASK = "mms_unload_task";
static constexpr uint32_t MMS_SA_ID_INNER = 66524;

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
    // A pending timer of the same name is replaced: it is cancelled first, so
    // that it neither fires next to the new one nor stays behind as a task
    // that can no longer be cancelled by its name.
    auto existing = timerMap_.find(name);
    if (existing != timerMap_.end()) {
        if (existing->second != nullptr && queue_ != nullptr) {
            int32_t ret = queue_->cancel(existing->second);
            if (ret != 0) {
                MMS_LOGW("Cancel existing timer failed, name: %{public}s, errCode: %{public}d.",
                    name.c_str(), ret);
            }
        }
        timerMap_.erase(existing);
    }
    auto taskFunc = [callback, name]() { callback(name); };
    ffrt::task_handle handle =
        queue_->submit_h(taskFunc, ffrt::task_attr().delay(timeoutMs * MILLISECOND_TO_MICROSECOND));
    if (handle == nullptr) {
        MMS_LOGE("Handle is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    timerMap_[name] = std::move(handle);
    return (static_cast<int32_t>(MMSError::E_OK));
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
    if (item->second != nullptr && queue_ != nullptr) {
        int32_t ret = queue_->cancel(item->second);
        if (ret != 0) {
            MMS_LOGE("Cancel failed, errCode: %{public}d.", ret);
            return ret;
        }
    }
    timerMap_.erase(item);
    return (static_cast<int32_t>(MMSError::E_OK));
}

int32_t MMSTimer::CancelAllTimer()
{
    MMS_LOGI("Cancel all timer start");
    std::lock_guard<ffrt::mutex> locker(timerMutex_);
    for (const auto &item : timerMap_) {
        if (item.second != nullptr && queue_ != nullptr) {
            int32_t ret = queue_->cancel(item.second);
            if (ret != 0) {
                MMS_LOGE("Cancel failed, timer name: %{public}s, errCode: %{public}d.", item.first.c_str(), ret);
            }
        }
    }
    timerMap_.clear();
    return (static_cast<int32_t>(MMSError::E_OK));
}

void MMSTimer::DelayUnloadSA()
{
    auto task = [](const std::string &name) {
        KeepAliveChecker checker;
        {
            auto &timer = MMSTimer::GetInstance();
            std::lock_guard<ffrt::mutex> lock(timer.timerMutex_);
            checker = timer.keepAliveChecker_;
        }
        if (checker != nullptr && checker()) {
            MMS_LOGI("Keep alive condition met, reschedule SA unload");
            MMSTimer::GetInstance().DelayUnloadSA();
            return;
        }
        MMS_LOGI("Unload MMS sa enter");
        sptr<ISystemAbilityManager> samgrProxy = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
        if (samgrProxy == nullptr) {
            MMS_LOGE("SamgrProxy is null");
            return;
        }
        int32_t ret = samgrProxy->UnloadSystemAbility(MMS_SA_ID_INNER);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGE("Unload system ability failed");
            return;
        }
    };

    CancelTimer(std::string(MMS_UNLOAD_TASK));
    StartTimer(std::string(MMS_UNLOAD_TASK), DELAY_TIME, task);
}

void MMSTimer::SetKeepAliveChecker(KeepAliveChecker checker)
{
    std::lock_guard<ffrt::mutex> lock(timerMutex_);
    keepAliveChecker_ = checker;
}

}  // namespace ModelManagerService
}  // namespace OHOS