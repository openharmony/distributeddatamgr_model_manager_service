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

#include "common_utils.h"

#include "mms_base_rdb_helper.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "network_manager.h"

namespace OHOS {
namespace ModelManagerService {

void CommonUtils::InitDataValue()
{
    MmsBaseRdbHelper::GetInstance().LoadDataValue();
}

bool CommonUtils::IsWlanAutoSwitchOn()
{
    return MmsBaseRdbHelper::GetInstance().IsWlanAutoSwitchOn();
}

int32_t CommonUtils::CheckNetworkState(NetworkType configType)
{
    MmsNetState netState = NetworkManager::GetInstance().GetNetState();
    if (configType != NetworkType::NETWORK_WIFI_AND_CELLULAR) {
        // NETWORK_ONLY_WIFI / NETWORK_ONLY_WIFI_AUTH: both require a real Wi-Fi
        // connection; only the config-driven type is gated by the auto-download
        // switch.
        if (netState != MmsNetState::NET_WIFI) {
            MMS_LOGE("Wifi is not connected for %{public}d task, netState=%{public}d",
                      static_cast<int32_t>(configType), static_cast<int32_t>(netState));
            return static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE);
        }
        if (configType == NetworkType::NETWORK_ONLY_WIFI) {
            MMS_CHECK_RETURN_LOGE(IsWlanAutoSwitchOn(), static_cast<int32_t>(MMSError::E_WLAN_SWITCH_CLOSE),
                "WLAN auto download switch is closed");
        }
        return static_cast<int32_t>(MMSError::E_OK);
    }
    // NETWORK_WIFI_AND_CELLULAR: both wifi and cellular are acceptable.
    if (netState == MmsNetState::NET_UNAVAILABLE) {
        MMS_LOGE("No network available for task, netState=%{public}d", static_cast<int32_t>(netState));
        return static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}
}  // namespace ModelManagerService
}  // namespace OHOS
