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

#ifndef HTTP_DOWNLOADER_H
#define HTTP_DOWNLOADER_H

#include <atomic>
#include <functional>
#include <mutex>
#include <string>

#include "i_model_download_adapter.h"
#include "model_config_manager.h"

namespace OHOS {
namespace ModelManagerService {

// Built-in open-source HTTP(S) downloader backed by libcurl. It is used only
// when ModelConfig.downloadUrl is non-empty, so that a model package can be
// fetched from a real cloud address without relying on the closed-source
// download adapter.
//
// The download runs on an FFRT worker; progress and terminal events are
// reported through the same ModelDownloadCallback the adapter uses, allowing
// ModelDownloadManager to reuse its existing state machine.
class HttpDownloader {
public:
    static HttpDownloader &GetInstance();

    // Starts (or resumes) the download described by config. The model package
    // is written to the "<downloadPath>/<modelName>.zip" location expected by
    // the install pipeline. Returns E_OK once the task is scheduled.
    int32_t Start(const ModelConfig &config, const ModelDownloadCallback &callback);

    // Cooperative pause: the running transfer is aborted after the current
    // write. The partially downloaded file is kept for HTTP Range resume.
    int32_t Pause(const ModelConfig &config);

    // Aborts the transfer and removes the partial file.
    int32_t Cancel(const ModelConfig &config);

private:
    HttpDownloader() = default;
    ~HttpDownloader() = default;
    HttpDownloader(const HttpDownloader &) = delete;
    HttpDownloader &operator=(const HttpDownloader &) = delete;
    HttpDownloader(HttpDownloader &&) = delete;
    HttpDownloader &operator=(HttpDownloader &&) = delete;

    void RunDownload(ModelConfig config, ModelDownloadCallback callback);
    int32_t PerformTransfer(const ModelConfig &config, const ModelDownloadCallback &callback);

    std::string GetZipPath(const ModelConfig &config) const;
    std::string GetPartPath(const ModelConfig &config) const;

    std::mutex mutex_;
    std::string activeModel_;
    std::atomic<bool> paused_{false};
    std::atomic<bool> canceled_{false};
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // HTTP_DOWNLOADER_H
