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

#include "model_version_utils.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>
#include <vector>

namespace OHOS {
namespace ModelManagerService {

namespace {
// Shortest canonical version is "v0.0.0": leading tag + three single digits +
// two separators.
constexpr size_t MIN_VERSION_LENGTH = 4;
constexpr int32_t VERSION_PART_MIN_COUNT = 2;
constexpr int32_t VERSION_PART_MAX_COUNT = 3;
// Index of the patch component inside a three-part version body.
constexpr size_t PATCH_PART_INDEX = 2;
const char VERSION_TAG_LOWER = 'v';
const char VERSION_TAG_UPPER = 'V';
const char SEPARATOR_DOT = '.';
const char SEPARATOR_UNDERSCORE = '_';

// Parses one non-negative decimal component.
bool ParsePart(const std::string &part, int32_t &value)
{
    if (part.empty() || !std::all_of(part.begin(), part.end(), ::isdigit)) {
        return false;
    }
    value = std::atoi(part.c_str());
    return true;
}
}  // namespace

ModelVersion ParseModelVersion(const std::string &version)
{
    ModelVersion result;
    std::string s = version;
    if (s.size() < MIN_VERSION_LENGTH ||
        (s[0] != VERSION_TAG_LOWER && s[0] != VERSION_TAG_UPPER)) {
        return result;
    }
    // Canonical spelling uses dots; the install-directory spelling uses
    // underscores. Accept either, but not a mix within one string.
    char separator = SEPARATOR_DOT;
    if (s.find(SEPARATOR_DOT, 1) == std::string::npos) {
        separator = SEPARATOR_UNDERSCORE;
    }
    std::string body = s.substr(1);
    std::vector<std::string> parts;
    size_t start = 0;
    // Bounded split: each iteration advances start past one separator, so the
    // loop terminates even for pathological input.
    while (start <= body.size()) {
        size_t pos = body.find(separator, start);
        parts.push_back(body.substr(start, pos == std::string::npos ? std::string::npos : pos - start));
        if (pos == std::string::npos) {
            break;
        }
        start = pos + 1;
    }
    // Accept the canonical "v<major>.<minor>.<patch>" and the shorter
    // "v<major>.<minor>" (patch defaults to 0); the underscore install-directory
    // spelling is accepted too. Separators must not be mixed within one string.
    if (parts.size() < VERSION_PART_MIN_COUNT || parts.size() > VERSION_PART_MAX_COUNT ||
        !ParsePart(parts[0], result.major) ||
        !ParsePart(parts[1], result.minor)) {
        return ModelVersion();
    }
    result.patch = 0;
    if (parts.size() == VERSION_PART_MAX_COUNT && !ParsePart(parts[PATCH_PART_INDEX], result.patch)) {
        return ModelVersion();
    }
    result.valid = true;
    return result;
}

std::string FormatModelVersion(int32_t major, int32_t minor, int32_t patch)
{
    return "v" + std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
}

std::string FormatModelVersionDir(int32_t major, int32_t minor, int32_t patch)
{
    return "v" + std::to_string(major) + "_" + std::to_string(minor) + "_" + std::to_string(patch);
}

ModelVersion GetLatestVersion(const std::vector<std::string> &versions)
{
    ModelVersion best;
    for (const auto &s : versions) {
        ModelVersion v = ParseModelVersion(s);
        if (!v.valid) {
            continue;
        }
        if (!best.valid || v.major > best.major ||
            (v.major == best.major &&
             (v.minor > best.minor || (v.minor == best.minor && v.patch > best.patch)))) {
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
        if (!best.valid || v.minor > best.minor ||
            (v.minor == best.minor && v.patch > best.patch)) {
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
    return latest.valid && (latest.minor > installed.minor ||
        (latest.minor == installed.minor && latest.patch > installed.patch));
}

}  // namespace ModelManagerService
}  // namespace OHOS
