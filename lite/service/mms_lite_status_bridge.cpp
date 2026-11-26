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

#include <memory>
#include <mutex>

#include "iremote_broker.h"
#include "imodel_status_callback.h"
#include "model_download_info.h"

#include "mms_codec.h"
#include "mms_lite_status_callback.h"

namespace OHOS {
namespace ModelManagerService {

// IModelStatusCallback implementation for lite: forwards business status to
// the registered lite IPC clients. One shared instance is registered with
// ModelFileManager; per-client routing is done by model name in the registry.
class MmsLiteStatusCallback : public IModelStatusCallback {
public:
    static sptr<MmsLiteStatusCallback> GetInstance()
    {
        static sptr<MmsLiteStatusCallback> instance(new (std::nothrow) MmsLiteStatusCallback());
        return instance;
    }

    int32_t OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        MmsLiteCallbackRegistry::GetInstance().Notify(error, info);
        return 0;
    }
};

sptr<IModelStatusCallback> MmsLiteGetStatusCallback()
{
    return MmsLiteStatusCallback::GetInstance();
}

} // namespace ModelManagerService
} // namespace OHOS
