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
#include "wifi_device.h"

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

bool CommonUtils::IsWifiConnected()
{
    auto wifiMgr = OHOS::Wifi::WifiDevice::GetInstance(WIFI_DEVICE_ABILITY_ID);
    MMS_CHECK_RETURN_LOGE(wifiMgr, false, "Wifi instance is null");

    bool isWifiConnected = false;
    wifiMgr->IsConnected(isWifiConnected);
    return isWifiConnected;
}

int32_t CommonUtils::CheckWlanState()
{
    if (!IsWifiConnected()) {
        MMS_LOGE("Wifi is not connected");
        return static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE);
    }
    MMS_CHECK_RETURN_LOGE(IsWlanAutoSwitchOn(), static_cast<int32_t>(MMSError::E_WLAN_SWITCH_CLOSE),
        "WLAN auto download switch is closed");
    return static_cast<int32_t>(MMSError::E_OK);
}
}  // namespace ModelManagerService
}  // namespace OHOS
