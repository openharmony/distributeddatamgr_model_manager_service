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

#ifndef OHOS_MODELMANAGERSERVICE_IMODELMANAGERSERVICE_H
#define OHOS_MODELMANAGERSERVICE_IMODELMANAGERSERVICE_H

#include <cstdint>
#include <vector>
#include <iremote_broker.h>
#include <string_ex.h>
#include "hilog/log.h"
#include "imodel_status_callback.h"
#include "model_download_info.h"
#include "model_runtime_types.h"

using OHOS::ModelManagerService::ModelDownloadInfo;

namespace OHOS {
namespace ModelManagerService {

enum class IModelManagerServiceIpcCode {
    COMMAND_GET_MODEL_LIST = MIN_TRANSACTION_ID,
    COMMAND_LOAD_MODEL,
    COMMAND_UNLOAD_MODEL,
    COMMAND_RUN,
};

class IModelManagerService : public IRemoteBroker {
public:
    DECLARE_INTERFACE_DESCRIPTOR(u"OHOS.ModelManagerService.IModelManagerService");

    virtual ErrCode RegisterStatusCallback(const ModelDownloadInfo &info,
                                                const sptr<IModelStatusCallback> &statusCallback) = 0;
    virtual ErrCode UnregisterStatusCallback(const ModelDownloadInfo &info) = 0;
    virtual ErrCode GetInstallInfo(const std::string &modelName, ModelDownloadInfo &modelInfo) = 0;
    virtual ErrCode GetModelInfos(std::vector<ModelDownloadInfo> &modelInfos)
    {
        (void)modelInfos;
        return ERR_OK;
    }
    virtual ErrCode CleanModel(const ModelDownloadInfo &modelInfo)
    {
        (void)modelInfo;
        return ERR_OK;
    }
    virtual ErrCode Download(const ModelDownloadInfo &modelInfo) = 0;
    virtual ErrCode DownloadByCaller(const ModelDownloadInfo &modelInfo, int32_t callerPid,
                                    uint32_t callerTokenId) = 0;
    virtual ErrCode Cancel(const ModelDownloadInfo &modelInfo) = 0;
    virtual ErrCode Pause(const ModelDownloadInfo &modelInfo) = 0;
    virtual ErrCode Resume(const ModelDownloadInfo &modelInfo) = 0;
    virtual ErrCode CheckUpdate(ModelDownloadInfo &info, bool &isUpdateAvailable) = 0;
    virtual ErrCode LoadModel(const std::string &modelName, const MmsModelRuntimeConfig &config) = 0;
    virtual ErrCode RunModel(const std::string &modelName, const std::vector<std::vector<uint8_t>> &input,
                             std::vector<std::vector<float>> &output) = 0;
    virtual ErrCode RunModel(const std::string &modelName, int inputFd, int32_t inputSize, int outputFd,
                             int32_t outputSize) = 0;
    virtual ErrCode UnloadModel(const std::string &modelName) = 0;
    virtual ErrCode DownloadByAuth(const ModelDownloadInfo &info, int32_t authResult) = 0;
    virtual ErrCode ReportModelUsage(const std::string &modelName) = 0;
    static constexpr int vectorMaxSize = 102400;
    static constexpr int setMaxSize = 102400;
    static constexpr int mapMaxSize = 102400;
};
}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // OHOS_MODELMANAGERSERVICE_IMODELMANAGERSERVICE_H
