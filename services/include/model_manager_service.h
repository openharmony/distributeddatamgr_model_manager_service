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

#ifndef MMS_SERVICE_INCLUDE_SERVICE_H
#define MMS_SERVICE_INCLUDE_SERVICE_H

#include <atomic>

#include "iremote_object.h"
#include "system_ability.h"

#include "model_manager_service_stub.h"
#include "mms_event_subscriber.h"
#include "mms_ffrt.h"
#include "mms_extend_loader.h"
#include "model_download_info.h"
#include "model_status_callback_proxy.h"
#include "model_runtime_types.h"
#include "service_callback_manager.h"

namespace OHOS {
namespace ModelManagerService {
class ModelManagerService
    : public SystemAbility, public ModelManagerServiceStub {
    DECLARE_SYSTEM_ABILITY(ModelManagerService);

public:
    ModelManagerService(int32_t saId, bool runOnCreate);
    ~ModelManagerService() = default;

    int32_t Init();
    virtual int32_t CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable) override;
    virtual int32_t RegisterStatusCallback(const ModelDownloadInfo &info,
                                                const sptr<IModelStatusCallback> &statusCallback) override;
    virtual int32_t UnregisterStatusCallback(const ModelDownloadInfo &info) override;
    virtual int32_t GetInstallInfo(const std::string &modelName, ModelDownloadInfo &modelInfo) override;
    virtual int32_t GetModelInfos(std::vector<ModelDownloadInfo> &modelInfos) override;
    virtual int32_t CleanModel(const ModelDownloadInfo &modelInfo) override;
    virtual int32_t Download(const ModelDownloadInfo &info) override;
    virtual int32_t DownloadByCaller(const ModelDownloadInfo &info, int32_t callerPid,
                                        uint32_t callerTokenId) override;
    virtual int32_t Cancel(const ModelDownloadInfo &info) override;
    virtual int32_t Pause(const ModelDownloadInfo &info) override;
    virtual int32_t Resume(const ModelDownloadInfo &info) override;
    virtual int32_t DownloadByAuth(const ModelDownloadInfo &info, int32_t authResult) override;
    virtual int32_t ReportModelUsage(const std::string &modelName) override;

    virtual int32_t LoadModel(const std::string& modelName, const MmsModelRuntimeConfig& config) override;
    virtual int32_t RunModel(const std::string& modelName, const std::vector<std::vector<uint8_t>>& input,
                             std::vector<std::vector<float>>& output) override;
    virtual int32_t RunModel(const std::string& modelName, int inputFd, int inputSize,
                                   int outputFd, int outputSize) override;
    virtual int32_t UnloadModel(const std::string& modelName) override;

protected:
    void OnStart() override;
    void OnStop() override;

private:
    bool VerifyDownloadPermission();
    bool VerifyRuntimePermission();
    bool VerifyAuthPermission();
    bool VerifyDeletePermission();

    virtual int32_t CallbackEnter([[maybe_unused]] uint32_t code) override;
    virtual int32_t CallbackExit([[maybe_unused]] uint32_t code, [[maybe_unused]] int32_t result) override;

    class ClientDeathRecipient : public IRemoteObject::DeathRecipient {
    public:
        ClientDeathRecipient(pid_t pid, ModelManagerService *service)
            : pid_(pid), service_(service) {}
        void OnRemoteDied(const wptr<IRemoteObject> &object) override;
    private:
        pid_t pid_;
        ModelManagerService *service_;
    };

    std::string modelName_;
    std::atomic_bool isInitialized_{false};
    std::atomic<bool> isSubscribe_{false};
    std::mutex deathMutex_;
    std::map<pid_t, sptr<ClientDeathRecipient>> deathRecipients_;
};
}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_SERVICE_INCLUDE_SERVICE_H