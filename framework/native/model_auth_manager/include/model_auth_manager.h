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
#include "mms_event_subscriber.h"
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
    // Ends the authorization request of reqKey without a consent, because the download
    // the user agreed to cannot start for errCode: the request is cleaned up, the
    // business is told DOWNLOAD_FAILED with errCode, and errCode is returned.
    int32_t AbortAuthRequest(const std::string &reqKey, int32_t errCode);
    int32_t HandleDialogDisconnected(const std::string &reqKey);
    bool IsAuthorized(const std::string &modelName, int32_t userId);
    int32_t RemoveAuthFile(const std::string &modelName, int32_t userId);
    void RemoveAllAuthFiles(const std::string &modelName);
    bool HasPendingAuthRequest();
    // True while a download the user authorized waits for its network. The wait only
    // lives in memory, so the service has to stay loaded for it to continue by itself.
    bool HasDeferredDownload();
    // Drops the download of a model that waits for the network after the user
    // authorized it, for example because the business cancelled or started the
    // download itself.
    void RemoveDeferredDownload(const std::string &modelName);

private:
    ModelAuthManager();
    ModelAuthManager(const ModelAuthManager &) = delete;
    ModelAuthManager &operator=(const ModelAuthManager &) = delete;

    // Test injection point for the read-only const.cust.is_oversea system
    // parameter (tests cannot change a const.* parameter at runtime). When
    // empty (default), the real system parameter is read.
    static std::string testOverseaParam_;

    // Test injection point for the network condition of the download that follows
    // an authorization (tests cannot take the device offline). Negative by default,
    // which reads the real network state.
    static int32_t testDownloadNetworkError_;

    // Ends the request of reqKey under the request lock and hands out its data;
    // false when no request waits for the key any more. A consent is recorded
    // only for an AUTHORIZED result.
    bool TakeAuthRequest(const std::string &reqKey, int32_t authResult, std::string &modelName,
        ModelDownloadInfo &info, sptr<DialogConnection> &connection, bool &isAuthorized);
    // Disconnects the dialog ability outside the request lock.
    static void DisconnectDialog(const sptr<DialogConnection> &connection);
    // Starts the download of a consent the user gave: through the timer, or after
    // its network is back. Returns what the caller of the authorization interface
    // is to learn about it.
    int32_t ScheduleAuthorizedDownload(const ModelDownloadInfo &info);
    // Network condition the download of modelName depends on: E_OK when it is met
    // (or the model has no configuration to derive a network type from), otherwise
    // the error code that names the unmet condition.
    static int32_t GetDownloadNetworkError(const std::string &modelName);
    // Reports a download the user authorized that could not start for a reason other
    // than the network: DOWNLOAD_FAILED plus the reason.
    static void NotifyDownloadNotStarted(const ModelDownloadInfo &info, int32_t errCode);
    // Keeps an authorized download whose network is unavailable and tells the business,
    // with the network error code, that it is held back. Same contract as a download
    // paused by the network: the model keeps its current status and the download
    // continues by itself once the network allows it.
    void DeferAuthorizedDownload(const ModelDownloadInfo &info, int32_t networkErr);
    // Starts the download of an authorized model through the timer; a start that fails
    // is reported, and one that fails on the network is deferred again.
    void StartAuthorizedDownload(const ModelDownloadInfo &info);
    // Settles a consent no dialog waits for (reqKey was already handled or never
    // registered): a model the user named by reqKey is authorized for reports the
    // network condition its download depends on, any other consent resolves with E_OK.
    int32_t HandleConsentWithoutRequest(const std::string &reqKey);
    // Starts every deferred download whose network is available again. The deferred
    // downloads only live in memory: they are lost when the service is unloaded.
    void ResumeDeferredDownloads();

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
    // Authorized downloads waiting for their network, keyed by model name and
    // guarded by requestMutex_.
    std::map<std::string, ModelDownloadInfo> deferredDownloads_;
};

}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // MMS_MODEL_AUTH_MANAGER_H
