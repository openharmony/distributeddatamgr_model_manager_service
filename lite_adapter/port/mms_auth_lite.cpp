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

// Lite implementation of ModelAuthManager: downloads need no interactive
// authorization dialog on the small system, so all checks pass.

#include "model_auth_manager.h"

#include "mms_error_code.h"
#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {

ModelAuthManager &ModelAuthManager::GetInstance()
{
    static ModelAuthManager instance;
    return instance;
}

bool ModelAuthManager::IsMmsDialogHap()
{
    return false;
}

std::string ModelAuthManager::MakeAuthKey(const std::string &modelName, int32_t userId)
{
    return std::to_string(userId) + "_" + modelName;
}

int32_t ModelAuthManager::RequestAuthViaDialog(const ModelDownloadInfo &info, int32_t callerPid,
                                               uint64_t modelSize, uint32_t callerTokenId)
{
    (void)info;
    (void)callerPid;
    (void)modelSize;
    (void)callerTokenId;
    MMS_LOGI("Lite build skips auth dialog, authorize directly");
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelAuthManager::HandleAuthResult(const std::string &reqKey, int32_t authResult)
{
    (void)reqKey;
    (void)authResult;
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelAuthManager::HandleDialogDisconnected(const std::string &reqKey)
{
    (void)reqKey;
    return static_cast<int32_t>(MMSError::E_OK);
}

bool ModelAuthManager::IsAuthorized(const std::string &modelName, int32_t userId)
{
    (void)modelName;
    (void)userId;
    return true;
}

int32_t ModelAuthManager::RemoveAuthFile(const std::string &modelName, int32_t userId)
{
    (void)modelName;
    (void)userId;
    return static_cast<int32_t>(MMSError::E_OK);
}

void ModelAuthManager::RemoveAllAuthFiles(const std::string &modelName)
{
    (void)modelName;
}

bool ModelAuthManager::HasPendingAuthRequest()
{
    return false;
}

void ModelAuthManager::RemoveDeferredDownload(const std::string &modelName)
{
    (void)modelName;
}

bool ModelAuthManager::HasDeferredDownload()
{
    return false;
}

int32_t ModelAuthManager::AbortAuthRequest(const std::string &reqKey, int32_t errCode)
{
    (void)reqKey;
    return errCode;
}

} // namespace ModelManagerService
} // namespace OHOS
