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

#include "cloud_config_manager.h"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>

#include <curl/curl.h>
#include <cJSON.h>
#include "ffrt.h"

#include "common.h"
#include "common_utils.h"
#include "file_utils.h"
#include "http_download_adapter.h"
#include "mms_curl_setup_guard.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "model_status_manager.h"
#include "preference_manager.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
constexpr const char *CLOUD_REFRESH_QUEUE = "MmsCloudConfig";
constexpr int64_t REFRESH_INTERVAL_SEC = 24 * 60 * 60;
constexpr int32_t CONNECT_TIMEOUT_SECONDS = 15;
constexpr int32_t TRANSFER_TIMEOUT_SECONDS = 30;
constexpr long HTTP_OK = 200;

constexpr const char *KEY_MODELLIST = "modellist";
constexpr const char *KEY_MODEL_NAME = "modelName";
constexpr const char *KEY_ENABLE = "enable";
constexpr const char *KEY_SUPPORT_VERSIONS = "supportVersions";
constexpr const char *KEY_UPDATE_TYPE = "updateType";
constexpr const char *KEY_SERVER_BASE_URL = "serverBaseUrl";

// Backup of install_models.json, kept only while the file is being rewritten.
// Its own name keeps it apart from the Local manager's model_ota_config backup.
constexpr const char *INSTALL_MODEL_LIST_BACKUP = "install_models_backup.json";
// Write-status preferences of install_models.json and its backup. They follow
// the Local manager's naming convention but are independent keys, so the two
// config files never share a write status.
constexpr const char *INSTALL_LIST_STATUS_KEY = "dcas_model_install_list";
constexpr const char *INSTALL_LIST_BACKUP_STATUS_KEY = "dcas_model_install_list_backup";

int32_t GetConfigStatus(const char *key)
{
    int32_t value = static_cast<int32_t>(ConfigFileStatus::NOEXIST);
    PreferenceManager::GetInstance().GetPreferenceInt(key, value, value);
    return value;
}

int32_t SetConfigStatus(const char *key, ConfigFileStatus status)
{
    return PreferenceManager::GetInstance().SetPreferenceInt(key, static_cast<int32_t>(status));
}

std::string GetInstallModelsPath()
{
    return MMS_SERVICE_BOX_PATH + MMS_INSTALL_MODEL_LIST;
}

std::string GetInstallModelsBackupPath()
{
    return MMS_SERVICE_BOX_PATH + INSTALL_MODEL_LIST_BACKUP;
}

// Makes the data of an existing file durable. The write-status keys are
// persisted synchronously (preferences FlushSync), so the content they vouch
// for has to reach the storage first: otherwise a power loss shortly after
// "ready" can leave an incomplete file next to a complete status, or a
// partial backup next to a restore that trusts it.
bool SyncFileData(const std::string &path)
{
    int32_t fd = open(path.c_str(), O_RDONLY);
    if (fd < 0) {
        MMS_LOGE("Open %{public}s for sync failed, errno: %{public}d", path.c_str(), errno);
        return false;
    }
    int32_t rc = fsync(fd);
    close(fd);
    if (rc != 0) {
        MMS_LOGE("Sync %{public}s failed, errno: %{public}d", path.c_str(), errno);
        return false;
    }
    return true;
}

// Writes content to the install models file, truncating it. Returns
// MANAGE_E_FILE_OPEN_FAILED when the file cannot be opened and E_FAULT when
// the content cannot be written; on success the data is in the file but not
// durable yet.
int32_t WriteInstallModelsContent(const std::string &path, const std::string &content)
{
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        MMS_LOGE("Open install models file for write failed");
        return static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED);
    }
    out << content;
    out.flush();
    out.close();
    if (!out) {
        MMS_LOGE("Write install models file failed");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

// Replaces the content of the install models file: the list is marked
// MODIFYING, the content is written, made durable and given its permission,
// and the list is marked READY. A failed step stops with E_FAULT (or with
// the error of the write) and leaves the list in the state of that step, so
// that the caller can roll the write back.
int32_t RewriteInstallModelsFile(const std::string &path, const std::string &content)
{
    if (SetConfigStatus(INSTALL_LIST_STATUS_KEY, ConfigFileStatus::MODIFYING) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to write install list status to modifying");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    int32_t ret = WriteInstallModelsContent(path, content);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    // Durable before the status says "ready" (see SyncFileData).
    if (!SyncFileData(path)) {
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    if (!FileUtils::ChmodFileOrDir(path.c_str(), CONFIG_FILE_PERMISSION)) {
        MMS_LOGE("Failed to set install models file permission");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    if (SetConfigStatus(INSTALL_LIST_STATUS_KEY, ConfigFileStatus::READY) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to write install list status to ready");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

// Spelling of each update type in install_models.json.
const char *UpdateTypeToString(UpdateType type)
{
    switch (type) {
        case UpdateType::PLUGIN:
            return UPDATE_TYPE_PLUGIN.c_str();
        case UpdateType::CLOUD_ROM:
            return UPDATE_TYPE_CLOUD_ROM.c_str();
        case UpdateType::HTTPS:
        default:
            return UPDATE_TYPE_HTTPS.c_str();
    }
}

// Serializes one entry of the install table into a cJSON object. Returns
// nullptr when cJSON cannot allocate the entry.
cJSON *SerializeInstallEntry(const ModelConfig &stored)
{
    cJSON *entry = cJSON_CreateObject();
    cJSON *versions = cJSON_CreateArray();
    if (entry == nullptr || versions == nullptr) {
        cJSON_Delete(entry);
        cJSON_Delete(versions);
        return nullptr;
    }
    for (const auto &value : stored.supportVersions) {
        cJSON *item = cJSON_CreateString(value.c_str());
        if (item != nullptr) {
            cJSON_AddItemToArray(versions, item);
        }
    }
    cJSON_AddStringToObject(entry, KEY_MODEL_NAME, stored.modelName.c_str());
    cJSON_AddBoolToObject(entry, KEY_ENABLE, stored.modelEnable);
    cJSON_AddItemToObject(entry, KEY_SUPPORT_VERSIONS, versions);
    // Keep the type of built-in PLUGIN/CLOUD_ROM entries; only the type
    // that was actually stored is written back.
    cJSON_AddStringToObject(entry, KEY_UPDATE_TYPE, UpdateTypeToString(stored.updateType));
    return entry;
}

// Serializes the install table into the content of install_models.json.
// Returns false when the table cannot be serialized; content is only
// replaced on success.
bool SerializeInstallModels(const std::map<std::string, ModelConfig> &configs, std::string &content)
{
    cJSON *root = cJSON_CreateObject();
    cJSON *array = cJSON_CreateArray();
    if (root == nullptr || array == nullptr || !cJSON_AddItemToObject(root, KEY_MODELLIST, array)) {
        cJSON_Delete(array);
        cJSON_Delete(root);
        return false;
    }
    for (const auto &[name, stored] : configs) {
        cJSON *entry = SerializeInstallEntry(stored);
        if (entry == nullptr) {
            cJSON_Delete(root);
            MMS_LOGE("Serialize install models failed");
            return false;
        }
        cJSON_AddItemToArray(array, entry);
    }
    char *jsonStr = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (jsonStr == nullptr) {
        MMS_LOGE("Serialize install models failed");
        return false;
    }
    content = jsonStr;
    cJSON_free(jsonStr);
    return true;
}

// Inverse of UpdateTypeToString. A legacy spelling that is not known is read
// as PLUGIN, which is how every non-HTTPS entry used to be loaded.
UpdateType ParseUpdateType(const std::string &value)
{
    if (value == UPDATE_TYPE_HTTPS) {
        return UpdateType::HTTPS;
    }
    if (value == UPDATE_TYPE_PLUGIN) {
        return UpdateType::PLUGIN;
    }
    if (value == UPDATE_TYPE_CLOUD_ROM) {
        return UpdateType::CLOUD_ROM;
    }
    return UpdateType::PLUGIN;
}

bool IsValidString(const cJSON *item)
{
    return cJSON_IsString(item) && item->valuestring != nullptr && item->valuestring[0] != '\0';
}

// The descriptor of a built-in entry: everything the install table does not
// own (the table owns the name, the enable flag, the support versions and the
// type; the install version lives in the preferences). Runtime-only fields
// are not copied.
void CopyBuiltInDescriptor(const ModelConfig &from, ModelConfig &to)
{
    to.romPath = from.romPath;
    to.otaPath = from.otaPath;
    to.serviceName = from.serviceName;
    to.cloudVersion = from.cloudVersion;
    to.modelFiles = from.modelFiles;
    to.usingServices = from.usingServices;
    to.romInstall = from.romInstall;
    to.network = from.network;
    to.modelType = from.modelType;
}

// Keeps only entries that match the "v<major>.<minor>.<patch>" format (the
// underscore path spelling is accepted too).
void ParseSupportVersions(const cJSON *arrayItem, std::vector<std::string> &out)
{
    out.clear();
    if (!cJSON_IsArray(arrayItem)) {
        return;
    }
    cJSON *element = nullptr;
    cJSON_ArrayForEach(element, arrayItem) {
        if (cJSON_IsString(element) && element->valuestring != nullptr && element->valuestring[0] != '\0') {
            if (ParseModelVersion(element->valuestring).valid) {
                out.emplace_back(element->valuestring);
            }
        }
    }
}

// Joins base + relative path ensuring exactly one separating slash.
std::string JoinUrl(const std::string &base, const std::string &relative)
{
    std::string left = base;
    if (!left.empty() && left.back() == '/') {
        left.pop_back();
    }
    if (relative.empty()) {
        return left + "/";
    }
    return left + "/" + relative;
}

size_t StringWriteCallback(char *data, size_t size, size_t nmemb, void *userData)
{
    auto *body = static_cast<std::string *>(userData);
    size_t length = size * nmemb;
    body->append(data, length);
    return length;
}

int64_t GetWallTimeSeconds()
{
    return static_cast<int64_t>(std::time(nullptr));
}

// Small GET over curl; caller already enforces Wi-Fi.
int32_t HttpGetString(const std::string &url, std::string &body)
{
    CURL *handle = curl_easy_init();
    if (handle == nullptr) {
        return static_cast<int32_t>(MMSError::MANAGE_E_CLOUD_ROM_CHECK_VERSION_FAILED);
    }
    long responseCode = 0;
    curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, StringWriteCallback);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, &body);
    curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(handle, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, static_cast<long>(CONNECT_TIMEOUT_SECONDS));
    curl_easy_setopt(handle, CURLOPT_TIMEOUT, static_cast<long>(TRANSFER_TIMEOUT_SECONDS));
    curl_easy_setopt(handle, CURLOPT_FAILONERROR, 1L);
    // This handle is created here and not by the download adapter, so the CA
    // bundle has to be named here as well: the libcurl of the small system has
    // no default bundle and cannot verify the server without it.
    std::string caBundlePath = HttpDownloadAdapter::GetCaBundlePath();
    if (!caBundlePath.empty()) {
        curl_easy_setopt(handle, CURLOPT_CAINFO, caBundlePath.c_str());
    }
    CURLcode code;
    {
        // The response is small; the guard ends with the request.
        CurlSetupGuard setupGuard;
        code = curl_easy_perform(handle);
    }
    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &responseCode);
    curl_easy_cleanup(handle);
    if (code != CURLE_OK || responseCode != HTTP_OK || body.empty()) {
        MMS_LOGE("Failed to fetch support_models.json, url=%{public}s code=%{public}d http=%{public}ld",
            url.c_str(), static_cast<int>(code), responseCode);
        return static_cast<int32_t>(MMSError::MANAGE_E_CLOUD_ROM_CHECK_VERSION_FAILED);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

// Builds a cloud model config from one modellist entry. Returns false when the
// entry is not a downloadable HTTPS model (invalid name / non-HTTPS type).
bool BuildHttpsEntry(const cJSON *element, ModelConfig &config, bool strictType)
{
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(element, KEY_MODEL_NAME);
    if (!IsValidString(name)) {
        return false;
    }
    const cJSON *updateType = cJSON_GetObjectItemCaseSensitive(element, KEY_UPDATE_TYPE);
    if (strictType && (!cJSON_IsString(updateType) ||
                       std::string(updateType->valuestring) != UPDATE_TYPE_HTTPS)) {
        return false;
    }
    config.modelName = name->valuestring;
    config.modelEnable = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(element, KEY_ENABLE));
    config.updateType = UpdateType::HTTPS;
    ParseSupportVersions(cJSON_GetObjectItemCaseSensitive(element, KEY_SUPPORT_VERSIONS),
                         config.supportVersions);
    return true;
}

// Merges one parsed entry into the accumulated list. isNew is set when the
// entry is a brand-new model and becomesCloud when a built-in entry
// (PLUGIN/CLOUD_ROM) is listed by the cloud from now on; the caller
// initialises the status of both kinds.
void MergeEntryInto(std::vector<ModelConfig> &merged, const ModelConfig &incoming, bool &isNew, bool &becomesCloud)
{
    auto it = std::find_if(merged.begin(), merged.end(),
        [&incoming](const ModelConfig &c) { return c.modelName == incoming.modelName; });
    isNew = false;
    becomesCloud = false;
    if (it == merged.end()) {
        merged.push_back(incoming);
        isNew = true;
        return;
    }
    // Existing: refresh enable/supportVersions, preserve installVersion.
    it->modelEnable = incoming.modelEnable;
    if (it->updateType != UpdateType::HTTPS) {
        // The cloud now lists a built-in entry: from here on it is a cloud
        // (HTTPS) entry, so the built-in descriptor (ROM path, model files,
        // pre-install flag) is dropped in this merge instead of living on in
        // memory until the next reload. The parsed cloud entry carries the
        // default descriptor.
        CopyBuiltInDescriptor(incoming, *it);
        becomesCloud = true;
    }
    it->updateType = UpdateType::HTTPS;
    it->supportVersions = incoming.supportVersions;
}

// Fetches the support list, merges it and initializes status of new models.
// Returns SUCCESS, FAILED_FETCH (HTTP error) or FAILED_PARSE (bad JSON).
RefreshResult CloudFetchAndMerge(const std::string &baseUrl)
{
    std::string url = JoinUrl(baseUrl, MMS_CLOUD_SUPPORT_LIST);
    std::string body;
    if (HttpGetString(url, body) != static_cast<int32_t>(MMSError::E_OK)) {
        return RefreshResult::FAILED_FETCH;
    }
    std::vector<std::string> newModels;
    if (CloudConfigManager::GetInstance().MergeSupportList(body, newModels) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Fetched support_models.json but failed to parse it, url=%{public}s", url.c_str());
        return RefreshResult::FAILED_PARSE;
    }
    PreferenceManager::GetInstance().SetPreferenceInt64(
        PREF_KEY_CLOUD_REFRESH_TIME, GetWallTimeSeconds());
    for (const auto &name : newModels) {
        ModelStatusManager::GetInstance().SetModelStatus(name, ModelStatus::UNDOWNLOADED);
    }
    return RefreshResult::SUCCESS;
}
}  // namespace

// ---------------------------------------------------------------------------
// CloudConfigManager: instance + IModelConfigManager config persistence
// ---------------------------------------------------------------------------
CloudConfigManager &CloudConfigManager::GetInstance()
{
    static CloudConfigManager instance;
    return instance;
}

std::string CloudConfigManager::GetInstallVersionPrefKey(const std::string &modelName) const
{
    return PREF_KEY_INSTALL_VERSION_PREFIX + modelName;
}

std::string CloudConfigManager::ReadInstallVersion(const std::string &modelName, UpdateType type) const
{
    std::string value;
    PreferenceManager::GetInstance().GetPreferenceString(
        GetInstallVersionPrefKey(modelName), value, MMS_MODEL_VERSION_UNINSTALLED);
    // The built-in version spelling is not "v<major>.<minor>.<patch>"; only
    // the "not installed" marker is interpreted for a carried-over entry.
    if (type != UpdateType::HTTPS) {
        return (value.empty() || value == MMS_MODEL_VERSION_UNINSTALLED) ? MMS_MODEL_VERSION_UNINSTALLED : value;
    }
    ModelVersion parsed = ParseModelVersion(value);
    if (!parsed.valid) {
        return MMS_MODEL_VERSION_UNINSTALLED;
    }
    return FormatModelVersion(parsed.major, parsed.minor, parsed.patch);
}

int32_t CloudConfigManager::WriteInstallVersion(const std::string &modelName, const std::string &version)
{
    return PreferenceManager::GetInstance().SetPreferenceString(GetInstallVersionPrefKey(modelName), version);
}

int32_t CloudConfigManager::ReadServerBaseUrl()
{
    cJSON *root = nullptr;
    std::ifstream fileStream(MMS_CLOUD_SERVER_CONFIG_PATH, std::ios::in | std::ios::binary);
    if (!fileStream.is_open()) {
        MMS_LOGE("Cloud server config not found: %{public}s", MMS_CLOUD_SERVER_CONFIG_PATH.c_str());
        return static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED);
    }
    std::stringstream buffer;
    buffer << fileStream.rdbuf();
    root = cJSON_Parse(buffer.str().c_str());
    if (root == nullptr) {
        MMS_LOGE("Parse cloud server config failed");
        return static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR);
    }
    const cJSON *url = cJSON_GetObjectItemCaseSensitive(root, KEY_SERVER_BASE_URL);
    if (!IsValidString(url)) {
        cJSON_Delete(root);
        MMS_LOGE("serverBaseUrl missing or invalid");
        return static_cast<int32_t>(MMSError::MANAGE_E_MISSING_REQUIRED_FIELD);
    }
    serverBaseUrl_ = url->valuestring;
    if (serverBaseUrl_.back() != '/') {
        serverBaseUrl_.push_back('/');
    }
    cJSON_Delete(root);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t CloudConfigManager::LoadInstallModelsFile()
{
    installModelConfigs_.clear();
    std::string path = MMS_SERVICE_BOX_PATH + MMS_INSTALL_MODEL_LIST;
    std::ifstream fileStream(path, std::ios::in | std::ios::binary);
    if (!fileStream.is_open()) {
        MMS_LOGI("Install models file not exist yet: %{public}s", path.c_str());
        return static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED);
    }
    std::stringstream buffer;
    buffer << fileStream.rdbuf();
    cJSON *root = cJSON_Parse(buffer.str().c_str());
    if (root == nullptr) {
        MMS_LOGE("Parse install models file failed");
        return static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR);
    }
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(root, KEY_MODELLIST);
    if (!cJSON_IsArray(list)) {
        cJSON_Delete(root);
        MMS_LOGE("install_models.json missing modellist array");
        return static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR);
    }
    int32_t count = 0;
    cJSON *element = nullptr;
    cJSON_ArrayForEach(element, list) {
        ModelConfig config;
        if (!BuildHttpsEntry(element, config, false)) {
            MMS_LOGW("Skip model entry with invalid name");
            continue;
        }
        // The file may carry built-in PLUGIN/CLOUD_ROM entries next to the
        // HTTPS ones: keep the stored type (legacy unknown values read as
        // PLUGIN). A missing type keeps the HTTPS default set above.
        const cJSON *updateType = cJSON_GetObjectItemCaseSensitive(element, KEY_UPDATE_TYPE);
        if (IsValidString(updateType)) {
            config.updateType = ParseUpdateType(updateType->valuestring);
        }
        // installVersion is the runtime installed baseline, kept in preferences.
        config.modelVersionCode = ReadInstallVersion(config.modelName, config.updateType);
        installModelConfigs_[config.modelName] = config;
        ++count;
    }
    cJSON_Delete(root);
    MMS_LOGI("Loaded %{public}d install model entries", count);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t CloudConfigManager::WriteInstallModelsFile()
{
    // The table is serialized first so the file is only touched once the
    // complete content exists.
    std::string content;
    if (!SerializeInstallModels(installModelConfigs_, content)) {
        return static_cast<int32_t>(MMSError::E_FAULT);
    }

    // Atomic write: the previous complete file is backed up first, the new
    // content is written while the status is MODIFYING, and any failure puts
    // the previous content back before the error is returned.
    std::lock_guard<std::mutex> fileLock(fileMutex_);
    std::string path = GetInstallModelsPath();
    std::string backupPath = GetInstallModelsBackupPath();
    int32_t ret = BackupInstallModelsFile();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to backup install models file, write aborted");
        return ret;
    }
    ret = RewriteInstallModelsFile(path, content);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        RollbackFailedInstallModelsWrite(path, backupPath);
        return ret;
    }
    ret = CleanupInstallModelsBackup();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Failed to cleanup install models backup, but config update succeeded");
    }
    MMS_LOGI("install_models.json written");
    return static_cast<int32_t>(MMSError::E_OK);
}

void CloudConfigManager::RollbackFailedInstallModelsWrite(const std::string &path, const std::string &backupPath)
{
    if (!FileUtils::IsExistPath(backupPath)) {
        // The interrupted write was the first one: nothing to restore.
        FileUtils::DeleteFile(path);
        SetConfigStatus(INSTALL_LIST_STATUS_KEY, ConfigFileStatus::NOEXIST);
        CleanupInstallModelsBackup();
        return;
    }
    if (RestoreInstallModelsFromBackup()) {
        SetConfigStatus(INSTALL_LIST_STATUS_KEY, ConfigFileStatus::READY);
        CleanupInstallModelsBackup();
        return;
    }
    // Keep the backup and the MODIFYING status so that the next
    // InitModelConfig retries the restore.
    MMS_LOGE("Restore install models file from backup failed, will retry on next init");
}

int32_t CloudConfigManager::BackupInstallModelsFile()
{
    // A write whose restore failed left the list marked MODIFYING with the
    // backup kept: that backup is the only complete copy. The restore is
    // retried first and the write is refused while it still fails, so the
    // backup is never rebuilt from the partial file.
    std::string targetPath = GetInstallModelsPath();
    std::string backupPath = GetInstallModelsBackupPath();
    if (GetConfigStatus(INSTALL_LIST_STATUS_KEY) == static_cast<int32_t>(ConfigFileStatus::MODIFYING) &&
        FileUtils::IsExistPath(backupPath)) {
        MMS_LOGW("Install models file still marked modifying, restore it before the next backup");
        if (!RestoreInstallModelsFromBackup()) {
            MMS_LOGE("Restore install models file from backup still fails, write refused");
            return static_cast<int32_t>(MMSError::E_FAULT);
        }
        SetConfigStatus(INSTALL_LIST_STATUS_KEY, ConfigFileStatus::READY);
    }

    if (SetConfigStatus(INSTALL_LIST_BACKUP_STATUS_KEY, ConfigFileStatus::MODIFYING) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to write install list backup status to modifying");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    // A backup left by an interrupted write is never reused: it is rebuilt
    // from the current complete file.
    if (FileUtils::IsExistPath(backupPath) && !FileUtils::DeleteFile(backupPath)) {
        MMS_LOGE("Failed to delete stale install models backup file");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    if (FileUtils::IsExistPath(targetPath)) {
        if (!FileUtils::CopyFile(targetPath, MMS_SERVICE_BOX_PATH, INSTALL_MODEL_LIST_BACKUP)) {
            MMS_LOGE("Failed to backup install models file");
            return static_cast<int32_t>(MMSError::E_FAULT);
        }
        if (!FileUtils::ChmodFileOrDir(backupPath.c_str(), CONFIG_FILE_PERMISSION)) {
            MMS_LOGE("Failed to set install models backup permission");
            return static_cast<int32_t>(MMSError::E_FAULT);
        }
        // The backup is the only way back once the target is rewritten, so it
        // has to be durable before that rewrite starts.
        if (!SyncFileData(backupPath)) {
            return static_cast<int32_t>(MMSError::E_FAULT);
        }
    }
    if (SetConfigStatus(INSTALL_LIST_BACKUP_STATUS_KEY, ConfigFileStatus::READY) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to write install list backup status to ready");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

bool CloudConfigManager::RestoreInstallModelsFromBackup()
{
    std::string backupPath = GetInstallModelsBackupPath();
    if (!FileUtils::IsExistPath(backupPath)) {
        MMS_LOGW("Install models backup file does not exist");
        return false;
    }
    if (!FileUtils::CopyFile(backupPath, MMS_SERVICE_BOX_PATH, MMS_INSTALL_MODEL_LIST)) {
        MMS_LOGE("Copy install models backup file to restore failed");
        return false;
    }
    FileUtils::ChmodFileOrDir(GetInstallModelsPath().c_str(), CONFIG_FILE_PERMISSION);
    return SyncFileData(GetInstallModelsPath());
}

int32_t CloudConfigManager::CleanupInstallModelsBackup()
{
    std::string backupPath = GetInstallModelsBackupPath();
    if (FileUtils::IsExistPath(backupPath) && !FileUtils::DeleteFile(backupPath)) {
        MMS_LOGE("Failed to delete install models backup file");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    if (SetConfigStatus(INSTALL_LIST_BACKUP_STATUS_KEY, ConfigFileStatus::NOEXIST) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Failed to write install list backup status to noexist");
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

void CloudConfigManager::RecoverInstallModelsFile()
{
    std::lock_guard<std::mutex> fileLock(fileMutex_);
    // Interrupted while the backup was being created: the file itself had not
    // been touched yet, so only the partial backup is dropped.
    std::string targetPath = GetInstallModelsPath();
    std::string backupPath = GetInstallModelsBackupPath();
    if (GetConfigStatus(INSTALL_LIST_BACKUP_STATUS_KEY) == static_cast<int32_t>(ConfigFileStatus::MODIFYING)) {
        MMS_LOGW("Install models backup was interrupted, discarding it");
        if (FileUtils::IsExistPath(backupPath)) {
            FileUtils::DeleteFile(backupPath);
        }
        SetConfigStatus(INSTALL_LIST_BACKUP_STATUS_KEY, ConfigFileStatus::NOEXIST);
    }
    if (GetConfigStatus(INSTALL_LIST_STATUS_KEY) != static_cast<int32_t>(ConfigFileStatus::MODIFYING)) {
        return;
    }
    // Interrupted while the file was being rewritten: the file may be partial.
    MMS_LOGW("Install models file write was interrupted, recovering");
    bool backupUsable = GetConfigStatus(INSTALL_LIST_BACKUP_STATUS_KEY) ==
            static_cast<int32_t>(ConfigFileStatus::READY) && FileUtils::IsExistPath(backupPath);
    if (!backupUsable) {
        // The interrupted write was the first one: drop the partial file so
        // the next load sees "not fetched yet" instead of a broken file.
        FileUtils::DeleteFile(targetPath);
        SetConfigStatus(INSTALL_LIST_STATUS_KEY, ConfigFileStatus::NOEXIST);
        CleanupInstallModelsBackup();
        return;
    }
    if (!RestoreInstallModelsFromBackup()) {
        // The backup is the only complete copy of the previous list: keep it
        // and the MODIFYING status; the restore is retried on the next init or
        // before the next write.
        MMS_LOGE("Restore install models file from backup failed, keep the backup and retry later");
        return;
    }
    SetConfigStatus(INSTALL_LIST_STATUS_KEY, ConfigFileStatus::READY);
    MMS_LOGI("Install models file restored from backup");
    CleanupInstallModelsBackup();
}

// Populates runtime-only fields derived from the stored static entry. The
// chosen working version is the latest minor published for the currently
// installed major, or the latest major when the model is not installed.
void CloudConfigManager::FillRuntimeModelConfig(ModelConfig &config) const
{
    config.installedVersion = config.modelVersionCode;
    if (config.updateType != UpdateType::HTTPS) {
        // A carried-over built-in entry keeps the paths of the built-in list;
        // its download goes through the built-in PLUGIN/CLOUD_ROM route.
        return;
    }

    ModelVersion installed = ParseModelVersion(config.modelVersionCode);
    ModelVersion target;
    if (installed.valid && installed.major > 0) {
        target = GetLatestVersionForMajor(config.supportVersions, installed.major);
    }
    if (!target.valid) {
        target = GetLatestVersion(config.supportVersions);
    }

    config.otaPath = FileUtils::NormalizePath(MMS_MODEL_PACKAGE_PATH + config.modelName);
    config.packagePath = FileUtils::NormalizePath(MMS_MODEL_PACKAGE_PATH);

    // Default endpoints point at the target major; the version descriptor is
    // re-queried on the download worker to obtain the exact minor/checksum.
    if (target.valid) {
        std::string majorDir = MMS_CLOUD_MODELS_DIR + config.modelName + "/v" +
                               std::to_string(target.major) + "/";
        std::string zipName = config.modelName + ".zip";
        config.versionUrl = JoinUrl(serverBaseUrl_, majorDir + MMS_CLOUD_VERSION_DESC);
        config.downloadUrl = JoinUrl(serverBaseUrl_, majorDir + zipName);
    }
}

int32_t CloudConfigManager::InitModelConfig()
{
    std::lock_guard<std::mutex> lock(configMutex_);
    int32_t ret = ReadServerBaseUrl();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Read server base url failed");
        return ret;
    }
    // Best-effort local load; a missing/empty file is normal before the first
    // support-list fetch. The facade (ModelConfigManager) registers the Wi-Fi
    // observer and triggers the background refresh based on localMissing.
    RecoverInstallModelsFile();
    LoadInstallModelsFile();
    return static_cast<int32_t>(MMSError::E_OK);
}

bool CloudConfigManager::IsModelSupported(const std::string &modelName, ModelConfig &outConfig)
{
    std::lock_guard<std::mutex> lock(configMutex_);
    auto it = installModelConfigs_.find(modelName);
    if (it == installModelConfigs_.end()) {
        MMS_LOGW("Model not found: %{public}s", modelName.c_str());
        return false;
    }
    outConfig = it->second;
    FillRuntimeModelConfig(outConfig);
    return true;
}

int32_t CloudConfigManager::GetInstallModelConfig(const std::string &modelName, ModelConfig &modelConfig)
{
    std::lock_guard<std::mutex> lock(configMutex_);
    auto it = installModelConfigs_.find(modelName);
    if (it == installModelConfigs_.end()) {
        MMS_LOGW("Model not found: %{public}s", modelName.c_str());
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND);
    }
    modelConfig = it->second;
    FillRuntimeModelConfig(modelConfig);
    // The model is not downloaded yet; keep semantics consistent with the
    // ROM/OTA manager so callers handle this baseline correctly.
    if (modelConfig.modelVersionCode == MMS_MODEL_VERSION_UNINSTALLED) {
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

std::string CloudConfigManager::GetInstalledModelPath(const std::string &modelName,
                                                      const std::string &modelFile,
                                                      ModelConfig &modelConfig)
{
    std::lock_guard<std::mutex> lock(configMutex_);
    auto it = installModelConfigs_.find(modelName);
    if (it == installModelConfigs_.end()) {
        MMS_LOGE("Model not support: %{public}s", modelName.c_str());
        return "";
    }
    modelConfig = it->second;
    FillRuntimeModelConfig(modelConfig);
    if (modelConfig.modelVersionCode == MMS_MODEL_VERSION_UNINSTALLED) {
        MMS_LOGE("Model not installed: %{public}s", modelName.c_str());
        return "";
    }
    // Return the version install directory only, without joining a concrete
    // model file name. HTTPS installs use the underscore version directory.
    ModelVersion version = ParseModelVersion(modelConfig.modelVersionCode);
    std::string versionDir = version.valid
        ? FormatModelVersionDir(version.major, version.minor, version.patch)
        : modelConfig.modelVersionCode;
    std::string dir = FileUtils::NormalizePath(modelConfig.otaPath + "/" + versionDir + "/");
    if (!FileUtils::IsExistPath(dir)) {
        MMS_LOGE("Install directory not exist: %{public}s", dir.c_str());
        return "";
    }
    return dir;
}

void CloudConfigManager::GetAllModelConfig(std::vector<ModelConfig> &modelConfigs)
{
    std::lock_guard<std::mutex> lock(configMutex_);
    modelConfigs.clear();
    modelConfigs.reserve(installModelConfigs_.size());
    for (const auto &[name, stored] : installModelConfigs_) {
        ModelConfig config = stored;
        FillRuntimeModelConfig(config);
        modelConfigs.push_back(config);
    }
}

int32_t CloudConfigManager::GetModelConfig(const std::string &modelName, ModelConfig &modelConfig)
{
    std::lock_guard<std::mutex> lock(configMutex_);
    auto it = installModelConfigs_.find(modelName);
    if (it == installModelConfigs_.end()) {
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND);
    }
    modelConfig = it->second;
    FillRuntimeModelConfig(modelConfig);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t CloudConfigManager::ReplaceInstallModels(const std::vector<ModelConfig> &models)
{
    std::map<std::string, ModelConfig> replaced;
    for (auto incoming : models) {
        // A cloud entry is always HTTPS. An entry that is only carried over
        // from the existing table (a seeded built-in model the cloud did not
        // list) keeps its type so PLUGIN/CLOUD_ROM models keep their route.
        auto existing = installModelConfigs_.find(incoming.modelName);
        if (existing == installModelConfigs_.end() || existing->second.updateType != incoming.updateType) {
            incoming.updateType = UpdateType::HTTPS;
        }
        // Re-attach installVersion from preferences rather than trusting a
        // runtime-filled copy, so the merge always preserves the baseline.
        incoming.modelVersionCode = ReadInstallVersion(incoming.modelName, incoming.updateType);
        replaced[incoming.modelName] = incoming;
    }
    installModelConfigs_.swap(replaced);
    return WriteInstallModelsFile();
}

int32_t CloudConfigManager::FlushModelConfig(const std::vector<ModelConfig> &modelConfigs, bool isAdd)
{
    if (!isAdd) {
        // Models are never removed through the config half; a model the cloud
        // took offline stays locally and is simply no longer updated.
        return static_cast<int32_t>(MMSError::E_OK);
    }
    // The install table is shared with the merge path; hold the same lock so
    // the flush never reads a table that a merge is replacing.
    std::lock_guard<std::mutex> lock(configMutex_);
    for (const auto &incoming : modelConfigs) {
        auto it = installModelConfigs_.find(incoming.modelName);
        if (it == installModelConfigs_.end()) {
            MMS_LOGW("Ignore flush for unknown model: %{public}s", incoming.modelName.c_str());
            continue;
        }
        // An HTTPS version is a canonical "v<major>.<minor>.<patch>" string; a
        // carried-over built-in entry keeps the version spelling of the
        // built-in list. An empty version is never an install state.
        bool validVersion = !incoming.modelVersionCode.empty() &&
            incoming.modelVersionCode != MMS_MODEL_VERSION_UNINSTALLED &&
            (it->second.updateType != UpdateType::HTTPS ||
                ParseModelVersion(incoming.modelVersionCode).valid);
        if (validVersion) {
            it->second.modelVersionCode = incoming.modelVersionCode;
            WriteInstallVersion(incoming.modelName, incoming.modelVersionCode);
        }
        it->second.modelEnable = incoming.modelEnable;
    }
    return WriteInstallModelsFile();
}

int32_t CloudConfigManager::SeedBaseline(const std::vector<ModelConfig> &baseline)
{
    std::lock_guard<std::mutex> lock(configMutex_);
    if (!installModelConfigs_.empty()) {
        MMS_LOGI("Skip baseline seed: %{public}d install model entries already loaded",
            static_cast<int32_t>(installModelConfigs_.size()));
        return static_cast<int32_t>(MMSError::E_OK);
    }
    int32_t count = 0;
    for (const auto &source : baseline) {
        if (source.modelName.empty()) {
            continue;
        }
        // The descriptor is the built-in one; the table itself owns the name,
        // the enable flag, the support versions and the type.
        ModelConfig seeded;
        CopyBuiltInDescriptor(source, seeded);
        seeded.modelName = source.modelName;
        seeded.modelEnable = source.modelEnable;
        seeded.supportVersions = source.supportVersions;
        // Keep the built-in type so PLUGIN/CLOUD_ROM models keep their route.
        seeded.updateType = source.updateType;
        // Installed in the built-in list -> that version; anything else is
        // reported as not installed.
        if (!source.modelVersionCode.empty() && source.modelVersionCode != MMS_MODEL_VERSION_UNINSTALLED) {
            seeded.modelVersionCode = source.modelVersionCode;
            // The install state lives in the preferences, where the merge and
            // the load after a restart read it back.
            int32_t ret = WriteInstallVersion(seeded.modelName, seeded.modelVersionCode);
            if (ret != static_cast<int32_t>(MMSError::E_OK)) {
                MMS_LOGW("Failed to persist the seeded install version of %{public}s", seeded.modelName.c_str());
            }
        } else {
            seeded.modelVersionCode = MMS_MODEL_VERSION_UNINSTALLED;
        }
        installModelConfigs_[seeded.modelName] = seeded;
        ++count;
    }
    MMS_LOGI("Seeded %{public}d install model entries from the built-in list", count);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t CloudConfigManager::ReattachBuiltInDescriptors(const std::vector<ModelConfig> &builtIn)
{
    std::lock_guard<std::mutex> lock(configMutex_);
    std::map<std::string, const ModelConfig *> byName;
    for (const auto &entry : builtIn) {
        if (!entry.modelName.empty()) {
            byName[entry.modelName] = &entry;
        }
    }
    int32_t attached = 0;
    int32_t missing = 0;
    for (auto &item : installModelConfigs_) {
        ModelConfig &stored = item.second;
        if (stored.updateType == UpdateType::HTTPS) {
            continue;
        }
        auto it = byName.find(item.first);
        if (it == byName.end()) {
            // The built-in list no longer knows the model: the entry keeps
            // the descriptor it has.
            ++missing;
            continue;
        }
        CopyBuiltInDescriptor(*it->second, stored);
        ++attached;
    }
    MMS_LOGI("Built-in descriptors reattached: %{public}d, not in the built-in list: %{public}d",
        attached, missing);
    return static_cast<int32_t>(MMSError::E_OK);
}

bool CloudConfigManager::HasBuiltInEntries()
{
    std::lock_guard<std::mutex> lock(configMutex_);
    return std::any_of(installModelConfigs_.begin(), installModelConfigs_.end(),
        [](const auto &item) { return item.second.updateType != UpdateType::HTTPS; });
}

// ---------------------------------------------------------------------------
// Support-list fetch and daily refresh
// ---------------------------------------------------------------------------
bool CloudConfigManager::IsRefreshDue() const
{
    int64_t lastTime = 0;
    PreferenceManager::GetInstance().GetPreferenceInt64(PREF_KEY_CLOUD_REFRESH_TIME, lastTime, 0);
    int64_t now = GetWallTimeSeconds();
    if (lastTime <= 0) {
        return true;
    }
    return (now - lastTime) >= REFRESH_INTERVAL_SEC;
}

void CloudConfigManager::RequestRefresh(bool forceRefresh)
{
    static ffrt::queue queue(CLOUD_REFRESH_QUEUE);
    queue.submit([forceRefresh]() {
        CloudConfigManager::GetInstance().Refresh(forceRefresh);
    });
}

void CloudConfigManager::Refresh(bool forceRefresh)
{
    if (!BeginRefresh()) {
        return;
    }
    if (!forceRefresh && !IsRefreshDue()) {
        FinishRefresh(RefreshResult::SKIPPED_NOT_DUE);
        return;
    }
    if (!CommonUtils::IsWifiConnected()) {
        FinishRefresh(RefreshResult::SKIPPED_NO_WIFI);
        return;
    }
    std::string baseUrl = serverBaseUrl_;
    if (baseUrl.empty()) {
        FinishRefresh(RefreshResult::FAILED_FETCH,
                      "serverBaseUrl empty (InitModelConfig not run or descriptor invalid)");
        return;
    }
    FinishRefresh(CloudFetchAndMerge(baseUrl));
}

// Synchronous fetch invoked when the caller triggers an update check. The list
// is pulled at most once per REFRESH_INTERVAL_SEC; when not due, or when the
// fetch is skipped/fails, the check proceeds against the current local list.
bool CloudConfigManager::RefreshForCheckUpdate()
{
    if (!IsRefreshDue()) {
        return false;
    }
    if (!BeginRefresh()) {
        return false;
    }
    if (!CommonUtils::IsWifiConnected()) {
        FinishRefresh(RefreshResult::SKIPPED_NO_WIFI);
        return false;
    }
    std::string baseUrl = serverBaseUrl_;
    if (baseUrl.empty()) {
        FinishRefresh(RefreshResult::FAILED_FETCH,
                      "serverBaseUrl empty (InitModelConfig not run or descriptor invalid)");
        return false;
    }
    RefreshResult result = CloudFetchAndMerge(baseUrl);
    FinishRefresh(result);
    return result == RefreshResult::SUCCESS;
}

bool CloudConfigManager::BeginRefresh()
{
    std::lock_guard<std::mutex> lock(refreshMutex_);
    if (refreshing_) {
        return false;
    }
    refreshing_ = true;
    return true;
}

void CloudConfigManager::FinishRefresh(RefreshResult result, const std::string &reason)
{
    {
        std::lock_guard<std::mutex> lock(refreshMutex_);
        refreshing_ = false;
    }
    switch (result) {
        case RefreshResult::SUCCESS:
            MMS_LOGI("Cloud config refresh finished: support_models.json fetched and merged");
            break;
        case RefreshResult::SKIPPED_NOT_DUE:
            MMS_LOGI("Cloud config refresh skipped: not due (24h gate)");
            break;
        case RefreshResult::SKIPPED_NO_WIFI:
            MMS_LOGI("Cloud config refresh skipped: Wi-Fi not connected");
            break;
        case RefreshResult::FAILED_FETCH:
            MMS_LOGE("Cloud config refresh failed: could not fetch support_models.json, reason=%{public}s",
                reason.c_str());
            break;
        case RefreshResult::FAILED_PARSE:
            MMS_LOGE("Cloud config refresh failed: support_models.json fetched but is invalid JSON");
            break;
        default:
            break;
    }
}

int32_t CloudConfigManager::MergeSupportList(const std::string &body, std::vector<std::string> &newModels)
{
    newModels.clear();
    cJSON *root = cJSON_Parse(body.c_str());
    if (root == nullptr) {
        return static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR);
    }
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(root, KEY_MODELLIST);
    if (!cJSON_IsArray(list)) {
        cJSON_Delete(root);
        return static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR);
    }

    std::lock_guard<std::mutex> lock(configMutex_);
    // Start from existing entries (preserves installVersion and models the
    // cloud took offline).
    std::vector<ModelConfig> merged;
    for (const auto &[name, stored] : installModelConfigs_) {
        merged.push_back(stored);
    }

    cJSON *element = nullptr;
    cJSON_ArrayForEach(element, list) {
        ModelConfig incoming;
        if (!BuildHttpsEntry(element, incoming, true)) {
            const cJSON *name = cJSON_GetObjectItemCaseSensitive(element, KEY_MODEL_NAME);
            if (IsValidString(name)) {
                MMS_LOGW("Ignore non-HTTPS or invalid model: %{public}s", name->valuestring);
            }
            continue;
        }
        bool isNew = false;
        bool becomesCloud = false;
        MergeEntryInto(merged, incoming, isNew, becomesCloud);
        if (isNew) {
            // Brand-new model: installVersion defaults to v0.0.0 (preferences).
            merged.back().modelVersionCode = MMS_MODEL_VERSION_UNINSTALLED;
            newModels.push_back(incoming.modelName);
        } else if (becomesCloud) {
            // A built-in entry the cloud lists from now on is a cloud model
            // that is not downloaded yet; its status is initialised like the
            // one of a new model so that it matches the install information.
            newModels.push_back(incoming.modelName);
        }
    }

    // Persist into our own state; installVersion is re-read from preferences
    // so the merge never overwrites the installed baseline.
    int32_t ret = ReplaceInstallModels(merged);
    cJSON_Delete(root);
    return ret;
}

}  // namespace ModelManagerService
}  // namespace OHOS
