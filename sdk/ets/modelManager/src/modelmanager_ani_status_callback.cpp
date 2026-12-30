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

#include "modelmanager_ani_status_callback.h"

#include <string>

#include "mms_error_code.h"
#include "mms_logger.h"
#include "modelmanager_public_error.h"

namespace OHOS {
namespace ModelManagerService {
namespace ModelManagerAni {
namespace {
using THModelStatus = ohos::data::modelManager::ModelStatus;

THModelStatus ConvertModelStatus(ModelStatus status)
{
    return THModelStatus(static_cast<THModelStatus::key_t>(static_cast<int32_t>(status)));
}
} // namespace

AniModelStatusCallback::AniModelStatusCallback(std::shared_ptr<StatusCallback> callback)
    : callback_(callback) {}

int32_t AniModelStatusCallback::OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info)
{
    MMS_LOGI("OnModelStatusChanged: error=%{public}d, modelName=%{public}s, status=%{public}d",
        error, info.GetName().c_str(), static_cast<int32_t>(info.GetStatus()));
    std::lock_guard<std::mutex> lock(mutex_);
    if (callback_ == nullptr) {
        MMS_LOGE("OnModelStatusChanged: callback is null");
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    // Keep the field mapping aligned with ConvertModelStatusInfo2Js of the dynamic (NAPI) side.
    ohos::data::modelManager::ModelInfo baseInfo{
        taihe::string(info.GetName().c_str()),
        taihe::optional<taihe::string>(std::in_place, info.GetVersion().c_str()),
        taihe::optional<taihe::string>(std::in_place, info.GetPath().c_str()),
        taihe::optional<int64_t>(std::in_place, static_cast<int64_t>(info.GetModelSize())),
        taihe::optional<taihe::string>(std::in_place, info.GetModelId().c_str()),
        taihe::optional<taihe::string>(std::in_place, info.GetExtParam().c_str()),
    };
    ohos::data::modelManager::ModelStatusInfo statusInfo{std::move(baseInfo), ConvertModelStatus(info.GetStatus()),
        static_cast<int32_t>(info.GetProgress()), info.IsEnable(),
        (error > static_cast<int32_t>(MMSError::E_OK)
            ? taihe::optional<int32_t>(std::in_place, OHOS::ModelManagerService::ModelManagerNapi::
                MapMmsErrorToPublic(error))
            : taihe::optional<int32_t>())};
    (*callback_)(statusInfo);
    return static_cast<int32_t>(MMSError::E_OK);
}

bool AniModelStatusCallback::Matches(
    const taihe::callback_view<void(ohos::data::modelManager::ModelStatusInfo const &)> &other) const
{
    if (callback_ == nullptr) {
        return false;
    }
    return *callback_ == other;
}
} // namespace ModelManagerAni
} // namespace ModelManagerService
} // namespace OHOS
