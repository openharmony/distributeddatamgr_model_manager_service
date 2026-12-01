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

// Lite shim for the standard SystemAbility load callback stub.

#ifndef MMS_LITE_SYSTEM_ABILITY_LOAD_CALLBACK_STUB_H
#define MMS_LITE_SYSTEM_ABILITY_LOAD_CALLBACK_STUB_H

#include <cstdint>
#include <string>

#include "refbase.h"
#include "iremote_object.h"

namespace OHOS {
class SystemAbilityLoadCallbackStub : public RefBase {
public:
    virtual ~SystemAbilityLoadCallbackStub() = default;
    virtual void OnLoadSystemAbilitySuccess(int32_t systemAbilityId, const sptr<IRemoteObject> &remoteObject)
    {
        (void)systemAbilityId;
        (void)remoteObject;
    }
    virtual void OnLoadSystemAbilityFail(int32_t systemAbilityId)
    {
        (void)systemAbilityId;
    }
};
} // namespace OHOS

#endif // MMS_LITE_SYSTEM_ABILITY_LOAD_CALLBACK_STUB_H
