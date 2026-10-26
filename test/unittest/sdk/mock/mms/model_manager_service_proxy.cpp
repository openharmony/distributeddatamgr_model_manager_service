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

#include "model_manager_service_proxy.h"
#include "hilog/log.h"

using OHOS::HiviewDFX::HiLog;

namespace OHOS {
namespace ModelManagerService {

ErrCode ModelManagerServiceProxy::RegisterModelUpdateCallback(const ModelDownloadInfo &info,
                                                                  const sptr<IModelStatusCallback> &statusCallback)
{
    return ERR_OK;
}

ErrCode ModelManagerServiceProxy::GetInstallModelInfo(const std::string &modelName, ModelDownloadInfo &modelInfo)
{
    return ERR_OK;
}

ErrCode ModelManagerServiceProxy::DownloadModel(const ModelDownloadInfo &modelInfo)
{
    return ERR_OK;
}

ErrCode ModelManagerServiceProxy::TriggerAuthDownload(const ModelDownloadInfo &modelInfo, int32_t callerPid,
                                                          uint32_t callerTokenId)
{
    return ERR_OK;
}

ErrCode ModelManagerServiceProxy::Cancel(const ModelDownloadInfo &modelInfo)
{
    return ERR_OK;
}

ErrCode ModelManagerServiceProxy::Pause(const ModelDownloadInfo &modelInfo)
{
    return ERR_OK;
}

ErrCode ModelManagerServiceProxy::Resume(const ModelDownloadInfo &modelInfo)
{
    return ERR_OK;
}

bool ModelManagerServiceProxy::CheckModelUpdate(ModelDownloadInfo &info, bool isUpdateAvailable)
{
    return true;
}

ErrCode ModelManagerServiceProxy::LoadModel(const std::string &modelName, const MmsModelRuntimeConfig &config)
{
    return ERR_OK;
}

ErrCode ModelManagerServiceProxy::RunModel(const std::string &modelName,
                                               const std::vector<std::vector<uint8_t>> &input,
                                               std::vector<std::vector<float>> &output)
{
    return ERR_OK;
}

ErrCode ModelManagerServiceProxy::RunModel(const std::string &modelName, int inputFd, int32_t inputSize,
                                               int outputFd, int32_t outputSize)
{
    return ERR_OK;
}

ErrCode ModelManagerServiceProxy::UnloadModel(const std::string &modelName)
{
    return ERR_OK;
}

ErrCode ModelManagerServiceProxy::NotifyDownloadAuthResult(const ModelDownloadInfo &info, int32_t authResult)
{
    return ERR_OK;
}

}  // namespace ModelManagerService
}  // namespace OHOS
