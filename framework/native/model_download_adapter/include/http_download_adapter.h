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
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "i_model_download_adapter.h"

namespace OHOS {
namespace ModelManagerService {

// Default download adapter backed by libcurl. It is built into the
// model_manager_service component (mms_utils) and wired directly by
// MmsExtendLoader through the IModelDownloadAdapter factory symbols.
//
// It implements the IModelDownloadAdapter download lifecycle only. HTTPS
// configuration management (install_models.json persistence, installed-version
// preferences, runtime URL derivation) stays in the model manager service.
//
// Capabilities this adapter does not provide (fd-based Install and
// RegisterAutoUpgrade) simply return an error code. Each download runs on an
// FFRT worker taken from a small queue pool (several transfers proceed in
// parallel); progress and terminal events are reported through
// ModelDownloadCallback, so the manager reuses its state machine per model.
class HttpDownloadAdapter : public IModelDownloadAdapter {
public:
    static HttpDownloadAdapter &GetInstance();

    // Starts (or resumes) the download described by config. The whole
    // "resolve version -> download" pipeline runs asynchronously on one queue
    // of the HTTP FFRT pool, so the IPC thread never blocks. Returns E_OK
    // once the pipeline is scheduled.
    int32_t Download(const ModelConfig &config, const ModelDownloadCallback &callback) override;
    int32_t Pause(const ModelConfig &config) override;
    int32_t Cancel(const ModelConfig &config) override;
    int32_t Delete(const ModelConfig &config) override;
    int32_t GetUpdateInfo(const ModelConfig &config, ModelDownloadInfo &info) override;
    int32_t RegisterDownloadCallback(const ModelConfig &config, const ModelDownloadCallback &callback) override;

    // True while the transfer started with this generation still owns
    // modelName, i.e. no newer Download() superseded it. A superseded
    // transfer neither publishes its file nor reports anything.
    bool OwnsTransfer(const std::string &modelName, uint64_t generation);
    // True when the transfer with this generation has to stop: it was paused
    // or canceled, or a newer Download() superseded it. The libcurl
    // callbacks ask this on every call (under transferMutex_) instead of
    // holding a pointer into the active set, which a newer transfer may
    // change at any time.
    bool IsTransferAborted(const std::string &modelName, uint64_t generation);

    // PEM bundle with the CA certificates that verify the HTTPS server, or an
    // empty string when libcurl keeps its built-in store. The lite port names
    // the bundle installed with the component; the standard system names none.
    static std::string GetCaBundlePath();

    // ---- Unsupported by the default HTTPS adapter ----
    int32_t CheckModelInfo(ModelConfig &config, std::vector<ModelVersionInfo> &versions) override;
    int32_t RegisterAutoUpgrade(const ModelConfig &config) override;
    int32_t Install(const std::vector<ModelConfig> &configs, const std::vector<int32_t> &fds) override;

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
    // Applies the integrity gate (a package is requested only when a checksum
    // is known) after the descriptor was resolved, then runs the download.
    void RunResolveAndDownload(ModelConfig config, ModelDownloadCallback callback, uint64_t generation);
    void RunDownload(ModelConfig config, ModelDownloadCallback callback, uint64_t generation);
    int32_t PerformTransfer(const ModelConfig &config, const ModelDownloadCallback &callback,
        uint64_t generation);
    std::string GetZipPath(const ModelConfig &config) const;
    std::string GetPartPath(const ModelConfig &config) const;
    // Per-model pause/cancel flags plus the generation of the transfer that
    // currently owns the entry. Guarded by transferMutex_.
    struct TransferFlags {
        std::atomic<bool> paused{false};
        std::atomic<bool> canceled{false};
        uint64_t generation = 0;
    };
    // Reads one flag of the transfer that owns modelName at the given
    // generation; a superseded transfer (generation mismatch) reads as false.
    bool IsTransferFlagSet(const std::string &modelName, uint64_t generation, bool paused);
    // Releases the active-task entry when this transfer (same generation)
    // still owns it. Must run on every terminal path (including NO_UPDATE and
    // a cancel/pause arriving during the version query) so later Pause/Cancel
    // calls never hit a stale entry of a newer transfer.
    void ReleaseActiveTransfer(const std::string &modelName, uint64_t generation);

    std::mutex transferMutex_;
    std::map<std::string, TransferFlags> activeTransfers_;
    uint64_t transferGeneration_ = 0;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // HTTP_DOWNLOAD_ADAPTER_H
