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

#include "preference_store_mock.h"

#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "mms_error_code.h"
#include "preference_store.h"

namespace OHOS {
namespace ModelManagerService {

namespace {
struct MockPreferenceData {
    std::map<std::string, std::string> strings;
    std::map<std::string, int64_t> numbers;
};

std::mutex g_mockMutex;
std::map<std::string, MockPreferenceData> g_mockData;
bool g_putFailure = false;
bool g_flushFailure = false;
bool g_getInt64Failure = false;
int32_t g_flushCount = 0;
bool g_initFailure = false;
std::set<std::string> g_initFailureFiles;
bool g_deinitFailure = false;
bool g_getAllKeysFailure = false;
bool g_deleteFailure = false;
}  // namespace

void ResetMockPreferenceStore()
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    g_mockData.clear();
    g_putFailure = false;
    g_flushFailure = false;
    g_getInt64Failure = false;
    g_flushCount = 0;
    g_initFailure = false;
    g_initFailureFiles.clear();
    g_deinitFailure = false;
    g_getAllKeysFailure = false;
    g_deleteFailure = false;
}

void SetMockPreferencePutFailure(bool fail)
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    g_putFailure = fail;
}

void SetMockPreferenceFlushFailure(bool fail)
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    g_flushFailure = fail;
}

void SetMockPreferenceGetInt64Failure(bool fail)
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    g_getInt64Failure = fail;
}

int32_t GetMockPreferenceFlushCount()
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    return g_flushCount;
}

void SetMockPreferenceInitFailure(bool fail)
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    g_initFailure = fail;
}

void SetMockPreferenceInitFailureForFile(const std::string &fileName, bool fail)
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    if (fail) {
        g_initFailureFiles.insert(fileName);
    } else {
        g_initFailureFiles.erase(fileName);
    }
}

void SetMockPreferenceDeinitFailure(bool fail)
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    g_deinitFailure = fail;
}

void SetMockPreferenceGetAllKeysFailure(bool fail)
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    g_getAllKeysFailure = fail;
}

void SetMockPreferenceDeleteFailure(bool fail)
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    g_deleteFailure = fail;
}

PreferenceStore::PreferenceStore(const std::string &fileName) : fileName_(fileName) {}

int32_t PreferenceStore::Init()
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    if (g_initFailure || g_initFailureFiles.count(fileName_) > 0) {
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    g_mockData[fileName_];
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::Deinit()
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    if (g_deinitFailure) {
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::GetInt64(const std::string &key, int64_t &value, int64_t defaultValue)
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    value = defaultValue;
    if (g_getInt64Failure) {
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    auto it = g_mockData.find(fileName_);
    if (it == g_mockData.end()) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    auto valueIt = it->second.numbers.find(key);
    if (valueIt != it->second.numbers.end()) {
        value = valueIt->second;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::PutInt64(const std::string &key, int64_t value)
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    if (g_putFailure) {
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    g_mockData[fileName_].numbers[key] = value;
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::GetString(const std::string &key, std::string &value, const std::string &defaultValue)
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    value = defaultValue;
    auto it = g_mockData.find(fileName_);
    if (it == g_mockData.end()) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    auto valueIt = it->second.strings.find(key);
    if (valueIt != it->second.strings.end()) {
        value = valueIt->second;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::PutString(const std::string &key, const std::string &value)
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    if (g_putFailure) {
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    g_mockData[fileName_].strings[key] = value;
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::HasKey(const std::string &key, bool &exists)
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    exists = false;
    auto it = g_mockData.find(fileName_);
    if (it == g_mockData.end()) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    exists = (it->second.strings.find(key) != it->second.strings.end()) ||
        (it->second.numbers.find(key) != it->second.numbers.end());
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::Delete(const std::string &key)
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    if (g_deleteFailure) {
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    auto it = g_mockData.find(fileName_);
    if (it != g_mockData.end()) {
        it->second.strings.erase(key);
        it->second.numbers.erase(key);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::GetAllKeys(std::vector<std::string> &keys)
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    keys.clear();
    if (g_getAllKeysFailure) {
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    auto it = g_mockData.find(fileName_);
    if (it == g_mockData.end()) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    for (const auto &entry : it->second.strings) {
        keys.push_back(entry.first);
    }
    for (const auto &entry : it->second.numbers) {
        keys.push_back(entry.first);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t PreferenceStore::FlushSync()
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    g_flushCount++;
    if (g_flushFailure) {
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

}  // namespace ModelManagerService
}  // namespace OHOS
