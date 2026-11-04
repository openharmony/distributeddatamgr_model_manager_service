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
#include "model_download_manager.h"

#include <cctype>
#include <cinttypes>
#include <charconv>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <optional>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

#include "common.h"
#include "common_utils.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "mms_sha256_hasher.h"
#include "file_utils.h"
#include "model_download_info.h"
#include "cloud_config_manager.h"
#include "model_status_manager.h"
#include "parameters.h"

namespace OHOS {
namespace ModelManagerService {
namespace fs = std::filesystem;
namespace {
constexpr int32_t SHORT_TIME = 1;  // 1 ms
constexpr int32_t CLEANUP_DELAY_TIME  = 10 * 1000;  // 10 s
constexpr int32_t VERSION_LEN = 10;
constexpr int32_t SYSTEM_VERSION_LEN = 3;
constexpr int32_t MAX_EXTRACT_SIZE = 500 * 1024 * 1024;  // 500 MB
constexpr int32_t DOWNLOAD_SUCCESS_PROCESS = 100; // 100%
constexpr int32_t MAJOR_VERSION = 3;
constexpr int32_t MINOR_VERSION = 7;
const std::string EXECUTE_NEXT_DOWNLOAD = "ExecuteNextDownload";
const std::string CLEANUP_OLD_FILES = "CleanUpOldFiles";
constexpr int32_t KB_SIZE = 1024;
constexpr int32_t MB_SIZE = KB_SIZE * KB_SIZE;

std::optional<int> TryParseInt(const std::string &str)
{
    int value;
    auto [ptr, ec] = std::from_chars(str.data(), str.data() + str.size(), value);
    if (ec != std::errc{}) {
        MMS_LOGW("Failed to parse int from string: %{public}s", str.c_str());
        return std::nullopt;
    }
    return value;
}

// Whether the configured network precondition is met for a download.
// HTTPS cloud downloads are explicitly requested and are gated solely by a
// real Wi-Fi connection (the user-facing "auto download on Wi-Fi" switch only
// governs automatic background downloads). The closed-source PLUGIN/ROM paths
// keep the stricter CheckWlanState behavior.
bool IsNetworkReady(const ModelConfig &config)
{
    if (config.updateType == UpdateType::HTTPS) {
        return CommonUtils::IsWifiConnected();
    }
    return CommonUtils::CheckWlanState() == static_cast<int32_t>(MMSError::E_OK);
}

constexpr int32_t CLEANUP_MAX_RETRY = 3;

// Removes one stale version directory with bounded retries.
void DeleteOldVersionDir(const fs::path &dirPath)
{
    for (int32_t retry = 0; retry < CLEANUP_MAX_RETRY; ++retry) {
        if (!fs::exists(dirPath) || FileUtils::DeleteDir(dirPath)) {
            break;
        }
    }
}

// Deletes version directories whose minor is older than the installed version
// within the SAME major; other majors are left intact.
void CleanupSameMajorOldMinors(const std::string &modelDir, const ModelVersion &installedVersion)
{
    std::error_code ec;
    fs::directory_iterator dirIt(modelDir, ec);
    if (ec) {
        return;
    }
    for (const auto &entry : dirIt) {
        if (!entry.is_directory()) {
            continue;
        }
        ModelVersion dirVersion = ParseModelVersion(entry.path().filename().string());
        if (dirVersion.valid && dirVersion.major == installedVersion.major &&
            dirVersion.minor < installedVersion.minor) {
            DeleteOldVersionDir(entry.path());
        }
    }
}
}  // namespace

ModelDownloadManager::ModelDownloadManager() : isDownloading_(false)
{
    auto callback = [](MmsCommonEvent event) {
        ModelDownloadManager::GetInstance().CommEventCallback(event);
    };
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_SCREEN_OFF, callback);
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_SCREEN_ON, callback);
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_WIFI_CONNECTED, callback);
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_WIFI_DISCONNECTED, callback);
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_USER_SWITCHED, callback);
}

ModelDownloadManager::~ModelDownloadManager() {}

ModelDownloadManager &ModelDownloadManager::GetInstance()
{
    static ModelDownloadManager instance;
    return instance;
}

void ModelDownloadManager::CommEventCallback(const MmsCommonEvent &event)
{
    switch (event) {
        case MmsCommonEvent::EVENT_SCREEN_OFF:
            MMS_LOGI("DownLoad process screen off event");
            ProcessScreenEvent(false);
            break;
        case MmsCommonEvent::EVENT_SCREEN_ON:
            MMS_LOGI("DownLoad process screen on event");
            ProcessScreenEvent(true);
            break;
        case MmsCommonEvent::EVENT_WIFI_CONNECTED:
            MMS_LOGI("DownLoad process wifi connect event");
            ProcessWifiConnected();
            break;
        case MmsCommonEvent::EVENT_WIFI_DISCONNECTED:
            MMS_LOGI("DownLoad process wifi disconnect event");
            ProcessWifiDisConnected();
            break;
        case MmsCommonEvent::EVENT_USER_SWITCHED:
            MMS_LOGI("DownLoad process user switched event");
            ProcessUserSwitched();
            break;
        default:
            MMS_LOGW("Mms received unknown event");
            break;
    }
}

void ModelDownloadManager::ProcessWifiConnected()
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    bool isScreenOn = MmsCommonEventManager::GetInstance().IsScreenOn();
    FlushDownloadAndPendingQueue(isScreenOn);
    ExecuteNextDownload();
}

void ModelDownloadManager::ProcessWifiDisConnected()
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    if (!isDownloading_.load()) {
        MMS_LOGI("No downloading task");
        return;
    }

    if (downloadModelConfig_.network != NetworkType::NETWORK_ONLY_WIFI) {
        MMS_LOGI("Not network wifi task, no need process");
        return;
    }

    int32_t ret = Pause(downloadModelConfig_);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Wifi disconnect pause download model failed");
    }
    pendingDownloadQueue_[downloadModelConfig_.modelName] = downloadModelConfig_;
    ExecuteNextDownload();
}

bool ModelDownloadManager::IsCellularAuthValid(const ModelConfig &config)
{
    // Only cellular downloads require auth; WiFi-only downloads are not affected.
    if (config.network != NetworkType::NETWORK_WIFI_AND_CELLULAR) {
        return true;
    }
    std::lock_guard<std::mutex> lock(cbMutex_);
    if (!authCheckFunc_) {
        return true;
    }
    return authCheckFunc_(config.modelName);
}

void ModelDownloadManager::PauseCellularDownloadIfUnauthorized(const ModelConfig &config, int32_t progress)
{
    if (config.network != NetworkType::NETWORK_WIFI_AND_CELLULAR) {
        return;
    }
    if (IsCellularAuthValid(config)) {
        return;
    }
    MMS_LOGI("Cellular download no auth for current user, pausing: %{public}s", config.modelName.c_str());
    {
        std::lock_guard<std::recursive_mutex> lock(mapMutex_);
        int32_t pauseRet = Pause(config);
        if (pauseRet != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Pause cellular download on auth-check failed: %{public}d", pauseRet);
        }
        pendingDownloadQueue_[config.modelName] = config;
    }
    ModelDownloadInfo modelInfo(config.modelName, config.downloadPath, config.modelVersionCode,
        ModelStatus::DOWNLOAD_PAUSED, config.modelEnable, progress);
    {
        std::lock_guard<std::mutex> lock(cbMutex_);
        if (downloadCallback_) {
            downloadCallback_(static_cast<int32_t>(MMSError::MANAGE_E_USER_SWITCH_PAUSED), modelInfo);
        }
    }
    ExecuteNextDownload();
}

void ModelDownloadManager::ProcessUserSwitched()
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    if (isDownloading_.load()) {
        // Only cellular downloads are affected by user switch (auth is user-level).
        if (downloadModelConfig_.network == NetworkType::NETWORK_WIFI_AND_CELLULAR &&
            !IsCellularAuthValid(downloadModelConfig_)) {
            PauseCellularDownloadIfUnauthorized(downloadModelConfig_, 0);
            return;
        }
    }
    // Re-evaluate pending queue under new active user and try next download.
    bool isScreenOn = MmsCommonEventManager::GetInstance().IsScreenOn();
    FlushDownloadAndPendingQueue(isScreenOn);
    ExecuteNextDownload();
}

void ModelDownloadManager::ProcessScreenEvent(bool isScreenOn)
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    FlushDownloadAndPendingQueue(isScreenOn);
    if (!isDownloading_.load()) {
        MMS_LOGI("Prepare start download model");
        ExecuteNextDownload();
        return;
    }
    MMS_LOGI("Prepare process downloading task");

    ExecuteNextDownload();
}

// Moves the download tasks that meet the conditions to the download queue.
void ModelDownloadManager::FlushDownloadAndPendingQueue(bool isScreenOn)
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    if (pendingDownloadQueue_.empty()) {
        MMS_LOGI("No task in pending download queue");
        return;
    }

    std::vector<std::string> keysToMove;
    bool wlanState = CommonUtils::CheckWlanState() == static_cast<int32_t>(MMSError::E_OK);

    for (const auto &kv : pendingDownloadQueue_) {
        if (IsPendingTaskReady(kv.second, isScreenOn, wlanState)) {
            keysToMove.push_back(kv.first);
        }
    }

    for (const auto &key : keysToMove) {
        downloadQueue_[key] = pendingDownloadQueue_[key];
        pendingDownloadQueue_.erase(key);
    }
}

bool ModelDownloadManager::IsPendingTaskReady(const ModelConfig &config, bool isScreenOn, bool wlanState)
{
    if (wlanState && config.network == NetworkType::NETWORK_ONLY_WIFI) {
        return true;
    }
    if (config.network != NetworkType::NETWORK_WIFI_AND_CELLULAR) {
        return false;
    }
    if (!IsCellularAuthValid(config)) {
        MMS_LOGI("Pending cellular task skipped, no auth for current user: %{public}s",
            config.modelName.c_str());
        return false;
    }
    return true;
}

void ModelDownloadManager::ProcessDownloadOver(int32_t ret, ModelDownloadInfo &modelInfo)
{
    isDownloading_.store(false);  // Download over
    {
        std::lock_guard<std::mutex> lock(cbMutex_);
        if (downloadCallback_) {
            downloadCallback_(ret, modelInfo);
        }
    }
    auto task = [](const std::string &) {
        ModelDownloadManager::GetInstance().ExecuteNextDownload();
    };
    MMSTimer::GetInstance().StartTimer(EXECUTE_NEXT_DOWNLOAD, SHORT_TIME, task);
}

void ModelDownloadManager::ProcessDownloadCancel(const ModelDownloadInfo &modelInfo)
{
    ModelStatus defaultStatus = ModelStatus::READY;  // Restore Model State
    ModelConfig modelConfig;
    int32_t ret = ModelConfigManager::GetInstance().GetInstallModelConfig(modelInfo.GetName(), modelConfig);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGI("Not find install model info");
        defaultStatus = ModelStatus::UNDOWNLOADED;
    }
    ret = ModelStatusManager::GetInstance().SetModelStatus(modelInfo.GetName(), defaultStatus);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Cancel success update model status failed");
        return;
    }
    // Cancel no need callback
    isDownloading_.store(false);  // Download over
    auto task = [](const std::string &) {
        ModelDownloadManager::GetInstance().ExecuteNextDownload();
    };
    MMSTimer::GetInstance().StartTimer(EXECUTE_NEXT_DOWNLOAD, SHORT_TIME, task);
}

void ModelDownloadManager::ProcessDownloadSuccess(ModelDownloadInfo &modelInfo, const ModelConfig &downloadConfig)
{
    MMS_LOGI("ModelDownloadManager::ProcessDownloadSuccess");
    if (downloadConfig.updateType == UpdateType::CLOUD_ROM) {
        modelInfo.SetStatus(ModelStatus::INSTALLING);
    }

    {
        std::lock_guard<std::mutex> lock(cbMutex_);
        if (downloadCallback_) {
            downloadCallback_(static_cast<int32_t>(MMSError::E_OK), modelInfo);
        }
    }

    if (downloadConfig.updateType == UpdateType::PLUGIN || IsHttpDownload(downloadConfig)) {
        auto task = [this, downloadConfig](const std::string &name) {
            // Built-in HTTP download already produced the zip at the final
            // path: go straight to verification/extraction instead of the
            // adapter's copy step.
            if (IsHttpDownload(downloadConfig)) {
                this->InstallModel(downloadConfig);
                return;
            }
            this->CopyModel(downloadConfig);
        };
        MMSTimer::GetInstance().StartTimer(EXECUTE_NEXT_DOWNLOAD, SHORT_TIME, task);
    }
}

void ModelDownloadManager::ProcessTransSuccess(ModelDownloadInfo &modelInfo, const ModelConfig &downloadConfig)
{
    modelInfo.SetStatus(ModelStatus::INSTALLING);
    {
        std::lock_guard<std::mutex> lock(cbMutex_);
        if (downloadCallback_) {
            downloadCallback_(static_cast<int32_t>(MMSError::E_OK), modelInfo);
        }
    }

    auto task = [this, downloadConfig](const std::string &name) {
        this->InstallModel(downloadConfig);
    };
    MMSTimer::GetInstance().StartTimer(EXECUTE_NEXT_DOWNLOAD, SHORT_TIME, task);
}

int32_t ModelDownloadManager::FindDownloadConfig(const std::string &modelName, ModelConfig &config)
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    if (downloadModelConfig_.modelName == modelName) {
        config = downloadModelConfig_;
        return static_cast<int32_t>(MMSError::E_OK);
    }
    auto it = downloadQueue_.find(modelName);
    if (it != downloadQueue_.end()) {
        config = it->second;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    auto pendingIt = pendingDownloadQueue_.find(modelName);
    if (pendingIt != pendingDownloadQueue_.end()) {
        config = pendingIt->second;
        return static_cast<int32_t>(MMSError::E_OK);
    }
    return static_cast<int32_t>(MMSError::E_TASK_NOT_FOUND);
}

void ModelDownloadManager::UpdateDownloadConfig(const ModelConfig &config)
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    if (downloadModelConfig_.modelName == config.modelName) {
        downloadModelConfig_ = config;
        return;
    }
    auto it = downloadQueue_.find(config.modelName);
    if (it != downloadQueue_.end()) {
        it->second = config;
        return;
    }
    auto pendingIt = pendingDownloadQueue_.find(config.modelName);
    if (pendingIt != pendingDownloadQueue_.end()) {
        pendingIt->second = config;
    }
}

void ModelDownloadManager::ProcessDownloadProgress(int32_t ret, ModelDownloadInfo &modelInfo)
{
    isDownloading_.store(true);
    // For cellular downloads, check auth on every progress callback.
    // If the current active user is no longer authorized (e.g. user switched
    // or cellular data toggled), pause immediately to prevent OTA from
    // auto-resuming under an unauthorized user.
    ModelConfig downloadConfig;
    if (FindDownloadConfig(modelInfo.GetName(), downloadConfig) == static_cast<int32_t>(MMSError::E_OK) &&
        downloadConfig.network == NetworkType::NETWORK_WIFI_AND_CELLULAR &&
        !IsCellularAuthValid(downloadConfig)) {
        PauseCellularDownloadIfUnauthorized(downloadConfig, modelInfo.GetProgress());
        return;
    }
    downloadCallback_(ret, modelInfo);
}

void ModelDownloadManager::ProcessPackageTransing(int32_t ret, ModelDownloadInfo &modelInfo)
{
    modelInfo.SetStatus(ModelStatus::COPYING);
    downloadCallback_(ret, modelInfo);
}

void ModelDownloadManager::ProcessInstalling(int32_t ret, ModelDownloadInfo &modelInfo)
{
    modelInfo.SetStatus(ModelStatus::INSTALLING);
    downloadCallback_(ret, modelInfo);
}

void ModelDownloadManager::ProcessInstallFailed(ModelDownloadInfo &modelInfo, int32_t &ret)
{
    modelInfo.SetStatus(ModelStatus::INSTALL_FAILED);
}

void ModelDownloadManager::ProcessInstallSuccess(ModelDownloadInfo &modelInfo)
{
    modelInfo.SetStatus(ModelStatus::READY);
}

void ModelDownloadManager::ProcessDownloadFail(ModelDownloadInfo &modelInfo, int32_t &ret)
{
    modelInfo.SetStatus(ModelStatus::DOWNLOAD_FAILED);
    ret = static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
}

void ModelDownloadManager::ProcessDownloadPause(ModelDownloadInfo &modelInfo)
{
    modelInfo.SetStatus(ModelStatus::DOWNLOAD_PAUSED);
}

void ModelDownloadManager::ProcessPackageTransFail(ModelDownloadInfo &modelInfo, int32_t &ret)
{
    modelInfo.SetStatus(ModelStatus::COPY_FAILED);
    ret = static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COPY_FAILED);
    MMS_LOGW("package install failed");
}

void ModelDownloadManager::ProcessUnknownStatus(int32_t infoStatus, int32_t &ret)
{
    ret = static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
    MMS_LOGW("Unknown status: %{public}d", infoStatus);
}

void ModelDownloadManager::DownloadCallback(const ModelUpdateCallbackInfo &info)
{
    MMS_LOGI("ModelDownloadManager DownloadCallback enter, progress: %{public}d, ModelUpgradeStatus: %{public}d",
        info.progress, info.status);
    ModelConfig downloadConfig;
    int32_t ret = FindDownloadConfig(info.pluginName, downloadConfig);
    MMS_CHECK_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), "OTA downloading model not find in queue");

    ModelDownloadInfo modelInfo(info.pluginName, downloadConfig.downloadPath, info.currentPluginVersion,
        ModelStatus::DOWNLOADING, downloadConfig.modelEnable, info.progress);
    if (!DispatchUpgradeStatus(info.status, modelInfo, downloadConfig, ret)) {
        return;
    }
    ProcessDownloadOver(ret, modelInfo);
}

bool ModelDownloadManager::DispatchUpgradeStatus(ModelUpgradeStatus status, ModelDownloadInfo &modelInfo,
    ModelConfig &downloadConfig, int32_t &ret)
{
    switch (status) {
        case ModelUpgradeStatus::DOWNLOADING:
            ProcessDownloadProgress(ret, modelInfo);
            return false;
        case ModelUpgradeStatus::PACKAGE_TRANSING:
            ProcessPackageTransing(ret, modelInfo);
            return false;
        case ModelUpgradeStatus::DOWNLOAD_SUCCESS:
            ProcessDownloadSuccess(modelInfo, downloadConfig);
            return false;
        case ModelUpgradeStatus::INSTALLING:
            ProcessInstalling(ret, modelInfo);
            return false;
        case ModelUpgradeStatus::INSTALL_FAILED:
            ProcessInstallFailed(modelInfo, ret);
            break;
        case ModelUpgradeStatus::INSTALL_SUCCESS:
            ProcessInstallSuccess(modelInfo);
            break;
        case ModelUpgradeStatus::PACKAGE_TRANS_SUCCESS:
            ProcessTransSuccess(modelInfo, downloadConfig);
            return false;
        case ModelUpgradeStatus::DOWNLOAD_FAIL:
            ProcessDownloadFail(modelInfo, ret);
            break;
        case ModelUpgradeStatus::DOWNLOAD_PAUSE:
            ProcessDownloadPause(modelInfo);
            break;
        case ModelUpgradeStatus::INIT:
        case ModelUpgradeStatus::DOWNLOAD_CANCEL:
            ProcessDownloadCancel(modelInfo);
            return false;
        case ModelUpgradeStatus::NO_UPDATE:
            ProcessNoUpdateStatus(modelInfo.GetName());
            return false;
        case ModelUpgradeStatus::PACKAGE_TRANS_FAIL:
            ProcessPackageTransFail(modelInfo, ret);
            break;
        default:
            ProcessUnknownStatus(static_cast<int32_t>(status), ret);
            break;
    }
    return true;
}

void ModelDownloadManager::ProcessNoUpdateStatus(const std::string &modelName)
{
    // Cloud descriptor reported no newer version; nothing was transferred.
    // Release the download slot without failing.
    MMS_LOGI("Model %{public}s already up to date", modelName.c_str());
    isDownloading_.store(false);
    auto noUpdateTask = [](const std::string &) {
        ModelDownloadManager::GetInstance().ExecuteNextDownload();
    };
    MMSTimer::GetInstance().StartTimer(EXECUTE_NEXT_DOWNLOAD, SHORT_TIME, noUpdateTask);
}

int32_t ModelDownloadManager::GetModelUpdateInfo(const ModelConfig &modelConfig, ModelDownloadInfo &info)
{
    info.SetName(modelConfig.modelName)
        .SetVersion(modelConfig.modelVersionCode)
        .SetIsEnabled(modelConfig.modelEnable);

    // HTTPS models: purely local check against the daily-refreshed support list.
    if (modelConfig.updateType == UpdateType::HTTPS) {
        return GetHttpsUpdateInfo(modelConfig, info);
    }
    // Built-in HTTP check queries the cloud descriptor at versionUrl.
    if (IsHttpDownload(modelConfig)) {
        return GetHttpUpdateInfo(modelConfig, info);
    }
    return GetAdapterUpdateInfo(modelConfig, info);
}

uint32_t ModelDownloadManager::SaturatingPackageSizeMb(uint64_t packageSize, bool &saturated)
{
    uint64_t packageSizeMb = packageSize / MB_SIZE;
    saturated = packageSizeMb > UINT32_MAX;
    if (saturated) {
        return UINT32_MAX;
    }
    return static_cast<uint32_t>(packageSizeMb);
}

int32_t ModelDownloadManager::GetHttpUpdateInfo(const ModelConfig &modelConfig, ModelDownloadInfo &info)
{
    if (modelConfig.versionUrl.empty()) {
        MMS_LOGI("No versionUrl configured, treat as up to date");
        return static_cast<int32_t>(MMSError::E_OK);
    }
    ModelVersionInfo latest;
    if (HttpDownloader::GetInstance().QueryVersion(modelConfig, latest) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        // A failed check must not block a download triggered by address.
        return static_cast<int32_t>(MMSError::E_OK);
    }
    // Compare against the version actually installed, not the ROM baseline.
    ModelConfig installedConfig;
    std::string baseline = modelConfig.modelVersionCode;
    if (ModelConfigManager::GetInstance().GetInstallModelConfig(modelConfig.modelName, installedConfig) ==
            static_cast<int32_t>(MMSError::E_OK) &&
        !installedConfig.modelVersionCode.empty()) {
        baseline = installedConfig.modelVersionCode;
    }
    if (latest.pluginVersionCode.empty() || !IsCloudVersionNewer(baseline, latest.pluginVersionCode)) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    info.SetVersion(latest.pluginVersionCode);
    info.SetPath(FileUtils::NormalizePath(modelConfig.otaPath + "/" + latest.pluginVersionCode));
    info.SetStatus(ModelStatus::NEED_UPDATE);
    bool saturated = false;
    info.SetModelSize(SaturatingPackageSizeMb(latest.pluginPackageSize, saturated));
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelDownloadManager::GetAdapterUpdateInfo(const ModelConfig &modelConfig, ModelDownloadInfo &info)
{
    if (downloadAdapter_ == nullptr) {
        MMS_LOGE("downloadAdapter_ is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    std::vector<ModelVersionInfo> availableVersions;
    ModelConfig queryConfig = modelConfig;
    int32_t ret = downloadAdapter_->CheckModelInfo(queryConfig, availableVersions);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("CheckModelInfo failed");
        return ret;
    }
    if (availableVersions.empty()) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    const ModelVersionInfo &first = availableVersions[0];
    info.SetVersion(first.pluginVersionCode);
    info.SetPath(FileUtils::NormalizePath(modelConfig.otaPath + "/" + first.pluginVersionCode));
    info.SetStatus(ModelStatus::NEED_UPDATE);
    bool saturated = false;
    uint32_t sizeMb = SaturatingPackageSizeMb(first.pluginPackageSize, saturated);
    if (saturated) {
        MMS_LOGW("Model size exceeds uint32_t range: %{public}" PRIu64 " MB",
            first.pluginPackageSize / MB_SIZE);
    }
    info.SetModelSize(sizeMb);
    return static_cast<int32_t>(MMSError::E_OK);
}

void ModelDownloadManager::RegisterDownloadCallback(const DownloadCallbackFunc &callback)
{
    std::lock_guard<std::mutex> lock(cbMutex_);
    downloadCallback_ = callback;
}

void ModelDownloadManager::RegisterAuthCheckFunc(const AuthCheckFunc &func)
{
    std::lock_guard<std::mutex> lock(cbMutex_);
    authCheckFunc_ = func;
}

void ModelDownloadManager::SetDownloadAdapter(IModelDownloadAdapter *adapter)
{
    downloadAdapter_ = adapter;
}

int32_t ModelDownloadManager::Download(const ModelConfig &modelConfig)
{
    AddTaskToQueue(modelConfig);
    if (isDownloading_.load()) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    return ExecuteNextDownload();
}

void ModelDownloadManager::InstallModel(const ModelConfig &config)
{
    int32_t ret = VerifyAndExtractModel(config);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Install model:%{public}s failed", config.modelName.c_str());
        ModelDownloadInfo modelInfo(config.modelName, config.downloadPath, config.modelVersionCode,
                                    ModelStatus::INSTALL_FAILED, config.modelEnable, DOWNLOAD_SUCCESS_PROCESS);
        {
            std::lock_guard<std::mutex> lock(cbMutex_);
            if (downloadCallback_) {
                downloadCallback_(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INSTALL_FAILED), modelInfo);
            }
        }
    }
    isDownloading_.store(false);  // Install over
    ExecuteNextDownload();
}

int32_t ModelDownloadManager::VerifyAndExtractModel(const ModelConfig &modelConfig)
{
    MMS_CHECK_RETURN_LOGE(downloadCallback_ != nullptr, static_cast<int32_t>(MMSError::E_NULL_POINTER),
        "downloadCallback_ is null");
    std::string zipFile = GetZipFile(modelConfig);
    ModelStatus status = ModelStatus::INSTALLING;
    ModelDownloadInfo modelInfo(modelConfig.modelName, modelConfig.downloadPath, modelConfig.modelVersionCode, status,
                        modelConfig.modelEnable, 0);
    if (!FileUtils::CreateDirectory(modelConfig.downloadPath, MODEL_FILE_DIR_PERMISSION)) {
        MMS_LOGE("Create directory failed.");
        return static_cast<int32_t>(MMSError::E_DIRECTORY_CREATE_FAILED);
    }
    // 3. check hash. When no expected checksum is available (e.g. a built-in
    //    HTTP download without a version query), skip verification rather than
    //    comparing against an empty string.
    std::string zipHash = GetTargetZipHash(modelConfig);
    if (!zipHash.empty()) {
        int32_t hashRet = VerifyZipHash(zipFile, zipHash);
        if (hashRet != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGE("ZIP hash verification failed for model: %{public}s", modelConfig.modelName.c_str());
            return hashRet;
        }
    } else {
        MMS_LOGI("No expected hash provided, skip ZIP verification");
    }
    int32_t ret = static_cast<int32_t>(MMSError::E_OK);
    // 4. ExtractZip
    ret = zipExtractor_.ExtractZip(zipFile, modelConfig.downloadPath, MAX_EXTRACT_SIZE);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Extract failed for model: %{public}s", modelConfig.modelName.c_str());
        return ret;
    }
    // HTTPS packages do not carry a versionInfo.xml; finalize without
    // any XML compatibility check.
    if (modelConfig.updateType == UpdateType::HTTPS) {
        return FinalizeHttpsInstall(modelConfig, modelInfo, zipFile);
    }
    return VerifyXmlAndInstallModel(modelConfig, modelInfo, zipFile);
}

int32_t ModelDownloadManager::VerifyXmlAndInstallModel(const ModelConfig &newConfig, ModelDownloadInfo &modelInfo,
    const std::string &zipPath)
{
    // Get old ota model path, delete later
    ModelConfig oldConfig;
    int32_t ret = ModelConfigManager::GetInstance().GetInstallModelConfig(newConfig.modelName, oldConfig);
    MMS_CHECK_RETURN_LOGE(ret != static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND), ret,
        "Not find old ota install model info");
    std::string oldModelPath = FileUtils::NormalizePath(oldConfig.otaPath + "/" + oldConfig.modelVersionCode);
    std::string deletePath = FileUtils::NormalizePath(newConfig.otaPath + "/" + newConfig.modelVersionCode);
    std::string xmlPath = GetXmlPath(newConfig);
    bool compatible = IsModelCompatible(xmlPath, modelInfo, oldConfig.modelVersionCode);
    if (!compatible) {
        MMS_LOGE("model isn't compatible");
        if (downloadAdapter_ != nullptr &&
            downloadAdapter_->Delete(newConfig) != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Delete ota download file failed");
        }
        return static_cast<int32_t>(MMSError::E_MODEL_INCOMPATIBLE);
    }
    modelInfo.SetStatus(ModelStatus::READY);
    {
        std::lock_guard<std::mutex> lock(cbMutex_);
        if (downloadCallback_) {
            ret = downloadCallback_(static_cast<int32_t>(MMSError::E_OK), modelInfo);
            MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
                "Model ready status callback failed");
        }
    }
    if (downloadAdapter_ != nullptr && downloadAdapter_->Delete(newConfig) != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Delete ota download file failed");
    }
    if (!FileUtils::DeleteFile(zipPath)) {
        MMS_LOGW("Delete mms download zip file failed");
    }
    constexpr int32_t MAX_RETRY_COUNT = 3;
    auto task = [deletePath, oldModelPath, compatible](const std::string &) {
        std::string pathToDelete = compatible ? oldModelPath : deletePath;
        for (int32_t retry = 0; retry < MAX_RETRY_COUNT; ++retry) {
            if (!fs::exists(pathToDelete) || FileUtils::DeleteDir(pathToDelete)) {
                return;
            }
            MMS_LOGW("Delete old model dir failed, retry: %{public}d/%{public}d", retry + 1, MAX_RETRY_COUNT);
        }
    };
    MMSTimer::GetInstance().StartTimer(CLEANUP_OLD_FILES, CLEANUP_DELAY_TIME, task);
    MMS_LOGI("Model download completed successfully: %{public}s", newConfig.modelName.c_str());
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelDownloadManager::Cancel(const ModelConfig &modelConfig)
{
    RemovePendingDownload(modelConfig.modelName);
    if (IsHttpDownload(modelConfig)) {
        return HttpDownloader::GetInstance().Cancel(modelConfig);
    }
    if (downloadAdapter_ == nullptr) {
        MMS_LOGE("downloadAdapter_ is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    int32_t ret = downloadAdapter_->Cancel(modelConfig);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Cancel download failed");
        return ret;
    }
    // DeleteZipFile only relevant for PLUGIN (CLOUD_ROM has no local zip)
    if (modelConfig.updateType == UpdateType::PLUGIN) {
        if (!DeleteZipFile(modelConfig)) {
            MMS_LOGW("delete zip failed");
        }
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelDownloadManager::Pause(const ModelConfig &modelConfig)
{
    MMS_LOGI("Pause modelName:%{public}s", modelConfig.modelName.c_str());
    RemovePendingDownload(modelConfig.modelName);
    if (IsHttpDownload(modelConfig)) {
        return HttpDownloader::GetInstance().Pause(modelConfig);
    }
    if (downloadAdapter_ == nullptr) {
        MMS_LOGE("downloadAdapter_ is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    int32_t ret = downloadAdapter_->Pause(modelConfig);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Pause download failed");
        return ret;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelDownloadManager::Resume(const ModelConfig &modelConfig)
{
    ModelStatus modelStatus = ModelStatusManager::GetInstance().GetModelStatus(modelConfig.modelName);
    switch (modelStatus) {
        case ModelStatus::DOWNLOAD_PAUSED:
        case ModelStatus::DOWNLOAD_FAILED:
        case ModelStatus::COPY_FAILED:
        case ModelStatus::INSTALL_FAILED:
            return Download(modelConfig);
        default:
            MMS_LOGE("Invalid model status to resume");
            return static_cast<int32_t>(MMSError::E_INVALID_STATE);
    }
}

int32_t ModelDownloadManager::RegisterModelAutoUpgrade(const ModelConfig &modelConfig)
{
    if (downloadAdapter_ == nullptr) {
        MMS_LOGE("downloadAdapter_ is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    return downloadAdapter_->RegisterAutoUpgrade(modelConfig);
}

void ModelDownloadManager::RemovePendingDownload(const std::string &modelName)
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    auto it = downloadQueue_.find(modelName);
    if (it != downloadQueue_.end()) {
        downloadQueue_.erase(it);
    }

    auto pendingIt = pendingDownloadQueue_.find(modelName);
    if (pendingIt != pendingDownloadQueue_.end()) {
        pendingDownloadQueue_.erase(pendingIt);
    }
}

int32_t ModelDownloadManager::VerifyZipHash(const std::string &filePath, const std::string &expectedHash)
{
    std::string actualHash;
    int32_t ret = MmsSha256FileHasher::Calculate(filePath, actualHash);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to calculate SHA256 hash");
        return ret;
    }
    std::string lowerActualHash = actualHash;
    std::string lowerExpectedHash = expectedHash;
    std::transform(lowerActualHash.begin(), lowerActualHash.end(), lowerActualHash.begin(), ::tolower);
    std::transform(lowerExpectedHash.begin(), lowerExpectedHash.end(), lowerExpectedHash.begin(), ::tolower);
    if (lowerActualHash != lowerExpectedHash) {
        MMS_LOGE("ZIP hash mismatch");
        return static_cast<int32_t>(MMSError::E_MODEL_VERIFY_FAILED);
    }
    MMS_LOGI("ZIP hash verification passed");
    return static_cast<int32_t>(MMSError::E_OK);
}

std::string ModelDownloadManager::GetTargetZipHash(const ModelConfig &modelConfig)
{
    // Built-in HTTP downloads get the expected checksum from the cloud version
    // descriptor (applied to config.hash/downloadChecksum). It stays empty when
    // no descriptor/checksum is available, in which case verification is skipped.
    if (IsHttpDownload(modelConfig)) {
        return !modelConfig.downloadChecksum.empty() ? modelConfig.downloadChecksum : modelConfig.hash;
    }
    if (downloadAdapter_ == nullptr) {
        MMS_LOGE("downloadAdapter_ is null");
        return "";
    }
    ModelConfig queryConfig = modelConfig;
    std::vector<ModelVersionInfo> availableVersions;
    int32_t ret = downloadAdapter_->CheckModelInfo(queryConfig, availableVersions);
    return (ret == static_cast<int32_t>(MMSError::E_OK)) ? queryConfig.hash : "";
}

void ModelDownloadManager::AddTaskToQueue(const ModelConfig &modelConfig)
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    downloadQueue_[modelConfig.modelName] = modelConfig;
    MMS_LOGI("Added download task: %{public}s", modelConfig.modelName.c_str());
}

bool ModelDownloadManager::CheckDownloadParam(const ModelConfig &config)
{
    ModelDownloadInfo modelInfo(config.modelName, config.downloadPath, config.modelVersionCode,
                        ModelStatusManager::GetInstance().GetModelStatus(config.modelName), config.modelEnable, 0);

    if (config.network == NetworkType::NETWORK_ONLY_WIFI && !IsNetworkReady(config)) {
        MMS_LOGW("Wlan unavailable, no need precess NETWORK_ONLY_WIFI task");
        return false;
    }
    return true;
}

int32_t ModelDownloadManager::ExecuteDownloadModel(const ModelConfig &config)
{
    ModelStatus modelStatus = ModelStatusManager::GetInstance().GetModelStatus(config.modelName);
    if (modelStatus == ModelStatus::COPYING || modelStatus == ModelStatus::INSTALLING) {
        MMS_LOGI("Model:%{public}s is copying or installing", config.modelName.c_str());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    if (modelStatus == ModelStatus::COPY_FAILED) {
        auto task = [this, config](const std::string &name) {
            this->CopyModel(config);
        };
        return MMSTimer::GetInstance().StartTimer(config.modelName, SHORT_TIME, task);
    }

    if (modelStatus == ModelStatus::INSTALL_FAILED) {
        auto task = [this, config](const std::string &name) {
            this->InstallModel(config);
        };
        return MMSTimer::GetInstance().StartTimer(config.modelName, SHORT_TIME, task);
    }

    // Network gating shared by both download paths: PLUGIN and HTTPS always
    // require Wi-Fi; CLOUD_ROM only requires it when restricted to Wi-Fi.
    if (config.updateType == UpdateType::PLUGIN || config.updateType == UpdateType::HTTPS ||
        config.network == NetworkType::NETWORK_ONLY_WIFI) {
        if (!IsNetworkReady(config)) {
            MMS_LOGE("Network not available for model: %{public}s", config.modelName.c_str());
            return static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE);
        }
    }

    // Built-in open-source HTTP download takes precedence when a real cloud
    // address is configured; otherwise fall back to the closed-source adapter.
    if (IsHttpDownload(config)) {
        return ExecuteHttpDownload(config);
    }

    auto callback = [](const ModelUpdateCallbackInfo &info) {
        ModelDownloadManager::GetInstance().DownloadCallback(info);
    };
    if (downloadAdapter_ == nullptr) {
        MMS_LOGE("downloadAdapter_ is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    return downloadAdapter_->Download(config, callback);
}

bool ModelDownloadManager::IsHttpDownload(const ModelConfig &config) const
{
    return !config.downloadUrl.empty();
}

int32_t ModelDownloadManager::ExecuteHttpDownload(const ModelConfig &config)
{
    auto callback = [](const ModelUpdateCallbackInfo &info) {
        ModelDownloadManager::GetInstance().DownloadCallback(info);
    };
    auto prepare = [](ModelConfig &resolved, const ModelVersionInfo &latest) {
        if (resolved.updateType == UpdateType::HTTPS) {
            return ModelDownloadManager::GetInstance().ApplyHttpsVersion(resolved, latest);
        }
        return ModelDownloadManager::GetInstance().ApplyCloudVersion(resolved, latest);
    };
    return HttpDownloader::GetInstance().Start(config, callback, prepare);
}

bool ModelDownloadManager::ApplyCloudVersion(ModelConfig &config, const ModelVersionInfo &latest)
{
    // No descriptor resolved (no versionUrl, or the check failed): download by
    // the address/version already configured.
    if (latest.pluginVersionCode.empty()) {
        return true;
    }
    // An update counts only when the 3-digit major version equals the installed
    // baseline and the 7-digit minor version is strictly greater.
    if (!IsCloudVersionNewer(config.installedVersion, latest.pluginVersionCode)) {
        MMS_LOGI("Cloud version %{public}s is not newer than installed %{public}s, skip",
            latest.pluginVersionCode.c_str(), config.installedVersion.c_str());
        return false;
    }

    config.modelVersionCode = latest.pluginVersionCode;
    if (!latest.pluginPackageUrl.empty()) {
        config.downloadUrl = latest.pluginPackageUrl;
    }
    config.downloadChecksum = latest.pluginChecksum;
    config.hash = latest.pluginChecksum;
    // Recompute the install directory for the new version.
    if (config.updateType == UpdateType::PLUGIN) {
        config.downloadPath = FileUtils::NormalizePath(
            config.otaPath + "/" + config.modelVersionCode + "/");
    }
    // Keep the manager's bookkeeping consistent so install uses the new config.
    UpdateDownloadConfig(config);
    return true;
}

bool ModelDownloadManager::IsCloudVersionNewer(const std::string &installed, const std::string &cloud)
{
    if (installed.length() != VERSION_LEN || cloud.length() != VERSION_LEN) {
        MMS_LOGE("Version length check failed, expected length=%{public}d", VERSION_LEN);
        return false;
    }
    auto isAllDigits = [](const std::string &str) {
        return std::all_of(str.begin(), str.end(), ::isdigit);
    };
    if (!isAllDigits(installed) || !isAllDigits(cloud)) {
        return false;
    }
    // The 3-digit major version must be identical.
    if (cloud.substr(0, MAJOR_VERSION) != installed.substr(0, MAJOR_VERSION)) {
        return false;
    }
    auto installedMinOpt = TryParseInt(installed.substr(MAJOR_VERSION, MINOR_VERSION));
    auto cloudMinOpt = TryParseInt(cloud.substr(MAJOR_VERSION, MINOR_VERSION));
    if (!installedMinOpt || !cloudMinOpt) {
        return false;
    }
    return *cloudMinOpt > *installedMinOpt;
}

// ---- HTTPS update / install helpers ----
int32_t ModelDownloadManager::GetHttpsUpdateInfo(const ModelConfig &modelConfig, ModelDownloadInfo &info)
{
    ModelVersion installed = ParseModelVersion(modelConfig.installedVersion.empty()
                                                   ? modelConfig.modelVersionCode
                                                   : modelConfig.installedVersion);
    // Not installed yet: offer the latest published major/minor.
    if (!installed.valid || installed.major == 0) {
        ModelVersion latest = GetLatestVersion(modelConfig.supportVersions);
        if (!latest.valid) {
            MMS_LOGI("No publishable version for: %{public}s", modelConfig.modelName.c_str());
            return static_cast<int32_t>(MMSError::E_OK);
        }
        std::string version = FormatModelVersion(latest.major, latest.minor);
        info.SetVersion(version)
            .SetPath(FileUtils::NormalizePath(modelConfig.otaPath + "/" + version))
            .SetStatus(ModelStatus::NEED_UPDATE);
        return static_cast<int32_t>(MMSError::E_OK);
    }

    // Installed: only a strictly newer minor in the SAME major counts.
    ModelVersion latest = GetLatestVersionForMajor(modelConfig.supportVersions, installed.major);
    if (latest.valid && latest.minor > installed.minor) {
        std::string version = FormatModelVersion(latest.major, latest.minor);
        info.SetVersion(version)
            .SetPath(FileUtils::NormalizePath(modelConfig.otaPath + "/" + version))
            .SetStatus(ModelStatus::NEED_UPDATE);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

bool ModelDownloadManager::ApplyHttpsVersion(ModelConfig &config, const ModelVersionInfo &latest)
{
    // Prefer the version resolved from version.json; when the descriptor cannot
    // be fetched/parsed, fall back to the target derived locally from the
    // support list.
    std::string targetCode = latest.pluginVersionCode;
    if (targetCode.empty()) {
        targetCode = config.modelVersionCode;
    }
    ModelVersion cloud = ParseModelVersion(targetCode);
    if (!cloud.valid) {
        MMS_LOGE("No valid HTTPS target version for model: %{public}s", config.modelName.c_str());
        return false;
    }

    // A download proceeds only when the target is strictly newer than the
    // installed baseline. A model that was never installed (invalid baseline or
    // v0_0) is always downloadable; same/older descriptors (e.g. re-publishing
    // an older minor) result in NO_UPDATE instead of a redundant download.
    ModelVersion installed = ParseModelVersion(config.installedVersion.empty()
                                                   ? config.modelVersionCode
                                                   : config.installedVersion);
    bool notInstalled = !installed.valid || installed.major == 0;
    bool strictlyNewer = cloud.major > installed.major ||
                         (cloud.major == installed.major && cloud.minor > installed.minor);
    if (!notInstalled && !strictlyNewer) {
        MMS_LOGI("HTTPS version %{public}s is not newer than installed %{public}s, skip",
            targetCode.c_str(), config.installedVersion.c_str());
        return false;
    }

    // No descriptor resolved (version.json fetch failed): keep the locally
    // derived target (already a valid version + default URL) and proceed.
    if (latest.pluginVersionCode.empty()) {
        return true;
    }
    // The version descriptor for a major publishes that major's latest minor.
    // Retarget to the exact version/checksum/url it provides.
    config.modelVersionCode = latest.pluginVersionCode;
    if (!latest.pluginPackageUrl.empty()) {
        config.downloadUrl = latest.pluginPackageUrl;
    }
    config.downloadChecksum = latest.pluginChecksum;
    config.hash = latest.pluginChecksum;
    config.downloadPath = FileUtils::NormalizePath(config.otaPath + "/" + config.modelVersionCode + "/");
    UpdateDownloadConfig(config);
    return true;
}

int32_t ModelDownloadManager::FinalizeHttpsInstall(const ModelConfig &newConfig, ModelDownloadInfo &modelInfo,
    const std::string &zipPath)
{
    // No XML compatibility check. The install becomes READY immediately after
    // extraction, the callback persists installVersion, and the staging zip is
    // removed. Old minor directories of the SAME major are cleaned up.
    ModelVersion installedVersion = ParseModelVersion(newConfig.modelVersionCode);
    modelInfo.SetStatus(ModelStatus::READY);
    int32_t ret = EmitHttpsReady(modelInfo);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "HTTPS ready callback failed");
    if (!FileUtils::DeleteFile(zipPath)) {
        MMS_LOGW("Delete HTTPS staging zip failed");
    }
    if (installedVersion.valid) {
        ScheduleOldMinorCleanup(newConfig.otaPath, installedVersion);
    }
    MMS_LOGI("HTTPS model installed: %{public}s %{public}s",
        newConfig.modelName.c_str(), newConfig.modelVersionCode.c_str());
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelDownloadManager::EmitHttpsReady(ModelDownloadInfo &modelInfo)
{
    std::lock_guard<std::mutex> lock(cbMutex_);
    if (downloadCallback_ == nullptr) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    return downloadCallback_(static_cast<int32_t>(MMSError::E_OK), modelInfo);
}

void ModelDownloadManager::ScheduleOldMinorCleanup(const std::string &modelDir,
    const ModelVersion &installedVersion)
{
    std::string normalizedDir = FileUtils::NormalizePath(modelDir);
    MMSTimer::GetInstance().StartTimer(CLEANUP_OLD_FILES, CLEANUP_DELAY_TIME,
        [normalizedDir, installedVersion](const std::string &) {
            CleanupSameMajorOldMinors(normalizedDir, installedVersion);
        });
}

int32_t ModelDownloadManager::ExecuteNextDownload()
{
    bool expected = false;
    if (!isDownloading_.compare_exchange_strong(expected, true)) {
        MMS_LOGW("Model is downloading.");
        return static_cast<int32_t>(MMSError::E_OK);
    }
    std::string modelName;
    ModelConfig config;
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    while (true) {
        if (downloadQueue_.empty()) {
            MMS_LOGI("No more tasks to download.");
            isDownloading_.store(false);
            return static_cast<int32_t>(MMSError::E_OK);
        }

        auto it = downloadQueue_.begin();
        modelName = it->first;
        config = it->second;
        if (!CheckDownloadParam(config)) {
            MMS_LOGI("Tasks not match download condition, modelName:%{public}s", config.modelName.c_str());
            downloadQueue_.erase(it);
            pendingDownloadQueue_[modelName] = config;
            continue;
        }
        // For cellular downloads, skip if auth is no longer valid for current user.
        if (config.network == NetworkType::NETWORK_WIFI_AND_CELLULAR && !IsCellularAuthValid(config)) {
            MMS_LOGI("Cellular task no auth for current user, move to pending: %{public}s",
                config.modelName.c_str());
            downloadQueue_.erase(it);
            pendingDownloadQueue_[modelName] = config;
            continue;
        }
        downloadModelConfig_ = config;
        downloadQueue_.erase(it);
        break;
    }
    MMS_LOGI("Starting download for model: %{public}s", config.modelName.c_str());
    // Enter DOWNLOADING before the transfer starts so an early async failure
    // (e.g. open part file / connect error) can legally reach DOWNLOAD_FAILED.
    ModelStatusManager::GetInstance().SetModelStatus(config.modelName, ModelStatus::DOWNLOADING);
    int32_t ret = ExecuteDownloadModel(config);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Execute download model failed, move task back to pending queue");
        // The task was removed from the download queue above. If the download
        // fails synchronously, put it back into the pending queue instead of
        // dropping it, so that a later wifi/screen/user event can retry it via
        // FlushDownloadAndPendingQueue + ExecuteNextDownload.
        pendingDownloadQueue_[modelName] = config;
        isDownloading_.store(false);
        ModelStatusManager::GetInstance().SetModelStatus(config.modelName, ModelStatus::UNDOWNLOADED);
    }
    return ret;
}

std::string ModelDownloadManager::GetZipFile(const ModelConfig &modelConfig)
{
    std::string modelName = modelConfig.modelName;
    // HTTP downloads stage the ZIP in the unified package directory; the
    // adapter path keeps the ZIP next to the install directory.
    const std::string &dir = modelConfig.packagePath.empty() ? modelConfig.downloadPath : modelConfig.packagePath;
    return FileUtils::NormalizePath(dir + "/" + modelName + ".zip");
}

std::string ModelDownloadManager::GetXmlPath(const ModelConfig &modelConfig)
{
    std::string modelName = modelConfig.modelName;
    std::string xmlName = "versionInfo";
    return FileUtils::NormalizePath(modelConfig.downloadPath + "/" + xmlName + ".xml");
}

void ModelDownloadManager::CopyModel(const ModelConfig &config)
{
    int32_t ret = CopySingleModelFromOta(config);
    if (ret == static_cast<int32_t>(MMSError::E_OK)) {
        return;
    }
    ModelDownloadInfo modelInfo(config.modelName, config.downloadPath, config.modelVersionCode,
                                ModelStatus::COPY_FAILED, config.modelEnable, DOWNLOAD_SUCCESS_PROCESS);
    ProcessDownloadOver(ret, modelInfo);
}

int32_t ModelDownloadManager::CopySingleModelFromOta(const ModelConfig &config)
{
    if (config.modelName.empty()) {
        MMS_LOGW("Model name is empty");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }

    if (!FileUtils::CreateDirectory(config.downloadPath, MODEL_FILE_DIR_PERMISSION)) {
        MMS_LOGW("Create directory failed.");
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
    }
    int32_t fd = -1;
    std::string zipFile = GetZipFile(config);
    FILE *file = fopen(zipFile.c_str(), "wb");
    if (file == nullptr) {
        MMS_LOGE("Failed to open zip file, errno: %{public}d, errMsg: %{public}s", errno, strerror(errno));
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
    }
    if (!FileUtils::ChmodFileOrDir(zipFile, MODEL_FILE_PERMISSION)) {
        MMS_LOGE("Chmod zip file failed.");
        fclose(file);
        FileUtils::DeleteFile(zipFile);
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
    }
    fd = fileno(file);
    if (fd < 0) {
        MMS_LOGE("Failed to get fd from file, errno: %{public}d, errMsg: %{public}s", errno, strerror(errno));
        fclose(file);
        FileUtils::DeleteFile(zipFile);
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
    }

    std::vector<ModelConfig> configs = {config};
    std::vector<int32_t> fds = {fd};
    MMS_LOGI("Starting async install for model: %{public}s", config.modelName.c_str());
    if (downloadAdapter_ == nullptr) {
        MMS_LOGE("downloadAdapter_ is null");
        int fcloseRet = fclose(file);
        if (fcloseRet != 0) {
            MMS_LOGE("fclose failed, ret=%{public}d", fcloseRet);
        }
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    int32_t ret = downloadAdapter_->Install(configs, fds);
    int fcloseRet = fclose(file);
    if (fcloseRet != 0) {
        MMS_LOGE("fclose failed, ret=%{public}d", fcloseRet);
    }
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "Copy model from ota path failed, ret=%{public}d", ret);
    return static_cast<int32_t>(MMSError::E_OK);
}

bool ModelDownloadManager::DeleteZipFile(const ModelConfig &modelConfig)
{
    std::string zipPath = GetZipFile(modelConfig);
    return FileUtils::DeleteFile(zipPath);
}

bool ModelDownloadManager::IsModelCompatible(const std::string &xmlPath, ModelDownloadInfo &info,
    const std::string &curModelVer)
{
    if (xmlPath.empty()) {
        MMS_LOGE("xml path is empty");
        return false;
    }
    ModelXmlConfig xmlConfig{};
    int32_t ret = ModelXmlParser::GetInstance().Parse(xmlPath, xmlConfig);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Xml parse failed, ret=%{public}d", ret);
        return false;
    }

    // 1. 检查模型版本兼容性
    if (!IsModelVersionCompatible(curModelVer, xmlConfig.minCompatibleVersion)) {
        MMS_LOGE("Model version isn't compatible, curModelVer: %{public}s, minComp:  %{public}s", curModelVer.c_str(),
            xmlConfig.minCompatibleVersion.c_str());
        return false;
    }
    // 2. 检查系统版本兼容性
    std::string curSystemVer = OHOS::system::GetParameter("const.product.os.dist.version", "0");
    if (!IsSystemVersionCompatible(curSystemVer, xmlConfig.systemVersion)) {
        MMS_LOGE("System version isn't compatible, curSystemVer: %{public}s", curSystemVer.c_str());
        return false;
    }
    // 3. 刷新配置为下载最新模型的信息
    info.SetVersion(xmlConfig.modelVersionCode);
    info.SetIsEnabled(xmlConfig.modelEnable);
    return true;
}

bool ModelDownloadManager::IsModelVersionCompatible(const std::string &curModelVer,
                                                    const std::string &compatibleModelVer)
{
    if (curModelVer.length() != VERSION_LEN || compatibleModelVer.length() != VERSION_LEN) {
        MMS_LOGE("Model version length check failed, expected length=%{public}d", VERSION_LEN);
        return false;
    }

    auto isAllDigits = [](const std::string &str) {
        return std::all_of(str.begin(), str.end(), ::isdigit);
    };
    if (!isAllDigits(curModelVer) || !isAllDigits(compatibleModelVer))
        return false;

    std::string currentMajor = curModelVer.substr(0, MAJOR_VERSION);
    std::string currentMinor = curModelVer.substr(MAJOR_VERSION, MINOR_VERSION);
    std::string compatibleMajor = compatibleModelVer.substr(0, MAJOR_VERSION);
    std::string compatibleMinor = compatibleModelVer.substr(MAJOR_VERSION, MINOR_VERSION);

    auto currentMajOpt = TryParseInt(currentMajor);
    auto compatibleMajOpt = TryParseInt(compatibleMajor);
    auto currentMinOpt = TryParseInt(currentMinor);
    auto compatibleMinOpt = TryParseInt(compatibleMinor);
    if (!currentMajOpt || !compatibleMajOpt || !currentMinOpt || !compatibleMinOpt) {
        MMS_LOGE("Failed to parse model version");
        return false;
    }

    int currentMaj = *currentMajOpt;
    int compatibleMaj = *compatibleMajOpt;
    int currentMin = *currentMinOpt;
    int compatibleMin = *compatibleMinOpt;

    if (currentMaj == compatibleMaj) {
        return currentMin >= compatibleMin;
    }
    return currentMaj >= compatibleMaj;
}

bool ModelDownloadManager::IsSystemVersionCompatible(const std::string &curSystemVer, const std::string &otaSystemVer)
{
    // System version format: x.x.x, eg: 6.0.0, 6.1.1, 7.0.0
    // curSystemVer >= otaSystemVer is compatible
    std::vector<int> curVersion(SYSTEM_VERSION_LEN, 0);
    std::stringstream ss(curSystemVer);
    std::string token;
    size_t idx = 0;
    while (std::getline(ss, token, '.') && idx < SYSTEM_VERSION_LEN) {
        auto valOpt = TryParseInt(token);
        if (!valOpt) {
            MMS_LOGW("Failed to parse current system version");
            return false;
        }
        curVersion[idx++] = *valOpt;
    }

    std::vector<int> otaVersion(SYSTEM_VERSION_LEN, 0);
    std::stringstream otaSs(otaSystemVer);
    idx = 0;
    while (std::getline(otaSs, token, '.') && idx < SYSTEM_VERSION_LEN) {
        auto valOpt = TryParseInt(token);
        if (!valOpt) {
            MMS_LOGW("Failed to parse OTA system version");
            return false;
        }
        otaVersion[idx++] = *valOpt;
    }

    return !std::lexicographical_compare(curVersion.begin(), curVersion.end(), otaVersion.begin(), otaVersion.end());
}

int32_t ModelDownloadManager::GetUpdateInfo(const ModelConfig &modelConfig, ModelDownloadInfo &info)
{
    if (downloadAdapter_ == nullptr) {
        MMS_LOGE("downloadAdapter_ is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    return downloadAdapter_->GetUpdateInfo(modelConfig, info);
}

int32_t ModelDownloadManager::DeleteModel(const ModelConfig &modelConfig)
{
    MMS_LOGI("Delete modelName:%{public}s", modelConfig.modelName.c_str());
    if (downloadAdapter_ == nullptr) {
        MMS_LOGE("downloadAdapter_ is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    int32_t ret = downloadAdapter_->Delete(modelConfig);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Delete Model failed");
        return ret;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelDownloadManager::EnsureDownloadCallback(const ModelConfig &modelConfig)
{
    MMS_LOGI("EnsureDownloadCallback, modelName=%{public}s", modelConfig.modelName.c_str());
    if (downloadAdapter_ == nullptr) {
        MMS_LOGE("downloadAdapter_ is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    auto callback = [](const ModelUpdateCallbackInfo &info) {
        ModelDownloadManager::GetInstance().DownloadCallback(info);
    };
    return downloadAdapter_->RegisterDownloadCallback(modelConfig, callback);
}

}  // namespace ModelManagerService
}  // namespace OHOS