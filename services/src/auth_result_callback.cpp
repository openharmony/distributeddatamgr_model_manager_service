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

#include "auth_result_callback.h"

#include "accesstoken_kit.h"
#include "common.h"
#include "mms_logger.h"
#include "ipc_skeleton.h"
#include "model_auth_manager.h"

namespace OHOS {
namespace ModelManagerService {
using namespace Security::AccessToken;

int32_t AuthResultCallback::NotifyAuthResult(const std::string &modelName,
    int32_t authResult, int32_t screenControl)
{
    MMS_LOGI("AuthResultCallback::NotifyAuthResult modelName=%{public}s, authResult=%{public}d,"
        " screenControl=%{public}d", modelName.c_str(), authResult, screenControl);
    auto tokenId = IPCSkeleton::GetCallingTokenID();
    int32_t permRet = Security::AccessToken::AccessTokenKit::VerifyAccessToken(tokenId, PERMISSION_MMS_AUTH_MODEL);
    MMS_CHECK_RETURN_LOGE(permRet == Security::AccessToken::PermissionState::PERMISSION_GRANTED,
        static_cast<int32_t>(MMSError::E_NO_PERMISSION), "permission denied, perm=%{public}s",
        PERMISSION_MMS_AUTH_MODEL.c_str());
    MMS_CHECK_RETURN_LOGE(ModelAuthManager::GetInstance().IsMmsDialogHap(),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM), "Not Dcas dialog hap");

    if (authResult != static_cast<int32_t>(DownloadAuthResult::AUTHORIZED) &&
        authResult != static_cast<int32_t>(DownloadAuthResult::DENIED)) {
        MMS_LOGE("Invalid authResult: %{public}d", authResult);
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    if (screenControl < 0 ||
        screenControl > static_cast<int32_t>(ScreenControl::SCREEN_BOTH)) {
        MMS_LOGE("Invalid screenControl: %{public}d", screenControl);
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }

    ModelAuthManager::GetInstance().HandleAuthResult(reqKey_, authResult, screenControl);
    return static_cast<int32_t>(MMSError::E_OK);
}

}  // namespace ModelManagerService
}  // namespace OHOS
