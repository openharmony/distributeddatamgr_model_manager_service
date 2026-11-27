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

#include <map>
#include <mutex>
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

    MmsZipExtractor zipExtractor_;
    // Currently active download tasks (transfer or install), at most
    // MAX_CONCURRENT_DOWNLOADS of them; guarded by mapMutex_.
    std::map<std::string, ModelConfig> activeDownloads_;
    // Tasks that can be downloaded directly.
    std::map<std::string, ModelConfig> downloadQueue_;
    // Storage of download tasks that do not meet conditions.
    std::map<std::string, ModelConfig> pendingDownloadQueue_;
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