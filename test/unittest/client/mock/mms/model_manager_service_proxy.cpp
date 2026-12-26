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

ErrCode ModelManagerServiceProxy::RegisterStatusCallback(const ModelDownloadInfo &info,
    const sptr<IModelStatusCallback> &statusCallback)
{
    return ERR_OK;
}

ErrCode ModelManagerServiceProxy::UnregisterStatusCallback(const ModelDownloadInfo &info)
{
    return ERR_OK;
}

ErrCode ModelManagerServiceProxy::GetInstallInfo(const std::string &modelName, ModelDownloadInfo &modelInfo)
{
    return ERR_OK;
}

ErrCode ModelManagerServiceProxy::GetModelInfos(std::vector<ModelDownloadInfo> &modelInfos)
{
    (void)modelInfos;
    return ERR_OK;
}

ErrCode ModelManagerServiceProxy::CleanModel(const ModelDownloadInfo &modelInfo)
{
    (void)modelInfo;
    return ERR_OK;
}

ErrCode ModelManagerServiceProxy::Download(const ModelDownloadInfo &modelInfo)
{
    return ERR_OK;
}

ErrCode ModelManagerServiceProxy::DownloadByCaller(const ModelDownloadInfo &modelInfo, int32_t callerPid,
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

ErrCode ModelManagerServiceProxy::CheckUpdate(ModelDownloadInfo &info, bool &isUpdateAvailable)
{
    isUpdateAvailable = true;
    return ERR_OK;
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

ErrCode ModelManagerServiceProxy::DownloadByAuth(const ModelDownloadInfo &info, int32_t authResult)
{
    return ERR_OK;
}

}  // namespace ModelManagerService
}  // namespace OHOS

namespace OHOS {
namespace ModelManagerService {

ErrCode ModelManagerServiceProxy::ReportModelUsage(const std::string &modelName)
{
    (void)modelName;
    return ERR_OK;
}

}  // namespace ModelManagerService
}  // namespace OHOS
