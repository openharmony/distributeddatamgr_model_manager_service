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

#ifdef MMS_USE_CLOUD_CONFIG
namespace {
// Before the first support-list fetch the cloud install table is empty. Fill
// it from the built-in ROM/OTA list so that queries can be answered in that
// window. A seeded entry carries the built-in installed version, or the "not
// installed" marker when the built-in list does not have the model installed.
// After a restart the fetched table is loaded from install_models.json, which
// carries no descriptor fields: the carried-over built-in entries take their
// descriptor back from the built-in list.
void SeedCloudBaselineFromLocal()
{
    std::vector<ModelConfig> cloudConfigs;
    CloudConfigManager::GetInstance().GetAllModelConfig(cloudConfigs);
    bool tableEmpty = cloudConfigs.empty();
    if (!tableEmpty && !CloudConfigManager::GetInstance().HasBuiltInEntries()) {
        // Every entry is an HTTPS cloud entry: nothing to take from the list.
        return;
    }
    // The local backend is initialised here for the snapshot only (that runs
    // its normal start-up handling of the OTA list file). It is best effort:
    // a product without a built-in list simply has nothing to seed.
    if (LocalModelConfigManager::GetInstance().InitModelConfig() != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Built-in model list unavailable, skip baseline seed");
        return;
    }
    std::vector<ModelConfig> builtInConfigs;
    LocalModelConfigManager::GetInstance().GetAllModelConfig(builtInConfigs);
    if (!tableEmpty) {
        CloudConfigManager::GetInstance().ReattachBuiltInDescriptors(builtInConfigs);
        return;
    }
    for (auto &config : builtInConfigs) {
        ModelConfig installed;
        bool isInstalled = LocalModelConfigManager::GetInstance().GetInstallModelConfig(
            config.modelName, installed) == static_cast<int32_t>(MMSError::E_OK);
        config.modelVersionCode = isInstalled ? installed.modelVersionCode : MMS_MODEL_VERSION_UNINSTALLED;
    }
    CloudConfigManager::GetInstance().SeedBaseline(builtInConfigs);
}
}  // namespace
#endif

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
        // Before the first support-list fetch the cloud table only holds the
        // baseline seeded from the built-in list; after a restart it holds the
        // fetched list, whose built-in entries get their descriptor back.
        SeedCloudBaselineFromLocal();
        // Trigger the initial background support-list fetch. Force it when
        // the local install list is missing/empty; later fetches are gated to
        // once per 24h. After a seed the list is no longer empty, and the
        // first fetch still runs because no refresh timestamp exists yet.
        std::vector<ModelConfig> currentConfigs;
        CloudConfigManager::GetInstance().GetAllModelConfig(currentConfigs);
        bool localMissing = currentConfigs.empty();
        CloudConfigManager::GetInstance().RequestRefresh(localMissing);
    }
#endif
    return ret;
}

int32_t ModelConfigManager::GetInstallModelConfig(const std::string &modelName, ModelConfig &modelConfig)
{
    return active_->GetInstallModelConfig(modelName, modelConfig);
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

int32_t ModelConfigManager::FlushModelConfig(const std::vector<ModelConfig> &modelConfigs, bool isAdd)
{
    return active_->FlushModelConfig(modelConfigs, isAdd);
}

void ModelConfigManager::GetAllModelConfig(std::vector<ModelConfig> &modelConfigs)
{
    active_->GetAllModelConfig(modelConfigs);
}

int32_t ModelConfigManager::GetModelConfig(const std::string &modelName, ModelConfig &modelConfig)
{
    return active_->GetModelConfig(modelName, modelConfig);
}

}  // namespace ModelManagerService
}  // namespace OHOS
