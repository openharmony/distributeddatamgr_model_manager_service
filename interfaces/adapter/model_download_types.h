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

#ifndef MMS_INTERFACES_ADAPTER_MODEL_DOWNLOAD_TYPES_H
#define MMS_INTERFACES_ADAPTER_MODEL_DOWNLOAD_TYPES_H

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "model_download_info.h"
#include "model_runtime_types.h"

namespace OHOS {
namespace ModelManagerService {

// Routing criterion for the network a model is allowed to use.
enum class NetworkType {
    NETWORK_ONLY_WIFI = 0,
    NETWORK_WIFI_AND_CELLULAR = 1,
    // WLAN-only download explicitly authorized by the user.
    NETWORK_ONLY_WIFI_AUTH = 2,
};

// How a model package is obtained. PLUGIN/CLOUD_ROM models are transferred
// by an extend adapter; HTTPS models are fetched directly from downloadUrl.
enum class UpdateType {
    PLUGIN = 0,
    CLOUD_ROM = 1,
    // Models downloaded directly over HTTPS through the adapter SO.
    HTTPS = 2,
};

using ModelParamMap = std::map<std::string, std::string>;

// Pure download/config data shared across the download-adapter boundary. It is
// intentionally free of any configuration-manager facade so that an external
// adapter component only depends on this stable data contract.
struct ModelConfig {
    std::string modelName;
    std::string romPath;
    std::string otaPath;
    std::string modelVersionCode;
    std::string serviceName;
    std::string cloudVersion;
    std::string modelId;
    std::string downloadPath = "";
    // Direct HTTP(S) URL. When set, the adapter can fetch the package directly.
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
    // Compile after download (online compilation orchestration), default false
    // for backward compatibility.
    bool needsCompile = false;
    bool romInstall = false;
    NetworkType network = NetworkType::NETWORK_ONLY_WIFI;
    AdapterFrameworkType modelType = AdapterFrameworkType::FRAMEWORK_UNKNOWN;
    UpdateType updateType = UpdateType::PLUGIN;
    // Aging fields (optional in json, agingDays 0 means not configured)
    int32_t agingDays = 0;
    // Explicit 0 / negative / invalid type in json, reported for DFX.
    bool agingDaysMisconfigured = false;
    // System-basic models are never aged out.
    bool isSystemBasic = false;
    std::string hash;  // runtime checksum used for ZIP verification
};

// Metadata describing an available model package/version.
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
    // Reason the engine paused a transfer (MMSError), 0 when it paused for no
    // network cause. Only meaningful with DOWNLOAD_PAUSE.
    int32_t pauseErr = 0;
    bool operator == (const ModelUpdateCallbackInfo &other) const
    {
        return pluginVersionId == other.pluginVersionId;
    }
};

using ModelDownloadCallback = std::function<void(const ModelUpdateCallbackInfo& info)>;

} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_INTERFACES_ADAPTER_MODEL_DOWNLOAD_TYPES_H
