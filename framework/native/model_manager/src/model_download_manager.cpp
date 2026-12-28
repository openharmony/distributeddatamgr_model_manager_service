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
#include <vector>

#include "common.h"
#include "common_utils.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "mms_sha256_hasher.h"
#include "file_utils.h"
#include "model_download_info.h"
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
// Maximum number of download tasks (transfer or install) running at the same
// time. Further queued tasks wait until a slot is released.
constexpr int32_t MAX_CONCURRENT_DOWNLOADS = 3;
#ifdef MMS_USE_CONCURRENT_QUEUE
// Maximum number of accepted tasks that have not started transferring yet
// (downloadQueue_ + pendingDownloadQueue_). A request for a model that is not
// in flight is rejected synchronously with E_NO_MORE_TASKS once this is used up.
constexpr size_t MAX_WAITING_DOWNLOADS = 2;
// Hard cap of tasks accepted at the same time: running plus waiting ones.
constexpr size_t MAX_IN_FLIGHT_DOWNLOADS = static_cast<size_t>(MAX_CONCURRENT_DOWNLOADS) + MAX_WAITING_DOWNLOADS;
#endif

// Timer names must be unique per running task: several downloads can reach a
// terminal state at the same moment, and a shared name would make one timer
// registration overwrite another in the timer map.
std::string MakeExecuteNextTimerName(const std::string &modelName)
{
    return EXECUTE_NEXT_DOWNLOAD + "_" + modelName;
}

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

// Whether the configured network precondition is met for a download. Every
// download needs a real Wi-Fi connection; there is no user-facing switch for
// it. The PLUGIN/ROM extend paths only reach this check when the model is
// restricted to Wi-Fi.
bool IsNetworkReady(const ModelConfig &config)
{
    if (config.updateType == UpdateType::HTTPS) {
        return CommonUtils::IsWifiConnected();
    }
    return CommonUtils::CheckWlanState() == static_cast<int32_t>(MMSError::E_OK);
}

constexpr int32_t CLEANUP_MAX_RETRY = 3;

// Parks a task taken from the download queue in the pending queue. Push keeps
// the acceptance order number so the task returns to the download queue ahead
// of tasks accepted later than it; a model that is already pending keeps its
// earlier position.
static void ParkTaskInPending(OrderedTaskQueue &pendingQueue, const QueuedTask &task)
{
    if (!pendingQueue.Push(task)) {
        pendingQueue[task.modelName] = task.config;
    }
}

// Removes one stale version directory with bounded retries.
void DeleteOldVersionDir(const fs::path &dirPath)
{
    for (int32_t retry = 0; retry < CLEANUP_MAX_RETRY; ++retry) {
        if (!fs::exists(dirPath) || FileUtils::DeleteDir(dirPath)) {
            break;
        }
    }
}

// Deletes version directories that are older than the installed version
// within the SAME major (a smaller minor, or a smaller patch at the same
// minor); other majors are left intact.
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
        if (!dirVersion.valid || dirVersion.major != installedVersion.major) {
            continue;
        }
        bool olderMinor = dirVersion.minor < installedVersion.minor;
        bool olderPatch = dirVersion.minor == installedVersion.minor &&
                          dirVersion.patch < installedVersion.patch;
        if (olderMinor || olderPatch) {
            DeleteOldVersionDir(entry.path());
        }
    }
}
}  // namespace

ModelDownloadManager::ModelDownloadManager()
{
    // The concrete download backend is the adapter created by
    // MmsExtendLoader and set through SetDownloadExtend; it is null
    // when no download adapter is available.
    auto callback = [](MmsCommonEvent event) {
        ModelDownloadManager::GetInstance().CommEventCallback(event);
    };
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
    FlushDownloadAndPendingQueue();
    ExecuteNextDownload();
}

void ModelDownloadManager::ProcessWifiDisConnected()
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    // Pause every active Wi-Fi-only task; cellular downloads are unaffected.
    std::vector<ModelConfig> wifiOnlyTasks;
    for (const auto &task : activeDownloads_) {
        if (task.second.network == NetworkType::NETWORK_ONLY_WIFI) {
            wifiOnlyTasks.push_back(task.second);
        }
    }
    if (wifiOnlyTasks.empty()) {
        MMS_LOGI("No network wifi task, no need process");
        return;
    }
    for (const ModelConfig &config : wifiOnlyTasks) {
        int32_t ret = Pause(config);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Wifi disconnect pause download model failed");
        }
        pendingDownloadQueue_[config.modelName] = config;
    }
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
    // Only cellular downloads are affected by user switch (auth is user-level).
    std::vector<ModelConfig> unauthorizedTasks;
    for (const auto &task : activeDownloads_) {
        if (task.second.network == NetworkType::NETWORK_WIFI_AND_CELLULAR &&
            !IsCellularAuthValid(task.second)) {
            unauthorizedTasks.push_back(task.second);
        }
    }
    for (const ModelConfig &config : unauthorizedTasks) {
        PauseCellularDownloadIfUnauthorized(config, 0);
    }
    // Re-evaluate pending queue under new active user and try next download.
    FlushDownloadAndPendingQueue();
    ExecuteNextDownload();
}

// Moves the download tasks that meet the conditions to the download queue.
void ModelDownloadManager::FlushDownloadAndPendingQueue()
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    if (pendingDownloadQueue_.empty()) {
        MMS_LOGI("No task in pending download queue");
        return;
    }

    std::vector<std::string> keysToMove;
    bool wlanState = CommonUtils::CheckWlanState() == static_cast<int32_t>(MMSError::E_OK);

    for (const auto &kv : pendingDownloadQueue_) {
        if (IsPendingTaskReady(kv.second, wlanState)) {
            keysToMove.push_back(kv.first);
        }
    }

    for (const auto &key : keysToMove) {
        QueuedTask task;
        // Push keeps the acceptance order number: a pending task accepted
        // before the tasks already in downloadQueue_ stays ahead of them. A
        // model that is already in the download queue keeps its position and
        // takes the pending config.
        if (pendingDownloadQueue_.Take(key, task) && !downloadQueue_.Push(task)) {
            downloadQueue_[task.modelName] = task.config;
        }
    }
}

bool ModelDownloadManager::IsPendingTaskReady(const ModelConfig &config, bool wlanState)
{
    if (wlanState && config.network == NetworkType::NETWORK_ONLY_WIFI) {
        return true;
    }
    if (config.network != NetworkType::NETWORK_WIFI_AND_CELLULAR) {
        return false;
    }
    // The launch gate (ExecuteDownloadModel) requires a real Wi-Fi connection
    // for every HTTPS download. A HTTPS task that is moved without that
    // connection would only be set DOWNLOADING, rejected by the gate and put
    // back as UNDOWNLOADED without any callback, so it stays parked until the
    // Wi-Fi is back. wlanState already implies the connection.
    if (config.updateType == UpdateType::HTTPS && !wlanState && !IsNetworkReady(config)) {
        MMS_LOGI("Pending HTTPS task skipped, Wi-Fi not connected: %{public}s", config.modelName.c_str());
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
    ReleaseActiveDownload(modelInfo.GetName());  // Download over
    {
        std::lock_guard<std::mutex> lock(cbMutex_);
        if (downloadCallback_) {
            downloadCallback_(ret, modelInfo);
        }
    }
    auto task = [](const std::string &) {
        ModelDownloadManager::GetInstance().ExecuteNextDownload();
    };
    MMSTimer::GetInstance().StartTimer(MakeExecuteNextTimerName(modelInfo.GetName()), SHORT_TIME, task);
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
    ReleaseActiveDownload(modelInfo.GetName());  // Download over
    auto task = [](const std::string &) {
        ModelDownloadManager::GetInstance().ExecuteNextDownload();
    };
    MMSTimer::GetInstance().StartTimer(MakeExecuteNextTimerName(modelInfo.GetName()), SHORT_TIME, task);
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

    if (downloadConfig.updateType == UpdateType::PLUGIN ||
        downloadConfig.updateType == UpdateType::HTTPS) {
        auto task = [this, downloadConfig](const std::string &name) {
            // A direct-download (HTTPS) adapter already produced the zip at the
            // final path: go straight to verification/extraction instead of the
            // PLUGIN adapter's copy step.
            if (downloadConfig.updateType == UpdateType::HTTPS) {
                this->InstallModel(downloadConfig);
                return;
            }
            this->CopyModel(downloadConfig);
        };
        MMSTimer::GetInstance().StartTimer(MakeExecuteNextTimerName(downloadConfig.modelName), SHORT_TIME, task);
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
    MMSTimer::GetInstance().StartTimer(MakeExecuteNextTimerName(downloadConfig.modelName), SHORT_TIME, task);
}

int32_t ModelDownloadManager::FindDownloadConfig(const std::string &modelName, ModelConfig &config)
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    auto activeIt = activeDownloads_.find(modelName);
    if (activeIt != activeDownloads_.end()) {
        config = activeIt->second;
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
    auto activeIt = activeDownloads_.find(config.modelName);
    if (activeIt != activeDownloads_.end()) {
        activeIt->second = config;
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
    // Only active tasks reach the adapter progress callback; no gate to set.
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
    // An install-chain failure reported by an adapter (for HTTPS models the
    // package checksum verification, EB-5) carries the unified install error
    // code; `ret` still holds the E_OK of the config lookup here.
    ret = static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INSTALL_FAILED);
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
    // The task entered DOWNLOADING in LaunchDownloadTask, so the status is
    // put back here as ProcessDownloadCancel does: READY for an installed
    // model, UNDOWNLOADED otherwise. Left in DOWNLOADING, the model answered
    // every later request with "no need download" until the next start.
    MMS_LOGI("Model %{public}s already up to date", modelName.c_str());
    ModelStatus restoreStatus = ModelStatus::READY;
    ModelConfig modelConfig;
    int32_t ret = ModelConfigManager::GetInstance().GetInstallModelConfig(modelName, modelConfig);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        restoreStatus = ModelStatus::UNDOWNLOADED;
    }
    ret = ModelStatusManager::GetInstance().SetModelStatus(modelName, restoreStatus);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        // No transfer owns the model any more, so the slot is released anyway.
        MMS_LOGW("No update: restore the status of %{public}s failed, ret %{public}d", modelName.c_str(), ret);
    }
    ReleaseActiveDownload(modelName);
    auto noUpdateTask = [](const std::string &) {
        ModelDownloadManager::GetInstance().ExecuteNextDownload();
    };
    MMSTimer::GetInstance().StartTimer(MakeExecuteNextTimerName(modelName), SHORT_TIME, noUpdateTask);
}

int32_t ModelDownloadManager::GetModelUpdateInfo(const ModelConfig &modelConfig, ModelDownloadInfo &info)
{
    info.SetName(modelConfig.modelName)
        .SetVersion(modelConfig.modelVersionCode)
        .SetIsEnabled(modelConfig.modelEnable);

    // HTTPS models: update info is derived by the download adapter.
    if (modelConfig.updateType == UpdateType::HTTPS) {
        // No download backend: HTTPS models are not supported in this
        // deployment (the SA runs degraded, OTA features unavailable).
        if (downloadAdapter_ == nullptr) {
            MMS_LOGE("downloadAdapter_ is null");
            return static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT);
        }
        return downloadAdapter_->GetUpdateInfo(modelConfig, info);
    }
    return GetExtendUpdateInfo(modelConfig, info);
}

int32_t ModelDownloadManager::GetExtendUpdateInfo(const ModelConfig &modelConfig, ModelDownloadInfo &info)
{
    // No download backend: PLUGIN/CLOUD_ROM updates are not supported in this
    // deployment (the SA runs degraded, OTA features unavailable).
    if (downloadAdapter_ == nullptr) {
        MMS_LOGE("downloadAdapter_ is null");
        return static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT);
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
    // Keep the package size in raw bytes; it may exceed the uint32_t range.
    info.SetModelSize(first.pluginPackageSize);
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

void ModelDownloadManager::SetDownloadExtend(IModelDownloadAdapter *adapter)
{
    if (adapter == nullptr) {
        return;
    }
    downloadAdapter_ = adapter;
    hasDownloadExtend_ = true;
}

int32_t ModelDownloadManager::Download(const ModelConfig &modelConfig)
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
#ifdef MMS_USE_CONCURRENT_QUEUE
    // Admission is decided before anything is queued, so both a repeated
    // request and a rejected one leave the task containers untouched.
    if (IsTaskInFlight(modelConfig.modelName)) {
        return AcceptRepeatedDownload(modelConfig);
    }
    if (IsTaskQuotaExhausted()) {
        MMS_LOGW("Download task quota exhausted, reject model: %{public}s", modelConfig.modelName.c_str());
        return static_cast<int32_t>(MMSError::E_NO_MORE_TASKS);
    }
#endif
    AddTaskToQueue(modelConfig);
    return ExecuteNextDownload();
}

#ifdef MMS_USE_CONCURRENT_QUEUE
bool ModelDownloadManager::IsTaskInFlight(const std::string &modelName)
{
    return activeDownloads_.count(modelName) != 0 || downloadQueue_.count(modelName) != 0 ||
        pendingDownloadQueue_.count(modelName) != 0;
}

bool ModelDownloadManager::IsTaskQuotaExhausted()
{
    size_t waiting = downloadQueue_.size() + pendingDownloadQueue_.size();
    return waiting >= MAX_WAITING_DOWNLOADS || activeDownloads_.size() + waiting >= MAX_IN_FLIGHT_DOWNLOADS;
}

// Moves the task modelName from the pending queue to the download queue when
// a repeated (explicit) request for it meets the network and auth conditions
// of a launch, so that ExecuteNextDownload starts it in acceptance order as
// soon as a download slot is free. The task keeps its acceptance order
// number and its slot in the task quota.
void ModelDownloadManager::WakeParkedTask(const std::string &modelName)
{
    auto it = pendingDownloadQueue_.find(modelName);
    if (it == pendingDownloadQueue_.end()) {
        return;
    }
    // Checked before the task leaves the pending queue: the network
    // condition here and the cellular auth below, which ExecuteNextDownload
    // checks again on the moved task. CheckDownloadParam is not repeated: it
    // only rejects a Wi-Fi-only task without a Wi-Fi connection, which the
    // check above already returned.
    const ModelConfig &config = it->second;
    bool needsNetwork = config.updateType == UpdateType::HTTPS ||
        config.network == NetworkType::NETWORK_ONLY_WIFI;
    if (needsNetwork && !IsNetworkReady(config)) {
        MMS_LOGI("Parked task %{public}s keeps waiting, network not ready", modelName.c_str());
        return;
    }
    if (config.network == NetworkType::NETWORK_WIFI_AND_CELLULAR && !IsCellularAuthValid(config)) {
        return;
    }
    MMS_LOGI("Explicit request resumes parked task: %{public}s", modelName.c_str());
    QueuedTask task;
    if (pendingDownloadQueue_.Take(modelName, task) && !downloadQueue_.Push(task)) {
        downloadQueue_[task.modelName] = task.config;
    }
}

int32_t ModelDownloadManager::AcceptRepeatedDownload(const ModelConfig &modelConfig)
{
    // An active task is neither restarted nor queued a second time, so its
    // progress callbacks continue unchanged.
    if (activeDownloads_.count(modelConfig.modelName) != 0) {
        MMS_LOGI("Model %{public}s is already downloading, ignore the repeated download request",
            modelConfig.modelName.c_str());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    // A waiting task keeps its slot and position. It takes the latest config
    // and is evaluated again, so a task parked in the pending queue (for
    // example while cellular auth was missing) starts once its conditions
    // are met. As the repeated request is an explicit one, the parked task
    // is also woken by name (WakeParkedTask) before the whole pending queue
    // is evaluated again.
    MMS_LOGI("Model %{public}s is already waiting, evaluate the queued task again",
        modelConfig.modelName.c_str());
    UpdateDownloadConfig(modelConfig);
    WakeParkedTask(modelConfig.modelName);
    FlushDownloadAndPendingQueue();
    ExecuteNextDownload();
    return static_cast<int32_t>(MMSError::E_OK);
}
#endif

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
    ReleaseActiveDownload(config.modelName);  // Install over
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
    // 3. check hash. A HTTPS package has been verified by the download adapter
    //    against the checksum of its cloud descriptor (the adapter requests no
    //    package without one), so the manager does not verify it again. For
    //    every other adapter type the manager is the one that verifies: when
    //    the adapter provides no checksum there is nothing to verify against,
    //    and the package is not installed (reported as INSTALL_FAILED).
    std::string zipHash = GetTargetZipHash(modelConfig);
    if (!zipHash.empty()) {
        int32_t hashRet = VerifyZipHash(zipFile, zipHash);
        if (hashRet != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGE("ZIP hash verification failed for model: %{public}s", modelConfig.modelName.c_str());
            return hashRet;
        }
    } else if (modelConfig.updateType == UpdateType::HTTPS) {
        MMS_LOGI("HTTPS package verified by the download adapter, skip ZIP verification");
    } else {
        MMS_LOGE("No checksum for model: %{public}s, refuse to install", modelConfig.modelName.c_str());
        return static_cast<int32_t>(MMSError::E_MODEL_VERIFY_FAILED);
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
    if (downloadAdapter_ == nullptr) {
        MMS_LOGE("downloadAdapter_ is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    int32_t ret = downloadAdapter_->Cancel(modelConfig);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Cancel download failed");
        return ret;
    }
    // DeleteZipFile only relevant for PLUGIN (CLOUD_ROM/built-in path have no
    // extend-staged zip next to the install directory).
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
    // A direct-download (HTTPS) adapter verifies the resolved checksum itself
    // right after download. Returning empty here makes the manager's
    // extraction-time check skip, avoiding a double verification.
    if (modelConfig.updateType == UpdateType::HTTPS) {
        return "";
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

    bool httpsInstallRetry = false;
    if (modelStatus == ModelStatus::INSTALL_FAILED) {
        if (config.updateType == UpdateType::HTTPS) {
            // The install stage of a HTTPS model is entered from DOWNLOADING
            // (its stored status never becomes INSTALLING) and the adapter
            // deletes a package that failed its checksum. A retry therefore
            // downloads and verifies the package again: the status is
            // converted below, once the network gate has passed. The
            // retry-install of the copy-based types is unchanged.
            httpsInstallRetry = true;
        } else {
            auto task = [this, config](const std::string &name) {
                this->InstallModel(config);
            };
            return MMSTimer::GetInstance().StartTimer(config.modelName, SHORT_TIME, task);
        }
    }

    // Network gating shared by all paths: HTTPS downloads always require a
    // real Wi-Fi connection; CLOUD_ROM/PLUGIN only require it when the model
    // is restricted to Wi-Fi by its network config.
    if (config.updateType == UpdateType::HTTPS ||
        config.network == NetworkType::NETWORK_ONLY_WIFI) {
        if (!IsNetworkReady(config)) {
            MMS_LOGE("Network not available for model: %{public}s", config.modelName.c_str());
            return static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE);
        }
    }

    auto callback = [](const ModelUpdateCallbackInfo &info) {
        ModelDownloadManager::GetInstance().DownloadCallback(info);
    };
    if (downloadAdapter_ == nullptr) {
        MMS_LOGE("downloadAdapter_ is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    if (httpsInstallRetry) {
        // INSTALL_FAILED -> UNDOWNLOADED -> DOWNLOADING: both are legal
        // transitions, so the callbacks of the new download find the model in
        // DOWNLOADING. A rejected conversion means the new download could not
        // record its state, so it is not started.
        ModelStatusManager &statusManager = ModelStatusManager::GetInstance();
        int32_t ret = statusManager.SetModelStatus(config.modelName, ModelStatus::UNDOWNLOADED);
        if (ret == static_cast<int32_t>(MMSError::E_OK)) {
            ret = statusManager.SetModelStatus(config.modelName, ModelStatus::DOWNLOADING);
        }
        MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
            "Failed to move model %{public}s from INSTALL_FAILED back to DOWNLOADING", config.modelName.c_str());
    }
    return downloadAdapter_->Download(config, callback);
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

int32_t ModelDownloadManager::LaunchDownloadTask(const ModelConfig &config)
{
    MMS_LOGI("Starting download for model: %{public}s", config.modelName.c_str());
    // Enter DOWNLOADING before the transfer starts so an early async failure
    // (e.g. open part file / connect error) can legally reach DOWNLOAD_FAILED.
    ModelStatusManager::GetInstance().SetModelStatus(config.modelName, ModelStatus::DOWNLOADING);
    activeDownloads_[config.modelName] = config;
    int32_t ret = ExecuteDownloadModel(config);
    if (ret == static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    MMS_LOGW("Execute download model failed, move task back to pending queue");
    // The task was removed from the download queue above. If the download
    // fails synchronously, put it back into the pending queue instead of
    // dropping it, so that a later wifi/screen/user event can retry it via
    // FlushDownloadAndPendingQueue + ExecuteNextDownload.
    activeDownloads_.erase(config.modelName);
    pendingDownloadQueue_[config.modelName] = config;
    ModelStatusManager::GetInstance().SetModelStatus(config.modelName, ModelStatus::UNDOWNLOADED);
    return ret;
}

void ModelDownloadManager::ReleaseActiveDownload(const std::string &modelName)
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    if (activeDownloads_.erase(modelName) == 0) {
        MMS_LOGW("No active download slot for model: %{public}s", modelName.c_str());
    }
}

int32_t ModelDownloadManager::ExecuteNextDownload()
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    bool anyLaunched = false;
    int32_t firstFailRet = static_cast<int32_t>(MMSError::E_OK);
    auto it = downloadQueue_.begin();
    while (it != downloadQueue_.end() &&
        activeDownloads_.size() < static_cast<size_t>(MAX_CONCURRENT_DOWNLOADS)) {
        // A model already in the active set must not start a second transfer;
        // keep the task queued until the active one reaches a terminal state.
        if (activeDownloads_.find(it->first) != activeDownloads_.end()) {
            ++it;
            continue;
        }
        // Take keeps the acceptance order number, so a task parked in the
        // pending queue returns to the download queue ahead of tasks accepted
        // later than it.
        QueuedTask task;
        it = downloadQueue_.Take(it, task);
        const ModelConfig &config = task.config;
        if (!CheckDownloadParam(config)) {
            MMS_LOGI("Tasks not match download condition, modelName:%{public}s", config.modelName.c_str());
            ParkTaskInPending(pendingDownloadQueue_, task);
            continue;
        }
        // For cellular downloads, skip if auth is no longer valid for current user.
        if (config.network == NetworkType::NETWORK_WIFI_AND_CELLULAR && !IsCellularAuthValid(config)) {
            MMS_LOGI("Cellular task no auth for current user, move to pending: %{public}s",
                config.modelName.c_str());
            ParkTaskInPending(pendingDownloadQueue_, task);
            continue;
        }
        int32_t ret = LaunchDownloadTask(config);
        if (ret == static_cast<int32_t>(MMSError::E_OK)) {
            anyLaunched = true;
        } else if (!anyLaunched && firstFailRet == static_cast<int32_t>(MMSError::E_OK)) {
            firstFailRet = ret;
        }
    }
    // Keep the single-task contract: when this call launched nothing, surface
    // the synchronous failure of the first launch attempt instead of E_OK.
    if (!anyLaunched) {
        return firstFailRet;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

std::string ModelDownloadManager::GetZipFile(const ModelConfig &modelConfig)
{
    std::string modelName = modelConfig.modelName;
    // Direct HTTPS downloads stage the ZIP in the unified package directory;
    // the PLUGIN path keeps the ZIP next to the install directory.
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