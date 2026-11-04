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

#ifndef CLOUD_CONFIG_MANAGER_H
#define CLOUD_CONFIG_MANAGER_H

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "model_config_manager.h"

namespace OHOS {
namespace ModelManagerService {

// Parsed model version. Independent of the 10-digit (3 major + 7 minor)
// numeric rule of the ROM/OTA implementation. "v0_0" means not installed.
struct ModelVersion {
    int32_t major = 0;
    int32_t minor = 0;
    bool valid = false;
};

// Parses a "v<major>_<minor>" string (case-insensitive leading 'v').
ModelVersion ParseModelVersion(const std::string &version);

// Serializes a version to the canonical "v<major>_<minor>" string.
std::string FormatModelVersion(int32_t major, int32_t minor);

// Latest version (largest major, then largest minor) among the inputs.
ModelVersion GetLatestVersion(const std::vector<std::string> &versions);

// Latest published minor for a given major, or invalid when not present.
ModelVersion GetLatestVersionForMajor(const std::vector<std::string> &versions, int32_t major);

// True when a strictly newer minor exists in the same major.
bool IsSameMajorUpdate(const ModelVersion &installed, const std::vector<std::string> &versions);

// Fetches support_models.json, merges it into the local install list
// (preserving installVersion) and schedules a daily refresh. All network
// access requires Wi-Fi.
class CloudConfigManager {
public:
    static CloudConfigManager &GetInstance();

    // Called once during service init on a background thread. forceRefresh is
    // set when the local install list is missing/empty.
    void RequestRefresh(bool forceRefresh);

    // Registers the EVENT_WIFI_CONNECTED handler so a support-list fetch that
    // was deferred because Wi-Fi was off is retried as soon as Wi-Fi connects.
    void RegisterWifiObserver();

    // Parses a support list body and merges it into ModelConfigManager;
    // returns the newly added model names via newModels.
    int32_t MergeSupportList(const std::string &body, std::vector<std::string> &newModels);

private:
    CloudConfigManager() = default;
    ~CloudConfigManager() = default;
    CloudConfigManager &operator=(const CloudConfigManager &) = delete;
    CloudConfigManager(const CloudConfigManager &) = delete;

    void Refresh(bool forceRefresh);
    bool BeginRefresh();
    bool ShouldFetch(bool forceRefresh) const;
    void FinishRefresh(bool success);
    bool IsRefreshDue() const;
    void ScheduleNext();

    std::mutex refreshMutex_;
    bool refreshing_ = false;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // CLOUD_CONFIG_MANAGER_H
