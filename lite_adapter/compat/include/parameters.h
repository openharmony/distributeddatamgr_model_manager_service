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

// Bridges the C++ OHOS::system::GetParameter API used by the shared business
// code onto the real liteos_a system-parameter C API provided by init's
// libbegetutil (the lite build compiles parameter.c but not the C++ wrapper).

#ifndef MMS_LITE_PARAMETERS_H
#define MMS_LITE_PARAMETERS_H

#include <cstdint>
#include <string>

#include "parameter.h"

namespace OHOS {
namespace system {

constexpr uint32_t MMS_PARAM_VALUE_MAX_LEN = 128;

inline std::string GetParameter(const std::string &key, const std::string &def)
{
    char value[MMS_PARAM_VALUE_MAX_LEN] = {0};
    int len = ::GetParameter(key.c_str(), def.c_str(), value, sizeof(value));
    if (len > 0) {
        value[sizeof(value) - 1] = '\0';
        return std::string(value);
    }
    return def;
}

inline bool SetParameter(const std::string &key, const std::string &value)
{
    return ::SetParameter(key.c_str(), value.c_str()) == 0;
}

} // namespace system
} // namespace OHOS

#endif // MMS_LITE_PARAMETERS_H
