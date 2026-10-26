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

#ifndef AUTH_RESULT_CALLBACK_H
#define AUTH_RESULT_CALLBACK_H

#include "auth_result_callback_stub.h"

namespace OHOS {
namespace ModelManagerService {

class AuthResultCallback : public AuthResultCallbackStub {
public:
    explicit AuthResultCallback(const std::string &reqKey) : AuthResultCallbackStub(), reqKey_(reqKey) {}
    ~AuthResultCallback() override = default;

    int32_t NotifyAuthResult(const std::string &modelName,
                             int32_t authResult,
                             int32_t screenControl) override;

private:
    std::string reqKey_;
};

}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // AUTH_RESULT_CALLBACK_H
