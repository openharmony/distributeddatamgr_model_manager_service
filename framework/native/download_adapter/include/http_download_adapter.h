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

#ifndef HTTP_DOWNLOAD_ADAPTER_H
#define HTTP_DOWNLOAD_ADAPTER_H

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "i_model_download_adapter.h"
#include "model_config_manager.h"

namespace OHOS {
namespace ModelManagerService {

// Built-in download adapter backed by libcurl. It is used only when no vendor
// download adapter SO (libdcas_adapter.z.so) is present, so that an HTTPS model
// package can be fetched from a real cloud address via the built-in path.
//
// It implements the IModelDownloadAdapter download lifecycle only. HTTPS
// configuration management (install_models.json persistence, installed-version
// preferences, runtime URL derivation) belongs to CloudConfigManager, which
// implements IModelConfigManager independently.
//
// Capabilities the built-in download path does not provide (fd-based Install,
// RegisterAutoUpgrade, GetAuthAppName) simply return an error code / empty
// value. The download runs on an FFRT worker; progress and terminal events are
// reported through the same ModelDownloadCallback the vendor adapter uses, so
// the manager reuses its single state machine.
class HttpDownloadAdapter : public IModelDownloadAdapter {
public:
    static HttpDownloadAdapter &GetInstance();

    // Starts (or resumes) the download described by config. The whole
    // "resolve version -> download" pipeline runs asynchronously on the
    // dedicated HTTP FFRT queue, so the IPC thread never blocks. Returns E_OK
    // once the pipeline is scheduled.
    int32_t Download(const ModelConfig &config, const ModelDownloadCallback &callback) override;
    int32_t Pause(const ModelConfig &config) override;
    int32_t Cancel(const ModelConfig &config) override;
    int32_t Delete(const ModelConfig &config) override;
    int32_t GetUpdateInfo(const ModelConfig &config, ModelDownloadInfo &info) override;
    int32_t RegisterDownloadCallback(const ModelConfig &config, const ModelDownloadCallback &callback) override;

    // ---- Unsupported by the built-in path ----
    int32_t CheckModelInfo(ModelConfig &config, std::vector<ModelVersionInfo> &versions) override;
    int32_t RegisterAutoUpgrade(const ModelConfig &config) override;
    int32_t Install(const std::vector<ModelConfig> &configs, const std::vector<int32_t> &fds) override;
    std::string GetAuthAppName() override;

private:
    HttpDownloadAdapter() = default;
    ~HttpDownloadAdapter() override = default;

    HttpDownloadAdapter(const HttpDownloadAdapter &) = delete;
    HttpDownloadAdapter &operator=(const HttpDownloadAdapter &) = delete;
    HttpDownloadAdapter(HttpDownloadAdapter &&) = delete;
    HttpDownloadAdapter &operator=(HttpDownloadAdapter &&) = delete;

    // ---- download pipeline ----
    // Queries config.versionUrl and fills the newest published descriptor.
    int32_t QueryVersion(const ModelConfig &config, ModelVersionInfo &latest);
    // Applies the resolved descriptor (version/checksum/dir) to config and
    // decides whether the target is a real update. Returns false when the cloud
    // shows no newer version (the caller then emits NO_UPDATE).
    bool ApplyResolvedVersion(ModelConfig &config, const ModelVersionInfo &latest);
    void RunResolveAndDownload(ModelConfig config, ModelDownloadCallback callback);
    void RunDownload(ModelConfig config, ModelDownloadCallback callback);
    int32_t PerformTransfer(const ModelConfig &config, const ModelDownloadCallback &callback);
    std::string GetZipPath(const ModelConfig &config) const;
    std::string GetPartPath(const ModelConfig &config) const;

    std::mutex transferMutex_;
    std::string activeModel_;
    std::atomic<bool> paused_{false};
    std::atomic<bool> canceled_{false};
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // HTTP_DOWNLOAD_ADAPTER_H
