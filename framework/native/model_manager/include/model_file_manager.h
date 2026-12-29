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

#include <filesystem>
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
    int32_t CheckModelNeedUpdate(ModelDownloadInfo &info, bool &needUpdate);
    int32_t DownloadModel(const ModelDownloadInfo &info, bool checkDiskSpace = false);
    void NotifyDownloadStatusToBusiness(int32_t errCode, const ModelDownloadInfo &info);
    int32_t GetInstallModelInfo(const std::string &modelName, ModelDownloadInfo &modelInfo);
    int32_t Cancel(const ModelDownloadInfo &info);
    int32_t Pause(const ModelDownloadInfo &info);
    int32_t Resume(const ModelDownloadInfo &info);
    int32_t RegisterStatusCallback(const ModelDownloadInfo &info,
                                        const sptr<IModelStatusCallback> &statusCallback);
    int32_t UnregisterStatusCallback(const ModelDownloadInfo &info);
    // Triggers the download behind the authorization dialog. The destination must
    // have room for the package before the user is asked to agree.
    int32_t TriggerAuthDownload(const ModelDownloadInfo &info, int32_t callerPid, uint32_t callerTokenId);
    // Whether the destination has room for the package of the model's download:
    // E_NO_DISK_SPACE when it has not, E_OK otherwise or when the size of the package
    // is unknown and nothing can be checked.
    int32_t CheckDiskSpaceForDownload(const std::string &modelName);
    int32_t DownloadModelInner(const ModelDownloadInfo &info, bool skipAuth, int32_t callerPid,
                               uint32_t callerTokenId, bool checkDiskSpace = false);

private:
    ModelFileManager() = default;
    ~ModelFileManager() = default;
    ModelFileManager &operator=(const ModelFileManager &) = delete;
    ModelFileManager(ModelFileManager &&) = delete;
    ModelFileManager &operator=(ModelFileManager &&) = delete;

    // Test injection point for the free space of the destination (tests cannot fill
    // the disk): the error CheckDiskSpaceForDownload reports instead of probing.
    // Negative by default, which probes the real free space.
    static int32_t testDiskSpaceError_;

    int32_t DownLoadCallback(int32_t status, ModelDownloadInfo &info);
    // Wires the download manager to this manager: download progress goes through
    // DownLoadCallback, a status restored by the service after a cancel is only reported
    // to the business because nothing was installed for it.
    void RegisterDownloadCallbacks();
    // 判定与编译输入均取 ROM 白名单声明
    bool IsPendingCompile(const ModelDownloadInfo &info, ModelConfig &modelConfig);
    // READY 状态安装收尾：在线编译（可选）→ 配置落盘 → 授权清理 → 通知；
    // finished=true 表示回调处理已终结（内部已完成通知并给出返回值），调用方直接返回
    int32_t FinishReadyInstall(ModelDownloadInfo &info, ModelConfig &modelConfig, bool pendingCompile,
                               bool &finished);
    // 安装收尾失败：置 INSTALL_FAILED 并通知；返回真实错误码（置 READY/落盘失败）使下载侧保全任务与 zip 现场
    int32_t FinishInstallFailed(ModelDownloadInfo &info, int32_t flushRet, bool &finished);
    // 编译失败收尾：通知 INSTALL_FAILED，返回 E_OK 由下载侧正常收尾（无预落盘，无需回滚）
    int32_t FinishCompileFailed(ModelDownloadInfo &info, const ModelConfig &modelConfig, int32_t compileRet);
    // 下载完成后的在线编译编排（编排层是 COMPILING 的唯一写入方）
    int32_t TryCompileModel(const ModelDownloadInfo &info, ModelConfig &modelConfig, std::string &srcPath,
                            std::string &outputPath);
    // 编译收尾：先置 READY 再落配置（与下载安装路径同序），成功编译且落盘成功才删源（INV-4）；
    // 任一步失败返回错误，由调用方按 INSTALL_FAILED 收尾，业务重试经 Resume 重下重装
    int32_t FinalizeCompileResult(const ModelDownloadInfo &info, const ModelConfig &modelConfig,
                                  const std::string &srcPath, const std::string &outputPath);
    int32_t HandleCompileResult(const ModelDownloadInfo &info, const ModelConfig &modelConfig,
                                const std::string &srcPath, const std::string &outputPath);
    void CleanupCompileArtifacts(const ModelConfig &modelConfig, const std::string &srcPath);
    void RemoveSourceModelFiles(const ModelConfig &modelConfig);
    std::string GetModelBasePath(const ModelConfig &modelConfig) const;
    std::string GetSourceModelPath(const ModelConfig &modelConfig) const;
    // SA 重启重触发：预置 COMPILING 后异步投递，Init 不阻塞在编译上
    void SubmitRetriggerCompile();
    void RetriggerPendingCompile();
    // 重触发单个收敛模型（异步任务体）
    void RetriggerCompileModel(const std::string &modelName);
    // 重触发资格与编译输入：ROM 声明要求编译 + 版本可解析（安装目录 mtime 反推，OTA 记录兜底）
    bool BuildRetriggerCompileConfig(const std::string &modelName, ModelConfig &modelConfig);
    // 从 otaPath 下版本目录反推待编译版本：取 mtime 最新且实际含 .om 源文件的目录名，
    // 同 mtime 按版本串降序 tie-break
    bool ResolveLatestVersionFromInstallDir(const ModelConfig &romConfig, std::string &version);
    // 重编译失败补发通知：已注册回调立即发，未注册由 RegisterStatusCallback 补发
    void NotifyRetriggerFailed(const std::string &modelName, const ModelConfig &modelConfig);
    void DeleteUnusedModel();
    // Startup reconciliation: removes model_ota_config.json records whose
    // install dir is unambiguously gone (EX-15). Only clears records and
    // status, never deletes any file.
    void CleanStaleOtaRecords();
    bool IsStaleOtaRecord(const ModelConfig &modelConfig);
    bool HasSiblingVersionDir(const ModelConfig &modelConfig);
    void WarnMissingModelFiles(const ModelConfig &modelConfig, const std::string &installDir);
    void RecordDownloadTelemetry(const ModelDownloadInfo &info);
    void DeleteSingleUnusedModel(const std::filesystem::directory_entry &entry, ModelConfig &delConfig);
    int32_t CheckModelInfoAndState(const ModelDownloadInfo &info, ModelStatus &currentStatus, ModelConfig &romConfig);
    bool IsValidModelVersion(const std::string &version);
    int32_t FlushModelInfoToConfig(const ModelDownloadInfo &modelInfo);
    // 按指定基座配置落盘
    int32_t FlushModelInfoToConfig(const ModelDownloadInfo &modelInfo, ModelConfig modelConfig);
    void InitAllModelUpdateStatus();
    void RebuildModelLockFiles();
    int32_t CheckDownloadParam(const ModelDownloadInfo &info);
    // Cancel of a COPY_FAILED / INSTALL_FAILED model: the transfer is over, so
    // only the package this attempt downloaded is removed and the model settles
    // back to its previous state (READY while a version is still installed,
    // otherwise UNDOWNLOADED). Always resolves; a cleanup failure only logs. The
    // business is told once when the status changed.
    // Caller must hold mutex_.
    int32_t CancelFailedInstall(const std::string &modelName, ModelConfig config);
    // Removes what a failed attempt staged when its target version is unknown: the
    // HTTPS package, and every version directory under the model root other than the
    // directory of installedConfig (all of them when no version is installed). When an
    // installed version has no directory to name, every version directory stays.
    // Anything outside the service's model root stays as well.
    // Caller must hold mutex_.
    void RemoveStagedVersions(const std::string &modelName, const ModelConfig &config,
        const ModelConfig &installedConfig);
    // The package of an HTTPS model, staged next to the model roots.
    void RemoveStagedPackageFile(const std::string &modelName);
    // The directory of the installed version; false when it cannot be named.
    bool LocateInstalledDir(const ModelConfig &installedConfig, std::string &installedDir);
    // Removes one staged version directory and the package the engine keeps for it.
    void RemoveStagedVersionDir(const std::string &modelName, const ModelConfig &config,
        const std::string &version, const std::string &stagedDir);
    // Removes the files a failed attempt staged under the service box: the HTTPS
    // package and the version directory (which holds the staged plugin package).
    // The directory of installedVersion and anything outside the model root stay.
    void RemoveStagedPackage(const std::string &modelName, const ModelConfig &config,
        const std::string &installedVersion);
    int32_t GetCloudRomDownloadPath(const std::string &modelName, std::string &downloadPath);
    int32_t CheckDiskSpaceBeforeDownload(const ModelConfig &romConfig, const std::string &modelName);
    int32_t CheckDownloadAuth(const ModelDownloadInfo &info, const ModelConfig &romConfig, bool skipAuth,
        int32_t callerPid, uint32_t callerTokenId);
    int32_t CheckPluginUpdateNeeded(const ModelConfig &modelConfig, ModelDownloadInfo &info, bool &needUpdate);
    bool CheckHttpsUpdateNeeded(const ModelConfig &modelConfig, ModelDownloadInfo &info);
    int32_t CheckCloudRomUpdateNeeded(const ModelConfig &modelConfig, ModelDownloadInfo &info, bool &needUpdate);

    // Downloads a model whose HTTPS target is derived from the local support
    // list. Fills the chosen version and returns E_OK, or an error code when no
    // version is downloadable.
    int32_t ValidateForDownload(const ModelDownloadInfo &info, ModelStatus &currentStatus,
                                ModelConfig &romConfig);
    // Returns true when the click must be swallowed because an in-flight task
    // owns the DOWNLOADING state; repairs a stale DOWNLOADING to DOWNLOAD_FAILED.
    bool HandleDownloadingStatus(const std::string &modelName, ModelStatus &currentStatus);
    int32_t PrepareHttpsTarget(ModelConfig &romConfig, const std::string &modelName);
    // Records the installed baseline used by the async version comparison.
    void FillInstalledBaseline(ModelConfig &romConfig, const std::string &modelName);
    // Computes downloadPath/packagePath for a resolved download config.
    int32_t ResolveDownloadPaths(ModelConfig &romConfig, bool isHttpDownload);
    // Fixes the target version and the paths of a download and, when asked for,
    // checks that the destination has room for the package.
    // Caller must hold mutex_.
    int32_t ResolveDownloadTarget(const ModelDownloadInfo &info, ModelConfig &romConfig, bool checkDiskSpace);
    // Asks the engine which version the model updates to and remembers it.
    // Caller must hold mutex_.
    int32_t LookUpTargetVersion(const std::string &modelName);
    // Starts a fresh download for ready-to-download states, otherwise resumes.
    int32_t StartDownloadOrResume(const ModelDownloadInfo &info, const ModelConfig &romConfig,
                                  ModelStatus currentStatus, bool skipAuth);
    // Retargets an HTTPS resume to the latest version in the current major.
    void RetargetHttpsResume(ModelConfig &romConfig);
    // Restores the staging dir and installed baseline for an HTTP resume.
    void PrepareHttpResume(ModelConfig &romConfig, const std::string &modelName);

    std::map<std::string, sptr<IModelStatusCallback>> callbacks_;
    std::map<std::string, std::string> modelNewVersions_;
    std::map<std::string, uint64_t> modelSizes_;
    std::recursive_mutex mutex_;
    // 编译最大尝试次数（含首次，所有非 E_OK 一律计数重试，无重试间隔）
    static constexpr int32_t MAX_COMPILE_RETRY = 3;
};
}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // MMS_MODEL_FILE_MANAGER_H
