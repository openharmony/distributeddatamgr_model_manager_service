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

#include "model_download_manager_stub.h"

namespace OHOS {
namespace ModelManagerService {

ModelDownloadManager::ModelDownloadManager() = default;

ModelDownloadManager::~ModelDownloadManager() = default;

ModelDownloadManager &ModelDownloadManager::GetInstance()
{
    static ModelDownloadManager instance;
    return instance;
}

bool ModelDownloadManager::HasInFlightTask(const std::string &modelName) const
{
    // The UT has no real download sessions: default to "no in-flight task"
    // (a DOWNLOADING status is stale unless the test declares one) while
    // still letting a test mark a task in flight for the idempotent
    // DOWNLOADING path (e.g. DownloadModel002).
    if (auto mock = ModelDownloadManagerMock::GetMock()) {
        return mock->HasInFlightTask(modelName);
    }
    return false;
}

void ModelDownloadManager::ApplyNetworkPolicy(const std::string &modelName, NetworkType network)
{
    if (auto mock = ModelDownloadManagerMock::GetMock()) {
        mock->ApplyNetworkPolicy(modelName, network);
    }
}

int32_t ModelDownloadManager::GetUpdateInfo(
    const ModelConfig &modelConfig, ModelDownloadInfo &info)
{
    if (auto mock = ModelDownloadManagerMock::GetMock()) {
        return mock->GetUpdateInfo(modelConfig, info);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelDownloadManager::EnsureDownloadCallback(const ModelConfig &modelConfig)
{
    if (auto mock = ModelDownloadManagerMock::GetMock()) {
        return mock->EnsureDownloadCallback(modelConfig);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelDownloadManager::GetModelUpdateInfo(const ModelConfig &modelConfig, ModelDownloadInfo &info)
{
    if (auto mock = ModelDownloadManagerMock::GetMock()) {
        return mock->GetModelUpdateInfo(modelConfig, info);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelDownloadManager::Download(const ModelConfig &modelConfig)
{
    if (auto mock = ModelDownloadManagerMock::GetMock()) {
        return mock->Download(modelConfig);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelDownloadManager::Cancel(const ModelConfig &modelConfig)
{
    if (auto mock = ModelDownloadManagerMock::GetMock()) {
        return mock->Cancel(modelConfig);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelDownloadManager::Pause(const ModelConfig &modelConfig)
{
    if (auto mock = ModelDownloadManagerMock::GetMock()) {
        return mock->Pause(modelConfig);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelDownloadManager::Resume(const ModelConfig &modelConfig)
{
    if (auto mock = ModelDownloadManagerMock::GetMock()) {
        return mock->Resume(modelConfig);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelDownloadManager::RegisterModelAutoUpgrade(const ModelConfig &modelConfig)
{
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelDownloadManager::DeleteModel(const ModelConfig &modelConfig)
{
    if (auto mock = ModelDownloadManagerMock::GetMock()) {
        return mock->DeleteModel(modelConfig);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

void ModelDownloadManager::SetDownloadExtend(IModelDownloadAdapter *adapter)
{
}

void ModelDownloadManager::RegisterDownloadCallback(
    const std::function<int32_t(int32_t, ModelDownloadInfo&)> &callback)
{
    if (auto mock = ModelDownloadManagerMock::GetMock()) {
        mock->RegisterDownloadCallback(callback);
        return;
    }
}

void ModelDownloadManager::RegisterStatusRestoredCallback(
    const std::function<int32_t(int32_t, ModelDownloadInfo&)> &callback)
{
    if (auto mock = ModelDownloadManagerMock::GetMock()) {
        mock->RegisterStatusRestoredCallback(callback);
        return;
    }
}

void ModelDownloadManager::RegisterAuthCheckFunc(const AuthCheckFunc &func)
{
}

}
}
