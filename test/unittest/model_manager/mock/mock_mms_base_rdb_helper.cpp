/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.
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

#include <atomic>

#include "auto_clear_switch_testing.h"
#include "mms_base_rdb_helper.h"

namespace OHOS::ModelManagerService {

static std::atomic<AutoClearSwitchState> g_autoClearSwitchForTesting{
    AutoClearSwitchState::QUERY_ERROR};

void ResetAutoClearSwitchForTesting()
{
    g_autoClearSwitchForTesting.store(AutoClearSwitchState::QUERY_ERROR);
}

void SetAutoClearSwitchForTesting(AutoClearSwitchState state)
{
    g_autoClearSwitchForTesting.store(state);
}

MmsBaseRdbHelper &MmsBaseRdbHelper::GetInstance()
{
    static MmsBaseRdbHelper helper;
    return helper;
}

bool MmsBaseRdbHelper::IsAutoClearModelSwitchOn()
{
    switch (g_autoClearSwitchForTesting.load()) {
        case AutoClearSwitchState::ON:
            return true;
        case AutoClearSwitchState::OFF:
        case AutoClearSwitchState::QUERY_ERROR:
        default:
            // query failure is treated as off by the real implementation (EX-1/BR-11)
            return false;
    }
}

} // OHOS::ModelManagerService
