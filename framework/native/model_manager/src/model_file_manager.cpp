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

#include <model_file_manager.h>

#include <fstream>
#include <sstream>
#include <system_error>
#include <cinttypes>

#include "common.h"
#include "common_utils.h"
#include "mms_error_code.h"
#include "mms_event_subscriber.h"
#include "mms_logger.h"
#include "file_utils.h"
#include "model_download_manager.h"
#include "cloud_config_manager.h"
#include "model_status_manager.h"
#include "preference_manager.h"
#include "parameters.h"
#include "ipc_skeleton.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
constexpr int32_t SHORT_TIME = 1;  // 1 ms
const std::string MMS_OTA_MODEL_PATH = std::string(MMS_SERVICE_BOX_PATH) + "models/";
const std::string MODEL_STATUS_CHANGE = "ModelStatusChange";
}

ModelFileManager &ModelFileManager::GetInstance()
{
    static ModelFileManager instance;
    return instance;
}

void ModelFileManager::NotifyDownloadStatusToBusiness(int32_t errCode, const ModelDownloadInfo &info)
{
    sptr<IModelStatusCallback> callback = nullptr;
    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        auto it = callbacks_.find(info.GetName());
        if (it == callbacks_.end()) {
            MMS_LOGW("Model: %{public}s not register callback", info.GetName().c_str());
            return;
        }
        callback = it->second;
    }
    if (callback != nullptr) {
        auto task = [errCode, info, callback](const std::string &name) {
            callback->OnModelStatusChanged(errCode, info);
        };
        MMSTimer::GetInstance().StartTimer(MODEL_STATUS_CHANGE, SHORT_TIME, task);
    }

    MMSTimer::GetInstance().DelayUnloadSA();
}

int32_t ModelFileManager::DownLoadCallback(int32_t errCode, ModelDownloadInfo &info)
{
    ModelStatus modelStatus = info.GetStatus();

    int32_t ret = ModelStatusManager::GetInstance().SetModelStatus(info.GetName(), modelStatus);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Model download callback update model status failed");
        info.SetStatus(ModelStatus::DOWNLOAD_FAILED);
        NotifyDownloadStatusToBusiness(ret, info);
        return ret;
    }
    // Only download new model success will report ready status
    if (info.GetStatus() == ModelStatus::READY) {
        ret = FlushModelInfoToConfig(info);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGE("Flush model config failed");
            info.SetStatus(ModelStatus::INSTALL_FAILED);
            ret = ModelStatusManager::GetInstance().SetModelStatus(info.GetName(), ModelStatus::INSTALL_FAILED);
            if (ret != static_cast<int32_t>(MMSError::E_OK)) {
                MMS_LOGW("Set model install failed status failed");
            }
            NotifyDownloadStatusToBusiness(ret, info);
            return ret;
        }
        {
            std::lock_guard<std::recursive_mutex> lock(mutex_);
            modelNewVersions_[info.GetName()] = "";
        }
        // Remove all users' auth files after download completes
        // Auth is one-time only; next update requires re-authorization
        ModelAuthManager::GetInstance().RemoveAllAuthFiles(info.GetName());
        MMS_LOGI("Model: %{public}s install success", info.GetName().c_str());
    }
    NotifyDownloadStatusToBusiness(errCode, info);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::Init()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!PreferenceManager::GetInstance().InitPreference()) {  // TOCHECK: migration
        MMS_LOGE("Init preference failed");
        return static_cast<int32_t>(MMSError::E_INIT_FAILED);
    }

    int32_t ret = ModelConfigManager::GetInstance().InitModelConfig();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Init model config manager failed");
        return ret;
    }

    DeleteUnusedModel();

    ret = ModelStatusManager::GetInstance().InitModelStatus();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Init model status manager failed");
        return ret;
    }

    InitAllModelUpdateStatus();
    auto callback = [](int32_t status, ModelDownloadInfo &info) {
        return ModelFileManager::GetInstance().DownLoadCallback(status, info);
    };
    ModelDownloadManager::GetInstance().RegisterDownloadCallback(callback);
    auto authCheck = [](const std::string &modelName) {
        int32_t userId = MmsCommonEventManager::GetInstance().GetActiveUserId();
        return ModelAuthManager::GetInstance().IsAuthorized(modelName, userId);
    };
    ModelDownloadManager::GetInstance().RegisterAuthCheckFunc(authCheck);
    CommonUtils::InitDataValue();
    MMS_LOGI("Model file manager init success");
    return static_cast<int32_t>(MMSError::E_OK);
}

void ModelFileManager::Deinit()
{
    PreferenceManager::GetInstance().ClosePreferences();  // TOCHECK: migration
}

void ModelFileManager::DeleteUnusedModel()
{
    std::vector<ModelConfig> unusedModels;
    std::error_code ec;
    auto dirIter = std::filesystem::directory_iterator(MMS_OTA_MODEL_PATH, ec);
    if (ec) {
        MMS_LOGE("Failed to read models directory");
        return;
    }
    for (const auto &entry : dirIter) {
        // The HTTPS download path stages "<modelName>.zip" files directly
        // under models/. They are temporary packages, never model directories,
        // so skip both regular files and anything ending with .zip.
        if (!entry.is_directory() || entry.path().extension() == ".zip") {
            continue;
        }
        std::string modelName = entry.path().filename().string();
        ModelConfig romConfig;
        if (ModelConfigManager::GetInstance().IsModelSupported(modelName, romConfig)) {
            continue;
        }

        MMS_LOGI("Start delete unused model: %{public}s", modelName.c_str());
        if (FileUtils::DeleteDir(entry.path())) {
            MMS_LOGI("Successfully delete unused model: %{public}s", modelName.c_str());
        } else {
            MMS_LOGW("Failed to delete unused model: %{public}s", modelName.c_str());
        }
        (void)PreferenceManager::GetInstance().RemovePreference(
            PREF_KEY_INSTALL_VERSION_PREFIX + modelName);  // TOCHECK: migration
        unusedModels.push_back(romConfig);
    }

    if (unusedModels.empty()) {
        MMS_LOGI("No unused model to delete");
        return;
    }
    // Remove unused models from config
    int32_t ret = ModelConfigManager::GetInstance().FlushModelConfig(unusedModels, false);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Flush model config failed");
        return;
    }
    MMS_LOGI("Delete unused model success");
}

void ModelFileManager::InitAllModelUpdateStatus()
{
    std::vector<ModelConfig> modelConfigs;
    ModelConfigManager::GetInstance().GetAllModelConfig(modelConfigs);
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    for (auto config : modelConfigs) {
        modelNewVersions_[config.modelName] = "";
    }
}

int32_t ModelFileManager::FlushModelInfoToConfig(const ModelDownloadInfo &modelInfo)
{
    MMS_LOGI("ModelFileManager::FlushModelInfoToConfig, model = %{public}s, modelInfo.GetVersion() = %{public}s",
        modelInfo.GetName().c_str(), modelInfo.GetVersion().c_str());
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ModelConfig modelConfig;
    int32_t ret = ModelConfigManager::GetInstance().GetInstallModelConfig(modelInfo.GetName(), modelConfig);
    if (ret == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)) {
        MMS_LOGE("Not find install model info");
        return ret;
    }
    modelConfig.modelVersionCode = modelInfo.GetVersion();
    modelConfig.modelEnable = modelInfo.IsEnable();

    std::vector<ModelConfig> models;
    models.push_back(modelConfig);
    ret = ModelConfigManager::GetInstance().FlushModelConfig(models, true);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Flush model config failed");
        return ret;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::CheckModelInfoAndState(const ModelDownloadInfo &info, ModelStatus &currentStatus,
                                                 ModelConfig &romConfig)
{
    if (!ModelConfigManager::GetInstance().IsModelSupported(info.GetName(), romConfig)) {
        MMS_LOGE("Model not support");
        return static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT);
    }

    currentStatus = ModelStatusManager::GetInstance().GetModelStatus(info.GetName());
    if (currentStatus == ModelStatus::UNKNOWN) {
        MMS_LOGE("Model status is unkown");
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INVALID_STATUS);
    }
    if (currentStatus == ModelStatus::INSTALLING || currentStatus == ModelStatus::COPYING) {
        MMS_LOGE("Model is copying or installing, not allow operate");
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INSTALLING);
    }

    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::CheckDownloadParam(const ModelDownloadInfo &info)
{
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::GetCloudRomDownloadPath(const std::string &modelName, std::string &downloadPath)
{
    std::string productVersion = OHOS::system::GetParameter(PRODUCT_VERSION_KEY, "");
    if (productVersion.empty()) {
        return static_cast<int32_t>(MMSError::MANAGE_E_CLOUD_ROM_GET_VERSION_CONFIG_FAILED);
    }
    downloadPath = FileUtils::NormalizePath(CLOUD_ROM_PATH + productVersion + "/" + modelName + "/");
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::GetInstallModelInfo(const std::string &modelName, ModelDownloadInfo &modelInfo)
{
    MMS_CHECK_RETURN_LOGE(!modelName.empty(), static_cast<int32_t>(MMSError::E_INVALID_PARAM), "ModelName is empty");

    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ModelConfig modelConfig;
    int32_t ret = ModelConfigManager::GetInstance().GetInstallModelConfig(modelName, modelConfig);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Not find install model info");

    modelInfo.SetName(modelConfig.modelName)
        .SetVersion(modelConfig.modelVersionCode)
        .SetIsEnabled(modelConfig.modelEnable)
        .SetStatus(ModelStatusManager::GetInstance().GetModelStatus(modelConfig.modelName));

    std::string path;
    if (modelConfig.romInstall) {
        path = modelConfig.romPath;
    } else {
        if (modelConfig.updateType == UpdateType::HTTPS) {
            // HTTPS only: report the install directory whose version uses
            // underscores (v<major>_<minor>_<patch>), matching extraction.
            ModelVersion version = ParseModelVersion(modelConfig.modelVersionCode);
            std::string versionDir = version.valid
                ? FormatModelVersionDir(version.major, version.minor, version.patch)
                : modelConfig.modelVersionCode;
            path = FileUtils::NormalizePath(modelConfig.otaPath + "/" + versionDir + "/");
        } else if (modelConfig.updateType == UpdateType::PLUGIN) {
            path = FileUtils::NormalizePath(modelConfig.otaPath + "/" + modelConfig.modelVersionCode + "/");
        } else {
            int32_t ret = GetCloudRomDownloadPath(modelConfig.modelName, path);
            MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Product version is empty");
        }
    }
    MMS_LOGI("[GetInstallModelInfo] model: %{public}s", modelConfig.modelName.c_str());
    modelInfo.SetPath(path);

    return static_cast<int32_t>(MMSError::E_OK);
}

bool ModelFileManager::CheckModelNeedUpdate(ModelDownloadInfo &info)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ModelConfig romConfig;
    std::string modelName = info.GetName();
    if (!ModelConfigManager::GetInstance().IsModelSupported(modelName, romConfig)) {
        MMS_LOGE("Model not support");
        return false;
    }
    ModelConfig modelConfig;
    int32_t ret = ModelConfigManager::GetInstance().GetInstallModelConfig(modelName, modelConfig);
    MMS_CHECK_RETURN_LOGE(ret != static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND), false,
        "Model not support");

    if (modelConfig.updateType != UpdateType::HTTPS &&
        romConfig.network == NetworkType::NETWORK_ONLY_WIFI &&
        CommonUtils::CheckWlanState() != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("WLAN not available for model: %{public}s", modelName.c_str());
        return false;
    }
    MMS_LOGI("Install model version :%{public}s", modelConfig.modelVersionCode.c_str());
    bool needUpdate = false;
    if (modelConfig.updateType == UpdateType::PLUGIN) {
        needUpdate = CheckPluginUpdateNeeded(modelConfig, info);
    } else if (modelConfig.updateType == UpdateType::HTTPS) {
        needUpdate = CheckHttpsUpdateNeeded(modelConfig, info);
    } else {
        needUpdate = CheckCloudRomUpdateNeeded(modelConfig, info);
    }

    modelSizes_[modelName] = info.GetModelSize();
    return needUpdate;
}

bool ModelFileManager::CheckHttpsUpdateNeeded(const ModelConfig &modelConfig, ModelDownloadInfo &info)
{
    modelNewVersions_[info.GetName()] = "";
    int32_t ret = ModelDownloadManager::GetInstance().GetModelUpdateInfo(modelConfig, info);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Check HTTPS model need update failed");
        return false;
    }
    if (info.GetStatus() == ModelStatus::NEED_UPDATE) {
        MMS_LOGI("HTTPS model need update, target: %{public}s", info.GetVersion().c_str());
        modelNewVersions_[info.GetName()] = info.GetVersion();
        return true;
    }
    return false;
}

bool ModelFileManager::CheckPluginUpdateNeeded(const ModelConfig &modelConfig, ModelDownloadInfo &info)
{
    int32_t ret = ModelDownloadManager::GetInstance().GetModelUpdateInfo(modelConfig, info);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Check Plugin model need update failed");
        return false;
    }

    modelNewVersions_[info.GetName()] = "";
    
    if (info.GetStatus() == ModelStatus::NEED_UPDATE) {
        MMS_LOGI("Plugin model need update, new version: %{public}s", info.GetVersion().c_str());
        modelNewVersions_[info.GetName()] = info.GetVersion();
        return true;
    }
    return false;
}

bool ModelFileManager::CheckCloudRomUpdateNeeded(const ModelConfig &modelConfig, ModelDownloadInfo &info)
{
    MMS_LOGI("Check CloudRom model need update, model: %{public}s", info.GetName().c_str());
    modelNewVersions_[info.GetName()] = "";
    int32_t ret = ModelDownloadManager::GetInstance().GetUpdateInfo(modelConfig, info);

    // READY状态就不需要更新了
    if (info.GetStatus() == ModelStatus::READY) {
        MMS_LOGI("CloudROM model %{public}s already downloaded, skip download", info.GetName().c_str());
        return false;
    }
    // INSTALLING状态也不需要更新了
    if (info.GetStatus() == ModelStatus::INSTALLING) {
        MMS_LOGI("CloudROM model %{public}s is INSTALLING", info.GetName().c_str());
        return false;
    }
    // DOWNLOADING 状态需要注册回调
    if (info.GetStatus() == ModelStatus::DOWNLOADING) {
        MMS_LOGI("CloudROM model %{public}s is DOWNLOADING, register callback", info.GetName().c_str());
        ret = ModelDownloadManager::GetInstance().EnsureDownloadCallback(modelConfig);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Register CloudRom download callback failed, ret=%{public}d", ret);
        }
        return true;
    }

    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Check CloudRom model need update failed");
        return false;
    }
    // 没有新版本，返回false
    if (info.GetStatus() != ModelStatus::NEED_UPDATE) {
        return false;
    }

    // 其他CloudROM状态均需要更新
    MMS_LOGI("HOTA Model need update, new version: %{public}s, modelStatus: %{public}d, modelSize: %{public}" PRIu64,
        info.GetVersion().c_str(), info.GetStatus(), info.GetModelSize());
    modelNewVersions_[info.GetName()] = info.GetVersion();
    return true;
}

int32_t ModelFileManager::DownloadModel(const ModelDownloadInfo &info)
{
    return DownloadModelInner(info, false, IPCSkeleton::GetCallingPid(), IPCSkeleton::GetCallingTokenID());
}

int32_t ModelFileManager::TriggerAuthDownload(const ModelDownloadInfo &info, int32_t callerPid, uint32_t callerTokenId)
{
    return DownloadModelInner(info, false, callerPid, callerTokenId);
}

int32_t ModelFileManager::DownloadModelInner(const ModelDownloadInfo &info, bool skipAuth, int32_t callerPid,
    uint32_t callerTokenId)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ModelStatus currentStatus;
    ModelConfig romConfig;
    int32_t ret = ValidateForDownload(info, currentStatus, romConfig);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Invalid model info or download state");
    if (currentStatus == ModelStatus::DOWNLOADING) {
        MMS_LOGW("Model is in downloading, no need download");
        return static_cast<int32_t>(MMSError::E_OK);
    }

    bool isHttpDownload = !ModelDownloadManager::GetInstance().HasDownloadAdapter();
    ModelDownloadInfo modelInfo(info.GetName());
    if (isHttpDownload) {
        FillInstalledBaseline(romConfig, info.GetName());
        if (romConfig.updateType == UpdateType::HTTPS) {
            ret = PrepareHttpsTarget(romConfig, info.GetName());
            if (ret != static_cast<int32_t>(MMSError::E_OK)) {
                return ret;
            }
        } else {
            // Cloud descriptor may overwrite the running target in async prepare.
            modelNewVersions_[info.GetName()] = romConfig.modelVersionCode;
        }
    } else if (modelNewVersions_[info.GetName()].empty() && !CheckModelNeedUpdate(modelInfo)) {
        MMS_LOGE("No new version model to download");
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NO_NEW_VERSION);
    }

    ret = EnsureCellularAuth(info, romConfig, skipAuth, callerPid, callerTokenId);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "Cellular auth not granted for %{public}s", info.GetName().c_str());

    romConfig.modelVersionCode = modelNewVersions_[info.GetName()];
    ret = ResolveDownloadPaths(romConfig, isHttpDownload);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Resolve download paths failed");
    return StartDownloadOrResume(info, romConfig, currentStatus, skipAuth);
}

int32_t ModelFileManager::ValidateForDownload(const ModelDownloadInfo &info, ModelStatus &currentStatus,
    ModelConfig &romConfig)
{
    int32_t ret = CheckModelInfoAndState(info, currentStatus, romConfig);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Invalid model info or state");
    ret = CheckDownloadParam(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Invalid model info download param");
    // enable=false only blocks NEW downloads of a model not installed yet.
    bool isHttps = (romConfig.updateType == UpdateType::HTTPS);
    if (isHttps && !romConfig.modelEnable && ParseModelVersion(romConfig.modelVersionCode).major == 0) {
        MMS_LOGE("New download forbidden, model disabled: %{public}s", info.GetName().c_str());
        return static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::StartDownloadOrResume(const ModelDownloadInfo &info, const ModelConfig &romConfig,
    ModelStatus currentStatus, bool skipAuth)
{
    MMS_LOGI("[DownloadModel] currentStatus = %{public}d, skipAuth = %{public}d", currentStatus, skipAuth);
    int32_t ret = static_cast<int32_t>(MMSError::E_OK);
    if (currentStatus == ModelStatus::UNDOWNLOADED || currentStatus == ModelStatus::READY ||
        currentStatus == ModelStatus::NEED_UPDATE) {
        ret = ModelDownloadManager::GetInstance().Download(romConfig);
        MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Download model failed");
        return static_cast<int32_t>(MMSError::E_OK);
    }
    ret = Resume(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Resume model failed");
    return static_cast<int32_t>(MMSError::E_OK);
}

void ModelFileManager::FillInstalledBaseline(ModelConfig &romConfig, const std::string &modelName)
{
    ModelConfig installedConfig;
    int32_t installedRet =
        ModelConfigManager::GetInstance().GetInstallModelConfig(modelName, installedConfig);
    // E_OK = preinstalled model found; NOT_PRE_INSTALL = supported but not yet
    // downloaded. Both populate installedConfig.
    if (installedRet == static_cast<int32_t>(MMSError::E_OK) ||
        installedRet == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)) {
        romConfig.installedVersion = installedConfig.modelVersionCode;
    }
    if (romConfig.installedVersion.empty()) {
        romConfig.installedVersion = romConfig.modelVersionCode;
    }
}

int32_t ModelFileManager::PrepareHttpsTarget(ModelConfig &romConfig, const std::string &modelName)
{
    ModelVersion installedVer = ParseModelVersion(romConfig.installedVersion);
    ModelVersion target;
    if (installedVer.valid && installedVer.major > 0) {
        target = GetLatestVersionForMajor(romConfig.supportVersions, installedVer.major);
    }
    if (!target.valid) {
        target = GetLatestVersion(romConfig.supportVersions);
    }
    if (!target.valid) {
        MMS_LOGE("No downloadable version for model: %{public}s", modelName.c_str());
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NO_NEW_VERSION);
    }
    std::string targetVersion = FormatModelVersion(target.major, target.minor, target.patch);
    romConfig.modelVersionCode = targetVersion;
    modelNewVersions_[modelName] = targetVersion;
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::EnsureCellularAuth(const ModelDownloadInfo &info, const ModelConfig &romConfig,
    bool skipAuth, int32_t callerPid, uint32_t callerTokenId)
{
    if (skipAuth || romConfig.network != NetworkType::NETWORK_WIFI_AND_CELLULAR) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    int32_t currentUserId = MmsCommonEventManager::GetInstance().GetActiveUserId();
    if (ModelAuthManager::GetInstance().IsAuthorized(info.GetName(), currentUserId)) {
        MMS_LOGI("Auth already granted for %{public}s, proceed with download", info.GetName().c_str());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    return ModelAuthManager::GetInstance().RequestAuthViaDialog(
        info, callerPid, modelSizes_[info.GetName()], callerTokenId);
}

int32_t ModelFileManager::ResolveDownloadPaths(ModelConfig &romConfig, bool isHttpDownload)
{
    if (romConfig.updateType == UpdateType::HTTPS) {
        // HTTPS only: the extraction directory uses underscores.
        ModelVersion version = ParseModelVersion(romConfig.modelVersionCode);
        std::string versionDir = version.valid
            ? FormatModelVersionDir(version.major, version.minor, version.patch)
            : romConfig.modelVersionCode;
        romConfig.downloadPath =
            FileUtils::NormalizePath(romConfig.otaPath + "/" + versionDir + "/");
    } else if (romConfig.updateType == UpdateType::PLUGIN) {
        romConfig.downloadPath =
            FileUtils::NormalizePath(romConfig.otaPath + "/" + romConfig.modelVersionCode + "/");
    } else {
        int32_t ret = GetCloudRomDownloadPath(romConfig.modelName, romConfig.downloadPath);
        MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Product version is empty");
    }
    if (isHttpDownload) {
        // ZIP is staged in the unified models directory, then extracted into
        // the model-specific downloadPath.
        romConfig.packagePath = FileUtils::NormalizePath(MMS_MODEL_PACKAGE_PATH);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::Cancel(const ModelDownloadInfo &info)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ModelStatus currentStatus;
    ModelConfig romConfig;
    int32_t ret = CheckModelInfoAndState(info, currentStatus, romConfig);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Invalid model info or state");
        return ret;
    }
    MMS_LOGI("[Cancel] currentStatus = %{public}d", currentStatus);
    romConfig.modelVersionCode = modelNewVersions_[info.GetName()];

    ret = ModelDownloadManager::GetInstance().Cancel(romConfig);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Cancel model failed");
        return ret;
    }

    ModelAuthManager::GetInstance().RemoveAllAuthFiles(info.GetName());
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::Pause(const ModelDownloadInfo &info)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ModelStatus currentStatus;
    ModelConfig romConfig;
    int32_t ret = CheckModelInfoAndState(info, currentStatus, romConfig);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Invalid model info or state");
        return ret;
    }

    if (currentStatus != ModelStatus::DOWNLOADING) {
        MMS_LOGW("Model is not in downloading, no need pause");
        return static_cast<int32_t>(MMSError::E_OK);
    }
    MMS_LOGI("[ModelFileManager::Pause] currentStatus = %{public}d", currentStatus);
    romConfig.modelVersionCode = modelNewVersions_[info.GetName()];

    ret = ModelDownloadManager::GetInstance().Pause(romConfig);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Pause model failed");
        return ret;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::Resume(const ModelDownloadInfo &info)
{
    MMS_LOGI("ModelFileManager Resume");
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ModelStatus currentStatus;
    ModelConfig romConfig;
    int32_t ret = CheckModelInfoAndState(info, currentStatus, romConfig);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Invalid model info or state");
    ret = CheckDownloadParam(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Invalid model info download param");

    MMS_LOGI("[Resume] currentStatus = %{public}d", currentStatus);
    if (currentStatus == ModelStatus::READY || currentStatus == ModelStatus::UNDOWNLOADED ||
        currentStatus == ModelStatus::DOWNLOADING) {
        MMS_LOGI("Model no need resume");
        return static_cast<int32_t>(MMSError::E_INVALID_STATE);
    }
    romConfig.modelVersionCode = modelNewVersions_[info.GetName()];

    bool isHttpDownload = !ModelDownloadManager::GetInstance().HasDownloadAdapter();
    ret = ResolveDownloadPaths(romConfig, isHttpDownload);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Resolve download paths failed");
    if (romConfig.updateType == UpdateType::HTTPS) {
        RetargetHttpsResume(romConfig);
    }
    if (isHttpDownload) {
        PrepareHttpResume(romConfig, info.GetName());
    }
    ret = ModelDownloadManager::GetInstance().Resume(romConfig);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Resume model failed");
    return static_cast<int32_t>(MMSError::E_OK);
}

void ModelFileManager::RetargetHttpsResume(ModelConfig &romConfig)
{
    ModelVersion installedVer = ParseModelVersion(romConfig.installedVersion.empty()
                                                      ? romConfig.modelVersionCode
                                                      : romConfig.installedVersion);
    ModelVersion target;
    if (installedVer.valid && installedVer.major > 0) {
        target = GetLatestVersionForMajor(romConfig.supportVersions, installedVer.major);
    }
    if (!target.valid) {
        target = GetLatestVersion(romConfig.supportVersions);
    }
    if (target.valid) {
        romConfig.modelVersionCode = FormatModelVersion(target.major, target.minor, target.patch);
        romConfig.downloadPath = FileUtils::NormalizePath(
            romConfig.otaPath + "/" +
            FormatModelVersionDir(target.major, target.minor, target.patch) + "/");
    }
}

void ModelFileManager::PrepareHttpResume(ModelConfig &romConfig, const std::string &modelName)
{
    // Keep the ZIP staging directory consistent with DownloadModelInner.
    romConfig.packagePath = FileUtils::NormalizePath(MMS_MODEL_PACKAGE_PATH);
    // Provide the installed baseline for the async update comparison.
    ModelConfig installedConfig;
    int32_t installedRet =
        ModelConfigManager::GetInstance().GetInstallModelConfig(modelName, installedConfig);
    if (installedRet == static_cast<int32_t>(MMSError::E_OK) ||
        installedRet == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)) {
        romConfig.installedVersion = installedConfig.modelVersionCode;
    }
    if (romConfig.installedVersion.empty()) {
        romConfig.installedVersion = romConfig.modelVersionCode;
    }
}

int32_t ModelFileManager::RegisterStatusCallback(const ModelDownloadInfo &info,
                                                 const sptr<IModelStatusCallback> &statusCallback)
{
    if (info.GetName().empty() || statusCallback == nullptr) {
        MMS_LOGE("Invalid param");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ModelConfig romConfig;
    if (!ModelConfigManager::GetInstance().IsModelSupported(info.GetName(), romConfig)) {
        MMS_LOGE("Model not support");
        return static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT);
    }

    if (callbacks_.find(info.GetName()) != callbacks_.end()) {
        MMS_LOGW("Model status callback had registered, will overwrite");
    }
    callbacks_[info.GetName()] = statusCallback;
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::UnregisterStatusCallback(const ModelDownloadInfo &info)
{
    if (info.GetName().empty()) {
        MMS_LOGE("Invalid param");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    callbacks_.erase(info.GetName());
    MMS_LOGI("UnregisterStatusCallback success, model=%{public}s", info.GetName().c_str());
    return static_cast<int32_t>(MMSError::E_OK);
}

}  // namespace ModelManagerService
}  // namespace OHOS