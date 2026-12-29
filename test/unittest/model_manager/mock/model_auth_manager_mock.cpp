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

#include "model_auth_manager_mock.h"

#include "mms_error_code.h"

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
    return modelName + "/" + std::to_string(userId);
}

int32_t ModelAuthManager::RequestAuthViaDialog(
    const ModelDownloadInfo &info, int32_t callerPid, uint64_t modelSize, uint32_t callerTokenId)
{
    if (auto mock = ModelAuthManagerMock::GetMock()) {
        return mock->RequestAuthViaDialog(info, callerPid, modelSize, callerTokenId);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelAuthManager::HandleAuthResult(
    const std::string &reqKey, int32_t authResult)
{
    if (auto mock = ModelAuthManagerMock::GetMock()) {
        return mock->HandleAuthResult(reqKey, authResult);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelAuthManager::HandleDialogDisconnected(const std::string &reqKey)
{
    return static_cast<int32_t>(MMSError::E_OK);
}

bool ModelAuthManager::IsAuthorized(const std::string &modelName, int32_t userId)
{
    if (auto mock = ModelAuthManagerMock::GetMock()) {
        return mock->IsAuthorized(modelName, userId);
    }
    return false;
}

bool ModelAuthManager::GrantAuthorization(const std::string &modelName, int32_t userId)
{
    if (auto mock = ModelAuthManagerMock::GetMock()) {
        return mock->GrantAuthorization(modelName, userId);
    }
    return false;
}

int32_t ModelAuthManager::RemoveAuthFile(const std::string &modelName, int32_t userId)
{
    if (auto mock = ModelAuthManagerMock::GetMock()) {
        return mock->RemoveAuthFile(modelName, userId);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

void ModelAuthManager::RemoveAllAuthFiles(const std::string &modelName) {}

bool ModelAuthManager::HasPendingAuthRequest()
{
    return false;
}

int32_t ModelAuthManager::GetCallerWindowInfo(int32_t callerPid, uint32_t callerTokenId, int32_t userId,
                                              WindowRect &windowRect, sptr<IRemoteObject> &abilityToken)
{
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelAuthManager::ConnectAuthAbility(const AuthRequest &req)
{
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelAuthManager::GetCallerAppInfo(AppInfo &info, uint32_t callerTokenId)
{
    return static_cast<int32_t>(MMSError::E_OK);
}

AAFwk::Want ModelAuthManager::BuildAuthWant(const AuthRequest &req, const sptr<AuthResultCallback> &callback)
{
    AAFwk::Want want;
    return want;
}

std::string ModelAuthManager::GetAuthFilePath(const std::string &modelName, int32_t userId)
{
    return std::string();
}

bool ModelAuthManager::EnsureAuthDir(int32_t userId)
{
    return true;
}

bool ModelAuthManager::CreateAuthFile(const std::string &path, const mode_t mode)
{
    return true;
}

bool ModelAuthManager::IsValidAuthFilePath(const std::string &path)
{
    return false;
}

bool ModelAuthManager::CleanupAuthRequestLocked(std::map<std::string, AuthRequest>::iterator it,
                                                ModelDownloadInfo &info, sptr<DialogConnection> &connection)
{
    return true;
}

bool ModelAuthManager::CreateAuthFileLocked(int32_t userId, const std::string &modelName)
{
    return true;
}

void ModelAuthManager::UpdateAuthCache(const std::string &reqKey, bool authorized) {}

void ModelAuthManager::ClearAuthCache(const std::string &reqKey) {}

void ModelAuthManager::ClearAuthCacheForModel(const std::string &modelName) {}

}  // namespace ModelManagerService
}  // namespace OHOS
