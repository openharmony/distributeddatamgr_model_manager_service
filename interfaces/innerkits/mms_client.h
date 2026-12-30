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

#ifndef MMS_SDK_INCLUDE_CLIENT_H
#define MMS_SDK_INCLUDE_CLIENT_H

#include <chrono>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <vector>

#include "mms_model_status_callback.h"
#include "imodel_manager_service.h"
#include "imodel_status_callback.h"
#include "model_download_info.h"

#ifndef API_EXPORT
#define API_EXPORT __attribute__((visibility("default")))
#endif

namespace OHOS {
namespace ModelManagerService {
constexpr uint32_t DEFAULT_UNLOAD_TIME = 10;
constexpr uint32_t MAX_UNLOAD_TIME = 30;
// Mirrors the service-side telemetry limit; longer names are rejected up front.
constexpr size_t MAX_MODEL_NAME_LENGTH = 256;
class API_EXPORT MMSClient {
public:
    static MMSClient &GetInstance();

    int32_t CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable);
    int32_t RegisterStatusCallback(const ModelDownloadInfo &info,
                                        const sptr<IModelStatusCallback> &statusCallback);
    int32_t UnregisterStatusCallback(const ModelDownloadInfo &info);
    int32_t GetInstallInfo(const std::string &modelName, ModelDownloadInfo &info);
    int32_t GetModelList(std::vector<ModelDownloadInfo> &infos);
    int32_t CleanModel(const ModelDownloadInfo &info);
    int32_t Download(const ModelDownloadInfo &info);
    int32_t DownloadByCaller(const ModelDownloadInfo &info, int32_t callerPid, uint32_t callerTokenId);
    int32_t Cancel(const ModelDownloadInfo &info);
    int32_t Pause(const ModelDownloadInfo &info);
    int32_t Resume(const ModelDownloadInfo &info);
    int32_t DownloadByAuth(const ModelDownloadInfo &info, DownloadAuthResult authResult);
    int32_t ReportModelUsage(const std::string &modelName);

private:
    MMSClient();
    ~MMSClient();
    MMSClient(const MMSClient &) = delete;
    MMSClient &operator=(const MMSClient &) = delete;
    MMSClient(MMSClient &&) = delete;
    MMSClient &operator=(MMSClient &&) = delete;
    int32_t RegisterSdkCallback(const ModelDownloadInfo &info, sptr<IModelManagerService> proxy);
    // Checks every registered model for updates and restarts the 12-hour timer.
    void RunUpdateChecker();
    // Records the model as registered and starts the 12-hour update check
    // timer when it is not running. Called with mutex_ held.
    void StartAutoCheckUpdate(const std::string &modelName);
    // Starts (or restarts) the 12-hour timer without holding mutex_.
    int32_t StartAutoCheckTimer();
    // Reports an available update to the business callback registered for the
    // model. The callback runs without holding mutex_.
    void NotifyUpdateAvailable(const ModelDownloadInfo &info);

    std::mutex mutex_;
    sptr<MmsModelStatusCallback> mmsModelCallback_;
    // Models with a registered status callback; the auto check covers them.
    std::unordered_set<std::string> registeredModels_;
    bool isAutoCheckRunning_ = false;
};
}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_SDK_INCLUDE_CLIENT_H