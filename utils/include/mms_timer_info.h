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

#ifndef MMS_TIMER_INFO_H
#define MMS_TIMER_INFO_H

#include <functional>
#include <memory>

#include "time_service_client.h"
namespace OHOS {
namespace ModelManagerService {
class MmsTimerInfo : public OHOS::MiscServices::ITimerInfo {
public:
    MmsTimerInfo();
    virtual ~MmsTimerInfo();

    virtual void OnTrigger() override;
    virtual void SetType(const int &type) override;
    virtual void SetRepeat(bool repeat) override;
    virtual void SetInterval(const uint64_t &interval) override;
    virtual void SetWantAgent(
        std::shared_ptr<OHOS::AbilityRuntime::WantAgent::WantAgent> wantAgent) override;

    void SetCallbackInfo(const std::function<void()> &callback);

private:
    std::function<void()> callback_;
    int type_ = 0;
    bool repeat_ = false;
    uint64_t interval_ = 0;
    std::shared_ptr<OHOS::AbilityRuntime::WantAgent::WantAgent> wantAgent_ = nullptr;
};
}
}
#endif // MMS_TIMER_INFO_H