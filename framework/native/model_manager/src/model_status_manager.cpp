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
#include "model_config_manager.h"
#include "preference_manager.h"

namespace OHOS {
namespace ModelManagerService {
// Status contract: cleanup values follow WAITING_AUTH(11); compile values are
// kept after them with a reserved gap (14-29) so old values stay distinguishable.
static_assert(static_cast<int32_t>(ModelStatus::DELETING) == 12, "DELETING must stay at 12");
static_assert(static_cast<int32_t>(ModelStatus::DELETE_FAILED) == 13, "DELETE_FAILED must stay at 13");
static_assert(static_cast<int32_t>(ModelStatus::COMPILING) == 30, "COMPILING must stay at 30");
static_assert(static_cast<int32_t>(ModelStatus::COMPILE_FAILED) == 31, "COMPILE_FAILED must stay at 31");
// MANAGE_E_MODEL_COMPILE_FAILED must stay in the Manage layer at 0x01AE3037
static_assert(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED) == 0x01AE3037,
    "MANAGE_E_MODEL_COMPILE_FAILED must stay at 0x01AE3037");

ModelStatusManager &ModelStatusManager::GetInstance()
{
    static ModelStatusManager instance;
    return instance;
}

void ModelStatusManager::BuildValidTransitions()
{
    validStateTrans_ = {
        // 首启空表为 UNKNOWN，须能接收失败终态；NEED_UPDATE 为重启后恢复的持久化状态；
        // DELETE_FAILED 为清理中断后重启收敛（DELETING → DELETE_FAILED）写入的持久化状态
        {ModelStatus::UNKNOWN,
         {ModelStatus::READY, ModelStatus::UNDOWNLOADED, ModelStatus::DOWNLOAD_FAILED, ModelStatus::DOWNLOAD_PAUSED,
          ModelStatus::INSTALL_FAILED, ModelStatus::COPY_FAILED, ModelStatus::COMPILE_FAILED,
          ModelStatus::NEED_UPDATE, ModelStatus::DELETE_FAILED}},
        // NEED_UPDATE → READY：检测结果显示已无新版本时回退；→ UNDOWNLOADED：老化/云端移除
        {ModelStatus::NEED_UPDATE,
         {ModelStatus::READY, ModelStatus::UNDOWNLOADED, ModelStatus::DOWNLOADING, ModelStatus::DELETING}},
        // 编译入口仅 INSTALLING：DOWNLOADING → COMPILING 无代码可达路径
        {ModelStatus::DOWNLOADING,
         {ModelStatus::READY, ModelStatus::DOWNLOAD_FAILED, ModelStatus::DOWNLOAD_PAUSED, ModelStatus::INSTALLING,
          ModelStatus::UNDOWNLOADED, ModelStatus::COPYING}},
        // READY 唯一表示可用，不可回 COMPILING；→ INSTALL_FAILED 为配置落盘失败补偿；
        // → DELETING 为主动清理
        {ModelStatus::READY,
         {ModelStatus::NEED_UPDATE, ModelStatus::DOWNLOADING, ModelStatus::UNDOWNLOADED,
          ModelStatus::INSTALL_FAILED, ModelStatus::DELETING}},
        // COMPILING → UNDOWNLOADED 为编译失败终态；不设 → COMPILE_FAILED（重启收敛走 UNKNOWN → COMPILE_FAILED）
        {ModelStatus::COMPILING,
         {ModelStatus::READY, ModelStatus::INSTALL_FAILED, ModelStatus::UNDOWNLOADED}},
        // COMPILE_FAILED 可重试编译或重新下载；不设 → COPYING/INSTALLING（无代码可达路径）
        // COMPILE_FAILED → UNDOWNLOADED 为重触发失败收敛终态；缺此边状态会滞留 COMPILING 导致 SA 无法卸载
        // COMPILE_FAILED → DELETING 为主动清理入口（cleanModel 允许清理编译失败模型）
        {ModelStatus::COMPILE_FAILED,
         {ModelStatus::COMPILING, ModelStatus::DOWNLOADING, ModelStatus::READY, ModelStatus::DOWNLOAD_FAILED,
          ModelStatus::DOWNLOAD_PAUSED, ModelStatus::UNDOWNLOADED, ModelStatus::DELETING}},
        {ModelStatus::DOWNLOAD_PAUSED,
            {ModelStatus::DOWNLOADING, ModelStatus::UNDOWNLOADED, ModelStatus::DOWNLOAD_FAILED,
                // -> READY: cancelling the paused download keeps the installed version usable
                ModelStatus::READY}},
        // -> READY: cancelling the failed download keeps the installed version usable
        {ModelStatus::DOWNLOAD_FAILED,
            {ModelStatus::DOWNLOADING, ModelStatus::UNDOWNLOADED, ModelStatus::DOWNLOAD_PAUSED,
                ModelStatus::READY}},
        {ModelStatus::UNDOWNLOADED, {ModelStatus::DOWNLOADING, ModelStatus::UNDOWNLOADED}},
        {ModelStatus::COPYING, {ModelStatus::COPY_FAILED, ModelStatus::INSTALLING}},
        {ModelStatus::COPY_FAILED,
         {ModelStatus::COPYING, ModelStatus::UNDOWNLOADED, ModelStatus::READY, ModelStatus::DELETING}},
        {ModelStatus::INSTALLING,
         {ModelStatus::READY, ModelStatus::INSTALL_FAILED, ModelStatus::DOWNLOAD_FAILED, ModelStatus::COMPILING}},
        {ModelStatus::INSTALL_FAILED,
         {ModelStatus::INSTALLING, ModelStatus::UNDOWNLOADED, ModelStatus::READY, ModelStatus::DOWNLOAD_FAILED,
          ModelStatus::DELETING}},
        // Cleanup: DELETING is written only after all checks pass and directory
        // deletion starts; failure converges to DELETE_FAILED, success to
        // UNDOWNLOADED. DELETE_FAILED can be retried.
        {ModelStatus::DELETING, {ModelStatus::DELETE_FAILED, ModelStatus::UNDOWNLOADED}},
        {ModelStatus::DELETE_FAILED,
         {ModelStatus::DELETING, ModelStatus::UNDOWNLOADED, ModelStatus::DOWNLOADING}},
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

std::string ModelStatusManager::ModelStatus2Str(const ModelStatus &status) const {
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
        {ModelStatus::INSTALL_FAILED, "INSTALL_FAILED"},
        {ModelStatus::WAITING_AUTH, "WAITING_AUTH"},
        {ModelStatus::DELETING, "DELETING"},
        {ModelStatus::DELETE_FAILED, "DELETE_FAILED"},
        {ModelStatus::COMPILING, "COMPILING"},
        {ModelStatus::COMPILE_FAILED, "COMPILE_FAILED"}
    };

    auto it = statusToStringMap.find(status);
    if (it != statusToStringMap.end()) {
        return it->second;
    }
    return "UNKNOWN";
}

std::vector<std::string> ModelStatusManager::GetConvergedCompileModels()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return convergedCompileModels_;
}

bool ModelStatusManager::HasActiveDeployment() const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    for (const auto &item : modelStatus_) {
        // COMPILE_FAILED / UNDOWNLOADED are terminal statuses, they must not keep the SA alive.
        // DELETING is an in-flight cleanup: the directory is still being removed, so it must keep
        // the SA alive until the delete converges (DELETE_FAILED / UNDOWNLOADED).
        if (item.second == ModelStatus::DOWNLOADING || item.second == ModelStatus::COPYING ||
            item.second == ModelStatus::INSTALLING || item.second == ModelStatus::COMPILING ||
            item.second == ModelStatus::DELETING) {
            MMS_LOGI("Model: %{public}s is in active status: %{public}s", item.first.c_str(),
                      ModelStatus2Str(item.second).c_str());
            return true;
        }
    }
    return false;
}

void ModelStatusManager::InitSingleModelStatus(const ModelConfig &modelConfig)
{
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
        return;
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
        case ModelStatus::DELETING:
            // The service died during cleanup: converge so a later cleanModel
            // call can retry.
            SetModelStatus(modelName, ModelStatus::DELETE_FAILED);
            MMS_LOGI("Model %{public}s: DELETING -> DELETE_FAILED", modelName.c_str());
            break;
        case ModelStatus::COMPILING:
            SetModelStatus(modelName, ModelStatus::COMPILE_FAILED);
            MMS_LOGI("Model %{public}s: COMPILING -> COMPILE_FAILED", modelName.c_str());
            {
                std::lock_guard<std::recursive_mutex> lock(mutex_);
                convergedCompileModels_.push_back(modelName);
            }
            break;
        default:
            SetModelStatus(modelName, savedStatus);
            MMS_LOGI("Model %{public}s: restored status from preference", modelName.c_str());
            break;
    }
}

int32_t ModelStatusManager::InitModelStatus()
{
    std::vector<ModelConfig> modelConfigs;
    ModelConfigManager::GetInstance().GetAllModelConfig(modelConfigs);
    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        convergedCompileModels_.clear();
    }

    for (const auto &modelConfig : modelConfigs) {
        InitSingleModelStatus(modelConfig);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

}  // namespace ModelManagerService
}  // namespace OHOS
