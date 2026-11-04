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

#include "model_config_manager.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <optional>
#include <sstream>
#include <sys/stat.h>

#include "common.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "mms_sha256_hasher.h"
#include "file_utils.h"
#include "model_download_info.h"
#include "preference_manager.h"
#include "parameters.h"

namespace OHOS {
namespace ModelManagerService {

constexpr const char* KEY_MODELS = "modellist";
constexpr const char* KEY_MODEL_NAME = "modelName";
constexpr const char* KEY_OTA_PATH = "otaPath";
constexpr const char* KEY_ROM_PATH = "romPath";
constexpr const char* KEY_MODEL_FILE = "modelFiles";
constexpr const char* KEY_MODEL_VERSION_CODE = "modelVersionCode";
constexpr const char* KEY_MODEL_ENABLE = "modelEnable";
constexpr const char* KEY_SERVICE_NAME = "serviceName";
constexpr const char* KEY_USING_SERVICES = "usingServices";
constexpr const char* KEY_CLOUD_VERSION = "cloudVersion";
constexpr const char* KEY_ROM_INSTALL = "romInstall";
constexpr const char* KEY_MODEL_TYPE = "modelType";
constexpr const char* KEY_UPDATE_TYPE = "updateType";
constexpr const char* KEY_IDLE_DOWNLOAD = "idleDownload";
constexpr const char* KEY_DOWNLOAD_URL = "downloadUrl";
constexpr const char* KEY_VERSION_URL = "versionUrl";

constexpr const char* MMS_MODEL_LIST_PATH = "/system/etc/dcas/dcas_model_list.json";
constexpr const char* OTA_MODEL_LIST = "model_ota_config.json";
constexpr const char* OTA_MODEL_LIST_BACKUP = "model_ota_config_backup.json";

constexpr const char* MODEL_CONFIG_PREFERENCE = "dcas_model_config_list";
constexpr const char* MODEL_CONFIG_PREFERENCE_BACKUP = "dcas_model_config_list_backup";

constexpr const char* MODEL_TYPE_OM = "OM";
constexpr const char* MODEL_TYPE_OMC = "OMC";
constexpr const char* MODEL_TYPE_MSL = "MSL";
constexpr const char* MODEL_TYPE_UNKNOWN = "UNKNOWN";

ModelConfigManager &ModelConfigManager::GetInstance()
{
    static ModelConfigManager instance;
    return instance;
}

int32_t ModelConfigManager::InitModelConfig()
{
    std::lock_guard<std::mutex> lock(mutex_);

    std::string productVersion = OHOS::system::GetParameter(PRODUCT_VERSION_KEY, "");
    if (productVersion.empty()) {
        MMS_LOGE("Get product version failed");
        cloudRomRootPath_ = CLOUD_ROM_PATH;
    } else {
        cloudRomRootPath_ = CLOUD_ROM_PATH + productVersion + "/";
    }
    MMS_CHECK_RETURN_LOGW(FileUtils::IsExistPath(MMS_MODEL_LIST_PATH),
        static_cast<int32_t>(MMSError::E_OK), "Model list file not exist, skip parsing");
    int32_t ret = ParseModelListJsonFile(MMS_MODEL_LIST_PATH, romModelConfigs_);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Parse rom box model list failed");
        return ret;
    }

    ret = HandleOtaConfigFile();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Handle service box model list failed");
        return ret;
    }
    ret = ParseModelListJsonFile(MMS_SERVICE_BOX_PATH + OTA_MODEL_LIST, otaModelConfigs_);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Parse service box model list failed");
        return ret;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelConfigManager::HandleOtaConfigFile()
{
    std::string targetPath = std::string(MMS_SERVICE_BOX_PATH) + OTA_MODEL_LIST;
    std::string backupPath = std::string(MMS_SERVICE_BOX_PATH) + OTA_MODEL_LIST_BACKUP;

    // Check config file and backup config file status.
    bool targetValid = CheckConfigFileStatus(targetPath, MODEL_CONFIG_PREFERENCE);
    if (targetValid) {
        MMS_LOGI("OTA config file status is ready");
        return static_cast<int32_t>(MMSError::E_OK);
    }
    bool backupValid = CheckConfigFileStatus(backupPath, MODEL_CONFIG_PREFERENCE_BACKUP);
    // Create new model list json file to service box
    if (!backupValid) {
        if (!CreateOtaJsonConfig()) {
            MMS_LOGE("Failed to create model config");
            return static_cast<int32_t>(MMSError::E_FAULT);
        }
        return static_cast<int32_t>(MMSError::E_OK);
    }
    // If the backup file exists, an exception occurs during the config operation after the model is downloaded.
    // Need to restore the model list.
    MMS_LOGW("OTA config backup file found, recovering from backup via copy");
    if (!RestoreConfigFromBackup()) {
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    std::string targetPathForChmod = std::string(MMS_SERVICE_BOX_PATH) + OTA_MODEL_LIST;
    if (!FileUtils::ChmodFileOrDir(targetPathForChmod.c_str(), CONFIG_FILE_PERMISSION)) {
        MMS_LOGE("Failed to set config file permission to 600");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    if (PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
                                                          static_cast<int32_t>(ConfigFileStatus::READY)) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to write config preference to ready");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    // Restore success, delete backup config file
    if (!FileUtils::DeleteFile(backupPath)) {
        MMS_LOGW("Could not delete OTA config copy file, error: %{public}s", strerror(errno));
    } else if (PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE_BACKUP,
                                                                 static_cast<int32_t>(ConfigFileStatus::NOEXIST)) !=
               static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Failed to write config preference to noExist");
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

// Check config file preference status, only ready file mean last file operation is success
bool ModelConfigManager::CheckConfigFileStatus(const std::string &path, const std::string &prefName)
{
    if (!FileUtils::IsExistPath(path)) {
        MMS_LOGI("Config file is not exist, prefName: %{public}s", prefName.c_str());
        return false;
    }
    int32_t prefValue = static_cast<int32_t>(ConfigFileStatus::NOEXIST);
    int32_t err = PreferenceManager::GetInstance().GetPreferenceInt(prefName, prefValue,
                                                                    static_cast<int32_t>(ConfigFileStatus::NOEXIST));
    if (err != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGI("Get config file preference: %{public}s failed, can not sure file is ready", prefName.c_str());
        return false;
    }
    if (prefValue != static_cast<int32_t>(ConfigFileStatus::READY)) {
        MMS_LOGI("config file preference: %{public}s is not ready, file is break", prefName.c_str());
        return false;
    }
    return true;
}

bool ModelConfigManager::CreateOtaJsonConfig()
{
    cJSON *rootJson = cJSON_CreateObject();
    if (!rootJson) {
        MMS_LOGE("Failed to create root json object");
        return false;
    }

    cJSON *modelsArray = cJSON_CreateArray();
    if (!modelsArray) {
        cJSON_Delete(rootJson);
        MMS_LOGE("Failed to create models array");
        return false;
    }

    if (!cJSON_AddItemToObject(rootJson, KEY_MODELS, modelsArray)) {
        cJSON_Delete(modelsArray);
        cJSON_Delete(rootJson);
        MMS_LOGE("Failed to add models array to root json object");
        return false;
    }

    int32_t ret = WriteJsonConfigFile(rootJson);
    cJSON_Delete(rootJson);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to write json config file");
        return false;
    }
    MMS_LOGI("Create ota config json file success");
    if (PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
                                                          static_cast<int32_t>(ConfigFileStatus::READY)) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to write config preference to ready");
        return false;
    }
    return true;
}

int32_t ModelConfigManager::ParseModelListJsonFile(const std::string &path, std::map<std::string, ModelConfig> &configs)
{
    cJSON *rootJson = nullptr;
    int32_t fileCode = ReadAndParseJsonFile(path, rootJson);
    if (fileCode != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Json file parse failed");
        if (rootJson) {
            cJSON_Delete(rootJson);
        }
        return fileCode;
    }

    int32_t parseCode = ParseModelList(rootJson, configs);
    cJSON_Delete(rootJson);

    if (parseCode != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Parse model list failed");
        return parseCode;
    }
    MMS_LOGI("Parse model list success");
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelConfigManager::ReadAndParseJsonFile(const std::string &filePath, cJSON *&rootJson)
{
    std::ifstream fileStream(filePath, std::ios::in | std::ios::binary);
    if (!fileStream.is_open()) {
        MMS_LOGE("file open failed");
        return static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED);
    }

    std::stringstream buffer;
    buffer << fileStream.rdbuf();
    std::string fileContent = buffer.str();
    if (fileContent.empty()) {
        MMS_LOGE("Json file is empty");
        return static_cast<int32_t>(MMSError::MANAGE_E_FILE_READ_FAILED);
    }

    rootJson = cJSON_Parse(fileContent.c_str());
    if (!rootJson) {
        MMS_LOGE("Parse model list json string failed");
        return static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR);
    }

    return static_cast<int32_t>(MMSError::E_OK);
}

std::string ModelConfigManager::ConvertCJSONValueToString(const cJSON *item)
{
    if (!item) {
        MMS_LOGE("Item is nullptr");
        return "";
    }
    if (cJSON_IsNull(item)) {
        MMS_LOGE("Json item is null");
        return "";
    }
    if (cJSON_IsString(item)) {
        return item->valuestring;
    }
    if (cJSON_IsNumber(item)) {
        if (item->valuedouble == item->valueint) {
            return std::to_string(item->valueint);
        }
        return std::to_string(item->valuedouble);
    }
    if (cJSON_IsBool(item)) {
        return cJSON_IsTrue(item) ? "true" : "false";
    }
    char *printed = cJSON_PrintUnformatted(item);
    if (printed) {
        std::string strValue = printed;
        cJSON_free(printed);
        return strValue;
    }
    MMS_LOGW("Item value is empty");
    return "";
}

int32_t ModelConfigManager::ParseModelParameters(const cJSON *paramJson, ModelParamMap &params)
{
    params.clear();

    if (!paramJson || !cJSON_IsObject(paramJson)) {
        MMS_LOGE("Invalid param");
        return static_cast<int32_t>(MMSError::MANAGE_E_INVALID_MODEL_PARAMETERS);
    }

    const cJSON *item = paramJson->child;
    while (item != nullptr) {
        const char *key = item->string;
        if (key) {
            params.emplace(key, ConvertCJSONValueToString(item));
        }
        item = item->next;
    }

    return static_cast<int32_t>(MMSError::E_OK);
}

bool IsValidString(const cJSON *node)
{
    return node && cJSON_IsString(node);
}

bool IsValidArray(const cJSON *node)
{
    return node && cJSON_IsArray(node);
}

bool IsValidBool(const cJSON *node)
{
    return node && cJSON_IsBool(node);
}

bool IsValidInt(const cJSON *node)
{
    return node && cJSON_IsNumber(node);
}

AdapterFrameworkType ModelConfigManager::ConvertModelType(const std::string &modelType) const
{
    if (modelType == MODEL_TYPE_OMC) {
        return AdapterFrameworkType::FRAMEWORK_CANN_OMC;
    }
    if (modelType == MODEL_TYPE_OM) {
        return AdapterFrameworkType::FRAMEWORK_CANN_OM;
    }
    if (modelType == MODEL_TYPE_MSL) {
        return AdapterFrameworkType::FRAMEWORK_MSL;
    }
    return AdapterFrameworkType::FRAMEWORK_UNKNOWN;
}

NetworkType ModelConfigManager::ConvertIdleDownloadToNetworkType(int32_t idleDownload) const
{
    if (idleDownload == 1) {
        return NetworkType::NETWORK_WIFI_AND_CELLULAR;
    }
    return NetworkType::NETWORK_ONLY_WIFI;
}

std::string ModelConfigManager::ConvertModelTypeToStr(AdapterFrameworkType modelType) const
{
    if (modelType == AdapterFrameworkType::FRAMEWORK_CANN_OMC) {
        return MODEL_TYPE_OMC;
    }
    if (modelType == AdapterFrameworkType::FRAMEWORK_CANN_OM) {
        return MODEL_TYPE_OM;
    }
    if (modelType == AdapterFrameworkType::FRAMEWORK_MSL) {
        return MODEL_TYPE_MSL;
    }
    return MODEL_TYPE_UNKNOWN;
}

bool ModelConfigManager::ValidateRequiredFields(const cJSON *modelName, const cJSON *otaPath,
    const cJSON *romPath, const cJSON *modelFiles, const cJSON *modelVersionCode,
    const cJSON *modelEnable, const cJSON *serviceName, const cJSON *usingServices,
    const cJSON *cloudVersion, const cJSON *romInstall, const cJSON *modelType)
{
    return IsValidString(modelName) && IsValidString(otaPath) && IsValidArray(modelFiles) &&
           IsValidString(modelVersionCode) && IsValidBool(modelEnable) && IsValidString(serviceName) &&
           IsValidArray(usingServices) && IsValidString(cloudVersion) && IsValidBool(romInstall) &&
           IsValidString(romPath) && IsValidString(modelType);
}

void ModelConfigManager::AssignModelFields(const cJSON *modelName, const cJSON *otaPath, const cJSON *romPath,
    const cJSON *modelVersionCode, const cJSON *modelEnable, const cJSON *serviceName,
    const cJSON *cloudVersion, const cJSON *romInstall, const cJSON *modelType,
    const cJSON *updateType, const cJSON *idleDownload, ModelConfig &modelConfig)
{
    modelConfig.modelName = modelName->valuestring;
    modelConfig.otaPath = otaPath->valuestring;
    modelConfig.romPath = romPath->valuestring;
    modelConfig.modelVersionCode = modelVersionCode->valuestring;
    modelConfig.modelEnable = modelEnable->valueint;
    modelConfig.serviceName = serviceName->valuestring;
    modelConfig.cloudVersion = cloudVersion->valuestring;
    modelConfig.romInstall = romInstall->valueint;
    modelConfig.modelType = ConvertModelType(modelType->valuestring);

    modelConfig.updateType = UpdateType::PLUGIN;
    if (updateType != nullptr && cJSON_IsString(updateType)) {
        std::string updateTypeStr = updateType->valuestring;
        if (updateTypeStr == UPDATE_TYPE_CLOUD_ROM) {
            modelConfig.updateType = UpdateType::CLOUD_ROM;
            modelConfig.otaPath = cloudRomRootPath_ + modelConfig.modelName;
        }
    }

    int32_t idleDownloadVal = IsValidInt(idleDownload) ? idleDownload->valueint : 0;
    modelConfig.network = ConvertIdleDownloadToNetworkType(idleDownloadVal);
}

int32_t ModelConfigManager::ParseSingleModel(const cJSON *modelItemJson, ModelConfig &modelConfig)
{
    modelConfig = ModelConfig{};
    if (!modelItemJson || !cJSON_IsObject(modelItemJson)) {
        MMS_LOGE("Invalid param");
        return static_cast<int32_t>(MMSError::MANAGE_E_INVALID_MODEL_ITEM);
    }

    // Parse required fields
    const cJSON *modelName = cJSON_GetObjectItemCaseSensitive(modelItemJson, KEY_MODEL_NAME);
    const cJSON *otaPath = cJSON_GetObjectItemCaseSensitive(modelItemJson, KEY_OTA_PATH);
    const cJSON *romPath = cJSON_GetObjectItemCaseSensitive(modelItemJson, KEY_ROM_PATH);
    const cJSON *modelFiles = cJSON_GetObjectItemCaseSensitive(modelItemJson, KEY_MODEL_FILE);
    const cJSON *modelVersionCode = cJSON_GetObjectItemCaseSensitive(modelItemJson, KEY_MODEL_VERSION_CODE);
    const cJSON *modelEnable = cJSON_GetObjectItemCaseSensitive(modelItemJson, KEY_MODEL_ENABLE);
    const cJSON *serviceName = cJSON_GetObjectItemCaseSensitive(modelItemJson, KEY_SERVICE_NAME);
    const cJSON *usingServices = cJSON_GetObjectItemCaseSensitive(modelItemJson, KEY_USING_SERVICES);
    const cJSON *cloudVersion = cJSON_GetObjectItemCaseSensitive(modelItemJson, KEY_CLOUD_VERSION);
    const cJSON *romInstall = cJSON_GetObjectItemCaseSensitive(modelItemJson, KEY_ROM_INSTALL);
    const cJSON *modelType = cJSON_GetObjectItemCaseSensitive(modelItemJson, KEY_MODEL_TYPE);
    const cJSON *updateType = cJSON_GetObjectItemCaseSensitive(modelItemJson, KEY_UPDATE_TYPE);
    const cJSON *idleDownload = cJSON_GetObjectItemCaseSensitive(modelItemJson, KEY_IDLE_DOWNLOAD);

    if (!ValidateRequiredFields(modelName, otaPath, romPath, modelFiles, modelVersionCode,
        modelEnable, serviceName, usingServices, cloudVersion, romInstall, modelType)) {
        MMS_LOGE("Json value is invalid");
        return static_cast<int32_t>(MMSError::MANAGE_E_MISSING_REQUIRED_FIELD);
    }

    AssignModelFields(modelName, otaPath, romPath, modelVersionCode, modelEnable, serviceName,
        cloudVersion, romInstall, modelType, updateType, idleDownload, modelConfig);

    // Optional cloud endpoints; absence is allowed (falls back to download adapter).
    const cJSON *downloadUrl = cJSON_GetObjectItemCaseSensitive(modelItemJson, KEY_DOWNLOAD_URL);
    if (IsValidString(downloadUrl)) {
        modelConfig.downloadUrl = downloadUrl->valuestring;
    }
    const cJSON *versionUrl = cJSON_GetObjectItemCaseSensitive(modelItemJson, KEY_VERSION_URL);
    if (IsValidString(versionUrl)) {
        modelConfig.versionUrl = versionUrl->valuestring;
    }

    ParseStringArray(modelFiles, modelConfig.modelFiles);
    ParseStringArray(usingServices, modelConfig.usingServices);
    if (modelConfig.modelName.empty() || modelConfig.otaPath.empty() || modelConfig.modelFiles.empty()) {
        MMS_LOGE("Json value is empty");
        return static_cast<int32_t>(MMSError::MANAGE_E_MISSING_REQUIRED_FIELD);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

void ModelConfigManager::ParseStringArray(const cJSON *arrayItem, std::vector<std::string> &targetVector)
{
    targetVector.clear();
    if (!arrayItem || !cJSON_IsArray(arrayItem)) {
        MMS_LOGE("Invalid param");
        return;
    }

    constexpr uint32_t MAX_ARRAY_SIZE = 1000;
    uint32_t count = 0;
    const cJSON *item = nullptr;
    cJSON_ArrayForEach(item, arrayItem)
    {
        if (count++ >= MAX_ARRAY_SIZE) {
            MMS_LOGE("Array size exceeds limit");
            return;
        }
        if (cJSON_IsString(item)) {
            targetVector.push_back(item->valuestring);
        }
    }
}

int32_t ModelConfigManager::ParseModelList(const cJSON *rootJson, std::map<std::string, ModelConfig> &configs)
{
    configs.clear();
    if (!rootJson || !cJSON_IsObject(rootJson)) {
        MMS_LOGE("JSON parse error");
        return static_cast<int32_t>(MMSError::MANAGE_E_JSON_PARSE_ERROR);
    }
    const cJSON *models = cJSON_GetObjectItemCaseSensitive(rootJson, KEY_MODELS);
    if (!models || !cJSON_IsArray(models)) {
        MMS_LOGE("models parse error");
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_LIST_PARSE_ERROR);
    }

    const cJSON *modelItem = nullptr;
    cJSON_ArrayForEach(modelItem, models)
    {
        if (!cJSON_IsObject(modelItem)) {
            MMS_LOGW("Model item parse error");
            continue;
        }

        const cJSON *modelName = cJSON_GetObjectItemCaseSensitive(modelItem, KEY_MODEL_NAME);
        if (!modelName || !cJSON_IsString(modelName)) {
            MMS_LOGW("Invalid model name");
            continue;
        }

        ModelConfig model;
        int32_t retCode = ParseSingleModel(modelItem, model);
        if (retCode == static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGI("success parse model: %{public}s\n", model.modelName.c_str());
            configs.emplace(model.modelName, std::move(model));
        } else {
            MMS_LOGW("fail parse model: %{public}s\n", modelName->valuestring);
        }
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelConfigManager::FlushModelConfig(const std::vector<ModelConfig> &modelConfigs, bool isAdd)
{
    MMS_LOGI("ModelConfigManager::FlushModelConfig Start flush config file");
    std::lock_guard<std::mutex> lock(mutex_);
    int32_t ret = BackupCurrentConfig();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to backup current config");
        return ret;
    }
    // Flush otaConfigList
    UpdateModelConfigsInternal(modelConfigs, isAdd);
    cJSON *rootJson = ConvertModelConfigsToJson();
    // Restore otaConfigList
    UpdateModelConfigsInternal(modelConfigs, !isAdd);
    if (!rootJson) {
        MMS_LOGE("Failed to convert model configs to json");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }

    ret = WriteJsonConfigFile(rootJson);
    cJSON_Delete(rootJson);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to write json config file");
        if (!RestoreConfigFromBackup()) {
            return static_cast<int32_t>(MMSError::E_FAULT);
        }
        return ret;
    }

    ret = CleanupBackupFile();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Failed to cleanup backup file, but config update succeeded");
    }

    // Finally flush otaConfigList
    UpdateModelConfigsInternal(modelConfigs, isAdd);
    MMS_LOGI("Model config flushed successfully");
    return static_cast<int32_t>(MMSError::E_OK);
}

void ModelConfigManager::GetAllModelConfig(std::vector<ModelConfig> &modelConfigs)
{
    std::lock_guard<std::mutex> lock(mutex_);
    modelConfigs.clear();

    std::map<std::string, ModelConfig> combined;

    for (const auto &[modelName, modelConfig] : romModelConfigs_) {
        combined[modelName] = modelConfig;
    }

    for (const auto &[modelName, modelConfig] : otaModelConfigs_) {
        combined[modelName] = modelConfig;
    }

    modelConfigs.reserve(combined.size());
    for (const auto &[_, config] : combined) {
        modelConfigs.push_back(config);
    }
}

void ModelConfigManager::UpdateModelConfigsInternal(const std::vector<ModelConfig> &modelConfigs, bool isAdd)
{
    for (const auto &config : modelConfigs) {
        if (isAdd) {
            otaModelConfigs_[config.modelName] = config;
        } else {
            auto it = otaModelConfigs_.find(config.modelName);
            if (it != otaModelConfigs_.end()) {
                otaModelConfigs_.erase(it);
            }
        }
    }
}

int32_t ModelConfigManager::BackupCurrentConfig()
{
    std::string targetPath = std::string(MMS_SERVICE_BOX_PATH) + OTA_MODEL_LIST;
    std::string backupPath = std::string(MMS_SERVICE_BOX_PATH) + OTA_MODEL_LIST_BACKUP;

    // Start write backup file, flush preference to modifying
    if (PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE_BACKUP,
                                                          static_cast<int32_t>(ConfigFileStatus::MODIFYING)) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to write backup preference to modifying");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }

    if (FileUtils::IsExistPath(backupPath)) {
        if (!FileUtils::DeleteFile(backupPath)) {
            MMS_LOGE("Failed to delete backup config file");
            return static_cast<int32_t>(MMSError::E_FAULT);
        }
    }

    if (FileUtils::IsExistPath(targetPath)) {
        if (!FileUtils::CopyFile(targetPath, MMS_SERVICE_BOX_PATH, OTA_MODEL_LIST_BACKUP)) {
            MMS_LOGE("Failed to backup current config");
            return static_cast<int32_t>(MMSError::E_FAULT);
        }
    }
    if (!FileUtils::ChmodFileOrDir(backupPath.c_str(), CONFIG_FILE_PERMISSION)) {
        MMS_LOGE("Failed to set config file permission to 600");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    // Write backup file success, flush preference to ready
    if (PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE_BACKUP,
                                                          static_cast<int32_t>(ConfigFileStatus::READY)) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to write backup preference to ready");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

bool ModelConfigManager::RestoreConfigFromBackup()
{
    std::string backupSrcPath = std::string(MMS_SERVICE_BOX_PATH) + OTA_MODEL_LIST_BACKUP;
    if (!FileUtils::CopyFile(backupSrcPath, MMS_SERVICE_BOX_PATH, OTA_MODEL_LIST)) {
        MMS_LOGE("Copy config backup file to restore failed");
        return false;
    }
    return true;
}

cJSON *ModelConfigManager::ConvertModelConfigsToJson()
{
    cJSON *rootJson = cJSON_CreateObject();
    if (!rootJson) {
        MMS_LOGE("Failed to create root json object");
        return nullptr;
    }

    cJSON *modelsArray = cJSON_CreateArray();
    if (!modelsArray) {
        cJSON_Delete(rootJson);
        MMS_LOGE("Failed to create models array");
        return nullptr;
    }
    if (!cJSON_AddItemToObject(rootJson, KEY_MODELS, modelsArray)) {
        cJSON_Delete(modelsArray);
        cJSON_Delete(rootJson);
        MMS_LOGE("Failed to add models array to root json object");
        return nullptr;
    }

    for (const auto &[modelName, modelConfig] : otaModelConfigs_) {
        cJSON *modelJson = CreateModelJson(modelConfig);
        if (!modelJson) {
            MMS_LOGE("Failed to create model json for: %{public}s", modelName.c_str());
            cJSON_Delete(modelsArray);
            cJSON_Delete(rootJson);
            return nullptr;
        }
        if (!cJSON_AddItemToArray(modelsArray, modelJson)) {
            cJSON_Delete(modelJson);
            cJSON_Delete(modelsArray);
            cJSON_Delete(rootJson);
            MMS_LOGE("Failed to add model json to models array");
            return nullptr;
        }
    }

    return rootJson;
}

int32_t ModelConfigManager::WriteJsonConfigFile(const cJSON *rootJson)
{
    if (!rootJson) {
        MMS_LOGE("Invalid json object");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }

    std::string targetPath = std::string(MMS_SERVICE_BOX_PATH) + OTA_MODEL_LIST;

    char *jsonStr = cJSON_PrintUnformatted(rootJson);
    if (!jsonStr) {
        MMS_LOGE("Failed to generate json string");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    // Start write config file, flush preference to modifying
    if (PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
                                                          static_cast<int32_t>(ConfigFileStatus::MODIFYING)) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        cJSON_free(jsonStr);
        MMS_LOGE("Failed to write config preference to modifying");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    std::ofstream fileStream(targetPath, std::ios::out | std::ios::trunc);
    if (!fileStream.is_open()) {
        MMS_LOGE("Failed to open config file for writing");
        cJSON_free(jsonStr);
        return static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED);
    }
    fileStream << jsonStr;
    cJSON_free(jsonStr);
    if (!fileStream) {
        MMS_LOGE("Failed to write to config file");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    fileStream.flush();
    fileStream.close();
    if (!FileUtils::ChmodFileOrDir(targetPath.c_str(), CONFIG_FILE_PERMISSION)) {
        MMS_LOGE("Failed to set config file permission to 600");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    // Write config file success, flush preference to ready
    if (PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE,
                                                          static_cast<int32_t>(ConfigFileStatus::READY)) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to write config preference to ready");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelConfigManager::CleanupBackupFile()
{
    std::string backupPath = std::string(MMS_SERVICE_BOX_PATH) + OTA_MODEL_LIST_BACKUP;
    if (FileUtils::IsExistPath(backupPath)) {
        if (!FileUtils::DeleteFile(backupPath)) {
            MMS_LOGE("Failed to delete backup config file");
            return static_cast<int32_t>(MMSError::E_FAULT);
        }
        MMS_LOGI("Backup config file delete successfully");
    }
    if (PreferenceManager::GetInstance().SetPreferenceInt(MODEL_CONFIG_PREFERENCE_BACKUP,
                                                          static_cast<int32_t>(ConfigFileStatus::NOEXIST)) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Failed to write backup preference to noexist");
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

cJSON *ModelConfigManager::CreateJsonStringArray(const std::vector<std::string> &stringArray)
{
    cJSON *jsonArray = cJSON_CreateArray();
    if (!jsonArray) {
        MMS_LOGE("Failed to create json array");
        return nullptr;
    }

    for (const auto &item : stringArray) {
        cJSON *itemJson = cJSON_CreateString(item.c_str());
        if (!itemJson) {
            MMS_LOGE("Failed to create:%{public}s", item.c_str());
            cJSON_Delete(jsonArray);
            return nullptr;
        }
        if (!cJSON_AddItemToArray(jsonArray, itemJson)) {
            MMS_LOGE("Failed to add item:%s", item.c_str());
            cJSON_Delete(itemJson);
            cJSON_Delete(jsonArray);
            return nullptr;
        }
    }

    return jsonArray;
}

bool ModelConfigManager::AddBaseFieldsToJson(cJSON *modelJson, const ModelConfig &modelConfig)
{
    const auto addStr = [&](const char *key, const std::string &val) -> bool {
        return cJSON_AddStringToObject(modelJson, key, val.c_str()) != nullptr;
    };
    return addStr(KEY_MODEL_NAME, modelConfig.modelName) && addStr(KEY_OTA_PATH, modelConfig.otaPath) &&
           addStr(KEY_ROM_PATH, modelConfig.romPath);
}

bool ModelConfigManager::AddServiceFieldsToJson(cJSON *modelJson, const ModelConfig &modelConfig)
{
    const auto addStr = [&](const char *key, const std::string &val) -> bool {
        return cJSON_AddStringToObject(modelJson, key, val.c_str()) != nullptr;
    };
    const auto addBool = [&](const char *key, bool val) -> bool {
        return cJSON_AddBoolToObject(modelJson, key, val) != nullptr;
    };
    cJSON *modelFilesArray = CreateJsonStringArray(modelConfig.modelFiles);
    if (modelFilesArray == nullptr ||
        !cJSON_AddItemToObjectCS(modelJson, KEY_MODEL_FILE, modelFilesArray)) {
        if (modelFilesArray != nullptr) {
            cJSON_Delete(modelFilesArray);
        }
        return false;
    }
    if (!addStr(KEY_MODEL_VERSION_CODE, modelConfig.modelVersionCode) ||
        !addBool(KEY_MODEL_ENABLE, modelConfig.modelEnable) ||
        !addStr(KEY_SERVICE_NAME, modelConfig.serviceName)) {
        return false;
    }
    cJSON *usingServicesArray = CreateJsonStringArray(modelConfig.usingServices);
    if (usingServicesArray == nullptr ||
        !cJSON_AddItemToObjectCS(modelJson, KEY_USING_SERVICES, usingServicesArray)) {
        if (usingServicesArray != nullptr) {
            cJSON_Delete(usingServicesArray);
        }
        return false;
    }
    return true;
}

bool ModelConfigManager::AddDescriptorFieldsToJson(cJSON *modelJson, const ModelConfig &modelConfig)
{
    const auto addStr = [&](const char *key, const std::string &val) -> bool {
        return cJSON_AddStringToObject(modelJson, key, val.c_str()) != nullptr;
    };
    const auto addBool = [&](const char *key, bool val) -> bool {
        return cJSON_AddBoolToObject(modelJson, key, val) != nullptr;
    };
    if (!addStr(KEY_CLOUD_VERSION, modelConfig.cloudVersion) ||
        !addBool(KEY_ROM_INSTALL, modelConfig.romInstall) ||
        !addStr(KEY_MODEL_TYPE, ConvertModelTypeToStr(modelConfig.modelType))) {
        return false;
    }
    std::string updateType = modelConfig.updateType == UpdateType::CLOUD_ROM
                                 ? UPDATE_TYPE_CLOUD_ROM
                                 : UPDATE_TYPE_PLUGIN;
    return addStr(KEY_UPDATE_TYPE, updateType);
}

bool ModelConfigManager::AddOptionalUrlsToJson(cJSON *modelJson, const ModelConfig &modelConfig)
{
    const auto addStr = [&](const char *key, const std::string &val) -> bool {
        return cJSON_AddStringToObject(modelJson, key, val.c_str()) != nullptr;
    };
    if (!modelConfig.downloadUrl.empty() && !addStr(KEY_DOWNLOAD_URL, modelConfig.downloadUrl)) {
        return false;
    }
    if (!modelConfig.versionUrl.empty() && !addStr(KEY_VERSION_URL, modelConfig.versionUrl)) {
        return false;
    }
    return true;
}

int32_t ModelConfigManager::AddModelFieldsToJson(cJSON *modelJson, const ModelConfig &modelConfig)
{
    MMS_CHECK_NULL_RETURN(modelJson, static_cast<int32_t>(MMSError::MANAGE_E_INVALID_JSON_OBJECT));
    if (!AddBaseFieldsToJson(modelJson, modelConfig)) {
        MMS_LOGE("Add modelName or otaPath or romPath to json object failed.");
        return static_cast<int32_t>(MMSError::MANAGE_E_JSON_ADD_ERROR);
    }
    if (!AddServiceFieldsToJson(modelJson, modelConfig)) {
        MMS_LOGE("Add modelFiles/modelVersionCode/serviceName/modelEnable/usingServices failed.");
        return static_cast<int32_t>(MMSError::MANAGE_E_JSON_ADD_ERROR);
    }
    if (!AddDescriptorFieldsToJson(modelJson, modelConfig)) {
        MMS_LOGE("Add cloudVersion or romInstall or modelType or updateType to json object failed.");
        return static_cast<int32_t>(MMSError::MANAGE_E_JSON_ADD_ERROR);
    }
    if (!AddOptionalUrlsToJson(modelJson, modelConfig)) {
        MMS_LOGE("Add downloadUrl or versionUrl to json object failed.");
        return static_cast<int32_t>(MMSError::MANAGE_E_JSON_ADD_ERROR);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

cJSON *ModelConfigManager::CreateModelJson(const ModelConfig &modelConfig)
{
    cJSON *modelJson = cJSON_CreateObject();
    if (!modelJson) {
        MMS_LOGE("Failed to create model json object");
        return nullptr;
    }

    int32_t ret = AddModelFieldsToJson(modelJson, modelConfig);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to add model fields to json");
        cJSON_Delete(modelJson);
        return nullptr;
    }
    return modelJson;
}

int32_t ModelConfigManager::GetInstallModelConfig(const std::string &modelName, ModelConfig &modelConfig)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = otaModelConfigs_.find(modelName);
    if (it != otaModelConfigs_.end()) {
        modelConfig = it->second;
        modelConfig.romInstall = false;
        return static_cast<int32_t>(MMSError::E_OK);
    }
    MMS_LOGW("Model not install by ota");
    // If not find, read from ROM config
    it = romModelConfigs_.find(modelName);
    if (it == romModelConfigs_.end()) {
        MMS_LOGE("Model not found in all config file");
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND);
    }
    if (!it->second.romInstall) {
        modelConfig = it->second;
        MMS_LOGI("Model not ROM preInstall");
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL);
    }
    modelConfig = it->second;
    return static_cast<int32_t>(MMSError::E_OK);
}

std::string ModelConfigManager::GetInstalledModelPath(const std::string &modelName, const std::string &modelFile,
                                                      ModelConfig &modelConfig)
{
    std::lock_guard<std::mutex> lock(mutex_);

    auto it = romModelConfigs_.find(modelName);
    MMS_CHECK_RETURN_LOGE(it != romModelConfigs_.end(), "", "Model: %{public}s not support", modelName.c_str());
    MMS_CHECK_RETURN_LOGE(!it->second.modelFiles.empty(), "", "Model: %{public}s files is empty", modelName.c_str());

    modelConfig = it->second;
    // Default model file is first
    std::string filePath = modelFile.empty() ? modelConfig.modelFiles[0] : modelFile;
    MMS_CHECK_RETURN_LOGE(std::find(modelConfig.modelFiles.begin(), modelConfig.modelFiles.end(), filePath) !=
                               modelConfig.modelFiles.end(),
                          "", "ModelFile not find in config: %{public}s", modelName.c_str());

    if (modelConfig.updateType == UpdateType::CLOUD_ROM) {
        std::string normalPath = FileUtils::NormalizePath(modelConfig.otaPath + "/" + filePath);
        MMS_CHECK_RETURN_LOGE(FileUtils::IsExistPath(normalPath), "", "Model: %{public}s files not exist",
                              modelName.c_str());
        return normalPath;
    }

    auto otaIt = otaModelConfigs_.find(modelName);
    std::string basePath;
    if (otaIt != otaModelConfigs_.end()) {
        MMS_LOGI("Model install by ota");
        basePath = FileUtils::NormalizePath(modelConfig.otaPath + "/" + otaIt->second.modelVersionCode);
    } else {
        MMS_CHECK_RETURN_LOGE(modelConfig.romInstall && !modelConfig.romPath.empty(), "",
                              "Model not download: %{public}s", modelName.c_str());
        basePath = modelConfig.romPath;
    }

    return FileUtils::NormalizePath(basePath + "/" + filePath);
}

int32_t ModelConfigManager::GetModelConfig(const std::string &modelName, ModelConfig &modelConfig)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (otaModelConfigs_.empty() && romModelConfigs_.empty()) {
        MMS_LOGE("Model configuration map is empty.");
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_CONFIG_EMPTY);
    }

    auto it = otaModelConfigs_.find(modelName);
    if (it != otaModelConfigs_.end()) {
        modelConfig = it->second;
        return static_cast<int32_t>(MMSError::E_OK);
    }
    it = romModelConfigs_.find(modelName);
    if (it == romModelConfigs_.end()) {
        MMS_LOGE("Model not found in all config file");
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND);
    }
    modelConfig = it->second;
    return static_cast<int32_t>(MMSError::E_OK);
}

// Read ROM config
bool ModelConfigManager::IsModelSupported(const std::string &modelName, ModelConfig &romConfig)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (romModelConfigs_.empty()) {
        MMS_LOGE("Model configuration map is empty.");
        return false;
    }

    auto it = romModelConfigs_.find(modelName);
    if (it == romModelConfigs_.end()) {
        MMS_LOGW("Model not found in configuration map: %{public}s", modelName.c_str());
        return false;
    }
    romConfig = it->second;
    return true;
}

}  // namespace ModelManagerService
}  // namespace OHOS
