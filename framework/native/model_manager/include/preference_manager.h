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

#ifndef MMS_PREFERENCE_MANAGER_H
#define MMS_PREFERENCE_MANAGER_H

#include <string>
#include <mutex>
#include "mms_error_code.h"
#include "preferences_helper.h"

namespace OHOS {
namespace ModelManagerService {

class PreferenceManager {
public:
    static PreferenceManager &GetInstance();

    bool InitPreference();
    bool ClosePreferences();
    int32_t RemovePreference(const std::string &modelName);
    int32_t SetPreferenceInt(const std::string &modelName, int value);
    int32_t GetPreferenceInt(const std::string &modelName, int &value, int defaultValue);

private:
    PreferenceManager() = default;
    ~PreferenceManager();
    PreferenceManager &operator=(const PreferenceManager &) = delete;
    PreferenceManager(PreferenceManager &&) = delete;
    PreferenceManager &operator=(PreferenceManager &&) = delete;

    bool FlushSync();

    std::shared_ptr<OHOS::NativePreferences::Preferences> preference_ = nullptr;
    std::recursive_mutex mutex_;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_PREFERENCE_MANAGER_H