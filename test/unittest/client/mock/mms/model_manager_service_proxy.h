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

#ifndef OHOS_MODELMANAGERSERVICE_MODELMANAGERSERVICEPROXY_H
#define OHOS_MODELMANAGERSERVICE_MODELMANAGERSERVICEPROXY_H

#include <iremote_proxy.h>
#include "imodel_manager_service.h"
#include "imodel_status_callback.h"

namespace OHOS {
namespace ModelManagerService {

class ModelManagerServiceProxy : public IRemoteProxy<IModelManagerService> {
public:
    explicit ModelManagerServiceProxy(const sptr<IRemoteObject> &remote)
        : IRemoteProxy<IModelManagerService>(remote)
    {
    }

    virtual ~ModelManagerServiceProxy() {}

    ErrCode RegisterStatusCallback(const ModelDownloadInfo &info,
                                        const sptr<IModelStatusCallback> &statusCallback) override;
    ErrCode UnregisterStatusCallback(const ModelDownloadInfo &info) override;
    ErrCode GetInstallInfo(const std::string &modelName, ModelDownloadInfo &modelInfo) override;
    ErrCode GetModelInfos(std::vector<ModelDownloadInfo> &modelInfos) override;
    ErrCode CleanModel(const ModelDownloadInfo &modelInfo) override;
    ErrCode Download(const ModelDownloadInfo &modelInfo) override;
    ErrCode DownloadByCaller(const ModelDownloadInfo &modelInfo, int32_t callerPid,
                                uint32_t callerTokenId) override;
    ErrCode Cancel(const ModelDownloadInfo &modelInfo) override;
    ErrCode Pause(const ModelDownloadInfo &modelInfo) override;
    ErrCode Resume(const ModelDownloadInfo &modelInfo) override;

    ErrCode CheckUpdate(ModelDownloadInfo &info, bool &isUpdateAvailable) override;

    ErrCode LoadModel(const std::string &modelName, const MmsModelRuntimeConfig &config) override;

    ErrCode RunModel(const std::string &modelName, const std::vector<std::vector<uint8_t>> &input,
                     std::vector<std::vector<float>> &output) override;

    ErrCode RunModel(const std::string &modelName, int inputFd, int32_t inputSize, int outputFd,
                     int32_t outputSize) override;

    ErrCode UnloadModel(const std::string &modelName) override;

    ErrCode DownloadByAuth(const ModelDownloadInfo &info, int32_t authResult) override;
    ErrCode ReportModelUsage(const std::string &modelName) override;

private:
    static inline BrokerDelegator<ModelManagerServiceProxy> delegator_;
};
}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // OHOS_MODELMANAGERSERVICE_MODELMANAGERSERVICEPROXY_H
