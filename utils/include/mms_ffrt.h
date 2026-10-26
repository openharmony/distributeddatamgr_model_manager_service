/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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
 
#ifndef MMS_UTILS_FFRT_H
#define MMS_UTILS_FFRT_H

#include <chrono>
#include <functional>
#include <mutex>
#include <unordered_map>

#include "ffrt.h"

namespace OHOS {
namespace ModelManagerService {
using TimerCallback = std::function<void (const std::string &name)>;
using KeepAliveChecker = std::function<bool()>;

class MMSTimer {
public:
    static MMSTimer &GetInstance();

    int32_t StartTimer(const std::string &name, int32_t timeoutMs,
        TimerCallback callback);
    int32_t CancelTimer(const std::string &name);
    int32_t CancelAllTimer();
    void DelayUnloadSA();
    void SetKeepAliveChecker(KeepAliveChecker checker);

private:
    MMSTimer();
    ~MMSTimer();
    MMSTimer &operator=(const MMSTimer &) = delete;
    MMSTimer(MMSTimer &&) = delete;
    MMSTimer &operator=(MMSTimer &&) = delete;

    mutable ffrt::mutex timerMutex_;
    std::unordered_map<std::string, ffrt::task_handle> timerMap_ = {};
    std::shared_ptr<ffrt::queue> queue_;
    KeepAliveChecker keepAliveChecker_ = nullptr;
};
}  // namespace ModelManagerService
}  // namespace OHOS

#endif // MMS_UTILS_FFRT_H