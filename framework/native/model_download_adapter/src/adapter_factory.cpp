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

#include "http_download_adapter.h"

// Factory boundary consumed by the model manager service via MmsExtendLoader.
// The adapter is now built into mms_utils, but the factory symbols are still
// used directly by MmsExtendLoader. The symbol names must not change.
extern "C"
__attribute__((visibility("default"))) OHOS::ModelManagerService::IModelDownloadAdapter *CreateModelDownloadAdapter()
{
    return &OHOS::ModelManagerService::HttpDownloadAdapter::GetInstance();
}

extern "C"
__attribute__((visibility("default"))) void DestroyModelDownloadAdapter(
    OHOS::ModelManagerService::IModelDownloadAdapter *adapter)
{
    // HttpDownloadAdapter is a process-lifetime singleton owned by this SO;
    // there is nothing to delete. The pointer must not be freed by the caller.
    (void)adapter;
}
