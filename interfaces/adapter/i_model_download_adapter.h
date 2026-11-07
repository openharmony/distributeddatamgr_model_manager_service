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

#ifndef I_MODEL_DOWNLOAD_ADAPTER_H
#define I_MODEL_DOWNLOAD_ADAPTER_H

#include <functional>
#include <string>
#include <vector>
#include "model_config_manager.h"
#include "model_download_info.h"

namespace OHOS {
namespace ModelManagerService {

struct ModelUpdateInfo {
    std::string bundleName;
    std::string abilityName;
    std::string packageName;
    std::string pluginName;
    std::string pluginVersion;
    std::string compatibleVersion;
    NetworkType network;
    UpdateType updateType = UpdateType::PLUGIN;
    std::string romPath;
    std::string otaPath;
};

struct ModelVersionInfo {
    std::string packageName;
    std::string pluginName;
    std::string pluginVersionCode;
    std::string pluginVersionId;
    std::string pluginChecksum;
    uint64_t pluginPackageSize = 0;
};

enum class ModelUpgradeStatus {
    INIT = 0,
    DOWNLOAD_START,
    DOWNLOADING,
    DOWNLOAD_PAUSE,
    DOWNLOAD_CANCEL,
    DOWNLOAD_FAIL,
    DOWNLOAD_SUCCESS,
    PACKAGE_TRANSING,
    PACKAGE_TRANS_FAIL,
    PACKAGE_TRANS_SUCCESS,
    INSTALLING,
    INSTALL_FAILED,
    INSTALL_SUCCESS,
    // Cloud descriptor shows no newer version; no transfer is started.
    NO_UPDATE
};

struct ModelUpdateCallbackInfo {
    std::string pluginVersionId;
    std::string pluginName;
    std::string compatibleVersion;
    std::string currentPluginVersion;
    std::string pluginType;
    std::string packageName;
    std::string cachePath;
    ModelUpgradeStatus status = ModelUpgradeStatus::INIT;
    int32_t progress = 0;
    bool operator == (const ModelUpdateCallbackInfo &other) const
    {
        return pluginVersionId == other.pluginVersionId;
    }
};

using ModelDownloadCallback = std::function<void(const ModelUpdateCallbackInfo& info)>;

// Pure download/install lifecycle boundary. It is intentionally independent
// of IModelConfigManager: configuration management and downloading are two
// separate selection dimensions (config backend by cloud server descriptor,
// download backend by vendor adapter SO). A concrete implementation, such as
// the built-in HttpDownloadAdapter, may implement both interfaces.
class IModelDownloadAdapter {
public:
    virtual ~IModelDownloadAdapter() = default;

    // ---- Download lifecycle (dispatched by config.updateType internally) ----
    virtual int32_t CheckModelInfo(ModelConfig &config, std::vector<ModelVersionInfo> &versions) = 0;
    virtual int32_t Download(const ModelConfig &config, const ModelDownloadCallback &callback) = 0;
    virtual int32_t Pause(const ModelConfig &config) = 0;
    virtual int32_t Cancel(const ModelConfig &config) = 0;
    virtual int32_t Delete(const ModelConfig &config) = 0;
    virtual int32_t RegisterAutoUpgrade(const ModelConfig &config) = 0;
    virtual int32_t Install(const std::vector<ModelConfig> &configs, const std::vector<int32_t> &fds) = 0;
    virtual int32_t GetUpdateInfo(const ModelConfig &config, ModelDownloadInfo &info) = 0;
    virtual int32_t RegisterDownloadCallback(const ModelConfig &config, const ModelDownloadCallback &callback) = 0;

    virtual std::string GetAuthAppName() = 0;
};

} // namespace ModelManagerService
} // namespace OHOS

#endif // I_MODEL_DOWNLOAD_ADAPTER_H
