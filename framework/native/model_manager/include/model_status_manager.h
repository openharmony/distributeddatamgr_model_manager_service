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

#ifndef MMS_MODEL_STATUS_MANAGER_H
#define MMS_MODEL_STATUS_MANAGER_H

#include <map>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "model_download_info.h"

namespace OHOS {
namespace ModelManagerService {
struct ModelConfig;

class ModelStatusManager {
public:
    static ModelStatusManager &GetInstance();
    int32_t SetModelStatus(const std::string &modelName, const ModelStatus &targetStatus);
    ModelStatus GetModelStatus(const std::string &modelName);
    int32_t InitModelStatus();
    std::string ModelStatus2Str(const ModelStatus &status) const;
    ModelStatus TransitionTo(const ModelStatus &currentState, const ModelStatus &targetStatus);
    // Snapshot by value: callers hold it outside the manager lock, so a reference would dangle on later writes.
    std::vector<std::string> GetConvergedCompileModels();
    // True when any model is in an active deployment status (DOWNLOADING/COPYING/INSTALLING/COMPILING/DELETING),
    // so the SA must not be unloaded while a model is being delivered, compiled or cleaned.
    bool HasActiveDeployment() const;
private:
    ModelStatusManager();
    ~ModelStatusManager() = default;
    ModelStatusManager &operator=(const ModelStatusManager &) = delete;
    ModelStatusManager(ModelStatusManager &&) = delete;
    ModelStatusManager &operator=(ModelStatusManager &&) = delete;

    void BuildValidTransitions();
    bool IsValidStatusTransition(ModelStatus currentState, ModelStatus targetStatus);
    // 开机恢复单个模型状态：无记录按 romInstall 初始化，有记录收敛中间态
    void InitSingleModelStatus(const ModelConfig &modelConfig);

    mutable std::recursive_mutex mutex_;
    std::unordered_map<std::string, ModelStatus> modelStatus_;
    std::unordered_map<ModelStatus, std::vector<ModelStatus>> validStateTrans_;
    std::vector<std::string> convergedCompileModels_;
};
}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // MMS_MODEL_STATUS_MANAGER_H