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

#include "mms_model_status_callback.h"
#include "mms_logger.h"
#include "mms_error_code.h"
#include "mms_manager.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
// Statuses in which a download attempt has definitively failed.
bool IsFailureStatus(ModelStatus status)
{
    return status == ModelStatus::DOWNLOAD_FAILED || status == ModelStatus::COPY_FAILED ||
           status == ModelStatus::INSTALL_FAILED || status == ModelStatus::COMPILE_FAILED;
}
}  // namespace

MmsModelStatusCallback::MmsModelStatusCallback()
{
}

MmsModelStatusCallback::~MmsModelStatusCallback()
{
    MMSManager::GetInstance().ClearDeathCallback();
}

int32_t MmsModelStatusCallback::OnModelStatusChanged(int32_t error, const ModelDownloadInfo& info)
{
    MMS_LOGI("MmsModelStatusCallback::OnModelStatusChanged: error=%{public}d, modelName=%{public}s",
        error, info.GetName().c_str());
    sptr<IModelStatusCallback> callback = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_[info.GetName()] = info.GetStatus();
    
        if (callbacks_.empty()) {
            MMS_LOGE("Sdk no callback to notify");
            return static_cast<int32_t>(MMSError::E_NOT_REGISTER_CALLBACK);
        }
        auto it = callbacks_.find(info.GetName());
        if (it == callbacks_.end()) {
            MMS_LOGE("Not find model callback register");
            return static_cast<int32_t>(MMSError::E_NOT_REGISTER_CALLBACK);
        }
        // Only the callback is taken under the lock. It runs below without
        // mutex_, because the business may call an SDK interface from inside
        // it (download, register or unregister a callback) on the same
        // thread, and those interfaces lock this mutex_ again.
        callback = it->second;
    }
    callback->OnModelStatusChanged(error, info);
    // Download failed or success, no need set recover flag
    // User-switch pause is transient; keep the recover flag so the SDK can resume later.
    // A network error on a status that is not a failure is a hold the service ends by itself
    // once the network allows it, like a pause the user switched away from.
    bool networkHold = IsNetworkError(error) && !IsFailureStatus(info.GetStatus());
    if ((error != static_cast<int32_t>(MMSError::E_OK) &&
         error != static_cast<int32_t>(MMSError::MANAGE_E_USER_SWITCH_PAUSED) && !networkHold) ||
        info.GetStatus() == ModelStatus::READY) {
        MMS_LOGI("Download fail or Download success, set model no triger");
        MMSManager::GetInstance().SetModelIsTriggerDownload(info, false);
    }
    // Model starts downloading, mark as recoverable (for SDK auto-resume on SA restart)
    if (info.GetStatus() == ModelStatus::DOWNLOADING ||
        error == static_cast<int32_t>(MMSError::MANAGE_USER_AGREE)) {
        MMS_LOGI("Model DOWNLOADING, set model trigger download");
        MMSManager::GetInstance().SetModelIsTriggerDownload(info, true);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

void MmsModelStatusCallback::RegisterCallback(const std::string &modelName, const sptr<IModelStatusCallback> &callback)
{
    if (modelName.empty()) {
        MMS_LOGE("ModelName is empty");
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    callbacks_[modelName] = callback;
    MMS_LOGI("Mms client register callback success");
}

void MmsModelStatusCallback::UnregisterCallback(const std::string &modelName)
{
    if (modelName.empty()) {
        MMS_LOGE("UnregisterCallback failed: modelName is empty");
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    callbacks_.erase(modelName);
    status_.erase(modelName);
    MMS_LOGI("Mms client unregister callback success, model=%{public}s", modelName.c_str());
}

}  // namespace ModelManagerService
}  // namespace OHOS