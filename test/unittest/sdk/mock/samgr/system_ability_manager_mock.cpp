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

#include "system_ability_manager_mock.h"

namespace OHOS {
SystemAbilityManagerMock::SystemAbilityManagerMock()
{
    SystemAbilityManagerMock::mock_ = this;
}

SystemAbilityManagerMock::~SystemAbilityManagerMock()
{
    SystemAbilityManagerMock::mock_ = nullptr;
}

SystemAbilityManagerMock *SystemAbilityManagerMock::GetMock()
{
    return SystemAbilityManagerMock::mock_;
}

sptr<IRemoteObject> SystemAbilityManager::CheckSystemAbility(int32_t systemAbilityId)
{
    if (!SystemAbilityManagerMock::GetMock()) {
        return nullptr;
    }
    return SystemAbilityManagerMock::GetMock()->CheckSystemAbility(systemAbilityId);
}

int32_t SystemAbilityManager::LoadSystemAbility(int32_t systemAbilityId,
    const sptr<ISystemAbilityLoadCallback> &callback)
{
    if (!SystemAbilityManagerMock::GetMock()) {
        return 0;
    }
    return SystemAbilityManagerMock::GetMock()->LoadSystemAbility(systemAbilityId, callback);
}

int32_t SystemAbilityManager::SubscribeSystemAbility(int32_t systemAbilityId,
    const sptr<SystemAbilityStatusChangeStub> &callback)
{
    if (!SystemAbilityManagerMock::GetMock()) {
        return 0;
    }
    return SystemAbilityManagerMock::GetMock()->SubscribeSystemAbility(systemAbilityId, callback);
}

sptr<IRemoteObject> SystemAbilityManager::GetSystemAbility(int32_t systemAbilityId)
{
    if (!SystemAbilityManagerMock::GetMock()) {
        return nullptr;
    }
    return SystemAbilityManagerMock::GetMock()->GetSystemAbility(systemAbilityId);
}

int32_t SystemAbilityManager::UnloadSystemAbility(int32_t systemAbilityId)
{
    if (!SystemAbilityManagerMock::GetMock()) {
        return 0;
    }
    return SystemAbilityManagerMock::GetMock()->UnloadSystemAbility(systemAbilityId);
}
} // namespace OHOS
