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

#include <cstdint>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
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

// One waiting download task. seq is the acceptance order number assigned when
// the task was accepted. It is kept while the task moves between the waiting
// containers, so their iteration order is the submission (FIFO) order.
struct QueuedTask {
    uint64_t seq = 0;
    std::string modelName;
    ModelConfig config;
};

// Waiting-task container of ModelDownloadManager. Tasks are keyed by their
// acceptance order number (FIFO iteration, unlike the model-name order of
// std::map<std::string, ModelConfig>) and indexed by model name for lookup and
// removal. It keeps the std::map<std::string, ModelConfig> interface used by
// the scheduler and the unit tests: operator[], find, count, erase, clear,
// size, empty and iterators whose ->first is the model name and ->second the
// task config. Not synchronized: the owner serializes access with its mutex.
class OrderedTaskQueue {
public:
    // nextSeq allocates the acceptance order numbers. The waiting containers
    // of one manager share it so their numbers stay comparable.
    explicit OrderedTaskQueue(uint64_t *nextSeq) : nextSeq_(nextSeq) {}

    using SequenceMap = std::map<uint64_t, QueuedTask>;
    using NameIndex = std::unordered_map<std::string, uint64_t>;

    // Reference view of one task: first is the model name, second the config.
    struct Entry {
        Entry(const std::string &name, ModelConfig &config) : first(name), second(config) {}
        const std::string &first;
        ModelConfig &second;
    };

    class iterator {
    public:
        iterator() = default;
        iterator(SequenceMap::iterator it, const SequenceMap *tasks) : it_(it), tasks_(tasks) { Refresh(); }
        // The entry view holds references and cannot be copied; rebinding it
        // to the task at the copied position keeps iterators assignable.
        iterator &operator=(const iterator &other)
        {
            it_ = other.it_;
            tasks_ = other.tasks_;
            entry_.reset();
            Refresh();
            return *this;
        }

        Entry &operator*() const { return *operator->(); }
        Entry *operator->() const { return &entry_.value(); }
        iterator &operator++()
        {
            ++it_;
            Refresh();
            return *this;
        }
        iterator operator++(int)
        {
            iterator tmp(*this);
            ++(*this);
            return tmp;
        }
        bool operator==(const iterator &other) const { return it_ == other.it_; }
        bool operator!=(const iterator &other) const { return it_ != other.it_; }

    private:
        friend class OrderedTaskQueue;
        // Binds the view to the task at it_ (a no-op at end()).
        void Refresh()
        {
            if (tasks_ != nullptr && it_ != tasks_->end()) {
                entry_.emplace(it_->second.modelName, it_->second.config);
            }
        }

        SequenceMap::iterator it_;
        const SequenceMap *tasks_ = nullptr;
        mutable std::optional<Entry> entry_;
    };

    // Returns the config of modelName, inserting a new task at the end of the
    // queue when the model is not queued yet. A task that is already queued
    // keeps its position (its acceptance order number is not reallocated).
    ModelConfig &operator[](const std::string &modelName)
    {
        auto indexIt = index_.find(modelName);
        if (indexIt == index_.end()) {
            uint64_t seq = (*nextSeq_)++;
            index_.emplace(modelName, seq);
            return tasks_.emplace(seq, QueuedTask{seq, modelName, ModelConfig{}}).first->second.config;
        }
        return tasks_.find(indexIt->second)->second.config;
    }

    iterator find(const std::string &modelName)
    {
        auto indexIt = index_.find(modelName);
        if (indexIt == index_.end()) {
            return end();
        }
        return iterator(tasks_.find(indexIt->second), &tasks_);
    }

    size_t count(const std::string &modelName) const { return index_.count(modelName); }
    bool empty() const { return tasks_.empty(); }
    size_t size() const { return tasks_.size(); }
    void clear()
    {
        tasks_.clear();
        index_.clear();
    }
    iterator begin() { return iterator(tasks_.begin(), &tasks_); }
    iterator end() { return iterator(tasks_.end(), &tasks_); }

    // Removes the task at pos and returns an iterator to the following task.
    iterator erase(iterator pos)
    {
        QueuedTask task;
        return Take(pos, task);
    }

    size_t erase(const std::string &modelName)
    {
        QueuedTask task;
        return Take(modelName, task) ? 1 : 0;
    }

    // Removes the task at pos, copies it into task and returns an iterator to
    // the following task.
    iterator Take(iterator pos, QueuedTask &task)
    {
        if (pos == end()) {
            return end();
        }
        task = pos.it_->second;
        iterator next(std::next(pos.it_), &tasks_);
        index_.erase(task.modelName);
        tasks_.erase(pos.it_);
        return next;
    }

    // Removes the task named modelName and copies it into task.
    bool Take(const std::string &modelName, QueuedTask &task)
    {
        auto it = find(modelName);
        if (it == end()) {
            return false;
        }
        Take(it, task);
        return true;
    }

    // Inserts a task taken from another waiting container of the same manager,
    // keeping its acceptance order number.
    bool Push(const QueuedTask &task)
    {
        if (task.modelName.empty() || index_.count(task.modelName) != 0 || tasks_.count(task.seq) != 0) {
            return false;
        }
        index_.emplace(task.modelName, task.seq);
        tasks_.emplace(task.seq, task);
        return true;
    }

private:
    uint64_t *nextSeq_;
    SequenceMap tasks_;
    NameIndex index_;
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
    // Runtime sole criterion for download routing: true when the download
    // adapter SO was loaded and set; false means no adapter backend is set.
    bool HasDownloadExtend() const { return hasDownloadExtend_; }

private:
    ModelDownloadManager();
    ~ModelDownloadManager();

    int32_t VerifyZipHash(const std::string &filePath, const std::string &expectedHash);
    std::string GetTargetZipHash(const ModelConfig &modelConfig);
    int32_t VerifyAndExtractModel(const ModelConfig &modelConfig);

    std::string GetZipFile(const ModelConfig &modelConfig);
    std::string GetXmlPath(const ModelConfig &modelConfig);
    void RemovePendingDownload(const std::string &modelName);
    bool DeleteZipFile(const ModelConfig &modelConfig);

    void AddTaskToQueue(const ModelConfig &modelConfig);
    int32_t ExecuteNextDownload();
    // Launches one queued task: marks it active, enters DOWNLOADING and
    // invokes the adapter. On a synchronous failure the task is rolled back to
    // the pending queue and the error code is returned.
    int32_t LaunchDownloadTask(const ModelConfig &config);
    // Frees the active slot owned by modelName. Every terminal path of a task
    // (success/fail/pause/cancel/no-update/install-over) must call this so the
    // slot can host the next queued task.
    void ReleaseActiveDownload(const std::string &modelName);
    void DownloadCallback(const ModelUpdateCallbackInfo &info);

    int32_t CopySingleModelFromOta(const ModelConfig &config);
    void CommEventCallback(const MmsCommonEvent &event);
    bool CheckDownloadParam(const ModelConfig &config);
    void InstallModel(const ModelConfig &config);
    void CopyModel(const ModelConfig &config);

    bool IsModelCompatible(const std::string &xmlPath, ModelDownloadInfo &info, const std::string &oldVersion);
    bool IsModelVersionCompatible(const std::string &currentVersion, const std::string &compatibleVersion);
    bool IsSystemVersionCompatible(const std::string &curSystemVer, const std::string &otaSystemVer);
    int32_t VerifyXmlAndInstallModel(const ModelConfig &modelConfig, ModelDownloadInfo &modelInfo,
                                     const std::string &zipPath);
    void FlushDownloadAndPendingQueue();
    bool IsPendingTaskReady(const ModelConfig &config, bool wlanState);
    void ProcessDownloadOver(int32_t ret, ModelDownloadInfo &modelInfo);
    void ProcessDownloadCancel(const ModelDownloadInfo &modelInfo);
    void ProcessDownloadSuccess(ModelDownloadInfo &modelInfo, const ModelConfig &downloadConfig);
    void ProcessTransSuccess(ModelDownloadInfo &modelInfo, const ModelConfig &downloadConfig);
    void ProcessDownloadProgress(int32_t ret, ModelDownloadInfo &modelInfo);
    void ProcessPackageTransing(int32_t ret, ModelDownloadInfo &modelInfo);
    void ProcessInstalling(int32_t ret, ModelDownloadInfo &modelInfo);
    void ProcessInstallFailed(ModelDownloadInfo &modelInfo, int32_t &ret);
    void ProcessInstallSuccess(ModelDownloadInfo &modelInfo);
    void ProcessDownloadFail(ModelDownloadInfo &modelInfo, int32_t &ret);
    void ProcessDownloadPause(ModelDownloadInfo &modelInfo);
    void ProcessPackageTransFail(ModelDownloadInfo &modelInfo, int32_t &ret);
    void ProcessUnknownStatus(int32_t infoStatus, int32_t &ret);
    bool DispatchUpgradeStatus(ModelUpgradeStatus status, ModelDownloadInfo &modelInfo,
                               ModelConfig &downloadConfig, int32_t &ret);
    void ProcessNoUpdateStatus(const std::string &modelName);
    int32_t ExecuteDownloadModel(const ModelConfig &config);
    // HTTPS install finalization (no XML check). Invoked after the download
    // adapter has fetched the package and the manager extracted it.
    int32_t FinalizeHttpsInstall(const ModelConfig &modelConfig, ModelDownloadInfo &modelInfo,
                                 const std::string &zipPath);
    int32_t EmitHttpsReady(ModelDownloadInfo &modelInfo);
    void ScheduleOldMinorCleanup(const std::string &modelDir, const ModelVersion &installedVersion);
    int32_t GetExtendUpdateInfo(const ModelConfig &modelConfig, ModelDownloadInfo &info);
    void UpdateDownloadConfig(const ModelConfig &config);
    int32_t FindDownloadConfig(const std::string &modelName, ModelConfig &config);
    void ProcessWifiConnected();
    void ProcessWifiDisConnected();
    void ProcessUserSwitched();
    bool IsCellularAuthValid(const ModelConfig &config);
    void PauseCellularDownloadIfUnauthorized(const ModelConfig &config, int32_t progress);
#ifdef MMS_USE_CONCURRENT_QUEUE
    // Entry admission of Download (mapMutex_ held by the caller): a model that
    // is already downloading or waiting is not queued a second time, and a new
    // model is rejected with E_NO_MORE_TASKS once the task quota is used up.
    bool IsTaskInFlight(const std::string &modelName);
    bool IsTaskQuotaExhausted();
    int32_t AcceptRepeatedDownload(const ModelConfig &modelConfig);
    // Moves a task parked in the pending queue back to the download queue when
    // a repeated (explicit) request for it meets the network and auth
    // conditions of a launch, so that it starts in acceptance order as soon as
    // a download slot is free. mapMutex_ is held by the caller.
    void WakeParkedTask(const std::string &modelName);
#endif

    MmsZipExtractor zipExtractor_;
    // Currently active download tasks (transfer or install), at most
    // MAX_CONCURRENT_DOWNLOADS of them; guarded by mapMutex_.
    std::map<std::string, ModelConfig> activeDownloads_;
    // Acceptance order counter shared by the two waiting containers below.
    uint64_t nextTaskSeq_ = 0;
    // Tasks that can be downloaded directly, in acceptance (FIFO) order.
    OrderedTaskQueue downloadQueue_{&nextTaskSeq_};
    // Storage of download tasks that do not meet conditions, in acceptance
    // (FIFO) order.
    OrderedTaskQueue pendingDownloadQueue_{&nextTaskSeq_};
    mutable std::mutex cbMutex_;
    mutable std::recursive_mutex mapMutex_;
    DownloadCallbackFunc downloadCallback_;
    AuthCheckFunc authCheckFunc_;
    // True only while the download adapter SO is active.
    bool hasDownloadExtend_ = false;
    // Active download backend, always supplied by the adapter SO loaded
    // through MmsExtendLoader; null when no adapter is available.
    IModelDownloadAdapter *downloadAdapter_ = nullptr;
};
}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // MMS_MODEL_DOWNLOAD_MANAGER_H