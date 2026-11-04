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

#include <algorithm>
#include <cctype>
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
#include "mms_error_code.h"
#include "mms_logger.h"
#include "mms_scheduled_timer.h"
#include "model_status_manager.h"
#include "mms_event_subscriber.h"
#include "preference_manager.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
constexpr const char *CLOUD_REFRESH_QUEUE = "MmsCloudConfig";
constexpr const char *CLOUD_REFRESH_TIMER = "MmsCloudConfigRefresh";
constexpr int64_t REFRESH_INTERVAL_SEC = 24 * 60 * 60;
constexpr uint64_t REFRESH_INTERVAL_MS = 24 * 60 * 60 * 1000UL;
constexpr int32_t CONNECT_TIMEOUT_SECONDS = 15;
constexpr long HTTP_OK = 200;

constexpr const char *KEY_MODELLIST = "modellist";
constexpr const char *KEY_MODEL_NAME = "modelName";
constexpr const char *KEY_ENABLE = "enable";
constexpr const char *KEY_SUPPORT_VERSIONS = "supportVersions";
constexpr const char *KEY_UPDATE_TYPE = "updateType";
constexpr const char *KEY_SERVER_BASE_URL = "serverBaseUrl";

bool IsValidString(const cJSON *item)
{
    return cJSON_IsString(item) && item->valuestring != nullptr && item->valuestring[0] != '\0';
}

void ParseStringArray(const cJSON *arrayItem, std::vector<std::string> &out)
{
    out.clear();
    if (!cJSON_IsArray(arrayItem)) {
        return;
    }
    cJSON *element = nullptr;
    cJSON_ArrayForEach(element, arrayItem) {
        if (cJSON_IsString(element) && element->valuestring != nullptr && element->valuestring[0] != '\0') {
            out.emplace_back(element->valuestring);
        }
    }
}

// Keeps only entries that match the "v<major>_<minor>" format.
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

cJSON *CreateStringArray(const std::vector<std::string> &values)
{
    cJSON *array = cJSON_CreateArray();
    if (array == nullptr) {
        return nullptr;
    }
    for (const auto &value : values) {
        cJSON *item = cJSON_CreateString(value.c_str());
        if (item == nullptr || !cJSON_AddItemToArray(array, item)) {
            cJSON_Delete(item);
            cJSON_Delete(array);
            return nullptr;
        }
    }
    return array;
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
    curl_easy_setopt(handle, CURLOPT_FAILONERROR, 1L);
    CURLcode code = curl_easy_perform(handle);
    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &responseCode);
    curl_easy_cleanup(handle);
    if (code != CURLE_OK || responseCode != HTTP_OK || body.empty()) {
        MMS_LOGE("Cloud config GET failed, code=%{public}d http=%{public}ld",
            static_cast<int>(code), responseCode);
        return static_cast<int32_t>(MMSError::MANAGE_E_CLOUD_ROM_CHECK_VERSION_FAILED);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}
}  // namespace

// ---------------------------------------------------------------------------
// ModelConfigManager HTTPS implementation (use_cloud_config = true)
// ---------------------------------------------------------------------------
ModelConfigManager &ModelConfigManager::GetInstance()
{
    static ModelConfigManager instance;
    return instance;
}

std::string ModelConfigManager::GetInstallVersionPrefKey(const std::string &modelName) const
{
    return PREF_KEY_INSTALL_VERSION_PREFIX + modelName;
}

std::string ModelConfigManager::ReadInstallVersion(const std::string &modelName) const
{
    std::string value;
    PreferenceManager::GetInstance().GetPreferenceString(
        GetInstallVersionPrefKey(modelName), value, MMS_MODEL_VERSION_UNINSTALLED);
    ModelVersion parsed = ParseModelVersion(value);
    if (!parsed.valid) {
        return MMS_MODEL_VERSION_UNINSTALLED;
    }
    return FormatModelVersion(parsed.major, parsed.minor);
}

int32_t ModelConfigManager::WriteInstallVersion(const std::string &modelName, const std::string &version)
{
    return PreferenceManager::GetInstance().SetPreferenceString(GetInstallVersionPrefKey(modelName), version);
}

int32_t ModelConfigManager::ReadServerBaseUrl()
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

int32_t ModelConfigManager::LoadInstallModelsFile()
{
    installModelConfigs_.clear();
    std::string path = MMS_SERVICE_BOX_PATH + MMS_INSTALL_MODEL_LIST;
    cJSON *root = nullptr;
    std::ifstream fileStream(path, std::ios::in | std::ios::binary);
    if (!fileStream.is_open()) {
        MMS_LOGI("Install models file not exist yet: %{public}s", path.c_str());
        return static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED);
    }
    std::stringstream buffer;
    buffer << fileStream.rdbuf();
    root = cJSON_Parse(buffer.str().c_str());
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
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(element, KEY_MODEL_NAME);
        const cJSON *enable = cJSON_GetObjectItemCaseSensitive(element, KEY_ENABLE);
        const cJSON *versions = cJSON_GetObjectItemCaseSensitive(element, KEY_SUPPORT_VERSIONS);
        const cJSON *updateType = cJSON_GetObjectItemCaseSensitive(element, KEY_UPDATE_TYPE);
        if (!IsValidString(name)) {
            MMS_LOGW("Skip model entry with invalid name");
            continue;
        }
        ModelConfig config;
        config.modelName = name->valuestring;
        config.modelEnable = cJSON_IsTrue(enable);
        ParseStringArray(versions, config.supportVersions);
        config.updateType = UpdateType::HTTPS;
        if (IsValidString(updateType)) {
            config.updateType = (std::string(updateType->valuestring) == UPDATE_TYPE_HTTPS)
                                    ? UpdateType::HTTPS
                                    : UpdateType::PLUGIN;
        }
        // installVersion is the runtime installed baseline, kept in preferences.
        config.modelVersionCode = ReadInstallVersion(config.modelName);
        installModelConfigs_[config.modelName] = config;
        ++count;
    }
    cJSON_Delete(root);
    MMS_LOGI("Loaded %{public}d install model entries", count);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelConfigManager::WriteInstallModelsFile()
{
    std::string path = MMS_SERVICE_BOX_PATH + MMS_INSTALL_MODEL_LIST;
    cJSON *root = cJSON_CreateObject();
    cJSON *array = cJSON_CreateArray();
    if (root == nullptr || array == nullptr || !cJSON_AddItemToObject(root, KEY_MODELLIST, array)) {
        cJSON_Delete(array);
        cJSON_Delete(root);
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    for (const auto &[name, stored] : installModelConfigs_) {
        cJSON *entry = cJSON_CreateObject();
        if (entry == nullptr) {
            continue;
        }
        cJSON *versions = CreateStringArray(stored.supportVersions);
        if (versions == nullptr) {
            cJSON_Delete(entry);
            continue;
        }
        cJSON_AddStringToObject(entry, KEY_MODEL_NAME, stored.modelName.c_str());
        cJSON_AddBoolToObject(entry, KEY_ENABLE, stored.modelEnable);
        cJSON_AddItemToObject(entry, KEY_SUPPORT_VERSIONS, versions);
        cJSON_AddStringToObject(entry, KEY_UPDATE_TYPE, UPDATE_TYPE_HTTPS.c_str());
        cJSON_AddItemToArray(array, entry);
    }
    char *jsonStr = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (jsonStr == nullptr) {
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        cJSON_free(jsonStr);
        MMS_LOGE("Open install models file for write failed");
        return static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED);
    }
    out << jsonStr;
    cJSON_free(jsonStr);
    out.flush();
    out.close();
    FileUtils::ChmodFileOrDir(path.c_str(), CONFIG_FILE_PERMISSION);
    MMS_LOGI("install_models.json written");
    return static_cast<int32_t>(MMSError::E_OK);
}

// Populates runtime-only fields derived from the stored static entry. The
// chosen working version is the latest minor published for the currently
// installed major, or the latest major when the model is not installed.
void ModelConfigManager::FillRuntimeModelConfig(ModelConfig &config) const
{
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
    config.installedVersion = config.modelVersionCode;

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

int32_t ModelConfigManager::InitModelConfig()
{
    std::lock_guard<std::mutex> lock(mutex_);
    int32_t ret = ReadServerBaseUrl();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Read server base url failed");
        return ret;
    }
    bool localMissing = (LoadInstallModelsFile() != static_cast<int32_t>(MMSError::E_OK)) ||
                        installModelConfigs_.empty();
    // Retry a deferred support-list fetch as soon as Wi-Fi connects.
    CloudConfigManager::GetInstance().RegisterWifiObserver();
    // Trigger the daily/startup refresh asynchronously; never block OnStart.
    CloudConfigManager::GetInstance().RequestRefresh(localMissing);
    return static_cast<int32_t>(MMSError::E_OK);
}

bool ModelConfigManager::IsModelSupported(const std::string &modelName, ModelConfig &outConfig)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = installModelConfigs_.find(modelName);
    if (it == installModelConfigs_.end()) {
        MMS_LOGW("Model not found: %{public}s", modelName.c_str());
        return false;
    }
    outConfig = it->second;
    FillRuntimeModelConfig(outConfig);
    return true;
}

int32_t ModelConfigManager::GetInstallModelConfig(const std::string &modelName, ModelConfig &modelConfig)
{
    std::lock_guard<std::mutex> lock(mutex_);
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

std::string ModelConfigManager::GetInstalledModelPath(const std::string &modelName,
                                                      const std::string &modelFile, ModelConfig &modelConfig)
{
    std::lock_guard<std::mutex> lock(mutex_);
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
    // model file name.
    std::string dir = FileUtils::NormalizePath(modelConfig.otaPath + "/" + modelConfig.modelVersionCode + "/");
    if (!FileUtils::IsExistPath(dir)) {
        MMS_LOGE("Install directory not exist: %{public}s", dir.c_str());
        return "";
    }
    return dir;
}

void ModelConfigManager::GetAllModelConfig(std::vector<ModelConfig> &modelConfigs)
{
    std::lock_guard<std::mutex> lock(mutex_);
    modelConfigs.clear();
    modelConfigs.reserve(installModelConfigs_.size());
    for (const auto &[name, stored] : installModelConfigs_) {
        ModelConfig config = stored;
        FillRuntimeModelConfig(config);
        modelConfigs.push_back(config);
    }
}

int32_t ModelConfigManager::GetModelConfig(const std::string &modelName, ModelConfig &modelConfig)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = installModelConfigs_.find(modelName);
    if (it == installModelConfigs_.end()) {
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND);
    }
    modelConfig = it->second;
    FillRuntimeModelConfig(modelConfig);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelConfigManager::ReplaceInstallModels(const std::vector<ModelConfig> &models)
{
    std::lock_guard<std::mutex> lock(mutex_);
    installModelConfigs_.clear();
    for (auto incoming : models) {
        incoming.updateType = UpdateType::HTTPS;
        // Re-attach installVersion from preferences rather than trusting a
        // runtime-filled copy, so the merge always preserves the baseline.
        incoming.modelVersionCode = ReadInstallVersion(incoming.modelName);
        installModelConfigs_[incoming.modelName] = incoming;
    }
    return WriteInstallModelsFile();
}

int32_t ModelConfigManager::FlushModelConfig(const std::vector<ModelConfig> &modelConfigs, bool isAdd)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!isAdd) {
        // Models are never removed through the config flush path; a model the
        // cloud took offline stays locally and is simply no longer updated.
        return static_cast<int32_t>(MMSError::E_OK);
    }
    for (const auto &incoming : modelConfigs) {
        auto it = installModelConfigs_.find(incoming.modelName);
        if (it == installModelConfigs_.end()) {
            MMS_LOGW("Ignore flush for unknown model: %{public}s", incoming.modelName.c_str());
            continue;
        }
        if (incoming.modelVersionCode != MMS_MODEL_VERSION_UNINSTALLED &&
            ParseModelVersion(incoming.modelVersionCode).valid) {
            it->second.modelVersionCode = incoming.modelVersionCode;
            WriteInstallVersion(incoming.modelName, incoming.modelVersionCode);
        }
        it->second.modelEnable = incoming.modelEnable;
    }
    return WriteInstallModelsFile();
}

// ---------------------------------------------------------------------------
// CloudConfigManager: support list fetch and daily refresh
// ---------------------------------------------------------------------------
CloudConfigManager &CloudConfigManager::GetInstance()
{
    static CloudConfigManager instance;
    return instance;
}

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

void CloudConfigManager::RegisterWifiObserver()
{
    static bool registered = false;
    if (registered) {
        return;
    }
    registered = true;
    auto callback = [](MmsCommonEvent event) {
        if (event == MmsCommonEvent::EVENT_WIFI_CONNECTED) {
            // A deferred fetch is retried immediately; the daily gating inside
            // Refresh still applies once the list has been fetched before.
            CloudConfigManager::GetInstance().RequestRefresh(false);
        }
    };
    MmsCommonEventManager::GetInstance().RegisterEvent(MmsCommonEvent::EVENT_WIFI_CONNECTED, callback);
}

void CloudConfigManager::Refresh(bool forceRefresh)
{
    {
        std::lock_guard<std::mutex> lock(refreshMutex_);
        if (refreshing_) {
            return;
        }
        refreshing_ = true;
    }

    if (!forceRefresh && !IsRefreshDue()) {
        MMS_LOGI("Cloud config refresh not due");
        std::lock_guard<std::mutex> lock(refreshMutex_);
        refreshing_ = false;
        ScheduleNext();
        return;
    }

    // Fetching the support list is required metadata, so it is gated only by a
    // real Wi-Fi connection, not by the user-facing "auto download on Wi-Fi"
    // switch (which only governs automatic package downloads). If Wi-Fi is not
    // connected yet, the EVENT_WIFI_CONNECTED callback / next start retries.
    if (!CommonUtils::IsWifiConnected()) {
        MMS_LOGW("Wi-Fi not connected, defer cloud config refresh");
        std::lock_guard<std::mutex> lock(refreshMutex_);
        refreshing_ = false;
        ScheduleNext();
        return;
    }

    std::string baseUrl;
    // Read the server base url from the ROM descriptor.
    {
        std::ifstream in(MMS_CLOUD_SERVER_CONFIG_PATH, std::ios::in | std::ios::binary);
        if (in.is_open()) {
            std::stringstream ss;
            ss << in.rdbuf();
            cJSON *root = cJSON_Parse(ss.str().c_str());
            if (root != nullptr) {
                const cJSON *url = cJSON_GetObjectItemCaseSensitive(root, KEY_SERVER_BASE_URL);
                if (cJSON_IsString(url) && url->valuestring != nullptr) {
                    baseUrl = url->valuestring;
                    if (baseUrl.back() != '/') {
                        baseUrl.push_back('/');
                    }
                }
                cJSON_Delete(root);
            }
        }
    }

    bool success = false;
    if (!baseUrl.empty()) {
        std::string body;
        if (HttpGetString(JoinUrl(baseUrl, MMS_CLOUD_SUPPORT_LIST), body) ==
            static_cast<int32_t>(MMSError::E_OK)) {
            std::vector<std::string> newModels;
            if (MergeSupportList(body, newModels) == static_cast<int32_t>(MMSError::E_OK)) {
                PreferenceManager::GetInstance().SetPreferenceInt64(
                    PREF_KEY_CLOUD_REFRESH_TIME, GetWallTimeSeconds());
                for (const auto &name : newModels) {
                    ModelStatusManager::GetInstance().SetModelStatus(name, ModelStatus::UNDOWNLOADED);
                }
                success = true;
            }
        }
    }

    MMS_LOGI("Cloud config refresh finished, success=%{public}d", success);
    {
        std::lock_guard<std::mutex> lock(refreshMutex_);
        refreshing_ = false;
    }
    ScheduleNext();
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

    // Snapshot current entries to preserve installVersion and detect removals.
    std::vector<ModelConfig> current;
    ModelConfigManager::GetInstance().GetAllModelConfig(current);

    std::vector<ModelConfig> merged;
    merged.reserve(current.size());

    // Start from existing entries (keeps models the cloud removed).
    for (const auto &old : current) {
        merged.push_back(old);
    }

    cJSON *element = nullptr;
    cJSON_ArrayForEach(element, list) {
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(element, KEY_MODEL_NAME);
        const cJSON *enable = cJSON_GetObjectItemCaseSensitive(element, KEY_ENABLE);
        const cJSON *versions = cJSON_GetObjectItemCaseSensitive(element, KEY_SUPPORT_VERSIONS);
        const cJSON *updateType = cJSON_GetObjectItemCaseSensitive(element, KEY_UPDATE_TYPE);
        if (!IsValidString(name)) {
            continue;
        }
        std::string modelName = name->valuestring;
        if (std::string(updateType && cJSON_IsString(updateType) ? updateType->valuestring : "") !=
            UPDATE_TYPE_HTTPS) {
            MMS_LOGW("Ignore non-HTTPS model: %{public}s", modelName.c_str());
            continue;
        }

        auto it = std::find_if(merged.begin(), merged.end(),
            [&modelName](const ModelConfig &c) { return c.modelName == modelName; });
        if (it == merged.end()) {
            // Brand-new model: installVersion defaults to v0_0 (via preferences).
            ModelConfig config;
            config.modelName = modelName;
            config.modelEnable = cJSON_IsTrue(enable);
            config.updateType = UpdateType::HTTPS;
            ParseSupportVersions(versions, config.supportVersions);
            config.modelVersionCode = MMS_MODEL_VERSION_UNINSTALLED;
            merged.push_back(config);
            newModels.push_back(modelName);
        } else {
            // Existing: refresh enable/supportVersions, preserve installVersion.
            it->modelEnable = cJSON_IsTrue(enable);
            it->updateType = UpdateType::HTTPS;
            ParseSupportVersions(versions, it->supportVersions);
        }
    }

    // Persist via the manager: replace the in-memory set and write the file.
    // installVersion is read from preferences inside the manager.
    int32_t ret = ModelConfigManager::GetInstance().ReplaceInstallModels(merged);
    cJSON_Delete(root);
    return ret;
}

void CloudConfigManager::ScheduleNext()
{
    auto callback = []() {
        CloudConfigManager::GetInstance().RequestRefresh(false);
    };
    MmsScheduledTimer::GetInstance().StartTimer(CLOUD_REFRESH_TIMER, REFRESH_INTERVAL_MS, callback);
}

}  // namespace ModelManagerService
}  // namespace OHOS
