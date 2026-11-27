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

// Lite shim for the IDL-generated IModelManagerService. The lite client does
// not use a C++ binder proxy; it talks to the samgr_lite service through the
// ipc_single C API. This type exists only to keep the public mms_client.h
// surface compiling.

#ifndef OHOS_MODELMANAGERSERVICE_IMODELMANAGERSERVICE_H
#define OHOS_MODELMANAGERSERVICE_IMODELMANAGERSERVICE_H

#include <cstdint>

#include "iremote_broker.h"
#include "model_download_info.h"
#include "imodel_status_callback.h"

using OHOS::ModelManagerService::ModelDownloadInfo;

namespace OHOS {
namespace ModelManagerService {

class IModelManagerService : public IRemoteBroker {
public:
    virtual int32_t CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable) = 0;
    virtual int32_t RegisterStatusCallback(const ModelDownloadInfo &info,
                                            const sptr<IModelStatusCallback> &callback) = 0;
    virtual int32_t UnregisterStatusCallback(const ModelDownloadInfo &info) = 0;
    virtual int32_t GetInstallInfo(const std::string &modelName, ModelDownloadInfo &modelInfo) = 0;
    virtual int32_t Download(const ModelDownloadInfo &modelInfo) = 0;
    virtual int32_t Cancel(const ModelDownloadInfo &modelInfo) = 0;
    virtual int32_t Pause(const ModelDownloadInfo &modelInfo) = 0;
    virtual int32_t Resume(const ModelDownloadInfo &modelInfo) = 0;
};

} // namespace ModelManagerService
} // namespace OHOS

#endif // OHOS_MODELMANAGERSERVICE_IMODELMANAGERSERVICE_H
