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

#include <string>
#include <vector>
#include "model_download_types.h"

namespace OHOS {
namespace ModelManagerService {

// Pure download/install lifecycle boundary. It is intentionally independent
// of configuration management: configuration and downloading are two separate
// selection dimensions (config backend by cloud server descriptor, download
// backend by the adapter SO). A concrete adapter implements this interface and
// is exposed through the factory symbols in the adapter component.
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
    // Verify the signature of a downloaded plugin package (e.g. PKCS7). The
    // concrete verification implementation stays out of this component; the
    // adapter SO provides it. Returns E_OK when the package is trusted.
    virtual int32_t VerifyPluginPackage(const std::string &packagePath) = 0;
};

} // namespace ModelManagerService
} // namespace OHOS

#endif // I_MODEL_DOWNLOAD_ADAPTER_H
