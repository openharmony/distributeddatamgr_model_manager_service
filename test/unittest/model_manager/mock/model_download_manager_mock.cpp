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

#include "model_download_manager_mock.h"

#include <charconv>
#include <filesystem>

#include "common_utils.h"
#include "mms_event_subscriber.h"
#include "mms_ffrt.h"
#include "ffrt.h"
#include "file_utils.h"
#include "model_status_manager.h"

namespace OHOS {
namespace ModelManagerService {

ModelStatusManager &ModelStatusManager::GetInstance()
{
    static ModelStatusManager instance;
    return instance;
}

ModelStatusManager::ModelStatusManager() = default;

int32_t ModelStatusManager::SetModelStatus(const std::string &modelName, const ModelStatus &status)
{
    if (auto mock = ModelStatusManagerMock::GetMock()) {
        return mock->SetModelStatus(modelName, status);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

ModelStatus ModelStatusManager::GetModelStatus(const std::string &modelName)
{
    if (auto mock = ModelStatusManagerMock::GetMock()) {
        return mock->GetModelStatus(modelName);
    }
    return ModelStatus::READY;
}

int32_t ModelStatusManager::InitModelStatus()
{
    if (auto mock = ModelStatusManagerMock::GetMock()) {
        return mock->InitModelStatus();
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

std::vector<std::string> ModelStatusManager::GetConvergedCompileModels()
{
    if (auto mock = ModelStatusManagerMock::GetMock()) {
        return mock->GetConvergedCompileModels();
    }
    return {};
}

ModelConfigManager &ModelConfigManager::GetInstance()
{
    static ModelConfigManager instance;
    return instance;
}

// Mock targets do not compile the real facade (model_config_manager.cpp) and
// never use active_ routing; provide an empty definition to satisfy linking.
ModelConfigManager::ModelConfigManager() {}

int32_t ModelConfigManager::InitModelConfig()
{
    if (auto mock = ModelConfigManagerMock::GetMock()) {
        return mock->InitModelConfig();
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelConfigManager::GetInstallModelConfig(const std::string &modelName, ModelConfig &modelConfig,
    InstallConfigView view)
{
    (void)view;
    if (auto mock = ModelConfigManagerMock::GetMock()) {
        return mock->GetInstallModelConfig(modelName, modelConfig);
    }
    return static_cast<int32_t>(MMSError::E_OK);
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
}  // namespace

// 纯文件系统辅助函数，mock 构建未链接 model_config_manager.cpp，这里镜像生产实现供 ModelFileManager 委托调用
bool ModelConfigManager::ResolveLatestVersionFromInstallDir(const ModelConfig &romConfig, std::string &version)
{
    if (romConfig.otaPath.empty() || romConfig.modelType != AdapterFrameworkType::FRAMEWORK_CANN_OM ||
        romConfig.modelFiles.empty()) {
        return false;
    }
    std::error_code iterEc;
    auto dirIter = std::filesystem::directory_iterator(romConfig.otaPath, iterEc);
    if (iterEc) {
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
        bool hasSource = false;
        for (const auto &file : romConfig.modelFiles) {
            if (!IsOmSourceFile(file)) {
                continue;
            }
            if (FileUtils::IsExistPath(FileUtils::NormalizePath(
                    romConfig.otaPath + "/" + candidate + "/" + file))) {
                hasSource = true;
                break;
            }
        }
        if (!hasSource) {
            continue;
        }
        std::error_code mtimeEc;
        auto mtime = entry.last_write_time(mtimeEc);
        if (mtimeEc) {
            continue;
        }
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

std::string ModelConfigManager::GetInstalledModelPath(const std::string &modelName,
    const std::string &modelFile, ModelConfig &modelConfig)
{
    if (auto mock = ModelConfigManagerMock::GetMock()) {
        return mock->GetInstalledModelPath(modelName, modelFile, modelConfig);
    }
    return "";
}

bool ModelConfigManager::IsModelSupported(const std::string &modelName, ModelConfig &romConfig)
{
    if (auto mock = ModelConfigManagerMock::GetMock()) {
        return mock->IsModelSupported(modelName, romConfig);
    }
    return false;
}

int32_t ModelConfigManager::FlushModelConfig(const std::vector<ModelConfig> &modelConfigs, bool isAdd)
{
    if (auto mock = ModelConfigManagerMock::GetMock()) {
        return mock->FlushModelConfig(modelConfigs, isAdd);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

void ModelConfigManager::GetAllModelConfig(std::vector<ModelConfig> &modelConfigs)
{
    if (auto mock = ModelConfigManagerMock::GetMock()) {
        mock->GetAllModelConfig(modelConfigs);
    }
}

int32_t ModelConfigManager::GetModelConfig(const std::string &modelName, ModelConfig &modelConfig)
{
    if (auto mock = ModelConfigManagerMock::GetMock()) {
        return mock->GetModelConfig(modelName, modelConfig);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

// Linkage stubs for OTA/telemetry APIs added after this mock was written.
// Mock targets do not exercise their real implementations.
void ModelConfigManager::GetOtaModelConfigs(std::vector<ModelConfig> &modelConfigs)
{
    (void)modelConfigs;
}

bool ModelConfigManager::GetOtaModelConfig(const std::string &modelName, ModelConfig &modelConfig)
{
    if (auto mock = ModelConfigManagerMock::GetMock()) {
        return mock->GetOtaModelConfig(modelName, modelConfig);
    }
    return false;
}

std::string ModelConfigManager::ConvertModelTypeToStr(AdapterFrameworkType modelType) const
{
    (void)modelType;
    return "";
}

std::string ModelConfigManager::GetInstallModelDir(const ModelConfig &modelConfig)
{
    (void)modelConfig;
    return "";
}

ModelXmlParser &ModelXmlParser::GetInstance()
{
    static ModelXmlParser instance;
    return instance;
}

int32_t ModelXmlParser::Parse(const std::string &xmlPath, ModelXmlConfig &config)
{
    if (auto mock = ModelXmlParserMock::GetMock()) {
        return mock->Parse(xmlPath, config);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t CommonUtils::CheckNetworkState(NetworkType configType)
{
    if (auto mock = CommonUtilsMock::GetMock()) {
        return mock->CheckNetworkState(configType);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

bool CommonUtils::IsWlanAutoSwitchOn()
{
    return true;
}

void CommonUtils::InitDataValue()
{
}

MMSTimer &MMSTimer::GetInstance()
{
    static MMSTimer instance;
    return instance;
}

MMSTimer::MMSTimer() : timerMutex_(), timerMap_(), queue_(nullptr)
{
    queue_ = std::make_shared<ffrt::queue>("MMSTimerTask");
}

MMSTimer::~MMSTimer()
{
    CancelAllTimer();
}

int32_t MMSTimer::StartTimer(const std::string &name, int32_t timeoutMs, TimerCallback callback)
{
    if (auto mock = MMSTimerMock::GetMock()) {
        return mock->StartTimer(name, timeoutMs, callback);
    }
    if (name.empty() || callback == nullptr) {
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    if (queue_ == nullptr) {
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSTimer::CancelTimer(const std::string &name)
{
    if (auto mock = MMSTimerMock::GetMock()) {
        return mock->CancelTimer(name);
    }
    if (name.empty()) {
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSTimer::CancelAllTimer()
{
    if (auto mock = MMSTimerMock::GetMock()) {
        return mock->CancelAllTimer();
    }
    timerMap_.clear();
    return static_cast<int32_t>(MMSError::E_OK);
}

void MMSTimer::DelayUnloadSA()
{
}

void MMSTimer::SetKeepAliveChecker(KeepAliveChecker checker)
{
}

MmsCommonEventManager &MmsCommonEventManager::GetInstance()
{
    static MmsCommonEventManager instance;
    return instance;
}

void MmsCommonEventManager::RegisterEvent(MmsCommonEvent event, const EventCallbackFunc &callback)
{
    (void)event;
    (void)callback;
}

void MmsCommonEventManager::OnReceiveEventInner(const MmsCommonEvent &event)
{
    (void)event;
}

void MmsCommonEventManager::Subscribe()
{
}

void MmsCommonEventManager::UnSubscribe()
{
}

void MmsCommonEventManager::UnRegisterAllEvent()
{
}

}
}
