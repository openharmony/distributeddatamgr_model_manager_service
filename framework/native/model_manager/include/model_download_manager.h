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

#ifndef MMS_MODEL_DOWNLOAD_MANAGER_H
#define MMS_MODEL_DOWNLOAD_MANAGER_H

#include <deque>
#include <map>
#include <mutex>
#include <set>
#include "mms_event_subscriber.h"
#include "mms_ffrt.h"
#include "mms_zip_extractor.h"
#include "i_model_download_adapter.h"
#include "model_config_manager.h"
#include "model_xml_parser.h"
#include "model_download_info.h"
#include "model_version_utils.h"

namespace OHOS {
namespace ModelManagerService {

using DownloadCallbackFunc = std::function<int32_t(int32_t status, ModelDownloadInfo &info)>;
using AuthCheckFunc = std::function<bool(const std::string &modelName)>;

// One in-flight download slot. networkTransferActive marks the phases that
// still depend on the network (transfer); copy/install no longer do.
struct DownloadingTask {
    ModelConfig config;
    bool networkTransferActive = false;
};

// A transfer paused because the network, or the cellular authorization of the
// active user, no longer allows it, together with what the business is told.
struct NetworkPause {
    ModelConfig config;
    int32_t pauseErr = 0;
    int32_t progress = 0;
};

class ModelDownloadManager {
public:
    static ModelDownloadManager &GetInstance();

    int32_t GetModelUpdateInfo(const ModelConfig &modelConfig, ModelDownloadInfo &info);
    int32_t Download(const ModelConfig &modelConfig);
    int32_t Resume(const ModelConfig &modelConfig);
    int32_t Cancel(const ModelConfig &modelConfig);
    int32_t Pause(const ModelConfig &modelConfig);
    void RegisterDownloadCallback(const DownloadCallbackFunc &callback);
    // Registers the receiver of a status the service restored by itself after a
    // download was cancelled. Such a READY only reports the model as usable again:
    // nothing was installed, so unlike downloadCallback_ it must never run the
    // install completion handling.
    void RegisterStatusRestoredCallback(const DownloadCallbackFunc &callback);
    void RegisterAuthCheckFunc(const AuthCheckFunc &func);
    int32_t RegisterModelAutoUpgrade(const ModelConfig &modelConfig);

    // Unified interfaces (dispatch internally via IModelDownloadAdapter by updateType)
    int32_t GetUpdateInfo(const ModelConfig &modelConfig, ModelDownloadInfo &info);
    int32_t DeleteModel(const ModelConfig &modelConfig);
    int32_t EnsureDownloadCallback(const ModelConfig &modelConfig);
    void SetDownloadExtend(IModelDownloadAdapter *adapter);

    // True while at least one download task (transfer or install) is active.
    bool IsDownloading() const
    {
        std::lock_guard<std::recursive_mutex> lock(mapMutex_);
        return !activeDownloads_.empty();
    }
    // True when the model owns an in-flight download session (an active task or
    // one sitting in the download/pending queue). False together with a
    // DOWNLOADING status means the status is stale (terminal event lost) and
    // the caller should self-heal instead of waiting for an SA restart.
    bool HasInFlightTask(const std::string &modelName) const;
    // Applies a download-network policy that changed while the task is already
    // registered (in flight, queued or pending). Only the network field is
    // touched: the rest of the config carries the runtime-resolved paths and
    // versions of the running task. An in-flight transfer that the new policy no
    // longer allows (for example a cellular transfer right after the business
    // authorized WLAN only) is paused and re-queued, so it resumes once the
    // network matches again.
    void ApplyNetworkPolicy(const std::string &modelName, NetworkType network);
    // Runtime sole criterion for download routing: true when the download
    // adapter SO was loaded and set; false means no adapter backend is set.
    bool HasDownloadExtend() const { return hasDownloadExtend_; }

private:
    ModelDownloadManager();
    ~ModelDownloadManager();

    int32_t VerifyZipHash(const std::string &filePath, const std::string &expectedHash);
    std::string GetTargetZipHash(const ModelConfig &modelConfig);
    // Signature verification is delegated to the download adapter (the concrete
    // verification implementation stays out of this component).
    int32_t VerifyPackageSign(const std::string &packagePath);
    // callbackNotified 出参：回调链内已通知过失败（如配置落盘失败）时置 true，默认 nullptr 兼容直调
    int32_t VerifyAndExtractModel(const ModelConfig &modelConfig, bool *callbackNotified = nullptr);

    std::string GetZipFile(const ModelConfig &modelConfig);
    std::string GetXmlPath(const ModelConfig &modelConfig);
    void RemovePendingDownload(const std::string &modelName);
    bool DeleteZipFile(const ModelConfig &modelConfig);

    void AddTaskToQueue(const ModelConfig &modelConfig);
    int32_t ExecuteNextDownload();
    // Under mapMutex_: scans the download queue in FIFO order, moves tasks that no
    // longer satisfy the download condition (or lost cellular auth) to the pending
    // queue, and pops the first runnable task into config. Returns false when the
    // concurrency limit is reached or no runnable task is left.
    bool TakeNextRunnableTask(ModelConfig &config);
    // Launches one queued task: marks it active, enters DOWNLOADING and
    // invokes the adapter. An engine-start rejection is reported as a download
    // failure; any other synchronous failure is rolled back to the pending
    // queue and the error code is returned.
    int32_t LaunchDownloadTask(const ModelConfig &config);
    // Handles a synchronous launch failure: an engine-start rejection
    // terminates the task as a download failure (the failure callback clears
    // the in-memory version context so the next click re-searches); any other
    // failure rolls the task back into the pending queue.
    int32_t HandleLaunchFailure(const ModelConfig &config, int32_t ret, bool failedAtAdapter);
    // Frees the active slot owned by modelName. Every terminal path of a task
    // (success/fail/pause/cancel/no-update/install-over) must call this so the
    // slot can host the next queued task.
    void ReleaseActiveDownload(const std::string &modelName);
    void DownloadCallback(const ModelUpdateCallbackInfo &info);

    int32_t CopySingleModelFromOta(const ModelConfig &config);
    // Opens the OTA zip file for writing and returns its fd via outFd.
    // Returns E_OK on success; otherwise an error code with the file cleaned up.
    int32_t OpenOtaZipFile(const std::string &zipFile, FILE *&outFile, int32_t &outFd);
    void CommEventCallback(const MmsCommonEvent &event);
    bool CheckDownloadParam(const ModelConfig &config);
    void InstallModel(const ModelConfig &config);
    void CopyModel(const ModelConfig &config);

    bool IsModelCompatible(const std::string &xmlPath, ModelDownloadInfo &info, const std::string &oldVersion);
    bool IsModelVersionCompatible(const std::string &currentVersion, const std::string &compatibleVersion);
    bool IsSystemVersionCompatible(const std::string &curSystemVer, const std::string &otaSystemVer);
    int32_t VerifyXmlAndInstallModel(const ModelConfig &modelConfig, ModelDownloadInfo &modelInfo,
                                     const std::string &zipPath, bool *callbackNotified = nullptr);
    void FlushDownloadAndPendingQueue();
    bool IsPendingTaskReady(const ModelConfig &config, bool isNetworkOk);
    void ProcessDownloadOver(int32_t ret, ModelDownloadInfo &modelInfo);
    // Frees the download slot of a finished report and schedules the next task.
    void FinishDownloadReport(const std::string &modelName);
    void ProcessDownloadCancel(const ModelDownloadInfo &modelInfo);
    // Settles the model of a cancelled download: the status goes back to READY while a
    // version is still installed, otherwise to UNDOWNLOADED, and the business is told
    // once through statusRestoredCallback_ when the status changed. report carries
    // the model and, like any other download report, what the business is told.
    void RestoreStatusAfterCancel(const ModelDownloadInfo &report);
    void ProcessDownloadSuccess(ModelDownloadInfo &modelInfo, const ModelConfig &downloadConfig);
    void ProcessTransSuccess(ModelDownloadInfo &modelInfo, const ModelConfig &downloadConfig);
    void ProcessDownloadProgress(int32_t ret, ModelDownloadInfo &modelInfo);
    void ProcessPackageTransing(int32_t ret, ModelDownloadInfo &modelInfo);
    void ProcessInstalling(int32_t ret, ModelDownloadInfo &modelInfo);
    void ProcessInstallFailed(ModelDownloadInfo &modelInfo, int32_t &ret);
    void ProcessInstallSuccess(ModelDownloadInfo &modelInfo);
    void ProcessDownloadFail(ModelDownloadInfo &modelInfo, int32_t &ret);
    void ProcessDownloadPause(ModelDownloadInfo &modelInfo);
    // Handles the pause the adapter reports; pauseErr is the reason it paused for.
    // False when the business is not to be told, because the service already
    // reported this very pause.
    bool ProcessPauseReport(ModelDownloadInfo &modelInfo, const ModelConfig &downloadConfig, int32_t &ret,
        int32_t pauseErr);
    void ProcessPackageTransFail(ModelDownloadInfo &modelInfo, int32_t &ret);
    void ProcessUnknownStatus(int32_t infoStatus, int32_t &ret);
    // pauseErr is the pause reason reported by the engine; it only takes part in the
    // DOWNLOAD_PAUSE branch.
    bool DispatchUpgradeStatus(ModelUpgradeStatus status, ModelDownloadInfo &modelInfo,
                               ModelConfig &downloadConfig, int32_t &ret, int32_t pauseErr = 0);
    void ProcessNoUpdateStatus(const std::string &modelName);
    int32_t ExecuteDownloadModel(const ModelConfig &config, bool *failedAtAdapter = nullptr);
    // HTTPS install finalization (no XML check). Invoked after the download
    // adapter has fetched the package and the manager extracted it.
    int32_t FinalizeHttpsInstall(const ModelConfig &modelConfig, ModelDownloadInfo &modelInfo,
                                 const std::string &zipPath);
    int32_t EmitHttpsReady(ModelDownloadInfo &modelInfo);
    void ScheduleOldMinorCleanup(const std::string &modelDir, const ModelVersion &installedVersion);
    int32_t GetExtendUpdateInfo(const ModelConfig &modelConfig, ModelDownloadInfo &info);
    void UpdateDownloadConfig(const ModelConfig &config);
    int32_t FindDownloadConfig(const std::string &modelName, ModelConfig &config);
    void ProcessNetworkConnected();
    void ProcessNetworkDisConnected();
    void ProcessUserSwitched();
    bool IsCellularAuthValid(const ModelConfig &config);
    void PauseCellularDownloadIfUnauthorized(const ModelConfig &config, int32_t progress);
    // Business-initiated pause entry (records the user pause so the task is
    // never auto-resumed) and its internal implementation.
    int32_t PauseInternal(const ModelConfig &modelConfig);
    // Network-initiated pause: unlike Pause() it does not set the user-paused
    // latch, so the task auto-resumes once the network matches again.
    int32_t PauseForNetwork(const ModelConfig &modelConfig);
    // Pauses an in-flight transfer because the network no longer allows it and keeps
    // the task for a later auto resume. The business is not told here: the caller
    // reports the pause through ReportNetworkPauses once mapMutex_ is released.
    // Must be called with mapMutex_ held.
    void PauseTaskForNetwork(const ModelConfig &config);
    // Tells the business about network pauses and their reasons. Must be called
    // WITHOUT mapMutex_ held: the notification runs the business callback chain,
    // which takes locks that holders of mapMutex_ must never wait for.
    void ReportNetworkPauses(const std::vector<NetworkPause> &pauses);
    // Keeps a download that the adapter reports paused so it can be resumed once
    // the network matches its config again. Returns the network error that forced
    // the pause, or E_OK when the business paused the task itself or the network
    // currently matches. pausedByService tells that the service had paused the
    // task itself and already told the business, so the report is only confirmed.
    int32_t HandleNetworkPausedTask(const ModelConfig &config, bool &pausedByService);
    // Caller must hold mapMutex_. Keeps the queue FIFO: a task already queued
    // keeps its original position and only its config is refreshed.
    void EnqueueTask(std::deque<std::pair<std::string, ModelConfig>> &queue, const ModelConfig &config);
    // Caller must hold mapMutex_.
    bool RemoveQueuedTask(std::deque<std::pair<std::string, ModelConfig>> &queue, const std::string &modelName);
    enum class DownloadCallbackKind {
        DOWNLOAD = 0,
        STATUS_RESTORED,
    };
    int32_t NotifyDownloadCallback(int32_t ret, ModelDownloadInfo &modelInfo);
    int32_t NotifyStatusRestored(int32_t ret, ModelDownloadInfo &modelInfo);
    // Runs a registered callback with cbMutex_ released.
    int32_t InvokeCallback(DownloadCallbackKind kind, int32_t ret, ModelDownloadInfo &modelInfo);

    MmsZipExtractor zipExtractor_;
    // Currently active download tasks (transfer or install), at most
    // MMS_MAX_CONCURRENT_DOWNLOADS of them; guarded by mapMutex_.
    std::map<std::string, DownloadingTask> activeDownloads_;
    // Tasks that can be downloaded directly, FIFO order.
    std::deque<std::pair<std::string, ModelConfig>> downloadQueue_;
    // Storage of download tasks that do not meet conditions, FIFO order.
    std::deque<std::pair<std::string, ModelConfig>> pendingDownloadQueue_;
    // Models paused by an explicit business Pause() call; these must never be
    // auto-resumed by network/pending-queue flushes.
    std::set<std::string> userPausedModels_;
    // Tasks the service paused itself for the network and reported; the pause
    // report of the adapter for them is only confirmed. Guarded by mapMutex_.
    std::set<std::string> networkPausedModels_;
    mutable std::mutex cbMutex_;
    mutable std::recursive_mutex mapMutex_;
    DownloadCallbackFunc downloadCallback_;
    // Receiver of statuses restored by the service after a cancel; guarded by cbMutex_.
    DownloadCallbackFunc statusRestoredCallback_;
    AuthCheckFunc authCheckFunc_;
    // Re-entrancy latch of the scheduling loop with a reschedule request.
    bool isScheduling_ = false;
    bool rescheduleRequested_ = false;
    // True only while the download adapter SO is active.
    bool hasDownloadExtend_ = false;
    // Active download backend, always supplied by the adapter SO loaded
    // through MmsExtendLoader; null when no adapter is available.
    IModelDownloadAdapter *downloadAdapter_ = nullptr;
};
}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // MMS_MODEL_DOWNLOAD_MANAGER_H
