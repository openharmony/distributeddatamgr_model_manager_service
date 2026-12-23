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

#ifndef MMS_LAST_USED_TIME_STORE_H
#define MMS_LAST_USED_TIME_STORE_H

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#include "preference_store.h"

namespace OHOS {
namespace ModelManagerService {

// Stores per-model last-used timestamps (milliseconds since epoch) in a
// dedicated preference file. Callers distinguish "no usage record yet"
// (isEmpty=true) from a stored timestamp via the isEmpty out-param; a missing
// record is never created or refreshed by reads.
//
// The same file also holds the last successful aging scan time under the
// reserved key __META_LAST_AGING_SCAN_TS__ (double-underscore all-caps, never
// a valid model name), so no separate store class is needed for this single
// metadata field.
class LastUsedTimeStore {
public:
    static LastUsedTimeStore &GetInstance();

    int32_t Init();
    int32_t Deinit();
    int32_t GetLastUsedTime(const std::string &modelName, int64_t &lastUsedTime, bool &isEmpty);
    // Compatibility overload for telemetry callers: lastUsedTime is set to 0
    // when no usage record exists.
    int32_t GetLastUsedTime(const std::string &modelName, int64_t &lastUsedTime)
    {
        bool isEmpty = true;
        int32_t ret = GetLastUsedTime(modelName, lastUsedTime, isEmpty);
        if (ret == 0 && isEmpty) {
            lastUsedTime = 0;
        }
        return ret;
    }
    int32_t SetLastUsedTime(const std::string &modelName, int64_t lastUsedTime);
    // last successful aging scan time, stored under the reserved key above
    int32_t GetLastScanTime(int64_t &lastScanTime, bool &isEmpty);
    int32_t SetLastScanTime(int64_t lastScanTime);

private:
    LastUsedTimeStore();
    ~LastUsedTimeStore();
    LastUsedTimeStore(const LastUsedTimeStore &) = delete;
    LastUsedTimeStore &operator=(const LastUsedTimeStore &) = delete;
    LastUsedTimeStore(LastUsedTimeStore &&) = delete;
    LastUsedTimeStore &operator=(LastUsedTimeStore &&) = delete;

    std::unique_ptr<PreferenceStore> store_;
    std::recursive_mutex mutex_;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_LAST_USED_TIME_STORE_H
