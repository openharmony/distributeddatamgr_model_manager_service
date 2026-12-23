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

#ifndef MMS_PREFERENCE_STORE_MOCK_H
#define MMS_PREFERENCE_STORE_MOCK_H

#include <cstdint>
#include <string>

namespace OHOS {
namespace ModelManagerService {

// In-memory replacement of PreferenceStore used by unit tests (link-time substitution).
void ResetMockPreferenceStore();
void SetMockPreferencePutFailure(bool fail);
void SetMockPreferenceFlushFailure(bool fail);
void SetMockPreferenceGetInt64Failure(bool fail);
int32_t GetMockPreferenceFlushCount();
// Init failure injected for every file (all stores) or only for the given file name
void SetMockPreferenceInitFailure(bool fail);
void SetMockPreferenceInitFailureForFile(const std::string &fileName, bool fail);
// Deinit/GetAllKeys/Delete/GetInt64 failure injection
void SetMockPreferenceDeinitFailure(bool fail);
void SetMockPreferenceGetAllKeysFailure(bool fail);
void SetMockPreferenceDeleteFailure(bool fail);

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_PREFERENCE_STORE_MOCK_H
