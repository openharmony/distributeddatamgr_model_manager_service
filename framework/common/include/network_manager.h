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

#ifndef MMS_NETWORK_MANAGER_H
#define MMS_NETWORK_MANAGER_H

#include <atomic>
#include <mutex>
#include <set>
#include "net_all_capabilities.h"
#include "net_conn_client.h"
#include "net_handle.h"
#include "proxy/i_net_conn_callback.h"

namespace OHOS {
namespace ModelManagerService {

enum class MmsNetState {
    NET_UNAVAILABLE = 0,
    NET_WIFI,
    NET_CELLULAR,
};

// NOTE: the per-model download network policy enum NetworkType lives in
// interfaces/adapter/model_download_types.h and must not be redefined here.

class NetworkManager {
public:
    static NetworkManager &GetInstance();

    // Query current default network state, based on netmanager capabilities.
    MmsNetState GetNetState();

    // Register netmanager connection callbacks, idempotent.
    void RegisterNetCallback();

private:
    NetworkManager() = default;
    ~NetworkManager() = default;

    class NetConnCallback : public NetManagerStandard::INetConnCallback {
    public:
        NetConnCallback() = default;
        ~NetConnCallback() override = default;

        int32_t NetAvailable(sptr<NetManagerStandard::NetHandle> &netHandle) override;
        int32_t NetCapabilitiesChange(sptr<NetManagerStandard::NetHandle> &netHandle,
            const sptr<NetManagerStandard::NetAllCapabilities> &netAllCap) override;
        int32_t NetConnectionPropertiesChange(sptr<NetManagerStandard::NetHandle> &netHandle,
            const sptr<NetManagerStandard::NetLinkInfo> &info) override;
        int32_t NetLost(sptr<NetManagerStandard::NetHandle> &netHandle) override;
        int32_t NetUnavailable() override;
        int32_t NetBlockStatusChange(sptr<NetManagerStandard::NetHandle> &netHandle, bool blocked) override;
        sptr<IRemoteObject> AsObject() override;
    };

    void ProcessNetworkChange(const MmsNetState &newState);
    static MmsNetState ConvertCapabilitiesToNetState(
        const std::set<NetManagerStandard::NetBearType> &bearerTypes);

    std::atomic<bool> isCallbackRegistered_ = false;
    std::mutex stateMutex_;
    MmsNetState netState_ = MmsNetState::NET_UNAVAILABLE;
};
}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // MMS_NETWORK_MANAGER_H
