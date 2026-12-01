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

// Lite shim for the IDL-generated IModelStatusCallback interface. It keeps
// the same OnModelStatusChanged signature used by the business core; the
// concrete lite IPC proxy/stub is implemented in lite_adapter/ipc.

#ifndef OHOS_MODELMANAGERSERVICE_IMODELSTATUSCALLBACK_H
#define OHOS_MODELMANAGERSERVICE_IMODELSTATUSCALLBACK_H

#include <cstdint>

#include "iremote_broker.h"
#include "model_download_info.h"

using OHOS::ModelManagerService::ModelDownloadInfo;

namespace OHOS {
namespace ModelManagerService {

enum class IModelStatusCallbackIpcCode {
    COMMAND_ON_MODEL_STATUS_CHANGED = 0x1,
};

class IModelStatusCallback : public IRemoteBroker {
public:
    virtual int32_t OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) = 0;

    sptr<IRemoteObject> AsObject() override
    {
        return nullptr;
    }

protected:
    const int VECTOR_MAX_SIZE = 102400;
    const int LIST_MAX_SIZE = 102400;
    const int SET_MAX_SIZE = 102400;
    const int MAP_MAX_SIZE = 102400;
};

} // namespace ModelManagerService
} // namespace OHOS

#endif // OHOS_MODELMANAGERSERVICE_IMODELSTATUSCALLBACK_H
