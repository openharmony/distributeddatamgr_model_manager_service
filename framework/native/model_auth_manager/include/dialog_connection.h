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

#ifndef MMS_DIALOG_CONNECTION_H
#define MMS_DIALOG_CONNECTION_H

#include <string>

#include "ability_connect_callback_stub.h"

namespace OHOS {
namespace ModelManagerService {

class DialogConnection : public AAFwk::AbilityConnectionStub {
public:
    explicit DialogConnection(const std::string &reqKey);
    DialogConnection(const DialogConnection &) = delete;
    DialogConnection &operator=(const DialogConnection &) = delete;
    ~DialogConnection() override = default;

    void OnAbilityConnectDone(const AppExecFwk::ElementName &element,
        const sptr<IRemoteObject> &remoteObject, int32_t resultCode) override;
    void OnAbilityDisconnectDone(const AppExecFwk::ElementName &element, int32_t resultCode) override;

private:
    std::string reqKey_;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_DIALOG_CONNECTION_H
