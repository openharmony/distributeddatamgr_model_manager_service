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

#ifndef MODEL_DOWNLOAD_ADAPTER_MOCK_H
#define MODEL_DOWNLOAD_ADAPTER_MOCK_H

#include <gmock/gmock.h>
#include <string>
#include <vector>

#include "i_model_download_adapter.h"

namespace OHOS {
namespace ModelManagerService {

class ModelDownloadAdapterMock : public IModelDownloadAdapter {
public:
    // ---- Download lifecycle ----
    MOCK_METHOD(int32_t, CheckModelInfo, (ModelConfig &config, std::vector<ModelVersionInfo> &versions), (override));
    MOCK_METHOD(int32_t, Download, (const ModelConfig &config, const ModelDownloadCallback &callback), (override));
    MOCK_METHOD(int32_t, Pause, (const ModelConfig &config), (override));
    MOCK_METHOD(int32_t, Cancel, (const ModelConfig &config), (override));
    MOCK_METHOD(int32_t, Delete, (const ModelConfig &config), (override));
    MOCK_METHOD(int32_t, RegisterAutoUpgrade, (const ModelConfig &config), (override));
    MOCK_METHOD(int32_t, Install,
        (const std::vector<ModelConfig> &configs, const std::vector<int32_t> &fds), (override));
    MOCK_METHOD(int32_t, GetUpdateInfo, (const ModelConfig &config, ModelDownloadInfo &info), (override));
    MOCK_METHOD(int32_t, RegisterDownloadCallback,
        (const ModelConfig &config, const ModelDownloadCallback &callback), (override));
    MOCK_METHOD(int32_t, VerifyPluginPackage, (const std::string &packagePath), (override));
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MODEL_DOWNLOAD_ADAPTER_MOCK_H
