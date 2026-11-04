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

#ifndef MMS_MODEL_FILE_MANAGER_H
#define MMS_MODEL_FILE_MANAGER_H

#include <map>
#include <mutex>

#include "mms_error_code.h"
#include "mms_ffrt.h"
#include "model_auth_manager.h"
#include "imodel_status_callback.h"
#include "model_download_info.h"
#include "model_config_manager.h"

namespace OHOS {
namespace ModelManagerService {

class ModelFileManager {
public:
    static ModelFileManager &GetInstance();
    int32_t Init();
    void Deinit();
    bool CheckModelNeedUpdate(ModelDownloadInfo &info);
    int32_t DownloadModel(const ModelDownloadInfo &info);
    void NotifyDownloadStatusToBusiness(int32_t errCode, const ModelDownloadInfo &info);
    int32_t GetInstallModelInfo(const std::string &modelName, ModelDownloadInfo &modelInfo);
    int32_t Cancel(const ModelDownloadInfo &info);
    int32_t Pause(const ModelDownloadInfo &info);
    int32_t Resume(const ModelDownloadInfo &info);
    int32_t RegisterStatusCallback(const ModelDownloadInfo &info,
                                        const sptr<IModelStatusCallback> &statusCallback);
    int32_t UnregisterStatusCallback(const ModelDownloadInfo &info);
    int32_t TriggerAuthDownload(const ModelDownloadInfo &info, int32_t callerPid, uint32_t callerTokenId);
    int32_t DownloadModelInner(const ModelDownloadInfo &info, bool skipAuth, int32_t callerPid,
                               uint32_t callerTokenId);

private:
    ModelFileManager() = default;
    ~ModelFileManager() = default;
    ModelFileManager &operator=(const ModelFileManager &) = delete;
    ModelFileManager(ModelFileManager &&) = delete;
    ModelFileManager &operator=(ModelFileManager &&) = delete;

    int32_t DownLoadCallback(int32_t status, ModelDownloadInfo &info);
    void DeleteUnusedModel();
    int32_t CheckModelInfoAndState(const ModelDownloadInfo &info, ModelStatus &currentStatus, ModelConfig &romConfig);
    bool IsValidModelVersion(const std::string &version);
    int32_t FlushModelInfoToConfig(const ModelDownloadInfo &modelInfo);
    void InitAllModelUpdateStatus();
    int32_t CheckDownloadParam(const ModelDownloadInfo &info);
    int32_t GetCloudRomDownloadPath(const std::string &modelName, std::string &downloadPath);
    bool CheckPluginUpdateNeeded(const ModelConfig &modelConfig, ModelDownloadInfo &info);
    bool CheckHttpsUpdateNeeded(const ModelConfig &modelConfig, ModelDownloadInfo &info);
    bool CheckCloudRomUpdateNeeded(const ModelConfig &modelConfig, ModelDownloadInfo &info);

    // Downloads a model whose HTTPS target is derived from the local support
    // list. Fills the chosen version and returns E_OK, or an error code when no
    // version is downloadable.
    int32_t ValidateForDownload(const ModelDownloadInfo &info, ModelStatus &currentStatus,
                                ModelConfig &romConfig);
    int32_t PrepareHttpsTarget(ModelConfig &romConfig, const std::string &modelName);
    // Records the installed baseline used by the async version comparison.
    void FillInstalledBaseline(ModelConfig &romConfig, const std::string &modelName);
    // Requests cellular-download authorization when required.
    int32_t EnsureCellularAuth(const ModelDownloadInfo &info, const ModelConfig &romConfig,
                               bool skipAuth, int32_t callerPid, uint32_t callerTokenId);
    // Computes downloadPath/packagePath for a resolved download config.
    int32_t ResolveDownloadPaths(ModelConfig &romConfig, bool isHttpDownload);
    // Starts a fresh download for ready-to-download states, otherwise resumes.
    int32_t StartDownloadOrResume(const ModelDownloadInfo &info, const ModelConfig &romConfig,
                                  ModelStatus currentStatus, bool skipAuth);
    // Retargets an HTTPS resume to the latest version in the current major.
    void RetargetHttpsResume(ModelConfig &romConfig);
    // Restores the staging dir and installed baseline for an HTTP resume.
    void PrepareHttpResume(ModelConfig &romConfig, const std::string &modelName);

    std::map<std::string, sptr<IModelStatusCallback>> callbacks_;
    std::map<std::string, std::string> modelNewVersions_;
    std::map<std::string, uint32_t> modelSizes_;
    std::recursive_mutex mutex_;
};
}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // MMS_MODEL_FILE_MANAGER_H