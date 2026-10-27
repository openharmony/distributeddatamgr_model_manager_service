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

#ifndef MMS_SAMGR_UTILS_H
#define MMS_SAMGR_UTILS_H

#include <string>
#include <sys/stat.h>
#include "system_ability_status_change_stub.h"
#include "system_ability_load_callback_stub.h"

namespace OHOS {
namespace ModelManagerService {
class SamgrUtils {
public:
    static int32_t LoadSystemAbility(int32_t systemAbilityId, const sptr<SystemAbilityLoadCallbackStub> &callback);
    static sptr<IRemoteObject> CheckSystemAbility(int32_t systemAbilityId);
    static int32_t SubscribeSystemAbility(int32_t systemAbilityId, const sptr<SystemAbilityStatusChangeStub> &callback);
    static sptr<IRemoteObject> GetSystemAbility(int32_t systemAbilityId);

private:
    SamgrUtils() = delete;
    ~SamgrUtils() = delete;
};
}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // MMS_SAMGR_UTILS_H