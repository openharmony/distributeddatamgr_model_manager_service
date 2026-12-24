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

#ifndef LOCAL_MODEL_CONFIG_MANAGER_H
#define LOCAL_MODEL_CONFIG_MANAGER_H

#include <map>
#include <mutex>
#include <string>
#include <vector>

#include <cJSON.h>
#include "model_config_manager.h"

namespace OHOS {
namespace ModelManagerService {

// ROM/OTA preinstalled configuration. Selected at runtime when the ROM
// descriptor /system/etc/dcas/dcas_model_list.json exists. Configuration data
// (ModelConfig/ModelParamMap/UpdateType) comes from the shared
// model_download_types.h contract.
class LocalModelConfigManager : public IModelConfigManager {
public:
    static LocalModelConfigManager &GetInstance();

    int32_t InitModelConfig() override;
    int32_t GetInstallModelConfig(const std::string &modelName, ModelConfig &modelConfig,
                                  InstallConfigView view = InstallConfigView::INSTALLED_ONLY) override;
    std::string GetInstalledModelPath(const std::string &modelName, const std::string &modelFile,
        ModelConfig &modelConfig) override;
    bool IsModelSupported(const std::string &modelName, ModelConfig &romConfig) override;
    int32_t FlushModelConfig(const std::vector<ModelConfig> &modelConfigs, bool isAdd) override;
    void GetAllModelConfig(std::vector<ModelConfig> &modelConfigs) override;
    // Returns a copy of the data-side (OTA) install records only, for the
    // startup stale-record reconciliation (no ROM merge, no aging inheritance).
    void GetOtaModelConfigs(std::vector<ModelConfig> &modelConfigs) override;
    bool GetOtaModelConfig(const std::string &modelName, ModelConfig &modelConfig) override;
    int32_t GetModelConfig(const std::string &modelName, ModelConfig &modelConfig) override;

    // Resolves the real install dir of a model (with the version level for
    // plugin delivery), matching ModelFileManager's install path construction.
    // Returns an empty string when the model is not an aging target (ROM
    // preinstalled on the read-only system partition).
    static std::string GetInstallModelDir(const ModelConfig &modelConfig);

public:
    std::string ConvertModelTypeToStr(AdapterFrameworkType modelType) const;

private:
    LocalModelConfigManager() = default;
    ~LocalModelConfigManager() = default;
    LocalModelConfigManager &operator=(const LocalModelConfigManager &) = delete;
    LocalModelConfigManager(LocalModelConfigManager &&) = delete;
    LocalModelConfigManager &operator=(LocalModelConfigManager &&) = delete;

    int32_t ParseModelListJsonFile(const std::string &path, std::map<std::string, ModelConfig> &configs);
    int32_t HandleOtaConfigFile();
    int32_t ReadAndParseJsonFile(const std::string &filePath, cJSON *&rootJson);
    int32_t ParseModelParameters(const cJSON *paramJson, ModelParamMap &params);
    int32_t ParseSingleModel(const cJSON *modelItemJson, ModelConfig &modelConfig);
    // Cross-field validation after all fields of a single model are parsed.
    int32_t ValidateParsedModel(const ModelConfig &modelConfig) const;
    void ParseOptionalFields(const cJSON *modelItemJson, const cJSON *updateType, const cJSON *idleDownload,
                             const cJSON *agingDays, const cJSON *isSystemBasic, ModelConfig &modelConfig);
    int32_t ParseModelList(const cJSON *rootJson, std::map<std::string, ModelConfig> &configs);
    std::string ConvertCJSONValueToString(const cJSON *item);
    void ParseStringArray(const cJSON *arrayItem, std::vector<std::string> &targetVector);
    bool CheckConfigFileStatus(const std::string &path, const std::string &perfName);
    bool IsValidString(const cJSON *item) const;
    bool IsValidArray(const cJSON *item) const;
    bool IsValidBool(const cJSON *item) const;
    bool IsValidInt(const cJSON *item) const;

    int32_t BackupCurrentConfig();
    bool RestoreConfigFromBackup();
    cJSON *ConvertModelConfigsToJson();
    int32_t WriteJsonConfigFile(const cJSON *rootJson);
    int32_t CleanupBackupFile();
    void UpdateModelConfigsInternal(const std::vector<ModelConfig> &modelConfigs, bool isAdd);

    cJSON *CreateJsonStringArray(const std::vector<std::string> &stringArray);
    // 将字符串数组转为 json array 并挂载到 modelJson，失败时内部回收 array
    bool AddArrayField(cJSON *modelJson, const char *key, const std::vector<std::string> &values);
    cJSON *CreateModelJson(const ModelConfig &modelConfig);
    int32_t AddModelFieldsToJson(cJSON *modelJson, const ModelConfig &modelConfig);
    int32_t AddModelBasicFieldsToJson(cJSON *modelJson, const ModelConfig &modelConfig);
    int32_t AddModelExtraFieldsToJson(cJSON *modelJson, const ModelConfig &modelConfig);
    bool CreateOtaJsonConfig();
    void InheritAgingFieldsFromRom(const std::string &modelName, ModelConfig &modelConfig);
    bool BuildInFlightModelConfig(const ModelConfig &romConfig, ModelConfig &modelConfig) const;
    AdapterFrameworkType ConvertModelType(const std::string &modelType) const;

private:
    NetworkType ConvertIdleDownloadToNetworkType(int32_t idleDownload) const;

    std::map<std::string, ModelConfig> otaModelConfigs_;
    std::map<std::string, ModelConfig> romModelConfigs_;
    std::mutex mutex_;
    std::string cloudRomRootPath_;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // LOCAL_MODEL_CONFIG_MANAGER_H
