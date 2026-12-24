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

#include "modelmanager_napi_error.h"

#include "mms_logger.h"
#include "napi/native_common.h"

namespace OHOS {
namespace ModelManagerService {
namespace ModelManagerNapi {
// The public error-code constants and the MMSError -> public-code mapping live in
// modelmanager_public_error.cpp so that the native ArkTS (ANI) implementation can reuse
// them without linking NAPI symbols.

napi_value CreateBusinessError(napi_env env, int32_t publicCode, const std::string &message)
{
    napi_value code = nullptr;
    napi_value msg = nullptr;
    napi_value businessError = nullptr;
    NAPI_CALL(env, napi_create_int32(env, publicCode, &code));
    NAPI_CALL(env, napi_create_string_utf8(env, message.c_str(), NAPI_AUTO_LENGTH, &msg));
    NAPI_CALL(env, napi_create_error(env, code, msg, &businessError));
    return businessError;
}

void ThrowBusinessError(napi_env env, int32_t publicCode, int32_t mmsErrorCode, const std::string &detail)
{
    std::string message = BuildErrorMessage(publicCode);
    if (!detail.empty()) {
        message += ", " + detail;
    }
    MMS_LOGE("errorCode=%{public}d, errorMessage=%{public}s, internalError=%{public}d",
        publicCode, message.c_str(), mmsErrorCode);
    napi_value businessError = CreateBusinessError(env, publicCode, message);
    napi_throw(env, businessError);
}

void RejectPromise(napi_env env, napi_deferred deferred, int32_t publicCode, int32_t mmsErrorCode,
    const std::string &detail)
{
    std::string message = BuildErrorMessage(publicCode);
    if (!detail.empty()) {
        message += ", " + detail;
    }
    MMS_LOGE("errorCode=%{public}d, errorMessage=%{public}s, internalError=%{public}d",
        publicCode, message.c_str(), mmsErrorCode);
    napi_value businessError = CreateBusinessError(env, publicCode, message);
    napi_reject_deferred(env, deferred, businessError);
}
} // namespace ModelManagerNapi
} // namespace ModelManagerService
} // namespace OHOS
