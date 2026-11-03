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

#ifndef MODEL_CONFIG_MANAGER_H
#define MODEL_CONFIG_MANAGER_H

#include <map>
#include <mutex>
#include <cJSON.h>
#include "model_download_info.h"
#include "model_runtime_types.h"

namespace OHOS {
namespace ModelManagerService {

enum class ConfigFileStatus {
    NOEXIST = 0,
    MODIFYING,
    READY,
};

enum class NetworkType {
    NETWORK_ONLY_WIFI = 0,
    NETWORK_WIFI_AND_CELLULAR = 1,
};

enum class UpdateType {
    PLUGIN = 0,
    CLOUD_ROM = 1,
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
    // Optional cloud endpoints. When downloadUrl is set, the service downloads
    // the model package directly over HTTP(S) via the built-in downloader
    // instead of the closed-source download adapter. versionUrl is reserved
    // for future version/checksum queries.
    std::string downloadUrl = "";
    std::string versionUrl = "";
    // Runtime-only staging path of the downloaded ZIP package (unified under
    // MMS_MODEL_PACKAGE_PATH). Not serialized into the config files; the ZIP
    // is downloaded here then extracted into downloadPath.
    std::string packagePath = "";
    // Runtime-only version baseline currently installed on the device, used to
    // decide whether the cloud descriptor is a real update. Not serialized.
    std::string installedVersion = "";
    // Runtime-only expected SHA256 of the whole ZIP, returned by the cloud
    // version descriptor and used for package verification. Not serialized.
    std::string downloadChecksum = "";
    std::vector<std::string> modelFiles;
    std::vector<std::string> usingServices;
    bool modelEnable = false;
    bool romInstall = false;
    NetworkType network = NetworkType::NETWORK_ONLY_WIFI;
    AdapterFrameworkType modelType = AdapterFrameworkType::FRAMEWORK_UNKNOWN;
    UpdateType updateType = UpdateType::PLUGIN;
    std::string hash;  // runtime value from CheckModelInfo, used for ZIP verification
};

class ModelConfigManager {
public:
    static ModelConfigManager &GetInstance();

    int32_t InitModelConfig();
    int32_t GetInstallModelConfig(const std::string &modelName, ModelConfig &modelConfig);
    std::string GetInstalledModelPath(const std::string &modelName, const std::string &modelFile,
        ModelConfig &modelConfig);
    bool IsModelSupported(const std::string &modelName, ModelConfig &romConfig);
    int32_t FlushModelConfig(const std::vector<ModelConfig> &modelConfigs, bool isAdd);
    void GetAllModelConfig(std::vector<ModelConfig> &modelConfigs);
    int32_t GetModelConfig(const std::string &modelName, ModelConfig &modelConfig);

private:
    ModelConfigManager() = default;
    ~ModelConfigManager() = default;
    ModelConfigManager &operator=(const ModelConfigManager &) = delete;
    ModelConfigManager(ModelConfigManager &&) = delete;
    ModelConfigManager &operator=(ModelConfigManager &&) = delete;

    int32_t ParseModelListJsonFile(const std::string &path, std::map<std::string, ModelConfig> &configs);
    int32_t HandleOtaConfigFile();
    int32_t ReadAndParseJsonFile(const std::string &filePath, cJSON *&rootJson);
    int32_t ParseModelParameters(const cJSON *paramJson, ModelParamMap &params);
    int32_t ParseSingleModel(const cJSON *modelItemJson, ModelConfig &modelConfig);
    bool ValidateRequiredFields(const cJSON *modelName, const cJSON *otaPath, const cJSON *romPath,
        const cJSON *modelFiles, const cJSON *modelVersionCode, const cJSON *modelEnable,
        const cJSON *serviceName, const cJSON *usingServices, const cJSON *cloudVersion,
        const cJSON *romInstall, const cJSON *modelType);
    void AssignModelFields(const cJSON *modelName, const cJSON *otaPath, const cJSON *romPath,
        const cJSON *modelVersionCode, const cJSON *modelEnable, const cJSON *serviceName,
        const cJSON *cloudVersion, const cJSON *romInstall, const cJSON *modelType,
        const cJSON *updateType, const cJSON *idleDownload, ModelConfig &modelConfig);
    int32_t ParseModelList(const cJSON *rootJson, std::map<std::string, ModelConfig> &configs);
    std::string ConvertCJSONValueToString(const cJSON *item);
    void ParseStringArray(const cJSON *arrayItem, std::vector<std::string> &targetVector);
    bool CheckConfigFileStatus(const std::string &path, const std::string &perfName);

    int32_t BackupCurrentConfig();
    bool RestoreConfigFromBackup();
    cJSON *ConvertModelConfigsToJson();
    int32_t WriteJsonConfigFile(const cJSON *rootJson);
    int32_t CleanupBackupFile();
    void UpdateModelConfigsInternal(const std::vector<ModelConfig> &modelConfigs, bool isAdd);

    cJSON *CreateJsonStringArray(const std::vector<std::string> &stringArray);
    cJSON *CreateModelJson(const ModelConfig &modelConfig);
    int32_t AddModelFieldsToJson(cJSON *modelJson, const ModelConfig &modelConfig);
    bool CreateOtaJsonConfig();
    AdapterFrameworkType ConvertModelType(const std::string &modelType) const;
    std::string ConvertModelTypeToStr(AdapterFrameworkType modelType) const;
    NetworkType ConvertIdleDownloadToNetworkType(int32_t idleDownload) const;

    std::map<std::string, ModelConfig> otaModelConfigs_;
    std::map<std::string, ModelConfig> romModelConfigs_;
    std::mutex mutex_;
    std::string cloudRomRootPath_;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MODEL_CONFIG_MANAGER_H
