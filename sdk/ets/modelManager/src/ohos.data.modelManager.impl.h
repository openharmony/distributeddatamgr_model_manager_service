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

#ifndef MMS_ETS_MODEL_MANAGER_IMPL_H
#define MMS_ETS_MODEL_MANAGER_IMPL_H

#include "ohos.data.modelManager.impl.hpp"
#include "ohos.data.modelManager.proj.hpp"
#include "taihe/runtime.hpp"

namespace OHOS {
namespace ModelManagerService {
namespace ModelManagerAni {
namespace mm = ohos::data::modelManager;

// The entry checks and the client dispatch mirror the dynamic (NAPI) side entry by entry.
bool CheckModelUpdateSync(mm::ModelInfo const &modelInfo);
mm::ModelStatusInfo GetInstallModelInfoSync(taihe::string_view modelName);
taihe::array<mm::ModelStatusInfo> GetModelInfosSync();
void CleanModelSync(mm::ModelInfo const &modelInfo);
void DownloadModelSync(mm::ModelInfo const &modelInfo);
void DownloadWithAuthorizationSync(mm::ModelInfo const &modelInfo,
    mm::DownloadAuthResult authResult);
void PauseDownloadSync(mm::ModelInfo const &modelInfo);
void ResumeDownloadSync(mm::ModelInfo const &modelInfo);
void CancelDownloadSync(mm::ModelInfo const &modelInfo);
void ReportModelUsageSync(taihe::string_view modelName);
void OnModelStatusChange(taihe::string_view modelName,
    taihe::callback_view<void(mm::ModelStatusInfo const &)> callback);
void OffModelStatusChange(taihe::optional_view<taihe::string> modelName,
    taihe::optional_view<taihe::callback<void(mm::ModelStatusInfo const &)>> callback);
} // namespace ModelManagerAni
} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_ETS_MODEL_MANAGER_IMPL_H
