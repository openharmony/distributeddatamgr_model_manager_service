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

#ifndef MODEL_VERSION_UTILS_H
#define MODEL_VERSION_UTILS_H

#include <string>
#include <vector>

namespace OHOS {
namespace ModelManagerService {

// Parsed model version. Independent of the 10-digit (3 major + 7 minor)
// numeric rule of the ROM/OTA implementation. "v0.0.0" means not installed.
struct ModelVersion {
    int32_t major = 0;
    int32_t minor = 0;
    int32_t patch = 0;
    bool valid = false;
};

// Parses a canonical "v<major>.<minor>.<patch>" string (case-insensitive
// leading 'v'). The shorter "v<major>.<minor>" is accepted too (patch defaults
// to 0), as is the legacy underscore/path spelling.
ModelVersion ParseModelVersion(const std::string &version);

// Serializes a version to the canonical "v<major>.<minor>.<patch>" string.
std::string FormatModelVersion(int32_t major, int32_t minor, int32_t patch = 0);

// Serializes a version to its install-directory spelling, replacing every '.'
// of the canonical form with '_' (e.g. "v1.2.0" -> "v1_2_0").
std::string FormatModelVersionDir(int32_t major, int32_t minor, int32_t patch = 0);

// Latest version (largest major, then largest minor) among the inputs.
ModelVersion GetLatestVersion(const std::vector<std::string> &versions);

// Latest published minor for a given major, or invalid when not present.
ModelVersion GetLatestVersionForMajor(const std::vector<std::string> &versions, int32_t major);

// True when a strictly newer minor exists in the same major.
bool IsSameMajorUpdate(const ModelVersion &installed, const std::vector<std::string> &versions);

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MODEL_VERSION_UTILS_H
