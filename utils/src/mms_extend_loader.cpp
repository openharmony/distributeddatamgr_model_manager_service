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

#include "mms_extend_loader.h"
#include "mms_logger.h"
#include "mms_error_code.h"
#include "common.h"

namespace OHOS {
namespace ModelManagerService {

// Factory symbols provided by the built-in HTTP download adapter.
extern "C" IModelDownloadAdapter* CreateModelDownloadAdapter();
extern "C" void DestroyModelDownloadAdapter(IModelDownloadAdapter* adapter);

MmsExtendLoader& MmsExtendLoader::GetInstance()
{
    static MmsExtendLoader instance;
    return instance;
}

MmsExtendLoader::~MmsExtendLoader()
{
    UnloadExtends();
}

int32_t MmsExtendLoader::LoadExtends()
{
    if (extendsLoaded_) {
        MMS_LOGI("Extends already loaded");
        return static_cast<int32_t>(MMSError::E_OK);
    }

    // Create the built-in download adapter directly. It is optional: failure
    // only warns and the service still starts without a concrete backend.
    downloadAdapter_ = CreateModelDownloadAdapter();
    if (downloadAdapter_ == nullptr) {
        MMS_LOGW("Download adapter unavailable, no download backend available");
    }

    // Runtime extend is not provided by the built-in adapter.
    runtimeExtend_ = nullptr;

    extendsLoaded_ = true;
    MMS_LOGI("All extends loaded successfully");
    return static_cast<int32_t>(MMSError::E_OK);
}

void MmsExtendLoader::UnloadExtends()
{
    if (!extendsLoaded_) {
        return;
    }

    if (downloadAdapter_ != nullptr) {
        DestroyModelDownloadAdapter(downloadAdapter_);
        downloadAdapter_ = nullptr;
    }
    runtimeExtend_ = nullptr;

    extendsLoaded_ = false;
    MMS_LOGI("All extends unloaded");
}

IModelDownloadAdapter* MmsExtendLoader::GetDownloadExtend() const
{
    return downloadAdapter_;
}

IModelRuntimeExtend* MmsExtendLoader::GetRuntimeExtend() const
{
    return runtimeExtend_;
}

} // namespace ModelManagerService
} // namespace OHOS
