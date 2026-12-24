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

// Minimal stand-in for the IPC skeleton header used by the NAPI unit tests.
// Only the API consumed by the model manager NAPI layer is provided so that the
// caller token id can be controlled from the tests without a real IPC stack.

#ifndef MMS_TEST_MOCK_IPC_SKELETON_H
#define MMS_TEST_MOCK_IPC_SKELETON_H

#include <ashmem.h>

#include <cstdint>

namespace OHOS {
class IPCSkeleton {
public:
    static uint64_t GetSelfTokenID()
    {
        return selfTokenId_;
    }

    inline static uint64_t selfTokenId_ = 0;
};
} // namespace OHOS

#endif // MMS_TEST_MOCK_IPC_SKELETON_H
