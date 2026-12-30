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
#include <vector>

#include "mms_error_code.h"
#include "mms_ffrt.h"
#include "model_auth_manager.h"
#include "imodel_status_callback.h"
#include "model_download_info.h"
#include "model_config_manager.h"

namespace OHOS {
namespace ModelManagerService {

class ModelLockGuard;

class ModelFileManager {
public:
    static ModelFileManager &GetInstance();
    int32_t Init();
    void Deinit();
    int32_t CheckModelNeedUpdate(ModelDownloadInfo &info, bool &needUpdate);
    // Checks the model state, version, network and disk space synchronously and
    // returns the error code; only the download task itself is asynchronous.
    int32_t DownloadModel(const ModelDownloadInfo &info);
    void NotifyDownloadStatusToBusiness(int32_t errCode, const ModelDownloadInfo &info);
    int32_t GetInstallModelInfo(const std::string &modelName, ModelDownloadInfo &modelInfo);
    // Returns install information for OTA download-delivered PLUGIN models.
    // Cloud ROM, HTTPS and ROM-preinstalled models are excluded.
    int32_t GetModelList(std::vector<ModelDownloadInfo> &modelInfos);
    // Deletes the model directory and clears its configuration/status. The
    // runtime adapter holds a shared lock on the model directory while loaded,
    // so an in-use model cannot be cleaned.
    int32_t CleanModel(const ModelDownloadInfo &modelInfo);
    int32_t Cancel(const ModelDownloadInfo &info);
    int32_t Pause(const ModelDownloadInfo &info);
    int32_t Resume(const ModelDownloadInfo &info);
    int32_t RegisterStatusCallback(const ModelDownloadInfo &info,
                                        const sptr<IModelStatusCallback> &statusCallback);
    int32_t UnregisterStatusCallback(const ModelDownloadInfo &info);
    // Config-driven entries: the download network comes from the model json config.
    int32_t DownloadByCaller(const ModelDownloadInfo &info, int32_t callerPid, uint32_t callerTokenId);
    // Entry of the DownloadByAuth API, kept separate from Download/DownloadByCaller/Resume.
    // The auth result comes from the integrating business's own dialog, so there
    // is no pending request in ModelAuthManager and no agreement is reported
    // back to the business. All download checks run synchronously like the
    // Download entry; only the download task itself is asynchronous.
    //   DENIED (or any value outside the enum)
    //                 -> notify the business, no download;
    //   AUTHORIZED    -> record the consent, then download over WLAN and
    //                    cellular (a failed auth-file write does not block it);
    //   AUTHORIZED_WLAN -> download over WLAN only, no consent recorded.
    int32_t DownloadByAuth(const ModelDownloadInfo &info, DownloadAuthResult authResult);
    // Starts a download whose network is decided by authResult only, never by
    // the model json config, and never triggers the config-driven auth dialog.
    // Only AUTHORIZED and AUTHORIZED_WLAN are valid here.
    int32_t DownloadModelWithAuth(const ModelDownloadInfo &info, DownloadAuthResult authResult);
    int32_t DownloadModelInner(const ModelDownloadInfo &info, bool skipAuth, int32_t callerPid,
                               uint32_t callerTokenId);

private:
    ModelFileManager() = default;
    ~ModelFileManager() = default;
    ModelFileManager &operator=(const ModelFileManager &) = delete;
    ModelFileManager(ModelFileManager &&) = delete;
    ModelFileManager &operator=(ModelFileManager &&) = delete;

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
    // SA 启动异步回填安装大小：已有记录不扫盘，仅对已安装但无记录的模型重新写入。
    // 同时承载安装大小存储的初始化：Init 失败只打日志并跳过异步回填，不中断 SA 启动
    void InitInstallSizeStore();
    void RefreshInstallSizeOnStartup();
    // SA 启动异步检测全部 PLUGIN 模型是否有更新（方法内自行异步投递），
    // 避免 getModelList 查询路径发起更新服务请求
    void CheckAllModelsNeedUpdate();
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
    // READY 时记录安装目录实际大小，供 getModelList 直接读缓存
    void RecordInstallSize(const ModelDownloadInfo &info);
    void DeleteSingleUnusedModel(const std::filesystem::directory_entry &entry, ModelConfig &delConfig);
    int32_t CheckModelInfoAndState(const ModelDownloadInfo &info, ModelStatus &currentStatus, ModelConfig &romConfig);
    // CleanModel 分步实现：校验配置/状态 → 解析安装目录 → 目录互斥锁 → 删除文件 →
    // 删除 OTA 配置条目 → 收敛部署态状态。仅「校验/解析/取锁」短临界区持 mutex_，
    // 删除（慢磁盘 I/O）期间释放，避免阻塞查询与更新检测
    int32_t GetCleanableModelConfig(const std::string &modelName, ModelConfig &modelConfig);
    int32_t ResolveCleanModelDir(const ModelConfig &modelConfig, std::string &modelDir);
    int32_t LockModelDirForClean(const std::string &modelName, const std::string &modelDir,
                                 ModelLockGuard *&guard);
    int32_t DeleteCleanedModelFiles(const std::string &modelName, const ModelConfig &modelConfig,
                                    const std::string &modelDir);
    int32_t RemoveCleanedModelConfig(const std::string &modelName, const ModelConfig &modelConfig);
    int32_t ConvergeCleanedModelStatus(const std::string &modelName);
    // 删除整个模型根目录 models/<modelName>/（含残留版本目录）；otaPath 不以
    // /<modelName> 结尾时拒绝删除，防止误删 models 根目录
    void RemoveModelRootSafely(const std::string &modelName, const ModelConfig &modelConfig);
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
    // Mirrors the detection result into the local model status: READY becomes
    // NEED_UPDATE when a newer version exists, and a stale NEED_UPDATE returns
    // to READY once the update is no longer available.
    void SyncModelUpdateStatus(const std::string &modelName, bool needUpdate);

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
    // Starts a fresh download for ready-to-download states, otherwise resumes.
    // Caller must hold mutex_; romConfig.network decides the download network.
    int32_t StartDownloadOrResume(const ModelDownloadInfo &info, ModelConfig &romConfig,
                                  ModelStatus currentStatus, bool skipAuth);
    // Shared body of CheckModelNeedUpdate. Caller must hold mutex_. The network
    // gate follows romConfig.network.
    int32_t CheckModelNeedUpdateWithConfig(ModelConfig &romConfig, ModelDownloadInfo &info, bool &needUpdate);
    // Shared tail of DownloadModelInner / DownloadModelWithAuth: resolves the
    // target version and paths from romConfig, checks the disk space, then
    // starts or resumes.
    // callerPid/callerTokenId identify the caller for the auth dialog; they are
    // only read when skipAuth is false.
    int32_t PrepareDownloadAndStart(const ModelDownloadInfo &info, ModelConfig &romConfig,
                                    ModelStatus currentStatus, bool skipAuth, int32_t callerPid,
                                    uint32_t callerTokenId);
    // Shared body of Resume. Caller must hold mutex_; romConfig.network decides
    // the download network. The disk space is checked once the download paths
    // are resolved.
    int32_t ResumeWithConfig(const ModelDownloadInfo &info, ModelConfig &romConfig);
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
