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

#include <map>
#include <mutex>

#include "model_status_callback_stub.h"
#include "model_download_info.h"

namespace OHOS {
namespace ModelManagerService {

// Same public surface as the L2 client aggregator: fans a status change out
// to the per-model sptr<IModelStatusCallback> registered by the application.
class MmsModelStatusCallback : public ModelStatusCallbackStub {
public:
    MmsModelStatusCallback() = default;
    ~MmsModelStatusCallback() override = default;

    int32_t OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = callbacks_.find(info.GetName());
        if (it != callbacks_.end() && it->second != nullptr) {
            it->second->OnModelStatusChanged(error, info);
        }
        status_[info.GetName()] = info.GetStatus();
        return 0;
    }

    void RegisterCallback(const std::string &modelName, const sptr<IModelStatusCallback> &callback)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        callbacks_[modelName] = callback;
    }

    void UnregisterCallback(const std::string &modelName)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        callbacks_.erase(modelName);
        status_.erase(modelName);
    }

private:
    std::mutex mutex_;
    std::map<std::string, sptr<IModelStatusCallback>> callbacks_;
    std::map<std::string, ModelStatus> status_;
};

} // namespace ModelManagerService
} // namespace OHOS
