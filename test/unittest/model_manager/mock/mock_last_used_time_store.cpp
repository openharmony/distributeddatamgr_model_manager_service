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

#include "last_used_time_store.h"

#include "mms_error_code.h"

namespace OHOS {
namespace ModelManagerService {

std::map<std::string, int64_t> LastUsedTimeStore::lastUsedMap_;
int32_t LastUsedTimeStore::lastUsedErrorOverride_ = static_cast<int32_t>(MMSError::E_OK);
int64_t LastUsedTimeStore::lastScanTime_ = 0;
bool LastUsedTimeStore::lastScanEmpty_ = true;
int32_t LastUsedTimeStore::lastScanErrorOverride_ = static_cast<int32_t>(MMSError::E_OK);
int32_t LastUsedTimeStore::setScanErrorOverride_ = static_cast<int32_t>(MMSError::E_OK);

LastUsedTimeStore &LastUsedTimeStore::GetInstance()
{
    static LastUsedTimeStore instance;
    return instance;
}

void LastUsedTimeStore::ResetForTesting()
{
    lastUsedMap_.clear();
    lastUsedErrorOverride_ = static_cast<int32_t>(MMSError::E_OK);
    lastScanTime_ = 0;
    lastScanEmpty_ = true;
    lastScanErrorOverride_ = static_cast<int32_t>(MMSError::E_OK);
    setScanErrorOverride_ = static_cast<int32_t>(MMSError::E_OK);
}

int32_t LastUsedTimeStore::Init()
{
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t LastUsedTimeStore::Deinit()
{
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t LastUsedTimeStore::GetLastUsedTime(const std::string &modelName, int64_t &lastUsedTime, bool &isEmpty)
{
    lastUsedTime = 0;
    isEmpty = false;
    if (lastUsedErrorOverride_ != static_cast<int32_t>(MMSError::E_OK)) {
        return lastUsedErrorOverride_;
    }
    auto it = lastUsedMap_.find(modelName);
    if (it == lastUsedMap_.end()) {
        // no usage record: empty, never treated as a zero timestamp
        isEmpty = true;
        return static_cast<int32_t>(MMSError::E_OK);
    }
    lastUsedTime = it->second;
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t LastUsedTimeStore::SetLastUsedTime(const std::string &modelName, int64_t lastUsedTime)
{
    lastUsedMap_[modelName] = lastUsedTime;
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t LastUsedTimeStore::GetLastScanTime(int64_t &lastScanTime, bool &isEmpty)
{
    lastScanTime = 0;
    isEmpty = false;
    if (lastScanErrorOverride_ != static_cast<int32_t>(MMSError::E_OK)) {
        return lastScanErrorOverride_;
    }
    if (lastScanEmpty_) {
        isEmpty = true;
        return static_cast<int32_t>(MMSError::E_OK);
    }
    lastScanTime = lastScanTime_;
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t LastUsedTimeStore::SetLastScanTime(int64_t lastScanTime)
{
    if (setScanErrorOverride_ != static_cast<int32_t>(MMSError::E_OK)) {
        return setScanErrorOverride_;
    }
    lastScanTime_ = lastScanTime;
    lastScanEmpty_ = false;
    return static_cast<int32_t>(MMSError::E_OK);
}

}  // namespace ModelManagerService
}  // namespace OHOS
