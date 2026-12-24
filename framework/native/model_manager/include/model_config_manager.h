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

#include <mutex>
#include <string>
#include <vector>
#include "model_download_types.h"

namespace OHOS {
namespace ModelManagerService {

// Routing criterion for configuration management: when the cloud server
// descriptor (MMS_CLOUD_SERVER_CONFIG_PATH) exists the service uses the built-in
// CloudConfigManager HTTPS config, otherwise it falls back to
// LocalModelConfigManager. Whether this descriptor is preinstalled is
// controlled at build time by the component feature
// model_manager_service_enable_cloud_config. Download routing is independent
// (by whether the download adapter SO is loaded).

enum class ConfigFileStatus {
    NOEXIST = 0,
    MODIFYING,
    READY,
};

// 安装配置读取视图：默认只认已落盘记录；查询面可把在途安装目录视为安装态
enum class InstallConfigView {
    INSTALLED_ONLY,     // 默认：OTA 记录 / ROM 预置，行为与现状一致
    INCLUDE_IN_FLIGHT,  // 查询面：首装编译窗口按 mtime 最新版本目录合成
};

// Framework-internal configuration-manager interface. It is not part of the
// download-adapter boundary: the built-in implementations are
// CloudConfigManager (HTTPS config) and LocalModelConfigManager (ROM/OTA
// preinstalled). Selection happens at runtime.
class IModelConfigManager {
public:
    virtual ~IModelConfigManager() = default;

    virtual int32_t InitModelConfig() = 0;
    virtual int32_t GetInstallModelConfig(const std::string &modelName, ModelConfig &modelConfig,
                                          InstallConfigView view = InstallConfigView::INSTALLED_ONLY) = 0;
    virtual std::string GetInstalledModelPath(const std::string &modelName, const std::string &modelFile,
        ModelConfig &modelConfig) = 0;
    virtual bool IsModelSupported(const std::string &modelName, ModelConfig &romConfig) = 0;
    virtual int32_t FlushModelConfig(const std::vector<ModelConfig> &modelConfigs, bool isAdd) = 0;
    virtual void GetAllModelConfig(std::vector<ModelConfig> &modelConfigs) = 0;
    // Data-side (OTA) install records only — the startup stale-record
    // reconciliation uses this so ROM preinstalled entries are never
    // reported as stale.
    virtual void GetOtaModelConfigs(std::vector<ModelConfig> &modelConfigs) = 0;
    virtual bool GetOtaModelConfig(const std::string &modelName, ModelConfig &modelConfig) = 0;
    virtual int32_t GetModelConfig(const std::string &modelName, ModelConfig &modelConfig) = 0;
};

// Stable facade used by all callers. The config backend is selected once at
// runtime in InitModelConfig by whether the cloud server descriptor
// /system/etc/cloud_config/mms_cloud_server.json exists:
//   * descriptor present -> built-in HTTPS CloudConfigManager;
//   * descriptor absent  -> LocalModelConfigManager (ROM/OTA preinstalled).
// Preinstall of the descriptor is gated by the component feature
// model_manager_service_enable_cloud_config. Download is routed independently
// by whether libmms_download_adapter.z.so is loaded.
class ModelConfigManager {
public:
    static ModelConfigManager &GetInstance();

    int32_t InitModelConfig();
    int32_t GetInstallModelConfig(const std::string &modelName, ModelConfig &modelConfig,
                                  InstallConfigView view = InstallConfigView::INSTALLED_ONLY);
    std::string GetInstalledModelPath(const std::string &modelName, const std::string &modelFile,
        ModelConfig &modelConfig);
    bool IsModelSupported(const std::string &modelName, ModelConfig &romConfig);
    int32_t FlushModelConfig(const std::vector<ModelConfig> &modelConfigs, bool isAdd);
    void GetAllModelConfig(std::vector<ModelConfig> &modelConfigs);
    void GetOtaModelConfigs(std::vector<ModelConfig> &modelConfigs);
    bool GetOtaModelConfig(const std::string &modelName, ModelConfig &modelConfig);
    int32_t GetModelConfig(const std::string &modelName, ModelConfig &modelConfig);
    // Backend-independent adapter-framework type tag used by telemetry
    // records ("OMC"/"OM"/"MSL"/"UNKNOWN").
    std::string ConvertModelTypeToStr(AdapterFrameworkType modelType) const;
    // Resolves the real install dir of a model (with the version level for
    // plugin delivery). Returns "" for ROM preinstalled models on the
    // read-only system partition (they are not aging targets).
    static std::string GetInstallModelDir(const ModelConfig &modelConfig);
    // 按 mtime 选最新版本目录；候选目录须实际含 .om 源文件
    static bool ResolveLatestVersionFromInstallDir(const ModelConfig &romConfig, std::string &version);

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
