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

#ifndef MMS_SDK_INCLUDE_MODEL_STATUS_DISPATCHER_H
#define MMS_SDK_INCLUDE_MODEL_STATUS_DISPATCHER_H

#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "imodel_status_callback.h"
#include "model_download_info.h"
#include "model_status_callback_stub.h"

namespace OHOS {
namespace ModelManagerService {

// Process-wide fan-out for model status callbacks, shared by the dynamic (NAPI) and the
// static (ANI) ArkTS tracks. Each track registers its own singleton bridge here; the
// dispatcher keeps one listener list per model and owns the service registration refcount,
// so neither track can overwrite the other track's callback slot in the client router.
class ModelStatusDispatcher : public ModelStatusCallbackStub {
public:
    static sptr<ModelStatusDispatcher> GetInstance();

    // Adds the listener for the model (idempotent). The first listener of a model
    // registers this dispatcher with the service.
    int32_t Subscribe(const std::string &modelName, const sptr<IModelStatusCallback> &listener);

    // Removes the listener for the model (no-op when absent). The last listener of a model
    // unregisters this dispatcher from the service; the returned error is the IPC result.
    int32_t Unsubscribe(const std::string &modelName, const sptr<IModelStatusCallback> &listener);

    int32_t OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override;

    // Public so that sptr::MakeSptr can construct the process-wide singleton; obtain the
    // instance through GetInstance().
    ModelStatusDispatcher() = default;
    ~ModelStatusDispatcher() override = default;

private:
    std::mutex mutex_;
    std::map<std::string, std::vector<sptr<IModelStatusCallback>>> listeners_;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_SDK_INCLUDE_MODEL_STATUS_DISPATCHER_H
