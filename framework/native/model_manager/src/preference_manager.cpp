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

#include "preference_manager.h"

#include <sys/stat.h>
#include <sys/types.h>

#include "common.h"
#include "mms_logger.h"
#include "file_utils.h"
#include "model_download_info.h"

namespace OHOS {
namespace ModelManagerService {

using namespace OHOS::NativePreferences;

const std::string PREFERENCE_FILE_NAME = "dcasModelStatus";
const std::string MMS_PREFERENCE_PATH = MMS_SERVICE_BOX_PATH + "/preference_xml/";
const std::string MMS_PREFERENCE_OLD_PATH = MMS_SERVICE_BOX_PATH + "/preference/";

PreferenceManager::~PreferenceManager()
{
    MMS_LOGI("PreferenceManager destroy");
    if (!ClosePreferences()) {
        MMS_LOGE("ClosePreferences failed.");
    }
    preference_ = nullptr;
}

PreferenceManager &PreferenceManager::GetInstance()
{
    static PreferenceManager instance;
    return instance;
}

bool PreferenceManager::InitPreference()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (preference_ != nullptr) {
        return true;
    }
    MMS_LOGI("InitPreference enter.");
    
    // Remove deprecated preference directory
    if (FileUtils::IsExistPath(MMS_PREFERENCE_OLD_PATH)) {
        MMS_LOGI("Removing old preference path: %{public}s", MMS_PREFERENCE_OLD_PATH.c_str());
        if (!FileUtils::DeleteDir(MMS_PREFERENCE_OLD_PATH)) {
            MMS_LOGW("Failed to remove old preference path: %{public}s", MMS_PREFERENCE_OLD_PATH.c_str());
        }
    }

    if (!FileUtils::CreateDirectory(MMS_PREFERENCE_PATH, CONFIG_FILE_PERMISSION)) {
        MMS_LOGE("Failed create preference directory.");
        preference_ = nullptr;
        return false;
    }

    bool isGskvSupported = false;
    int errCode = 0;
    std::string preferenceFile = FileUtils::NormalizePath(MMS_PREFERENCE_PATH + "/" + PREFERENCE_FILE_NAME);
    Options options(preferenceFile, "", "", isGskvSupported);
    preference_ = PreferencesHelper::GetPreferences(options, errCode);
    if (errCode != OHOS::NativePreferences::E_OK) {
        MMS_LOGE("Init get preference failed, errCode: %{public}d", errCode);
        preference_ = nullptr;
    }
    return preference_ != nullptr;
}

bool PreferenceManager::ClosePreferences()
{
    MMS_LOGI("ClosePreferences enter.");
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (preference_ == nullptr) {
        MMS_LOGI("Preference is nullptr.");
        return true;
    }
    if (!FlushSync()) {
        MMS_LOGE("FlushSync failed.");
    }
    std::string preferenceFile = FileUtils::NormalizePath(MMS_PREFERENCE_PATH + "/" + PREFERENCE_FILE_NAME);
    auto errCode = PreferencesHelper::RemovePreferencesFromCache(preferenceFile);
    if (errCode != OHOS::NativePreferences::E_OK) {
        MMS_LOGE("Preference close failed: %{public}d", errCode);
        preference_ = nullptr;
        return false;
    }
    preference_ = nullptr;
    return true;
}

bool PreferenceManager::FlushSync()
{
    MMS_CHECK_RETURN_LOGE(preference_ != nullptr, static_cast<int32_t>(MMSError::E_FAULT), "preference_ is nullptr");
    auto errCode = preference_->FlushSync();
    if (errCode != OHOS::NativePreferences::E_OK) {
        MMS_LOGE("Preference flush failed: %{public}d", errCode);
        return false;
    }
    return true;
}

int32_t PreferenceManager::RemovePreference(const std::string &key)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    MMS_CHECK_RETURN_LOGE(preference_ != nullptr, static_cast<int32_t>(MMSError::E_FAULT), "preference_ is nullptr");

    if (key.empty()) {
        MMS_LOGE("The key is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    auto ret = preference_->Delete(key);
    if (ret != OHOS::NativePreferences::E_OK) {
        MMS_LOGE("Delete %{public}s failed %{public}d", key.c_str(), ret);
        return static_cast<int32_t>(ret);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceManager::SetPreferenceInt(const std::string &key, int value)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    MMS_CHECK_RETURN_LOGE(preference_ != nullptr, static_cast<int32_t>(MMSError::E_FAULT), "preference_ is nullptr");

    if (key.empty()) {
        MMS_LOGE("The key is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    auto ret = preference_->PutInt(key, value);
    if (ret != OHOS::NativePreferences::E_OK) {
        MMS_LOGE("Set The value of %{public}s to %{public}d failed %{public}d", key.c_str(), value, ret);
        return static_cast<int32_t>(ret);
    }
    if (!FlushSync()) {
        MMS_LOGE("Flush preference data failed.");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceManager::GetPreferenceInt(const std::string &key, int &value, int defaultValue)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    value = defaultValue;
    MMS_CHECK_RETURN_LOGE(preference_ != nullptr, static_cast<int32_t>(MMSError::E_FAULT), "preference_ is nullptr");

    if (key.empty()) {
        MMS_LOGE("The key is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    value = preference_->GetInt(key, defaultValue);
    MMS_LOGI("Get The value of %{public}s is %{public}d", key.c_str(), value);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceManager::SetPreferenceString(const std::string &key, const std::string &value)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    MMS_CHECK_RETURN_LOGE(preference_ != nullptr, static_cast<int32_t>(MMSError::E_FAULT), "preference_ is nullptr");
    if (key.empty()) {
        MMS_LOGE("The key is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    auto ret = preference_->PutString(key, value);
    if (ret != OHOS::NativePreferences::E_OK) {
        MMS_LOGE("Set string of %{public}s failed %{public}d", key.c_str(), ret);
        return static_cast<int32_t>(ret);
    }
    if (!FlushSync()) {
        MMS_LOGE("Flush preference data failed.");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceManager::GetPreferenceString(const std::string &key, std::string &value,
                                               const std::string &defaultValue)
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

int32_t PreferenceManager::SetPreferenceInt64(const std::string &key, int64_t value)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    MMS_CHECK_RETURN_LOGE(preference_ != nullptr, static_cast<int32_t>(MMSError::E_FAULT), "preference_ is nullptr");
    if (key.empty()) {
        MMS_LOGE("The key is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    // The preferences API stores 64-bit values via the long interface.
    auto ret = preference_->PutLong(key, static_cast<int64_t>(value));
    if (ret != OHOS::NativePreferences::E_OK) {
        MMS_LOGE("Set int64 of %{public}s failed %{public}d", key.c_str(), ret);
        return static_cast<int32_t>(ret);
    }
    if (!FlushSync()) {
        MMS_LOGE("Flush preference data failed.");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceManager::GetPreferenceInt64(const std::string &key, int64_t &value, int64_t defaultValue)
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

}  // namespace ModelManagerService
}  // namespace OHOS