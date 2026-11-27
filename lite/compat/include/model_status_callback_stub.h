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

// Lite shim for the IDL-generated ModelStatusCallbackStub. On lite IPC the
// client hosts a native callback object (see mms_client_lite.cpp) that is
// invoked when the server pushes MMS_IPC_STATUS_CHANGED.

#ifndef MMS_LITE_MODEL_STATUS_CALLBACK_STUB_H
#define MMS_LITE_MODEL_STATUS_CALLBACK_STUB_H

#include "imodel_status_callback.h"

namespace OHOS {
namespace ModelManagerService {

class ModelStatusCallbackStub : public IModelStatusCallback {
public:
    sptr<IRemoteObject> AsObject() override
    {
        return nullptr;
    }
};

} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_LITE_MODEL_STATUS_CALLBACK_STUB_H
