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

#include <string>

#include "accesstoken_kit.h"
#include "common.h"
#include "mms_client.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "ipc_skeleton.h"
#include "modelmanager_napi_error.h"
#include "modelmanager_napi_js_utils.h"
#include "modelmanager_napi_status.h"
#include "napi/native_api.h"
#include "napi/native_common.h"
#include "tokenid_kit.h"

namespace OHOS {
namespace ModelManagerService {
namespace ModelManagerNapi {
using OHOS::Security::AccessToken::AccessTokenKit;
using OHOS::Security::AccessToken::TokenIdKit;

namespace {
enum class AsyncOp {
    CHECK_UPDATE,
    GET_INSTALL_INFO,
    GET_MODEL_LIST,
    CLEAN_MODEL,
    DOWNLOAD,
    DOWNLOAD_BY_AUTH,
    PAUSE,
    RESUME,
    CANCEL,
    REPORT_USAGE,
};

struct AsyncContext {
    napi_env env = nullptr;
    napi_async_work work = nullptr;
    napi_deferred deferred = nullptr;
    AsyncOp op = AsyncOp::DOWNLOAD;
    ModelDownloadInfo info;
    std::vector<ModelDownloadInfo> infos;
    DownloadAuthResult authResult = DownloadAuthResult::DENIED;
    bool isUpdateAvailable = false;
    int32_t err = static_cast<int32_t>(MMSError::E_OK);
};

bool IsSystemApp()
{
    uint64_t tokenId = IPCSkeleton::GetSelfTokenID();
    return TokenIdKit::IsSystemAppByFullTokenID(tokenId);
}

// Caller permission pre-check (the service re-verifies on the SA side).
bool CheckPermission(const std::string &permission)
{
    auto tokenId = IPCSkeleton::GetSelfTokenID();
    return AccessTokenKit::VerifyAccessToken(tokenId, permission) ==
        OHOS::Security::AccessToken::PermissionState::PERMISSION_GRANTED;
}

// Common entry check: device type must be a supported form factor. Returns false after throwing 801.
bool CheckDeviceSupported(napi_env env)
{
    if (IsSupportedDeviceType()) {
        return true;
    }
    ThrowBusinessError(env, ERR_DEVICE_UNSUPPORTED, static_cast<int32_t>(MMSError::E_FAULT),
        "device not support");
    return false;
}

// Common entry checks: device type + system app + permission.
// Returns false after throwing 801/202/201.
bool CheckEntryConditions(napi_env env, const std::string &permission)
{
    if (!CheckDeviceSupported(env)) {
        return false;
    }
    if (!IsSystemApp()) {
        ThrowBusinessError(env, ERR_NOT_SYSTEM_APP, static_cast<int32_t>(MMSError::E_NO_PERMISSION),
            "check failed: not a system app");
        return false;
    }
    if (!CheckPermission(permission)) {
        ThrowBusinessError(env, ERR_NO_PERMISSION, static_cast<int32_t>(MMSError::E_NO_PERMISSION),
            "check failed: missing permission " + permission);
        return false;
    }
    return true;
}

// Read the model name from the first string argument. Returns false after throwing 401.
bool GetModelNameArg(napi_env env, napi_callback_info info, std::string &modelName)
{
    size_t argc = 1;
    napi_value argv[1] = { nullptr };
    NAPI_ASSERT_BASE(env, napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr) == napi_ok, "get cb info",
        false);
    if (argc < 1 || !Convert2String(env, argv[0], modelName) || !IsValidModelName(modelName)) {
        ThrowBusinessError(env, ERR_INVALID_PARAM, static_cast<int32_t>(MMSError::E_INVALID_PARAM),
            "check failed: modelName must be a non-empty string of at most 256 bytes");
        return false;
    }
    return true;
}

// Read the ModelInfo from the first object argument. Returns false after throwing 401.
bool GetModelInfoArg(napi_env env, napi_callback_info info, ModelDownloadInfo &out)
{
    size_t argc = 1;
    napi_value argv[1] = { nullptr };
    NAPI_ASSERT_BASE(env, napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr) == napi_ok, "get cb info",
        false);
    if (argc < 1 || !ParseModelInfo(env, argv[0], out)) {
        ThrowBusinessError(env, ERR_INVALID_PARAM, static_cast<int32_t>(MMSError::E_INVALID_PARAM),
            "check failed: invalid modelInfo");
        return false;
    }
    return true;
}

// Async work execute callback: dispatch the model-manager client call according to the op.
void ExecuteAsyncOp(napi_env env, void *data)
{
    AsyncContext *ctx = static_cast<AsyncContext *>(data);
    switch (ctx->op) {
        case AsyncOp::CHECK_UPDATE:
            ctx->err = MMSClient::GetInstance().CheckUpdate(ctx->info, ctx->isUpdateAvailable);
            break;
        case AsyncOp::GET_INSTALL_INFO:
            ctx->err = MMSClient::GetInstance().GetInstallInfo(ctx->info.GetName(), ctx->info);
            break;
        case AsyncOp::GET_MODEL_LIST:
            ctx->err = MMSClient::GetInstance().GetModelList(ctx->infos);
            break;
        case AsyncOp::CLEAN_MODEL:
            ctx->err = MMSClient::GetInstance().CleanModel(ctx->info);
            break;
        case AsyncOp::DOWNLOAD:
            ctx->err = MMSClient::GetInstance().Download(ctx->info);
            break;
        case AsyncOp::DOWNLOAD_BY_AUTH:
            ctx->err = MMSClient::GetInstance().DownloadByAuth(ctx->info, ctx->authResult);
            break;
        case AsyncOp::PAUSE:
            ctx->err = MMSClient::GetInstance().Pause(ctx->info);
            break;
        case AsyncOp::RESUME:
            ctx->err = MMSClient::GetInstance().Resume(ctx->info);
            break;
        case AsyncOp::CANCEL:
            ctx->err = MMSClient::GetInstance().Cancel(ctx->info);
            break;
        case AsyncOp::REPORT_USAGE:
            ctx->err = MMSClient::GetInstance().ReportModelUsage(ctx->info.GetName());
            break;
        default:
            ctx->err = static_cast<int32_t>(MMSError::E_INVALID_PARAM);
            break;
    }
}

// Async work complete callback: resolve/reject the promise and release the context.
void OnAsyncWorkDone(napi_env env, napi_status status, void *data)
{
    AsyncContext *ctx = static_cast<AsyncContext *>(data);
    napi_delete_async_work(env, ctx->work);
    if (status != napi_ok) {
        RejectPromise(env, ctx->deferred, static_cast<int32_t>(MMSError::E_INVALID_STATE),
            static_cast<int32_t>(MMSError::E_INVALID_STATE), "async work finished abnormally");
        delete ctx;
        return;
    }
    if (ctx->err != static_cast<int32_t>(MMSError::E_OK)) {
        RejectPromise(env, ctx->deferred, MapMmsErrorToPublic(ctx->err), ctx->err,
            "async op failed, model=" + ctx->info.GetName());
        delete ctx;
        return;
    }
    napi_value result = nullptr;
    if (ctx->op == AsyncOp::CHECK_UPDATE) {
        napi_get_boolean(env, ctx->isUpdateAvailable, &result);
    } else if (ctx->op == AsyncOp::GET_INSTALL_INFO) {
        result = ConvertModelStatusInfo2Js(env, ctx->info, static_cast<int32_t>(MMSError::E_OK));
    } else if (ctx->op == AsyncOp::GET_MODEL_LIST) {
        result = ConvertModelStatusInfoList2Js(env, ctx->infos);
    } else {
        napi_get_undefined(env, &result);
    }
    napi_resolve_deferred(env, ctx->deferred, result);
    delete ctx;
}

napi_value StartAsyncWork(napi_env env, AsyncContext *context, const std::string &name)
{
    napi_value promise = nullptr;
    napi_create_promise(env, &context->deferred, &promise);
    napi_value resourceName = nullptr;
    napi_create_string_utf8(env, name.c_str(), NAPI_AUTO_LENGTH, &resourceName);
    napi_status status = napi_create_async_work(env, nullptr, resourceName, ExecuteAsyncOp, OnAsyncWorkDone,
        context, &context->work);
    if (status != napi_ok) {
        RejectPromise(env, context->deferred, static_cast<int32_t>(MMSError::E_INIT_FAILED),
            static_cast<int32_t>(MMSError::E_INIT_FAILED), "create async work failed");
        delete context;
        return nullptr;
    }
    napi_queue_async_work(env, context->work);
    return promise;
}

// checkModelUpdate(modelInfo: ModelInfo): Promise<boolean>
napi_value CheckModelUpdate(napi_env env, napi_callback_info info)
{
    if (!CheckEntryConditions(env, PERMISSION_MMS_AUTH_MODEL)) {
        return nullptr;
    }
    AsyncContext *context = new (std::nothrow) AsyncContext();
    if (context == nullptr) {
        ThrowBusinessError(env, MMS_INTERNAL_SERVICE_ERROR, static_cast<int32_t>(MMSError::E_MALLOC_FAILED),
            "alloc async context failed");
        return nullptr;
    }
    context->env = env;
    context->op = AsyncOp::CHECK_UPDATE;
    if (!GetModelInfoArg(env, info, context->info)) {
        delete context;
        return nullptr;
    }
    return StartAsyncWork(env, context, "checkModelUpdate");
}

// getInstallModelInfo(modelName: string): Promise<ModelStatusInfo>
napi_value GetInstallModelInfo(napi_env env, napi_callback_info info)
{
    if (!CheckEntryConditions(env, PERMISSION_MMS_AUTH_MODEL)) {
        return nullptr;
    }
    std::string modelName;
    if (!GetModelNameArg(env, info, modelName)) {
        return nullptr;
    }
    AsyncContext *context = new (std::nothrow) AsyncContext();
    if (context == nullptr) {
        ThrowBusinessError(env, MMS_INTERNAL_SERVICE_ERROR, static_cast<int32_t>(MMSError::E_MALLOC_FAILED),
            "alloc async context failed");
        return nullptr;
    }
    context->env = env;
    context->op = AsyncOp::GET_INSTALL_INFO;
    context->info.SetName(modelName);
    return StartAsyncWork(env, context, "getInstallModelInfo");
}

// getModelList(): Promise<ModelStatusInfo[]>
napi_value GetModelList(napi_env env, napi_callback_info info)
{
    (void)info;
    if (!CheckEntryConditions(env, PERMISSION_MMS_AUTH_MODEL)) {
        return nullptr;
    }
    AsyncContext *context = new (std::nothrow) AsyncContext();
    if (context == nullptr) {
        ThrowBusinessError(env, MMS_INTERNAL_SERVICE_ERROR, static_cast<int32_t>(MMSError::E_MALLOC_FAILED),
            "alloc async context failed");
        return nullptr;
    }
    context->env = env;
    context->op = AsyncOp::GET_MODEL_LIST;
    return StartAsyncWork(env, context, "getModelList");
}

// cleanModel(modelInfo: ModelInfo): Promise<void>
napi_value CleanModel(napi_env env, napi_callback_info info)
{
    if (!CheckEntryConditions(env, PERMISSION_MMS_DELETE_MODEL_FILE)) {
        return nullptr;
    }
    AsyncContext *context = new (std::nothrow) AsyncContext();
    if (context == nullptr) {
        ThrowBusinessError(env, MMS_INTERNAL_SERVICE_ERROR, static_cast<int32_t>(MMSError::E_MALLOC_FAILED),
            "alloc async context failed");
        return nullptr;
    }
    context->env = env;
    context->op = AsyncOp::CLEAN_MODEL;
    if (!GetModelInfoArg(env, info, context->info)) {
        delete context;
        return nullptr;
    }
    return StartAsyncWork(env, context, "cleanModel");
}

// downloadModel(modelInfo: ModelInfo): Promise<void>
napi_value DownloadModel(napi_env env, napi_callback_info info)
{
    if (!CheckEntryConditions(env, PERMISSION_MMS_AUTH_MODEL)) {
        return nullptr;
    }
    size_t argc = 1;
    napi_value argv[1] = { nullptr };
    NAPI_ASSERT_BASE(env, napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr) == napi_ok, "get cb info",
        nullptr);
    AsyncContext *context = new (std::nothrow) AsyncContext();
    if (context == nullptr) {
        ThrowBusinessError(env, MMS_INTERNAL_SERVICE_ERROR, static_cast<int32_t>(MMSError::E_MALLOC_FAILED),
            "alloc async context failed");
        return nullptr;
    }
    context->env = env;
    context->op = AsyncOp::DOWNLOAD;
    if (argc < 1 || !ParseModelInfo(env, argv[0], context->info)) {
        delete context;
        ThrowBusinessError(env, ERR_INVALID_PARAM, static_cast<int32_t>(MMSError::E_INVALID_PARAM),
            "check failed: invalid modelInfo");
        return nullptr;
    }
    return StartAsyncWork(env, context, "downloadModel");
}

// downloadWithAuthorization(modelInfo: ModelInfo, authResult: DownloadAuthResult): Promise<void>
napi_value DownloadWithAuthorization(napi_env env, napi_callback_info info)
{
    if (!CheckEntryConditions(env, PERMISSION_MMS_AUTH_MODEL)) {
        return nullptr;
    }
    size_t argc = 2;
    napi_value argv[2] = { nullptr, nullptr };
    NAPI_ASSERT_BASE(env, napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr) == napi_ok, "get cb info",
        nullptr);
    int32_t authResult = -1;
    // Whitelist the DownloadAuthResult enum values (DENIED=0/AUTHORIZED=1/AUTHORIZED_WLAN=2) so an
    // out-of-range value fails fast with 401 instead of relying on the SA-side recheck.
    if (argc < 2 || napi_get_value_int32(env, argv[1], &authResult) != napi_ok ||
        !IsValidDownloadAuthResult(authResult)) {
        ThrowBusinessError(env, ERR_INVALID_PARAM, static_cast<int32_t>(MMSError::E_INVALID_PARAM),
            "check failed: invalid modelInfo or authResult");
        return nullptr;
    }
    AsyncContext *context = new (std::nothrow) AsyncContext();
    if (context == nullptr) {
        ThrowBusinessError(env, MMS_INTERNAL_SERVICE_ERROR, static_cast<int32_t>(MMSError::E_MALLOC_FAILED),
            "alloc async context failed");
        return nullptr;
    }
    context->env = env;
    context->op = AsyncOp::DOWNLOAD_BY_AUTH;
    context->authResult = static_cast<DownloadAuthResult>(authResult);
    if (!ParseModelInfo(env, argv[0], context->info)) {
        delete context;
        ThrowBusinessError(env, ERR_INVALID_PARAM, static_cast<int32_t>(MMSError::E_INVALID_PARAM),
            "check failed: invalid modelInfo or authResult");
        return nullptr;
    }
    return StartAsyncWork(env, context, "downloadWithAuthorization");
}

// pauseDownload(modelInfo: ModelInfo): Promise<void>
napi_value PauseDownload(napi_env env, napi_callback_info info)
{
    if (!CheckEntryConditions(env, PERMISSION_MMS_AUTH_MODEL)) {
        return nullptr;
    }
    AsyncContext *context = new (std::nothrow) AsyncContext();
    if (context == nullptr) {
        ThrowBusinessError(env, MMS_INTERNAL_SERVICE_ERROR, static_cast<int32_t>(MMSError::E_MALLOC_FAILED),
            "alloc async context failed");
        return nullptr;
    }
    context->env = env;
    context->op = AsyncOp::PAUSE;
    if (!GetModelInfoArg(env, info, context->info)) {
        delete context;
        return nullptr;
    }
    return StartAsyncWork(env, context, "pauseDownload");
}

// resumeDownload(modelInfo: ModelInfo): Promise<void>
napi_value ResumeDownload(napi_env env, napi_callback_info info)
{
    if (!CheckEntryConditions(env, PERMISSION_MMS_AUTH_MODEL)) {
        return nullptr;
    }
    AsyncContext *context = new (std::nothrow) AsyncContext();
    if (context == nullptr) {
        ThrowBusinessError(env, MMS_INTERNAL_SERVICE_ERROR, static_cast<int32_t>(MMSError::E_MALLOC_FAILED),
            "alloc async context failed");
        return nullptr;
    }
    context->env = env;
    context->op = AsyncOp::RESUME;
    if (!GetModelInfoArg(env, info, context->info)) {
        delete context;
        return nullptr;
    }
    return StartAsyncWork(env, context, "resumeDownload");
}

// cancelDownload(modelInfo: ModelInfo): Promise<void>
napi_value CancelDownload(napi_env env, napi_callback_info info)
{
    if (!CheckEntryConditions(env, PERMISSION_MMS_AUTH_MODEL)) {
        return nullptr;
    }
    AsyncContext *context = new (std::nothrow) AsyncContext();
    if (context == nullptr) {
        ThrowBusinessError(env, MMS_INTERNAL_SERVICE_ERROR, static_cast<int32_t>(MMSError::E_MALLOC_FAILED),
            "alloc async context failed");
        return nullptr;
    }
    context->env = env;
    context->op = AsyncOp::CANCEL;
    if (!GetModelInfoArg(env, info, context->info)) {
        delete context;
        return nullptr;
    }
    return StartAsyncWork(env, context, "cancelDownload");
}

// reportModelUsage(modelName: string): Promise<void>
napi_value ReportModelUsage(napi_env env, napi_callback_info info)
{
    if (!CheckEntryConditions(env, PERMISSION_MMS_AUTH_MODEL)) {
        return nullptr;
    }
    std::string modelName;
    if (!GetModelNameArg(env, info, modelName)) {
        return nullptr;
    }
    AsyncContext *context = new (std::nothrow) AsyncContext();
    if (context == nullptr) {
        ThrowBusinessError(env, MMS_INTERNAL_SERVICE_ERROR, static_cast<int32_t>(MMSError::E_MALLOC_FAILED),
            "alloc async context failed");
        return nullptr;
    }
    context->env = env;
    context->op = AsyncOp::REPORT_USAGE;
    context->info.SetName(modelName);
    return StartAsyncWork(env, context, "reportModelUsage");
}

// onModelStatusChange(modelName: string, callback: Callback<ModelStatusInfo>): void
napi_value OnModelStatusChange(napi_env env, napi_callback_info info)
{
    if (!CheckEntryConditions(env, PERMISSION_MMS_AUTH_MODEL)) {
        return nullptr;
    }
    size_t argc = 2;
    napi_value argv[2] = { nullptr, nullptr };
    NAPI_ASSERT_BASE(env, napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr) == napi_ok, "get cb info",
        nullptr);
    std::string modelName;
    napi_valuetype callbackType = napi_undefined;
    if (argc < 2 || !Convert2String(env, argv[0], modelName) || !IsValidModelName(modelName) ||
        napi_typeof(env, argv[1], &callbackType) != napi_ok || callbackType != napi_function) {
        ThrowBusinessError(env, ERR_INVALID_PARAM, static_cast<int32_t>(MMSError::E_INVALID_PARAM),
            "check failed: modelName required and callback must be a function");
        return nullptr;
    }
    int32_t ret = NapiSubscriptionManager::GetInstance().Subscribe(env, modelName, argv[1]);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        ThrowBusinessError(env, MapMmsErrorToPublic(ret), ret,
            "subscribe failed, model=" + modelName);
        return nullptr;
    }
    napi_value undefined = nullptr;
    napi_get_undefined(env, &undefined);
    return undefined;
}

// The positions of the arguments of offModelStatusChange: the model name comes
// first, the callback second. Either may be absent, which unsubscribes every
// subscription.
constexpr size_t MODEL_NAME_ARG_INDEX = 0;
constexpr size_t CALLBACK_ARG_INDEX = 1;

// Reads the arguments of offModelStatusChange. False when an argument is
// invalid, which is reported to JS.
bool ParseOffArguments(napi_env env, size_t argc, napi_value *argv, std::string &modelName, bool &hasModelName,
    napi_value &callback, bool &hasCallback)
{
    constexpr int32_t invalidParam = static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    if (argc > MODEL_NAME_ARG_INDEX && !Convert2String(env, argv[MODEL_NAME_ARG_INDEX], modelName)) {
        // The first argument, when present, must be the model name string.
        ThrowBusinessError(env, ERR_INVALID_PARAM, invalidParam, "check failed: modelName must be a string");
        return false;
    }
    hasModelName = argc > MODEL_NAME_ARG_INDEX;
    if (!hasModelName) {
        return true;
    }
    if (argc > CALLBACK_ARG_INDEX) {
        napi_valuetype callbackType = napi_undefined;
        if (napi_typeof(env, argv[CALLBACK_ARG_INDEX], &callbackType) != napi_ok || callbackType != napi_function) {
            ThrowBusinessError(env, ERR_INVALID_PARAM, invalidParam, "check failed: callback must be a function");
            return false;
        }
        callback = argv[CALLBACK_ARG_INDEX];
        hasCallback = true;
    }
    if (!IsValidModelName(modelName)) {
        ThrowBusinessError(env, ERR_INVALID_PARAM, invalidParam,
            "check failed: modelName must be a non-empty string of at most 256 bytes");
        return false;
    }
    return true;
}

// offModelStatusChange(modelName?: string, callback?: Callback<ModelStatusInfo>): void
napi_value OffModelStatusChange(napi_env env, napi_callback_info info)
{
    if (!CheckEntryConditions(env, PERMISSION_MMS_AUTH_MODEL)) {
        return nullptr;
    }
    size_t argc = 2;
    napi_value argv[2] = { nullptr, nullptr };
    NAPI_ASSERT_BASE(env, napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr) == napi_ok, "get cb info",
        nullptr);
    std::string modelName;
    bool hasModelName = false;
    napi_value callback = nullptr;
    bool hasCallback = false;
    if (!ParseOffArguments(env, argc, argv, modelName, hasModelName, callback, hasCallback)) {
        return nullptr;
    }
    int32_t ret = NapiSubscriptionManager::GetInstance().Unsubscribe(env, hasModelName ? modelName : "",
        callback, hasCallback);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        ThrowBusinessError(env, MapMmsErrorToPublic(ret), ret,
            "unsubscribe failed, model=" + (hasModelName ? modelName : std::string()));
        return nullptr;
    }
    napi_value undefined = nullptr;
    napi_get_undefined(env, &undefined);
    return undefined;
}
} // namespace

napi_value Init(napi_env env, napi_value exports)
{
    napi_property_descriptor properties[] = {
        DECLARE_NAPI_FUNCTION("checkModelUpdate", CheckModelUpdate),
        DECLARE_NAPI_FUNCTION("getInstallModelInfo", GetInstallModelInfo),
        DECLARE_NAPI_FUNCTION("getModelList", GetModelList),
        DECLARE_NAPI_FUNCTION("cleanModel", CleanModel),
        DECLARE_NAPI_FUNCTION("downloadModel", DownloadModel),
        DECLARE_NAPI_FUNCTION("downloadWithAuthorization", DownloadWithAuthorization),
        DECLARE_NAPI_FUNCTION("pauseDownload", PauseDownload),
        DECLARE_NAPI_FUNCTION("resumeDownload", ResumeDownload),
        DECLARE_NAPI_FUNCTION("cancelDownload", CancelDownload),
        DECLARE_NAPI_FUNCTION("reportModelUsage", ReportModelUsage),
        DECLARE_NAPI_FUNCTION("onModelStatusChange", OnModelStatusChange),
        DECLARE_NAPI_FUNCTION("offModelStatusChange", OffModelStatusChange),
    };
    NAPI_ASSERT(env, napi_define_properties(env, exports, sizeof(properties) / sizeof(properties[0]),
        properties) == napi_ok, "define properties failed");
    napi_value modelStatus = CreateModelStatusEnum(env);
    napi_set_named_property(env, exports, "ModelStatus", modelStatus);
    napi_value authResult = CreateDownloadAuthResultEnum(env);
    napi_set_named_property(env, exports, "DownloadAuthResult", authResult);
    napi_add_env_cleanup_hook(env, NapiSubscriptionManager::EnvCleanup, env);
    return exports;
}
} // namespace ModelManagerNapi
} // namespace ModelManagerService
} // namespace OHOS

extern "C" __attribute__((constructor)) void RegisterModelManagerModule(void)
{
    static napi_module module = {
        .nm_version = 1,
        .nm_flags = 0,
        .nm_filename = nullptr,
        .nm_register_func = OHOS::ModelManagerService::ModelManagerNapi::Init,
        .nm_modname = "data.modelManager",
        .nm_priv = nullptr,
        .reserved = { 0 },
    };
    napi_module_register(&module);
}
