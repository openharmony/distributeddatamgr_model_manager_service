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
#include "tokenid_kit.h"
#include "common.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "ipc_skeleton.h"
#include "model_file_manager.h"
#include "model_download_manager.h"
#ifdef MMS_USE_CLOUD_CONFIG
#include "cloud_config_manager.h"
#endif
#include "model_status_manager.h"
#include "model_config_manager.h"
#include "mms_event_subscriber.h"
#include "model_auth_manager.h"
#include "model_aging_manager.h"
#include "model_telemetry_manager.h"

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
    MMS_LOGI("Model Manager Service init");
    // 1. Subscribe system events first, before any singleton (e.g. ModelDownloadManager)
    //    is constructed, because those singletons call RegisterEvent in their constructors
    //    and require instance_ to be non-null.
    MmsCommonEventManager::GetInstance().Subscribe();

    // 2. Load the download adapter SO
    int32_t ret = MmsExtendLoader::GetInstance().LoadExtends();
    if (ret != 0) {
        MMS_LOGE("Load extends failed, ret=%{public}d", ret);
        return ret;
    }

    // 3. Inject the loaded download adapter into ModelDownloadManager
    auto *downloadExtend = MmsExtendLoader::GetInstance().GetDownloadExtend();
    if (downloadExtend != nullptr) {
        ModelDownloadManager::GetInstance().SetDownloadExtend(downloadExtend);
    } else {
        MMS_LOGW("downloadExtend is null, OTA features unavailable");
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

bool ModelManagerService::VerifyDownloadPermission()
{
    auto tokenId = IPCSkeleton::GetCallingTokenID();
    int32_t ret = Security::AccessToken::AccessTokenKit::VerifyAccessToken(tokenId, PERMISSION_MMS_AUTH_MODEL);
    if (ret == Security::AccessToken::PermissionState::PERMISSION_GRANTED) {
        return true;
    }
    ret = Security::AccessToken::AccessTokenKit::VerifyAccessToken(tokenId, PERMISSION_MMS_OTA);
    MMS_CHECK_RETURN_LOGE(ret == Security::AccessToken::PermissionState::PERMISSION_GRANTED, false,
        "permission denied, perm=%{public}s", PERMISSION_MMS_OTA.c_str());
    // Download-permission callers must be system apps or system services (native processes).
    auto tokenType = Security::AccessToken::AccessTokenKit::GetTokenTypeFlag(tokenId);
    if (tokenType == Security::AccessToken::ATokenTypeEnum::TOKEN_NATIVE) {
        return true;
    }
    if (tokenType == Security::AccessToken::ATokenTypeEnum::TOKEN_HAP) {
        bool isSystemApp = Security::AccessToken::TokenIdKit::IsSystemAppByFullTokenID(tokenId);
        MMS_CHECK_RETURN_LOGE(isSystemApp, false, "caller is not system app, tokenId=%{public}u", tokenId);
        return true;
    }
    MMS_LOGE("unsupported token type=%{public}d", static_cast<int32_t>(tokenType));
    return false;
}

bool ModelManagerService::VerifyRuntimePermission()
{
    auto tokenId = IPCSkeleton::GetCallingTokenID();
    int32_t ret = Security::AccessToken::AccessTokenKit::VerifyAccessToken(tokenId, PERMISSION_MMS_RUNTIME);
    MMS_CHECK_RETURN_LOGE(ret == Security::AccessToken::PermissionState::PERMISSION_GRANTED, false,
        "permission denied, perm=%{public}s", PERMISSION_MMS_RUNTIME.c_str());
    // Runtime-permission callers must be system apps or system services (native processes).
    auto tokenType = Security::AccessToken::AccessTokenKit::GetTokenTypeFlag(tokenId);
    if (tokenType == Security::AccessToken::ATokenTypeEnum::TOKEN_NATIVE) {
        return true;
    }
    if (tokenType == Security::AccessToken::ATokenTypeEnum::TOKEN_HAP) {
        bool isSystemApp = Security::AccessToken::TokenIdKit::IsSystemAppByFullTokenID(tokenId);
        MMS_CHECK_RETURN_LOGE(isSystemApp, false, "caller is not system app, tokenId=%{public}u", tokenId);
        return true;
    }
    MMS_LOGE("unsupported token type=%{public}d", static_cast<int32_t>(tokenType));
    return false;
}

bool ModelManagerService::VerifyDeletePermission()
{
    auto tokenId = IPCSkeleton::GetCallingTokenID();
    int32_t ret = Security::AccessToken::AccessTokenKit::VerifyAccessToken(tokenId,
        PERMISSION_MMS_DELETE_MODEL_FILE);
    MMS_CHECK_RETURN_LOGE(ret == Security::AccessToken::PermissionState::PERMISSION_GRANTED, false,
        "permission denied, perm=%{public}s", PERMISSION_MMS_DELETE_MODEL_FILE.c_str());
    auto tokenType = Security::AccessToken::AccessTokenKit::GetTokenTypeFlag(tokenId);
    if (tokenType == Security::AccessToken::ATokenTypeEnum::TOKEN_NATIVE) {
        return true;
    }
    if (tokenType == Security::AccessToken::ATokenTypeEnum::TOKEN_HAP) {
        bool isSystemApp = Security::AccessToken::TokenIdKit::IsSystemAppByFullTokenID(tokenId);
        MMS_CHECK_RETURN_LOGE(isSystemApp, false, "caller is not system app, tokenId=%{public}u", tokenId);
        return true;
    }
    MMS_LOGE("unsupported token type=%{public}d", static_cast<int32_t>(tokenType));
    return false;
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
    MMS_CHECK_RETURN_LOGE(VerifyDownloadPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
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
            auto deathRecipient = sptr<ClientDeathRecipient>::MakeSptr(pid, this);
            statusCallback->AsObject()->AddDeathRecipient(deathRecipient);
            deathRecipients_[pid] = deathRecipient;
        }
    }

    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelManagerService::UnregisterStatusCallback(const ModelDownloadInfo &info)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyDownloadPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    MMS_LOGI("Unregister modelName=%{public}s", info.GetName().c_str());

    pid_t pid = IPCSkeleton::GetCallingPid();
    (void)ServiceCallbackManager::GetInstance()->UnregisterCallback(pid, info.GetName());
    return ModelFileManager::GetInstance().UnregisterStatusCallback(info);
}

int32_t ModelManagerService::CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyDownloadPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    MMS_LOGI("Check update modelName=%{public}s", modelInfo.GetName().c_str());
#ifdef MMS_USE_CLOUD_CONFIG
    // Pull the cloud support list on each check (at most once per 24h); a
    // failed/not-due fetch simply falls through to the current local list.
    bool refreshed = CloudConfigManager::GetInstance().RefreshForCheckUpdate();
    MMS_LOGI("Cloud list refreshed for check: %{public}d", refreshed);
#endif
    int32_t ret = ModelFileManager::GetInstance().CheckModelNeedUpdate(modelInfo, isUpdateAvailable);
    MMS_LOGI("Check update result: %{public}d, needUpdate=%{public}d", ret, isUpdateAvailable);
    return ret;
}

int32_t ModelManagerService::GetInstallInfo(const std::string &modelName, ModelDownloadInfo &modelInfo)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyDownloadPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    MMS_LOGI("GetInstallInfo modelName=%{public}s", modelName.c_str());
    return ModelFileManager::GetInstance().GetInstallModelInfo(modelName, modelInfo);
}

int32_t ModelManagerService::GetModelList(std::vector<ModelDownloadInfo> &modelInfos)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    // GetModelList 是只读查询，仅校验 AUTH_MODEL_DOWNLOAD（PERMISSION_MMS_AUTH_MODEL），
    // 不再回退历史 DCAS_OTA_PERMISSION，与 spec BR-1 的查询权限一致
    MMS_CHECK_RETURN_LOGE(VerifyAuthPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    MMS_LOGI("GetModelList");
    return ModelFileManager::GetInstance().GetModelList(modelInfos);
}

int32_t ModelManagerService::CleanModel(const ModelDownloadInfo &modelInfo)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyDeletePermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    MMS_LOGI("CleanModel modelName=%{public}s", modelInfo.GetName().c_str());
    return ModelFileManager::GetInstance().CleanModel(modelInfo);
}

int32_t ModelManagerService::Download(const ModelDownloadInfo &modelInfo)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyDownloadPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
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

    MMS_LOGI("DownloadByCaller modelName=%{public}s, callerPid=%{public}d", modelInfo.GetName().c_str(), callerPid);
    return ModelFileManager::GetInstance().DownloadByCaller(modelInfo, callerPid, callerTokenId);
}

int32_t ModelManagerService::Cancel(const ModelDownloadInfo &modelInfo)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyDownloadPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    MMS_LOGI("Cancel modelName=%{public}s", modelInfo.GetName().c_str());
    return ModelFileManager::GetInstance().Cancel(modelInfo);
}

int32_t ModelManagerService::Pause(const ModelDownloadInfo &modelInfo)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyDownloadPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    MMS_LOGI("Pause modelName=%{public}s", modelInfo.GetName().c_str());
    return ModelFileManager::GetInstance().Pause(modelInfo);
}

int32_t ModelManagerService::Resume(const ModelDownloadInfo &modelInfo)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyDownloadPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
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

int32_t ModelManagerService::ReportModelUsage(const std::string &modelName)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyDownloadPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");
    if (modelName.empty() || modelName.length() > ModelTelemetryManager::MAX_MODEL_NAME_LENGTH) {
        MMS_LOGE("ReportModelUsage failed: invalid modelName.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    MMS_LOGI("ReportModelUsage modelName=%{public}s", modelName.c_str());
    return ModelTelemetryManager::GetInstance().ReportModelUsage(modelName);
}

int32_t ModelManagerService::DownloadByAuth(const ModelDownloadInfo &info,
    int32_t authResult)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");

    MMS_CHECK_RETURN_LOGE(VerifyAuthPermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    if (!IsValidDownloadAuthResult(authResult)) {
        MMS_LOGE("Invalid authResult: %{public}d", authResult);
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    // Rejected here as well, before any authorization record is touched:
    // ModelFileManager rejects it too, and the service entry must not depend
    // on that for its own parameter check.
    if (info.GetName().empty()) {
        MMS_LOGE("DownloadByAuth failed: modelName is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }

    // The auth result comes from the integrating business's own dialog and is
    // applied by ModelFileManager. ModelAuthManager::HandleAuthResult only
    // serves the dialog requested by MMS itself (Download/DownloadByCaller).
    MMS_LOGI("DownloadByAuth modelName=%{public}s, authResult=%{public}d", info.GetName().c_str(), authResult);
    return ModelFileManager::GetInstance().DownloadByAuth(info, static_cast<DownloadAuthResult>(authResult));
}

int32_t ModelManagerService::LoadModel(const std::string &modelName, const MmsModelRuntimeConfig &config)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyRuntimePermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    auto *runtimeExtend = MmsExtendLoader::GetInstance().GetRuntimeExtend();
    MMS_CHECK_RETURN_LOGE(runtimeExtend != nullptr, static_cast<int32_t>(MMSError::E_NULL_POINTER),
        "runtimeExtend is null");

    MMS_LOGI("LoadModel modelName=%{public}s", modelName.c_str());
    ModelConfig modelConfig;
    std::string modelPath = ModelConfigManager::GetInstance().GetInstalledModelPath(
        modelName, config.modelFile_, modelConfig);
    if (modelPath.empty()) {
        MMS_LOGE("Model file not found in config, modelName=%{public}s", modelName.c_str());
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND);
    }
    int32_t deviceId = config.devices_.empty() ? 0 : static_cast<int32_t>(config.devices_[0]);

    return runtimeExtend->LoadModelInstance(modelName, modelPath, deviceId,
        static_cast<int32_t>(modelConfig.modelType));
}

int32_t ModelManagerService::RunModel(const std::string &modelName,
    const std::vector<std::vector<uint8_t>> &input,
    std::vector<std::vector<float>> &output)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyRuntimePermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    auto *runtimeExtend = MmsExtendLoader::GetInstance().GetRuntimeExtend();
    MMS_CHECK_RETURN_LOGE(runtimeExtend != nullptr, static_cast<int32_t>(MMSError::E_NULL_POINTER),
        "runtimeExtend is null");

    MMS_LOGI("RunModel modelName=%{public}s", modelName.c_str());
    return runtimeExtend->RunModelInstance(modelName, input, output);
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

    auto *runtimeExtend = MmsExtendLoader::GetInstance().GetRuntimeExtend();
    if (runtimeExtend == nullptr) {
        MMS_LOGE("runtimeExtend is null");
        closeFds();
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }

    MMS_LOGI("RunModelWithFd modelName=%{public}s", modelName.c_str());

    int32_t ret = runtimeExtend->RunModelInstanceWithFd(modelName, inputFd, inputSize, outputFd, outputSize);
    closeFds();
    return ret;
}

int32_t ModelManagerService::UnloadModel(const std::string &modelName)
{
    MMS_CHECK_RETURN_LOGE(isInitialized_, static_cast<int32_t>(MMSError::E_NOT_INIT), "Mms Service not init");
    MMS_CHECK_RETURN_LOGE(VerifyRuntimePermission(), static_cast<int32_t>(MMSError::E_NO_PERMISSION),
        "Check permission failed");

    auto *runtimeExtend = MmsExtendLoader::GetInstance().GetRuntimeExtend();
    MMS_CHECK_RETURN_LOGE(runtimeExtend != nullptr, static_cast<int32_t>(MMSError::E_NULL_POINTER),
        "runtimeExtend is null");

    MMS_LOGI("UnloadModel modelName=%{public}s", modelName.c_str());
    return runtimeExtend->UnloadModelInstance(modelName);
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
    auto *extend = MmsExtendLoader::GetInstance().GetRuntimeExtendIfLoaded();
    if (extend != nullptr) {
        extend->DestroyAllInstances();
    }
    // Run model aging scan before deployment state is deinitialized: scan is
    // internally gated by the settings switch and the 24h minimum interval.
    // Aging may delete models; flush telemetry afterwards so deletion records
    // (once captured) are reported before the stores are deinitialized.
    ModelAgingManager::GetInstance().RunAgingScan();
    int32_t flushRet = ModelTelemetryManager::GetInstance().FlushAndClear();
    if (flushRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Flush telemetry on stop failed, ret=%{public}d", flushRet);
    }
    ModelFileManager::GetInstance().Deinit();
    MMSTimer::GetInstance().CancelAllTimer();
    MmsExtendLoader::GetInstance().UnloadExtends();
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
