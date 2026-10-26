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

#include "model_download_info.h"
#include "i_model_config_manager.h"

namespace OHOS {
namespace ModelManagerService {
class ModelStatusManager {
public:
    static ModelStatusManager &GetInstance();
    int32_t SetModelStatus(const std::string &modelName, const ModelStatus &targetStatus);
    ModelStatus GetModelStatus(const std::string &modelName);
    int32_t InitModelStatus();
    std::string ModelStatus2Str(const ModelStatus &status);
    ModelStatus TransitionTo(const ModelStatus &currentState, const ModelStatus &targetStatus);
    bool HasActiveDeployment();
    void SetConfigManager(IModelConfigManager *manager);

private:
    ModelStatusManager();
    ~ModelStatusManager() = default;
    ModelStatusManager &operator=(const ModelStatusManager &) = delete;
    ModelStatusManager(ModelStatusManager &&) = delete;
    ModelStatusManager &operator=(ModelStatusManager &&) = delete;

    void BuildValidTransitions();
    bool IsValidStatusTransition(ModelStatus currentState, ModelStatus targetStatus);

    std::recursive_mutex mutex_;
    std::unordered_map<std::string, ModelStatus> modelStatus_;
    std::unordered_map<ModelStatus, std::vector<ModelStatus>> validStateTrans_;
    IModelConfigManager *configManager_ = nullptr;
};
}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // MMS_MODEL_STATUS_MANAGER_H