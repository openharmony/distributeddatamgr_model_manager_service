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

#ifndef SERVICE_CALLBACK_MANAGER_H
#define SERVICE_CALLBACK_MANAGER_H

#include <map>
#include <mutex>
#include <string>

#include "model_status_callback_stub.h"
#include "model_download_info.h"

namespace OHOS {
namespace ModelManagerService {

class ServiceCallbackManager : public ModelStatusCallbackStub {
public:
    static sptr<ServiceCallbackManager>& GetInstance();

    // Registration business callback（PID + ModelName）
    int32_t RegisterCallback(pid_t pid, const std::string &modelName,
                             const sptr<IModelStatusCallback> &callback);

    // Deregistering the service callback function.
    int32_t UnregisterCallback(pid_t pid, const std::string &modelName);

    // Implementing the Stub Interface: Notifying All Registered Services by Model Name.
    int32_t OnModelStatusChanged(int32_t errCode, const ModelDownloadInfo &info) override;

    // Clean all callbacks for the specified PID (called when the process dies)
    void ClearCallbacksByPid(pid_t pid);

private:
    ServiceCallbackManager() = default;
    ~ServiceCallbackManager() = default;

    // Secondary index: model name → (PID → callback)
    std::map<std::string, std::map<pid_t, sptr<IModelStatusCallback>>> callbackMap_;
    std::mutex mutex_;
};

}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // SERVICE_CALLBACK_MANAGER_H