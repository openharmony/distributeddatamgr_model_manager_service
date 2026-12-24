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

#ifndef CLOUD_CONFIG_MANAGER_H
#define CLOUD_CONFIG_MANAGER_H

#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "model_config_manager.h"
#include "model_version_utils.h"

namespace OHOS {
namespace ModelManagerService {

// Outcome of one support-list refresh; reported in FinishRefresh logs.
enum class RefreshResult {
    SUCCESS,
    SKIPPED_NOT_DUE,
    SKIPPED_NO_WIFI,
    FAILED_FETCH,
    FAILED_PARSE,
};

// Default HTTPS configuration manager. It is the framework-internal
// IModelConfigManager implementation for the cloud-descriptor path. The
// download adapter is a separate component with its own boundary; HTTPS
// configuration management stays inside the core service.
// It owns the install_models.json persistence, the installed-version
// preferences and the runtime URL derivation, and additionally fetches
// support_models.json on first init and whenever an
// update check is triggered (at most once per 24h).
class CloudConfigManager : public IModelConfigManager {
public:
    static CloudConfigManager &GetInstance();

    // ---- IModelConfigManager (HTTPS built-in config) ----
    int32_t InitModelConfig() override;
    // The in-flight view is a ROM/OTA-only concept (compile window between
    // download and install); the HTTPS backend has no ROM preinstall state,
    // so the view parameter is accepted and ignored.
    int32_t GetInstallModelConfig(const std::string &modelName, ModelConfig &modelConfig,
                                  InstallConfigView view = InstallConfigView::INSTALLED_ONLY) override;
    std::string GetInstalledModelPath(const std::string &modelName, const std::string &modelFile,
        ModelConfig &modelConfig) override;
    bool IsModelSupported(const std::string &modelName, ModelConfig &outConfig) override;
    int32_t FlushModelConfig(const std::vector<ModelConfig> &modelConfigs, bool isAdd) override;
    void GetAllModelConfig(std::vector<ModelConfig> &modelConfigs) override;
    // On the HTTPS path every install record is a data-side record, so the
    // OTA-only view equals the full list.
    void GetOtaModelConfigs(std::vector<ModelConfig> &modelConfigs) override;
    bool GetOtaModelConfig(const std::string &modelName, ModelConfig &modelConfig) override;
    int32_t GetModelConfig(const std::string &modelName, ModelConfig &modelConfig) override;

    // ---- support-list refresh ----
    // Called once during service init on a background thread. forceRefresh is
    // set when the local install list is missing/empty.
    void RequestRefresh(bool forceRefresh);

    // Synchronous refresh for an update check. Pulls the support list at most
    // once per 24h; returns true when a fresh list was merged. The caller then
    // runs the check against the (possibly updated) local list.
    bool RefreshForCheckUpdate();

    // Parses a support list body and merges it into the local config state;
    // returns the newly added model names via newModels.
    int32_t MergeSupportList(const std::string &body, std::vector<std::string> &newModels);

private:
    CloudConfigManager() = default;
    ~CloudConfigManager() override = default;
    CloudConfigManager &operator=(const CloudConfigManager &) = delete;
    CloudConfigManager(const CloudConfigManager &) = delete;

    // ---- config persistence helpers ----
    std::string GetInstallVersionPrefKey(const std::string &modelName) const;
    std::string ReadInstallVersion(const std::string &modelName) const;
    int32_t WriteInstallVersion(const std::string &modelName, const std::string &version);
    int32_t ReadServerBaseUrl();
    int32_t LoadInstallModelsFile();
    int32_t WriteInstallModelsFile();
    int32_t ReplaceInstallModels(const std::vector<ModelConfig> &models);
    void FillRuntimeModelConfig(ModelConfig &config) const;

    // ---- refresh internals ----
    void Refresh(bool forceRefresh);
    bool BeginRefresh();
    void FinishRefresh(RefreshResult result, const std::string &reason = "");
    bool IsRefreshDue() const;

    std::mutex configMutex_;
    std::map<std::string, ModelConfig> installModelConfigs_;
    std::string serverBaseUrl_;

    std::mutex refreshMutex_;
    bool refreshing_ = false;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // CLOUD_CONFIG_MANAGER_H
