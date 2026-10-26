/*
 * Copyright (c) 2025-2026 Huawei Device Co., Ltd.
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

#include "service_callback_manager.h"
#include "mms_error_code.h"
#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {

sptr<ServiceCallbackManager> &ServiceCallbackManager::GetInstance()
{
    static sptr<ServiceCallbackManager> instance = new ServiceCallbackManager();
    return instance;
}

int32_t ServiceCallbackManager::RegisterCallback(pid_t pid, const std::string &modelName,
                                                 const sptr<IModelStatusCallback> &callback)
{
    if (modelName.empty() || callback == nullptr) {
        MMS_LOGE("Invalid param");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    std::lock_guard<std::mutex> lock(mutex_);
    auto &pidMap = callbackMap_[modelName];
    pidMap[pid] = callback;
    MMS_LOGI("RegisterCallback success, PID=%{public}d, model=%{public}s, total PIDs=%{public}zu", pid,
              modelName.c_str(), pidMap.size());
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ServiceCallbackManager::UnregisterCallback(pid_t pid, const std::string &modelName)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = callbackMap_.find(modelName);
    if (it == callbackMap_.end()) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    auto &pidMap = it->second;
    pidMap.erase(pid);
    if (pidMap.empty()) {
        callbackMap_.erase(it);
    }
    MMS_LOGI("UnregisterCallback success, PID=%{public}d, model=%{public}s", pid, modelName.c_str());
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ServiceCallbackManager::OnModelStatusChanged(int32_t errCode, const ModelDownloadInfo &info)
{
    std::map<pid_t, sptr<IModelStatusCallback>> pidMap;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = callbackMap_.find(info.GetName());
        if (it == callbackMap_.end() || it->second.empty()) {
            MMS_LOGW("Model: %{public}s not register callback", info.GetName().c_str());
            return static_cast<int32_t>(MMSError::E_OK);
        }
        pidMap = it->second;
    }
    for (const auto &[pid, callback] : pidMap) {
        if (callback != nullptr) {
            MMS_LOGI("OnModelStatusChanged notify PID=%{public}d, model=%{public}s, status=%{public}d", pid,
                      info.GetName().c_str(), static_cast<int>(info.GetStatus()));
            callback->OnModelStatusChanged(errCode, info);
        }
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

void ServiceCallbackManager::ClearCallbacksByPid(pid_t pid)
{
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = callbackMap_.begin(); it != callbackMap_.end();) {
        it->second.erase(pid);
        if (it->second.empty()) {
            it = callbackMap_.erase(it);
        } else {
            ++it;
        }
    }
    MMS_LOGI("ClearCallbacksByPid success, PID=%{public}d", pid);
}

}  // namespace ModelManagerService
}  // namespace OHOS
