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

#ifndef MMS_MODEL_INSTALL_SIZE_STORE_H
#define MMS_MODEL_INSTALL_SIZE_STORE_H

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>

#include "preference_store.h"

namespace OHOS {
namespace ModelManagerService {

// Stores the installed size (bytes) of each model in the dedicated preference
// file "dcasModelInstallSize", keyed by modelName. The value is written when an
// install finishes and invalidated when the model is cleaned. Reads are served
// from an in-memory cache. Callers that only have a cache miss fall back to one
// directory scan and write the result back.
class ModelInstallSizeStore {
public:
    static ModelInstallSizeStore &GetInstance();

    int32_t Init();
    int32_t Deinit();
    int32_t GetInstallSize(const std::string &modelName, uint64_t &size, bool &hasRecord);
    int32_t SetInstallSize(const std::string &modelName, uint64_t size);
    int32_t RemoveInstallSize(const std::string &modelName);

private:
    ModelInstallSizeStore();
    ~ModelInstallSizeStore();
    ModelInstallSizeStore(const ModelInstallSizeStore &) = delete;
    ModelInstallSizeStore &operator=(const ModelInstallSizeStore &) = delete;
    ModelInstallSizeStore(ModelInstallSizeStore &&) = delete;
    ModelInstallSizeStore &operator=(ModelInstallSizeStore &&) = delete;

    std::unique_ptr<PreferenceStore> store_;
    std::map<std::string, uint64_t> cache_;
    std::recursive_mutex mutex_;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_MODEL_INSTALL_SIZE_STORE_H
