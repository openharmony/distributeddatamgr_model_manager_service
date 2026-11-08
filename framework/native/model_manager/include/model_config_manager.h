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
#include <memory>
#include <mutex>
#include <cJSON.h>
#include "model_download_info.h"
#include "model_runtime_types.h"

namespace OHOS {
namespace ModelManagerService {

// Routing criterion for configuration management: when the cloud server
// descriptor (MMS_CLOUD_SERVER_CONFIG_PATH) exists the service uses the built-in
// CloudConfigManager HTTPS config, otherwise it falls back to
// LocalModelConfigManager. Whether this descriptor is preinstalled is
// controlled at build time by the component feature
// model_manager_service_enable_cloud_config. Download routing is independent
// (by vendor extend SO).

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
    // Models downloaded directly over HTTPS through the built-in adapter.
    HTTPS = 2,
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
    // Direct HTTP(S) URL. When set, the built-in HTTP download can fetch the
    // package directly; the actual download path is selected at runtime by
    // whether the vendor extend SO is present.
    std::string downloadUrl = "";
    std::string versionUrl = "";
    // Runtime-only staging path of the downloaded ZIP package. Not
    // serialized; the ZIP is downloaded here then extracted into downloadPath.
    std::string packagePath = "";
    // Runtime-only installed version baseline used for update comparison.
    // Not serialized.
    std::string installedVersion = "";
    // Runtime-only expected whole-ZIP SHA256 from the version descriptor.
    // Not serialized.
    std::string downloadChecksum = "";
    std::vector<std::string> modelFiles;
    std::vector<std::string> usingServices;
    // HTTPS models only: every published "v<major>_<minor>" (one latest minor
    // per major). Empty for PLUGIN/CLOUD_ROM models.
    std::vector<std::string> supportVersions;
    bool modelEnable = false;
    bool romInstall = false;
    NetworkType network = NetworkType::NETWORK_ONLY_WIFI;
    AdapterFrameworkType modelType = AdapterFrameworkType::FRAMEWORK_UNKNOWN;
    UpdateType updateType = UpdateType::PLUGIN;
    std::string hash;  // runtime checksum used for ZIP verification
};

// Framework-internal configuration-manager interface. It is not part of the
// vendor extend boundary: the built-in implementations are CloudConfigManager
// (HTTPS config) and LocalModelConfigManager (ROM/OTA preinstalled). Selection
// happens at runtime.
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

// Stable facade used by all callers. The config backend is selected once at
// runtime in InitModelConfig by whether the cloud server descriptor
// /system/etc/cloud_config/mms_cloud_server.json exists:
//   * descriptor present -> built-in HTTPS CloudConfigManager;
//   * descriptor absent  -> LocalModelConfigManager (ROM/OTA preinstalled).
// Preinstall of the descriptor is gated by the component feature
// model_manager_service_enable_cloud_config. Download is routed independently
// by whether libmms_extend.z.so is loaded.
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
    ModelConfigManager();
    ~ModelConfigManager() = default;
    ModelConfigManager &operator=(const ModelConfigManager &) = delete;
    ModelConfigManager(const ModelConfigManager &) = delete;

    std::mutex mutex_;
    // Non-owning: points at the selected config backend, either
    // CloudConfigManager (built-in HTTPS) or LocalModelConfigManager.
    IModelConfigManager *active_ = nullptr;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MODEL_CONFIG_MANAGER_H
