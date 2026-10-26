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

#ifndef MMS_I_MODEL_CONFIG_MANAGER_H
#define MMS_I_MODEL_CONFIG_MANAGER_H

#include <map>
#include <string>
#include <vector>

#include "model_download_info.h"
#include "model_runtime_types.h"

namespace OHOS {
namespace ModelManagerService {

enum class ConfigFileStatus {
    NOEXIST = 0,
    MODIFYING,
    READY,
};

using ModelParamMap = std::map<std::string, std::string>;

struct ModelConfig {
    std::string modelName;
    std::string romPath;
    std::string otaPath;
    std::string modelVersionCode;
    std::string serviceName;
    std::string cloudVersion;
    std::string downloadPath = "";
    std::vector<std::string> modelFiles;
    std::vector<std::string> usingServices;
    bool modelEnable = false;
    bool romInstall = false;
    NetworkType network = NetworkType::NETWORK_WIFI;
    ScreenControl screen = ScreenControl::SCREEN_OFF_ONLY;
    AdapterFrameworkType modelType = AdapterFrameworkType::FRAMEWORK_UNKNOWN;
    UpdateType updateType = UpdateType::PLUGIN;
    std::string hash;  // runtime value from CheckModelInfo, used for ZIP verification
};

class IModelConfigManager {
public:
    virtual ~IModelConfigManager() = default;
    virtual int32_t InitModelConfig() = 0;
    virtual int32_t GetInstallModelConfig(const std::string &modelName, ModelConfig &modelConfig) = 0;
    virtual std::string GetInstalledModelPath(const std::string &modelName, const std::string &modelFile,
        ModelConfig &modelConfig) = 0;
    virtual bool IsModelSupported(const std::string &modelName, ModelConfig &romConfig) = 0;
    virtual int32_t FlushModelConfig(const std::vector<ModelConfig> &modelConfigs, bool isAdd) = 0;
    virtual void GetAllModelConfig(std::vector<ModelConfig> &modelConfigs) = 0;
    virtual int32_t GetModelConfig(const std::string &modelName, ModelConfig &modelConfig) = 0;
};

} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_I_MODEL_CONFIG_MANAGER_H
