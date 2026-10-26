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

#include "samgr_utils.h"

#include "mms_error_code.h"
#include "mms_logger.h"
#include "if_system_ability_manager.h"
#include "iservice_registry.h"


namespace OHOS {
namespace ModelManagerService {

int32_t SamgrUtils::LoadSystemAbility(int32_t systemAbilityId,
    const sptr<SystemAbilityLoadCallbackStub> &callback)
{
    sptr<ISystemAbilityManager> samgr = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
    if (samgr == nullptr) {
        MMS_LOGE("Get SystemAbilityManager failed.");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }

    int32_t ret = samgr->LoadSystemAbility(systemAbilityId, callback);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to Load systemAbility ret code: %{public}d.", ret);
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

sptr<IRemoteObject> SamgrUtils::CheckSystemAbility(int32_t systemAbilityId)
{
    sptr<ISystemAbilityManager> samgr = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
    if (samgr == nullptr) {
        MMS_LOGE("Get SystemAbilityManager failed.");
        return nullptr;
    }
    return samgr->CheckSystemAbility(systemAbilityId);
}

int32_t SamgrUtils::SubscribeSystemAbility(int32_t systemAbilityId,
    const sptr<SystemAbilityStatusChangeStub> &callback)
{
    sptr<ISystemAbilityManager> samgr = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
    if (samgr == nullptr) {
        MMS_LOGE("Get SystemAbilityManager failed.");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    int32_t ret = samgr->SubscribeSystemAbility(systemAbilityId, callback);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("SubscribeSystemAbility mms failed ret:%{public}d", ret);
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

sptr<IRemoteObject> SamgrUtils::GetSystemAbility(int32_t systemAbilityId)
{
    sptr<ISystemAbilityManager> samgr = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
    if (samgr == nullptr) {
        MMS_LOGE("Get SystemAbilityManager failed.");
        return nullptr;
    }
    return samgr->GetSystemAbility(systemAbilityId);
}
}  // namespace ModelManagerService
}  // namespace OHOS
