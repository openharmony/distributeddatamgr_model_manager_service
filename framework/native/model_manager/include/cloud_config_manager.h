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
// download adapter sits behind the IModelDownloadAdapter boundary; HTTPS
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
    int32_t GetInstallModelConfig(const std::string &modelName, ModelConfig &modelConfig) override;
    std::string GetInstalledModelPath(const std::string &modelName, const std::string &modelFile,
        ModelConfig &modelConfig) override;
    bool IsModelSupported(const std::string &modelName, ModelConfig &outConfig) override;
    int32_t FlushModelConfig(const std::vector<ModelConfig> &modelConfigs, bool isAdd) override;
    void GetAllModelConfig(std::vector<ModelConfig> &modelConfigs) override;
    int32_t GetModelConfig(const std::string &modelName, ModelConfig &modelConfig) override;

    // ---- support-list refresh ----
    // Called once during service init on a background thread. forceRefresh is
    // set when the local install list is missing/empty.
    void RequestRefresh(bool forceRefresh);

    // Synchronous refresh for an update check. Pulls the support list at most
    // once per 24h; returns true when a fresh list was merged. The caller then
    // runs the check against the (possibly updated) local list.
    bool RefreshForCheckUpdate();

    // Parses a support list body and merges it into the local config state.
    // newModels returns the names of the newly added cloud models and of the
    // built-in entries the cloud lists from now on: those become ordinary
    // HTTPS entries in the same merge (the built-in descriptor is dropped) and
    // their status is initialised like the one of a new model.
    int32_t MergeSupportList(const std::string &body, std::vector<std::string> &newModels);

    // Fills an empty install table from the built-in ROM/OTA model list so
    // that queries can be answered before the first support-list fetch. Each
    // entry's modelVersionCode is the built-in installed version, or
    // MMS_MODEL_VERSION_UNINSTALLED when the built-in list does not have the
    // model installed; its updateType keeps the built-in value and its
    // descriptor (paths, files, pre-install flag, network, framework) is the
    // built-in one. A table that already has entries is left untouched, so a
    // fetched list is never replaced by the baseline.
    // The installed version of a seeded entry is written to the install-version
    // preference, where every installed version lives, so that it survives the
    // first support-list merge and a restart. No sandbox file is written.
    int32_t SeedBaseline(const std::vector<ModelConfig> &baseline);

    // Gives every carried-over built-in entry (PLUGIN/CLOUD_ROM) the
    // descriptor of the built-in list (paths, files, pre-install flag,
    // network, framework). install_models.json does not carry those fields, so
    // this is repeated after every load. Entries the cloud lists (HTTPS) are
    // left untouched.
    int32_t ReattachBuiltInDescriptors(const std::vector<ModelConfig> &builtIn);

    // True when the table holds at least one carried-over built-in entry.
    bool HasBuiltInEntries();

private:
    CloudConfigManager() = default;
    ~CloudConfigManager() override = default;
    CloudConfigManager &operator=(const CloudConfigManager &) = delete;
    CloudConfigManager(const CloudConfigManager &) = delete;

    // ---- config persistence helpers ----
    std::string GetInstallVersionPrefKey(const std::string &modelName) const;
    // The stored install version of a model. HTTPS versions are canonical
    // "v<major>.<minor>.<patch>" strings and anything else stored for an HTTPS
    // entry means "not installed". A carried-over built-in entry keeps the
    // version spelling of the built-in list, which is opaque here.
    std::string ReadInstallVersion(const std::string &modelName, UpdateType type) const;
    int32_t WriteInstallVersion(const std::string &modelName, const std::string &version);
    int32_t ReadServerBaseUrl();
    int32_t LoadInstallModelsFile();
    // Writes install_models.json atomically: backup -> write -> restore/cleanup.
    // The caller holds configMutex_ (the table is read under it); fileMutex_
    // serialises the file-level sequence between the flush and merge paths.
    int32_t WriteInstallModelsFile();
    // Undoes a failed write of path after BackupInstallModelsFile succeeded:
    // a previous complete list is restored from the backup at backupPath and
    // marked READY again, while a failed first write is removed so the next
    // load sees "not fetched yet". The backup and the MODIFYING status are
    // kept when the restore fails, so the next InitModelConfig retries it.
    // fileMutex_ is held by the caller.
    void RollbackFailedInstallModelsWrite(const std::string &path, const std::string &backupPath);
    int32_t ReplaceInstallModels(const std::vector<ModelConfig> &models);
    void FillRuntimeModelConfig(ModelConfig &config) const;

    // ---- atomic write helpers (same pattern as LocalModelConfigManager) ----
    int32_t BackupInstallModelsFile();
    bool RestoreInstallModelsFromBackup();
    int32_t CleanupInstallModelsBackup();
    // Startup self-heal for a write or backup interrupted by a process
    // restart; called from InitModelConfig before the file is loaded.
    void RecoverInstallModelsFile();

    // ---- refresh internals ----
    void Refresh(bool forceRefresh);
    bool BeginRefresh();
    void FinishRefresh(RefreshResult result, const std::string &reason = "");
    bool IsRefreshDue() const;

    std::mutex configMutex_;
    std::map<std::string, ModelConfig> installModelConfigs_;
    std::string serverBaseUrl_;

    std::mutex fileMutex_;

    std::mutex refreshMutex_;
    bool refreshing_ = false;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // CLOUD_CONFIG_MANAGER_H
