/*
 * Copyright (c) 2025-2026 Huawei Device Co., Ltd.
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

#include "model_manager_service.h"

#include "if_system_ability_manager.h"
#include "iremote_object.h"
#include "iservice_registry.h"
#include "system_ability_definition.h"

#include "accesstoken_kit.h"
#include "common.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "ipc_skeleton.h"
#include "model_file_manager.h"
#include "model_download_manager.h"
#include "model_status_manager.h"
#include "model_config_manager.h"
#include "mms_event_subscriber.h"
#include "model_auth_manager.h"

#include <fcntl.h>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

namespace OHOS {
namespace ModelManagerService {

using namespace Security::AccessToken;
static constexpr uint32_t MMS_SA_ID_INNER = 66524;

REGISTER_SYSTEM_ABILITY_BY_ID(ModelManagerService, MMS_SA_ID_INNER, false);

ModelManagerService::ModelManagerService(int32_t saId, bool runOnCreate)
    : SystemAbility(saId, runOnCreate)
{
}

int32_t ModelManagerService::Init()
{
    MMS_LOGI("MMS init");
    // 1. Subscribe system events first, before any singleton (e.g. ModelDownloadManager)
    //    is constructed, because those singletons call RegisterEvent in their constructors
    //    and require instance_ to be non-null.
    MmsCommonEventManager::GetInstance().Subscribe();

    // 2. Load closed-source adapter SOs
    int32_t ret = MmsSoLoader::GetInstance().LoadAdapters();
    if (ret != 0) {
        MMS_LOGE("Load adapters failed");
        return ret;
    }

    // 3. Inject download adapter into ModelDownloadManager
    auto *downloadAdapter = MmsSoLoader::GetInstance().GetDownloadAdapter();
    if (downloadAdapter != nullptr) {
        ModelDownloadManager::GetInstance().SetDownloadAdapter(downloadAdapter);
    } else {
        MMS_LOGW("downloadAdapter is null, OTA features unavailable");
    }

    // 4. Init deployment
    ret = ModelFileManager::GetInstance().Init();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Model file manager init failed");
        return ret;
    }
    isInitialized_.store(true);
    return static_cast<int32_t>(MMSError::E_OK);
}

bool ModelManagerService::VerifyOtaPermission()
{
    auto tokenId = IPCSkeleton::GetCallingTokenID();
    int32_t ret = Security::AccessToken::AccessTokenKit::VerifyAccessToken(tokenId, PERMISSION_MMS_OTA);
    MMS_CHECK_RETURN_LOGE(ret == Security::AccessToken::PermissionState::PERMISSION_GRANTED, false,
        "permission denied, perm=%{public}s", PERMISSION_MMS_OTA.c_str());
    return true;
}

bool ModelManagerService::VerifyRuntimePermission()
{
    auto tokenId = IPCSkeleton::GetCallingTokenID();
    int32_t ret = Security::AccessToken::AccessTokenKit::VerifyAccessToken(tokenId, PERMISSION_MMS_RUNTIME);
    MMS_CHECK_RETURN_LOGE(ret == Security::AccessToken::PermissionState::PERMISSION_GRANTED, false,
        "permission denied, perm=%{public}s", PERMISSION_MMS_RUNTIME.c_str());
    return true;
}

void ModelManagerService::ClientDeathRecipient::OnRemoteDied(const wptr<IRemoteObject> &object)
{
    MMS_LOGI("Client PID=%{public}d died, clear callbacks", pid_);
    ServiceCallbackManager::GetInstance()->ClearCallbacksByPid(pid_);
    MMS_CHECK_RETURN_LOGW(service_ != nullptr, , "service_ is nullptr");
    {
        std::lock_guard<std::mutex> lock(service_->deathMutex_);
        service_->deathRecipients_.erase(pid_);
    }
}

int32_t ModelManagerService::RegisterStatusCallback(const ModelDownloadInfo &info,
    const sptr<IModelStatusCallback> &statusCallback)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyOtaPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    MMS_LOGI("Register modelName=%{public}s", info.GetName().c_str());

    pid_t pid = IPCSkeleton::GetCallingPid();

    int32_t ret = ServiceCallbackManager::GetInstance()->RegisterCallback(pid, info.GetName(), statusCallback);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("RegisterCallback failed, ret=%{public}d", ret);
        return ret;
    }

    ret = ModelFileManager::GetInstance().RegisterStatusCallback(info, ServiceCallbackManager::GetInstance());
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Register ServiceCallbackManager to file_manager failed, ret=%{public}d", ret);
        ServiceCallbackManager::GetInstance()->UnregisterCallback(pid, info.GetName());
        return ret;
    }

    {
        std::lock_guard<std::mutex> lock(deathMutex_);
        if (deathRecipients_.find(pid) == deathRecipients_.end()) {
            auto remote = statusCallback->AsObject();
            if (remote == nullptr) {
                MMS_LOGE("statusCallback AsObject is null");
                ServiceCallbackManager::GetInstance()->UnregisterCallback(pid, info.GetName());
                return static_cast<int32_t>(MMSError::E_NULL_POINTER);
            }
            auto deathRecipient = sptr<ClientDeathRecipient>::MakeSptr(pid, this);
            remote->AddDeathRecipient(deathRecipient);
            deathRecipients_[pid] = deathRecipient;
        }
    }

    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelManagerService::CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyOtaPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    MMS_LOGI("Check update modelName=%{public}s", modelInfo.GetName().c_str());
    isUpdateAvailable = ModelFileManager::GetInstance().CheckModelNeedUpdate(modelInfo);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelManagerService::GetInstallInfo(const std::string &modelName, ModelDownloadInfo &modelInfo)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyOtaPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    MMS_LOGI("GetInstallInfo modelName=%{public}s", modelName.c_str());
    return ModelFileManager::GetInstance().GetInstallModelInfo(modelName, modelInfo);
}

int32_t ModelManagerService::Download(const ModelDownloadInfo &modelInfo)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyOtaPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    MMS_LOGI("Download modelName=%{public}s", modelInfo.GetName().c_str());
    return ModelFileManager::GetInstance().DownloadModel(modelInfo);
}

int32_t ModelManagerService::DownloadByCaller(const ModelDownloadInfo &modelInfo, int32_t callerPid,
    uint32_t callerTokenId)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyAuthPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");
    MMS_CHECK_RETURN_LOGE(VerifyCallerIdentity(callerPid, callerTokenId),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM), "Verify caller identity failed");

    MMS_LOGI("DownloadByCaller modelName=%{public}s, callerPid=%{public}d", modelInfo.GetName().c_str(), callerPid);
    return ModelFileManager::GetInstance().TriggerAuthDownload(modelInfo, callerPid, callerTokenId);
}

int32_t ModelManagerService::Cancel(const ModelDownloadInfo &modelInfo)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyOtaPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    MMS_LOGI("Cancel modelName=%{public}s", modelInfo.GetName().c_str());
    return ModelFileManager::GetInstance().Cancel(modelInfo);
}

int32_t ModelManagerService::Pause(const ModelDownloadInfo &modelInfo)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyOtaPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    MMS_LOGI("Pause modelName=%{public}s", modelInfo.GetName().c_str());
    return ModelFileManager::GetInstance().Pause(modelInfo);
}

int32_t ModelManagerService::Resume(const ModelDownloadInfo &modelInfo)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyOtaPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    MMS_LOGI("Resume modelName=%{public}s", modelInfo.GetName().c_str());
    return ModelFileManager::GetInstance().Resume(modelInfo);
}

bool ModelManagerService::VerifyAuthPermission()
{
    auto tokenId = IPCSkeleton::GetCallingTokenID();
    int32_t ret = Security::AccessToken::AccessTokenKit::VerifyAccessToken(tokenId, PERMISSION_MMS_AUTH_MODEL);
    MMS_CHECK_RETURN_LOGE(ret == Security::AccessToken::PermissionState::PERMISSION_GRANTED, false,
        "permission denied, perm=%{public}s", PERMISSION_MMS_AUTH_MODEL.c_str());
    return true;
}

bool ModelManagerService::VerifyCallerIdentity(int32_t callerPid, uint32_t callerTokenId)
{
    // The pid/token pair comes from a privileged caller. Make sure it identifies one real,
    // alive HAP process so the caller cannot trigger an auth download as an arbitrary app.
    if (callerPid <= 0) {
        MMS_LOGE("Invalid callerPid: %{public}d", callerPid);
        return false;
    }
    ATokenTypeEnum tokenType = AccessTokenKit::GetTokenTypeFlag(callerTokenId);
    if (tokenType != ATokenTypeEnum::TOKEN_HAP) {
        MMS_LOGE("Caller token is not a HAP token, tokenType=%{public}d", static_cast<int32_t>(tokenType));
        return false;
    }
    HapTokenInfo hapInfo;
    if (AccessTokenKit::GetHapTokenInfo(callerTokenId, hapInfo) != 0) {
        MMS_LOGE("GetHapTokenInfo failed for token: %{public}u", callerTokenId);
        return false;
    }
    // stat /proc/<pid>: a failed stat means the process is gone (or pid is invalid).
    std::ostringstream procPath;
    procPath << "/proc/" << callerPid;
    struct stat procStat;
    if (stat(procPath.str().c_str(), &procStat) != 0) {
        MMS_LOGE("Caller process is not alive, pid=%{public}d", callerPid);
        return false;
    }
    if (procStat.st_uid != static_cast<uid_t>(hapInfo.uid)) {
        MMS_LOGE("Caller pid uid does not match token uid, pid=%{public}d", callerPid);
        return false;
    }
    return true;
}

int32_t ModelManagerService::DownloadByAuth(const ModelDownloadInfo &info,
    int32_t authResult)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");

    MMS_CHECK_RETURN_LOGE(VerifyAuthPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    if (authResult != static_cast<int32_t>(DownloadAuthResult::AUTHORIZED) &&
        authResult != static_cast<int32_t>(DownloadAuthResult::DENIED)) {
        MMS_LOGE("Invalid authResult: %{public}d", authResult);
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }

    MMS_LOGI("DownloadByAuth modelName=%{public}s, authResult=%{public}d",
        info.GetName().c_str(), authResult);
    int32_t userId = MmsCommonEventManager::GetInstance().GetActiveUserId();
    std::string reqKey = ModelAuthManager::MakeAuthKey(info.GetName(), userId);
    return ModelAuthManager::GetInstance().HandleAuthResult(reqKey, authResult);
}

int32_t ModelManagerService::LoadModel(const std::string &modelName, const MmsModelRuntimeConfig &config)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyRuntimePermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    auto *runtimeAdapter = MmsSoLoader::GetInstance().GetRuntimeAdapter();
    MMS_CHECK_RETURN_LOGE(runtimeAdapter != nullptr, static_cast<int32_t>(MMSError::E_NULL_POINTER),
        "runtimeAdapter is null");

    MMS_LOGI("LoadModel modelName=%{public}s", modelName.c_str());
    ModelConfig modelConfig;
    std::string modelPath = ModelConfigManager::GetInstance().GetInstalledModelPath(
        modelName, config.modelFile_, modelConfig);
    if (modelPath.empty()) {
        MMS_LOGE("Model file not found in config, modelName=%{public}s", modelName.c_str());
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND);
    }
    int32_t deviceId = config.devices_.empty() ? 0 : static_cast<int32_t>(config.devices_[0]);

    return runtimeAdapter->LoadModelInstance(modelName, modelPath, deviceId,
        static_cast<int32_t>(modelConfig.modelType));
}

int32_t ModelManagerService::RunModel(const std::string &modelName,
    const std::vector<std::vector<uint8_t>> &input,
    std::vector<std::vector<float>> &output)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyRuntimePermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    auto *runtimeAdapter = MmsSoLoader::GetInstance().GetRuntimeAdapter();
    MMS_CHECK_RETURN_LOGE(runtimeAdapter != nullptr, static_cast<int32_t>(MMSError::E_NULL_POINTER),
        "runtimeAdapter is null");

    MMS_LOGI("RunModel modelName=%{public}s", modelName.c_str());
    return runtimeAdapter->RunModelInstance(modelName, input, output);
}

int32_t ModelManagerService::RunModel(const std::string &modelName, int inputFd, int inputSize, int outputFd,
    int outputSize)
{
    auto closeFds = [inputFd, outputFd]() {
        if (inputFd >= 0) {
            close(inputFd);
        }
        if (outputFd >= 0) {
            close(outputFd);
        }
    };
    if (!isInitialized_) {
        MMS_LOGE("Mms Service not init");
        closeFds();
        return static_cast<int32_t>(MMSError::E_NOT_INIT);
    }
    if (!VerifyRuntimePermission()) {
        MMS_LOGE("Check permission failed");
        closeFds();
        return static_cast<int32_t>(MMSError::E_NO_PERMISSION);
    }

    auto *runtimeAdapter = MmsSoLoader::GetInstance().GetRuntimeAdapter();
    if (runtimeAdapter == nullptr) {
        MMS_LOGE("runtimeAdapter is null");
        closeFds();
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }

    // Validate caller-controlled fds and sizes before handing them to the runtime adapter, which
    // uses them for mmap/read lengths. Reject negative fds and non-positive or oversized lengths.
    constexpr int32_t MAX_RUNMODEL_FD_SIZE = 512 * 1024 * 1024; // 512 MB safety bound
    if (inputFd < 0 || outputFd < 0 || inputSize <= 0 || outputSize <= 0 ||
        inputSize > MAX_RUNMODEL_FD_SIZE || outputSize > MAX_RUNMODEL_FD_SIZE) {
        MMS_LOGE("Invalid fd or size: inputFd=%{public}d, inputSize=%{public}d, outputFd=%{public}d, "
            "outputSize=%{public}d", inputFd, inputSize, outputFd, outputSize);
        closeFds();
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    if (fcntl(inputFd, F_GETFD) < 0 || fcntl(outputFd, F_GETFD) < 0) {
        MMS_LOGE("Invalid file descriptor passed to RunModel");
        closeFds();
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }

    MMS_LOGI("RunModelWithFd modelName=%{public}s", modelName.c_str());

    int32_t ret = runtimeAdapter->RunModelInstanceWithFd(modelName, inputFd, inputSize, outputFd, outputSize);
    closeFds();
    return ret;
}

int32_t ModelManagerService::UnloadModel(const std::string &modelName)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyRuntimePermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    auto *runtimeAdapter = MmsSoLoader::GetInstance().GetRuntimeAdapter();
    MMS_CHECK_RETURN_LOGE(runtimeAdapter != nullptr, static_cast<int32_t>(MMSError::E_NULL_POINTER),
        "runtimeAdapter is null");

    MMS_LOGI("UnloadModel modelName=%{public}s", modelName.c_str());
    return runtimeAdapter->UnloadModelInstance(modelName);
}

void ModelManagerService::OnStart()
{
    MMS_LOGI("Start data computation analysis service");

    if (Init() != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Init failed");
    }
    MMSTimer::GetInstance().SetKeepAliveChecker(
        []() {
            bool hasPendingAuth = ModelAuthManager::GetInstance().HasPendingAuthRequest();
            bool isDownloading = ModelDownloadManager::GetInstance().IsDownloading();
            bool hasActiveDeployment = ModelStatusManager::GetInstance().HasActiveDeployment();
            if (hasPendingAuth || isDownloading || hasActiveDeployment) {
                MMS_LOGI("Keep alive: auth=%{public}d, downloading=%{public}d, deploying=%{public}d",
                    hasPendingAuth, isDownloading, hasActiveDeployment);
                return true;
            }
            return false;
        });
    if (!Publish(this)) {
        MMS_LOGE("Failed to publish SA");
        MMSTimer::GetInstance().DelayUnloadSA();
        return;
    }
    MMSTimer::GetInstance().DelayUnloadSA();
    MMS_LOGI("Start success");
}

void ModelManagerService::OnStop()
{
    bool isDownloading = ModelDownloadManager::GetInstance().IsDownloading();
    bool hasActiveDeployment = ModelStatusManager::GetInstance().HasActiveDeployment();
    if (isDownloading || hasActiveDeployment) {
        MMS_LOGW("SA stopping while deployment active: downloading=%{public}d, deploying=%{public}d",
            isDownloading, hasActiveDeployment);
    }
    MmsCommonEventManager::GetInstance().UnSubscribe();
    auto *adapter = MmsSoLoader::GetInstance().GetRuntimeAdapter();
    if (adapter != nullptr) {
        adapter->DestroyAllInstances();
    }
    ModelFileManager::GetInstance().Deinit();
    MMSTimer::GetInstance().CancelAllTimer();
    MmsSoLoader::GetInstance().UnloadAdapters();
}

int32_t ModelManagerService::CallbackEnter([[maybe_unused]] uint32_t code)
{
    MMSTimer::GetInstance().DelayUnloadSA();
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelManagerService::CallbackExit([[maybe_unused]] uint32_t code, [[maybe_unused]] int32_t result)
{
    return static_cast<int32_t>(MMSError::E_OK);
}
}  // namespace ModelManagerService
}  // namespace OHOS
