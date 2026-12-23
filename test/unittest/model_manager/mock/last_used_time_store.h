/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.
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

#ifndef MMS_LAST_USED_TIME_STORE_H
#define MMS_LAST_USED_TIME_STORE_H

#include <cstdint>
#include <map>
#include <string>

namespace OHOS {
namespace ModelManagerService {
// Test-only shadow of LastUsedTimeStore: in-memory map instead of the
// preference file, with a static test control panel for error injection.
class LastUsedTimeStore {
public:
    static LastUsedTimeStore &GetInstance();

    int32_t Init();
    int32_t Deinit();
    int32_t GetLastUsedTime(const std::string &modelName, int64_t &lastUsedTime, bool &isEmpty);
    int32_t SetLastUsedTime(const std::string &modelName, int64_t lastUsedTime);
    int32_t GetLastScanTime(int64_t &lastScanTime, bool &isEmpty);
    int32_t SetLastScanTime(int64_t lastScanTime);

    // ---- test control panel ----
    static void ResetForTesting();
    static std::map<std::string, int64_t> lastUsedMap_;
    static int32_t lastUsedErrorOverride_;
    static int64_t lastScanTime_;
    static bool lastScanEmpty_;
    static int32_t lastScanErrorOverride_;
    static int32_t setScanErrorOverride_;
};
}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_LAST_USED_TIME_STORE_H
