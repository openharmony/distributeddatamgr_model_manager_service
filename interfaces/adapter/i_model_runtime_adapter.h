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

#ifndef I_MODEL_RUNTIME_ADAPTER_H
#define I_MODEL_RUNTIME_ADAPTER_H

#include <cstdint>
#include <string>
#include <vector>

#include "model_runtime_types.h"

namespace OHOS {
namespace ModelManagerService {

struct ModelRunResult {
    int32_t errorCode = 0;
    std::vector<std::vector<float>> outputData;
};

// Runtime adapter contract: while a model instance is loaded or running, the
// adapter MUST hold a shared flock (LOCK_SH) on <modelPath>/.lock and release it
// only when the instance is finally unloaded. Cleanup takes the exclusive lock
// (LOCK_EX) on the same file, so a loaded/running model can never be deleted.
class IModelRuntimeExtend {
public:
    virtual ~IModelRuntimeExtend() = default;
    virtual int32_t LoadModelInstance(const std::string& modelName, const std::string& modelPath,
        int32_t deviceId, int32_t modelType) = 0;
    virtual int32_t RunModelInstance(const std::string& modelName,
        const std::vector<std::vector<uint8_t>>& inputData,
        std::vector<std::vector<float>>& outputData) = 0;
    virtual int32_t RunModelInstanceWithFd(const std::string& modelName, int inputFd,
        int inputSize, int outputFd, int outputSize) = 0;
    virtual int32_t UnloadModelInstance(const std::string& modelName) = 0;
    virtual void DestroyAllInstances() = 0;
    // On-line compilation of a downloaded model (e.g. .om -> .omc). The
    // concrete compilation backend stays out of this component; the runtime
    // adapter SO provides it. Contract: E_OK + non-empty outputPath means
    // success; E_OK + empty outputPath means the environment does not support
    // compilation; any other non-zero value is a failure.
    virtual int32_t CompileModel(const std::string& modelName, const std::string& modelPath,
        int32_t modelType, std::string& outputPath) = 0;
};

} // namespace ModelManagerService
} // namespace OHOS

#endif // I_MODEL_RUNTIME_ADAPTER_H
