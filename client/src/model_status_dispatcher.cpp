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

#include "model_status_dispatcher.h"

#include <algorithm>

#include "mms_client.h"
#include "mms_error_code.h"
#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {

sptr<ModelStatusDispatcher> ModelStatusDispatcher::GetInstance()
{
    static sptr<ModelStatusDispatcher> instance = sptr<ModelStatusDispatcher>::MakeSptr();
    return instance;
}

int32_t ModelStatusDispatcher::Subscribe(const std::string &modelName,
    const sptr<IModelStatusCallback> &listener)
{
    if (modelName.empty() || listener == nullptr) {
        MMS_LOGE("Subscribe failed: invalid param");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    bool first = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto &listeners = listeners_[modelName];
        for (const auto &item : listeners) {
            if (item == listener) {
                // Idempotent: the same track bridge is already subscribed for this model.
                return static_cast<int32_t>(MMSError::E_OK);
            }
        }
        first = listeners.empty();
        listeners.push_back(listener);
    }
    if (!first) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    // First listener of the model: register the dispatcher with the service (synchronous IPC,
    // must be called without mutex_ held).
    int32_t ret = MMSClient::GetInstance().RegisterStatusCallback(ModelDownloadInfo(modelName),
        GetInstance());
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Register status callback failed, modelName=%{public}s, ret=%{public}d",
            modelName.c_str(), ret);
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = listeners_.find(modelName);
        if (it != listeners_.end()) {
            auto &listeners = it->second;
            listeners.erase(std::remove(listeners.begin(), listeners.end(), listener), listeners.end());
            if (listeners.empty()) {
                listeners_.erase(it);
            }
        }
        return ret;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelStatusDispatcher::Unsubscribe(const std::string &modelName,
    const sptr<IModelStatusCallback> &listener)
{
    if (modelName.empty() || listener == nullptr) {
        MMS_LOGE("Unsubscribe failed: invalid param");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    bool last = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = listeners_.find(modelName);
        if (it == listeners_.end()) {
            return static_cast<int32_t>(MMSError::E_OK);
        }
        auto &listeners = it->second;
        listeners.erase(std::remove(listeners.begin(), listeners.end(), listener), listeners.end());
        if (listeners.empty()) {
            listeners_.erase(it);
            last = true;
        }
    }
    if (!last) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    // Last listener of the model: unregister the dispatcher from the service (synchronous IPC).
    return MMSClient::GetInstance().UnregisterStatusCallback(ModelDownloadInfo(modelName));
}

int32_t ModelStatusDispatcher::OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info)
{
    std::vector<sptr<IModelStatusCallback>> listeners;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = listeners_.find(info.GetName());
        if (it == listeners_.end() || it->second.empty()) {
            MMS_LOGW("Model: %{public}s has no status listener", info.GetName().c_str());
            return static_cast<int32_t>(MMSError::E_OK);
        }
        listeners = it->second;  // Copy and release the lock before dispatching.
    }
    for (const auto &listener : listeners) {
        if (listener != nullptr) {
            listener->OnModelStatusChanged(error, info);
        }
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

}  // namespace ModelManagerService
}  // namespace OHOS
