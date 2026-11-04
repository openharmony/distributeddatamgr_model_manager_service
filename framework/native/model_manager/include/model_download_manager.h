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

#include <atomic>
#include <map>
#include <mutex>
#include "mms_event_subscriber.h"
#include "mms_ffrt.h"
#include "mms_zip_extractor.h"
#include "http_downloader.h"
#include "i_model_download_adapter.h"
#include "model_config_manager.h"
#include "model_xml_parser.h"
#include "model_download_info.h"
#include "cloud_config_manager.h"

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
    void SetDownloadAdapter(IModelDownloadAdapter *adapter);

    bool IsDownloading() const { return isDownloading_.load(); }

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
    void DownloadCallback(const ModelUpdateCallbackInfo &info);

    int32_t CopySingleModelFromOta(const ModelConfig &config);
    void ProcessScreenEvent(bool isScreenOn);
    void CommEventCallback(const MmsCommonEvent &event);
    bool CheckDownloadParam(const ModelConfig &config);
    void InstallModel(const ModelConfig &config);
    void CopyModel(const ModelConfig &config);

    bool IsModelCompatible(const std::string &xmlPath, ModelDownloadInfo &info, const std::string &oldVersion);
    bool IsModelVersionCompatible(const std::string &currentVersion, const std::string &compatibleVersion);
    bool IsSystemVersionCompatible(const std::string &curSystemVer, const std::string &otaSystemVer);
    int32_t VerifyXmlAndInstallModel(const ModelConfig &modelConfig, ModelDownloadInfo &modelInfo,
                                     const std::string &zipPath);
    void FlushDownloadAndPendingQueue(bool isScreenOn);
    bool IsPendingTaskReady(const ModelConfig &config, bool isScreenOn, bool wlanState);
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
    bool IsHttpDownload(const ModelConfig &config) const;
    int32_t ExecuteHttpDownload(const ModelConfig &config);
    // Applies the cloud descriptor to the resolved config (version/url/checksum)
    // and decides whether the cloud version is a real update.
    bool ApplyCloudVersion(ModelConfig &config, const ModelVersionInfo &latest);
    bool IsCloudVersionNewer(const std::string &installed, const std::string &cloud);
    // HTTPS helpers.
    int32_t GetHttpsUpdateInfo(const ModelConfig &modelConfig, ModelDownloadInfo &info);
    int32_t GetHttpUpdateInfo(const ModelConfig &modelConfig, ModelDownloadInfo &info);
    int32_t GetAdapterUpdateInfo(const ModelConfig &modelConfig, ModelDownloadInfo &info);
    uint32_t SaturatingPackageSizeMb(uint64_t packageSize, bool &saturated);
    bool ApplyHttpsVersion(ModelConfig &config, const ModelVersionInfo &latest);
    int32_t FinalizeHttpsInstall(const ModelConfig &modelConfig, ModelDownloadInfo &modelInfo,
                                 const std::string &zipPath);
    int32_t EmitHttpsReady(ModelDownloadInfo &modelInfo);
    void ScheduleOldMinorCleanup(const std::string &modelDir, const ModelVersion &installedVersion);
    void UpdateDownloadConfig(const ModelConfig &config);
    int32_t FindDownloadConfig(const std::string &modelName, ModelConfig &config);
    void ProcessWifiConnected();
    void ProcessWifiDisConnected();
    void ProcessUserSwitched();
    bool IsCellularAuthValid(const ModelConfig &config);
    void PauseCellularDownloadIfUnauthorized(const ModelConfig &config, int32_t progress);

    MmsZipExtractor zipExtractor_;
    ModelConfig downloadModelConfig_;
    // Tasks that can be downloaded directly.
    std::map<std::string, ModelConfig> downloadQueue_;
    // Storage of download tasks that do not meet conditions.
    std::map<std::string, ModelConfig> pendingDownloadQueue_;
    std::mutex cbMutex_;
    std::recursive_mutex mapMutex_;
    DownloadCallbackFunc downloadCallback_;
    AuthCheckFunc authCheckFunc_;
    std::atomic<bool> isDownloading_ = false;
    IModelDownloadAdapter *downloadAdapter_ = nullptr;
};
}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // MMS_MODEL_DOWNLOAD_MANAGER_H