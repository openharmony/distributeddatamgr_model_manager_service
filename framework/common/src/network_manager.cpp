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

#include "network_manager.h"

#include "mms_event_subscriber.h"
#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {

namespace {
constexpr int32_t NET_CONN_SUCCESS = 0;
}

NetworkManager &NetworkManager::GetInstance()
{
    static NetworkManager instance;
    return instance;
}

MmsNetState NetworkManager::ConvertCapabilitiesToNetState(
    const std::set<NetManagerStandard::NetBearType> &bearerTypes)
{
    if (bearerTypes.find(NetManagerStandard::BEARER_WIFI) != bearerTypes.end()) {
        return MmsNetState::NET_WIFI;
    }
    if (bearerTypes.find(NetManagerStandard::BEARER_CELLULAR) != bearerTypes.end()) {
        return MmsNetState::NET_CELLULAR;
    }
    return MmsNetState::NET_UNAVAILABLE;
}

MmsNetState NetworkManager::GetNetState()
{
    NetManagerStandard::NetHandle netHandle;
    int32_t ret = NetManagerStandard::NetConnClient::GetInstance().GetDefaultNet(netHandle);
    if (ret != NET_CONN_SUCCESS) {
        MMS_LOGW("GetDefaultNet failed, ret=%{public}d", ret);
        return MmsNetState::NET_UNAVAILABLE;
    }
    NetManagerStandard::NetAllCapabilities netAllCap;
    ret = NetManagerStandard::NetConnClient::GetInstance().GetNetCapabilities(netHandle, netAllCap);
    if (ret != NET_CONN_SUCCESS) {
        MMS_LOGW("GetNetCapabilities failed, ret=%{public}d", ret);
        return MmsNetState::NET_UNAVAILABLE;
    }
    return ConvertCapabilitiesToNetState(netAllCap.bearerTypes_);
}

void NetworkManager::RegisterNetCallback()
{
    bool expected = false;
    if (!isCallbackRegistered_.compare_exchange_strong(expected, true)) {
        return;
    }
    sptr<NetConnCallback> callback = new (std::nothrow) NetConnCallback();
    if (callback == nullptr) {
        MMS_LOGE("NetConnCallback alloc failed");
        isCallbackRegistered_.store(false);
        return;
    }
    int32_t ret = NetManagerStandard::NetConnClient::GetInstance().RegisterNetConnCallback(callback);
    if (ret != NET_CONN_SUCCESS) {
        MMS_LOGE("RegisterNetConnCallback failed, ret=%{public}d", ret);
        isCallbackRegistered_.store(false);
        return;
    }
    MMS_LOGI("RegisterNetConnCallback success");
}

void NetworkManager::ProcessNetworkChange(const MmsNetState &newState)
{
    MmsNetState oldState;
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        oldState = netState_;
        if (oldState == newState) {
            return;
        }
        netState_ = newState;
    }
    MMS_LOGI("Network state changed, old=%{public}d, new=%{public}d",
        static_cast<int32_t>(oldState), static_cast<int32_t>(newState));
    if (newState == MmsNetState::NET_UNAVAILABLE) {
        MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_NETWORK_DISCONNECTED);
    } else {
        MmsCommonEventManager::GetInstance().OnReceiveEventInner(MmsCommonEvent::EVENT_NETWORK_CONNECTED);
    }
}

int32_t NetworkManager::NetConnCallback::NetAvailable(sptr<NetManagerStandard::NetHandle> &netHandle)
{
    (void)netHandle;
    NetworkManager::GetInstance().ProcessNetworkChange(NetworkManager::GetInstance().GetNetState());
    return NET_CONN_SUCCESS;
}

int32_t NetworkManager::NetConnCallback::NetCapabilitiesChange(sptr<NetManagerStandard::NetHandle> &netHandle,
    const sptr<NetManagerStandard::NetAllCapabilities> &netAllCap)
{
    (void)netHandle;
    (void)netAllCap;
    // The changed network may not be the current default network. Always
    // re-evaluate the default network, otherwise a non-default network's
    // capability change corrupts the dedup state and suppresses later real
    // network switch events.
    NetworkManager::GetInstance().ProcessNetworkChange(NetworkManager::GetInstance().GetNetState());
    return NET_CONN_SUCCESS;
}

int32_t NetworkManager::NetConnCallback::NetConnectionPropertiesChange(
    sptr<NetManagerStandard::NetHandle> &netHandle, const sptr<NetManagerStandard::NetLinkInfo> &info)
{
    (void)netHandle;
    (void)info;
    return NET_CONN_SUCCESS;
}

int32_t NetworkManager::NetConnCallback::NetLost(sptr<NetManagerStandard::NetHandle> &netHandle)
{
    (void)netHandle;
    NetworkManager::GetInstance().ProcessNetworkChange(NetworkManager::GetInstance().GetNetState());
    return NET_CONN_SUCCESS;
}

int32_t NetworkManager::NetConnCallback::NetUnavailable()
{
    NetworkManager::GetInstance().ProcessNetworkChange(MmsNetState::NET_UNAVAILABLE);
    return NET_CONN_SUCCESS;
}

int32_t NetworkManager::NetConnCallback::NetBlockStatusChange(sptr<NetManagerStandard::NetHandle> &netHandle,
    bool blocked)
{
    (void)netHandle;
    (void)blocked;
    return NET_CONN_SUCCESS;
}

sptr<IRemoteObject> NetworkManager::NetConnCallback::AsObject()
{
    return nullptr;
}
}  // namespace ModelManagerService
}  // namespace OHOS
