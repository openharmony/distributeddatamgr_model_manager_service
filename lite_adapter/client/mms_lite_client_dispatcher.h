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

#ifndef MMS_LITE_CLIENT_DISPATCHER_H
#define MMS_LITE_CLIENT_DISPATCHER_H

#include <map>
#include <mutex>
#include <string>

#include "imodel_status_callback.h"
#include "model_download_info.h"

namespace OHOS {
namespace ModelManagerService {

// Process-wide registry of application status callbacks on the lite client.
// The local ipc_single status-push stub forwards here; MMSClient registers
// the per-model application callbacks through these helpers.
class MmsLiteClientCallbackCenter {
public:
    static MmsLiteClientCallbackCenter &GetInstance()
    {
        static MmsLiteClientCallbackCenter instance;
        return instance;
    }

    void Register(const std::string &modelName, const sptr<IModelStatusCallback> &cb)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        callbacks_[modelName] = cb;
    }

    void Unregister(const std::string &modelName)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        callbacks_.erase(modelName);
    }

    void Dispatch(int32_t error, const ModelDownloadInfo &info)
    {
        sptr<IModelStatusCallback> cb;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto it = callbacks_.find(info.GetName());
            if (it != callbacks_.end()) {
                cb = it->second;
            }
        }
        if (cb != nullptr) {
            cb->OnModelStatusChanged(error, info);
        }
    }

private:
    MmsLiteClientCallbackCenter() = default;
    std::mutex mutex_;
    std::map<std::string, sptr<IModelStatusCallback>> callbacks_;
};

void MmsLiteClientCallbackDispatcher(int32_t error, const ModelDownloadInfo &info)
{
    MmsLiteClientCallbackCenter::GetInstance().Dispatch(error, info);
}

} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_LITE_CLIENT_DISPATCHER_H
