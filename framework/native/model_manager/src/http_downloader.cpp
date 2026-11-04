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

#include "http_downloader.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sys/stat.h>

#include <curl/curl.h>
#include <cJSON.h>
#include "ffrt.h"

#include "common.h"
#include "file_utils.h"
#include "mms_error_code.h"
#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
constexpr const char *MMS_HTTP_QUEUE = "MMSHttpDownload";
constexpr int32_t CONNECT_TIMEOUT_SECONDS = 15;
constexpr int32_t LOW_SPEED_LIMIT_BPS = 1;
constexpr int32_t LOW_SPEED_TIME_SECONDS = 30;
constexpr long HTTP_OK = 200;
constexpr long HTTP_PARTIAL_CONTENT = 206;
constexpr int32_t DOWNLOAD_FINISH_PROGRESS = 100;
constexpr const char *PART_SUFFIX = ".part";

// Per-transfer context shared with libcurl callbacks.
struct TransferContext {
    const ModelConfig *config = nullptr;
    ModelDownloadCallback callback;
    CURL *easyHandle = nullptr;
    FILE *file = nullptr;
    bool resume = false;
    long responseCode = 0;
    int lastProgress = -1;
    const std::atomic<bool> *paused = nullptr;
    const std::atomic<bool> *canceled = nullptr;
};

size_t WriteCallback(char *data, size_t size, size_t nmemb, void *userData)
{
    auto *ctx = static_cast<TransferContext *>(userData);
    if (ctx->file == nullptr) {
        return 0;
    }
    size_t written = fwrite(data, size, nmemb, ctx->file);
    return written * size;
}

size_t HeaderCallback(char *data, size_t size, size_t nmemb, void *userData)
{
    auto *ctx = static_cast<TransferContext *>(userData);
    // CURL sets CURLINFO_RESPONSE_CODE by the time each header line is
    // delivered; the last value before the body is the effective code
    // (200 = full content, 206 = partial content for a Range request).
    long code = 0;
    CURL *handle = static_cast<CURL *>(ctx->easyHandle);
    if (curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &code) == CURLE_OK && code != 0) {
        ctx->responseCode = code;
    }
    return size * nmemb;
}

int ProgressCallback(void *userData, curl_off_t downloadTotal, curl_off_t downloadNow,
    curl_off_t uploadTotal, curl_off_t uploadNow)
{
    auto *ctx = static_cast<TransferContext *>(userData);
    if (ctx->canceled != nullptr && ctx->canceled->load()) {
        return 1;  // abort, caller discards the partial file
    }
    if (ctx->paused != nullptr && ctx->paused->load()) {
        return 1;  // abort cooperatively, partial file kept for resume
    }
    if (downloadTotal > 0 && ctx->callback != nullptr) {
        int progress = static_cast<int>(downloadNow * DOWNLOAD_FINISH_PROGRESS / downloadTotal);
        if (progress > DOWNLOAD_FINISH_PROGRESS) {
            progress = DOWNLOAD_FINISH_PROGRESS;
        }
        if (progress != ctx->lastProgress) {
            ctx->lastProgress = progress;
            ModelUpdateCallbackInfo info;
            info.pluginName = ctx->config->modelName;
            info.currentPluginVersion = ctx->config->modelVersionCode;
            info.status = ModelUpgradeStatus::DOWNLOADING;
            info.progress = progress;
            ctx->callback(info);
        }
    }
    return 0;
}

void EmitStatus(TransferContext &ctx, ModelUpgradeStatus status, int progress)
{
    if (ctx.callback == nullptr) {
        return;
    }
    ModelUpdateCallbackInfo info;
    info.pluginName = ctx.config->modelName;
    info.currentPluginVersion = ctx.config->modelVersionCode;
    info.status = status;
    info.progress = progress;
    ctx.callback(info);
}

// Keys of the cloud version descriptor returned by versionUrl.
constexpr const char *VK_VERSION_CODE = "versionCode";
constexpr const char *VK_PACKAGE_URL = "packageUrl";
constexpr const char *VK_CHECKSUM = "checksum";
constexpr const char *VK_PACKAGE_SIZE = "packageSize";

size_t BodyWriteCallback(char *data, size_t size, size_t nmemb, void *userData)
{
    auto *body = static_cast<std::string *>(userData);
    size_t length = size * nmemb;
    body->append(data, length);
    return length;
}
}  // namespace

HttpDownloader &HttpDownloader::GetInstance()
{
    static HttpDownloader instance;
    return instance;
}

int32_t HttpDownloader::QueryVersion(const ModelConfig &config, ModelVersionInfo &latest)
{
    latest = ModelVersionInfo{};
    if (config.versionUrl.empty()) {
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }

    CURL *handle = curl_easy_init();
    if (handle == nullptr) {
        MMS_LOGE("curl_easy_init failed for version query");
        return static_cast<int32_t>(MMSError::MANAGE_E_CLOUD_ROM_CHECK_VERSION_FAILED);
    }

    std::string body;
    long responseCode = 0;
    curl_easy_setopt(handle, CURLOPT_URL, config.versionUrl.c_str());
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, BodyWriteCallback);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, &body);
    curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(handle, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, static_cast<long>(CONNECT_TIMEOUT_SECONDS));
    curl_easy_setopt(handle, CURLOPT_FAILONERROR, 1L);

    CURLcode code = curl_easy_perform(handle);
    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &responseCode);
    curl_easy_cleanup(handle);
    if (code != CURLE_OK || responseCode != HTTP_OK || body.empty()) {
        MMS_LOGE("Query version failed, code: %{public}d, http: %{public}ld",
            static_cast<int>(code), responseCode);
        return static_cast<int32_t>(MMSError::MANAGE_E_CLOUD_ROM_CHECK_VERSION_FAILED);
    }

    cJSON *root = cJSON_Parse(body.c_str());
    if (root == nullptr) {
        MMS_LOGE("Parse version descriptor failed");
        return static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR);
    }

    int32_t ret = static_cast<int32_t>(MMSError::E_OK);
    const cJSON *version = cJSON_GetObjectItemCaseSensitive(root, VK_VERSION_CODE);
    const cJSON *packageUrl = cJSON_GetObjectItemCaseSensitive(root, VK_PACKAGE_URL);
    const cJSON *checksum = cJSON_GetObjectItemCaseSensitive(root, VK_CHECKSUM);
    const cJSON *packageSize = cJSON_GetObjectItemCaseSensitive(root, VK_PACKAGE_SIZE);
    if (!cJSON_IsString(version)) {
        MMS_LOGE("Version descriptor missing required fields");
        ret = static_cast<int32_t>(MMSError::MANAGE_E_MISSING_REQUIRED_FIELD);
    } else {
        latest.pluginName = config.modelName;
        latest.pluginVersionCode = version->valuestring;
        latest.pluginVersionId = version->valuestring;
        // packageUrl is optional; when absent the caller keeps the download URL
        // already derived from the configured server base URL.
        if (cJSON_IsString(packageUrl)) {
            latest.pluginPackageUrl = packageUrl->valuestring;
        }
        if (cJSON_IsString(checksum)) {
            latest.pluginChecksum = checksum->valuestring;
        }
        if (cJSON_IsNumber(packageSize) && packageSize->valuedouble >= 0) {
            latest.pluginPackageSize = static_cast<uint64_t>(packageSize->valuedouble);
        }
    }
    cJSON_Delete(root);
    return ret;
}

std::string HttpDownloader::GetZipPath(const ModelConfig &config) const
{
    const std::string &dir = config.packagePath.empty() ? config.downloadPath : config.packagePath;
    return FileUtils::NormalizePath(dir + "/" + config.modelName + ".zip");
}

std::string HttpDownloader::GetPartPath(const ModelConfig &config) const
{
    return GetZipPath(config) + PART_SUFFIX;
}

int32_t HttpDownloader::Start(const ModelConfig &config, const ModelDownloadCallback &callback,
                              const HttpPrepareCallback &prepare)
{
    if (config.downloadUrl.empty() || config.downloadPath.empty() || config.packagePath.empty()) {
        MMS_LOGE("Missing downloadUrl, downloadPath or packagePath for model");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        activeModel_ = config.modelName;
        paused_.store(false);
        canceled_.store(false);
    }
    static const bool curlInitialized = []() {
        CURLcode code = curl_global_init(CURL_GLOBAL_ALL);
        if (code != CURLE_OK) {
            MMS_LOGE("curl_global_init failed: %{public}d", static_cast<int>(code));
            return false;
        }
        return true;
    }();
    if (!curlInitialized) {
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
    }
    static ffrt::queue queue(MMS_HTTP_QUEUE);
    // The whole resolve-then-download chain runs on the dedicated queue, so
    // the IPC caller returns immediately and never blocks on network I/O.
    queue.submit([this, config, callback, prepare]() {
        this->RunResolveAndDownload(config, callback, prepare);
    });
    return static_cast<int32_t>(MMSError::E_OK);
}

void HttpDownloader::RunResolveAndDownload(ModelConfig config, ModelDownloadCallback callback,
                                           HttpPrepareCallback prepare)
{
    TransferContext notify;
    notify.config = &config;
    notify.callback = callback;

    ModelVersionInfo latest;
    bool hasDescriptor = false;
    if (!config.versionUrl.empty()) {
        if (QueryVersion(config, latest) == static_cast<int32_t>(MMSError::E_OK)) {
            hasDescriptor = true;
        } else {
            // A failed check must not block a download triggered by address.
            MMS_LOGW("Version query failed, fall back to configured address");
        }
    }

    // Let the manager apply the resolved descriptor and decide whether the
    // cloud version is a real update. When there is no prepare hook (e.g. an
    // internal direct call), proceed as before.
    bool shouldDownload = true;
    if (prepare != nullptr) {
        shouldDownload = prepare(config, hasDescriptor ? latest : ModelVersionInfo{});
    }
    if (!shouldDownload) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (activeModel_ == config.modelName) {
            activeModel_.clear();
        }
        EmitStatus(notify, ModelUpgradeStatus::NO_UPDATE, 0);
        return;
    }

    RunDownload(config, callback);
}

int32_t HttpDownloader::Pause(const ModelConfig &config)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (activeModel_ != config.modelName) {
        return static_cast<int32_t>(MMSError::E_TASK_NOT_FOUND);
    }
    paused_.store(true);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t HttpDownloader::Cancel(const ModelConfig &config)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (activeModel_ != config.modelName) {
        return static_cast<int32_t>(MMSError::E_TASK_NOT_FOUND);
    }
    canceled_.store(true);
    return static_cast<int32_t>(MMSError::E_OK);
}

void HttpDownloader::RunDownload(ModelConfig config, ModelDownloadCallback callback)
{
    std::string partPath = GetPartPath(config);
    int32_t ret = PerformTransfer(config, callback);

    // Keep the active flag set only while this model owns the transfer.
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (activeModel_ == config.modelName) {
            activeModel_.clear();
        }
    }

    std::string zipPath = GetZipPath(config);
    TransferContext ctx;
    ctx.config = &config;
    ctx.callback = callback;

    if (canceled_.load()) {
        FileUtils::DeleteFile(partPath);
        EmitStatus(ctx, ModelUpgradeStatus::DOWNLOAD_CANCEL, 0);
        return;
    }
    if (paused_.load()) {
        EmitStatus(ctx, ModelUpgradeStatus::DOWNLOAD_PAUSE, 0);
        return;
    }
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        EmitStatus(ctx, ModelUpgradeStatus::DOWNLOAD_FAIL, 0);
        return;
    }

    // Publish the completed package atomically for the install pipeline.
    if (FileUtils::IsExistPath(zipPath) && !FileUtils::DeleteFile(zipPath)) {
        MMS_LOGE("Failed to remove stale zip before publish");
        EmitStatus(ctx, ModelUpgradeStatus::DOWNLOAD_FAIL, 0);
        return;
    }
    if (rename(partPath.c_str(), zipPath.c_str()) != 0) {
        MMS_LOGE("Publish zip failed, errno: %{public}d", errno);
        EmitStatus(ctx, ModelUpgradeStatus::DOWNLOAD_FAIL, 0);
        return;
    }
    EmitStatus(ctx, ModelUpgradeStatus::DOWNLOAD_SUCCESS, DOWNLOAD_FINISH_PROGRESS);
}

int32_t HttpDownloader::PerformTransfer(const ModelConfig &config, const ModelDownloadCallback &callback)
{
    if (!FileUtils::CreateDirectory(config.packagePath, MODEL_FILE_DIR_PERMISSION)) {
        MMS_LOGE("Create package staging directory failed");
        return static_cast<int32_t>(MMSError::E_DIRECTORY_CREATE_FAILED);
    }

    std::string partPath = GetPartPath(config);
    curl_off_t resumeFrom = 0;
    struct stat partStat = {};
    if (stat(partPath.c_str(), &partStat) == 0 && S_ISREG(partStat.st_mode) && partStat.st_size > 0) {
        resumeFrom = partStat.st_size;
    }

    CURL *handle = curl_easy_init();
    if (handle == nullptr) {
        MMS_LOGE("curl_easy_init failed");
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
    }

    TransferContext ctx;
    ctx.config = &config;
    ctx.callback = callback;
    ctx.resume = resumeFrom > 0;
    ctx.paused = &paused_;
    ctx.canceled = &canceled_;
    ctx.easyHandle = handle;

    const char *openMode = ctx.resume ? "ab" : "wb";
    ctx.file = fopen(partPath.c_str(), openMode);
    if (ctx.file == nullptr) {
        MMS_LOGE("Open part file failed, errno: %{public}d", errno);
        curl_easy_cleanup(handle);
        return static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED);
    }

    curl_easy_setopt(handle, CURLOPT_URL, config.downloadUrl.c_str());
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, WriteCallback);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, &ctx);
    curl_easy_setopt(handle, CURLOPT_HEADERFUNCTION, HeaderCallback);
    curl_easy_setopt(handle, CURLOPT_HEADERDATA, &ctx);
    curl_easy_setopt(handle, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(handle, CURLOPT_XFERINFOFUNCTION, ProgressCallback);
    curl_easy_setopt(handle, CURLOPT_XFERINFODATA, &ctx);
    curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(handle, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, static_cast<long>(CONNECT_TIMEOUT_SECONDS));
    curl_easy_setopt(handle, CURLOPT_LOW_SPEED_LIMIT, static_cast<long>(LOW_SPEED_LIMIT_BPS));
    curl_easy_setopt(handle, CURLOPT_LOW_SPEED_TIME, static_cast<long>(LOW_SPEED_TIME_SECONDS));
    curl_easy_setopt(handle, CURLOPT_FAILONERROR, 1L);
    if (resumeFrom > 0) {
        curl_easy_setopt(handle, CURLOPT_RESUME_FROM_LARGE, resumeFrom);
    }

    CURLcode code = curl_easy_perform(handle);

    // A server that ignores Range replies 200 with the whole body; restart the
    // file from scratch in that case rather than appending duplicate content.
    if (ctx.resume && ctx.responseCode == HTTP_OK) {
        MMS_LOGW("Server ignored Range and returned full content, restarting download");
    }

    int32_t result = static_cast<int32_t>(MMSError::E_OK);
    if (code != CURLE_OK) {
        // Aborted by our own progress callback for pause/cancel is handled by
        // the caller via the flags; everything else is a real failure.
        if (!paused_.load() && !canceled_.load()) {
            MMS_LOGE("curl perform failed, code: %{public}d, msg: %{public}s",
                static_cast<int>(code), curl_easy_strerror(code));
            result = static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
        }
    } else if (ctx.responseCode != HTTP_OK && ctx.responseCode != HTTP_PARTIAL_CONTENT) {
        MMS_LOGE("Unexpected HTTP status: %{public}ld", ctx.responseCode);
        result = static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
    } else if (ctx.resume && ctx.responseCode == HTTP_OK) {
        // Full content was delivered but appended to stale bytes: truncate and
        // report failure so the next attempt re-downloads cleanly.
        result = static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
    }

    if (fclose(ctx.file) != 0) {
        MMS_LOGW("Close part file failed");
    }
    if (!FileUtils::ChmodFileOrDir(partPath.c_str(), MODEL_FILE_PERMISSION)) {
        MMS_LOGW("Chmod part file failed");
    }
    if (ctx.resume && ctx.responseCode == HTTP_OK) {
        FileUtils::DeleteFile(partPath);
    }
    curl_easy_cleanup(handle);
    return result;
}

}  // namespace ModelManagerService
}  // namespace OHOS
