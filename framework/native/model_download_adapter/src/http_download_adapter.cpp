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

#include "http_download_adapter.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <sys/stat.h>

#include <curl/curl.h>
#include <cJSON.h>
#include "ffrt.h"

#include "model_version_utils.h"
#include "common.h"
#include "file_utils.h"
#include "mms_curl_setup_guard.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "mms_sha256_hasher.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
// Up to MAX_CONCURRENT_TRANSFERS downloads transfer in parallel, one per
// named FFRT queue; the manager enforces the same cap through its active set.
constexpr int32_t MAX_CONCURRENT_TRANSFERS = 3;
constexpr const char *MMS_HTTP_QUEUE_NAMES[MAX_CONCURRENT_TRANSFERS] = {
    "MMSHttpDownload0", "MMSHttpDownload1", "MMSHttpDownload2"
};
constexpr int32_t CONNECT_TIMEOUT_SECONDS = 15;
constexpr int32_t LOW_SPEED_LIMIT_BPS = 1;
constexpr int32_t LOW_SPEED_TIME_SECONDS = 30;
constexpr long HTTP_OK = 200;
constexpr long HTTP_PARTIAL_CONTENT = 206;
constexpr long HTTP_REQUESTED_RANGE_NOT_SATISFIABLE = 416;
constexpr int32_t DOWNLOAD_FINISH_PROGRESS = 100;
constexpr const char *PART_SUFFIX = ".part";
// A transfer runs at most twice: the second attempt is the from-zero restart
// used when the server rejected the stored resume offset.
constexpr int32_t MAX_TRANSFER_ATTEMPTS = 2;

constexpr const char *KEY_VERSION_CODE = "versionCode";
constexpr const char *KEY_CHECKSUM = "checksum";
constexpr const char *KEY_PACKAGE_SIZE = "packageSize";
constexpr const char *KEY_MODEL_TYPE = "modelType";
constexpr const char *MODEL_TYPE_MSL = "MSL";

size_t BodyWriteCallback(char *data, size_t size, size_t nmemb, void *userData)
{
    auto *body = static_cast<std::string *>(userData);
    size_t length = size * nmemb;
    body->append(data, length);
    return length;
}

// Picks the next queue of the pool in round-robin order. Live transfers hold
// consecutive indices, so they never share a queue and stay parallel.
// ffrt::queue is neither copyable nor movable, so the pool is stored as an
// array of unique_ptr and initialized lazily on first call.
ffrt::queue &PickDownloadQueue()
{
    static std::array<std::unique_ptr<ffrt::queue>, MAX_CONCURRENT_TRANSFERS> downloadQueues = [] {
        std::array<std::unique_ptr<ffrt::queue>, MAX_CONCURRENT_TRANSFERS> queues;
        for (int32_t i = 0; i < MAX_CONCURRENT_TRANSFERS; ++i) {
            queues[i] = std::make_unique<ffrt::queue>(MMS_HTTP_QUEUE_NAMES[i]);
        }
        return queues;
    }();
    static std::atomic<size_t> queueIndex{0};
    return *downloadQueues[queueIndex.fetch_add(1, std::memory_order_relaxed) %
        static_cast<size_t>(MAX_CONCURRENT_TRANSFERS)];
}

// Applies options shared by the version query and package transfer.
void ConfigureCommonRequest(CURL *handle)
{
    curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(handle, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, static_cast<long>(CONNECT_TIMEOUT_SECONDS));
    curl_easy_setopt(handle, CURLOPT_FAILONERROR, 1L);
    std::string caBundlePath = HttpDownloadAdapter::GetCaBundlePath();
    if (!caBundlePath.empty()) {
        curl_easy_setopt(handle, CURLOPT_CAINFO, caBundlePath.c_str());
    }
}

// Per-transfer context shared with libcurl callbacks. It holds no pointer
// into activeTransfers_: a newer transfer of the same model may erase the
// shared entry at any time, so the callbacks ask the owner instead.
struct TransferContext {
    const ModelConfig *config = nullptr;
    ModelDownloadCallback callback;
    CURL *easyHandle = nullptr;
    FILE *file = nullptr;
    bool resume = false;
    long responseCode = 0;
    int lastProgress = -1;
    // Set for package transfers (not for the version query) so the callbacks
    // can notice pause/cancel and that a newer transfer took the model over.
    HttpDownloadAdapter *owner = nullptr;
    uint64_t generation = 0;
    // Set only while curl_easy_perform() sets up the connection: the write
    // callback ends the serialized connection setup when the body starts
    // (see CurlSetupGuard). It points to an object on the stack of the
    // transfer and is cleared before that frame ends.
    CurlSetupGuard *setupGuard = nullptr;
};

size_t WriteCallback(char *data, size_t size, size_t nmemb, void *userData)
{
    auto *ctx = static_cast<TransferContext *>(userData);
    // The first bytes of the body have arrived: this request is connected
    // and the next one may set up its connection.
    if (ctx->setupGuard != nullptr) {
        ctx->setupGuard->Release();
        ctx->setupGuard = nullptr;
    }
    if (ctx->file == nullptr) {
        return 0;
    }
    // Nothing is written once the transfer is paused, canceled or superseded:
    // the part file has to stay an exact prefix of the package, also for the
    // newer transfer that resumes from (or truncates) it.
    if (ctx->owner->IsTransferAborted(ctx->config->modelName, ctx->generation)) {
        return 0;  // makes curl stop with CURLE_WRITE_ERROR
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
    if (ctx->owner->IsTransferAborted(ctx->config->modelName, ctx->generation)) {
        return 1;  // paused/canceled: abort cooperatively; superseded: step aside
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

void EmitStatus(const ModelConfig &config, const ModelDownloadCallback &callback,
                ModelUpgradeStatus status, int progress)
{
    if (callback == nullptr) {
        return;
    }
    ModelUpdateCallbackInfo info;
    info.pluginName = config.modelName;
    info.currentPluginVersion = config.modelVersionCode;
    info.status = status;
    info.progress = progress;
    callback(info);
}

// Populates latest from the parsed descriptor. Returns false when the required
// versionCode field is missing, or modelType is absent/unsupported.
bool FillVersionInfo(const ModelConfig &config, const cJSON *root, ModelVersionInfo &latest)
{
    const cJSON *modelType = cJSON_GetObjectItemCaseSensitive(root, KEY_MODEL_TYPE);
    if (!cJSON_IsString(modelType) ||
        std::string(modelType->valuestring) != MODEL_TYPE_MSL) {
        MMS_LOGE("Unsupported modelType in version descriptor for: %{public}s", config.modelName.c_str());
        return false;
    }
    const cJSON *version = cJSON_GetObjectItemCaseSensitive(root, KEY_VERSION_CODE);
    if (!cJSON_IsString(version)) {
        return false;
    }
    latest.pluginName = config.modelName;
    latest.pluginVersionCode = version->valuestring;
    latest.pluginVersionId = version->valuestring;
    const cJSON *checksum = cJSON_GetObjectItemCaseSensitive(root, KEY_CHECKSUM);
    if (cJSON_IsString(checksum)) {
        latest.pluginChecksum = checksum->valuestring;
    }
    const cJSON *packageSize = cJSON_GetObjectItemCaseSensitive(root, KEY_PACKAGE_SIZE);
    if (cJSON_IsNumber(packageSize) && packageSize->valuedouble >= 0) {
        latest.pluginPackageSize = static_cast<uint64_t>(packageSize->valuedouble);
    }
    return true;
}

// Fills the fields that every package transfer has in common: the model and
// its callback, the generation that tells the callbacks which transfer they
// belong to, and the adapter that owns the transfer. The libcurl handle, the
// resume flag and the part file are set by the caller.
void InitTransferContext(TransferContext &ctx, const ModelConfig &config, const ModelDownloadCallback &callback,
    uint64_t generation, HttpDownloadAdapter *owner)
{
    ctx.config = &config;
    ctx.callback = callback;
    ctx.owner = owner;
    ctx.generation = generation;
}

// Opens the part file for write ("wb") or resume ("ab"). Writes are unbuffered
// so that the file length is always exactly what was received: a newer
// transfer that supersedes this one reads the length as its resume offset and
// must never see bytes of the old transfer arrive afterwards.
FILE *OpenPartFile(const TransferContext &ctx, const std::string &partPath)
{
    FILE *file = fopen(partPath.c_str(), ctx.resume ? "ab" : "wb");
    if (file != nullptr) {
        setvbuf(file, nullptr, _IONBF, 0);
    }
    return file;
}

void ConfigureTransferRequest(CURL *handle, const ModelConfig &config, TransferContext &ctx,
                              curl_off_t resumeFrom)
{
    curl_easy_setopt(handle, CURLOPT_URL, config.downloadUrl.c_str());
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, WriteCallback);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, &ctx);
    curl_easy_setopt(handle, CURLOPT_HEADERFUNCTION, HeaderCallback);
    curl_easy_setopt(handle, CURLOPT_HEADERDATA, &ctx);
    curl_easy_setopt(handle, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(handle, CURLOPT_XFERINFOFUNCTION, ProgressCallback);
    curl_easy_setopt(handle, CURLOPT_XFERINFODATA, &ctx);
    curl_easy_setopt(handle, CURLOPT_LOW_SPEED_LIMIT, static_cast<long>(LOW_SPEED_LIMIT_BPS));
    curl_easy_setopt(handle, CURLOPT_LOW_SPEED_TIME, static_cast<long>(LOW_SPEED_TIME_SECONDS));
    if (resumeFrom > 0) {
        curl_easy_setopt(handle, CURLOPT_RESUME_FROM_LARGE, resumeFrom);
    }
}

// Evaluates the curl/HTTP result of a transfer. Pause/cancel abort is left to
// the caller flags; returns E_OK only for valid content.
int32_t EvaluateTransferResult(CURLcode code, const TransferContext &ctx)
{
    if (code != CURLE_OK) {
        // Stopped by pause/cancel (the caller decides the terminal status) or
        // superseded by a newer transfer (the caller reports nothing).
        if (ctx.owner->IsTransferAborted(ctx.config->modelName, ctx.generation)) {
            return static_cast<int32_t>(MMSError::E_OK);
        }
        MMS_LOGE("curl perform failed, code: %{public}d, msg: %{public}s",
            static_cast<int>(code), curl_easy_strerror(code));
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
    }
    if (ctx.responseCode != HTTP_OK && ctx.responseCode != HTTP_PARTIAL_CONTENT) {
        MMS_LOGE("Unexpected HTTP status: %{public}ld", ctx.responseCode);
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
    }
    // Resume request answered with full content: the stored offset was not
    // honoured. Whether this ends the download or restarts it from zero is
    // decided by the caller (see IsResumeOffsetRejected).
    if (ctx.resume && ctx.responseCode == HTTP_OK) {
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

// Returns the existing part file size to resume from, or 0 for a fresh start.
curl_off_t GetResumeOffset(const std::string &partPath)
{
    struct stat partStat = {};
    if (stat(partPath.c_str(), &partStat) == 0 && S_ISREG(partStat.st_mode) && partStat.st_size > 0) {
        return static_cast<curl_off_t>(partStat.st_size);
    }
    return 0;
}

// True when the server did not continue the transfer at the stored offset.
// libcurl reports every answer without a usable Content-Range to a resume
// request as CURLE_RANGE_ERROR (Range ignored: full content with 200; or the
// offset refused with 416). The remaining cases are the two ways curl can
// still hand back control without having continued the part file. Such a
// part file cannot be completed as it is; the caller restarts it from zero
// (design D-3, layer 1). Transfer errors that say nothing about the offset
// (connection loss, timeouts, aborts) are deliberately not rejected: the
// partial file stays usable for a later resume.
bool IsResumeOffsetRejected(CURLcode code, const TransferContext &ctx)
{
    if (!ctx.resume) {
        return false;
    }
    if (code == CURLE_RANGE_ERROR) {
        return true;
    }
    if (code == CURLE_OK) {
        return ctx.responseCode != HTTP_PARTIAL_CONTENT;
    }
    return code == CURLE_HTTP_RETURNED_ERROR && ctx.responseCode == HTTP_REQUESTED_RANGE_NOT_SATISFIABLE;
}

// Closes and chmods the part file and releases the handle. A part file whose
// offset was rejected is dropped, so nothing unusable is left behind; the
// from-zero restart that follows creates it again.
void FinalizePartFile(const TransferContext &ctx, const std::string &partPath, CURL *handle, bool dropPart)
{
    if (fclose(ctx.file) != 0) {
        MMS_LOGW("Close part file failed");
    }
    if (dropPart) {
        FileUtils::DeleteFile(partPath);
    } else if (!FileUtils::ChmodFileOrDir(partPath.c_str(), MODEL_FILE_PERMISSION)) {
        MMS_LOGW("Chmod part file failed");
    }
    curl_easy_cleanup(handle);
}

// Verifies the whole-ZIP SHA-256. Used on the download worker, where the
// resolved descriptor's checksum is known, so no checksum has to be synced back
// to the manager.
int32_t VerifyFileHash(const std::string &filePath, const std::string &expectedHash)
{
    std::string actualHash;
    int32_t ret = MmsSha256FileHasher::Calculate(filePath, actualHash);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to calculate SHA-256 of downloaded package");
        return ret;
    }
    std::string lowerActual = actualHash;
    std::string lowerExpected = expectedHash;
    std::transform(lowerActual.begin(), lowerActual.end(), lowerActual.begin(), ::tolower);
    std::transform(lowerExpected.begin(), lowerExpected.end(), lowerExpected.begin(), ::tolower);
    if (lowerActual != lowerExpected) {
        MMS_LOGE("Downloaded package checksum mismatch");
        return static_cast<int32_t>(MMSError::E_MODEL_VERIFY_FAILED);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}
}  // namespace

HttpDownloadAdapter &HttpDownloadAdapter::GetInstance()
{
    static HttpDownloadAdapter instance;
    return instance;
}

// ---------------------------------------------------------------------------
// Download lifecycle
// ---------------------------------------------------------------------------
int32_t HttpDownloadAdapter::QueryVersion(const ModelConfig &config, ModelVersionInfo &latest)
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
    ConfigureCommonRequest(handle);

    CURLcode code;
    {
        // The response is small; the guard ends with the request.
        CurlSetupGuard setupGuard;
        code = curl_easy_perform(handle);
    }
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
    if (!FillVersionInfo(config, root, latest)) {
        MMS_LOGE("Version descriptor missing required fields");
        ret = static_cast<int32_t>(MMSError::MANAGE_E_MISSING_REQUIRED_FIELD);
    }
    cJSON_Delete(root);
    return ret;
}

bool HttpDownloadAdapter::ApplyResolvedVersion(ModelConfig &config, const ModelVersionInfo &latest)
{
    // Prefer the version resolved from version.json; when the descriptor cannot
    // be fetched/parsed, fall back to the target derived locally from the
    // support list.
    std::string targetCode = latest.pluginVersionCode;
    if (targetCode.empty()) {
        targetCode = config.modelVersionCode;
    }
    ModelVersion cloud = ParseModelVersion(targetCode);
    if (!cloud.valid) {
        MMS_LOGE("No valid HTTPS target version for model: %{public}s", config.modelName.c_str());
        return false;
    }

    // A download proceeds only when the target is strictly newer than the
    // installed baseline. A model that was never installed (invalid baseline or
    // v0.0.0) is always downloadable; same/older descriptors (e.g. re-publishing
    // an older minor) result in NO_UPDATE instead of a redundant download.
    ModelVersion installed = ParseModelVersion(config.installedVersion.empty()
                                                   ? config.modelVersionCode
                                                   : config.installedVersion);
    bool notInstalled = !installed.valid || installed.major == 0;
    bool strictlyNewer = cloud.major > installed.major ||
                         (cloud.major == installed.major &&
                          (cloud.minor > installed.minor ||
                           (cloud.minor == installed.minor && cloud.patch > installed.patch)));
    if (!notInstalled && !strictlyNewer) {
        MMS_LOGI("HTTPS version %{public}s is not newer than installed %{public}s, skip",
            targetCode.c_str(), config.installedVersion.c_str());
        return false;
    }

    // No descriptor resolved (version.json fetch failed): keep the locally
    // derived target (already a valid version + default URL, no checksum).
    // Whether the package may be requested without a checksum is decided by
    // the caller (RunResolveAndDownload).
    if (latest.pluginVersionCode.empty()) {
        return true;
    }
    // The version descriptor for a major publishes that major's latest minor.
    // Retarget to the exact version/checksum it provides and use the matching
    // underscore install directory.
    config.modelVersionCode = latest.pluginVersionCode;
    config.downloadChecksum = latest.pluginChecksum;
    config.hash = latest.pluginChecksum;
    ModelVersion resolved = ParseModelVersion(config.modelVersionCode);
    std::string versionDir = resolved.valid
        ? FormatModelVersionDir(resolved.major, resolved.minor, resolved.patch)
        : config.modelVersionCode;
    config.downloadPath = FileUtils::NormalizePath(config.otaPath + "/" + versionDir + "/");
    return true;
}

int32_t HttpDownloadAdapter::Download(const ModelConfig &config, const ModelDownloadCallback &callback)
{
    if (config.downloadUrl.empty() || config.downloadPath.empty() || config.packagePath.empty()) {
        MMS_LOGE("Missing downloadUrl, downloadPath or packagePath for model");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    uint64_t generation = 0;
    {
        std::lock_guard<std::mutex> guard(transferMutex_);
        TransferFlags &flags = activeTransfers_[config.modelName];
        flags.paused.store(false);
        flags.canceled.store(false);
        ++transferGeneration_;
        flags.generation = transferGeneration_;
        generation = flags.generation;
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
    // The whole resolve-then-download chain runs on one queue of the pool, so
    // the IPC caller returns immediately and never blocks on network I/O.
    ffrt::queue &queue = PickDownloadQueue();
    queue.submit([this, config, callback, generation]() {
        this->RunResolveAndDownload(config, callback, generation);
    });
    return static_cast<int32_t>(MMSError::E_OK);
}

void HttpDownloadAdapter::RunResolveAndDownload(ModelConfig config, ModelDownloadCallback callback,
    uint64_t generation)
{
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

    // A cancel/pause may have arrived while the version query (up to the
    // connect timeout) was in flight. Honor it before touching the package.
    if (IsTransferFlagSet(config.modelName, generation, false)) {
        ReleaseActiveTransfer(config.modelName, generation);
        EmitStatus(config, callback, ModelUpgradeStatus::DOWNLOAD_CANCEL, 0);
        return;
    }
    if (IsTransferFlagSet(config.modelName, generation, true)) {
        ReleaseActiveTransfer(config.modelName, generation);
        EmitStatus(config, callback, ModelUpgradeStatus::DOWNLOAD_PAUSE, 0);
        return;
    }

    // A newer transfer may have taken the model over while the version query
    // (up to the connect timeout) was in flight: step aside without
    // reporting anything.
    if (!OwnsTransfer(config.modelName, generation)) {
        return;
    }

    if (!ApplyResolvedVersion(config, hasDescriptor ? latest : ModelVersionInfo{})) {
        // NO_UPDATE: no transfer owns the model anymore, release the entry.
        ReleaseActiveTransfer(config.modelName, generation);
        EmitStatus(config, callback, ModelUpgradeStatus::NO_UPDATE, 0);
        return;
    }

    // Integrity gate: a package is installed only after its SHA-256 matched a
    // checksum, and for a cloud model the checksum comes from its version
    // descriptor. Without a checksum the package would be installed
    // unverified, so nothing is requested. A part file that exists is left as
    // it is: a later request that knows the checksum resumes and verifies it.
    // - The descriptor was not obtained (no descriptor URL, network error,
    //   throttling, not found): the download stage failed before any package
    //   request and is reported like every other failed download.
    // - The descriptor was obtained but carries no checksum: a failure of the
    //   install chain, reported like a checksum mismatch (EB-5).
    if (config.downloadChecksum.empty()) {
        MMS_LOGE("No checksum for model %{public}s (%{public}s): package not requested", config.modelName.c_str(),
            hasDescriptor ? "descriptor without checksum" : "descriptor not obtained");
        ReleaseActiveTransfer(config.modelName, generation);
        EmitStatus(config, callback,
            hasDescriptor ? ModelUpgradeStatus::INSTALL_FAILED : ModelUpgradeStatus::DOWNLOAD_FAIL, 0);
        return;
    }

    RunDownload(config, callback, generation);
    // RunDownload covers the success/fail/pause/cancel terminals; release the
    // active-task entry here so every path leaves a consistent state.
    ReleaseActiveTransfer(config.modelName, generation);
}

bool HttpDownloadAdapter::OwnsTransfer(const std::string &modelName, uint64_t generation)
{
    std::lock_guard<std::mutex> guard(transferMutex_);
    auto it = activeTransfers_.find(modelName);
    return it != activeTransfers_.end() && it->second.generation == generation;
}

bool HttpDownloadAdapter::IsTransferAborted(const std::string &modelName, uint64_t generation)
{
    std::lock_guard<std::mutex> guard(transferMutex_);
    auto it = activeTransfers_.find(modelName);
    if (it == activeTransfers_.end() || it->second.generation != generation) {
        return true;  // superseded by a newer transfer of the same model
    }
    return it->second.paused.load() || it->second.canceled.load();
}

bool HttpDownloadAdapter::IsTransferFlagSet(const std::string &modelName, uint64_t generation, bool paused)
{
    std::lock_guard<std::mutex> guard(transferMutex_);
    auto it = activeTransfers_.find(modelName);
    if (it == activeTransfers_.end() || it->second.generation != generation) {
        return false;
    }
    return paused ? it->second.paused.load() : it->second.canceled.load();
}

void HttpDownloadAdapter::ReleaseActiveTransfer(const std::string &modelName, uint64_t generation)
{
    std::lock_guard<std::mutex> guard(transferMutex_);
    auto it = activeTransfers_.find(modelName);
    if (it != activeTransfers_.end() && it->second.generation == generation) {
        activeTransfers_.erase(it);
    }
}

int32_t HttpDownloadAdapter::Pause(const ModelConfig &config)
{
    std::lock_guard<std::mutex> guard(transferMutex_);
    auto it = activeTransfers_.find(config.modelName);
    if (it == activeTransfers_.end()) {
        return static_cast<int32_t>(MMSError::E_TASK_NOT_FOUND);
    }
    it->second.paused.store(true);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t HttpDownloadAdapter::Cancel(const ModelConfig &config)
{
    std::lock_guard<std::mutex> guard(transferMutex_);
    auto it = activeTransfers_.find(config.modelName);
    if (it == activeTransfers_.end()) {
        return static_cast<int32_t>(MMSError::E_TASK_NOT_FOUND);
    }
    it->second.canceled.store(true);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t HttpDownloadAdapter::Delete(const ModelConfig &config)
{
    // The built-in path installs directly under the version directory.
    if (!config.downloadPath.empty()) {
        FileUtils::DeleteDir(config.downloadPath);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t HttpDownloadAdapter::GetUpdateInfo(const ModelConfig &config, ModelDownloadInfo &info)
{
    // Built-in HTTPS update info is derived locally from the support list and
    // the installed baseline (no network).
    ModelVersion installed = ParseModelVersion(config.installedVersion.empty()
                                                   ? config.modelVersionCode
                                                   : config.installedVersion);
    if (!installed.valid || installed.major == 0) {
        ModelVersion latest = GetLatestVersion(config.supportVersions);
        if (!latest.valid) {
            return static_cast<int32_t>(MMSError::E_OK);
        }
        std::string versionDir = FormatModelVersionDir(latest.major, latest.minor, latest.patch);
        info.SetVersion(FormatModelVersion(latest.major, latest.minor, latest.patch))
            .SetPath(FileUtils::NormalizePath(config.otaPath + "/" + versionDir))
            .SetStatus(ModelStatus::NEED_UPDATE);
        return static_cast<int32_t>(MMSError::E_OK);
    }
    ModelVersion latest = GetLatestVersionForMajor(config.supportVersions, installed.major);
    if (latest.valid && (latest.minor > installed.minor ||
        (latest.minor == installed.minor && latest.patch > installed.patch))) {
        std::string versionDir = FormatModelVersionDir(latest.major, latest.minor, latest.patch);
        info.SetVersion(FormatModelVersion(latest.major, latest.minor, latest.patch))
            .SetPath(FileUtils::NormalizePath(config.otaPath + "/" + versionDir))
            .SetStatus(ModelStatus::NEED_UPDATE);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t HttpDownloadAdapter::RegisterDownloadCallback(const ModelConfig &config,
                                                      const ModelDownloadCallback &callback)
{
    // The built-in HTTPS path always receives its callback through Download();
    // a separately registered callback is not required. Accept the call so the
    // CloudROM-style registration path stays compatible.
    (void)config;
    (void)callback;
    return static_cast<int32_t>(MMSError::E_OK);
}

void HttpDownloadAdapter::RunDownload(ModelConfig config, ModelDownloadCallback callback, uint64_t generation)
{
    const std::string partPath = GetPartPath(config);
    const std::string zipPath = GetZipPath(config);
    // A part file that exists before the transfer makes this a resumed
    // download. Its bytes were never verified (EB-4): when the assembled
    // package fails the checksum, the package is downloaded once more from
    // offset 0 in the same download (design D-3, layer 2).
    bool resumed = GetResumeOffset(partPath) > 0;
    while (true) {
        int32_t ret = PerformTransfer(config, callback, generation);

        // The active-task entry is released by RunResolveAndDownload after this
        // method returns, covering every terminal path in one place.

        // Superseded while transferring: the newer transfer owns the part file
        // and the callback stream now, so nothing is published or reported
        // here (invariant I-3: no callback of an old generation lands after
        // its abort).
        if (!OwnsTransfer(config.modelName, generation)) {
            return;
        }
        if (IsTransferFlagSet(config.modelName, generation, false)) {
            FileUtils::DeleteFile(partPath);
            EmitStatus(config, callback, ModelUpgradeStatus::DOWNLOAD_CANCEL, 0);
            return;
        }
        if (IsTransferFlagSet(config.modelName, generation, true)) {
            EmitStatus(config, callback, ModelUpgradeStatus::DOWNLOAD_PAUSE, 0);
            return;
        }
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            EmitStatus(config, callback, ModelUpgradeStatus::DOWNLOAD_FAIL, 0);
            return;
        }

        // Publish the completed package atomically for the install pipeline.
        if (FileUtils::IsExistPath(zipPath) && !FileUtils::DeleteFile(zipPath)) {
            MMS_LOGE("Failed to remove stale zip before publish");
            EmitStatus(config, callback, ModelUpgradeStatus::DOWNLOAD_FAIL, 0);
            return;
        }
        if (rename(partPath.c_str(), zipPath.c_str()) != 0) {
            MMS_LOGE("Publish zip failed, errno: %{public}d", errno);
            EmitStatus(config, callback, ModelUpgradeStatus::DOWNLOAD_FAIL, 0);
            return;
        }

        // Verify the resolved checksum here on the worker (it is known only
        // inside this built-in adapter), so the manager never needs to learn
        // the resolved checksum. RunResolveAndDownload starts a transfer only
        // with a checksum, so an empty one never passes here.
        if (VerifyFileHash(zipPath, config.downloadChecksum) == static_cast<int32_t>(MMSError::E_OK)) {
            EmitStatus(config, callback, ModelUpgradeStatus::DOWNLOAD_SUCCESS, DOWNLOAD_FINISH_PROGRESS);
            return;
        }
        FileUtils::DeleteFile(zipPath);
        if (resumed) {
            MMS_LOGW("Resumed package of %{public}s failed the checksum, downloading the whole package again",
                config.modelName.c_str());
            resumed = false;
            continue;
        }
        // A whole package that does not match the cloud checksum is a failed
        // verification of the install chain (EB-5): reported as INSTALL_FAILED,
        // which the manager maps to MANAGE_E_MODEL_INSTALL_FAILED.
        MMS_LOGE("Checksum verification failed for model: %{public}s", config.modelName.c_str());
        EmitStatus(config, callback, ModelUpgradeStatus::INSTALL_FAILED, 0);
        return;
    }
}

int32_t HttpDownloadAdapter::PerformTransfer(const ModelConfig &config,
                                             const ModelDownloadCallback &callback, uint64_t generation)
{
    if (!FileUtils::CreateDirectory(config.packagePath, MODEL_FILE_DIR_PERMISSION)) {
        MMS_LOGE("Create package staging directory failed");
        return static_cast<int32_t>(MMSError::E_DIRECTORY_CREATE_FAILED);
    }

    std::string partPath = GetPartPath(config);
    curl_off_t resumeFrom = GetResumeOffset(partPath);
    if (resumeFrom > 0) {
        MMS_LOGI("Resume download of %{public}s from offset %{public}lld", config.modelName.c_str(),
            static_cast<long long>(resumeFrom));
    }
    int32_t result = static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
    for (int32_t attempt = 0; attempt < MAX_TRANSFER_ATTEMPTS; ++attempt) {
        CURL *handle = curl_easy_init();
        if (handle == nullptr) {
            MMS_LOGE("curl_easy_init failed");
            return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
        }

        TransferContext ctx;
        ctx.easyHandle = handle;
        ctx.resume = resumeFrom > 0;
        InitTransferContext(ctx, config, callback, generation, this);

        // "ab" continues the part file at the resume offset; "wb" truncates
        // it, which is exactly the from-zero restart used as fallback.
        ctx.file = OpenPartFile(ctx, partPath);
        if (ctx.file == nullptr) {
            MMS_LOGE("Open part file failed, errno: %{public}d", errno);
            curl_easy_cleanup(handle);
            return static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED);
        }

        ConfigureCommonRequest(handle);
        ConfigureTransferRequest(handle, config, ctx, resumeFrom);
        CURLcode code;
        {
            // Name resolution of the lite libcurl is not thread-safe, so the
            // connection setups of concurrent requests run one after the
            // other; the write callback releases the guard once the body of
            // the final response starts (see CurlSetupGuard).
            CurlSetupGuard setupGuard;
            ctx.setupGuard = &setupGuard;
            code = curl_easy_perform(handle);
            ctx.setupGuard = nullptr;
        }
        bool offsetRejected = IsResumeOffsetRejected(code, ctx);
        result = EvaluateTransferResult(code, ctx);
        FinalizePartFile(ctx, partPath, handle, offsetRejected);
        // E_OK belongs to a completed transfer or to one aborted by
        // pause/cancel, which the caller handles. Only a rejected offset that
        // was not aborted is retried, and only while this transfer still owns
        // the model.
        if (!offsetRejected || result == static_cast<int32_t>(MMSError::E_OK) ||
            attempt + 1 >= MAX_TRANSFER_ATTEMPTS || !OwnsTransfer(config.modelName, generation)) {
            break;
        }
        MMS_LOGW("Server rejected the resume offset, restarting the download from zero");
        resumeFrom = 0;
    }
    return result;
}

std::string HttpDownloadAdapter::GetZipPath(const ModelConfig &config) const
{
    const std::string &dir = config.packagePath.empty() ? config.downloadPath : config.packagePath;
    return FileUtils::NormalizePath(dir + "/" + config.modelName + ".zip");
}

std::string HttpDownloadAdapter::GetPartPath(const ModelConfig &config) const
{
    return GetZipPath(config) + PART_SUFFIX;
}

// ---- Unsupported by the default HTTPS adapter ----
int32_t HttpDownloadAdapter::CheckModelInfo(ModelConfig &config, std::vector<ModelVersionInfo> &versions)
{
    (void)config;
    versions.clear();
    return static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT);
}

int32_t HttpDownloadAdapter::RegisterAutoUpgrade(const ModelConfig &config)
{
    (void)config;
    return static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT);
}

int32_t HttpDownloadAdapter::Install(const std::vector<ModelConfig> &configs, const std::vector<int32_t> &fds)
{
    (void)configs;
    (void)fds;
    return static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT);
}

}  // namespace ModelManagerService
}  // namespace OHOS
