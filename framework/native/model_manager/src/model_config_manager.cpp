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

#include "model_config_manager.h"

#include <charconv>
#include <filesystem>
#include <mutex>
#include <string>

#include "local_model_config_manager.h"
#include "common.h"
#include "file_utils.h"
#ifdef MMS_USE_CLOUD_CONFIG
#include "cloud_config_manager.h"
#endif
#include "mms_error_code.h"
#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {

ModelConfigManager &ModelConfigManager::GetInstance()
{
    static ModelConfigManager instance;
    return instance;
}

ModelConfigManager::ModelConfigManager()
{
    active_ = &LocalModelConfigManager::GetInstance();
}

int32_t ModelConfigManager::InitModelConfig()
{
    std::lock_guard<std::mutex> lock(mutex_);
    // Config backend selection: when the built-in cloud path is compiled and
    // the cloud server descriptor is present, use the built-in
    // CloudConfigManager; otherwise fall back to the local ROM/OTA manager.
    bool useCloud = false;
#ifdef MMS_USE_CLOUD_CONFIG
    if (FileUtils::IsExistPath(MMS_CLOUD_SERVER_CONFIG_PATH)) {
        active_ = &CloudConfigManager::GetInstance();
        useCloud = true;
    }
#endif
    if (!useCloud) {
        active_ = &LocalModelConfigManager::GetInstance();
    }
    MMS_LOGI("Config backend selected: %{public}s", useCloud ? "built-in https" : "local");
    int32_t ret = active_->InitModelConfig();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
#ifdef MMS_USE_CLOUD_CONFIG
    if (useCloud) {
        // Trigger the initial background support-list fetch. Force it when
        // the local install list is missing/empty; later fetches are gated to
        // once per 24h.
        std::vector<ModelConfig> currentConfigs;
        CloudConfigManager::GetInstance().GetAllModelConfig(currentConfigs);
        bool localMissing = currentConfigs.empty();
        CloudConfigManager::GetInstance().RequestRefresh(localMissing);
    }
#endif
    return ret;
}

int32_t ModelConfigManager::GetInstallModelConfig(const std::string &modelName, ModelConfig &modelConfig,
                                                  InstallConfigView view)
{
    return active_->GetInstallModelConfig(modelName, modelConfig, view);
}

std::string ModelConfigManager::GetInstalledModelPath(const std::string &modelName, const std::string &modelFile,
    ModelConfig &modelConfig)
{
    return active_->GetInstalledModelPath(modelName, modelFile, modelConfig);
}

bool ModelConfigManager::IsModelSupported(const std::string &modelName, ModelConfig &romConfig)
{
    return active_->IsModelSupported(modelName, romConfig);
}

std::string ModelConfigManager::ConvertModelTypeToStr(AdapterFrameworkType modelType) const
{
    switch (modelType) {
        case AdapterFrameworkType::FRAMEWORK_CANN_OMC:
            return "OMC";
        case AdapterFrameworkType::FRAMEWORK_CANN_OM:
            return "OM";
        case AdapterFrameworkType::FRAMEWORK_MSL:
            return "MSL";
        default:
            return "UNKNOWN";
    }
}

int32_t ModelConfigManager::FlushModelConfig(const std::vector<ModelConfig> &modelConfigs, bool isAdd)
{
    return active_->FlushModelConfig(modelConfigs, isAdd);
}

void ModelConfigManager::GetAllModelConfig(std::vector<ModelConfig> &modelConfigs)
{
    active_->GetAllModelConfig(modelConfigs);
}

void ModelConfigManager::GetOtaModelConfigs(std::vector<ModelConfig> &modelConfigs)
{
    active_->GetOtaModelConfigs(modelConfigs);
}

bool ModelConfigManager::GetOtaModelConfig(const std::string &modelName, ModelConfig &modelConfig)
{
    return active_->GetOtaModelConfig(modelName, modelConfig);
}

std::string ModelConfigManager::GetInstallModelDir(const ModelConfig &modelConfig)
{
    return LocalModelConfigManager::GetInstallModelDir(modelConfig);
}

namespace {
bool ParseVersionNumber(const std::string &version, uint64_t &value)
{
    if (version.empty()) {
        return false;
    }
    auto result = std::from_chars(version.data(), version.data() + version.size(), value);
    return result.ec == std::errc() && result.ptr == version.data() + version.size();
}

// 版本数值优先、mtime 兜底：补 .lock / 清理旧目录会刷新目录 mtime，
// 仅按 mtime 可能把被触碰的旧版本目录误判为最新
bool PreferVersionDir(const std::string &candidate, std::filesystem::file_time_type candidateMtime,
                      const std::string &current, std::filesystem::file_time_type currentMtime)
{
    uint64_t candidateNum = 0;
    uint64_t currentNum = 0;
    if (ParseVersionNumber(candidate, candidateNum) && ParseVersionNumber(current, currentNum) &&
        candidateNum != currentNum) {
        return candidateNum > currentNum;
    }
    return candidateMtime > currentMtime ||
        (candidateMtime == currentMtime && candidate > current);
}

// 候选版本目录须实际含 .om 源文件，排除已编译完成（.om 已删）或解压不完整的目录
bool HasOmSourceInVersionDir(const ModelConfig &romConfig, const std::string &versionDir)
{
    for (const auto &file : romConfig.modelFiles) {
        if (!IsOmSourceFile(file)) {
            continue;
        }
        if (FileUtils::IsExistPath(FileUtils::NormalizePath(
                romConfig.otaPath + "/" + versionDir + "/" + file))) {
            return true;
        }
    }
    return false;
}
}  // namespace

bool ModelConfigManager::ResolveLatestVersionFromInstallDir(const ModelConfig &romConfig, std::string &version)
{
    // 含 .om 的版本目录中取版本数值最大者作为续编译载体，mtime 仅在同版本/非数字版本时兜底
    if (romConfig.otaPath.empty() || romConfig.modelType != AdapterFrameworkType::FRAMEWORK_CANN_OM ||
        romConfig.modelFiles.empty()) {
        return false;
    }
    std::error_code iterEc;
    auto dirIter = std::filesystem::directory_iterator(romConfig.otaPath, iterEc);
    if (iterEc) {
        MMS_LOGW("Read install dir failed: %{public}s", romConfig.otaPath.c_str());
        return false;
    }
    std::string bestVersion;
    std::filesystem::file_time_type bestMtime{};
    for (const auto &entry : dirIter) {
        std::error_code entryEc;
        if (!entry.is_directory(entryEc) || entryEc) {
            continue;
        }
        std::string candidate = entry.path().filename().string();
        if (candidate.empty() || candidate.front() == '.') {
            continue;
        }
        if (!HasOmSourceInVersionDir(romConfig, candidate)) {
            continue;
        }
        std::error_code mtimeEc;
        auto mtime = entry.last_write_time(mtimeEc);
        if (mtimeEc) {
            continue;
        }
        // 版本数值大者优先，同版本再按 mtime、字典序 tie-break，保证选择唯一
        if (bestVersion.empty() || PreferVersionDir(candidate, mtime, bestVersion, bestMtime)) {
            bestVersion = candidate;
            bestMtime = mtime;
        }
    }
    if (bestVersion.empty()) {
        return false;
    }
    version = bestVersion;
    return true;
}

int32_t ModelConfigManager::GetModelConfig(const std::string &modelName, ModelConfig &modelConfig)
{
    return active_->GetModelConfig(modelName, modelConfig);
}

}  // namespace ModelManagerService
}  // namespace OHOS
