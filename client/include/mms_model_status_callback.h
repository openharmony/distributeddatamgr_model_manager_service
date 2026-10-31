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

#ifndef MMS_SDK_INCLUDE_MODEL_STATUS_CALLBACK_H
#define MMS_SDK_INCLUDE_MODEL_STATUS_CALLBACK_H

#include <map>

#include "model_status_callback_stub.h"
#include "model_download_info.h"

namespace OHOS {
namespace ModelManagerService {

class MmsModelStatusCallback : public ModelStatusCallbackStub {
public:
    MmsModelStatusCallback();
    ~MmsModelStatusCallback();

    int32_t OnModelStatusChanged(int32_t error, const ModelDownloadInfo& info) override;
    void RegisterCallback(const std::string &modelName, const sptr<IModelStatusCallback> &callback);
    void UnregisterCallback(const std::string &modelName);

private:

    std::mutex mutex_;
    std::map<std::string, sptr<IModelStatusCallback>> callbacks_;
    std::map<std::string, ModelStatus> status_;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_SDK_INCLUDE_MODEL_STATUS_CALLBACK_H