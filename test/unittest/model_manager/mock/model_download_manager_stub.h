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

#ifndef MODEL_DOWNLOAD_MANAGER_STUB_H
#define MODEL_DOWNLOAD_MANAGER_STUB_H

#include <gmock/gmock.h>
#include <functional>

#include "mms_error_code.h"
#include "model_download_info.h"
#include "model_download_manager.h"

namespace OHOS {
namespace ModelManagerService {

class ModelDownloadManagerMock {
public:
    static ModelDownloadManagerMock *GetInstance()
    {
        static ModelDownloadManagerMock instance;
        return &instance;
    }

    MOCK_METHOD(int32_t, GetUpdateInfo,
        (const ModelConfig &modelConfig, ModelDownloadInfo &info), ());
    MOCK_METHOD(int32_t, EnsureDownloadCallback, (const ModelConfig &modelConfig), ());
    MOCK_METHOD(int32_t, GetModelUpdateInfo,
        (const ModelConfig &modelConfig, ModelDownloadInfo &info), ());
    MOCK_METHOD(int32_t, Download, (const ModelConfig &modelConfig), ());
    MOCK_METHOD(int32_t, Cancel, (const ModelConfig &modelConfig), ());
    MOCK_METHOD(int32_t, Pause, (const ModelConfig &modelConfig), ());
    MOCK_METHOD(int32_t, Resume, (const ModelConfig &modelConfig), ());
    MOCK_METHOD(int32_t, RegisterModelAutoUpgrade, (const ModelConfig &modelConfig), ());
    MOCK_METHOD(int32_t, DeleteModel, (const ModelConfig &modelConfig), ());
    // Whether a download transfer/copy/install session is in flight for the
    // model. Default false: DOWNLOADING without an in-flight task is stale.
    MOCK_METHOD(bool, HasInFlightTask, (const std::string &modelName), ());
    MOCK_METHOD(void, ApplyNetworkPolicy, (const std::string &modelName, NetworkType network), ());
    MOCK_METHOD(void, RegisterDownloadCallback,
        (const std::function<int32_t(int32_t, ModelDownloadInfo&)> &callback), ());
    // Receiver of a status the service restored after a cancel; see
    // ModelDownloadManager::RegisterStatusRestoredCallback.
    MOCK_METHOD(void, RegisterStatusRestoredCallback,
        (const std::function<int32_t(int32_t, ModelDownloadInfo&)> &callback), ());

    static ModelDownloadManagerMock *GetMock() { return GetInstance(); }

private:
    ModelDownloadManagerMock() = default;
    ~ModelDownloadManagerMock() = default;
    ModelDownloadManagerMock(const ModelDownloadManagerMock &) = delete;
    ModelDownloadManagerMock &operator=(const ModelDownloadManagerMock &) = delete;
};

}
}

#endif
