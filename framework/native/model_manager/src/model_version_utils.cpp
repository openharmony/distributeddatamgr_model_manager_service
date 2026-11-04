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

#include "cloud_config_manager.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>

namespace OHOS {
namespace ModelManagerService {

namespace {
// Shortest canonical version is "v0_0": leading tag + underscore + one major digit.
constexpr size_t MIN_VERSION_LENGTH = 3;
const char VERSION_TAG_LOWER = 'v';
const char VERSION_TAG_UPPER = 'V';
}  // namespace

ModelVersion ParseModelVersion(const std::string &version)
{
    ModelVersion result;
    std::string s = version;
    if (s.size() < MIN_VERSION_LENGTH ||
        (s[0] != VERSION_TAG_LOWER && s[0] != VERSION_TAG_UPPER)) {
        return result;
    }
    size_t sep = s.find('_', 1);
    if (sep == std::string::npos) {
        return result;
    }
    std::string majorStr = s.substr(1, sep - 1);
    std::string minorStr = s.substr(sep + 1);
    if (majorStr.empty() || minorStr.empty()) {
        return result;
    }
    auto allDigits = [](const std::string &str) {
        return std::all_of(str.begin(), str.end(), ::isdigit);
    };
    if (!allDigits(majorStr) || !allDigits(minorStr)) {
        return result;
    }
    result.major = std::atoi(majorStr.c_str());
    result.minor = std::atoi(minorStr.c_str());
    result.valid = true;
    return result;
}

std::string FormatModelVersion(int32_t major, int32_t minor)
{
    return "v" + std::to_string(major) + "_" + std::to_string(minor);
}

ModelVersion GetLatestVersion(const std::vector<std::string> &versions)
{
    ModelVersion best;
    for (const auto &s : versions) {
        ModelVersion v = ParseModelVersion(s);
        if (!v.valid) {
            continue;
        }
        if (!best.valid || v.major > best.major || (v.major == best.major && v.minor > best.minor)) {
            best = v;
        }
    }
    return best;
}

ModelVersion GetLatestVersionForMajor(const std::vector<std::string> &versions, int32_t major)
{
    ModelVersion best;
    for (const auto &s : versions) {
        ModelVersion v = ParseModelVersion(s);
        if (!v.valid || v.major != major) {
            continue;
        }
        if (!best.valid || v.minor > best.minor) {
            best = v;
        }
    }
    return best;
}

bool IsSameMajorUpdate(const ModelVersion &installed, const std::vector<std::string> &versions)
{
    if (!installed.valid) {
        return false;
    }
    ModelVersion latest = GetLatestVersionForMajor(versions, installed.major);
    return latest.valid && latest.minor > installed.minor;
}

}  // namespace ModelManagerService
}  // namespace OHOS
