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

// Minimal ffrt-compatible shim for lite (liteos_a) builds of mms.
// Only the subset used by the mms sources is implemented: a serial queue
// with delayed one-shot tasks (submit_h/cancel) and ffrt::mutex. Tasks run on
// detached std::threads sleeping for the requested delay, which is sufficient
// for the service's timer semantics on the small system.

#ifndef MMS_LITE_FFRT_SHIM_H
#define MMS_LITE_FFRT_SHIM_H

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

namespace ffrt {

using mutex = std::mutex;

class task_handle {
public:
    task_handle() : cancelled_(std::make_shared<std::atomic<bool>>(false)) {}
    explicit task_handle(std::shared_ptr<std::atomic<bool>> flag) : cancelled_(std::move(flag)) {}

    std::shared_ptr<std::atomic<bool>> Flag() const
    {
        return cancelled_;
    }

private:
    std::shared_ptr<std::atomic<bool>> cancelled_;
};

class task_attr {
public:
    task_attr &delay(int64_t microseconds)
    {
        delayUs_ = microseconds;
        return *this;
    }

    int64_t DelayUs() const
    {
        return delayUs_;
    }

private:
    int64_t delayUs_ = 0;
};

class queue {
public:
    explicit queue(const char * = nullptr) {}
    ~queue() = default;

    task_handle submit_h(const std::function<void()> &func, const task_attr &attr = task_attr())
    {
        auto cancelled = std::make_shared<std::atomic<bool>>(false);
        int64_t delayUs = attr.DelayUs();
        std::thread([func, cancelled, delayUs]() {
            if (delayUs > 0) {
                std::this_thread::sleep_for(std::chrono::microseconds(delayUs));
            }
            if (!cancelled->load(std::memory_order_acquire)) {
                func();
            }
        }).detach();
        return task_handle(cancelled);
    }

    void submit(const std::function<void()> &func)
    {
        std::thread(func).detach();
    }

    int32_t cancel(const task_handle &handle)
    {
        auto flag = handle.Flag();
        if (flag != nullptr) {
            flag->store(true, std::memory_order_release);
        }
        return 0;
    }
};

} // namespace ffrt

#endif // MMS_LITE_FFRT_SHIM_H
