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

#ifndef MMS_PREFERENCE_STORE_H
#define MMS_PREFERENCE_STORE_H

#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace OHOS {
namespace NativePreferences {
class Preferences;
}

namespace ModelManagerService {

// Generic key-value wrapper over a native preference file. One instance owns
// one preference file (created under the service preference_xml directory on
// Init). All accessors are guarded by a recursive mutex and report errors via
// the MMS error code space.
class PreferenceStore {
public:
    explicit PreferenceStore(const std::string &fileName);
    ~PreferenceStore() = default;

    int32_t Init();
    int32_t Deinit();
    int32_t GetInt64(const std::string &key, int64_t &value, int64_t defaultValue);
    int32_t PutInt64(const std::string &key, int64_t value);
    int32_t GetString(const std::string &key, std::string &value, const std::string &defaultValue);
    int32_t PutString(const std::string &key, const std::string &value);
    int32_t HasKey(const std::string &key, bool &exists);
    int32_t Delete(const std::string &key);
    int32_t GetAllKeys(std::vector<std::string> &keys);
    int32_t FlushSync();

private:
    PreferenceStore(const PreferenceStore &) = delete;
    PreferenceStore &operator=(const PreferenceStore &) = delete;
    PreferenceStore(PreferenceStore &&) = delete;
    PreferenceStore &operator=(PreferenceStore &&) = delete;

    std::string fileName_;
    std::shared_ptr<OHOS::NativePreferences::Preferences> preference_ = nullptr;
    std::recursive_mutex mutex_;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_PREFERENCE_STORE_H
