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

// ModelAuthManager 替身状态：供单测注入授权判定与弹框返回值。
// 默认值与真实链路正常场景一致（已授权、弹框返回 E_OK），不影响既有用例。
#ifndef MODEL_AUTH_MANAGER_STUB_H
#define MODEL_AUTH_MANAGER_STUB_H

#include <cstdint>
#include <string>
#include <vector>

#include "mms_error_code.h"

namespace OHOS {
namespace ModelManagerService {
namespace MmsAuthStub {
struct State {
    bool authorized = true;
    int32_t requestAuthRet = static_cast<int32_t>(MMSError::E_OK);
    uint32_t requestAuthCalls = 0;
    // Model names whose deferred (waiting for network) authorized download was dropped.
    std::vector<std::string> removedDeferredDownloads;
    // Whether an authorized download of any model waits for its network.
    bool hasDeferredDownload = false;

    void Reset()
    {
        authorized = true;
        requestAuthRet = static_cast<int32_t>(MMSError::E_OK);
        requestAuthCalls = 0;
        removedDeferredDownloads.clear();
        hasDeferredDownload = false;
    }
};

State &Get();
}  // namespace MmsAuthStub
}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MODEL_AUTH_MANAGER_STUB_H
