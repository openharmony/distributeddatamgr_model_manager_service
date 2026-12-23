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

#ifndef MMS_NAPI_INCLUDE_MODEL_MANAGER_ERROR_H
#define MMS_NAPI_INCLUDE_MODEL_MANAGER_ERROR_H

#include <string>

#include "modelmanager_public_error.h"
#include "napi/native_api.h"

namespace OHOS {
namespace ModelManagerService {
namespace ModelManagerNapi {
// Public error-code constants and the MMSError -> public-code mapping are shared with the
// native ArkTS (ANI) implementation; see modelmanager_public_error.h.

// Create a BusinessError object on the JS heap.
napi_value CreateBusinessError(napi_env env, int32_t publicCode, const std::string &message);

// Throw a BusinessError synchronously and record error level hilog.
void ThrowBusinessError(napi_env env, int32_t publicCode, int32_t mmsErrorCode, const std::string &detail);

// Reject a promise and record error level hilog.
void RejectPromise(napi_env env, napi_deferred deferred, int32_t publicCode, int32_t mmsErrorCode,
    const std::string &detail);
} // namespace ModelManagerNapi
} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_NAPI_INCLUDE_MODEL_MANAGER_ERROR_H
