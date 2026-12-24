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

#ifndef MMS_ETS_MODEL_MANAGER_STATUS_CALLBACK_H
#define MMS_ETS_MODEL_MANAGER_STATUS_CALLBACK_H

#include <memory>
#include <mutex>

#include "model_download_info.h"
#include "model_status_callback_stub.h"
#include "ohos.data.modelManager.impl.hpp"
#include "ohos.data.modelManager.proj.hpp"
#include "taihe/runtime.hpp"

namespace OHOS {
namespace ModelManagerService {
namespace ModelManagerAni {
// Bridge class: implements the C++ status callback stub and forwards the service callback to
// the ANI callback object of the corresponding JS subscription.
class AniModelStatusCallback : public ModelStatusCallbackStub {
public:
    using StatusCallback = taihe::callback<void(ohos::data::modelManager::ModelStatusInfo const &)>;

    explicit AniModelStatusCallback(std::shared_ptr<StatusCallback> callback);
    ~AniModelStatusCallback() override = default;

    int32_t OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override;

    bool Matches(const taihe::callback_view<void(ohos::data::modelManager::ModelStatusInfo const &)>
        &other) const;

private:
    std::mutex mutex_;
    std::shared_ptr<StatusCallback> callback_;
};
} // namespace ModelManagerAni
} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_ETS_MODEL_MANAGER_STATUS_CALLBACK_H
