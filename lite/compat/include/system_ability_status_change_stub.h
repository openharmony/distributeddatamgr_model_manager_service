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

// Lite shim for the standard SystemAbility status-change stub. The business
// core only transitively includes this header; lite IPC uses ipc_single and
// does not need the C++ binder stub classes.

#ifndef MMS_LITE_SYSTEM_ABILITY_STATUS_CHANGE_STUB_H
#define MMS_LITE_SYSTEM_ABILITY_STATUS_CHANGE_STUB_H

#include "refbase.h"

namespace OHOS {
class SystemAbilityStatusChangeStub : public RefBase {
public:
    virtual ~SystemAbilityStatusChangeStub() = default;
    virtual void OnAddSystemAbility(int32_t systemAbilityId, const std::string &deviceId)
    {
        (void)systemAbilityId;
        (void)deviceId;
    }
    virtual void OnRemoveSystemAbility(int32_t systemAbilityId, const std::string &deviceId)
    {
        (void)systemAbilityId;
        (void)deviceId;
    }
};
} // namespace OHOS

#endif // MMS_LITE_SYSTEM_ABILITY_STATUS_CHANGE_STUB_H
