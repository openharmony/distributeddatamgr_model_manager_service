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

#include "last_used_time_store.h"

#include "mms_error_code.h"
#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {

namespace {
const std::string LAST_USED_TIME_FILE_NAME = "mmsModelLastUsed";
const std::string AGING_LAST_SCAN_TIME_KEY = "__META_LAST_AGING_SCAN_TS__";
}

LastUsedTimeStore::LastUsedTimeStore()
    : store_(std::make_unique<PreferenceStore>(LAST_USED_TIME_FILE_NAME))
{
}

LastUsedTimeStore::~LastUsedTimeStore()
{
    Deinit();
}

LastUsedTimeStore &LastUsedTimeStore::GetInstance()
{
    static LastUsedTimeStore instance;
    return instance;
}

int32_t LastUsedTimeStore::Init()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    int32_t ret = store_->Init();
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Last used time store init failed");
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t LastUsedTimeStore::Deinit()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    int32_t ret = store_->Deinit();
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Last used time store deinit failed");
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t LastUsedTimeStore::GetLastUsedTime(const std::string &modelName, int64_t &lastUsedTime, bool &isEmpty)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    lastUsedTime = 0;
    isEmpty = false;
    if (modelName.empty()) {
        MMS_LOGE("GetLastUsedTime failed: modelName is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    // distinguish "no usage record" from a stored timestamp: never treat a
    // missing record as a real zero timestamp
    // NOTE: PreferenceStore::HasKey outputs "exists" (true when the key is
    // present); it must be inverted into "isEmpty", otherwise a present record
    // reads as missing and a missing record falls through as timestamp 0.
    bool hasRecord = false;
    int32_t ret = store_->HasKey(modelName, hasRecord);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    if (!hasRecord) {
        isEmpty = true;
        return static_cast<int32_t>(MMSError::E_OK);
    }
    return store_->GetInt64(modelName, lastUsedTime, 0);
}

int32_t LastUsedTimeStore::SetLastUsedTime(const std::string &modelName, int64_t lastUsedTime)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (modelName.empty()) {
        MMS_LOGE("SetLastUsedTime failed: modelName is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    int32_t ret = store_->PutInt64(modelName, lastUsedTime);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    return store_->FlushSync();
}

int32_t LastUsedTimeStore::GetLastScanTime(int64_t &lastScanTime, bool &isEmpty)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    lastScanTime = 0;
    isEmpty = false;
    // Same inversion as GetLastUsedTime: HasKey outputs "exists", not "isEmpty".
    bool hasRecord = false;
    int32_t ret = store_->HasKey(AGING_LAST_SCAN_TIME_KEY, hasRecord);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    if (!hasRecord) {
        isEmpty = true;
        return static_cast<int32_t>(MMSError::E_OK);
    }
    return store_->GetInt64(AGING_LAST_SCAN_TIME_KEY, lastScanTime, 0);
}

int32_t LastUsedTimeStore::SetLastScanTime(int64_t lastScanTime)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    int32_t ret = store_->PutInt64(AGING_LAST_SCAN_TIME_KEY, lastScanTime);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    return store_->FlushSync();
}

}  // namespace ModelManagerService
}  // namespace OHOS
