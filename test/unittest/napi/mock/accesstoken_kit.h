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

// Minimal stand-in for the access token kit used by the NAPI unit tests.
// The permission verification result is fully controlled by the test via granted_.

#ifndef MMS_TEST_MOCK_ACCESSTOKEN_KIT_H
#define MMS_TEST_MOCK_ACCESSTOKEN_KIT_H

#include <string>

namespace OHOS {
namespace Security {
namespace AccessToken {
typedef enum TypePermissionState {
    PERMISSION_DENIED = -1,
    PERMISSION_GRANTED = 0,
} PermissionState;

typedef unsigned int AccessTokenID;

class AccessTokenKit {
public:
    static int VerifyAccessToken(AccessTokenID tokenID, const std::string &permissionName)
    {
        (void)tokenID;
        (void)permissionName;
        return granted_ ? PERMISSION_GRANTED : PERMISSION_DENIED;
    }

    inline static bool granted_ = false;
};
} // namespace AccessToken
} // namespace Security
} // namespace OHOS

#endif // MMS_TEST_MOCK_ACCESSTOKEN_KIT_H
