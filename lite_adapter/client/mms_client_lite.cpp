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

#include <cstring>
#include <condition_variable>
#include <chrono>
#include <functional>
#include <unistd.h>

#include <iunknown.h>
#include <iproxy_client.h>
#include <samgr_lite.h>
#include <ipc_skeleton.h>
#include <securec.h>
#include <serializer.h>

#include "mms_client.h"
#include "mms_codec.h"
#include "mms_error_code.h"
#include "mms_ipc_code.h"
#include "mms_logger.h"
#include "mms_lite_client_dispatcher.h"

namespace OHOS {
namespace ModelManagerService {

namespace {
// liteipc (serializer.h) accepts buffers of at most MAX_IO_SIZE bytes: IpcIoInit() leaves a
// larger buffer uninitialized and every following write fails.
constexpr size_t MMS_CLIENT_BUF_SIZE = MAX_IO_SIZE;
constexpr size_t MMS_CLIENT_OBJ_NUM = 8;
constexpr int32_t WAIT_SERVER_RETRY = 50;
constexpr int32_t WAIT_SERVER_INTERVAL_SEC = 1;
constexpr int32_t SYNC_REPLY_WAIT_SEC = 30;

// Local callback stub populated by the status push OnRemoteRequest below.
struct LiteClientCallback {
    IpcObjectStub stub;
};
LiteClientCallback g_callback;
SvcIdentity g_callbackSvc {};
bool g_callbackInited = false;
std::mutex g_callbackMutex;

int32_t OnStatusPushed(uint32_t code, IpcIo *data, IpcIo *reply, MessageOption option)
{
    (void)code;
    (void)reply;
    (void)option;
    int32_t error = 0;
    ReadInt32(data, &error);
    ModelDownloadInfo info;
    if (!MmsReadInfo(data, info)) {
        MMS_LOGE("Lite client failed to decode status push");
        return -1;
    }
    MmsLiteClientCallbackDispatcher(error, info);
    return 0;
}

void EnsureLocalCallback()
{
    std::lock_guard<std::mutex> lock(g_callbackMutex);
    if (g_callbackInited) {
        return;
    }
    g_callback.stub.func = OnStatusPushed;
    g_callback.stub.args = nullptr;
    g_callback.stub.isRemote = false;
    g_callbackSvc.handle = IPC_INVALID_HANDLE;
    g_callbackSvc.token = SERVICE_TYPE_ANONYMOUS;
    g_callbackSvc.cookie = reinterpret_cast<uintptr_t>(&g_callback.stub);
    g_callbackInited = true;
}

IClientProxy *GetServerProxy()
{
    for (int32_t i = 0; i < WAIT_SERVER_RETRY; ++i) {
        IUnknown *iUnknown = SAMGR_GetInstance()->GetDefaultFeatureApi(MMS_LITE_SERVICE_NAME);
        if (iUnknown != nullptr) {
            IClientProxy *proxy = nullptr;
            int32_t rc = iUnknown->QueryInterface(iUnknown, CLIENT_PROXY_VER, reinterpret_cast<void **>(&proxy));
            if (rc == EC_SUCCESS && proxy != nullptr) {
                return proxy;
            }
        }
        sleep(WAIT_SERVER_INTERVAL_SEC);
    }
    return nullptr;
}

// Synchronous Invoke context: the notify callback copies the reply into the
// caller-owned buffer and signals completion. The framework releases its reply
// buffer as soon as the callback returns, so the reply must be captured inside
// the callback.
struct SyncContext {
    std::mutex mutex;
    std::condition_variable cond;
    bool done = false;
    bool replyCopied = false;
    int32_t result = 0;
    IpcIo *reply = nullptr;      // caller-owned IpcIo, rebuilt over replyBuf
    uint8_t *replyBuf = nullptr; // caller-owned storage for the reply data
    size_t replyBufSize = 0;
};

int32_t OnSyncReply(void *owner, int32_t code, IpcIo *reply)
{
    auto *ctx = static_cast<SyncContext *>(owner);
    std::lock_guard<std::mutex> lock(ctx->mutex);
    ctx->result = code;
    // A received reply is a read-only view of framework memory: the data starts
    // at bufferCur and bufferLeft is its length. Replies of this service carry
    // plain values and length-prefixed strings only (no object handles).
    if (code == EC_SUCCESS && reply != nullptr && reply->bufferLeft > 0 &&
        reply->bufferLeft <= ctx->replyBufSize) {
        if (memcpy_s(ctx->replyBuf, ctx->replyBufSize, reply->bufferCur, reply->bufferLeft) != EOK) {
            MMS_LOGE("Lite client failed to copy the service reply");
        } else {
            IpcIoInit(ctx->reply, ctx->replyBuf, reply->bufferLeft, 0);
            ctx->replyCopied = true;
        }
    }
    ctx->done = true;
    ctx->cond.notify_all();
    return EC_SUCCESS;
}

// Performs a synchronous Invoke and returns the reply IpcIo (a private copy of
// the service reply, valid until the next call on this thread). buildReq fills
// the request buffer.
IpcIo *SyncInvoke(uint32_t code, const std::function<void(IpcIo *)> &buildReq, int32_t &retOut)
{
    retOut = static_cast<int32_t>(MMSError::E_OK);
    IClientProxy *proxy = GetServerProxy();
    if (proxy == nullptr) {
        MMS_LOGE("Lite client cannot reach model manager service");
        retOut = static_cast<int32_t>(MMSError::E_SERVICE_DIE);
        return nullptr;
    }

    static uint8_t reqBuf[MMS_CLIENT_BUF_SIZE];
    IpcIo req;
    IpcIoInit(&req, reqBuf, sizeof(reqBuf), MMS_CLIENT_OBJ_NUM);
    if (buildReq) {
        buildReq(&req);
    }

    static thread_local uint8_t replyBuf[MMS_CLIENT_BUF_SIZE];
    static thread_local IpcIo reply;

    SyncContext ctx;
    ctx.reply = &reply;
    ctx.replyBuf = replyBuf;
    ctx.replyBufSize = sizeof(replyBuf);
    int32_t rc = proxy->Invoke(proxy, code, &req, &ctx, OnSyncReply);
    if (rc != EC_SUCCESS) {
        retOut = static_cast<int32_t>(MMSError::SERVICE_E_IPC_WRITE_FAILED);
        return nullptr;
    }
    std::unique_lock<std::mutex> lock(ctx.mutex);
    ctx.cond.wait_for(lock, std::chrono::seconds(SYNC_REPLY_WAIT_SEC), [&ctx]() { return ctx.done; });
    if (!ctx.done) {
        retOut = static_cast<int32_t>(MMSError::E_TIMEOUT_OVERFLOW);
        return nullptr;
    }
    if (!ctx.replyCopied) {
        MMS_LOGE("Lite client failed to capture the service reply");
        retOut = static_cast<int32_t>(MMSError::SERVICE_E_IPC_READ_FAILED);
        return nullptr;
    }
    return &reply;
}

// Invokes a request whose reply carries only the service result (download /
// pause / resume / cancel) and returns that result. The IPC status is kept
// when the request fails or the reply cannot be decoded.
int32_t SyncInvokeForResult(uint32_t code, const ModelDownloadInfo &info)
{
    int32_t rc = 0;
    IpcIo *reply = SyncInvoke(code, [&info](IpcIo *io) { MmsWriteInfo(io, info); }, rc);
    if (reply == nullptr) {
        return rc;
    }
    int32_t ret = 0;
    if (!ReadInt32(reply, &ret)) {
        MMS_LOGE("Lite client failed to decode the service result");
        return static_cast<int32_t>(MMSError::SERVICE_E_IPC_READ_FAILED);
    }
    return ret;
}
} // namespace

MMSClient &MMSClient::GetInstance()
{
    static MMSClient instance;
    return instance;
}

MMSClient::MMSClient()
{
    EnsureLocalCallback();
}

MMSClient::~MMSClient() = default;

int32_t MMSClient::CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable)
{
    int32_t rc = 0;
    IpcIo *reply = SyncInvoke(MMS_IPC_CHECK_UPDATE,
        [&modelInfo](IpcIo *io) { MmsWriteInfo(io, modelInfo); }, rc);
    if (reply == nullptr) {
        return rc;
    }
    int32_t ret = 0;
    ReadInt32(reply, &ret);
    ReadBool(reply, &isUpdateAvailable);
    MmsReadInfo(reply, modelInfo);
    return ret;
}

int32_t MMSClient::RegisterStatusCallback(const ModelDownloadInfo &info,
                                          const sptr<IModelStatusCallback> &statusCallback)
{
    MmsLiteClientCallbackCenter::GetInstance().Register(info.GetName(), statusCallback);

    int32_t rc = 0;
    (void)SyncInvoke(MMS_IPC_REGISTER_STATUS_CALLBACK, [&info](IpcIo *io) {
        MmsWriteInfo(io, info);
        WriteRemoteObject(io, &g_callbackSvc);
    }, rc);
    if (rc == static_cast<int32_t>(MMSError::E_OK)) {
        registeredModels_.insert(info.GetName());
    }
    return rc;
}

int32_t MMSClient::UnregisterStatusCallback(const ModelDownloadInfo &info)
{
    int32_t rc = 0;
    (void)SyncInvoke(MMS_IPC_UNREGISTER_STATUS_CALLBACK,
        [&info](IpcIo *io) { MmsWriteInfo(io, info); }, rc);
    MmsLiteClientCallbackCenter::GetInstance().Unregister(info.GetName());
    registeredModels_.erase(info.GetName());
    return rc;
}

int32_t MMSClient::GetInstallInfo(const std::string &modelName, ModelDownloadInfo &info)
{
    int32_t rc = 0;
    IpcIo *reply = SyncInvoke(MMS_IPC_GET_INSTALL_INFO,
        [&modelName](IpcIo *io) { WriteString(io, modelName.c_str()); }, rc);
    if (reply == nullptr) {
        return rc;
    }
    int32_t ret = 0;
    ReadInt32(reply, &ret);
    MmsReadInfo(reply, info);
    return ret;
}

int32_t MMSClient::Download(const ModelDownloadInfo &info)
{
    return SyncInvokeForResult(MMS_IPC_DOWNLOAD, info);
}

int32_t MMSClient::Cancel(const ModelDownloadInfo &info)
{
    return SyncInvokeForResult(MMS_IPC_CANCEL, info);
}

int32_t MMSClient::Pause(const ModelDownloadInfo &info)
{
    return SyncInvokeForResult(MMS_IPC_PAUSE, info);
}

int32_t MMSClient::Resume(const ModelDownloadInfo &info)
{
    return SyncInvokeForResult(MMS_IPC_RESUME, info);
}

// Caller-token based download is an L2 standard-system feature (it relies on
// the ability dialog and AccessToken). On L1 only HTTPS download is
// supported; the SDK signature is kept for source compatibility.
int32_t MMSClient::DownloadByCaller(const ModelDownloadInfo &info, int32_t callerPid, uint32_t callerTokenId)
{
    (void)info;
    (void)callerPid;
    (void)callerTokenId;
    MMS_LOGW("DownloadByCaller is not supported on lite system");
    return static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT);
}

int32_t MMSClient::DownloadByAuth(const ModelDownloadInfo &info, DownloadAuthResult authResult)
{
    (void)info;
    (void)authResult;
    MMS_LOGW("DownloadByAuth is not supported on lite system");
    return static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT);
}

void MMSClient::RunUpdateChecker()
{
}

int32_t MMSClient::RegisterSdkCallback(const ModelDownloadInfo &info, sptr<IModelManagerService> proxy)
{
    (void)info;
    (void)proxy;
    return static_cast<int32_t>(MMSError::E_OK);
}

void MMSClient::StartAutoCheckUpdate(const std::string &modelName)
{
    (void)modelName;
}

} // namespace ModelManagerService
} // namespace OHOS
