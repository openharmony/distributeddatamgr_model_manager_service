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

#ifndef AUTO_CLEAR_SWITCH_TESTING_H
#define AUTO_CLEAR_SWITCH_TESTING_H

namespace OHOS {
namespace ModelManagerService {

// Tri-state used by the test mock of MmsBaseRdbHelper::IsAutoClearModelSwitchOn.
enum class AutoClearSwitchState {
    ON,
    OFF,
    QUERY_ERROR,
};

// Test hooks backed by the mock implementation in mock_mms_base_rdb_helper.cpp.
void ResetAutoClearSwitchForTesting();
void SetAutoClearSwitchForTesting(AutoClearSwitchState state);

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // AUTO_CLEAR_SWITCH_TESTING_H
