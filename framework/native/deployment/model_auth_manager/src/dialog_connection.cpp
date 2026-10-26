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

#include "dialog_connection.h"

#include "mms_ffrt.h"
#include "mms_logger.h"
#include "model_auth_manager.h"

namespace OHOS {
namespace ModelManagerService {

static constexpr int32_t DOMAIN = 0x0000;
static constexpr int32_t DISCONNECT_CLEANUP_DELAY = 1;  // 1ms

DialogConnection::DialogConnection(const std::string &reqKey) : reqKey_(reqKey) {}

void DialogConnection::OnAbilityConnectDone(const AppExecFwk::ElementName &element,
    const sptr<IRemoteObject> &remoteObject, int32_t resultCode)
{
    MMS_LOGI("Dialog ability connected for %{public}s, resultCode=%{public}d", reqKey_.c_str(), resultCode);
}

void DialogConnection::OnAbilityDisconnectDone(const AppExecFwk::ElementName &element, int32_t resultCode)
{
    MMS_LOGI("Dialog ability disconnected for %{public}s, resultCode=%{public}d", reqKey_.c_str(), resultCode);
    std::string key = reqKey_;
    MMSTimer::GetInstance().StartTimer("auth_disconnect_" + key, DISCONNECT_CLEANUP_DELAY,
        [key](const std::string &) {
            ModelAuthManager::GetInstance().HandleDialogDisconnected(key);
        });
}

}  // namespace ModelManagerService
}  // namespace OHOS
