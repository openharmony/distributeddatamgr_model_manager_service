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

#include <model_file_manager.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <system_error>
#include <cinttypes>
#include <unistd.h>

#include <chrono>

#include "common.h"
#include "common_utils.h"
#include "mms_error_code.h"

#include "mms_event_subscriber.h"
#include "mms_logger.h"
#include "file_utils.h"
#include "model_auth_manager.h"
#include "model_config_manager.h"
#include "model_download_manager.h"
#include "model_lock_guard.h"
#include "model_status_manager.h"
#include "model_telemetry_manager.h"
#include "model_version_utils.h"
#include "mms_extend_loader.h"
#include "i_model_runtime_adapter.h"
#include "preference_manager.h"
#include "parameters.h"
#include "ipc_skeleton.h"
#include "last_used_time_store.h"
#include "model_install_size_store.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
constexpr int32_t SHORT_TIME = 1;  // 1 ms
const std::string MMS_OTA_MODEL_PATH = std::string(MMS_SERVICE_BOX_PATH) + "models/";
const std::string MODEL_STATUS_CHANGE = "ModelStatusChange";
// The transfer of a copy- or install-failed attempt is complete: 100%.
constexpr uint8_t TRANSFER_FINISHED_PROGRESS = 100;
const std::string RETRIGGER_COMPILE = "RetriggerCompile";
const std::string STARTUP_REFRESH = "StartupRefresh";
const std::string CHECK_ALL_MODELS_UPDATE = "CheckAllModelsUpdate";

// Version-check (search-new-version) result cache of the download engine's kits
// layer (PLUGIN_CHECK_VERSION_CACHE_PATH). The cached result stays valid for
// hours and short-circuits version checks before they reach the engine. After a
// download failure the engine has dropped its in-memory version record, so a
// retry must invalidate this file to force the next check through to the engine.
const std::string PLUGIN_CHECK_VERSION_CACHE_FILE =
    "/data/service/el1/public/dcas_service/dueCheckVersionCache.txt";

// CLOUD_ROM 不支持在线编译：产物只落 otaModelConfigs_，加载固定走 romModelConfigs_
bool NeedsCompile(const ModelConfig &modelConfig)
{
    return modelConfig.needsCompile && modelConfig.modelType == AdapterFrameworkType::FRAMEWORK_CANN_OM &&
        modelConfig.updateType != UpdateType::CLOUD_ROM;
}

bool EndsWith(const std::string &str, const char *suffix)
{
    const size_t suffixLen = std::strlen(suffix);
    return str.size() >= suffixLen && str.compare(str.size() - suffixLen, suffixLen, suffix) == 0;
}

std::string GetBaseName(const std::string &path)
{
    size_t slashPos = path.find_last_of('/');
    return (slashPos == std::string::npos) ? path : path.substr(slashPos + 1);
}

// A directory name that carries a model version: a plugin version code or a model version.
bool IsVersionDirectoryName(const std::string &name)
{
    if (name.empty()) {
        return false;
    }
    if (std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isdigit(c); })) {
        return true;
    }
    return ParseModelVersion(name).valid;
}

// The same path spelled with and without its trailing separator compares equal.
std::string WithoutTrailingSeparator(const std::string &path)
{
    std::string trimmed = path;
    while (trimmed.size() > 1 && trimmed.back() == '/') {
        trimmed.pop_back();
    }
    return trimmed;
}

// 查询面 COMPILING/COMPILE_FAILED 统一呈现 INSTALLING；通知面不经此映射
ModelStatus ToBusinessModelStatus(const ModelStatus status)
{
    if (status == ModelStatus::COMPILING || status == ModelStatus::COMPILE_FAILED) {
        return ModelStatus::INSTALLING;
    }
    return status;
}

// 在线编译执行体留闭源：经 runtime extend（libmms_runtime_extend.z.so 的
// CreateModelRuntimeAdapter，首次运行态请求时由 MmsExtendLoader 懒加载）调用。
// 契约与 ModelCompileManager 一致：
// E_OK + 空 outputPath = 环境不支持编译（降级加载源）；非零 = 编译失败。
int32_t InvokeCompileModel(const std::string &modelName, const std::string &srcPath, int32_t modelType,
                           std::string &outputPath)
{
    IModelRuntimeExtend *runtimeExtend = MmsExtendLoader::GetInstance().GetRuntimeExtend();
    if (runtimeExtend == nullptr) {
        // 无运行时扩展 = 环境不支持编译，按契约降级加载源文件
        MMS_LOGW("Runtime extend unavailable, degrade to load source for %{public}s", modelName.c_str());
        outputPath.clear();
        return static_cast<int32_t>(MMSError::E_OK);
    }
    return runtimeExtend->CompileModel(modelName, srcPath, modelType, outputPath);
}
}

ModelFileManager &ModelFileManager::GetInstance()
{
    static ModelFileManager instance;
    return instance;
}

void ModelFileManager::NotifyDownloadStatusToBusiness(int32_t errCode, const ModelDownloadInfo &info)
{
    sptr<IModelStatusCallback> callback = nullptr;
    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        auto it = callbacks_.find(info.GetName());
        if (it == callbacks_.end()) {
            MMS_LOGW("Model: %{public}s not register callback", info.GetName().c_str());
            return;
        }
        callback = it->second;
    }
    if (callback != nullptr) {
        auto task = [errCode, info, callback](const std::string &name) {
            callback->OnModelStatusChanged(errCode, info);
        };
        MMSTimer::GetInstance().StartTimer(MODEL_STATUS_CHANGE, SHORT_TIME, task);
    }

    MMSTimer::GetInstance().DelayUnloadSA();
}

void ModelFileManager::RecordDownloadTelemetry(const ModelDownloadInfo &info)
{
    ModelConfig installConfig;
    if (ModelConfigManager::GetInstance().GetInstallModelConfig(info.GetName(), installConfig) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Get install config failed, skip download telemetry.");
        return;
    }
    installConfig.modelVersionCode = info.GetVersion();
    std::string installPath;
    if (installConfig.romInstall) {
        installPath = installConfig.romPath;
    } else if (installConfig.updateType == UpdateType::PLUGIN) {
        installPath = FileUtils::NormalizePath(installConfig.otaPath + "/" + installConfig.modelVersionCode + "/");
    } else if (installConfig.updateType == UpdateType::HTTPS) {
        // HTTPS only: the version directory uses underscores.
        ModelVersion version = ParseModelVersion(installConfig.modelVersionCode);
        std::string versionDir = version.valid
            ? FormatModelVersionDir(version.major, version.minor, version.patch)
            : installConfig.modelVersionCode;
        installPath = FileUtils::NormalizePath(installConfig.otaPath + "/" + versionDir + "/");
    } else {
        int32_t pathRet = GetCloudRomDownloadPath(installConfig.modelName, installPath);
        if (pathRet != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Get cloud rom install path failed for telemetry.");
            installPath = installConfig.downloadPath;
        }
    }
    int32_t telemetryRet = ModelTelemetryManager::GetInstance().RecordDownload(installConfig, installPath);
    if (telemetryRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Record download telemetry failed, ret=%{public}d", telemetryRet);
    }
}

void ModelFileManager::RecordInstallSize(const ModelDownloadInfo &info)
{
    ModelConfig installConfig;
    if (ModelConfigManager::GetInstance().GetInstallModelConfig(info.GetName(), installConfig) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Record install size: install config not found for %{public}s", info.GetName().c_str());
        return;
    }
    // Measure the installed version directory only; sibling version dirs are
    // residuals handled by the download cleanup task.
    std::string installDir = ModelConfigManager::GetInstallModelDir(installConfig);
    if (installDir.empty() || !FileUtils::IsExistPath(installDir)) {
        MMS_LOGW("Record install size: install dir missing for %{public}s", info.GetName().c_str());
        return;
    }
    uint64_t installSize = FileUtils::GetModelDirSize(installDir);
    int32_t ret = ModelInstallSizeStore::GetInstance().SetInstallSize(info.GetName(), installSize);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Record install size for %{public}s failed, ret=%{public}d", info.GetName().c_str(), ret);
    }
}

bool ModelFileManager::IsPendingCompile(const ModelDownloadInfo &info, ModelConfig &modelConfig)
{
    // 需编译时不写 READY 中间态，直接进入 COMPILING
    if (info.GetStatus() != ModelStatus::READY) {
        return false;
    }
    // 判定与编译输入取 ROM 声明：OTA 旧条目可能滞后 needsCompile/modelType
    ModelConfig romConfig;
    if (!ModelConfigManager::GetInstance().IsModelSupported(info.GetName(), romConfig) ||
        !NeedsCompile(romConfig)) {
        return false;
    }
    modelConfig = romConfig;
    modelConfig.modelVersionCode = info.GetVersion();
    modelConfig.modelEnable = info.IsEnable();
    return true;
}

int32_t ModelFileManager::FinishReadyInstall(ModelDownloadInfo &info, ModelConfig &modelConfig,
                                             bool pendingCompile, bool &finished)
{
    finished = false;
    std::string srcPath;
    std::string outputPath;
    int32_t compileRet = static_cast<int32_t>(MMSError::E_OK);
    if (pendingCompile) {
        modelConfig.modelVersionCode = info.GetVersion();
        compileRet = TryCompileModel(info, modelConfig, srcPath, outputPath);
    }
    // 不做编译前预落盘：重启续编译的版本载体改为 otaPath 下 mtime 最新的版本目录
    // （BuildRetriggerCompileConfig 目录回退），避免"OTA 已最新 + 状态失败"的恢复死胡同
    int32_t ret = static_cast<int32_t>(MMSError::E_OK);
    if (compileRet == static_cast<int32_t>(MMSError::E_OK)) {
        ret = pendingCompile ? FinalizeCompileResult(info, modelConfig, srcPath, outputPath)
                             : FlushModelInfoToConfig(info);
    }
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return FinishInstallFailed(info, ret, finished);
    }
    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        modelNewVersions_[info.GetName()] = "";
    }
    // Remove all users' auth files after download completes
    // Auth is one-time only; next update requires re-authorization
    ModelAuthManager::GetInstance().RemoveAllAuthFiles(info.GetName());
    if (compileRet != static_cast<int32_t>(MMSError::E_OK)) {
        // 返回 E_OK 避免下载侧跳过收尾清理
        finished = true;
        return FinishCompileFailed(info, modelConfig, compileRet);
    }
    MMS_LOGI("Model: %{public}s install success", info.GetName().c_str());
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::FinishInstallFailed(ModelDownloadInfo &info, int32_t flushRet, bool &finished)
{
    MMS_LOGE("Model install finalize failed");
    info.SetStatus(ModelStatus::INSTALL_FAILED);
    int32_t ret = ModelStatusManager::GetInstance().SetModelStatus(info.GetName(), ModelStatus::INSTALL_FAILED);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Set model install failed status failed");
    }
    NotifyDownloadStatusToBusiness(flushRet, info);
    finished = true;
    // 返回真实落盘错误码：下载侧据此提前返回，不执行 DeleteModel 拆现场，任务与 zip 保留供重试
    return flushRet;
}

int32_t ModelFileManager::FinishCompileFailed(ModelDownloadInfo &info, const ModelConfig &modelConfig,
                                              int32_t compileRet)
{
    // 无预落盘则无需回滚；内部终态为 UNDOWNLOADED，通知 status 固定 INSTALL_FAILED
    info.SetStatus(ModelStatus::INSTALL_FAILED);
    NotifyDownloadStatusToBusiness(compileRet, info);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::DownLoadCallback(int32_t errCode, ModelDownloadInfo &info)
{
    ModelStatus modelStatus = info.GetStatus();
    if (modelStatus == ModelStatus::DOWNLOAD_FAILED) {
        // A failed download terminates the task: drop the in-memory target
        // version and invalidate the kits search-result cache. The next click
        // then performs a real re-search, which re-registers the version
        // context the engine deleted on failure; otherwise the cached check
        // result short-circuits the search and PluginDownload keeps being
        // rejected until the SA restarts.
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        modelNewVersions_[info.GetName()] = "";
        if (unlink(PLUGIN_CHECK_VERSION_CACHE_FILE.c_str()) != 0 && errno != ENOENT) {
            MMS_LOGW("Delete version-check cache file failed, model: %{public}s, errno=%{public}d",
                info.GetName().c_str(), errno);
        }
    }
    ModelConfig modelConfig;
    bool pendingCompile = IsPendingCompile(info, modelConfig);
    if (!pendingCompile) {
        int32_t ret = ModelStatusManager::GetInstance().SetModelStatus(info.GetName(), modelStatus);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGE("Model download callback update model status failed");
            info.SetStatus(ModelStatus::DOWNLOAD_FAILED);
            // Never leave the model stuck in an intermediate state: a rejected
            // transition without this fallback makes every later entry
            // (download/resume retry, pause/cancel gating) fail permanently.
            // DOWNLOAD_FAILED is the legal sink from the intermediate states
            // this callback can be entered with. (DTS2026121217482)
            if (ModelStatusManager::GetInstance().SetModelStatus(info.GetName(),
                ModelStatus::DOWNLOAD_FAILED) != static_cast<int32_t>(MMSError::E_OK)) {
                MMS_LOGW("Fallback to DOWNLOAD_FAILED also failed, model: %{public}s", info.GetName().c_str());
            }
            NotifyDownloadStatusToBusiness(ret, info);
            return ret;
        }
    }
    // Only download new model success will report ready status
    if (modelStatus == ModelStatus::READY) {
        bool finished = false;
        int32_t ret = FinishReadyInstall(info, modelConfig, pendingCompile, finished);
        if (finished) {
            return ret;
        }
        // The model is READY and its install config is flushed: record the
        // installed size served by getModelList (no disk scan at query time).
        RecordInstallSize(info);
        // Download/install success counts as one usage: refresh the last-used
        // time so the aging scan starts a fresh agingDays countdown (BR-7).
        // Record failure only logs: the aging scan treats an empty record as
        // "never used, never delete" (EX-7), so a failed write is safe.
        int64_t nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        int32_t lutRet = LastUsedTimeStore::GetInstance().SetLastUsedTime(info.GetName(), nowMs);
        if (lutRet != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Record last used time for %{public}s failed, ret=%{public}d",
                info.GetName().c_str(), lutRet);
        }
        // Remove all users' auth files after download completes
        // Auth is one-time only; next update requires re-authorization
        ModelAuthManager::GetInstance().RemoveAllAuthFiles(info.GetName());
        // Record download telemetry for the newly installed model
        RecordDownloadTelemetry(info);
        int32_t usageRet = ModelTelemetryManager::GetInstance().RefreshLastUsedTime(info.GetName());
        if (usageRet != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Refresh last used time failed, ret=%{public}d", usageRet);
        }
        MMS_LOGI("Model: %{public}s install success", info.GetName().c_str());
    }
    NotifyDownloadStatusToBusiness(errCode, info);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::TryCompileModel(const ModelDownloadInfo &info, ModelConfig &modelConfig,
                                          std::string &srcPath, std::string &outputPath)
{
    const std::string &modelName = info.GetName();
    srcPath.clear();
    outputPath.clear();

    int32_t ret = ModelStatusManager::GetInstance().SetModelStatus(modelName, ModelStatus::COMPILING);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Set COMPILING status failed for %{public}s", modelName.c_str());
        return ret;
    }

    srcPath = GetSourceModelPath(modelConfig);
    if (srcPath.empty()) {
        MMS_LOGE("Source model file not found for %{public}s", modelName.c_str());
        (void)ModelStatusManager::GetInstance().SetModelStatus(modelName, ModelStatus::UNDOWNLOADED);
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED);
    }
    MMS_LOGI("Start compile model %{public}s, modelType=%{public}d, src=%{public}s", modelName.c_str(),
              static_cast<int32_t>(modelConfig.modelType), srcPath.c_str());

    int32_t modelType = static_cast<int32_t>(modelConfig.modelType);
    int32_t compileRet = static_cast<int32_t>(MMSError::E_OK);
    for (int32_t attempt = 1; attempt <= MAX_COMPILE_RETRY; ++attempt) {
        MMS_LOGI("Compile attempt %{public}d/%{public}d for %{public}s", attempt, MAX_COMPILE_RETRY,
                  modelName.c_str());
        compileRet = InvokeCompileModel(modelName, srcPath, modelType, outputPath);
        if (compileRet == static_cast<int32_t>(MMSError::E_OK)) {
            break;
        }
        MMS_LOGW("Compile attempt %{public}d failed for %{public}s, ret=%{public}d", attempt, modelName.c_str(),
                  compileRet);
    }

    if (compileRet == static_cast<int32_t>(MMSError::E_OK)) {
        if (outputPath.empty()) {
            // 环境不支持：保留源文件与原配置，由调用方置 READY
            MMS_LOGW("Compile return empty outputPath, degrade to load source for %{public}s", modelName.c_str());
        } else {
            MMS_LOGI("Compile success for %{public}s, output=%{public}s", modelName.c_str(), outputPath.c_str());
        }
        // READY 由 FinalizeCompileResult 统一置位
        return static_cast<int32_t>(MMSError::E_OK);
    }

    // 失败终态清理源文件与半成品
    CleanupCompileArtifacts(modelConfig, srcPath);
    (void)ModelStatusManager::GetInstance().SetModelStatus(modelName, ModelStatus::UNDOWNLOADED);
    MMS_LOGE("Compile failed for %{public}s, ret=%{public}d", modelName.c_str(), compileRet);
    return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED);
}

void ModelFileManager::CleanupCompileArtifacts(const ModelConfig &modelConfig, const std::string &srcPath)
{
    if (srcPath.empty()) {
        return;
    }
    if (FileUtils::DeleteFile(srcPath)) {
        MMS_LOGI("Removed source model file: %{public}s", srcPath.c_str());
    } else {
        MMS_LOGW("Failed to remove source model file: %{public}s", srcPath.c_str());
    }
    if (modelConfig.modelType == AdapterFrameworkType::FRAMEWORK_CANN_OM) {
        // 同名 .omc 半成品，命名与编译执行体一致
        if (EndsWith(srcPath, OM_FILE_SUFFIX)) {
            std::string artifactPath = ToCompiledPath(srcPath);
            if (FileUtils::DeleteFile(artifactPath)) {
                MMS_LOGI("Removed partial artifact: %{public}s", artifactPath.c_str());
            }
        }
    }
}

int32_t ModelFileManager::HandleCompileResult(const ModelDownloadInfo &info, const ModelConfig &modelConfig,
                                               const std::string &srcPath, const std::string &outputPath)
{
    // 本函数不访问 ModelFileManager 成员，落盘串行化由 ModelConfigManager 自身锁保证；
    // 不持 mutex_ 做磁盘 I/O，避免拉长锁持有时间。
    ModelConfig newConfig = modelConfig;
    newConfig.modelVersionCode = info.GetVersion();
    newConfig.modelEnable = info.IsEnable();
    std::string srcFileName = GetBaseName(srcPath);
    std::string compiledFileName = GetBaseName(outputPath);
    std::vector<std::string> compiledFiles;
    for (const auto &file : modelConfig.modelFiles) {
        if (!srcFileName.empty() && file == srcFileName && !compiledFileName.empty()) {
            compiledFiles.push_back(compiledFileName);
            continue;
        }
        compiledFiles.push_back(file);
    }
    newConfig.modelFiles = compiledFiles;
    if (newConfig.modelType == AdapterFrameworkType::FRAMEWORK_CANN_OM) {
        newConfig.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OMC;
    }
    std::vector<ModelConfig> models;
    models.push_back(newConfig);
    int32_t ret = ModelConfigManager::GetInstance().FlushModelConfig(models, true);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Flush compiled model config failed");
        return ret;
    }
    std::string installDir = ModelConfigManager::GetInstallModelDir(newConfig);
    if (!installDir.empty()) {
        int32_t lockRet = ModelLockGuard::CreateLockFile(installDir);
        if (lockRet != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGE("Create lock file for compiled model %{public}s version %{public}s failed, ret = %{public}d",
                info.GetName().c_str(), info.GetVersion().c_str(), lockRet);
        }
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::FinalizeCompileResult(const ModelDownloadInfo &info, const ModelConfig &modelConfig,
                                                const std::string &srcPath, const std::string &outputPath)
{
    const bool compiled = !outputPath.empty();
    // 先置 READY 再落配置：落盘失败时状态为 READY，按 INSTALL_FAILED 收尾后配置仍指向旧版本，
    // 业务重试经 Resume 重下重装；避免"配置已新 + 置 READY 失败"的恢复死胡同
    int32_t ret = ModelStatusManager::GetInstance().SetModelStatus(info.GetName(), ModelStatus::READY);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Set model status READY failed for %{public}s, ret=%{public}d", info.GetName().c_str(), ret);
        return ret;
    }
    ret = compiled ? HandleCompileResult(info, modelConfig, srcPath, outputPath)
                   : FlushModelInfoToConfig(info);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Flush model config failed for %{public}s, ret=%{public}d", info.GetName().c_str(), ret);
        return ret;
    }
    if (compiled) {
        RemoveSourceModelFiles(modelConfig);  // 配置落盘成功才删源（INV-4）
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

void ModelFileManager::RemoveSourceModelFiles(const ModelConfig &modelConfig)
{
    std::string basePath = GetModelBasePath(modelConfig);
    for (const auto &file : modelConfig.modelFiles) {
        if (!IsOmSourceFile(file)) {
            continue;
        }
        std::string fullPath = FileUtils::NormalizePath(basePath + "/" + file);
        if (FileUtils::DeleteFile(fullPath)) {
            MMS_LOGI("Removed source model file: %{public}s", fullPath.c_str());
        } else {
            MMS_LOGW("Failed to remove source model file: %{public}s", fullPath.c_str());
        }
    }
}

std::string ModelFileManager::GetModelBasePath(const ModelConfig &modelConfig) const
{
    if (modelConfig.updateType == UpdateType::CLOUD_ROM && !modelConfig.otaPath.empty()) {
        return FileUtils::NormalizePath(modelConfig.otaPath);  // CLOUD_ROM 无版本子目录
    }
    if (!modelConfig.otaPath.empty() && !modelConfig.modelVersionCode.empty()) {
        return FileUtils::NormalizePath(modelConfig.otaPath + "/" + modelConfig.modelVersionCode);  // PLUGIN
    }
    if (!modelConfig.romPath.empty()) {
        return FileUtils::NormalizePath(modelConfig.romPath);  // 下载流程理论到不了，兜底
    }
    return "";
}

std::string ModelFileManager::GetSourceModelPath(const ModelConfig &modelConfig) const
{
    std::string basePath = GetModelBasePath(modelConfig);
    const char *suffix = nullptr;
    switch (modelConfig.modelType) {
        case AdapterFrameworkType::FRAMEWORK_CANN_OM:
            suffix = OM_FILE_SUFFIX;
            break;
        default:
            MMS_LOGE("Unsupported source modelType for %{public}s", modelConfig.modelName.c_str());
            return "";
    }
    if (basePath.empty() || modelConfig.modelFiles.empty()) {
        return "";
    }
    for (const auto &file : modelConfig.modelFiles) {
        if (!EndsWith(file, suffix)) {
            continue;
        }
        std::string fullPath = FileUtils::NormalizePath(basePath + "/" + file);
        if (FileUtils::IsExistPath(fullPath)) {
            return fullPath;
        }
    }
    MMS_LOGE("Source %{public}s not found under %{public}s", suffix, basePath.c_str());
    return "";
}

int32_t ModelFileManager::Init()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!PreferenceManager::GetInstance().InitPreference()) {
        MMS_LOGE("Init preference failed");
        return static_cast<int32_t>(MMSError::E_INIT_FAILED);
    }

    int32_t ret = ModelConfigManager::GetInstance().InitModelConfig();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Init model config manager failed");
        return ret;
    }

    int32_t telemetryRet = ModelTelemetryManager::GetInstance().Init();
    if (telemetryRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Init model telemetry manager failed, ret=%{public}d", telemetryRet);
    }

    // 初始化安装大小存储：DeleteUnusedModel / CleanStaleOtaRecords 的清理路径要同步
    // 删除安装大小记录，必须先于目录清理完成初始化；Init 失败只打日志并跳过启动回填
    InitInstallSizeStore();

    DeleteUnusedModel();
    // EX-15: remove model_ota_config.json records whose install dir is
    // unambiguously gone (delete/flush races, external dir removal); only
    // clears records and status, never deletes any file
    CleanStaleOtaRecords();
    // BR-9: every installed model dir must carry a .lock file for the aging
    // flock; backfill any missing one at every SA startup
    RebuildModelLockFiles();

    ret = ModelStatusManager::GetInstance().InitModelStatus();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Init model status manager failed");
        return ret;
    }

    InitAllModelUpdateStatus();
    RegisterDownloadCallbacks();
    auto authCheck = [](const std::string &modelName) {
        int32_t userId = MmsCommonEventManager::GetInstance().GetActiveUserId();
        return ModelAuthManager::GetInstance().IsAuthorized(modelName, userId);
    };
    ModelDownloadManager::GetInstance().RegisterAuthCheckFunc(authCheck);
    // SA 重启：重触发收敛为 COMPILE_FAILED 的编译（异步投递，不阻塞 Init）
    SubmitRetriggerCompile();
    CommonUtils::InitDataValue();
    // init the last-used-time preference store here so both the telemetry
    // reporting path and the aging scan path can access it
    ret = LastUsedTimeStore::GetInstance().Init();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Init last used time store failed, ret=%{public}d", ret);
        return ret;
    }
    // Version/status refresh is submitted asynchronously inside this method, so
    // Init() does not block on update service requests.
    CheckAllModelsNeedUpdate();
    MMS_LOGI("Model file manager init success");
    return static_cast<int32_t>(MMSError::E_OK);
}

void ModelFileManager::Deinit()
{
    ModelTelemetryManager::GetInstance().Deinit();
    LastUsedTimeStore::GetInstance().Deinit();
    ModelInstallSizeStore::GetInstance().Deinit();
    PreferenceManager::GetInstance().ClosePreferences();
}

void ModelFileManager::RegisterDownloadCallbacks()
{
    auto callback = [](int32_t status, ModelDownloadInfo &info) {
        return ModelFileManager::GetInstance().DownLoadCallback(status, info);
    };
    ModelDownloadManager::GetInstance().RegisterDownloadCallback(callback);
    // A READY the download manager restored after a cancel says the installed model
    // is usable again; it is not the outcome of an install and only reaches the
    // business, never the install completion handling of DownLoadCallback.
    auto statusRestored = [](int32_t errCode, ModelDownloadInfo &info) {
        ModelFileManager::GetInstance().NotifyDownloadStatusToBusiness(errCode, info);
        return static_cast<int32_t>(MMSError::E_OK);
    };
    ModelDownloadManager::GetInstance().RegisterStatusRestoredCallback(statusRestored);
}

void ModelFileManager::DeleteSingleUnusedModel(const std::filesystem::directory_entry &entry, ModelConfig &delConfig)
{
    std::string modelName = entry.path().filename().string();
    int32_t configRet = ModelConfigManager::GetInstance().GetInstallModelConfig(modelName, delConfig);
    if (configRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Get install config failed for unused model: %{public}s, ret=%{public}d", modelName.c_str(),
                  configRet);
    }
    delConfig.downloadPath = entry.path().string();
    uint64_t dirSize = FileUtils::GetModelDirSize(entry.path().string());
    if (FileUtils::DeleteDir(entry.path())) {
        MMS_LOGI("Successfully delete unused model: %{public}s", modelName.c_str());
        if (!delConfig.modelName.empty()) {
            int32_t telemetryRet = ModelTelemetryManager::GetInstance().RecordDelete(modelName, delConfig, dirSize);
            if (telemetryRet != static_cast<int32_t>(MMSError::E_OK)) {
                MMS_LOGW("Record delete telemetry failed, ret=%{public}d", telemetryRet);
            }
        }
    } else {
        MMS_LOGW("Failed to delete unused model: %{public}s", modelName.c_str());
    }
    // 目录删除路径同步清除安装大小记录：失败只打告警，不影响目录清理结果
    int32_t sizeRet = ModelInstallSizeStore::GetInstance().RemoveInstallSize(modelName);
    if (sizeRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Remove install size for unused model: %{public}s failed, ret=%{public}d",
            modelName.c_str(), sizeRet);
    }
    (void)PreferenceManager::GetInstance().RemovePreference(PREF_KEY_INSTALL_VERSION_PREFIX + modelName);
    (void)PreferenceManager::GetInstance().RemovePreference(modelName);
}

void ModelFileManager::SubmitRetriggerCompile()
{
    const std::vector<std::string> convergedModels = ModelStatusManager::GetInstance().GetConvergedCompileModels();
    std::vector<std::string> submitted;
    for (const auto &modelName : convergedModels) {
        ModelConfig modelConfig;
        if (!BuildRetriggerCompileConfig(modelName, modelConfig)) {
            continue;
        }
        // 预置 COMPILING：保活 SA、拒绝并发下载、屏蔽注册回调的失败误报
        int32_t ret = ModelStatusManager::GetInstance().SetModelStatus(modelName, ModelStatus::COMPILING);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Set COMPILING for retrigger failed: %{public}s, ret=%{public}d", modelName.c_str(), ret);
            continue;
        }
        submitted.push_back(modelName);
    }
    if (submitted.empty()) {
        return;
    }
    auto task = [](const std::string &) {
        ModelFileManager::GetInstance().RetriggerPendingCompile();
    };
    if (MMSTimer::GetInstance().StartTimer(RETRIGGER_COMPILE, SHORT_TIME, task) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        // 投递失败：回退终态，避免 COMPILING 常驻导致 SA 无法卸载
        MMS_LOGE("Submit retrigger compile task failed");
        for (const auto &modelName : submitted) {
            (void)ModelStatusManager::GetInstance().SetModelStatus(modelName, ModelStatus::UNDOWNLOADED);
        }
    }
}

void ModelFileManager::InitInstallSizeStore()
{
    int32_t ret = ModelInstallSizeStore::GetInstance().Init();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        // 初始化失败不中断 SA 启动：安装大小查询退化为返回 0，下次启动再试
        MMS_LOGE("Init model install size store failed, ret=%{public}d, skip startup refresh", ret);
        return;
    }
    // Backfill install sizes asynchronously so getModelList never touches disk.
    auto task = [](const std::string &) {
        ModelFileManager::GetInstance().RefreshInstallSizeOnStartup();
    };
    if (MMSTimer::GetInstance().StartTimer(STARTUP_REFRESH, SHORT_TIME, task) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Submit startup refresh task failed");
    }
}

void ModelFileManager::RefreshInstallSizeOnStartup()
{
    std::vector<ModelConfig> otaConfigs;
    ModelConfigManager::GetInstance().GetOtaModelConfigs(otaConfigs);
    for (const auto &config : otaConfigs) {
        if (config.romInstall || config.updateType != UpdateType::PLUGIN) {
            continue;
        }
        // Skip the directory scan when a record already exists; only a model that
        // is installed but has no record yet is (re)measured and written back.
        uint64_t storedSize = 0;
        bool hasRecord = false;
        int32_t sizeRet = ModelInstallSizeStore::GetInstance().GetInstallSize(config.modelName, storedSize,
            hasRecord);
        if (sizeRet != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Read install size for %{public}s failed, ret=%{public}d",
                config.modelName.c_str(), sizeRet);
            continue;
        }
        if (hasRecord) {
            continue;
        }
        std::string installDir = ModelConfigManager::GetInstallModelDir(config);
        if (installDir.empty() || !FileUtils::IsExistPath(installDir)) {
            continue;
        }
        uint64_t installSize = FileUtils::GetModelDirSize(installDir);
        int32_t ret = ModelInstallSizeStore::GetInstance().SetInstallSize(config.modelName, installSize);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Refresh install size for %{public}s failed, ret=%{public}d",
                config.modelName.c_str(), ret);
        }
    }
}

void ModelFileManager::CheckAllModelsNeedUpdate()
{
    // Version comparison hits the update service, so run it once asynchronously
    // after SA startup instead of on the getModelList query path.
    auto task = [](const std::string &) {
        std::vector<ModelConfig> otaConfigs;
        ModelConfigManager::GetInstance().GetOtaModelConfigs(otaConfigs);
        for (const auto &config : otaConfigs) {
            if (config.romInstall || config.updateType != UpdateType::PLUGIN) {
                continue;
            }
            ModelDownloadInfo info;
            int32_t ret = ModelFileManager::GetInstance().GetInstallModelInfo(config.modelName, info);
            if (ret != static_cast<int32_t>(MMSError::E_OK)) {
                continue;
            }
            bool needUpdate = false;
            ret = ModelFileManager::GetInstance().CheckModelNeedUpdate(info, needUpdate);
            if (ret != static_cast<int32_t>(MMSError::E_OK)) {
                // 检测失败（如开机无网络）不覆盖状态：跳过同步，保留已持久化的 NEED_UPDATE，
                // 待下次启动或网络恢复后的检测再收敛
                MMS_LOGW("Refresh update status for %{public}s failed, ret=%{public}d, skip sync",
                    config.modelName.c_str(), ret);
                continue;
            }
            ModelFileManager::GetInstance().SyncModelUpdateStatus(config.modelName, needUpdate);
        }
    };
    if (MMSTimer::GetInstance().StartTimer(CHECK_ALL_MODELS_UPDATE, SHORT_TIME, task) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Submit check all models need update task failed");
    }
}

bool ModelFileManager::BuildRetriggerCompileConfig(const std::string &modelName, ModelConfig &modelConfig)
{
    ModelConfig romConfig;
    if (!ModelConfigManager::GetInstance().IsModelSupported(modelName, romConfig) || !NeedsCompile(romConfig)) {
        return false;
    }
    // 编译期不再预落盘 OTA 条目：优先从 otaPath 下 mtime 最新的版本目录反推版本（.om 实际在场的版本），
    // OTA 安装条目仅作目录缺失时的兜底（其版本可能为旧版本，此时目录侧已无从编译）
    std::string version;
    ModelConfig otaConfig;
    const bool hasOtaRecord = ModelConfigManager::GetInstance().GetOtaModelConfig(modelName, otaConfig) &&
        !otaConfig.modelVersionCode.empty();
    if (!ResolveLatestVersionFromInstallDir(romConfig, version)) {
        if (!hasOtaRecord) {
            MMS_LOGW("Retrigger compile: no resolvable version for %{public}s", modelName.c_str());
            return false;
        }
        version = otaConfig.modelVersionCode;
    }
    modelConfig = romConfig;
    modelConfig.modelVersionCode = version;
    // 目录反推时下载请求的 enable 未持久化，取 ROM 白名单声明；OTA 兜底沿用记录值
    modelConfig.modelEnable = (version == otaConfig.modelVersionCode && hasOtaRecord)
        ? otaConfig.modelEnable : romConfig.modelEnable;
    return true;
}

bool ModelFileManager::ResolveLatestVersionFromInstallDir(const ModelConfig &romConfig, std::string &version)
{
    return ModelConfigManager::ResolveLatestVersionFromInstallDir(romConfig, version);
}

void ModelFileManager::RetriggerPendingCompile()
{
    // 编译可能持续数分钟，不持锁：共享状态访问由下游各自加锁
    const std::vector<std::string> convergedModels = ModelStatusManager::GetInstance().GetConvergedCompileModels();
    for (const auto &modelName : convergedModels) {
        RetriggerCompileModel(modelName);
    }
}

void ModelFileManager::RetriggerCompileModel(const std::string &modelName)
{
    ModelConfig modelConfig;
    if (!BuildRetriggerCompileConfig(modelName, modelConfig)) {
        return;
    }
    MMS_LOGI("SA restart: retrigger compile for %{public}s", modelName.c_str());
    ModelDownloadInfo info(modelName);
    info.SetVersion(modelConfig.modelVersionCode)
        .SetStatus(ModelStatus::READY)
        .SetIsEnabled(modelConfig.modelEnable);
    std::string srcPath;
    std::string outputPath;
    int32_t compileRet = TryCompileModel(info, modelConfig, srcPath, outputPath);
    if (compileRet != static_cast<int32_t>(MMSError::E_OK)) {
        // 重编译仍失败：不重复编译，已注册回调立即补发，未注册由注册时补发
        MMS_LOGI("Retrigger compile not completed for %{public}s, ret=%{public}d",
                  modelConfig.modelName.c_str(), compileRet);
        NotifyRetriggerFailed(modelName, modelConfig);
        return;
    }
    int32_t ret = FinalizeCompileResult(info, modelConfig, srcPath, outputPath);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        // 置 READY/落盘失败：按 INSTALL_FAILED 终局，业务重试经 Resume 重下重装
        MMS_LOGE("Finalize compile result failed for %{public}s, ret=%{public}d",
            modelConfig.modelName.c_str(), ret);
        (void)ModelStatusManager::GetInstance().SetModelStatus(modelConfig.modelName,
            ModelStatus::INSTALL_FAILED);
        return;
    }
    // 重编译成功后重新记录安装目录大小：重编译可能改变目录体积（源文件删除/产物生成），
    // 使 getModelList 读到最新值；失败只打日志
    RecordInstallSize(info);
}

void ModelFileManager::NotifyRetriggerFailed(const std::string &modelName, const ModelConfig &modelConfig)
{
    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        if (callbacks_.find(modelName) == callbacks_.end()) {
            return;
        }
    }
    ModelDownloadInfo info(modelName);
    info.SetVersion(modelConfig.modelVersionCode)
        .SetStatus(ModelStatus::INSTALL_FAILED)
        .SetIsEnabled(modelConfig.modelEnable);
    NotifyDownloadStatusToBusiness(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED), info);
}

void ModelFileManager::DeleteUnusedModel()
{
    std::vector<ModelConfig> unusedModels;
    std::error_code ec;
    auto dirIter = std::filesystem::directory_iterator(MMS_OTA_MODEL_PATH, ec);
    if (ec) {
        MMS_LOGE("Failed to read models directory");
        return;
    }
    for (const auto &entry : dirIter) {
        // The HTTPS download path stages "<modelName>.zip" files directly
        // under models/. They are temporary packages, never model directories,
        // so skip both regular files and anything ending with .zip.
        if (!entry.is_directory() || entry.path().extension() == ".zip") {
            continue;
        }
        std::string modelName = entry.path().filename().string();
        ModelConfig romConfig;
        if (ModelConfigManager::GetInstance().IsModelSupported(modelName, romConfig)) {
            continue;
        }

        MMS_LOGI("Start delete unused model: %{public}s", modelName.c_str());
        ModelConfig delConfig;
        DeleteSingleUnusedModel(entry, delConfig);
        romConfig.modelName = modelName;
        unusedModels.push_back(romConfig);
    }

    if (unusedModels.empty()) {
        MMS_LOGI("No unused model to delete");
        return;
    }
    // Remove unused models from config
    int32_t ret = ModelConfigManager::GetInstance().FlushModelConfig(unusedModels, false);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Flush model config failed");
        return;
    }
    MMS_LOGI("Delete unused model success");
}

void ModelFileManager::WarnMissingModelFiles(const ModelConfig &modelConfig, const std::string &installDir)
{
    for (const auto &modelFile : modelConfig.modelFiles) {
        std::string filePath = FileUtils::NormalizePath(installDir + "/" + modelFile);
        if (!FileUtils::IsExistPath(filePath)) {
            MMS_LOGW("Model file missing under install dir, keep ota record, model: %{public}s",
                modelConfig.modelName.c_str());
        }
    }
}

bool ModelFileManager::HasSiblingVersionDir(const ModelConfig &modelConfig)
{
    std::error_code iterEc;
    auto dirIter = std::filesystem::directory_iterator(modelConfig.otaPath, iterEc);
    if (iterEc) {
        return false;
    }
    for (const auto &entry : dirIter) {
        std::error_code entryEc;
        if (entry.is_directory(entryEc) && !entryEc) {
            return true;
        }
    }
    return false;
}

bool ModelFileManager::IsStaleOtaRecord(const ModelConfig &modelConfig)
{
    std::string installDir = ModelConfigManager::GetInstallModelDir(modelConfig);
    if (installDir.empty()) {
        // ROM preinstalled models live on the read-only system partition, never reconciled
        return false;
    }
    ModelStatus status = ModelStatusManager::GetInstance().GetModelStatus(modelConfig.modelName);
    if (status == ModelStatus::INSTALLING || status == ModelStatus::COPYING ||
        status == ModelStatus::COPY_FAILED || status == ModelStatus::INSTALL_FAILED) {
        // partial install state: the dir layout may still be settling, keep the record
        return false;
    }
    if (FileUtils::IsExistPath(installDir)) {
        // dir present: report missing declared files but keep the record (conservative,
        // clearing it would trigger a full re-download on partial damage)
        WarnMissingModelFiles(modelConfig, installDir);
        return false;
    }
    if (HasSiblingVersionDir(modelConfig)) {
        // another version dir still exists under models/<name>/: ambiguous state, keep the record
        MMS_LOGW("Install dir missing but sibling version dir exists, keep ota record, model: %{public}s",
            modelConfig.modelName.c_str());
        return false;
    }
    MMS_LOGW("Ota record stale, model dir missing, clean record, model: %{public}s",
        modelConfig.modelName.c_str());
    return true;
}

void ModelFileManager::CleanStaleOtaRecords()
{
    std::vector<ModelConfig> otaConfigs;
    ModelConfigManager::GetInstance().GetOtaModelConfigs(otaConfigs);
    if (otaConfigs.empty()) {
        return;
    }
    std::vector<ModelConfig> staleRecords;
    for (const auto &modelConfig : otaConfigs) {
        if (IsStaleOtaRecord(modelConfig)) {
            staleRecords.push_back(modelConfig);
        }
    }
    if (staleRecords.empty()) {
        MMS_LOGI("No stale ota record to clean");
        return;
    }
    int32_t ret = ModelConfigManager::GetInstance().FlushModelConfig(staleRecords, false);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        // keep everything as-is, the reconciliation is idempotent and retries on next startup
        MMS_LOGE("Flush stale ota records failed, ret=%{public}d", ret);
        return;
    }
    for (const auto &modelConfig : staleRecords) {
        (void)ModelStatusManager::GetInstance().SetModelStatus(modelConfig.modelName, ModelStatus::UNDOWNLOADED);
        // 目录已确认不存在，同步清除安装大小记录：失败只打告警
        int32_t sizeRet = ModelInstallSizeStore::GetInstance().RemoveInstallSize(modelConfig.modelName);
        if (sizeRet != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Remove install size for stale record: %{public}s failed, ret=%{public}d",
                modelConfig.modelName.c_str(), sizeRet);
        }
    }
    MMS_LOGI("Clean stale ota records success, count: %{public}zu", staleRecords.size());
}

void ModelFileManager::RebuildModelLockFiles()
{
    // Scan models/<modelName>/<modelVersion>/ and create the .lock file inside
    // every version dir where it is missing (BR-9: the aging scan flocks
    // <installDir>/.lock before deleting; the file must pre-exist).
    std::error_code ec;
    auto nameIter = std::filesystem::directory_iterator(MMS_OTA_MODEL_PATH, ec);
    if (ec) {
        MMS_LOGE("Failed to read models directory");
        return;
    }
    for (const auto &nameEntry : nameIter) {
        std::error_code nameEc;
        if (!nameEntry.is_directory(nameEc) || nameEc) {
            continue;
        }
        std::string modelName = nameEntry.path().filename().string();
        std::error_code verEc;
        auto verIter = std::filesystem::directory_iterator(nameEntry.path(), verEc);
        if (verEc) {
            continue;
        }
        for (const auto &verEntry : verIter) {
            std::error_code entryEc;
            if (!verEntry.is_directory(entryEc) || entryEc) {
                continue;
            }
            std::string modelVersion = verEntry.path().filename().string();
            std::string versionDir = FileUtils::NormalizePath(verEntry.path().string() + "/");
            int32_t lockRet = ModelLockGuard::CreateLockFile(versionDir);
            if (lockRet != static_cast<int32_t>(MMSError::E_OK)) {
                // per-dir failure only logs, the startup scan continues
                MMS_LOGW("Rebuild lock file for model %{public}s version %{public}s failed, ret=%{public}d",
                    modelName.c_str(), modelVersion.c_str(), lockRet);
            }
        }
    }
}

void ModelFileManager::InitAllModelUpdateStatus()
{
    std::vector<ModelConfig> modelConfigs;
    ModelConfigManager::GetInstance().GetAllModelConfig(modelConfigs);
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    for (auto config : modelConfigs) {
        modelNewVersions_[config.modelName] = "";
    }
}

int32_t ModelFileManager::FlushModelInfoToConfig(const ModelDownloadInfo &modelInfo)
{
    ModelConfig modelConfig;
    int32_t ret = ModelConfigManager::GetInstance().GetInstallModelConfig(modelInfo.GetName(), modelConfig);
    if (ret == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)) {
        MMS_LOGE("Not find install model info");
        return ret;
    }
    return FlushModelInfoToConfig(modelInfo, modelConfig);
}

int32_t ModelFileManager::FlushModelInfoToConfig(const ModelDownloadInfo &modelInfo, ModelConfig modelConfig)
{
    MMS_LOGI("ModelFileManager::FlushModelInfoToConfig, model = %{public}s, modelInfo.GetVersion() = %{public}s",
              modelInfo.GetName().c_str(), modelInfo.GetVersion().c_str());
    // 不访问 ModelFileManager 成员，落盘串行化由 ModelConfigManager 自身锁保证
    modelConfig.modelVersionCode = modelInfo.GetVersion();
    modelConfig.modelEnable = modelInfo.IsEnable();
    // modelId is owned by the ROM model list; entries parsed from a legacy
    // model_ota_config.json have an empty modelId, so backfill it from the ROM
    // config on every flush.
    ModelConfig romConfig;
    if (ModelConfigManager::GetInstance().IsModelSupported(modelInfo.GetName(), romConfig) &&
        !romConfig.modelId.empty()) {
        modelConfig.modelId = romConfig.modelId;
    }

    std::vector<ModelConfig> models;
    models.push_back(modelConfig);
    int32_t ret = ModelConfigManager::GetInstance().FlushModelConfig(models, true);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Flush model config failed");
        return ret;
    }
    // BR-9: create the .lock file in the freshly installed model dir so the
    // aging scan can always flock before deleting; failure only logs, the
    // SA-startup backfill (RebuildModelLockFiles) retries on next launch
    std::string installDir = ModelConfigManager::GetInstallModelDir(modelConfig);
    if (!installDir.empty()) {
        int32_t lockRet = ModelLockGuard::CreateLockFile(installDir);
        if (lockRet != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Create lock file for model %{public}s version %{public}s failed, ret=%{public}d",
                modelInfo.GetName().c_str(), modelInfo.GetVersion().c_str(), lockRet);
        }
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::CheckModelInfoAndState(const ModelDownloadInfo &info, ModelStatus &currentStatus,
                                                 ModelConfig &romConfig)
{
    if (!ModelConfigManager::GetInstance().IsModelSupported(info.GetName(), romConfig)) {
        MMS_LOGE("Model not support");
        return static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT);
    }

    currentStatus = ModelStatusManager::GetInstance().GetModelStatus(info.GetName());
    if (currentStatus == ModelStatus::UNKNOWN) {
        MMS_LOGE("Model status is unkown");
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INVALID_STATUS);
    }
    if (currentStatus == ModelStatus::INSTALLING || currentStatus == ModelStatus::COPYING ||
        currentStatus == ModelStatus::COMPILING || currentStatus == ModelStatus::DELETING) {
        MMS_LOGE("Model is copying, installing, compiling or deleting, not allow operate");
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INVALID_STATUS);
    }

    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::CheckDownloadParam(const ModelDownloadInfo &info)
{
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::GetCloudRomDownloadPath(const std::string &modelName, std::string &downloadPath)
{
    std::string productVersion = OHOS::system::GetParameter(PRODUCT_VERSION_KEY, "");
    if (productVersion.empty()) {
        return static_cast<int32_t>(MMSError::MANAGE_E_CLOUD_ROM_GET_VERSION_CONFIG_FAILED);
    }
    downloadPath = FileUtils::NormalizePath(CLOUD_ROM_PATH + productVersion + "/" + modelName + "/");
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::GetInstallModelInfo(const std::string &modelName, ModelDownloadInfo &modelInfo)
{
    MMS_CHECK_RETURN_LOGE(!modelName.empty(), static_cast<int32_t>(MMSError::E_INVALID_PARAM), "ModelName is empty");

    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ModelConfig modelConfig;
    int32_t ret = ModelConfigManager::GetInstance().GetInstallModelConfig(modelName, modelConfig);
    if (ret == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)) {
        // 首装编译窗口：OTA 记录尚未落盘，按状态门禁 + mtime 版本目录合成安装态
        ModelStatus internalStatus = ModelStatusManager::GetInstance().GetModelStatus(modelName);
        if (internalStatus == ModelStatus::INSTALLING || internalStatus == ModelStatus::COMPILING ||
            internalStatus == ModelStatus::COMPILE_FAILED) {
            ret = ModelConfigManager::GetInstance().GetInstallModelConfig(
                modelName, modelConfig, InstallConfigView::INCLUDE_IN_FLIGHT);
        }
    }
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Not find install model info");

    // 查询通道口径与回调通道一致：内部编译态不向业务方暴露
    ModelStatus businessStatus =
        ToBusinessModelStatus(ModelStatusManager::GetInstance().GetModelStatus(modelConfig.modelName));
    modelInfo.SetName(modelConfig.modelName)
        .SetVersion(modelConfig.modelVersionCode)
        .SetIsEnabled(modelConfig.modelEnable)
        .SetStatus(businessStatus)
        .SetModelId(modelConfig.modelId);

    std::string path;
    if (modelConfig.romInstall) {
        path = modelConfig.romPath;
    } else {
        if (modelConfig.updateType == UpdateType::HTTPS) {
            // HTTPS only: report the install directory whose version uses
            // underscores (v<major>_<minor>_<patch>), matching extraction.
            ModelVersion version = ParseModelVersion(modelConfig.modelVersionCode);
            std::string versionDir = version.valid
                ? FormatModelVersionDir(version.major, version.minor, version.patch)
                : modelConfig.modelVersionCode;
            path = FileUtils::NormalizePath(modelConfig.otaPath + "/" + versionDir + "/");
        } else if (modelConfig.updateType == UpdateType::PLUGIN) {
            path = FileUtils::NormalizePath(modelConfig.otaPath + "/" + modelConfig.modelVersionCode + "/");
        } else {
            int32_t ret = GetCloudRomDownloadPath(modelConfig.modelName, path);
            MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Product version is empty");
        }
    }
    MMS_LOGI("[GetInstallModelInfo] model: %{public}s", modelConfig.modelName.c_str());
    modelInfo.SetPath(path);

    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::GetModelList(std::vector<ModelDownloadInfo> &modelInfos)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    modelInfos.clear();
    // Report every OTA-delivered PLUGIN model known to the configuration, not only the
    // ones already installed: a model that is configured but not yet downloaded must
    // still appear (status UNDOWNLOADED, modelSize 0). ROM preinstalled (romInstall),
    // HTTPS and CLOUD_ROM models are excluded.
    std::vector<ModelConfig> allConfigs;
    ModelConfigManager::GetInstance().GetAllModelConfig(allConfigs);
    for (const auto &config : allConfigs) {
        if (config.romInstall || config.updateType != UpdateType::PLUGIN) {
            continue;
        }
        ModelDownloadInfo info;
        int32_t ret = GetInstallModelInfo(config.modelName, info);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            // Not installed yet (MANAGE_E_MODEL_NOT_PRE_INSTALL and similar): synthesize an
            // UNDOWNLOADED entry from the configuration so the caller sees the full set.
            MMS_LOGI("Get model infos: %{public}s not installed, report UNDOWNLOADED", config.modelName.c_str());
            info.SetName(config.modelName)
                .SetVersion(config.modelVersionCode)
                .SetIsEnabled(config.modelEnable)
                .SetStatus(ToBusinessModelStatus(
                    ModelStatusManager::GetInstance().GetModelStatus(config.modelName)))
                .SetPath(FileUtils::NormalizePath(config.otaPath + "/" + config.modelVersionCode + "/"));
        }
        info.SetModelId(config.modelId);

        // Read the cached size only: getModelList must stay fast and must not scan
        // the model directory. The size is refreshed asynchronously at SA startup.
        uint64_t installSize = 0;
        bool hasRecord = false;
        int32_t sizeRet = ModelInstallSizeStore::GetInstance().GetInstallSize(config.modelName, installSize,
            hasRecord);
        if (sizeRet != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Read install size for %{public}s failed, ret=%{public}d", config.modelName.c_str(), sizeRet);
            installSize = 0;
        }
        if (!hasRecord) {
            // Not refreshed yet: report 0 until the startup async task fills the store.
            installSize = 0;
        }
        if (info.GetStatus() == ModelStatus::UNDOWNLOADED) {
            // 未下载模型强制返回 0：即使缓存/存储中还残留旧值（例如清理后未同步），
            // 未安装模型也不得上报体积
            installSize = 0;
        }
        info.SetModelSize(installSize);
        modelInfos.push_back(info);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::CleanModel(const ModelDownloadInfo &modelInfo)
{
    const std::string &modelName = modelInfo.GetName();
    MMS_CHECK_RETURN_LOGE(!modelName.empty(), static_cast<int32_t>(MMSError::E_INVALID_PARAM), "ModelName is empty");
    MMS_CHECK_RETURN_LOGE(modelName.size() <= ModelTelemetryManager::MAX_MODEL_NAME_LENGTH,
        static_cast<int32_t>(MMSError::E_INVALID_PARAM), "ModelName is too long");

    // 检视意见：CleanModel 不再全流程持有 mutex_。删除（慢磁盘 I/O）期间释放锁，
    // 避免阻塞 getModelList 查询与 CheckModelNeedUpdate 更新检测；仅在「校验配置/状态
    // + 解析目录 + 取目录互斥锁」的短临界区内持锁。删除期间的并发安全由目录锁
    // （ModelLockGuard LOCK_EX）与 DELETING 状态门禁保证。
    ModelConfig modelConfig;
    std::string modelDir;
    ModelLockGuard *rawGuard = nullptr;
    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        int32_t ret = GetCleanableModelConfig(modelName, modelConfig);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            return ret;
        }
        ret = ResolveCleanModelDir(modelConfig, modelDir);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            return ret;
        }
        ret = LockModelDirForClean(modelName, modelDir, rawGuard);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            return ret;
        }
    }
    std::unique_ptr<ModelLockGuard> guard(rawGuard);

    int32_t ret = DeleteCleanedModelFiles(modelName, modelConfig, modelDir);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }

    ret = RemoveCleanedModelConfig(modelName, modelConfig);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }

    // 记录清除提前到状态收敛之前：即使后续收敛失败，安装大小与安装版本记录也已清除，
    // 避免残留旧值影响下一次安装/查询；清除安装大小记录失败只打告警
    int32_t sizeRet = ModelInstallSizeStore::GetInstance().RemoveInstallSize(modelName);
    if (sizeRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Clean model: remove install size for %{public}s failed, ret=%{public}d",
            modelName.c_str(), sizeRet);
    }
    (void)PreferenceManager::GetInstance().RemovePreference(PREF_KEY_INSTALL_VERSION_PREFIX + modelName);
    return ConvergeCleanedModelStatus(modelName);
}

int32_t ModelFileManager::GetCleanableModelConfig(const std::string &modelName, ModelConfig &modelConfig)
{
    std::vector<ModelConfig> allConfigs;
    ModelConfigManager::GetInstance().GetAllModelConfig(allConfigs);
    auto it = std::find_if(allConfigs.begin(), allConfigs.end(),
        [&modelName](const ModelConfig &config) { return config.modelName == modelName; });
    if (it == allConfigs.end() || it->romInstall) {
        MMS_LOGE("Clean model: %{public}s is not an OTA-managed model", modelName.c_str());
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND);
    }
    modelConfig = *it;

    // 检视意见：由「可清理状态白名单」改为「不可清理状态黑名单」——只枚举明确不允许
    // 清理的状态并拒绝，其余状态（含未来新增状态）默认允许，避免白名单遗漏导致清理
    // 入口被永久拒绝（spec EB-6：不允许删除的状态返回 E_INVALID_STATE）
    ModelStatus currentStatus = ModelStatusManager::GetInstance().GetModelStatus(modelName);
    switch (currentStatus) {
        case ModelStatus::UNKNOWN:
        case ModelStatus::UNDOWNLOADED:
        case ModelStatus::DOWNLOADING:
        case ModelStatus::DOWNLOAD_FAILED:
        case ModelStatus::DOWNLOAD_PAUSED:
        case ModelStatus::COPYING:
        case ModelStatus::INSTALLING:
        case ModelStatus::WAITING_AUTH:
        case ModelStatus::COMPILING:
            MMS_LOGE("Clean model: %{public}s in non-cleanable status %{public}d", modelName.c_str(),
                static_cast<int32_t>(currentStatus));
            return static_cast<int32_t>(MMSError::E_INVALID_STATE);
        default:
            return static_cast<int32_t>(MMSError::E_OK);
    }
}

int32_t ModelFileManager::ResolveCleanModelDir(const ModelConfig &modelConfig, std::string &modelDir)
{
    if (modelConfig.updateType == UpdateType::HTTPS) {
        ModelVersion version = ParseModelVersion(modelConfig.modelVersionCode);
        std::string versionDir = version.valid
            ? FormatModelVersionDir(version.major, version.minor, version.patch)
            : modelConfig.modelVersionCode;
        modelDir = FileUtils::NormalizePath(modelConfig.otaPath + "/" + versionDir + "/");
    } else {
        modelDir = ModelConfigManager::GetInstallModelDir(modelConfig);
    }
    if (modelDir.empty()) {
        MMS_LOGE("Clean model: install dir is empty for %{public}s", modelConfig.modelName.c_str());
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::LockModelDirForClean(const std::string &modelName, const std::string &modelDir,
                                               ModelLockGuard *&guard)
{
    guard = nullptr;
    if (!FileUtils::IsExistPath(modelDir)) {
        // The install dir is already gone (for example a previous clean deleted it
        // but config/status convergence failed afterwards). Skip locking and
        // converge config/status so DELETE_FAILED can still reach UNDOWNLOADED.
        MMS_LOGW("Clean model: %{public}s dir already gone, converge config/status", modelName.c_str());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    int32_t ret = ModelLockGuard::TryLock(modelDir, guard);
    if (ret == static_cast<int32_t>(MMSError::MANAGE_E_BUSY)) {
        // Loaded/running models hold a shared lock on the directory.
        MMS_LOGW("Clean model: %{public}s is in use", modelName.c_str());
        return static_cast<int32_t>(MMSError::E_MODEL_IN_USE);
    }
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Clean model: lock %{public}s failed, ret=%{public}d", modelName.c_str(), ret);
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::DeleteCleanedModelFiles(const std::string &modelName, const ModelConfig &modelConfig,
                                                  const std::string &modelDir)
{
    int32_t statusRet = ModelStatusManager::GetInstance().SetModelStatus(modelName, ModelStatus::DELETING);
    if (statusRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Clean model: set DELETING for %{public}s failed, ret=%{public}d", modelName.c_str(), statusRet);
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    if (!FileUtils::IsExistPath(modelDir)) {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    uint64_t dirSize = FileUtils::GetModelDirSize(modelDir);
    if (!FileUtils::DeleteDir(modelDir)) {
        MMS_LOGE("Clean model: delete dir for %{public}s failed", modelName.c_str());
        (void)ModelStatusManager::GetInstance().SetModelStatus(modelName, ModelStatus::DELETE_FAILED);
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    MMS_LOGI("Clean model: %{public}s dir deleted", modelName.c_str());

    int32_t telemetryRet = ModelTelemetryManager::GetInstance().RecordDelete(modelName, modelConfig, dirSize);
    if (telemetryRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Record delete telemetry for %{public}s failed, ret=%{public}d", modelName.c_str(), telemetryRet);
    }
    RemoveModelRootSafely(modelName, modelConfig);
    return static_cast<int32_t>(MMSError::E_OK);
}

void ModelFileManager::RemoveModelRootSafely(const std::string &modelName, const ModelConfig &modelConfig)
{
    // Delete the whole model root (models/<modelName>/) directly, so residual
    // version directories left by interrupted installs are reclaimed as well.
    if (modelConfig.updateType != UpdateType::PLUGIN || modelConfig.otaPath.empty()) {
        return;
    }
    // 保护：otaPath 必须以 /<modelName> 结尾才允许删除，防止畸形路径误删 models 根目录。
    // 先去掉尾部斜杠再比对（otaPath 可能是 ".../models/<modelName>/" 或 ".../models/<modelName>"）
    std::string basePath = modelConfig.otaPath;
    while (basePath.size() > 1 && basePath.back() == '/') {
        basePath.pop_back();
    }
    std::string nameSuffix = "/" + modelName;
    if (basePath.size() <= nameSuffix.size() ||
        basePath.compare(basePath.size() - nameSuffix.size(), nameSuffix.size(), nameSuffix) != 0) {
        MMS_LOGW("Clean model: refuse to remove model root for %{public}s, otaPath does not end with /<modelName>",
            modelName.c_str());
        return;
    }
    if (!FileUtils::DeleteDir(modelConfig.otaPath)) {
        MMS_LOGW("Clean model: remove model root for %{public}s failed", modelName.c_str());
    }
}

int32_t ModelFileManager::RemoveCleanedModelConfig(const std::string &modelName, const ModelConfig &modelConfig)
{
    // Remove the model entry from model_ota_config.json outright instead of only
    // updating its status to UNDOWNLOADED.
    std::vector<ModelConfig> removedConfigs = { modelConfig };
    int32_t flushRet = ModelConfigManager::GetInstance().FlushModelConfig(removedConfigs, false);
    if (flushRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Clean model: flush config for %{public}s failed, ret=%{public}d", modelName.c_str(), flushRet);
        (void)ModelStatusManager::GetInstance().SetModelStatus(modelName, ModelStatus::DELETE_FAILED);
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    ModelConfig verifyConfig;
    if (ModelConfigManager::GetInstance().GetOtaModelConfig(modelName, verifyConfig)) {
        MMS_LOGE("Clean model: config entry for %{public}s still exists after flush", modelName.c_str());
        (void)ModelStatusManager::GetInstance().SetModelStatus(modelName, ModelStatus::DELETE_FAILED);
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    MMS_LOGI("Clean model: config entry for %{public}s removed", modelName.c_str());
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::ConvergeCleanedModelStatus(const std::string &modelName)
{
    // The OTA entry is gone; converge the deployment status so a later download
    // starts from a clean UNDOWNLOADED baseline. Install-size / install-version
    // records are cleared earlier in CleanModel (before this convergence), so a
    // convergence failure never leaves stale size records behind.
    int32_t finalStatusRet = ModelStatusManager::GetInstance().SetModelStatus(modelName, ModelStatus::UNDOWNLOADED);
    if (finalStatusRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Clean model: set UNDOWNLOADED for %{public}s failed, ret=%{public}d",
            modelName.c_str(), finalStatusRet);
        (void)ModelStatusManager::GetInstance().SetModelStatus(modelName, ModelStatus::DELETE_FAILED);
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::CheckModelNeedUpdate(ModelDownloadInfo &info, bool &needUpdate)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    needUpdate = false;
    ModelConfig romConfig;
    std::string modelName = info.GetName();
    if (!ModelConfigManager::GetInstance().IsModelSupported(modelName, romConfig)) {
        MMS_LOGE("Model not support");
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND);
    }
    return CheckModelNeedUpdateWithConfig(romConfig, info, needUpdate);
}

int32_t ModelFileManager::CheckModelNeedUpdateWithConfig(ModelConfig &romConfig, ModelDownloadInfo &info,
    bool &needUpdate)
{
    needUpdate = false;
    std::string modelName = info.GetName();
    ModelConfig modelConfig;
    int32_t ret = ModelConfigManager::GetInstance().GetInstallModelConfig(modelName, modelConfig);
    MMS_CHECK_RETURN_LOGE(ret != static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND), ret,
                           "Model not support");

    // Check the current network against the download network carried by
    // romConfig (model json config, or the caller-supplied auth result).
    // HTTPS availability is enforced by the download manager (WiFi-only).
    if (modelConfig.updateType != UpdateType::HTTPS) {
        ret = CommonUtils::CheckNetworkState(romConfig.network);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGE("Network not available for model: %{public}s, ret=%{public}d", modelName.c_str(), ret);
            return ret;
        }
    }
    MMS_LOGI("Install model version :%{public}s", modelConfig.modelVersionCode.c_str());
    if (modelConfig.updateType == UpdateType::PLUGIN) {
        ret = CheckPluginUpdateNeeded(modelConfig, info, needUpdate);
    } else if (modelConfig.updateType == UpdateType::HTTPS) {
        needUpdate = CheckHttpsUpdateNeeded(modelConfig, info);
        ret = static_cast<int32_t>(MMSError::E_OK);
    } else {
        ret = CheckCloudRomUpdateNeeded(modelConfig, info, needUpdate);
    }
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Check model need update failed, model: %{public}s, ret=%{public}d", modelName.c_str(), ret);
        return ret;
    }

    // 状态同步（SyncModelUpdateStatus）已移到 SA 启动时的 CheckAllModelsNeedUpdate 任务：
    // 这里只做检测，不直接修改本地状态；检测失败时由调用方决定是否同步
    modelSizes_[modelName] = info.GetModelSize();
    return static_cast<int32_t>(MMSError::E_OK);
}

void ModelFileManager::SyncModelUpdateStatus(const std::string &modelName, bool needUpdate)
{
    ModelStatus currentStatus = ModelStatusManager::GetInstance().GetModelStatus(modelName);
    ModelStatus targetStatus;
    if (needUpdate) {
        // Only an installed and usable model can be marked as pending update;
        // failed/paused/not-installed states keep their own meaning.
        if (currentStatus != ModelStatus::READY) {
            return;
        }
        targetStatus = ModelStatus::NEED_UPDATE;
    } else {
        if (currentStatus != ModelStatus::NEED_UPDATE) {
            return;
        }
        targetStatus = ModelStatus::READY;
    }
    int32_t ret = ModelStatusManager::GetInstance().SetModelStatus(modelName, targetStatus);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Sync model %{public}s status to %{public}d failed, ret=%{public}d",
            modelName.c_str(), static_cast<int32_t>(targetStatus), ret);
    }
}

bool ModelFileManager::CheckHttpsUpdateNeeded(const ModelConfig &modelConfig, ModelDownloadInfo &info)
{
    modelNewVersions_[info.GetName()] = "";
    int32_t ret = ModelDownloadManager::GetInstance().GetModelUpdateInfo(modelConfig, info);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Check HTTPS model need update failed");
        return false;
    }
    if (info.GetStatus() == ModelStatus::NEED_UPDATE) {
        MMS_LOGI("HTTPS model need update, target: %{public}s", info.GetVersion().c_str());
        modelNewVersions_[info.GetName()] = info.GetVersion();
        return true;
    }
    return false;
}

int32_t ModelFileManager::CheckPluginUpdateNeeded(const ModelConfig &modelConfig, ModelDownloadInfo &info,
    bool &needUpdate)
{
    needUpdate = false;
    int32_t ret = ModelDownloadManager::GetInstance().GetModelUpdateInfo(modelConfig, info);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Check Plugin model need update failed");
        return ret;
    }

    modelNewVersions_[info.GetName()] = "";

    if (info.GetStatus() == ModelStatus::NEED_UPDATE) {
        MMS_LOGI("Plugin model need update, new version: %{public}s", info.GetVersion().c_str());
        modelNewVersions_[info.GetName()] = info.GetVersion();
        needUpdate = true;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::CheckCloudRomUpdateNeeded(const ModelConfig &modelConfig, ModelDownloadInfo &info,
    bool &needUpdate)
{
    MMS_LOGI("Check CloudRom model need update, model: %{public}s", info.GetName().c_str());
    needUpdate = false;
    modelNewVersions_[info.GetName()] = "";
    int32_t ret = ModelDownloadManager::GetInstance().GetUpdateInfo(modelConfig, info);

    // READY状态就不需要更新了
    if (info.GetStatus() == ModelStatus::READY) {
        MMS_LOGI("CloudROM model %{public}s already downloaded, skip download", info.GetName().c_str());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    // INSTALLING状态也不需要更新了
    if (info.GetStatus() == ModelStatus::INSTALLING) {
        MMS_LOGI("CloudROM model %{public}s is INSTALLING", info.GetName().c_str());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    // DOWNLOADING 状态需要注册回调
    if (info.GetStatus() == ModelStatus::DOWNLOADING) {
        MMS_LOGI("CloudROM model %{public}s is DOWNLOADING, register callback", info.GetName().c_str());
        ret = ModelDownloadManager::GetInstance().EnsureDownloadCallback(modelConfig);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Register CloudRom download callback failed, ret=%{public}d", ret);
        }
        needUpdate = true;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Check CloudRom model need update failed, ret=%{public}d", ret);
        return ret;
    }
    // 没有新版本
    if (info.GetStatus() != ModelStatus::NEED_UPDATE) {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    // 其他CloudROM状态均需要更新
    MMS_LOGI("HOTA Model need update, new version: %{public}s, modelStatus: %{public}d",
        info.GetVersion().c_str(), info.GetStatus());
    modelNewVersions_[info.GetName()] = info.GetVersion();
    needUpdate = true;
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::DownloadModel(const ModelDownloadInfo &info)
{
    return DownloadModelInner(info, false, IPCSkeleton::GetCallingPid(), IPCSkeleton::GetCallingTokenID());
}

int32_t ModelFileManager::DownloadByCaller(const ModelDownloadInfo &info, int32_t callerPid, uint32_t callerTokenId)
{
    return DownloadModelInner(info, false, callerPid, callerTokenId);
}

int32_t ModelFileManager::DownloadByAuth(const ModelDownloadInfo &info, DownloadAuthResult authResult)
{
    // Validate the model name before branching so both a denial and an
    // authorization reject the same invalid input with E_INVALID_PARAM: an empty
    // name would otherwise reach RemoveAuthFile as "//.auth", and a name
    // containing '/' or '\0' would make RemoveAuthFile fail and have its error
    // swallowed as a denial.
    if (info.GetName().empty() || info.GetName().find('/') != std::string::npos ||
        info.GetName().find('\0') != std::string::npos) {
        MMS_LOGE("DownloadByAuth failed: invalid model name");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    // The result comes from the integrating business's own dialog, so there is
    // no pending request in ModelAuthManager and nothing is reported back for
    // an agreement: the business already knows the result it passed in.
    if (authResult != DownloadAuthResult::AUTHORIZED && authResult != DownloadAuthResult::AUTHORIZED_WLAN) {
        // DENIED, and any value outside the enum, is handled as a denial:
        // notify the business and download nothing.
        MMS_LOGI("DownloadByAuth denied, model: %{public}s, authResult: %{public}d", info.GetName().c_str(),
            static_cast<int32_t>(authResult));
        // A denial also withdraws a consent recorded earlier (for example by a
        // previous agreement), so that a later config-driven download cannot
        // use the cellular network on that stale consent. Removing it is done
        // before the business is told, and a failed removal changes neither
        // the denial nor its notification.
        int32_t userId = MmsCommonEventManager::GetInstance().GetActiveUserId();
        int32_t removeRet = ModelAuthManager::GetInstance().RemoveAuthFile(info.GetName(), userId);
        if (removeRet != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Remove authorization failed, model: %{public}s, userId: %{public}d, ret: %{public}d",
                info.GetName().c_str(), userId, removeRet);
        }
        NotifyDownloadStatusToBusiness(static_cast<int32_t>(MMSError::MANAGE_E_USER_DENIED),
            ModelDownloadInfo(info.GetName()));
        return static_cast<int32_t>(MMSError::E_OK);
    }

    if (authResult == DownloadAuthResult::AUTHORIZED) {
        // Never persist a consent for a model the service cannot serve: an
        // unregistered name would leave an auth file and a cache entry behind,
        // and a model registered under that name later would find the stale
        // consent and skip the authorization dialog. The state, version, network
        // and disk checks still run after the consent is recorded, so a consent
        // for a supported model survives a download that cannot start right now.
        ModelConfig romConfig;
        if (!ModelConfigManager::GetInstance().IsModelSupported(info.GetName(), romConfig)) {
            MMS_LOGE("DownloadByAuth failed: model not supported, model: %{public}s", info.GetName().c_str());
            return static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT);
        }
        // Record the consent before any download check: the consent stands
        // while the SA lives, even when the download cannot start right now.
        // GrantAuthorization keeps the consent in memory only, so nothing is
        // written to disk and no write can block the download. It fails only
        // when there is no valid user, and then the download must not start:
        // without a user the cellular auth check of the running task cannot
        // be answered and the task would end up suspended.
        int32_t userId = MmsCommonEventManager::GetInstance().GetActiveUserId();
        if (!ModelAuthManager::GetInstance().GrantAuthorization(info.GetName(), userId)) {
            MMS_LOGE("Record authorization failed, model: %{public}s, userId: %{public}d", info.GetName().c_str(),
                userId);
            return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
        }
    }
    // Model state, version and network are checked synchronously, exactly like
    // the Download entry, so the caller gets the error code directly. Only the
    // download task itself runs asynchronously once every check passes.
    return DownloadModelWithAuth(info, authResult);
}

int32_t ModelFileManager::DownloadModelWithAuth(const ModelDownloadInfo &info, DownloadAuthResult authResult)
{
    // Only AUTHORIZED and AUTHORIZED_WLAN are valid here; any other value must
    // not fall through to the WLAN-only branch below and start a download on a
    // denial.
    if (authResult != DownloadAuthResult::AUTHORIZED && authResult != DownloadAuthResult::AUTHORIZED_WLAN) {
        MMS_LOGE("DownloadModelWithAuth failed: invalid authResult=%{public}d, model: %{public}s",
            static_cast<int32_t>(authResult), info.GetName().c_str());
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ModelStatus currentStatus;
    ModelConfig romConfig;
    int32_t ret = ValidateForDownload(info, currentStatus, romConfig);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Invalid model info or download state");
    // The download network is decided by the auth result only: the json config
    // value in romConfig.network is deliberately overwritten.
    NetworkType network = authResult == DownloadAuthResult::AUTHORIZED
        ? NetworkType::NETWORK_WIFI_AND_CELLULAR
        : NetworkType::NETWORK_ONLY_WIFI_AUTH;
    if (HandleDownloadingStatus(info.GetName(), currentStatus)) {
        // The model is already downloading: the registered task keeps the network
        // policy it started with unless it is updated here, so a consent that
        // narrows or widens the allowed network would otherwise be ignored while
        // the transfer keeps running on the old policy.
        ModelDownloadManager::GetInstance().ApplyNetworkPolicy(info.GetName(), network);
        return static_cast<int32_t>(MMSError::E_OK);
    }

    romConfig.network = network;
    MMS_LOGI("[DownloadModelWithAuth] authResult=%{public}d, network=%{public}d, status=%{public}d",
        static_cast<int32_t>(authResult), static_cast<int32_t>(romConfig.network),
        static_cast<int32_t>(currentStatus));
    // skipAuth: this path is itself the result of an authorization dialog (the
    // MMS dialog or the integrating business's own one), so the config-driven
    // auth dialog must never be triggered here. The caller identity is only
    // read when that dialog is requested, so the IPC caller values are
    // deliberately not passed.
    return PrepareDownloadAndStart(info, romConfig, currentStatus, true, 0, 0);
}

int32_t ModelFileManager::DownloadModelInner(const ModelDownloadInfo &info, bool skipAuth, int32_t callerPid,
    uint32_t callerTokenId)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ModelStatus currentStatus;
    ModelConfig romConfig;
    int32_t ret = ValidateForDownload(info, currentStatus, romConfig);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Invalid model info or download state");
    if (HandleDownloadingStatus(info.GetName(), currentStatus)) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    return PrepareDownloadAndStart(info, romConfig, currentStatus, skipAuth, callerPid, callerTokenId);
}

int32_t ModelFileManager::PrepareDownloadAndStart(const ModelDownloadInfo &info, ModelConfig &romConfig,
    ModelStatus currentStatus, bool skipAuth, int32_t callerPid, uint32_t callerTokenId)
{
    bool isHttpDownload = (romConfig.updateType == UpdateType::HTTPS);
    // Check the network against the download network carried by romConfig
    // before starting or resuming, so the caller receives the error code
    // instead of a silent queue. HTTPS availability is enforced by the
    // download manager (WiFi-only).
    if (!isHttpDownload) {
        int32_t ret = CommonUtils::CheckNetworkState(romConfig.network);
        MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
            "Network not available for model: %{public}s", info.GetName().c_str());
    }

    ModelDownloadInfo modelInfo(info.GetName());
    if (isHttpDownload) {
        FillInstalledBaseline(romConfig, info.GetName());
        int32_t ret = PrepareHttpsTarget(romConfig, info.GetName());
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            return ret;
        }
    } else {
        if (modelNewVersions_[info.GetName()].empty()) {
            bool needUpdate = false;
            int32_t ret = CheckModelNeedUpdateWithConfig(romConfig, modelInfo, needUpdate);
            MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
                "Check model update failed, ret=%{public}d", ret);
            MMS_CHECK_RETURN_LOGE(needUpdate, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NO_NEW_VERSION),
                "No new version model to download");
        }
    }

    romConfig.modelVersionCode = modelNewVersions_[info.GetName()];
    int32_t ret = ResolveDownloadPaths(romConfig, isHttpDownload);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Resolve download paths failed");

    // Reject up front when the destination has no room for the package, so the
    // caller receives the disk-space error instead of only an asynchronous
    // install failure. The check is skipped when the model size is unknown.
    ret = CheckDiskSpaceBeforeDownload(romConfig, info.GetName());
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "Insufficient disk space for model: %{public}s", info.GetName().c_str());

    ret = CheckDownloadAuth(info, romConfig, skipAuth, callerPid, callerTokenId);
    if (ret == static_cast<int32_t>(MMSError::MANAGE_E_WAITING_AUTH)) {
        // Waiting for user authorization: the request is accepted and the service
        // starts the download itself once the user authorizes. Report the waiting
        // state to the business via the download callback as notification info
        // instead of rejecting the request; return before starting the download.
        NotifyDownloadStatusToBusiness(ret, info);
        return static_cast<int32_t>(MMSError::E_OK);
    }
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Download auth check failed");

    return StartDownloadOrResume(info, romConfig, currentStatus, skipAuth);
}

int32_t ModelFileManager::ValidateForDownload(const ModelDownloadInfo &info, ModelStatus &currentStatus,
    ModelConfig &romConfig)
{
    int32_t ret = CheckModelInfoAndState(info, currentStatus, romConfig);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Invalid model info or state");
    ret = CheckDownloadParam(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Invalid model info download param");
    // enable=false only blocks NEW downloads of a model not installed yet.
    bool isHttps = (romConfig.updateType == UpdateType::HTTPS);
    if (isHttps && !romConfig.modelEnable && ParseModelVersion(romConfig.modelVersionCode).major == 0) {
        MMS_LOGE("New download forbidden, model disabled: %{public}s", info.GetName().c_str());
        return static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

bool ModelFileManager::HandleDownloadingStatus(const std::string &modelName, ModelStatus &currentStatus)
{
    if (currentStatus != ModelStatus::DOWNLOADING) {
        return false;
    }
    if (ModelDownloadManager::GetInstance().HasInFlightTask(modelName)) {
        MMS_LOGW("Model is in downloading, no need download");
        return true;
    }
    // DOWNLOADING without an in-flight task is a stale status left behind by a
    // lost terminal event (e.g. the engine-side failure arrived while no
    // session could accept it). Repair it here so a click recovers the download
    // instead of being silently swallowed until an SA restart.
    MMS_LOGW("Stale DOWNLOADING without in-flight task, model: %{public}s, repair to DOWNLOAD_FAILED",
        modelName.c_str());
    ModelStatusManager::GetInstance().SetModelStatus(modelName, ModelStatus::DOWNLOAD_FAILED);
    currentStatus = ModelStatus::DOWNLOAD_FAILED;
    return false;
}

int32_t ModelFileManager::StartDownloadOrResume(const ModelDownloadInfo &info, ModelConfig &romConfig,
    ModelStatus currentStatus, bool skipAuth)
{
    MMS_LOGI("[DownloadModel] currentStatus = %{public}d, network = %{public}d, skipAuth = %{public}d",
        currentStatus, static_cast<int32_t>(romConfig.network), skipAuth);
    int32_t ret = static_cast<int32_t>(MMSError::E_OK);
    // COMPILE_FAILED 视为可修复状态：重新下载即可重走编译；
    // DELETE_FAILED 同样可重试：清理失败后直接重新下载覆盖残留
    if (currentStatus == ModelStatus::UNDOWNLOADED || currentStatus == ModelStatus::READY ||
        currentStatus == ModelStatus::NEED_UPDATE || currentStatus == ModelStatus::COMPILE_FAILED ||
        currentStatus == ModelStatus::DELETE_FAILED) {
        ret = ModelDownloadManager::GetInstance().Download(romConfig);
        MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Download model failed");
        return static_cast<int32_t>(MMSError::E_OK);
    }
    // Resume with the network already decided by the caller (json config or
    // auth result), so it is not re-read from the json config mid-flow.
    ret = ResumeWithConfig(info, romConfig);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Resume model failed");
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::CheckDiskSpaceBeforeDownload(const ModelConfig &romConfig, const std::string &modelName)
{
    uint64_t modelSize = 0;
    auto sizeIt = modelSizes_.find(modelName);
    if (sizeIt != modelSizes_.end()) {
        modelSize = sizeIt->second;
    }
    if (modelSize == 0) {
        MMS_LOGW("Model size of %{public}s is unavailable, skip disk space pre-check", modelName.c_str());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    uint64_t requiredSpace = FileUtils::GetRequiredDiskSpace(romConfig.downloadPath, modelSize);
    if (requiredSpace == 0) {
        MMS_LOGW("Required disk space of %{public}s is unavailable, skip disk space pre-check",
            modelName.c_str());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    // The version directory is created only when the download starts, so probe the
    // nearest existing ancestor; statvfs on a missing path would report no space.
    std::string probeDir = FileUtils::GetParentPath(romConfig.downloadPath);
    while (!probeDir.empty() && !FileUtils::IsExistPath(probeDir)) {
        probeDir = FileUtils::GetParentPath(probeDir);
    }
    if (probeDir.empty()) {
        MMS_LOGW("No existing directory to probe for %{public}s, skip disk space pre-check", modelName.c_str());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    std::string probePath = FileUtils::NormalizePath(probeDir + "/" + modelName + ".zip");
    int32_t ret = FileUtils::CheckAvailDiskSpace(probePath, requiredSpace);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Insufficient disk space for model: %{public}s, required=%{public}llu", modelName.c_str(),
            static_cast<unsigned long long>(requiredSpace));
        return ret;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::CheckDownloadAuth(const ModelDownloadInfo &info, const ModelConfig &romConfig,
    bool skipAuth, int32_t callerPid, uint32_t callerTokenId)
{
    // WIFI_AND_CELLULAR mode requires auth, trigger dialog if not authorized
    if (skipAuth || romConfig.network != NetworkType::NETWORK_WIFI_AND_CELLULAR) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    int32_t currentUserId = MmsCommonEventManager::GetInstance().GetActiveUserId();
    if (ModelAuthManager::GetInstance().IsAuthorized(info.GetName(), currentUserId)) {
        MMS_LOGI("Auth already granted for %{public}s, proceed with download", info.GetName().c_str());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    int32_t authRet = ModelAuthManager::GetInstance().RequestAuthViaDialog(
        info, callerPid, modelSizes_[info.GetName()], callerTokenId);
    MMS_CHECK_RETURN_LOGE(authRet == static_cast<int32_t>(MMSError::E_OK) ||
        authRet == static_cast<int32_t>(MMSError::MANAGE_E_WAITING_AUTH), authRet,
        "Auth not yet granted for %{public}s, ret=%{public}d", info.GetName().c_str(), authRet);
    return authRet;
}

void ModelFileManager::FillInstalledBaseline(ModelConfig &romConfig, const std::string &modelName)
{
    ModelConfig installedConfig;
    int32_t installedRet =
        ModelConfigManager::GetInstance().GetInstallModelConfig(modelName, installedConfig);
    // E_OK = preinstalled model found; NOT_PRE_INSTALL = supported but not yet
    // downloaded. Both populate installedConfig.
    if (installedRet == static_cast<int32_t>(MMSError::E_OK) ||
        installedRet == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)) {
        romConfig.installedVersion = installedConfig.modelVersionCode;
    }
    if (romConfig.installedVersion.empty()) {
        romConfig.installedVersion = romConfig.modelVersionCode;
    }
}

int32_t ModelFileManager::PrepareHttpsTarget(ModelConfig &romConfig, const std::string &modelName)
{
    ModelVersion installedVer = ParseModelVersion(romConfig.installedVersion);
    ModelVersion target;
    if (installedVer.valid && installedVer.major > 0) {
        target = GetLatestVersionForMajor(romConfig.supportVersions, installedVer.major);
    }
    if (!target.valid) {
        target = GetLatestVersion(romConfig.supportVersions);
    }
    if (!target.valid) {
        MMS_LOGE("No downloadable version for model: %{public}s", modelName.c_str());
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NO_NEW_VERSION);
    }
    std::string targetVersion = FormatModelVersion(target.major, target.minor, target.patch);
    romConfig.modelVersionCode = targetVersion;
    modelNewVersions_[modelName] = targetVersion;
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::ResolveDownloadPaths(ModelConfig &romConfig, bool isHttpDownload)
{
    if (romConfig.updateType == UpdateType::HTTPS) {
        // HTTPS only: the extraction directory uses underscores.
        ModelVersion version = ParseModelVersion(romConfig.modelVersionCode);
        std::string versionDir = version.valid
            ? FormatModelVersionDir(version.major, version.minor, version.patch)
            : romConfig.modelVersionCode;
        romConfig.downloadPath =
            FileUtils::NormalizePath(romConfig.otaPath + "/" + versionDir + "/");
    } else if (romConfig.updateType == UpdateType::PLUGIN) {
        romConfig.downloadPath =
            FileUtils::NormalizePath(romConfig.otaPath + "/" + romConfig.modelVersionCode + "/");
    } else {
        int32_t ret = GetCloudRomDownloadPath(romConfig.modelName, romConfig.downloadPath);
        MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Product version is empty");
    }
    if (isHttpDownload) {
        // ZIP is staged in the unified models directory, then extracted into
        // the model-specific downloadPath.
        romConfig.packagePath = FileUtils::NormalizePath(MMS_MODEL_PACKAGE_PATH);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::Cancel(const ModelDownloadInfo &info)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ModelStatus currentStatus;
    ModelConfig romConfig;
    int32_t ret = CheckModelInfoAndState(info, currentStatus, romConfig);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Invalid model info or state");
        return ret;
    }
    MMS_LOGI("[Cancel] currentStatus = %{public}d", currentStatus);

    // In WAITING_AUTH, cancel is rejected: the caller should deny the auth dialog to cancel the download.
    if (currentStatus == ModelStatus::WAITING_AUTH) {
        MMS_LOGW("Model is waiting auth, cancel is not allowed, status=%{public}d",
                  static_cast<int32_t>(currentStatus));
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INVALID_STATUS);
    }

    // A copy/install failure leaves the package of the attempt on disk while no
    // engine task is left to cancel: the request resolves once that package is removed.
    if (currentStatus == ModelStatus::COPY_FAILED || currentStatus == ModelStatus::INSTALL_FAILED) {
        // The package belongs to the target version of the attempt, which only lives in
        // memory; the version of the ROM config is not it.
        romConfig.modelVersionCode = modelNewVersions_[info.GetName()];
        return CancelFailedInstall(info.GetName(), romConfig);
    }

    // Cancel is only valid for in-flight / paused / failed downloads. Other states (READY / UNDOWNLOADED etc.)
    // are no-op: do not call download engine, do not remove auth files, do not trigger queue scan.
    if (currentStatus != ModelStatus::DOWNLOADING && currentStatus != ModelStatus::DOWNLOAD_PAUSED &&
        currentStatus != ModelStatus::DOWNLOAD_FAILED) {
        MMS_LOGW("Model is not in download lifecycle, no need cancel, status=%{public}d",
                  static_cast<int32_t>(currentStatus));
        return static_cast<int32_t>(MMSError::E_OK);
    }
    romConfig.modelVersionCode = modelNewVersions_[info.GetName()];
    if (romConfig.updateType != UpdateType::HTTPS && romConfig.modelVersionCode.empty()) {
        // The target version and the engine callback registration only live in memory, so
        // both are lost with a service restart: without the version the engine cannot find
        // the task, without the callback its cancel result could not be delivered. The
        // HTTPS adapter resolves its version by itself and reports through its own callback.
        ModelDownloadInfo updateInfo(info.GetName());
        bool needUpdate = false;
        int32_t checkRet = CheckModelNeedUpdate(updateInfo, needUpdate);
        MMS_LOGI("Re-query target version for cancel, model: %{public}s, ret=%{public}d, needUpdate=%{public}d",
            info.GetName().c_str(), checkRet, needUpdate);
        romConfig.modelVersionCode = modelNewVersions_[info.GetName()];
        int32_t cbRet = ModelDownloadManager::GetInstance().EnsureDownloadCallback(romConfig);
        if (cbRet != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Re-register download callback before cancel failed, model: %{public}s, ret=%{public}d",
                info.GetName().c_str(), cbRet);
        }
    }

    ret = ModelDownloadManager::GetInstance().Cancel(romConfig);

    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Cancel model failed");
        return ret;
    }

    ModelAuthManager::GetInstance().RemoveAllAuthFiles(info.GetName());
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::CancelFailedInstall(const std::string &modelName, ModelConfig config)
{
    if (config.modelVersionCode.empty()) {
        // The SA may have restarted since the attempt failed, dropping the in-memory
        // target version; re-query it so the package of this attempt can be located.
        ModelDownloadInfo updateInfo(modelName);
        bool needUpdate = false;
        int32_t checkRet = CheckModelNeedUpdate(updateInfo, needUpdate);
        MMS_LOGI("Re-query failed attempt for cancel, model: %{public}s, ret=%{public}d, needUpdate=%{public}d",
            modelName.c_str(), checkRet, needUpdate);
        config.modelVersionCode = modelNewVersions_[modelName];
    }
    ModelConfig installedConfig;
    bool installed = ModelConfigManager::GetInstance().GetInstallModelConfig(modelName, installedConfig) ==
        static_cast<int32_t>(MMSError::E_OK);
    if (config.modelVersionCode.empty()) {
        // The target version cannot be queried, typically because the network the model
        // needs is away. What the attempt staged still lies under the model root: it is
        // removed by location, so that the package does not outlive the cancel.
        MMS_LOGW("Target version of failed attempt unknown, remove what it staged by location: %{public}s",
            modelName.c_str());
        RemoveStagedVersions(modelName, config, installedConfig);
    } else {
        (void)ResolveDownloadPaths(config, config.updateType == UpdateType::HTTPS);
        int32_t deleteRet = ModelDownloadManager::GetInstance().DeleteModel(config);
        if (deleteRet != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGW("Delete downloaded model failed, model: %{public}s, ret=%{public}d", modelName.c_str(),
                deleteRet);
        }
        RemoveStagedPackage(modelName, config, installed ? installedConfig.modelVersionCode : "");
    }
    // Same restoration as an in-flight cancel: READY while a version is still
    // installed, otherwise back to not downloaded so a new download can start.
    ModelStatus restoredTo = installed ? ModelStatus::READY : ModelStatus::UNDOWNLOADED;
    ModelStatus current = ModelStatusManager::GetInstance().GetModelStatus(modelName);
    int32_t statusRet = ModelStatusManager::GetInstance().SetModelStatus(modelName, restoredTo);
    if (statusRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Restore model status after cancel failed, model: %{public}s, ret=%{public}d", modelName.c_str(),
            statusRet);
    } else if (current != restoredTo) {
        // The business learns where the model settled, once; an unchanged status is not reported.
        ModelDownloadInfo restored(modelName, config.downloadPath, config.modelVersionCode, restoredTo,
            config.modelEnable, TRANSFER_FINISHED_PROGRESS);
        NotifyDownloadStatusToBusiness(static_cast<int32_t>(MMSError::E_OK), restored);
    }
    // The abandoned attempt has no target version left to resume.
    modelNewVersions_[modelName] = "";
    ModelAuthManager::GetInstance().RemoveAllAuthFiles(modelName);
    return static_cast<int32_t>(MMSError::E_OK);
}

void ModelFileManager::RemoveStagedVersions(const std::string &modelName, const ModelConfig &config,
    const ModelConfig &installedConfig)
{
    // The cloud ROM package belongs to the engine and has no version directory here.
    if (config.updateType == UpdateType::CLOUD_ROM) {
        return;
    }
    if (config.updateType == UpdateType::HTTPS) {
        RemoveStagedPackageFile(modelName);
    }
    std::string installedDir;
    if (!installedConfig.modelName.empty() && !LocateInstalledDir(installedConfig, installedDir)) {
        MMS_LOGW("Install directory of %{public}s unknown, keep every version directory", modelName.c_str());
        return;
    }
    std::error_code ec;
    auto dirIt = std::filesystem::directory_iterator(config.otaPath, ec);
    if (ec) {
        MMS_LOGW("Read model root failed or absent: %{public}s", config.otaPath.c_str());
        return;
    }
    for (const auto &entry : dirIt) {
        std::error_code entryEc;
        std::string version = entry.path().filename().string();
        if (!entry.is_directory(entryEc) || entryEc || !IsVersionDirectoryName(version)) {
            continue;
        }
        std::string stagedDir = WithoutTrailingSeparator(FileUtils::NormalizePath(entry.path().string()));
        if (stagedDir != installedDir) {
            RemoveStagedVersionDir(modelName, config, version, stagedDir);
        }
    }
}

// The package of an HTTPS model is staged next to the model roots, whatever its
// version is.
void ModelFileManager::RemoveStagedPackageFile(const std::string &modelName)
{
    std::string packageFile = FileUtils::NormalizePath(MMS_MODEL_PACKAGE_PATH + "/" + modelName + ".zip");
    if (!FileUtils::DeleteFile(packageFile)) {
        MMS_LOGW("Delete staged package failed or absent: %{public}s", packageFile.c_str());
    }
}

// The directory of the installed version of installedConfig. False when it cannot be
// named: no version directory may be removed then.
bool ModelFileManager::LocateInstalledDir(const ModelConfig &installedConfig, std::string &installedDir)
{
    ModelConfig installedPaths = installedConfig;
    (void)ResolveDownloadPaths(installedPaths, installedPaths.updateType == UpdateType::HTTPS);
    installedDir = WithoutTrailingSeparator(FileUtils::NormalizePath(installedPaths.downloadPath));
    return !installedDir.empty();
}

// Removes one staged version directory and, by its version, the package the engine
// keeps for it. Only version directories of this service are removed.
void ModelFileManager::RemoveStagedVersionDir(const std::string &modelName, const ModelConfig &config,
    const std::string &version, const std::string &stagedDir)
{
    if (stagedDir.compare(0, MMS_OTA_MODEL_PATH.size(), MMS_OTA_MODEL_PATH) != 0) {
        MMS_LOGW("Skip staged dir outside model root: %{public}s", stagedDir.c_str());
        return;
    }
    ModelConfig staged = config;
    staged.modelVersionCode = version;
    (void)ResolveDownloadPaths(staged, staged.updateType == UpdateType::HTTPS);
    int32_t deleteRet = ModelDownloadManager::GetInstance().DeleteModel(staged);
    if (deleteRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Delete staged model failed, model: %{public}s, version: %{public}s, ret=%{public}d",
            modelName.c_str(), version.c_str(), deleteRet);
    }
    if (!FileUtils::DeleteDir(stagedDir)) {
        MMS_LOGW("Delete staged version dir failed or absent: %{public}s", stagedDir.c_str());
    }
}

void ModelFileManager::RemoveStagedPackage(const std::string &modelName, const ModelConfig &config,
    const std::string &installedVersion)
{
    // The HTTPS package is staged next to the model directories, outside the version
    // directory, so it is removed on its own; the plugin package is staged inside the
    // version directory and goes away with it.
    if (config.updateType == UpdateType::HTTPS && !config.packagePath.empty()) {
        std::string packageFile = FileUtils::NormalizePath(config.packagePath + "/" + modelName + ".zip");
        if (!FileUtils::DeleteFile(packageFile)) {
            MMS_LOGW("Delete staged package failed or absent: %{public}s", packageFile.c_str());
        }
    }
    std::string installDir = FileUtils::NormalizePath(config.downloadPath);
    // The directory of the installed version may only have been re-installed:
    // removing it would take the usable model away.
    if (installDir.empty() || (!installedVersion.empty() && installedVersion == config.modelVersionCode)) {
        return;
    }
    // Only version directories of this service are removed; anything else (for example
    // the engine-owned cloud ROM directory) is left to its owner.
    if (installDir.compare(0, MMS_OTA_MODEL_PATH.size(), MMS_OTA_MODEL_PATH) != 0) {
        MMS_LOGW("Skip deleting install dir outside model root: %{public}s", installDir.c_str());
        return;
    }
    if (!FileUtils::DeleteDir(installDir)) {
        MMS_LOGW("Delete staged install dir failed or absent: %{public}s", installDir.c_str());
    }
}

int32_t ModelFileManager::Pause(const ModelDownloadInfo &info)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ModelStatus currentStatus;
    ModelConfig romConfig;
    int32_t ret = CheckModelInfoAndState(info, currentStatus, romConfig);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Invalid model info or state");
        return ret;
    }

    if (currentStatus != ModelStatus::DOWNLOADING) {
        MMS_LOGW("Model is not in downloading, no need pause");
        return static_cast<int32_t>(MMSError::E_OK);
    }
    MMS_LOGI("[ModelFileManager::Pause] currentStatus = %{public}d", currentStatus);
    romConfig.modelVersionCode = modelNewVersions_[info.GetName()];

    ret = ModelDownloadManager::GetInstance().Pause(romConfig);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Pause model failed");
        return ret;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::Resume(const ModelDownloadInfo &info)
{
    MMS_LOGI("ModelFileManager Resume");
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ModelStatus currentStatus;
    ModelConfig romConfig;
    int32_t ret = CheckModelInfoAndState(info, currentStatus, romConfig);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Invalid model info or state");
    ret = CheckDownloadParam(info);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Invalid model info download param");

    MMS_LOGI("[Resume] currentStatus = %{public}d", currentStatus);
    if (currentStatus == ModelStatus::READY || currentStatus == ModelStatus::UNDOWNLOADED ||
        currentStatus == ModelStatus::DOWNLOADING) {
        MMS_LOGI("Model no need resume");
        return static_cast<int32_t>(MMSError::E_INVALID_STATE);
    }
    return ResumeWithConfig(info, romConfig);
}

int32_t ModelFileManager::ResumeWithConfig(const ModelDownloadInfo &info, ModelConfig &romConfig)
{
    // SA may restart while paused, leaving modelNewVersions_ empty; re-query the
    // version before resuming, otherwise the resume flow lacks version/task info.
    if (modelNewVersions_[info.GetName()].empty()) {
        ModelDownloadInfo updateInfo(info.GetName());
        bool needUpdate = false;
        int32_t ret = CheckModelNeedUpdateWithConfig(romConfig, updateInfo, needUpdate);
        MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
            "Check model update failed, ret=%{public}d", ret);
        MMS_CHECK_RETURN_LOGE(needUpdate, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NO_NEW_VERSION),
            "No new version model to resume");
    }
    romConfig.modelVersionCode = modelNewVersions_[info.GetName()];

    bool isHttpDownload = (romConfig.updateType == UpdateType::HTTPS);
    int32_t ret = ResolveDownloadPaths(romConfig, isHttpDownload);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Resolve download paths failed");
    if (isHttpDownload) {
        RetargetHttpsResume(romConfig);
        PrepareHttpResume(romConfig, info.GetName());
    }
    // Same pre-check as the download entries: a resume that cannot fit is
    // rejected synchronously instead of failing later during install. When this
    // is reached from a download entry the check runs a second time; it is a
    // single statvfs, and keeping it here makes Resume self-contained.
    ret = CheckDiskSpaceBeforeDownload(romConfig, info.GetName());
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret,
        "Insufficient disk space to resume model: %{public}s", info.GetName().c_str());
    ret = ModelDownloadManager::GetInstance().Resume(romConfig);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Resume model failed");
    return static_cast<int32_t>(MMSError::E_OK);
}

void ModelFileManager::RetargetHttpsResume(ModelConfig &romConfig)
{
    ModelVersion installedVer = ParseModelVersion(romConfig.installedVersion.empty()
                                                      ? romConfig.modelVersionCode
                                                      : romConfig.installedVersion);
    ModelVersion target;
    if (installedVer.valid && installedVer.major > 0) {
        target = GetLatestVersionForMajor(romConfig.supportVersions, installedVer.major);
    }
    if (!target.valid) {
        target = GetLatestVersion(romConfig.supportVersions);
    }
    if (target.valid) {
        romConfig.modelVersionCode = FormatModelVersion(target.major, target.minor, target.patch);
        romConfig.downloadPath = FileUtils::NormalizePath(
            romConfig.otaPath + "/" +
            FormatModelVersionDir(target.major, target.minor, target.patch) + "/");
    }
}

void ModelFileManager::PrepareHttpResume(ModelConfig &romConfig, const std::string &modelName)
{
    // Keep the ZIP staging directory consistent with DownloadModelInner.
    romConfig.packagePath = FileUtils::NormalizePath(MMS_MODEL_PACKAGE_PATH);
    // Provide the installed baseline for the async update comparison.
    ModelConfig installedConfig;
    int32_t installedRet =
        ModelConfigManager::GetInstance().GetInstallModelConfig(modelName, installedConfig);
    if (installedRet == static_cast<int32_t>(MMSError::E_OK) ||
        installedRet == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)) {
        romConfig.installedVersion = installedConfig.modelVersionCode;
    }
    if (romConfig.installedVersion.empty()) {
        romConfig.installedVersion = romConfig.modelVersionCode;
    }
}

int32_t ModelFileManager::RegisterStatusCallback(const ModelDownloadInfo &info,
                                                 const sptr<IModelStatusCallback> &statusCallback)
{
    if (info.GetName().empty() || statusCallback == nullptr) {
        MMS_LOGE("Invalid param");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ModelConfig romConfig;
    if (!ModelConfigManager::GetInstance().IsModelSupported(info.GetName(), romConfig)) {
        MMS_LOGE("Model not support");
        return static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT);
    }

    if (callbacks_.find(info.GetName()) != callbacks_.end()) {
        MMS_LOGW("Model status callback had registered, will overwrite");
    }
    callbacks_[info.GetName()] = statusCallback;

    // 重启收敛的模型在 Init 时无法上报（callbacks_ 为空），在此补发一次 INSTALL_FAILED 通知，
    // 与实时失败回调同口径，由 MANAGE_E_MODEL_COMPILE_FAILED 区分编译失败
    const std::vector<std::string> convergedModels = ModelStatusManager::GetInstance().GetConvergedCompileModels();
    ModelStatus currentStatus = ModelStatusManager::GetInstance().GetModelStatus(info.GetName());
    bool converged = std::find(convergedModels.begin(), convergedModels.end(), info.GetName()) !=
                     convergedModels.end();
    if (currentStatus == ModelStatus::COMPILE_FAILED ||
        (currentStatus == ModelStatus::UNDOWNLOADED && converged)) {
        MMS_LOGW("Model %{public}s is compile failed, notify business to redownload", info.GetName().c_str());
        ModelDownloadInfo notifyInfo(info);
        notifyInfo.SetStatus(ModelStatus::INSTALL_FAILED);
        NotifyDownloadStatusToBusiness(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED), notifyInfo);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelFileManager::UnregisterStatusCallback(const ModelDownloadInfo &info)
{
    if (info.GetName().empty()) {
        MMS_LOGE("Invalid param");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    // Mirrors RegisterStatusCallback: a model that is not registered in any config has
    // nothing to unsubscribe from, which the caller must learn instead of a hollow success.
    ModelConfig romConfig;
    if (!ModelConfigManager::GetInstance().IsModelSupported(info.GetName(), romConfig)) {
        MMS_LOGE("Model not found, model=%{public}s", info.GetName().c_str());
        return static_cast<int32_t>(MMSError::E_MODEL_NOT_FOUND);
    }
    if (callbacks_.erase(info.GetName()) == 0) {
        MMS_LOGW("Model status callback not registered, model=%{public}s", info.GetName().c_str());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    MMS_LOGI("UnregisterStatusCallback success, model=%{public}s", info.GetName().c_str());
    return static_cast<int32_t>(MMSError::E_OK);
}

}  // namespace ModelManagerService
}  // namespace OHOS
