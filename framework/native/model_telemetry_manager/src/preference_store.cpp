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

#include "preference_store.h"

#include "common.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "file_utils.h"
#include "preferences_helper.h"

namespace OHOS {
namespace ModelManagerService {

namespace {
const std::string MMS_TELEMETRY_PREFERENCE_PATH = MMS_SERVICE_BOX_PATH + "/preference_xml/";
}

using namespace OHOS::NativePreferences;

PreferenceStore::PreferenceStore(const std::string &fileName) : fileName_(fileName) {}

int32_t PreferenceStore::Init()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (preference_ != nullptr) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    if (!FileUtils::CreateDirectory(MMS_TELEMETRY_PREFERENCE_PATH, CONFIG_FILE_PERMISSION)) {
        MMS_LOGE("Failed create telemetry preference directory.");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    bool isGskvSupported = false;
    int errCode = 0;
    std::string preferenceFile = FileUtils::NormalizePath(MMS_TELEMETRY_PREFERENCE_PATH + "/" + fileName_);
    Options options(preferenceFile, "", "", isGskvSupported);
    preference_ = PreferencesHelper::GetPreferences(options, errCode);
    if (errCode != OHOS::NativePreferences::E_OK) {
        MMS_LOGE("Init preference %{public}s failed, errCode: %{public}d", fileName_.c_str(), errCode);
        preference_ = nullptr;
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::Deinit()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (preference_ == nullptr) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    if (FlushSync() != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("FlushSync preference %{public}s failed on deinit.", fileName_.c_str());
    }
    std::string preferenceFile = FileUtils::NormalizePath(MMS_TELEMETRY_PREFERENCE_PATH + "/" + fileName_);
    auto errCode = PreferencesHelper::RemovePreferencesFromCache(preferenceFile);
    if (errCode != OHOS::NativePreferences::E_OK) {
        MMS_LOGE("Close preference %{public}s failed, errCode: %{public}d", fileName_.c_str(), errCode);
        preference_ = nullptr;
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    preference_ = nullptr;
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::GetInt64(const std::string &key, int64_t &value, int64_t defaultValue)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    value = defaultValue;
    MMS_CHECK_RETURN_LOGE(preference_ != nullptr, static_cast<int32_t>(MMSError::E_FAULT), "preference_ is nullptr");
    if (key.empty()) {
        MMS_LOGE("The key is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    value = preference_->GetLong(key, defaultValue);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::PutInt64(const std::string &key, int64_t value)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    MMS_CHECK_RETURN_LOGE(preference_ != nullptr, static_cast<int32_t>(MMSError::E_FAULT), "preference_ is nullptr");
    if (key.empty()) {
        MMS_LOGE("The key is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    auto ret = preference_->PutLong(key, value);
    if (ret != OHOS::NativePreferences::E_OK) {
        MMS_LOGE("PutLong %{public}s failed, errCode: %{public}d", key.c_str(), ret);
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::GetString(const std::string &key, std::string &value, const std::string &defaultValue)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    value = defaultValue;
    MMS_CHECK_RETURN_LOGE(preference_ != nullptr, static_cast<int32_t>(MMSError::E_FAULT), "preference_ is nullptr");
    if (key.empty()) {
        MMS_LOGE("The key is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    value = preference_->GetString(key, defaultValue);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::PutString(const std::string &key, const std::string &value)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    MMS_CHECK_RETURN_LOGE(preference_ != nullptr, static_cast<int32_t>(MMSError::E_FAULT), "preference_ is nullptr");
    if (key.empty()) {
        MMS_LOGE("The key is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    auto ret = preference_->PutString(key, value);
    if (ret != OHOS::NativePreferences::E_OK) {
        MMS_LOGE("PutString %{public}s failed, errCode: %{public}d", key.c_str(), ret);
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::HasKey(const std::string &key, bool &exists)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    exists = false;
    MMS_CHECK_RETURN_LOGE(preference_ != nullptr, static_cast<int32_t>(MMSError::E_FAULT), "preference_ is nullptr");
    if (key.empty()) {
        MMS_LOGE("The key is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    exists = preference_->HasKey(key);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::Delete(const std::string &key)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    MMS_CHECK_RETURN_LOGE(preference_ != nullptr, static_cast<int32_t>(MMSError::E_FAULT), "preference_ is nullptr");
    if (key.empty()) {
        MMS_LOGE("The key is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    auto ret = preference_->Delete(key);
    if (ret != OHOS::NativePreferences::E_OK) {
        MMS_LOGE("Delete %{public}s failed, errCode: %{public}d", key.c_str(), ret);
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::GetAllKeys(std::vector<std::string> &keys)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    keys.clear();
    MMS_CHECK_RETURN_LOGE(preference_ != nullptr, static_cast<int32_t>(MMSError::E_FAULT), "preference_ is nullptr");
    auto allEntries = preference_->GetAll();
    keys.reserve(allEntries.size());
    for (const auto &entry : allEntries) {
        keys.push_back(entry.first);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::FlushSync()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    MMS_CHECK_RETURN_LOGE(preference_ != nullptr, static_cast<int32_t>(MMSError::E_FAULT), "preference_ is nullptr");
    auto errCode = preference_->FlushSync();
    if (errCode != OHOS::NativePreferences::E_OK) {
        MMS_LOGE("Preference %{public}s flush failed, errCode: %{public}d", fileName_.c_str(), errCode);
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

}  // namespace ModelManagerService
}  // namespace OHOS
