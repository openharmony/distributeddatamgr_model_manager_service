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

// Minimal stand-in for init's parameters.h used by the NAPI unit tests.
// The device type returned by OHOS::system::GetParameter is fully controlled
// by the test through deviceType_ (defaults to a supported form factor so the
// 801 gate stays open for tests that exercise other error paths).

#ifndef MMS_TEST_MOCK_PARAMETERS_H
#define MMS_TEST_MOCK_PARAMETERS_H

#include <string>

namespace OHOS {
namespace system {
// Test-controlled stand-in for the const.product.devicetype system parameter.
inline std::string deviceType_ = "phone";

inline std::string GetParameter(const char *key, const std::string &def)
{
    (void)key;
    return deviceType_.empty() ? def : deviceType_;
}
} // namespace system
} // namespace OHOS

#endif // MMS_TEST_MOCK_PARAMETERS_H
