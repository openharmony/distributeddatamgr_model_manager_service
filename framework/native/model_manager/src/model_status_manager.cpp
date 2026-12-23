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

#include "model_status_manager.h"

#include "mms_logger.h"
#include "file_utils.h"
#include "preference_manager.h"

namespace OHOS {
namespace ModelManagerService {
ModelStatusManager &ModelStatusManager::GetInstance()
{
    static ModelStatusManager instance;
    return instance;
}

void ModelStatusManager::BuildValidTransitions()
{
    validStateTrans_ = {
        {ModelStatus::UNKNOWN,
         {ModelStatus::READY, ModelStatus::UNDOWNLOADED, ModelStatus::DOWNLOAD_FAILED, ModelStatus::DOWNLOAD_PAUSED,
          ModelStatus::INSTALL_FAILED, ModelStatus::COPY_FAILED}},
        {ModelStatus::NEED_UPDATE, {ModelStatus::DOWNLOADING}},
        // INSTALL_FAILED is a legal target of DOWNLOADING: the install stage
        // of a HTTPS model is entered from DOWNLOADING, so a package that
        // fails its checksum (reported by the adapter) or its extraction
        // (reported by the manager) ends the download with INSTALL_FAILED.
        {ModelStatus::DOWNLOADING,
         {ModelStatus::READY, ModelStatus::DOWNLOAD_FAILED, ModelStatus::DOWNLOAD_PAUSED, ModelStatus::INSTALLING,
          ModelStatus::UNDOWNLOADED, ModelStatus::COPYING, ModelStatus::INSTALL_FAILED}},
        {ModelStatus::READY, {ModelStatus::NEED_UPDATE, ModelStatus::DOWNLOADING, ModelStatus::UNDOWNLOADED}},
        {ModelStatus::DOWNLOAD_PAUSED,
         {ModelStatus::DOWNLOADING, ModelStatus::UNDOWNLOADED, ModelStatus::DOWNLOAD_FAILED}},
        {ModelStatus::DOWNLOAD_FAILED,
         {ModelStatus::DOWNLOADING, ModelStatus::UNDOWNLOADED, ModelStatus::DOWNLOAD_PAUSED}},
        {ModelStatus::UNDOWNLOADED, {ModelStatus::DOWNLOADING, ModelStatus::UNDOWNLOADED}},
        {ModelStatus::COPYING, {ModelStatus::COPY_FAILED, ModelStatus::INSTALLING}},
        {ModelStatus::COPY_FAILED, {ModelStatus::COPYING, ModelStatus::UNDOWNLOADED, ModelStatus::READY}},
        {ModelStatus::INSTALLING, {ModelStatus::READY, ModelStatus::INSTALL_FAILED}},
        {ModelStatus::INSTALL_FAILED, {ModelStatus::INSTALLING, ModelStatus::UNDOWNLOADED, ModelStatus::READY}},
    };
}

ModelStatusManager::ModelStatusManager()
{
    BuildValidTransitions();
}

ModelStatus ModelStatusManager::TransitionTo(const ModelStatus &currentState, const ModelStatus &targetStatus)
{
    auto it = validStateTrans_.find(currentState);
    if (it == validStateTrans_.end()) {
        MMS_LOGE("No valid transitions from state %{public}s.", ModelStatus2Str(currentState).c_str());
        return currentState;
    }

    const auto &allowedStates = it->second;
    if (std::find(allowedStates.begin(), allowedStates.end(), targetStatus) != allowedStates.end()) {
        return targetStatus;
    }

    MMS_LOGW("Invalid transition from: %{public}s, to %{public}s.", ModelStatus2Str(currentState).c_str(),
        ModelStatus2Str(targetStatus).c_str());
    return currentState;
}

int32_t ModelStatusManager::SetModelStatus(const std::string &modelName, const ModelStatus &targetStatus)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ModelStatus currentState = GetModelStatus(modelName);
    if (currentState == targetStatus) {
        MMS_LOGD("No transition: already in %{public}s.", ModelStatus2Str(currentState).c_str());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    ModelStatus newState = TransitionTo(currentState, targetStatus);
    if (newState == currentState) {
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED);
    }

    if (PreferenceManager::GetInstance().SetPreferenceInt(modelName, static_cast<int32_t>(newState)) !=
        static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Failed to write model: %{public}s preference to :%{public}s", modelName.c_str(),
            ModelStatus2Str(newState).c_str());
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED);
    }

    modelStatus_[modelName] = newState;
    MMS_LOGI("Set model: %{public}s status from: %{public}s to: %{public}s ", modelName.c_str(),
        ModelStatus2Str(currentState).c_str(), ModelStatus2Str(newState).c_str());
    return static_cast<int32_t>(MMSError::E_OK);
}

ModelStatus ModelStatusManager::GetModelStatus(const std::string &modelName)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = modelStatus_.find(modelName);
    if (it != modelStatus_.end()) {
        MMS_LOGI("Model: current state is %{public}s", ModelStatus2Str(it->second).c_str());
        return it->second;
    }
    MMS_LOGI("modelName: %{public}s not found", modelName.c_str());
    return ModelStatus::UNKNOWN;
}

std::string ModelStatusManager::ModelStatus2Str(const ModelStatus &status)
{
    static const std::unordered_map<ModelStatus, std::string> statusToStringMap = {
        {ModelStatus::UNKNOWN, "UNKNOWN"},
        {ModelStatus::READY, "READY"},
        {ModelStatus::UNDOWNLOADED, "UNDOWNLOADED"},
        {ModelStatus::DOWNLOADING, "DOWNLOADING"},
        {ModelStatus::DOWNLOAD_FAILED, "DOWNLOAD_FAILED"},
        {ModelStatus::DOWNLOAD_PAUSED, "DOWNLOAD_PAUSED"},
        {ModelStatus::NEED_UPDATE, "NEED_UPDATE"},
        {ModelStatus::COPYING, "COPYING"},
        {ModelStatus::COPY_FAILED, "COPY_FAILED"},
        {ModelStatus::INSTALLING, "INSTALLING"},
        {ModelStatus::INSTALL_FAILED, "INSTALL_FAILED"}
    };

    auto it = statusToStringMap.find(status);
    if (it != statusToStringMap.end()) {
        return it->second;
    }
    return "UNKNOWN";
}

int32_t ModelStatusManager::InitModelStatus()
{
    std::vector<ModelConfig> modelConfigs;
    ModelConfigManager::GetInstance().GetAllModelConfig(modelConfigs);

    for (const auto &modelConfig : modelConfigs) {
        const std::string &modelName = modelConfig.modelName;

        int32_t prefValue = static_cast<int32_t>(ModelStatus::UNKNOWN);
        int32_t err = PreferenceManager::GetInstance().GetPreferenceInt(modelName, prefValue,
                                                                        static_cast<int>(ModelStatus::UNKNOWN));
        // If not find model status, or status is unknown, set status by romInstall
        if (err != static_cast<int32_t>(MMSError::E_OK) || prefValue == static_cast<int>(ModelStatus::UNKNOWN)) {
            if (modelConfig.romInstall) {
                SetModelStatus(modelName, ModelStatus::READY);
                MMS_LOGI("Model %{public}s: romInstall=true, set status to READY", modelName.c_str());
            } else {
                SetModelStatus(modelName, ModelStatus::UNDOWNLOADED);
                MMS_LOGI("Model %{public}s: romInstall=false, set status to UNDOWNLOADED", modelName.c_str());
            }
            continue;
        }
        // If find status, flush model status
        ModelStatus savedStatus = static_cast<ModelStatus>(prefValue);
        switch (savedStatus) {
            case ModelStatus::DOWNLOADING:
                SetModelStatus(modelName, ModelStatus::DOWNLOAD_FAILED);
                MMS_LOGI("Model %{public}s: DOWNLOADING -> DOWNLOAD_FAILED", modelName.c_str());
                break;
            case ModelStatus::INSTALLING:
                SetModelStatus(modelName, ModelStatus::INSTALL_FAILED);
                MMS_LOGI("Model %{public}s: INSTALLING -> INSTALL_FAILED", modelName.c_str());
                break;
            case ModelStatus::COPYING:
                SetModelStatus(modelName, ModelStatus::COPY_FAILED);
                MMS_LOGI("Model %{public}s: COPYING -> COPY_FAILED", modelName.c_str());
                break;
            default:
                SetModelStatus(modelName, savedStatus);
                MMS_LOGI("Model %{public}s: restored status from preference", modelName.c_str());
                break;
        }
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

bool ModelStatusManager::HasActiveDeployment()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    for (const auto &item : modelStatus_) {
        if (item.second == ModelStatus::DOWNLOADING ||
            item.second == ModelStatus::COPYING ||
            item.second == ModelStatus::INSTALLING) {
            MMS_LOGI("HasActiveDeployment: model=%{public}s is in %{public}s state",
                item.first.c_str(), ModelStatus2Str(item.second).c_str());
            return true;
        }
    }
    return false;
}

}  // namespace ModelManagerService
}  // namespace OHOS