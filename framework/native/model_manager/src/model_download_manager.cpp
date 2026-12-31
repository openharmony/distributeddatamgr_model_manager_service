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

#include <algorithm>
#include <cctype>
#include <cerrno>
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
// Upper limit of concurrent download tasks. Tasks beyond the limit stay in
// the download queue until an in-flight slot is freed. Serial downloading by
// default; can be overridden at build time via -DMMS_MAX_CONCURRENT_DOWNLOADS.
#ifndef MMS_MAX_CONCURRENT_DOWNLOADS
#define MMS_MAX_CONCURRENT_DOWNLOADS 1
#endif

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

// Timer names must be unique per running task: several downloads can reach a
// terminal state at the same moment, and a shared name would make one timer
// registration overwrite another in the timer map.
std::string MakeExecuteNextTimerName(const std::string &modelName)
{
    return EXECUTE_NEXT_DOWNLOAD + "_" + modelName;
}

// Clears the ExecuteNextDownload re-entrancy latch on scope exit, including
// when the scheduling loop exits via an exception; otherwise a thrown exception
// would disable scheduling permanently (every later call returns early).
class SchedulingGuard {
public:
    SchedulingGuard(std::recursive_mutex &mutex, bool &flag) : mutex_(mutex), flag_(flag) {}
    ~SchedulingGuard()
    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        flag_ = false;
    }
private:
    std::recursive_mutex &mutex_;
    bool &flag_;
};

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

// Whether the network precondition for starting a transfer is met. HTTPS cloud
// downloads are explicitly requested and are gated solely by a real Wi-Fi
// connection. The other update types are gated by the network type configured
// for the model (Wi-Fi only / Wi-Fi + cellular).
bool IsNetworkReady(const ModelConfig &config)
{
    if (config.updateType == UpdateType::HTTPS) {
        return NetworkManager::GetInstance().GetNetState() == MmsNetState::NET_WIFI;
    }
    return CommonUtils::CheckNetworkState(config.network) == static_cast<int32_t>(MMSError::E_OK);
}

// The condition a download lacks while the device has no network at all: the
// network type the model is restricted to names it.
int32_t NoNetworkPauseReason(const ModelConfig &config)
{
    if (config.network == NetworkType::NETWORK_ONLY_WIFI) {
        return static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE);
    }
    return static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE);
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
    // The concrete download backend is supplied at runtime by the
    // model_download_adapter component (libmms_download_adapter.z.so) loaded
    // through MmsExtendLoader; there is no built-in download adapter.
    auto callback = [](MmsCommonEvent event) {
        ModelDownloadManager::GetInstance().CommEventCallback(event);
    };
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_NETWORK_CONNECTED, callback);
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_NETWORK_DISCONNECTED, callback);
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
        case MmsCommonEvent::EVENT_NETWORK_CONNECTED:
            MMS_LOGI("DownLoad process network connect event");
            ProcessNetworkConnected();
            break;
        case MmsCommonEvent::EVENT_NETWORK_DISCONNECTED:
            MMS_LOGI("DownLoad process network disconnect event");
            ProcessNetworkDisConnected();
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

// The queues are changed under mapMutex_; the business is told and the next task
// scheduled only after the lock is released. Both enter the business callback chain
// or the engine, which must never run while mapMutex_ is held: the callers of this
// manager take its lock while holding their own, and would deadlock the other way round.
void ModelDownloadManager::ProcessNetworkConnected()
{
    // The network may switch between WIFI and cellular without becoming unavailable.
    // Pause the in-flight tasks when the new network no longer matches their config,
    // carrying the unmet network condition as the pause reason.
    std::vector<NetworkPause> pausedTasks;
    {
        std::lock_guard<std::recursive_mutex> lock(mapMutex_);
        for (const auto &kv : activeDownloads_) {
            if (!kv.second.networkTransferActive) {
                continue;
            }
            int32_t networkErr = CommonUtils::CheckNetworkState(kv.second.config.network);
            if (networkErr != static_cast<int32_t>(MMSError::E_OK)) {
                pausedTasks.push_back(NetworkPause{kv.second.config, networkErr, 0});
            }
        }
        for (const auto &task : pausedTasks) {
            MMS_LOGI("Network switch no longer matches task, pause: %{public}s", task.config.modelName.c_str());
            PauseTaskForNetwork(task.config);
        }
        FlushDownloadAndPendingQueue();
    }
    ReportNetworkPauses(pausedTasks);
    ExecuteNextDownload();
}

void ModelDownloadManager::ProcessNetworkDisConnected()
{
    // No network at all: every configured download type is unsatisfied, pause the
    // tasks and report the pause with the network-unavailable error as its reason.
    std::vector<NetworkPause> pausedTasks;
    {
        std::lock_guard<std::recursive_mutex> lock(mapMutex_);
        for (const auto &kv : activeDownloads_) {
            if (kv.second.networkTransferActive) {
                pausedTasks.push_back(NetworkPause{kv.second.config, NoNetworkPauseReason(kv.second.config), 0});
            }
        }
        if (pausedTasks.empty()) {
            MMS_LOGI("No downloading task");
            return;
        }
        for (const auto &task : pausedTasks) {
            PauseTaskForNetwork(task.config);
        }
    }
    ReportNetworkPauses(pausedTasks);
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
        PauseTaskForNetwork(config);
    }
    // Reported with mapMutex_ released, see ProcessNetworkConnected.
    ReportNetworkPauses({ NetworkPause{config, static_cast<int32_t>(MMSError::MANAGE_E_USER_SWITCH_PAUSED),
        progress} });
    ExecuteNextDownload();
}

// Network-initiated pause: unlike Pause() it does not set the user-paused
// latch, so the task auto-resumes once the network matches again.
int32_t ModelDownloadManager::PauseForNetwork(const ModelConfig &modelConfig)
{
    return PauseInternal(modelConfig);
}

void ModelDownloadManager::PauseTaskForNetwork(const ModelConfig &config)
{
    int32_t pauseRet = PauseForNetwork(config);
    if (pauseRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Pause download for network failed: %{public}d", pauseRet);
        // Pause rejected by the backend: no DOWNLOAD_PAUSE callback will be
        // delivered, so the download slot must be released here. Otherwise
        // ExecuteNextDownload is blocked forever and the queued task can
        // never resume after the network recovers.
        ReleaseActiveDownload(config.modelName);
    }
    EnqueueTask(pendingDownloadQueue_, config);
    // The adapter reports the pause it was asked for as well: that report only
    // confirms this one and is not told to the business a second time.
    networkPausedModels_.insert(config.modelName);
}

void ModelDownloadManager::ReportNetworkPauses(const std::vector<NetworkPause> &pauses)
{
    // The pause is reported together with its reason; without this the business only
    // sees a paused download and cannot tell a network loss from its own pause.
    for (const auto &pause : pauses) {
        ModelDownloadInfo modelInfo(pause.config.modelName, pause.config.downloadPath,
            pause.config.modelVersionCode, ModelStatus::DOWNLOAD_PAUSED, pause.config.modelEnable, pause.progress);
        NotifyDownloadCallback(pause.pauseErr, modelInfo);
    }
}

int32_t ModelDownloadManager::HandleNetworkPausedTask(const ModelConfig &config, bool &pausedByService)
{
    pausedByService = false;
    if (config.modelName.empty()) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    // The service paused this task itself and already told the business.
    pausedByService = networkPausedModels_.erase(config.modelName) > 0;
    // A business-initiated pause must not be resumed automatically.
    if (userPausedModels_.find(config.modelName) != userPausedModels_.end()) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    int32_t networkErr = CommonUtils::CheckNetworkState(config.network);
    if (networkErr == static_cast<int32_t>(MMSError::E_OK)) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    MMS_LOGI("Task paused by network, keep for resume: %{public}s", config.modelName.c_str());
    EnqueueTask(pendingDownloadQueue_, config);
    return networkErr;
}

void ModelDownloadManager::ProcessUserSwitched()
{
    // Only cellular downloads are affected by user switch (auth is user-level).
    std::vector<NetworkPause> pausedTasks;
    {
        std::lock_guard<std::recursive_mutex> lock(mapMutex_);
        for (const auto &kv : activeDownloads_) {
            const ModelConfig &taskConfig = kv.second.config;
            if (taskConfig.network == NetworkType::NETWORK_WIFI_AND_CELLULAR && !IsCellularAuthValid(taskConfig)) {
                MMS_LOGI("Cellular download no auth for current user, pausing: %{public}s",
                    taskConfig.modelName.c_str());
                pausedTasks.push_back(NetworkPause{taskConfig,
                    static_cast<int32_t>(MMSError::MANAGE_E_USER_SWITCH_PAUSED), 0});
            }
        }
        for (const auto &task : pausedTasks) {
            PauseTaskForNetwork(task.config);
        }
        // Re-evaluate pending queue under new active user and try next download.
        FlushDownloadAndPendingQueue();
    }
    ReportNetworkPauses(pausedTasks);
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

    std::vector<ModelConfig> readyTasks;
    bool isNetworkOk = CommonUtils::CheckNetworkState(NetworkType::NETWORK_WIFI_AND_CELLULAR) ==
        static_cast<int32_t>(MMSError::E_OK);

    // Move ready tasks in their original FIFO order.
    for (auto it = pendingDownloadQueue_.begin(); it != pendingDownloadQueue_.end();) {
        if (IsPendingTaskReady(it->second, isNetworkOk)) {
            readyTasks.push_back(it->second);
            it = pendingDownloadQueue_.erase(it);
        } else {
            ++it;
        }
    }

    for (const auto &config : readyTasks) {
        EnqueueTask(downloadQueue_, config);
    }
}

bool ModelDownloadManager::IsPendingTaskReady(const ModelConfig &config, bool isNetworkOk)
{
    // Any task waits until the current network matches its configured download network type.
    if (!isNetworkOk ||
        CommonUtils::CheckNetworkState(config.network) != static_cast<int32_t>(MMSError::E_OK)) {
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
    NotifyDownloadCallback(ret, modelInfo);
    FinishDownloadReport(modelInfo.GetName());
}

// Frees the download slot of a finished report and schedules the next task.
void ModelDownloadManager::FinishDownloadReport(const std::string &modelName)
{
    ReleaseActiveDownload(modelName);
    auto task = [](const std::string &) {
        ModelDownloadManager::GetInstance().ExecuteNextDownload();
    };
    MMSTimer::GetInstance().StartTimer(MakeExecuteNextTimerName(modelName), SHORT_TIME, task);
}

void ModelDownloadManager::RestoreStatusAfterCancel(const ModelDownloadInfo &modelInfo)
{
    const std::string &modelName = modelInfo.GetName();
    // Restore Model State: READY while a version is still installed, otherwise back to
    // not downloaded so a new download can start.
    ModelConfig installConfig;
    bool installed = ModelConfigManager::GetInstance().GetInstallModelConfig(modelName, installConfig) ==
        static_cast<int32_t>(MMSError::E_OK);
    ModelStatus restoreTo = installed ? ModelStatus::READY : ModelStatus::UNDOWNLOADED;
    ModelStatus current = ModelStatusManager::GetInstance().GetModelStatus(modelName);
    int32_t ret = ModelStatusManager::GetInstance().SetModelStatus(modelName, restoreTo);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Cancel success update model status failed");
    }
    // Nothing changed (or the restore was rejected): the business is not told.
    if (ret != static_cast<int32_t>(MMSError::E_OK) || current == restoreTo) {
        return;
    }
    // The report of the task carries what the business is told, as for any other
    // download status; only the status is the one restored here.
    ModelDownloadInfo restored = modelInfo;
    restored.SetStatus(restoreTo);
    NotifyStatusRestored(static_cast<int32_t>(MMSError::E_OK), restored);
}

void ModelDownloadManager::ProcessDownloadCancel(const ModelDownloadInfo &modelInfo)
{
    RestoreStatusAfterCancel(modelInfo);
    ReleaseActiveDownload(modelInfo.GetName());  // Download over
    auto task = [](const std::string &) {
        ModelDownloadManager::GetInstance().ExecuteNextDownload();
    };
    MMSTimer::GetInstance().StartTimer(MakeExecuteNextTimerName(modelInfo.GetName()), SHORT_TIME, task);
}

void ModelDownloadManager::ProcessDownloadSuccess(ModelDownloadInfo &modelInfo, const ModelConfig &downloadConfig)
{
    MMS_LOGI("ModelDownloadManager::ProcessDownloadSuccess");
    // Network transfer finished; copy/install no longer depends on the network.
    {
        std::lock_guard<std::recursive_mutex> lock(mapMutex_);
        auto it = activeDownloads_.find(modelInfo.GetName());
        if (it != activeDownloads_.end()) {
            it->second.networkTransferActive = false;
        }
    }
    if (downloadConfig.updateType == UpdateType::CLOUD_ROM) {
        modelInfo.SetStatus(ModelStatus::INSTALLING);
    }

    NotifyDownloadCallback(static_cast<int32_t>(MMSError::E_OK), modelInfo);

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
    NotifyDownloadCallback(static_cast<int32_t>(MMSError::E_OK), modelInfo);

    auto task = [this, downloadConfig](const std::string &name) {
        this->InstallModel(downloadConfig);
    };
    MMSTimer::GetInstance().StartTimer(MakeExecuteNextTimerName(downloadConfig.modelName), SHORT_TIME, task);
}

int32_t ModelDownloadManager::FindDownloadConfig(const std::string &modelName, ModelConfig &config)
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    auto taskIt = activeDownloads_.find(modelName);
    if (taskIt != activeDownloads_.end()) {
        config = taskIt->second.config;
        return static_cast<int32_t>(MMSError::E_OK);
    }
    auto it = std::find_if(downloadQueue_.begin(), downloadQueue_.end(),
        [&modelName](const std::pair<std::string, ModelConfig> &item) { return item.first == modelName; });
    if (it != downloadQueue_.end()) {
        config = it->second;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    auto pendingIt = std::find_if(pendingDownloadQueue_.begin(), pendingDownloadQueue_.end(),
        [&modelName](const std::pair<std::string, ModelConfig> &item) { return item.first == modelName; });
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
        activeIt->second.config = config;
        return;
    }
    auto it = std::find_if(downloadQueue_.begin(), downloadQueue_.end(),
        [&config](const std::pair<std::string, ModelConfig> &item) { return item.first == config.modelName; });
    if (it != downloadQueue_.end()) {
        it->second = config;
        return;
    }
    auto pendingIt = std::find_if(pendingDownloadQueue_.begin(), pendingDownloadQueue_.end(),
        [&config](const std::pair<std::string, ModelConfig> &item) { return item.first == config.modelName; });
    if (pendingIt != pendingDownloadQueue_.end()) {
        pendingIt->second = config;
    }
}

void ModelDownloadManager::ProcessDownloadProgress(int32_t ret, ModelDownloadInfo &modelInfo)
{
    // Only active tasks reach the adapter progress callback; the cellular auth
    // gate is enforced by DownloadCallback before dispatching here.
    NotifyDownloadCallback(ret, modelInfo);
}

void ModelDownloadManager::ProcessPackageTransing(int32_t ret, ModelDownloadInfo &modelInfo)
{
    modelInfo.SetStatus(ModelStatus::COPYING);
    NotifyDownloadCallback(ret, modelInfo);
}

void ModelDownloadManager::ProcessInstalling(int32_t ret, ModelDownloadInfo &modelInfo)
{
    modelInfo.SetStatus(ModelStatus::INSTALLING);
    NotifyDownloadCallback(ret, modelInfo);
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
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        // The model owns no task any more (e.g. the queues were lost with a service
        // restart): a report for it is dropped. The cancel result is the exception, it
        // still settles the model whatever the service knows about the task.
        if (info.status != ModelUpgradeStatus::DOWNLOAD_CANCEL) {
            MMS_LOGW("OTA downloading model not find in queue, ignore status %{public}d",
                static_cast<int32_t>(info.status));
            return;
        }
        MMS_LOGI("Cancel report for model not in queue, keep handling: %{public}s", info.pluginName.c_str());
    }

    ModelDownloadInfo modelInfo(info.pluginName, downloadConfig.downloadPath, info.currentPluginVersion,
        ModelStatus::DOWNLOADING, downloadConfig.modelEnable, info.progress);
    // For cellular downloads, check auth on every progress callback. If the
    // current active user is no longer authorized (e.g. user switched or
    // cellular data toggled), pause immediately to prevent the backend from
    // auto-resuming under an unauthorized user.
    if (info.status == ModelUpgradeStatus::DOWNLOADING &&
        downloadConfig.network == NetworkType::NETWORK_WIFI_AND_CELLULAR &&
        !IsCellularAuthValid(downloadConfig)) {
        PauseCellularDownloadIfUnauthorized(downloadConfig, info.progress);
        return;
    }
    if (!DispatchUpgradeStatus(info.status, modelInfo, downloadConfig, ret, info.pauseErr)) {
        return;
    }
    ProcessDownloadOver(ret, modelInfo);
}

bool ModelDownloadManager::DispatchUpgradeStatus(ModelUpgradeStatus status, ModelDownloadInfo &modelInfo,
    ModelConfig &downloadConfig, int32_t &ret, int32_t pauseErr)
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
            if (!ProcessPauseReport(modelInfo, downloadConfig, ret, pauseErr)) {
                return false;
            }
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

// A pause the adapter reports: the task is kept for a resume once the network
// matches again, and the pause is reported with the reason the service found or,
// when it found none, the network reason the adapter paused for.
bool ModelDownloadManager::ProcessPauseReport(ModelDownloadInfo &modelInfo, const ModelConfig &downloadConfig,
    int32_t &ret, int32_t pauseErr)
{
    ProcessDownloadPause(modelInfo);
    bool pausedByService = false;
    ret = HandleNetworkPausedTask(downloadConfig, pausedByService);
    if (pausedByService) {
        // The report confirms the pause the service asked for, which it reported
        // already: only the download slot is released.
        FinishDownloadReport(modelInfo.GetName());
        return false;
    }
    // The network may be back already when the report is handled (a short drop),
    // leaving the service without a cause: then report the reason the engine
    // paused for, as long as it is a network condition.
    if (ret != static_cast<int32_t>(MMSError::E_OK) || !IsNetworkError(pauseErr)) {
        return true;
    }
    MMS_LOGI("Pause report carries network reason %{public}d, model: %{public}s", pauseErr,
        downloadConfig.modelName.c_str());
    ret = pauseErr;
    return true;
}

void ModelDownloadManager::ProcessNoUpdateStatus(const std::string &modelName)
{
    // Cloud descriptor reported no newer version; nothing was transferred.
    // Release the download slot without failing.
    MMS_LOGI("Model %{public}s already up to date", modelName.c_str());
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

    // HTTPS models: update info is derived by the loaded download adapter.
    if (modelConfig.updateType == UpdateType::HTTPS) {
        // No loaded download backend: HTTPS models are not supported in
        // this deployment (the SA runs degraded, OTA features unavailable).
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
    // No loaded download backend: PLUGIN/CLOUD_ROM updates are not supported
    // in this deployment (the SA runs degraded, OTA features unavailable).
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

void ModelDownloadManager::RegisterStatusRestoredCallback(const DownloadCallbackFunc &callback)
{
    std::lock_guard<std::mutex> lock(cbMutex_);
    statusRestoredCallback_ = callback;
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
    {
        std::lock_guard<std::recursive_mutex> lock(mapMutex_);
        userPausedModels_.erase(modelConfig.modelName);
    }
    AddTaskToQueue(modelConfig);
    // ExecuteNextDownload itself caps the number of concurrent tasks by
    // MMS_MAX_CONCURRENT_DOWNLOADS; extra tasks stay in the FIFO queue.
    return ExecuteNextDownload();
}

int32_t ModelDownloadManager::NotifyDownloadCallback(int32_t ret, ModelDownloadInfo &modelInfo)
{
    return InvokeCallback(DownloadCallbackKind::DOWNLOAD, ret, modelInfo);
}

int32_t ModelDownloadManager::NotifyStatusRestored(int32_t ret, ModelDownloadInfo &modelInfo)
{
    return InvokeCallback(DownloadCallbackKind::STATUS_RESTORED, ret, modelInfo);
}

// The callback is taken over the lock and run without it: it enters the model file
// manager, whose lock is held by callers that take cbMutex_ themselves on their way
// here, so holding cbMutex_ across the call could deadlock the two.
int32_t ModelDownloadManager::InvokeCallback(DownloadCallbackKind kind, int32_t ret, ModelDownloadInfo &modelInfo)
{
    DownloadCallbackFunc callback;
    {
        std::lock_guard<std::mutex> lock(cbMutex_);
        callback = (kind == DownloadCallbackKind::DOWNLOAD) ? downloadCallback_ : statusRestoredCallback_;
    }
    if (!callback) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    return callback(ret, modelInfo);
}

void ModelDownloadManager::InstallModel(const ModelConfig &config)
{
    // callbackNotified: 回调链内已通知过失败（如配置落盘失败）则跳过下方补报，避免双重通知
    bool callbackNotified = false;
    int32_t ret = VerifyAndExtractModel(config, &callbackNotified);
    if (ret != static_cast<int32_t>(MMSError::E_OK) && !callbackNotified) {
        MMS_LOGE("Install model:%{public}s failed", config.modelName.c_str());
        // Always report INSTALL_FAILED first so subscribers see the install failure.
        // A failed plugin signature verification deletes the untrusted zip, so after
        // the callback succeeds switch the server-side status to DOWNLOAD_FAILED:
        // the next attempt then re-downloads the package instead of retrying a
        // missing zip forever (INSTALL_FAILED only retries InstallModel).
        bool signVerifyFailed = (ret == static_cast<int32_t>(MMSError::MANAGE_E_PLUGIN_VERIFY_SIGN_FAILED));
        ModelDownloadInfo modelInfo(config.modelName, config.downloadPath, config.modelVersionCode,
                                    ModelStatus::INSTALL_FAILED, config.modelEnable, DOWNLOAD_SUCCESS_PROCESS);
        // Keep the disk-full cause observable; all other install failures stay folded.
        int32_t callbackErr = ret == static_cast<int32_t>(MMSError::E_NO_DISK_SPACE) ?
            ret : static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INSTALL_FAILED);
        NotifyDownloadCallback(callbackErr, modelInfo);
        if (signVerifyFailed) {
            ModelStatusManager::GetInstance().SetModelStatus(config.modelName, ModelStatus::DOWNLOAD_FAILED);
        }
    }
    ReleaseActiveDownload(config.modelName);  // Install over
    ExecuteNextDownload();
}

int32_t ModelDownloadManager::VerifyAndExtractModel(const ModelConfig &modelConfig, bool *callbackNotified)
{
    // downloadCallback_ is written under cbMutex_ by SetDownloadCallback; read it
    // under the same lock to avoid a data race.
    {
        std::lock_guard<std::mutex> lock(cbMutex_);
        MMS_CHECK_RETURN_LOGE(downloadCallback_ != nullptr, static_cast<int32_t>(MMSError::E_NULL_POINTER),
            "downloadCallback_ is null");
    }
    std::string zipFile = GetZipFile(modelConfig);
    ModelStatus status = ModelStatus::INSTALLING;
    ModelDownloadInfo modelInfo(modelConfig.modelName, modelConfig.downloadPath, modelConfig.modelVersionCode, status,
                        modelConfig.modelEnable, 0);
    if (!FileUtils::CreateDirectory(modelConfig.downloadPath, MODEL_FILE_DIR_PERMISSION)) {
        MMS_LOGE("Create directory failed.");
        return static_cast<int32_t>(MMSError::E_DIRECTORY_CREATE_FAILED);
    }
    // 3. check hash. When no expected checksum is available (e.g. a direct
    //    HTTPS download that verifies itself), skip verification rather than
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
    // 4. Verify the plugin package signature (cloud rom packages are not signed
    //    by the plugin cert). Verification itself is delegated to the download
    //    adapter so the concrete implementation stays out of this component.
    if (modelConfig.updateType == UpdateType::PLUGIN) {
        ret = VerifyPackageSign(zipFile);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGE("Plugin package signature verification failed for model: %{public}s",
                modelConfig.modelName.c_str());
            if (!FileUtils::DeleteFile(zipFile)) {
                MMS_LOGW("Delete untrusted plugin package failed");
            }
            return ret;
        }
    }
    // 5. ExtractZip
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
    return VerifyXmlAndInstallModel(modelConfig, modelInfo, zipFile, callbackNotified);
}

int32_t ModelDownloadManager::VerifyPackageSign(const std::string &packagePath)
{
    if (downloadAdapter_ == nullptr) {
        MMS_LOGE("downloadAdapter_ is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    int32_t ret = downloadAdapter_->VerifyPluginPackage(packagePath);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("verify plugin package sign failed, path: %{public}s", packagePath.c_str());
        return static_cast<int32_t>(MMSError::MANAGE_E_PLUGIN_VERIFY_SIGN_FAILED);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelDownloadManager::VerifyXmlAndInstallModel(const ModelConfig &newConfig, ModelDownloadInfo &modelInfo,
    const std::string &zipPath, bool *callbackNotified)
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
    ret = NotifyDownloadCallback(static_cast<int32_t>(MMSError::E_OK), modelInfo);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        // 回调链内部已完成失败通知（如配置落盘失败），标记后由 InstallModel 跳过补报
        if (callbackNotified != nullptr) {
            *callbackNotified = true;
        }
        MMS_LOGE("Model ready status callback failed, ret=%{public}d", ret);
        return ret;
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
    {
        std::lock_guard<std::recursive_mutex> lock(mapMutex_);
        networkPausedModels_.erase(modelConfig.modelName);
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
    // DeleteZipFile only relevant for PLUGIN (CLOUD_ROM/built-in path have no
    // extend-staged zip next to the install directory).
    if (modelConfig.updateType == UpdateType::PLUGIN) {
        if (!DeleteZipFile(modelConfig)) {
            MMS_LOGW("delete zip failed");
        }
    }
    // The engine reports the cancel of a transfer itself, which settles the model in
    // ProcessDownloadCancel. A paused or failed task is cancelled without any report:
    // settle it here, otherwise the model would stay where it was for good.
    ModelStatus status = ModelStatusManager::GetInstance().GetModelStatus(modelConfig.modelName);
    if (status != ModelStatus::DOWNLOAD_PAUSED && status != ModelStatus::DOWNLOAD_FAILED) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    ModelDownloadInfo cancelled(modelConfig.modelName, modelConfig.downloadPath, modelConfig.modelVersionCode,
        status, modelConfig.modelEnable, 0);
    RestoreStatusAfterCancel(cancelled);
    // A pause report that has not arrived yet still owns the download slot: free it
    // so the queue behind the cancelled task is scheduled.
    bool slotReleased = false;
    {
        std::lock_guard<std::recursive_mutex> lock(mapMutex_);
        slotReleased = activeDownloads_.erase(modelConfig.modelName) > 0;
    }
    if (slotReleased) {
        auto task = [](const std::string &) {
            ModelDownloadManager::GetInstance().ExecuteNextDownload();
        };
        MMSTimer::GetInstance().StartTimer(MakeExecuteNextTimerName(modelConfig.modelName), SHORT_TIME, task);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelDownloadManager::Pause(const ModelConfig &modelConfig)
{
    {
        std::lock_guard<std::recursive_mutex> lock(mapMutex_);
        userPausedModels_.insert(modelConfig.modelName);
    }
    return PauseInternal(modelConfig);
}

int32_t ModelDownloadManager::PauseInternal(const ModelConfig &modelConfig)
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
        // Both states restart the network transfer, so an unavailable network is
        // reported to the caller instead of parking the task in the pending queue.
        case ModelStatus::DOWNLOAD_PAUSED:
        case ModelStatus::DOWNLOAD_FAILED: {
            int32_t networkErr = CommonUtils::CheckNetworkState(modelConfig.network);
            MMS_CHECK_RETURN_LOGE(networkErr == static_cast<int32_t>(MMSError::E_OK), networkErr,
                "Network not available for resume, model: %{public}s", modelConfig.modelName.c_str());
            return Download(modelConfig);
        }
        // The package is already on disk: a copy/install retry needs no transfer.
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
    RemoveQueuedTask(downloadQueue_, modelName);
    RemoveQueuedTask(pendingDownloadQueue_, modelName);
}

// Caller must hold mapMutex_. Keeps the queue FIFO: a task already queued keeps
// its original position and only its config is refreshed.
void ModelDownloadManager::EnqueueTask(std::deque<std::pair<std::string, ModelConfig>> &queue,
    const ModelConfig &config)
{
    auto it = std::find_if(queue.begin(), queue.end(),
        [&config](const std::pair<std::string, ModelConfig> &item) { return item.first == config.modelName; });
    if (it != queue.end()) {
        it->second = config;
        return;
    }
    queue.emplace_back(config.modelName, config);
}

// Caller must hold mapMutex_.
bool ModelDownloadManager::RemoveQueuedTask(std::deque<std::pair<std::string, ModelConfig>> &queue,
    const std::string &modelName)
{
    auto it = std::find_if(queue.begin(), queue.end(),
        [&modelName](const std::pair<std::string, ModelConfig> &item) { return item.first == modelName; });
    if (it == queue.end()) {
        return false;
    }
    queue.erase(it);
    return true;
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
    EnqueueTask(downloadQueue_, modelConfig);
    MMS_LOGI("Added download task: %{public}s", modelConfig.modelName.c_str());
}

bool ModelDownloadManager::CheckDownloadParam(const ModelConfig &config)
{
    if (CommonUtils::CheckNetworkState(config.network) != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Network not match download condition, model: %{public}s", config.modelName.c_str());
        return false;
    }
    return true;
}

int32_t ModelDownloadManager::ExecuteDownloadModel(const ModelConfig &config, bool *failedAtAdapter)
{
    ModelStatus modelStatus = ModelStatusManager::GetInstance().GetModelStatus(config.modelName);
    if (modelStatus == ModelStatus::COPYING || modelStatus == ModelStatus::INSTALLING) {
        // A copy/install for this model started earlier is still in flight and
        // carries the old config; this newer request is intentionally dropped.
        // Returning E_OK keeps the task registered in activeDownloads_: the
        // in-flight copy/install releases that slot on completion and re-runs
        // the scheduler.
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
        // 续装补报 INSTALLING：INSTALL_FAILED 重装路径不经下载引擎，InstallModel 成功回调直接携带 READY，
        // 若不补报则状态停在 INSTALL_FAILED，触发在线编译时 INSTALL_FAILED -> COMPILING 不是合法迁移。
        // 补报后走 INSTALL_FAILED -> INSTALLING -> COMPILING -> READY（READY 回调直接触发编译，不落 READY 中间态），
        // 与首装链路一致，编译入口保持唯一（INSTALLING）
        ModelDownloadInfo modelInfo(config.modelName, config.downloadPath, config.modelVersionCode,
                                    ModelStatus::INSTALLING, config.modelEnable, DOWNLOAD_SUCCESS_PROCESS);
        NotifyDownloadCallback(static_cast<int32_t>(MMSError::E_OK), modelInfo);
        auto task = [this, config](const std::string &name) {
            this->InstallModel(config);
        };
        return MMSTimer::GetInstance().StartTimer(config.modelName, SHORT_TIME, task);
    }

    // Network gating shared by all paths: HTTPS downloads always require a
    // real Wi-Fi connection; CLOUD_ROM/PLUGIN only require it when the model
    // is restricted to Wi-Fi by its network config.
    if (config.updateType == UpdateType::HTTPS ||
        config.network != NetworkType::NETWORK_WIFI_AND_CELLULAR) {
        if (!IsNetworkReady(config)) {
            MMS_LOGE("Network not available for model: %{public}s", config.modelName.c_str());
            return static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE);
        }
    }

    {
        // Mark only this task's network transfer as active (copying/installing
        // phases above do not depend on the network).
        std::lock_guard<std::recursive_mutex> lock(mapMutex_);
        auto it = activeDownloads_.find(config.modelName);
        if (it != activeDownloads_.end()) {
            it->second.networkTransferActive = true;
        }
    }
    auto callback = [](const ModelUpdateCallbackInfo &info) {
        ModelDownloadManager::GetInstance().DownloadCallback(info);
    };
    if (downloadAdapter_ == nullptr) {
        MMS_LOGE("downloadAdapter_ is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    // Mark that the failure (if any) came from the engine start itself, so the
    // caller reports a terminal download failure instead of queueing a retry.
    if (failedAtAdapter != nullptr) {
        *failedAtAdapter = true;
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
    return NotifyDownloadCallback(static_cast<int32_t>(MMSError::E_OK), modelInfo);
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

// Launches one queued task: marks it active, enters DOWNLOADING and invokes
// the adapter. An engine-start rejection terminates the task as a download
// failure; any other synchronous failure rolls the task back to the pending
// queue.
bool ModelDownloadManager::HasInFlightTask(const std::string &modelName) const
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    if (activeDownloads_.find(modelName) != activeDownloads_.end()) {
        return true;
    }
    auto queued = [&modelName](const std::deque<std::pair<std::string, ModelConfig>> &queue) {
        return std::any_of(queue.begin(), queue.end(),
            [&modelName](const std::pair<std::string, ModelConfig> &item) { return item.first == modelName; });
    };
    return queued(downloadQueue_) || queued(pendingDownloadQueue_);
}

void ModelDownloadManager::ApplyNetworkPolicy(const std::string &modelName, NetworkType network)
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    auto refreshQueued = [&modelName, network](std::deque<std::pair<std::string, ModelConfig>> &queue) {
        auto it = std::find_if(queue.begin(), queue.end(),
            [&modelName](const std::pair<std::string, ModelConfig> &item) { return item.first == modelName; });
        if (it == queue.end()) {
            return false;
        }
        it->second.network = network;
        return true;
    };

    auto activeIt = activeDownloads_.find(modelName);
    if (activeIt == activeDownloads_.end()) {
        // Not started yet: the scheduler re-checks the network when it picks the
        // task up, so refreshing the policy in place is enough.
        if (!refreshQueued(downloadQueue_)) {
            refreshQueued(pendingDownloadQueue_);
        }
        return;
    }

    DownloadingTask &task = activeIt->second;
    if (task.config.network == network) {
        return;
    }
    MMS_LOGI("Download network policy changed for %{public}s: %{public}d -> %{public}d", modelName.c_str(),
        static_cast<int32_t>(task.config.network), static_cast<int32_t>(network));
    task.config.network = network;
    // Copying/installing no longer depend on the network, and a transfer that
    // already runs on a network the new policy allows keeps running.
    if (!task.networkTransferActive ||
        CommonUtils::CheckNetworkState(network) == static_cast<int32_t>(MMSError::E_OK)) {
        return;
    }
    // The running transfer uses a network the new policy forbids (cellular right
    // after the business authorized WLAN only): pause it and keep it queued so it
    // resumes as soon as the network matches, exactly like a network-initiated
    // pause. The config is copied first because releasing the slot invalidates
    // the reference.
    ModelConfig pausedConfig = task.config;
    int32_t ret = PauseForNetwork(pausedConfig);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Pause on network policy change failed, release slot: %{public}s", modelName.c_str());
        // Pause rejected by the backend: no DOWNLOAD_PAUSE callback will be
        // delivered, so the slot must be released here.
        ReleaseActiveDownload(modelName);
    }
    EnqueueTask(pendingDownloadQueue_, pausedConfig);
    FlushDownloadAndPendingQueue();
    ExecuteNextDownload();
}

int32_t ModelDownloadManager::LaunchDownloadTask(const ModelConfig &config)
{
    MMS_LOGI("Starting download for model: %{public}s", config.modelName.c_str());
    {
        std::lock_guard<std::recursive_mutex> lock(mapMutex_);
        // Register the task before entering DOWNLOADING so the invariant
        // "status == DOWNLOADING implies an in-flight task" holds from the
        // outside at any instant; the click path relies on it to tell an
        // active download from a stale status.
        activeDownloads_[config.modelName] = DownloadingTask{config, false};
        networkPausedModels_.erase(config.modelName);
    }
    // Enter DOWNLOADING before the transfer starts so an early async failure
    // (e.g. open part file / connect error) can legally reach DOWNLOAD_FAILED.
    ModelStatusManager::GetInstance().SetModelStatus(config.modelName, ModelStatus::DOWNLOADING);
    bool failedAtAdapter = false;
    int32_t ret = ExecuteDownloadModel(config, &failedAtAdapter);
    if (ret == static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    return HandleLaunchFailure(config, ret, failedAtAdapter);
}

// Handles a synchronous launch failure. An engine-start rejection terminates
// the task as a download failure: the failure callback clears the in-memory
// target version and invalidates the kits search cache, so the next click
// re-searches and the engine re-registers the version context. Any other
// synchronous failure (local validation, network gate, null adapter) rolls the
// task back into the pending queue.
int32_t ModelDownloadManager::HandleLaunchFailure(const ModelConfig &config, int32_t ret, bool failedAtAdapter)
{
    if (failedAtAdapter) {
        MMS_LOGE("Download start rejected by engine, report download failure, model: %{public}s, ret=%{public}d",
            config.modelName.c_str(), ret);
        ModelDownloadInfo modelInfo(config.modelName, config.downloadPath, config.modelVersionCode,
                                    ModelStatus::DOWNLOAD_FAILED, config.modelEnable, DOWNLOAD_SUCCESS_PROCESS);
        ProcessDownloadOver(ret, modelInfo);
        return static_cast<int32_t>(MMSError::E_OK);
    }
    MMS_LOGW("Execute download model failed, move task back to pending queue");
    // The task was removed from the download queue by the scheduler. If the
    // download fails synchronously, put it back into the pending queue instead
    // of dropping it, so that a later network/user event can retry it via
    // FlushDownloadAndPendingQueue + ExecuteNextDownload.
    {
        std::lock_guard<std::recursive_mutex> lock(mapMutex_);
        activeDownloads_.erase(config.modelName);
        EnqueueTask(pendingDownloadQueue_, config);
    }
    ModelStatusManager::GetInstance().SetModelStatus(config.modelName, ModelStatus::UNDOWNLOADED);
    return ret;
}

// Frees the active slot owned by modelName. Every terminal path of a task
// (success/fail/pause/cancel/no-update/install-over) must call this so the
// slot can host the next queued task.
void ModelDownloadManager::ReleaseActiveDownload(const std::string &modelName)
{
    std::lock_guard<std::recursive_mutex> lock(mapMutex_);
    if (activeDownloads_.erase(modelName) == 0) {
        MMS_LOGW("No active download slot for model: %{public}s", modelName.c_str());
    }
}

// Under mapMutex_: scans the download queue in FIFO order, moves tasks that no
// longer satisfy the download condition (or lost cellular auth) to the pending
// queue, and pops the first runnable task into config. Returns false when the
// concurrency limit is reached or no runnable task is left.
bool ModelDownloadManager::TakeNextRunnableTask(ModelConfig &config)
{
    while (true) {
        std::lock_guard<std::recursive_mutex> lock(mapMutex_);
        if (activeDownloads_.size() >= static_cast<size_t>(MMS_MAX_CONCURRENT_DOWNLOADS)) {
            return false;
        }
        if (downloadQueue_.empty()) {
            MMS_LOGI("No more tasks to download.");
            return false;
        }
        config = downloadQueue_.begin()->second;
        if (!CheckDownloadParam(config)) {
            MMS_LOGI("Tasks not match download condition, modelName:%{public}s", config.modelName.c_str());
            downloadQueue_.pop_front();
            EnqueueTask(pendingDownloadQueue_, config);
            continue;
        }
        // For cellular downloads, skip if auth is no longer valid for current user.
        if (config.network == NetworkType::NETWORK_WIFI_AND_CELLULAR && !IsCellularAuthValid(config)) {
            MMS_LOGI("Cellular task no auth for current user, move to pending: %{public}s",
                config.modelName.c_str());
            downloadQueue_.pop_front();
            EnqueueTask(pendingDownloadQueue_, config);
            continue;
        }
        downloadQueue_.pop_front();
        return true;
    }
}

int32_t ModelDownloadManager::ExecuteNextDownload()
{
    int32_t ret = static_cast<int32_t>(MMSError::E_OK);
    {
        std::lock_guard<std::recursive_mutex> lock(mapMutex_);
        // Re-entered (e.g. from a download callback) while a scheduling pass is
        // still running: ask the running pass to re-check the queues before it
        // exits instead of mutating them concurrently.
        if (isScheduling_) {
            rescheduleRequested_ = true;
            return static_cast<int32_t>(MMSError::E_OK);
        }
        isScheduling_ = true;
    }
    // Clear the latch on every exit path, including exceptions.
    SchedulingGuard guard(mapMutex_, isScheduling_);
    bool rerun = true;
    while (rerun) {
        // Keep starting queued tasks (in FIFO order) until the concurrency
        // limit MMS_MAX_CONCURRENT_DOWNLOADS is reached or the queue is empty.
        while (true) {
            ModelConfig config;
            if (!TakeNextRunnableTask(config)) {
                break;
            }
            // Run the download call outside mapMutex_: it may block on
            // synchronous IPC for a long time, and download callbacks re-enter
            // this class from other threads while it is in progress.
            ret = LaunchDownloadTask(config);
        }
        {
            // If something was enqueued while this pass was running (inside or
            // outside the lock), run another pass instead of leaving the queue
            // unscheduled until the next external event.
            std::lock_guard<std::recursive_mutex> lock(mapMutex_);
            rerun = rescheduleRequested_;
            rescheduleRequested_ = false;
        }
    }
    return ret;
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
    // Enter the copy phase with the persisted status advanced to COPYING when
    // the current state allows it (DOWNLOADING / COPY_FAILED). This makes a
    // copy failure land on the valid COPYING -> COPY_FAILED edge and lets a
    // COPY_FAILED retry legally proceed; without the advance, the retry's
    // completion callbacks (COPY_FAILED -> INSTALLING) would be rejected and
    // the model would stay stuck in COPY_FAILED. Entering from INSTALLING
    // (non-compile post-download flow) keeps INSTALLING: INSTALLING ->
    // COPYING is not a legal edge and its copy-failure path is handled by the
    // DownLoadCallback DOWNLOAD_FAILED fallback. (DTS2026121217482)
    ModelStatus modelStatus = ModelStatusManager::GetInstance().GetModelStatus(config.modelName);
    bool advanceToCopying = (modelStatus == ModelStatus::DOWNLOADING || modelStatus == ModelStatus::COPY_FAILED);
    if (advanceToCopying) {
        int32_t statusRet = ModelStatusManager::GetInstance().SetModelStatus(config.modelName,
            ModelStatus::COPYING);
        if (statusRet != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Advance model: %{public}s to COPYING failed, ret=%{public}d",
                config.modelName.c_str(), statusRet);
        }
    }

    int32_t ret = CopySingleModelFromOta(config);
    if (ret == static_cast<int32_t>(MMSError::E_OK)) {
        return;
    }
    ModelDownloadInfo modelInfo(config.modelName, config.downloadPath, config.modelVersionCode,
                                ModelStatus::COPY_FAILED, config.modelEnable, DOWNLOAD_SUCCESS_PROCESS);
    ProcessDownloadOver(ret, modelInfo);
}

int32_t ModelDownloadManager::OpenOtaZipFile(const std::string &zipFile, FILE *&outFile, int32_t &outFd)
{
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
    outFd = fileno(file);
    if (outFd < 0) {
        MMS_LOGE("Failed to get fd from file, errno: %{public}d, errMsg: %{public}s", errno, strerror(errno));
        fclose(file);
        FileUtils::DeleteFile(zipFile);
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
    }
    outFile = file;
    return static_cast<int32_t>(MMSError::E_OK);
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
    FILE *file = nullptr;
    std::string zipFile = GetZipFile(config);
    int32_t openRet = OpenOtaZipFile(zipFile, file, fd);
    if (openRet != static_cast<int32_t>(MMSError::E_OK)) {
        return openRet;
    }

    // Recovery copy after SA restart: the in-memory default plugin download
    // callback was wiped by the SA kill. Re-register it before Install so the
    // closed-side PrepareRecoveryCopy can rebuild the OTA progress forward
    // chain; without it the recovery copy fails with E_NULL_POINTER.
    int32_t cbRet = EnsureDownloadCallback(config);
    if (cbRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("EnsureDownloadCallback before recovery install failed, ret=%{public}d", cbRet);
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
