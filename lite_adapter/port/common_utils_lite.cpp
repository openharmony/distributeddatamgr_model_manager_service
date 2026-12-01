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

// Lite implementation of CommonUtils. Connectivity is queried through the
// Wi-Fi SDK (the lite wifi_sdk target, which is itself built on
// samgr_lite/ipc_single), the same OHOS::Wifi::WifiDevice API used on L2.
// There is no user-facing "auto download on Wi-Fi" switch on lite.

#include "common_utils.h"

#include "wifi_device.h"

#include "mms_error_code.h"
#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
// Mirrors WIFI_DEVICE_ABILITY_ID (1120) from the Wi-Fi define.h, which is a
// framework-internal header not exported to the lite SDK.
constexpr int32_t MMS_WIFI_DEVICE_ABILITY_ID = 1120;
} // namespace

void CommonUtils::InitDataValue()
{
    // No DataShare settings on lite.
}

// The switch is not queried on lite; keep the symbol (declared in the shared
// header) and always report enabled so generic code links and never blocks.
bool CommonUtils::IsWlanAutoSwitchOn()
{
    return true;
}

bool CommonUtils::IsWifiConnected()
{
    auto wifiMgr = OHOS::Wifi::WifiDevice::GetInstance(MMS_WIFI_DEVICE_ABILITY_ID);
    if (wifiMgr == nullptr) {
        MMS_LOGE("Wifi instance is null");
        return false;
    }
    bool isWifiConnected = false;
    wifiMgr->IsConnected(isWifiConnected);
    return isWifiConnected;
}

// On lite this checks connectivity only; there is no WLAN auto-switch.
int32_t CommonUtils::CheckWlanState()
{
    if (!IsWifiConnected()) {
        MMS_LOGE("Wifi is not connected");
        return static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

} // namespace ModelManagerService
} // namespace OHOS
