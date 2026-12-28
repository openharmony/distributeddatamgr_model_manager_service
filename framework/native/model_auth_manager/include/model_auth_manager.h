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

#ifndef MMS_MODEL_AUTH_MANAGER_H
#define MMS_MODEL_AUTH_MANAGER_H

#include <map>
#include <mutex>
#include <string>

#include "ability_connect_callback_stub.h"
#include "accesstoken_kit.h"
#include "want.h"
#include "auth_result_callback.h"
#include "common.h"
#include "mms_error_code.h"
#include "dialog_connection.h"
#include "model_download_info.h"

namespace OHOS {
namespace ModelManagerService {

struct WindowRect {
    int32_t left = 0;
    int32_t top = 0;
    int32_t width = 0;
    int32_t height = 0;
};

struct AuthRequest {
    std::string modelName;
    int32_t callerPid = 0;
    int32_t userId = ERROR_USERID;
    WindowRect windowRect;
    uint64_t modelSize = 0;
    ModelStatus previousStatus = ModelStatus::UNKNOWN;
    sptr<IRemoteObject> abilityToken;
};

class ModelAuthManager {
public:
    static ModelAuthManager &GetInstance();
    ~ModelAuthManager() = default;

    static bool IsMmsDialogHap();
    static std::string MakeAuthKey(const std::string &modelName, int32_t userId);
    int32_t RequestAuthViaDialog(const ModelDownloadInfo &info, int32_t callerPid, uint64_t modelSize,
                                 uint32_t callerTokenId);
    int32_t HandleAuthResult(const std::string &reqKey, int32_t authResult);
    // Records an AUTHORIZED result reported by the integrating business's own
    // dialog. No pending request is required (HandleAuthResult only serves the
    // dialog requested by this manager). The authorization is held in memory
    // only and is not persisted: it is lost when the SA restarts, and the
    // business has to ask the user again for its next DownloadByAuth. Returns
    // false only when there is no valid user to authorize.
    bool GrantAuthorization(const std::string &modelName, int32_t userId);
    int32_t HandleDialogDisconnected(const std::string &reqKey);
    bool IsAuthorized(const std::string &modelName, int32_t userId);
    int32_t RemoveAuthFile(const std::string &modelName, int32_t userId);
    void RemoveAllAuthFiles(const std::string &modelName);
    bool HasPendingAuthRequest();

private:
    ModelAuthManager() = default;
    ModelAuthManager(const ModelAuthManager &) = delete;
    ModelAuthManager &operator=(const ModelAuthManager &) = delete;

    // Test injection point for the read-only const.cust.is_oversea system
    // parameter (tests cannot change a const.* parameter at runtime). When
    // empty (default), the real system parameter is read.
    static std::string testOverseaParam_;

    int32_t GetCallerWindowInfo(int32_t callerPid, uint32_t callerTokenId, int32_t userId,
                                WindowRect &windowRect, sptr<IRemoteObject> &abilityToken);
    int32_t ConnectAuthAbility(const AuthRequest &req);
    static int32_t GetCallerAppInfo(AppInfo &info, uint32_t callerTokenId);
    AAFwk::Want BuildAuthWant(const AuthRequest &req, const sptr<AuthResultCallback> &callback);
    std::string GetAuthFilePath(const std::string &modelName, int32_t userId);
    bool EnsureAuthDir(int32_t userId);
    bool CreateAuthFile(const std::string &path, const mode_t mode);
    bool IsValidAuthFilePath(const std::string &path);
    bool CleanupAuthRequestLocked(std::map<std::string, AuthRequest>::iterator it,
                                  ModelDownloadInfo &info, sptr<DialogConnection> &connection);
    bool CreateAuthFileLocked(int32_t userId, const std::string &modelName);
    void UpdateAuthCache(const std::string &reqKey, bool authorized);
    void ClearAuthCache(const std::string &reqKey);
    void ClearAuthCacheForModel(const std::string &modelName);

    std::mutex requestMutex_;
    std::map<std::string, AuthRequest> pendingRequests_;
    std::map<std::string, sptr<AuthResultCallback>> authCallbacks_;
    std::map<std::string, sptr<DialogConnection>> dialogConnections_;
    std::mutex authCacheMutex_;
    std::map<std::string, bool> authCache_;
};

}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // MMS_MODEL_AUTH_MANAGER_H
