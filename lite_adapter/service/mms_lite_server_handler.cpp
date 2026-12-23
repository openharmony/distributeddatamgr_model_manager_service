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

#include "mms_lite_server_handler.h"

#include <string>

#include "ipc_skeleton.h"

#include "cloud_config_manager.h"
#include "imodel_status_callback.h"
#include "mms_codec.h"
#include "mms_error_code.h"
#include "mms_event_subscriber.h"
#include "mms_extend_loader.h"
#include "mms_ffrt.h"
#include "mms_ipc_code.h"
#include "mms_logger.h"
#include "model_download_manager.h"
#include "model_file_manager.h"
#include "mms_lite_status_callback.h"

namespace OHOS {
namespace ModelManagerService {

static bool g_coreInited = false;

// Forward declaration of the bridge accessor (defined in status bridge .cpp).
sptr<IModelStatusCallback> MmsLiteGetStatusCallback();

// Defined in lite_adapter/port/mms_wifi_event_lite.cpp; registers the Wi-Fi SDK
// connection-state callback that feeds MmsCommonEventManager.
void MmsRegisterWifiEventListener();

static int32_t HandleCheckUpdate(IpcIo *req, IpcIo *reply)
{
    ModelDownloadInfo info;
    if (!MmsReadInfo(req, info)) {
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    CloudConfigManager::GetInstance().RefreshForCheckUpdate();
    bool isUpdateAvailable = ModelFileManager::GetInstance().CheckModelNeedUpdate(info);
    WriteInt32(reply, static_cast<int32_t>(MMSError::E_OK));
    WriteBool(reply, isUpdateAvailable);
    WriteInt32(reply, static_cast<int32_t>(MMSError::E_OK));
    MmsWriteInfo(reply, info);
    return 0;
}

static int32_t HandleRegisterCallback(IpcIo *req, IpcIo *reply)
{
    ModelDownloadInfo info;
    if (!MmsReadInfo(req, info)) {
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    SvcIdentity client {};
    ReadRemoteObject(req, &client);
    MmsLiteCallbackRegistry::GetInstance().Add(info.GetName(), client);
    ModelFileManager::GetInstance().RegisterStatusCallback(info, MmsLiteGetStatusCallback());
    WriteInt32(reply, static_cast<int32_t>(MMSError::E_OK));
    return 0;
}

static int32_t HandleUnregisterCallback(IpcIo *req, IpcIo *reply)
{
    ModelDownloadInfo info;
    if (!MmsReadInfo(req, info)) {
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    MmsLiteCallbackRegistry::GetInstance().Remove(info.GetName());
    ModelFileManager::GetInstance().UnregisterStatusCallback(info);
    WriteInt32(reply, static_cast<int32_t>(MMSError::E_OK));
    return 0;
}

static int32_t HandleGetInstallInfo(IpcIo *req, IpcIo *reply)
{
    size_t nameLen = 0;
    const char *name = reinterpret_cast<const char *>(ReadString(req, &nameLen));
    if (name == nullptr || nameLen == 0) {
        WriteInt32(reply, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
        return 0;
    }
    ModelDownloadInfo info;
    int32_t ret = ModelFileManager::GetInstance().GetInstallModelInfo(std::string(name, nameLen), info);
    WriteInt32(reply, ret);
    MmsWriteInfo(reply, info);
    return 0;
}

static int32_t HandleDownload(IpcIo *req, IpcIo *reply)
{
    ModelDownloadInfo info;
    if (!MmsReadInfo(req, info)) {
        WriteInt32(reply, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
        return 0;
    }
    int32_t ret = ModelFileManager::GetInstance().DownloadModel(info);
    WriteInt32(reply, ret);
    return 0;
}

static int32_t HandleLifecycle(uint32_t code, IpcIo *req, IpcIo *reply)
{
    ModelDownloadInfo info;
    if (!MmsReadInfo(req, info)) {
        WriteInt32(reply, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
        return 0;
    }
    int32_t ret = static_cast<int32_t>(MMSError::E_FAULT);
    switch (code) {
        case MMS_IPC_PAUSE:
            ret = ModelFileManager::GetInstance().Pause(info);
            break;
        case MMS_IPC_RESUME:
            ret = ModelFileManager::GetInstance().Resume(info);
            break;
        case MMS_IPC_CANCEL:
            ret = ModelFileManager::GetInstance().Cancel(info);
            break;
        default:
            break;
    }
    WriteInt32(reply, ret);
    return 0;
}

int32_t MmsLiteDispatch(void *origin, int32_t code, IpcIo *req, IpcIo *reply)
{
    (void)origin;
    switch (static_cast<uint32_t>(code)) {
        case MMS_IPC_CHECK_UPDATE:
            return HandleCheckUpdate(req, reply);
        case MMS_IPC_REGISTER_STATUS_CALLBACK:
            return HandleRegisterCallback(req, reply);
        case MMS_IPC_UNREGISTER_STATUS_CALLBACK:
            return HandleUnregisterCallback(req, reply);
        case MMS_IPC_GET_INSTALL_INFO:
            return HandleGetInstallInfo(req, reply);
        case MMS_IPC_DOWNLOAD:
            return HandleDownload(req, reply);
        case MMS_IPC_PAUSE:
        case MMS_IPC_RESUME:
        case MMS_IPC_CANCEL:
            return HandleLifecycle(static_cast<uint32_t>(code), req, reply);
        default:
            MMS_LOGW("Unknown lite IPC code=%{public}d", code);
            WriteInt32(reply, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
            return 0;
    }
}

void MmsLiteInitCore()
{
    if (g_coreInited) {
        return;
    }
    g_coreInited = true;

    // Load the built-in HTTPS download adapter (linked into the lite core) and
    // inject it into the download manager, as the standard-system service does.
    // Without the injection every download fails with "downloadAdapter_ is null".
    int32_t extendRet = MmsExtendLoader::GetInstance().LoadExtends();
    if (extendRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Load extends failed ret=%{public}d", extendRet);
    }
    auto *downloadExtend = MmsExtendLoader::GetInstance().GetDownloadExtend();
    if (downloadExtend != nullptr) {
        ModelDownloadManager::GetInstance().SetDownloadExtend(downloadExtend);
    } else {
        MMS_LOGW("downloadExtend is null, download features unavailable");
    }

    // Register the real Wi-Fi SDK connection-state callback; it forwards
    // OnWifiConnectionChanged into MmsCommonEventManager (WIFI events).
    MmsRegisterWifiEventListener();

    // Initialize local event callback table.
    MmsCommonEventManager::GetInstance().Subscribe();

    int32_t ret = ModelFileManager::GetInstance().Init();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("ModelFileManager Init failed ret=%{public}d", ret);
    } else {
        MMS_LOGI("Lite model manager core initialized");
    }
}

} // namespace ModelManagerService
} // namespace OHOS
