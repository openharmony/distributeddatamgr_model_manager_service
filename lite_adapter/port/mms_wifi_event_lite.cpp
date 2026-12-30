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

// Registers a real Wi-Fi SDK connection-state callback on liteos_a. The
// business download manager subscribes to MmsCommonEvent WIFI events; this
// adapter forwards the IWifiDeviceCallBack::OnWifiConnectionChanged callback
// from the Wi-Fi service to MmsCommonEventManager::NotifyWifiState.

#include <memory>
#include <vector>

#include "wifi_device.h"
#include "i_wifi_device_callback.h"
#include "wifi_errcode.h"
#include "wifi_linked_info.h"

#include "mms_event_subscriber.h"
#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
constexpr int32_t MMS_WIFI_DEVICE_ABILITY_ID = 1120;

class MmsWifiConnectionCallback : public Wifi::IWifiDeviceCallBack {
public:
    void OnWifiConnectionChanged(int state, const Wifi::WifiLinkedInfo &info) override
    {
        (void)info;
        // The Wi-Fi service reports ConnState values; the C kit enumerator WIFI_CONNECTED
        // has another value and does not identify a connected link.
        bool connected = (state == static_cast<int>(Wifi::ConnState::CONNECTED));
        MMS_LOGI("Wi-Fi connection state changed, state=%{public}d connected=%{public}d", state,
                 connected ? 1 : 0);
        MmsCommonEventManager::GetInstance().NotifyWifiState(connected);
    }
};

std::shared_ptr<MmsWifiConnectionCallback> g_callback;
bool g_registered = false;
} // namespace

// Called from the lite service entry during core initialization.
void MmsRegisterWifiEventListener()
{
    if (g_registered) {
        return;
    }
    auto wifiMgr = Wifi::WifiDevice::GetInstance(MMS_WIFI_DEVICE_ABILITY_ID);
    if (wifiMgr == nullptr) {
        MMS_LOGE("Cannot register Wi-Fi listener: WifiDevice instance is null");
        return;
    }
    g_callback = std::make_shared<MmsWifiConnectionCallback>();
    // Empty event list subscribes to all device events on lite.
    std::vector<std::string> events;
    Wifi::ErrCode rc = wifiMgr->RegisterCallBack(g_callback, events);
    if (rc != Wifi::WIFI_OPT_SUCCESS) {
        MMS_LOGE("RegisterCallBack failed rc=%{public}d", rc);
        g_callback = nullptr;
        return;
    }
    g_registered = true;
    MMS_LOGI("Wi-Fi connection event listener registered");
}

} // namespace ModelManagerService
} // namespace OHOS
