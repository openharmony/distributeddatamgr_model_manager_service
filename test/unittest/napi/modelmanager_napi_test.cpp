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

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "accesstoken_kit.h"
#include "common.h"
#include "mms_client.h"
#include "mms_error_code.h"
#include "ipc_skeleton.h"
#include "model_download_info.h"
#include "model_status_dispatcher.h"
#include "modelmanager_napi_error.h"
#include "modelmanager_napi_js_utils.h"
#include "modelmanager_napi_status.h"
#include "napi/native_api.h"
#include "parameters.h"
#include "runtime.h"
#include "tokenid_kit.h"

// The NAPI module only exports Init(); the individual entry points live in an
// anonymous namespace and are reachable through the exported property table.
namespace OHOS {
namespace ModelManagerService {
namespace ModelManagerNapi {
napi_value Init(napi_env env, napi_value exports);
} // namespace ModelManagerNapi
} // namespace ModelManagerService
} // namespace OHOS

// Minimal declaration of the ability runtime helper used to create a real
// ArkTS napi_env. Only InitJsRuntimeLite() is needed: it registers the env
// creation callbacks consumed by napi_create_ark_runtime(). The full class
// definition is intentionally not pulled in to keep the test self-contained.
namespace OHOS {
namespace AbilityRuntime {
class JsRuntimeLite {
public:
    static void InitJsRuntimeLite(const Runtime::Options &options);
};
} // namespace AbilityRuntime
} // namespace OHOS

namespace OHOS {
namespace ModelManagerService {
namespace ModelManagerNapi {
namespace {
using testing::ext::TestSize;
using OHOS::Security::AccessToken::AccessTokenKit;
using OHOS::Security::AccessToken::TokenIdKit;

constexpr int32_t MMS_MANAGE_BASE = 28192768; // 0x01AE3000
constexpr int32_t MANAGE_E_MODEL_NO_NEW_VERSION_CODE = MMS_MANAGE_BASE + 6; // 28192774
constexpr int32_t MANAGE_E_MODEL_TYPE_NOT_FOUND_CODE = MMS_MANAGE_BASE + 3; // 28192771
constexpr int32_t MANAGE_E_MODEL_NOT_PRE_INSTALL_CODE = MMS_MANAGE_BASE + 5; // 28192773

// ---------------------------------------------------------------------------
// MMSClient test double
// ---------------------------------------------------------------------------
struct MockClientState {
    std::atomic<int> checkUpdate{0};
    std::atomic<int> getInstallInfo{0};
    std::atomic<int> download{0};
    std::atomic<int> downloadByAuth{0};
    std::atomic<int> pause{0};
    std::atomic<int> resume{0};
    std::atomic<int> cancel{0};
    std::atomic<int> registerCallback{0};
    std::atomic<int> unregisterCallback{0};
    std::atomic<int> reportUsage{0};

    std::mutex mutex;
    std::string lastName;
    std::string lastVersion;
    std::string lastPath;
    std::string lastExtParam;
    uint64_t lastModelSize = 0;
    int32_t lastAuthResult = -1;

    int32_t nextError = 0;
    // Per-method error injection for ReportModelUsage (0 = fall back to nextError).
    int32_t reportUsageError = 0;
    bool updateAvailable = false;
    ModelDownloadInfo installInfo;

    // Service-side bridge object captured by RegisterStatusCallback; used to
    // drive OnModelStatusChanged dispatch in the host process.
    sptr<IModelStatusCallback> registeredCallback;

    // Runs inside RegisterStatusCallback, i.e. while the service registers the
    // callback: a test uses it to simulate a status the service pushes right
    // away. registeredCallback is already set when it runs.
    std::function<void()> onRegisterStatusCallback;
};

MockClientState &State()
{
    static MockClientState state;
    return state;
}

void ResetMockState()
{
    auto &state = State();
    state.checkUpdate = 0;
    state.getInstallInfo = 0;
    state.download = 0;
    state.downloadByAuth = 0;
    state.pause = 0;
    state.resume = 0;
    state.cancel = 0;
    state.registerCallback = 0;
    state.unregisterCallback = 0;
    state.reportUsage = 0;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.lastName.clear();
        state.lastVersion.clear();
        state.lastPath.clear();
        state.lastExtParam.clear();
        state.lastModelSize = 0;
        state.lastAuthResult = -1;
    }
    state.nextError = 0;
    state.reportUsageError = 0;
    state.updateAvailable = false;
    state.installInfo = ModelDownloadInfo();
    state.registeredCallback = nullptr;
    state.onRegisterStatusCallback = nullptr;
}

void CaptureInfo(const ModelDownloadInfo &info)
{
    auto &state = State();
    std::lock_guard<std::mutex> lock(state.mutex);
    state.lastName = info.GetName();
    state.lastVersion = info.GetVersion();
    state.lastPath = info.GetPath();
    state.lastExtParam = info.GetExtParam();
    state.lastModelSize = info.GetModelSize();
}

int32_t TotalAsyncCalls()
{
    auto &state = State();
    return state.checkUpdate.load() + state.getInstallInfo.load() + state.download.load() +
           state.downloadByAuth.load() + state.pause.load() + state.resume.load() + state.cancel.load();
}
} // namespace
} // namespace ModelManagerNapi
} // namespace ModelManagerService
} // namespace OHOS

// Definitions of the MMSClient members referenced by the NAPI layer. The real
// SDK client is deliberately not linked; every operation is served by the mock
// state above so the napi entry -> MMSClient call path can be asserted.
namespace OHOS {
namespace ModelManagerService {
using ModelManagerNapi::CaptureInfo;
using ModelManagerNapi::State;

MMSClient &MMSClient::GetInstance()
{
    static MMSClient instance;
    return instance;
}

MMSClient::MMSClient() = default;
MMSClient::~MMSClient() = default;

int32_t MMSClient::CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable)
{
    auto &state = State();
    state.checkUpdate++;
    CaptureInfo(modelInfo);
    isUpdateAvailable = state.updateAvailable;
    return state.nextError;
}

int32_t MMSClient::GetInstallInfo(const std::string &modelName, ModelDownloadInfo &info)
{
    auto &state = State();
    state.getInstallInfo++;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.lastName = modelName;
    }
    if (state.nextError == 0) {
        info = state.installInfo;
    }
    return state.nextError;
}

int32_t MMSClient::GetModelList(std::vector<ModelDownloadInfo> &infos)
{
    auto &state = State();
    if (state.nextError == 0) {
        infos.push_back(state.installInfo);
    }
    return state.nextError;
}

int32_t MMSClient::CleanModel(const ModelDownloadInfo &info)
{
    auto &state = State();
    CaptureInfo(info);
    return state.nextError;
}

int32_t MMSClient::Download(const ModelDownloadInfo &info)
{
    auto &state = State();
    state.download++;
    CaptureInfo(info);
    return state.nextError;
}

int32_t MMSClient::DownloadByAuth(const ModelDownloadInfo &info, DownloadAuthResult authResult)
{
    auto &state = State();
    state.downloadByAuth++;
    CaptureInfo(info);
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.lastAuthResult = static_cast<int32_t>(authResult);
    }
    return state.nextError;
}

int32_t MMSClient::Pause(const ModelDownloadInfo &info)
{
    auto &state = State();
    state.pause++;
    CaptureInfo(info);
    return state.nextError;
}

int32_t MMSClient::Resume(const ModelDownloadInfo &info)
{
    auto &state = State();
    state.resume++;
    CaptureInfo(info);
    return state.nextError;
}

int32_t MMSClient::Cancel(const ModelDownloadInfo &info)
{
    auto &state = State();
    state.cancel++;
    CaptureInfo(info);
    return state.nextError;
}

int32_t MMSClient::RegisterStatusCallback(const ModelDownloadInfo &info,
    const sptr<IModelStatusCallback> &statusCallback)
{
    auto &state = State();
    state.registerCallback++;
    state.registeredCallback = statusCallback;
    CaptureInfo(info);
    if (state.onRegisterStatusCallback) {
        state.onRegisterStatusCallback();
    }
    return state.nextError;
}

int32_t MMSClient::UnregisterStatusCallback(const ModelDownloadInfo &info)
{
    auto &state = State();
    state.unregisterCallback++;
    CaptureInfo(info);
    return state.nextError;
}

int32_t MMSClient::ReportModelUsage(const std::string &modelName)
{
    auto &state = State();
    state.reportUsage++;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.lastName = modelName;
    }
    return state.reportUsageError != 0 ? state.reportUsageError : state.nextError;
}
} // namespace ModelManagerService
} // namespace OHOS

namespace OHOS {
namespace ModelManagerService {
namespace ModelManagerNapi {
namespace {

// ---------------------------------------------------------------------------
// napi helpers
// ---------------------------------------------------------------------------
struct JsError {
    int32_t code = 0;
    std::string message;
};

struct PromiseProbe {
    bool settled = false;
    bool rejected = false;
    int32_t code = 0;
    std::string message;
    bool hasBoolean = false;
    bool booleanValue = false;
    bool isUndefined = false;
    std::string modelName;
    std::string modelVersion;
    std::string modelPath;
    std::string extParam;
    int64_t modelSize = 0;
    int32_t status = -1;
    int32_t progress = -1;
    int32_t errorCode = -2;
    bool isEnabled = false;
};

std::string ReadString(napi_env env, napi_value value)
{
    size_t length = 0;
    if (napi_get_value_string_utf8(env, value, nullptr, 0, &length) != napi_ok) {
        return "";
    }
    std::string result(length + 1, '\0');
    if (napi_get_value_string_utf8(env, value, result.data(), length + 1, &length) != napi_ok) {
        return "";
    }
    result.resize(length);
    return result;
}

napi_value MakeString(napi_env env, const std::string &value)
{
    napi_value result = nullptr;
    napi_create_string_utf8(env, value.c_str(), value.size(), &result);
    return result;
}

napi_value MakeInt32(napi_env env, int32_t value)
{
    napi_value result = nullptr;
    napi_create_int32(env, value, &result);
    return result;
}

bool ReadInt32Property(napi_env env, napi_value object, const char *name, int32_t &out)
{
    napi_value value = nullptr;
    if (napi_get_named_property(env, object, name, &value) != napi_ok) {
        return false;
    }
    return napi_get_value_int32(env, value, &out) == napi_ok;
}

// "modelSize" is emitted as an int64 (napi_create_int64) so sizes beyond 4GB
// survive the JS bridge; read it back with the matching int64 accessor.
bool ReadInt64Property(napi_env env, napi_value object, const char *name, int64_t &out)
{
    napi_value value = nullptr;
    if (napi_get_named_property(env, object, name, &value) != napi_ok) {
        return false;
    }
    return napi_get_value_int64(env, value, &out) == napi_ok;
}

bool ReadBoolProperty(napi_env env, napi_value object, const char *name, bool &out)
{
    napi_value value = nullptr;
    if (napi_get_named_property(env, object, name, &value) != napi_ok) {
        return false;
    }
    return napi_get_value_bool(env, value, &out) == napi_ok;
}

std::string ReadStringProperty(napi_env env, napi_value object, const char *name)
{
    napi_value value = nullptr;
    if (napi_get_named_property(env, object, name, &value) != napi_ok) {
        return "";
    }
    return ReadString(env, value);
}

napi_value ProbeFulfilled(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = { nullptr };
    void *data = nullptr;
    if (napi_get_cb_info(env, info, &argc, argv, nullptr, &data) != napi_ok || data == nullptr) {
        return nullptr;
    }
    PromiseProbe *probe = static_cast<PromiseProbe *>(data);
    if (argc < 1 || argv[0] == nullptr) {
        probe->settled = true;
        return nullptr;
    }
    napi_valuetype type = napi_undefined;
    napi_typeof(env, argv[0], &type);
    if (type == napi_undefined) {
        probe->isUndefined = true;
    } else if (type == napi_boolean) {
        probe->hasBoolean = true;
        napi_get_value_bool(env, argv[0], &probe->booleanValue);
    } else if (type == napi_object) {
        probe->modelName = ReadStringProperty(env, argv[0], "modelName");
        probe->modelVersion = ReadStringProperty(env, argv[0], "modelVersion");
        probe->modelPath = ReadStringProperty(env, argv[0], "modelPath");
        probe->extParam = ReadStringProperty(env, argv[0], "extParam");
        ReadInt64Property(env, argv[0], "modelSize", probe->modelSize);
        ReadInt32Property(env, argv[0], "status", probe->status);
        ReadInt32Property(env, argv[0], "progress", probe->progress);
        ReadInt32Property(env, argv[0], "errorCode", probe->errorCode);
        ReadBoolProperty(env, argv[0], "isEnabled", probe->isEnabled);
    }
    probe->settled = true;
    return nullptr;
}

napi_value ProbeRejected(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = { nullptr };
    void *data = nullptr;
    if (napi_get_cb_info(env, info, &argc, argv, nullptr, &data) != napi_ok || data == nullptr) {
        return nullptr;
    }
    PromiseProbe *probe = static_cast<PromiseProbe *>(data);
    probe->rejected = true;
    probe->settled = true;
    if (argc < 1 || argv[0] == nullptr) {
        return nullptr;
    }
    napi_value codeValue = nullptr;
    if (napi_get_named_property(env, argv[0], "code", &codeValue) == napi_ok) {
        napi_get_value_int32(env, codeValue, &probe->code);
    }
    probe->message = ReadStringProperty(env, argv[0], "message");
    return nullptr;
}

bool TakePendingError(napi_env env, JsError &out)
{
    bool pending = false;
    if (napi_is_exception_pending(env, &pending) != napi_ok || !pending) {
        return false;
    }
    napi_value exception = nullptr;
    if (napi_get_and_clear_last_exception(env, &exception) != napi_ok || exception == nullptr) {
        return false;
    }
    napi_value codeValue = nullptr;
    if (napi_get_named_property(env, exception, "code", &codeValue) == napi_ok) {
        napi_get_value_int32(env, codeValue, &out.code);
    }
    out.message = ReadStringProperty(env, exception, "message");
    return true;
}

bool DriveUntil(napi_env env, const std::function<bool()> &predicate, int timeoutMs = 3000)
{
    for (int i = 0; i < timeoutMs; ++i) {
        if (predicate()) {
            return true;
        }
        napi_run_event_loop(env, napi_event_mode_nowait);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return predicate();
}

// Probe owned by the fixture for the JS status callback: the Dispatch path
// (N1) delivers a ModelStatusInfo object through the threadsafe function and
// this probe records the observable payload fields.
struct JsCallbackProbe {
    std::atomic<int> invokeCount{0};
    std::string modelName;
    int32_t status = -1;
    int32_t errorCode = -2;
};

napi_value RecordJsStatusCallback(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = { nullptr };
    void *data = nullptr;
    if (napi_get_cb_info(env, info, &argc, argv, nullptr, &data) != napi_ok || data == nullptr) {
        return nullptr;
    }
    JsCallbackProbe *probe = static_cast<JsCallbackProbe *>(data);
    if (argc >= 1 && argv[0] != nullptr) {
        probe->modelName = ReadStringProperty(env, argv[0], "modelName");
        ReadInt32Property(env, argv[0], "status", probe->status);
        ReadInt32Property(env, argv[0], "errorCode", probe->errorCode);
    }
    probe->invokeCount++;
    return nullptr;
}

// ---------------------------------------------------------------------------
// Fixture
// ---------------------------------------------------------------------------
class ModelManagerNapiTest : public testing::Test {
protected:
    void SetUp() override
    {
        ResetMockState();
        OHOS::Security::AccessToken::TokenIdKit::isSystemApp_ = false;
        OHOS::Security::AccessToken::AccessTokenKit::granted_ = false;
        // Supported form factor by default so tests exercising non-801 paths are
        // not intercepted by the device gate.
        OHOS::system::deviceType_ = "phone";

        OHOS::AbilityRuntime::Runtime::Options options;
        OHOS::AbilityRuntime::JsRuntimeLite::InitJsRuntimeLite(options);
        napi_env env = nullptr;
        ASSERT_EQ(napi_create_ark_runtime(&env), napi_ok);
        ASSERT_NE(env, nullptr);
        env_ = env;

        ASSERT_EQ(napi_create_object(env_, &exports_), napi_ok);
        ASSERT_NE(exports_, nullptr);
        napi_value result = Init(env_, exports_);
        ASSERT_NE(result, nullptr);
    }

    void TearDown() override
    {
        // Drain any in-flight async work before tearing the runtime down.
        for (int i = 0; i < 100; ++i) {
            napi_run_event_loop(env_, napi_event_mode_nowait);
        }
        napi_env env = env_;
        env_ = nullptr;
        exports_ = nullptr;
        if (env != nullptr) {
            napi_destroy_ark_runtime(&env);
        }
    }

    void AllowSystemAppAndPermission()
    {
        OHOS::Security::AccessToken::TokenIdKit::isSystemApp_ = true;
        OHOS::Security::AccessToken::AccessTokenKit::granted_ = true;
    }

    napi_value GetExport(const char *name)
    {
        napi_value value = nullptr;
        napi_get_named_property(env_, exports_, name, &value);
        return value;
    }

    napi_value CallEntry(napi_value function, size_t argc, napi_value *argv)
    {
        napi_value undefined = nullptr;
        napi_get_undefined(env_, &undefined);
        napi_value result = nullptr;
        napi_call_function(env_, undefined, function, argc, argv, &result);
        return result;
    }

    napi_value MakeModelInfo(const std::string &name, const std::string &version = "",
        const std::string &path = "", const std::string &extParam = "", int32_t modelSize = 0)
    {
        napi_value object = nullptr;
        napi_create_object(env_, &object);
        napi_set_named_property(env_, object, "modelName", MakeString(env_, name));
        if (!version.empty()) {
            napi_set_named_property(env_, object, "modelVersion", MakeString(env_, version));
        }
        if (!path.empty()) {
            napi_set_named_property(env_, object, "modelPath", MakeString(env_, path));
        }
        if (!extParam.empty()) {
            napi_set_named_property(env_, object, "extParam", MakeString(env_, extParam));
        }
        if (modelSize > 0) {
            napi_set_named_property(env_, object, "modelSize", MakeInt32(env_, modelSize));
        }
        return object;
    }

    napi_value MakeFunction(const char *name = "callback")
    {
        napi_value function = nullptr;
        napi_create_function(env_, name, NAPI_AUTO_LENGTH, [](napi_env, napi_callback_info) -> napi_value {
            return nullptr;
        }, nullptr, &function);
        return function;
    }

    // Creates a status callback whose invocations are recorded into a
    // fixture-owned probe (survives the whole test like the promise probes).
    napi_value MakeRecordingStatusCallback(JsCallbackProbe &probe)
    {
        napi_value function = nullptr;
        napi_create_function(env_, "statusCb", NAPI_AUTO_LENGTH, RecordJsStatusCallback, &probe, &function);
        return function;
    }

    // Invokes an async entry point, attaches a probe to the returned promise and
    // drives the ArkTS event loop until the promise settles.
    PromiseProbe InvokeAndWait(napi_value function, size_t argc, napi_value *argv)
    {
        // The probe is owned by the fixture so that a late promise callback can
        // never observe a dangling pointer while the runtime is being drained.
        probes_.push_back(std::make_unique<PromiseProbe>());
        PromiseProbe &probe = *probes_.back();

        napi_value promise = CallEntry(function, argc, argv);
        EXPECT_NE(promise, nullptr);
        if (promise == nullptr) {
            return probe;
        }
        bool isPromise = false;
        EXPECT_EQ(napi_is_promise(env_, promise, &isPromise), napi_ok);
        EXPECT_TRUE(isPromise);

        napi_value thenFunction = nullptr;
        EXPECT_EQ(napi_get_named_property(env_, promise, "then", &thenFunction), napi_ok);
        napi_value onFulfilled = nullptr;
        napi_value onRejected = nullptr;
        napi_create_function(env_, "onFulfilled", NAPI_AUTO_LENGTH, ProbeFulfilled, &probe, &onFulfilled);
        napi_create_function(env_, "onRejected", NAPI_AUTO_LENGTH, ProbeRejected, &probe, &onRejected);
        napi_value handlers[2] = { onFulfilled, onRejected };
        napi_value undefined = nullptr;
        napi_get_undefined(env_, &undefined);
        napi_value chained = nullptr;
        napi_call_function(env_, promise, thenFunction, 2, handlers, &chained);

        DriveUntil(env_, [&probe]() { return probe.settled; });
        return probe;
    }

    napi_env env_ = nullptr;
    napi_value exports_ = nullptr;
    std::vector<std::unique_ptr<PromiseProbe>> probes_;
    std::vector<std::unique_ptr<JsCallbackProbe>> jsProbes_;
};

// ---------------------------------------------------------------------------
// Init: exported functions and enum objects
// ---------------------------------------------------------------------------
HWTEST_F(ModelManagerNapiTest, InitExportsAllFunctions, TestSize.Level1)
{
    const char *names[] = {
        "checkModelUpdate",
        "getInstallModelInfo",
        "downloadModel",
        "downloadWithAuthorization",
        "pauseDownload",
        "resumeDownload",
        "cancelDownload",
        "reportModelUsage",
        "onModelStatusChange",
        "offModelStatusChange",
    };
    for (const char *name : names) {
        napi_value value = GetExport(name);
        ASSERT_NE(value, nullptr) << name;
        napi_valuetype type = napi_undefined;
        ASSERT_EQ(napi_typeof(env_, value, &type), napi_ok) << name;
        EXPECT_EQ(type, napi_function) << name;
    }
}

HWTEST_F(ModelManagerNapiTest, InitExportsModelStatusEnum, TestSize.Level1)
{
    napi_value statusEnum = GetExport("ModelStatus");
    ASSERT_NE(statusEnum, nullptr);
    napi_valuetype type = napi_undefined;
    ASSERT_EQ(napi_typeof(env_, statusEnum, &type), napi_ok);
    EXPECT_EQ(type, napi_object);

    int32_t value = -1;
    ASSERT_TRUE(ReadInt32Property(env_, statusEnum, "UNKNOWN", value));
    EXPECT_EQ(value, static_cast<int32_t>(ModelStatus::UNKNOWN));
    ASSERT_TRUE(ReadInt32Property(env_, statusEnum, "READY", value));
    EXPECT_EQ(value, static_cast<int32_t>(ModelStatus::READY));
    ASSERT_TRUE(ReadInt32Property(env_, statusEnum, "WAITING_AUTH", value));
    EXPECT_EQ(value, static_cast<int32_t>(ModelStatus::WAITING_AUTH));
    // Compile states are internal-only and must not be exposed to the ArkTS API.
    EXPECT_FALSE(ReadInt32Property(env_, statusEnum, "COMPILING", value));
    EXPECT_FALSE(ReadInt32Property(env_, statusEnum, "COMPILE_FAILED", value));
}

HWTEST_F(ModelManagerNapiTest, InitExportsDownloadAuthResultEnum, TestSize.Level1)
{
    napi_value authEnum = GetExport("DownloadAuthResult");
    ASSERT_NE(authEnum, nullptr);
    napi_valuetype type = napi_undefined;
    ASSERT_EQ(napi_typeof(env_, authEnum, &type), napi_ok);
    EXPECT_EQ(type, napi_object);

    int32_t value = -1;
    ASSERT_TRUE(ReadInt32Property(env_, authEnum, "DENIED", value));
    EXPECT_EQ(value, static_cast<int32_t>(DownloadAuthResult::DENIED));
    ASSERT_TRUE(ReadInt32Property(env_, authEnum, "AUTHORIZED", value));
    EXPECT_EQ(value, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED));
    ASSERT_TRUE(ReadInt32Property(env_, authEnum, "AUTHORIZED_WLAN", value));
    EXPECT_EQ(value, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED_WLAN));
}

// ---------------------------------------------------------------------------
// Permission rejection: not a system app -> 202, no client call
// ---------------------------------------------------------------------------
HWTEST_F(ModelManagerNapiTest, PermissionRejectedNotSystemApp, TestSize.Level1)
{
    OHOS::Security::AccessToken::TokenIdKit::isSystemApp_ = false;
    OHOS::Security::AccessToken::AccessTokenKit::granted_ = true;

    napi_value modelInfo = MakeModelInfo("modelA");
    napi_value modelName = MakeString(env_, "modelA");
    napi_value auth = MakeInt32(env_, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED));

    struct Entry {
        const char *name;
        std::vector<napi_value> args;
    };
    std::vector<Entry> entries = {
        { "checkModelUpdate", { modelInfo } },
        { "getInstallModelInfo", { modelName } },
        { "downloadModel", { modelInfo } },
        { "downloadWithAuthorization", { modelInfo, auth } },
        { "pauseDownload", { modelInfo } },
        { "resumeDownload", { modelInfo } },
        { "cancelDownload", { modelInfo } },
        { "reportModelUsage", { modelName } },
    };
    for (auto &entry : entries) {
        napi_value result = CallEntry(GetExport(entry.name), entry.args.size(), entry.args.data());
        EXPECT_EQ(result, nullptr) << entry.name;
        JsError error;
        ASSERT_TRUE(TakePendingError(env_, error)) << entry.name;
        EXPECT_EQ(error.code, ERR_NOT_SYSTEM_APP) << entry.name;
    }
    EXPECT_EQ(TotalAsyncCalls(), 0);
    EXPECT_EQ(State().reportUsage.load(), 0);
}

// ---------------------------------------------------------------------------
// Permission rejection: system app without permission -> 201, no client call
// ---------------------------------------------------------------------------
HWTEST_F(ModelManagerNapiTest, PermissionRejectedMissingPermission, TestSize.Level1)
{
    OHOS::Security::AccessToken::TokenIdKit::isSystemApp_ = true;
    OHOS::Security::AccessToken::AccessTokenKit::granted_ = false;

    napi_value modelInfo = MakeModelInfo("modelA");
    napi_value modelName = MakeString(env_, "modelA");
    napi_value auth = MakeInt32(env_, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED));

    struct Entry {
        const char *name;
        std::vector<napi_value> args;
    };
    std::vector<Entry> entries = {
        { "checkModelUpdate", { modelInfo } },
        { "getInstallModelInfo", { modelName } },
        { "downloadModel", { modelInfo } },
        { "downloadWithAuthorization", { modelInfo, auth } },
        { "pauseDownload", { modelInfo } },
        { "resumeDownload", { modelInfo } },
        { "cancelDownload", { modelInfo } },
        { "reportModelUsage", { modelName } },
    };
    for (auto &entry : entries) {
        napi_value result = CallEntry(GetExport(entry.name), entry.args.size(), entry.args.data());
        EXPECT_EQ(result, nullptr) << entry.name;
        JsError error;
        ASSERT_TRUE(TakePendingError(env_, error)) << entry.name;
        EXPECT_EQ(error.code, ERR_NO_PERMISSION) << entry.name;
    }
    EXPECT_EQ(TotalAsyncCalls(), 0);
    EXPECT_EQ(State().reportUsage.load(), 0);
}

// ---------------------------------------------------------------------------
// Device gate -> 801, has priority over 202/201, no client call
// ---------------------------------------------------------------------------
HWTEST_F(ModelManagerNapiTest, UnsupportedDeviceRejectedBeforePermissionChecks, TestSize.Level1)
{
    // Unsupported form factor: the device gate must reject with 801 even though
    // the system-app and permission checks would also fail (202/201 would be wrong here).
    OHOS::system::deviceType_ = "car";
    OHOS::Security::AccessToken::TokenIdKit::isSystemApp_ = false;
    OHOS::Security::AccessToken::AccessTokenKit::granted_ = false;

    napi_value modelInfo = MakeModelInfo("modelA");
    napi_value modelName = MakeString(env_, "modelA");
    napi_value auth = MakeInt32(env_, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED));
    napi_value callback = MakeFunction();

    struct Entry {
        const char *name;
        std::vector<napi_value> args;
    };
    std::vector<Entry> entries = {
        { "checkModelUpdate", { modelInfo } },
        { "getInstallModelInfo", { modelName } },
        { "downloadModel", { modelInfo } },
        { "downloadWithAuthorization", { modelInfo, auth } },
        { "pauseDownload", { modelInfo } },
        { "resumeDownload", { modelInfo } },
        { "cancelDownload", { modelInfo } },
        { "reportModelUsage", { modelName } },
        { "onModelStatusChange", { modelName, callback } },
        { "offModelStatusChange", { modelName, callback } },
    };
    for (auto &entry : entries) {
        napi_value result = CallEntry(GetExport(entry.name), entry.args.size(), entry.args.data());
        EXPECT_EQ(result, nullptr) << entry.name;
        JsError error;
        ASSERT_TRUE(TakePendingError(env_, error)) << entry.name;
        EXPECT_EQ(error.code, ERR_DEVICE_UNSUPPORTED) << entry.name;
    }
    EXPECT_EQ(TotalAsyncCalls(), 0);
    EXPECT_EQ(State().reportUsage.load(), 0);
    EXPECT_EQ(State().registerCallback.load(), 0);
    EXPECT_EQ(State().unregisterCallback.load(), 0);
}

HWTEST_F(ModelManagerNapiTest, SupportedDeviceAllowsEntryChecks, TestSize.Level1)
{
    // On a supported form factor the device gate stays open and the next check
    // (system app) decides the outcome.
    for (const char *deviceType : { "phone", "pc", "tablet", "2in1" }) {
        OHOS::system::deviceType_ = deviceType;
        OHOS::Security::AccessToken::TokenIdKit::isSystemApp_ = false;
        napi_value modelName = MakeString(env_, "modelA");
        napi_value result = CallEntry(GetExport("getInstallModelInfo"), 1, &modelName);
        EXPECT_EQ(result, nullptr) << deviceType;
        JsError error;
        ASSERT_TRUE(TakePendingError(env_, error)) << deviceType;
        EXPECT_EQ(error.code, ERR_NOT_SYSTEM_APP) << deviceType;
    }
    EXPECT_EQ(State().getInstallInfo.load(), 0);
}

// ---------------------------------------------------------------------------
// Parameter validation -> 401, no client call
// ---------------------------------------------------------------------------
HWTEST_F(ModelManagerNapiTest, InvalidModelNameRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    std::string tooLong(MAX_MODEL_NAME_LENGTH + 1, 'a');

    struct Case {
        std::string modelName;
    };
    std::vector<Case> cases = { { "" }, { tooLong } };
    for (const auto &item : cases) {
        napi_value arg = MakeString(env_, item.modelName);
        napi_value result = CallEntry(GetExport("getInstallModelInfo"), 1, &arg);
        EXPECT_EQ(result, nullptr);
        JsError error;
        ASSERT_TRUE(TakePendingError(env_, error));
        EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    }

    // Non-string model name.
    napi_value numberArg = MakeInt32(env_, 42);
    napi_value result = CallEntry(GetExport("getInstallModelInfo"), 1, &numberArg);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);

    EXPECT_EQ(State().getInstallInfo.load(), 0);
}

HWTEST_F(ModelManagerNapiTest, InvalidModelInfoRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();

    // Missing modelName.
    napi_value emptyObject = nullptr;
    napi_create_object(env_, &emptyObject);
    napi_value result = CallEntry(GetExport("downloadModel"), 1, &emptyObject);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);

    // modelName of the wrong type.
    napi_value wrongType = nullptr;
    napi_create_object(env_, &wrongType);
    napi_set_named_property(env_, wrongType, "modelName", MakeInt32(env_, 7));
    result = CallEntry(GetExport("downloadModel"), 1, &wrongType);
    EXPECT_EQ(result, nullptr);
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);

    // modelVersion exceeds the 64 byte limit.
    napi_value longVersion = MakeModelInfo("modelA", std::string(65, 'v'));
    result = CallEntry(GetExport("downloadModel"), 1, &longVersion);
    EXPECT_EQ(result, nullptr);
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);

    EXPECT_EQ(State().download.load(), 0);
}

HWTEST_F(ModelManagerNapiTest, InvalidAuthResultRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value modelInfo = MakeModelInfo("modelA");

    // Missing authResult (only one argument supplied).
    napi_value result = CallEntry(GetExport("downloadWithAuthorization"), 1, &modelInfo);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);

    // Negative authResult.
    napi_value negative = MakeInt32(env_, -1);
    napi_value argv[2] = { modelInfo, negative };
    result = CallEntry(GetExport("downloadWithAuthorization"), 2, argv);
    EXPECT_EQ(result, nullptr);
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);

    EXPECT_EQ(State().downloadByAuth.load(), 0);
}

// M3 regression: authResult is whitelisted to the DownloadAuthResult enum
// (0/1/2). Any value above AUTHORIZED_WLAN (formerly accepted) must be rejected
// with 401 before the async work can reach MMSClient::DownloadByAuth.
HWTEST_F(ModelManagerNapiTest, AuthResultAboveEnumRangeRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value modelInfo = MakeModelInfo("modelA");

    for (int32_t outOfRange : { 3, 100, 0x7FFFFFFF }) {
        napi_value auth = MakeInt32(env_, outOfRange);
        napi_value argv[2] = { modelInfo, auth };
        napi_value result = CallEntry(GetExport("downloadWithAuthorization"), 2, argv);
        EXPECT_EQ(result, nullptr) << "authResult=" << outOfRange;
        JsError error;
        ASSERT_TRUE(TakePendingError(env_, error)) << "authResult=" << outOfRange;
        EXPECT_EQ(error.code, ERR_INVALID_PARAM) << "authResult=" << outOfRange;
    }
    EXPECT_EQ(State().downloadByAuth.load(), 0);

    // Boundary counterpart: DENIED (0) is the lowest valid value and still
    // reaches DownloadByAuth.
    napi_value denied = MakeInt32(env_, static_cast<int32_t>(DownloadAuthResult::DENIED));
    napi_value argv[2] = { modelInfo, denied };
    PromiseProbe probe = InvokeAndWait(GetExport("downloadWithAuthorization"), 2, argv);
    EXPECT_EQ(State().downloadByAuth.load(), 1);
    EXPECT_EQ(State().lastAuthResult, static_cast<int32_t>(DownloadAuthResult::DENIED));
    ASSERT_TRUE(probe.settled);
    EXPECT_FALSE(probe.rejected);
    EXPECT_TRUE(probe.isUndefined);
}

// The upper boundary AUTHORIZED_WLAN (2) is a valid enum value and reaches
// DownloadByAuth unchanged.
HWTEST_F(ModelManagerNapiTest, AuthResultAuthorizedWlanCallsClient, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value modelInfo = MakeModelInfo("modelA");
    napi_value wlan = MakeInt32(env_, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED_WLAN));
    napi_value argv[2] = { modelInfo, wlan };
    PromiseProbe probe = InvokeAndWait(GetExport("downloadWithAuthorization"), 2, argv);

    EXPECT_EQ(State().downloadByAuth.load(), 1);
    EXPECT_EQ(State().lastAuthResult, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED_WLAN));
    ASSERT_TRUE(probe.settled);
    EXPECT_FALSE(probe.rejected);
    EXPECT_TRUE(probe.isUndefined);
}

// ---------------------------------------------------------------------------
// Success paths: napi entry -> MMSClient with correct arguments
// ---------------------------------------------------------------------------
HWTEST_F(ModelManagerNapiTest, CheckModelUpdateCallsClient, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    State().updateAvailable = true;
    napi_value arg = MakeModelInfo("modelA", "1.0");
    PromiseProbe probe = InvokeAndWait(GetExport("checkModelUpdate"), 1, &arg);

    EXPECT_EQ(State().checkUpdate.load(), 1);
    EXPECT_EQ(State().lastName, "modelA");
    EXPECT_TRUE(probe.settled);
    EXPECT_FALSE(probe.rejected);
    EXPECT_TRUE(probe.hasBoolean);
    EXPECT_TRUE(probe.booleanValue);
}

HWTEST_F(ModelManagerNapiTest, GetInstallModelInfoCallsClient, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    ModelDownloadInfo installInfo("modelA");
    installInfo.SetVersion("2.0").SetPath("/data/models/a").SetModelSize(4096)
        .SetStatus(ModelStatus::READY).SetIsEnabled(true);
    State().installInfo = installInfo;

    napi_value arg = MakeString(env_, "modelA");
    PromiseProbe probe = InvokeAndWait(GetExport("getInstallModelInfo"), 1, &arg);

    EXPECT_EQ(State().getInstallInfo.load(), 1);
    EXPECT_EQ(State().lastName, "modelA");
    ASSERT_TRUE(probe.settled);
    EXPECT_FALSE(probe.rejected);
    EXPECT_EQ(probe.modelName, "modelA");
    EXPECT_EQ(probe.modelVersion, "2.0");
    EXPECT_EQ(probe.modelPath, "/data/models/a");
    EXPECT_EQ(probe.modelSize, static_cast<int64_t>(4096));
    EXPECT_EQ(probe.status, static_cast<int32_t>(ModelStatus::READY));
    EXPECT_TRUE(probe.isEnabled);
    // errorCode is only emitted for a positive (failure) error; a successful
    // query must not carry the field, so the probe keeps its default sentinel.
    EXPECT_EQ(probe.errorCode, -2);
}

// Scenario: an installed model larger than 4GB (modelSize emitted via
// napi_create_int64). Expected: the JS side reads back the full 64-bit value
// instead of a uint32-truncated one.
HWTEST_F(ModelManagerNapiTest, GetInstallModelInfoModelSizeBeyond4GBNotTruncated, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    const int64_t hugeSize = static_cast<int64_t>(5ULL * 1024ULL * 1024ULL * 1024ULL); // 5GiB = 5368709120
    ModelDownloadInfo installInfo("modelBig");
    installInfo.SetVersion("1.0").SetPath("/data/models/big").SetModelSize(static_cast<uint64_t>(hugeSize))
        .SetStatus(ModelStatus::READY).SetIsEnabled(true);
    State().installInfo = installInfo;

    napi_value arg = MakeString(env_, "modelBig");
    PromiseProbe probe = InvokeAndWait(GetExport("getInstallModelInfo"), 1, &arg);

    ASSERT_TRUE(probe.settled);
    EXPECT_FALSE(probe.rejected);
    EXPECT_EQ(probe.modelName, "modelBig");
    EXPECT_EQ(probe.modelSize, hugeSize);
    // Regression guard: a uint32 truncation would yield 5GiB mod 2^32 = 1073741824.
    EXPECT_NE(probe.modelSize, static_cast<int64_t>(1073741824));
}

HWTEST_F(ModelManagerNapiTest, DownloadModelCallsClient, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value arg = MakeModelInfo("modelA", "1.0", "/data/models/a", "k=v", 10);
    PromiseProbe probe = InvokeAndWait(GetExport("downloadModel"), 1, &arg);

    EXPECT_EQ(State().download.load(), 1);
    EXPECT_EQ(State().lastName, "modelA");
    EXPECT_EQ(State().lastVersion, "1.0");
    EXPECT_EQ(State().lastPath, "/data/models/a");
    EXPECT_EQ(State().lastExtParam, "k=v");
    EXPECT_EQ(State().lastModelSize, 10u);
    EXPECT_TRUE(probe.settled);
    EXPECT_FALSE(probe.rejected);
    EXPECT_TRUE(probe.isUndefined);
}

HWTEST_F(ModelManagerNapiTest, DownloadWithAuthorizationCallsClient, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value modelInfo = MakeModelInfo("modelA");
    napi_value auth = MakeInt32(env_, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED));
    napi_value argv[2] = { modelInfo, auth };
    PromiseProbe probe = InvokeAndWait(GetExport("downloadWithAuthorization"), 2, argv);

    EXPECT_EQ(State().downloadByAuth.load(), 1);
    EXPECT_EQ(State().lastName, "modelA");
    EXPECT_EQ(State().lastAuthResult, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED));
    EXPECT_TRUE(probe.settled);
    EXPECT_FALSE(probe.rejected);
    EXPECT_TRUE(probe.isUndefined);
}

HWTEST_F(ModelManagerNapiTest, PauseResumeCancelCallClient, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value arg = MakeModelInfo("modelA");

    PromiseProbe pause = InvokeAndWait(GetExport("pauseDownload"), 1, &arg);
    EXPECT_EQ(State().pause.load(), 1);
    EXPECT_EQ(State().lastName, "modelA");
    EXPECT_TRUE(pause.settled);
    EXPECT_FALSE(pause.rejected);
    EXPECT_TRUE(pause.isUndefined);

    PromiseProbe resume = InvokeAndWait(GetExport("resumeDownload"), 1, &arg);
    EXPECT_EQ(State().resume.load(), 1);
    EXPECT_TRUE(resume.settled);
    EXPECT_FALSE(resume.rejected);
    EXPECT_TRUE(resume.isUndefined);

    PromiseProbe cancel = InvokeAndWait(GetExport("cancelDownload"), 1, &arg);
    EXPECT_EQ(State().cancel.load(), 1);
    EXPECT_TRUE(cancel.settled);
    EXPECT_FALSE(cancel.rejected);
    EXPECT_TRUE(cancel.isUndefined);
}

// ---------------------------------------------------------------------------
// reportModelUsage
// ---------------------------------------------------------------------------

// Scenario: reportModelUsage with a valid model name. Expected: the name is
// forwarded to MMSClient::ReportModelUsage (stub returns E_OK) and the
// promise resolves with undefined.
HWTEST_F(ModelManagerNapiTest, ReportModelUsageResolvesWithValidName, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value arg = MakeString(env_, "modelUsage");
    PromiseProbe probe = InvokeAndWait(GetExport("reportModelUsage"), 1, &arg);

    EXPECT_EQ(State().reportUsage.load(), 1);
    EXPECT_EQ(State().lastName, "modelUsage");
    ASSERT_TRUE(probe.settled);
    EXPECT_FALSE(probe.rejected);
    EXPECT_TRUE(probe.isUndefined);
}

// Scenario: reportModelUsage with an empty / over-long / non-string model
// name. Expected: synchronous 401 business error and the client is never
// reached.
HWTEST_F(ModelManagerNapiTest, ReportModelUsageInvalidNameRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    std::string tooLong(MAX_MODEL_NAME_LENGTH + 1, 'a');

    std::vector<std::string> names = { "", tooLong };
    for (const auto &name : names) {
        napi_value arg = MakeString(env_, name);
        napi_value result = CallEntry(GetExport("reportModelUsage"), 1, &arg);
        EXPECT_EQ(result, nullptr);
        JsError error;
        ASSERT_TRUE(TakePendingError(env_, error));
        EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    }

    // Non-string model name.
    napi_value numberArg = MakeInt32(env_, 42);
    napi_value result = CallEntry(GetExport("reportModelUsage"), 1, &numberArg);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);

    EXPECT_EQ(State().reportUsage.load(), 0);

    // Boundary counterpart: 256 bytes is still valid and reaches the client.
    napi_value maxName = MakeString(env_, std::string(MAX_MODEL_NAME_LENGTH, 'a'));
    PromiseProbe probe = InvokeAndWait(GetExport("reportModelUsage"), 1, &maxName);
    EXPECT_EQ(State().reportUsage.load(), 1);
    ASSERT_TRUE(probe.settled);
    EXPECT_FALSE(probe.rejected);
    EXPECT_TRUE(probe.isUndefined);
}

// Scenario: reportModelUsage fails on the client side (per-method
// reportUsageError injection). Expected: the promise rejects with the mapped
// public code and the internal MMSError value never leaks into the message.
HWTEST_F(ModelManagerNapiTest, ReportModelUsageClientErrorMappedToPublicCode, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    State().reportUsageError = MANAGE_E_MODEL_NO_NEW_VERSION_CODE;

    napi_value arg = MakeString(env_, "modelUsage");
    PromiseProbe probe = InvokeAndWait(GetExport("reportModelUsage"), 1, &arg);

    EXPECT_EQ(State().reportUsage.load(), 1);
    ASSERT_TRUE(probe.settled);
    EXPECT_TRUE(probe.rejected);
    EXPECT_EQ(probe.code, MMS_NO_NEW_VERSION);
    EXPECT_EQ(probe.message.find("28192774"), std::string::npos);
    EXPECT_EQ(probe.message.find("2819"), std::string::npos);
}

// ---------------------------------------------------------------------------
// Failure path: internal MMS code is mapped to the public code
// ---------------------------------------------------------------------------
HWTEST_F(ModelManagerNapiTest, InternalErrorMappedToPublicCode, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    State().nextError = MANAGE_E_MODEL_NO_NEW_VERSION_CODE;

    napi_value arg = MakeModelInfo("modelA");
    PromiseProbe probe = InvokeAndWait(GetExport("downloadModel"), 1, &arg);

    EXPECT_EQ(State().download.load(), 1);
    ASSERT_TRUE(probe.settled);
    EXPECT_TRUE(probe.rejected);
    EXPECT_EQ(probe.code, MMS_NO_NEW_VERSION);
    EXPECT_EQ(probe.message.find("28192774"), std::string::npos);
    EXPECT_EQ(probe.message.find("2819"), std::string::npos);
}

// ---------------------------------------------------------------------------
// onModelStatusChange / offModelStatusChange
// ---------------------------------------------------------------------------
HWTEST_F(ModelManagerNapiTest, SubscribeRegistersCallback, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value modelName = MakeString(env_, "modelA");
    napi_value callback = MakeFunction();
    napi_value argv[2] = { modelName, callback };

    napi_value result = CallEntry(GetExport("onModelStatusChange"), 2, argv);
    ASSERT_NE(result, nullptr);
    napi_valuetype type = napi_undefined;
    ASSERT_EQ(napi_typeof(env_, result, &type), napi_ok);
    EXPECT_EQ(type, napi_undefined);
    EXPECT_EQ(State().registerCallback.load(), 1);
    EXPECT_EQ(State().lastName, "modelA");

    // Unsubscribe the same callback and verify the bridge is unregistered.
    napi_value offResult = CallEntry(GetExport("offModelStatusChange"), 2, argv);
    ASSERT_NE(offResult, nullptr);
    EXPECT_EQ(State().unregisterCallback.load(), 1);
}

HWTEST_F(ModelManagerNapiTest, UnsubscribeAllReleasesBridge, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value modelName = MakeString(env_, "modelB");
    napi_value callback = MakeFunction();
    napi_value argv[2] = { modelName, callback };
    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), 2, argv), nullptr);
    EXPECT_EQ(State().registerCallback.load(), 1);

    // off() with no arguments removes every subscription of this env.
    napi_value result = CallEntry(GetExport("offModelStatusChange"), 0, nullptr);
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(State().unregisterCallback.load(), 1);
}

/**
 * @tc.name: EnvCleanupReleasesSubscriptions
 * @tc.desc: The env cleanup hook releases every subscription of the env, unregisters the
 *           bridge once per model, and leaves the manager usable for a re-subscribe.
 */
HWTEST_F(ModelManagerNapiTest, EnvCleanupReleasesSubscriptions, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value modelName = MakeString(env_, "modelCleanup");
    napi_value callback = MakeFunction();
    napi_value argv[2] = { modelName, callback };
    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), 2, argv), nullptr);
    EXPECT_EQ(State().registerCallback.load(), 1);

    NapiSubscriptionManager::EnvCleanup(env_);
    EXPECT_EQ(State().unregisterCallback.load(), 1);

    // The env's table is gone: off-all becomes a no-op on the client side.
    EXPECT_NE(CallEntry(GetExport("offModelStatusChange"), 0, nullptr), nullptr);
    EXPECT_EQ(State().unregisterCallback.load(), 1);

    // A fresh subscribe after the cleanup works normally.
    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), 2, argv), nullptr);
    EXPECT_EQ(State().registerCallback.load(), 2);
    EXPECT_NE(CallEntry(GetExport("offModelStatusChange"), 2, argv), nullptr);
}

/**
 * @tc.name: DispatchUnsubscribedModelIgnored
 * @tc.desc: Dispatch for a model with no matching subscription must not invoke any JS callback.
 */
HWTEST_F(ModelManagerNapiTest, DispatchUnsubscribedModelIgnored, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    jsProbes_.push_back(std::make_unique<JsCallbackProbe>());
    JsCallbackProbe &probe = *jsProbes_.back();

    napi_value modelName = MakeString(env_, "modelSubscribed");
    napi_value callback = MakeRecordingStatusCallback(probe);
    napi_value argv[2] = { modelName, callback };
    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), 2, argv), nullptr);

    ModelDownloadInfo other("modelNotSubscribed");
    other.SetStatus(ModelStatus::READY);
    GetNapiStatusBridge()->OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), other);
    for (int i = 0; i < 20; ++i) {
        napi_run_event_loop(env_, napi_event_mode_nowait);
    }
    EXPECT_EQ(probe.invokeCount.load(), 0);

    EXPECT_NE(CallEntry(GetExport("offModelStatusChange"), 2, argv), nullptr);
}

// M4 regression: when the SA-side RegisterStatusCallback fails, the napi entry
// throws the mapped business error and leaves no residue behind: a subsequent
// off-all does not call the client and a re-subscribe of the same model starts
// from a clean table (exactly one unregister afterwards).
HWTEST_F(ModelManagerNapiTest, SubscribeSaFailureLeavesNoResidue, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value modelName = MakeString(env_, "modelResidue");
    napi_value callback = MakeFunction();
    napi_value argv[2] = { modelName, callback };

    // SA registration fails with an internal error mapped to a public code.
    State().nextError = MANAGE_E_MODEL_NO_NEW_VERSION_CODE;
    napi_value failed = CallEntry(GetExport("onModelStatusChange"), 2, argv);
    EXPECT_EQ(failed, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, MMS_NO_NEW_VERSION);
    EXPECT_NE(error.code, MANAGE_E_MODEL_NO_NEW_VERSION_CODE);
    EXPECT_EQ(State().registerCallback.load(), 1);

    // Nothing was entered into the subscription table: off-all is a no-op on
    // the client side.
    EXPECT_NE(CallEntry(GetExport("offModelStatusChange"), 0, nullptr), nullptr);
    EXPECT_EQ(State().unregisterCallback.load(), 0);

    // The failed attempt did not pollute the table: re-subscribing the same
    // model succeeds once the SA error is gone.
    State().nextError = 0;
    napi_value retried = CallEntry(GetExport("onModelStatusChange"), 2, argv);
    ASSERT_NE(retried, nullptr);
    EXPECT_EQ(State().registerCallback.load(), 2);

    // Off the specific model: exactly one SA unregister for the live
    // subscription (M2: collected in-lock, unregistered out-of-lock).
    EXPECT_NE(CallEntry(GetExport("offModelStatusChange"), 2, argv), nullptr);
    EXPECT_EQ(State().unregisterCallback.load(), 1);
    EXPECT_EQ(State().lastName, "modelResidue");
}

// onModelStatusChange and offModelStatusChange take the model name and the callback.
constexpr size_t STATUS_SUBSCRIPTION_ARG_COUNT = 2;
// Times the event loop is run while waiting for a status callback to be delivered.
constexpr int EVENT_LOOP_POLLS = 50;

/**
 * @tc.name: SubscribeDeliversStatusPushedDuringRegistration
 * @tc.desc: The service may push the current status as soon as the callback is registered. The
 *           subscription is recorded before that registration, so the push reaches the JS callback
 *           instead of being dropped.
 */
HWTEST_F(ModelManagerNapiTest, SubscribeDeliversStatusPushedDuringRegistration, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    jsProbes_.push_back(std::make_unique<JsCallbackProbe>());
    JsCallbackProbe &probe = *jsProbes_.back();

    // The service answers the registration with the current status of the model.
    State().onRegisterStatusCallback = [] {
        ModelDownloadInfo pushed("modelPushed");
        pushed.SetStatus(ModelStatus::DOWNLOADING);
        State().registeredCallback->OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), pushed);
    };

    napi_value modelName = MakeString(env_, "modelPushed");
    napi_value callback = MakeRecordingStatusCallback(probe);
    napi_value argv[STATUS_SUBSCRIPTION_ARG_COUNT] = { modelName, callback };
    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), STATUS_SUBSCRIPTION_ARG_COUNT, argv), nullptr);
    State().onRegisterStatusCallback = nullptr;

    for (int i = 0; i < EVENT_LOOP_POLLS && probe.invokeCount.load() == 0; ++i) {
        napi_run_event_loop(env_, napi_event_mode_nowait);
    }
    EXPECT_EQ(probe.invokeCount.load(), 1);
    EXPECT_EQ(probe.modelName, "modelPushed");
    EXPECT_EQ(probe.status, static_cast<int32_t>(ModelStatus::DOWNLOADING));

    ASSERT_NE(CallEntry(GetExport("offModelStatusChange"), STATUS_SUBSCRIPTION_ARG_COUNT, argv), nullptr);
    EXPECT_EQ(State().unregisterCallback.load(), 1);
}

/**
 * @tc.name: SubscribeSaFailureWithdrawsRecordedSubscription
 * @tc.desc: The subscription is recorded before the service registration. When that registration
 *           fails the record is withdrawn: a status delivered afterwards reaches no callback, and a
 *           per-model off for the model neither touches the service nor reports an error.
 */
HWTEST_F(ModelManagerNapiTest, SubscribeSaFailureWithdrawsRecordedSubscription, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    jsProbes_.push_back(std::make_unique<JsCallbackProbe>());
    JsCallbackProbe &probe = *jsProbes_.back();

    State().nextError = MANAGE_E_MODEL_TYPE_NOT_FOUND_CODE;
    napi_value modelName = MakeString(env_, "modelWithdrawn");
    napi_value callback = MakeRecordingStatusCallback(probe);
    napi_value argv[STATUS_SUBSCRIPTION_ARG_COUNT] = { modelName, callback };
    EXPECT_EQ(CallEntry(GetExport("onModelStatusChange"), STATUS_SUBSCRIPTION_ARG_COUNT, argv), nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    State().nextError = 0;

    // The record is gone: a status for the model is not delivered any more.
    ModelDownloadInfo late("modelWithdrawn");
    late.SetStatus(ModelStatus::READY);
    GetNapiStatusBridge()->OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), late);
    for (int i = 0; i < 20; ++i) {
        napi_run_event_loop(env_, napi_event_mode_nowait);
    }
    EXPECT_EQ(probe.invokeCount.load(), 0);

    // Off for the model is a no-op towards the service and does not report a failure.
    EXPECT_NE(CallEntry(GetExport("offModelStatusChange"), STATUS_SUBSCRIPTION_ARG_COUNT, argv), nullptr);
    EXPECT_EQ(State().unregisterCallback.load(), 0);
}

// M2 regression: per-model unsubscribe removes only the requested model's
// subscription and the SA bridge is unregistered exactly once per removed
// model; an already-empty table never triggers extra client calls.
HWTEST_F(ModelManagerNapiTest, UnsubscribePerModelUnregistersEachModelOnce, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value nameX = MakeString(env_, "modelX");
    napi_value nameY = MakeString(env_, "modelY");
    napi_value callback = MakeFunction();
    napi_value argvX[2] = { nameX, callback };
    napi_value argvY[2] = { nameY, callback };

    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), 2, argvX), nullptr);
    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), 2, argvY), nullptr);
    EXPECT_EQ(State().registerCallback.load(), 2);

    // Remove modelX only: modelY must stay subscribed.
    ASSERT_NE(CallEntry(GetExport("offModelStatusChange"), 2, argvX), nullptr);
    EXPECT_EQ(State().unregisterCallback.load(), 1);
    EXPECT_EQ(State().lastName, "modelX");

    // Remove modelY by name without a callback (all callbacks of the model).
    ASSERT_NE(CallEntry(GetExport("offModelStatusChange"), 1, &nameY), nullptr);
    EXPECT_EQ(State().unregisterCallback.load(), 2);
    EXPECT_EQ(State().lastName, "modelY");

    // Empty table: further off calls must not reach the SA client again.
    ASSERT_NE(CallEntry(GetExport("offModelStatusChange"), 0, nullptr), nullptr);
    ASSERT_NE(CallEntry(GetExport("offModelStatusChange"), 2, argvX), nullptr);
    EXPECT_EQ(State().unregisterCallback.load(), 2);
}

// N1 regression: Dispatch enqueues the status event on the threadsafe function
// under the manager lock; the JS callback must receive the mapped public
// error code and the model status fields once the event loop is driven.
HWTEST_F(ModelManagerNapiTest, DispatchDeliversStatusToSubscribedCallback, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    jsProbes_.push_back(std::make_unique<JsCallbackProbe>());
    JsCallbackProbe &probe = *jsProbes_.back();

    napi_value modelName = MakeString(env_, "modelDisp");
    napi_value callback = MakeRecordingStatusCallback(probe);
    napi_value argv[2] = { modelName, callback };
    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), 2, argv), nullptr);
    ASSERT_NE(State().registeredCallback.GetRefPtr(), nullptr);
    EXPECT_EQ(probe.invokeCount.load(), 0);

    ModelDownloadInfo info("modelDisp");
    info.SetVersion("1.0").SetStatus(ModelStatus::DOWNLOADING).SetIsEnabled(true);
    int32_t ret = State().registeredCallback->OnModelStatusChanged(MANAGE_E_MODEL_NO_NEW_VERSION_CODE, info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ASSERT_TRUE(DriveUntil(env_, [&probe]() { return probe.invokeCount.load() > 0; }));
    EXPECT_EQ(probe.invokeCount.load(), 1);
    EXPECT_EQ(probe.modelName, "modelDisp");
    EXPECT_EQ(probe.status, static_cast<int32_t>(ModelStatus::DOWNLOADING));
    // The internal MMS error must arrive mapped to its public code.
    EXPECT_EQ(probe.errorCode, MMS_NO_NEW_VERSION);
    EXPECT_NE(probe.errorCode, MANAGE_E_MODEL_NO_NEW_VERSION_CODE);
}

// Disk-full install failures must reach the event callback as the public
// "No disk space" code (37003005), not as a generic internal/model-processing code.
HWTEST_F(ModelManagerNapiTest, DispatchDeliversDiskFullErrorCode, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    jsProbes_.push_back(std::make_unique<JsCallbackProbe>());
    JsCallbackProbe &probe = *jsProbes_.back();

    napi_value modelName = MakeString(env_, "modelDiskFull");
    napi_value callback = MakeRecordingStatusCallback(probe);
    napi_value argv[2] = { modelName, callback };
    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), 2, argv), nullptr);
    ASSERT_NE(State().registeredCallback.GetRefPtr(), nullptr);

    ModelDownloadInfo info("modelDiskFull");
    info.SetVersion("1.0").SetStatus(ModelStatus::INSTALL_FAILED).SetIsEnabled(true);
    int32_t ret = State().registeredCallback->OnModelStatusChanged(
        static_cast<int32_t>(MMSError::E_NO_DISK_SPACE), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ASSERT_TRUE(DriveUntil(env_, [&probe]() { return probe.invokeCount.load() > 0; }));
    EXPECT_EQ(probe.invokeCount.load(), 1);
    EXPECT_EQ(probe.errorCode, MMS_NO_DISK_SPACE);
    EXPECT_NE(probe.errorCode, MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_NE(probe.errorCode, MMS_MODEL_PROCESS_ERROR);
}

// F-1 regression: subscribing the same callback twice for one model must be
// idempotent - the client is registered once and the event is delivered once.
HWTEST_F(ModelManagerNapiTest, DuplicateSubscribeDeliversOnce, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    jsProbes_.push_back(std::make_unique<JsCallbackProbe>());
    JsCallbackProbe &probe = *jsProbes_.back();

    napi_value modelName = MakeString(env_, "modelDup");
    napi_value callback = MakeRecordingStatusCallback(probe);
    napi_value argv[2] = { modelName, callback };

    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), 2, argv), nullptr);
    // Second registration of the same callback is a no-op.
    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), 2, argv), nullptr);
    EXPECT_EQ(State().registerCallback.load(), 1);

    ASSERT_NE(State().registeredCallback.GetRefPtr(), nullptr);
    ModelDownloadInfo info("modelDup");
    info.SetStatus(ModelStatus::DOWNLOADING);
    EXPECT_EQ(State().registeredCallback->OnModelStatusChanged(0, info),
        static_cast<int32_t>(MMSError::E_OK));

    ASSERT_TRUE(DriveUntil(env_, [&probe]() { return probe.invokeCount.load() > 0; }));
    // Give any (incorrect) duplicate enqueue a chance to surface, then assert one delivery.
    for (int i = 0; i < 20; ++i) {
        napi_run_event_loop(env_, napi_event_mode_nowait);
    }
    EXPECT_EQ(probe.invokeCount.load(), 1);

    // Cleanup: remove the subscription so the process-wide dispatcher is left clean.
    EXPECT_NE(CallEntry(GetExport("offModelStatusChange"), 2, argv), nullptr);
    EXPECT_EQ(State().unregisterCallback.load(), 1);
}

// AUTH_MODEL_DOWNLOAD permission is required for off too: a system app without the permission
// must get 201 and the client must not be touched.
HWTEST_F(ModelManagerNapiTest, OffWithoutOtaPermissionRejected, TestSize.Level1)
{
    OHOS::Security::AccessToken::TokenIdKit::isSystemApp_ = true;
    OHOS::Security::AccessToken::AccessTokenKit::granted_ = false;

    napi_value modelName = MakeString(env_, "modelA");
    napi_value result = CallEntry(GetExport("offModelStatusChange"), 1, &modelName);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_NO_PERMISSION);
    EXPECT_EQ(State().unregisterCallback.load(), 0);
}

// off must surface a failed SA unregister as the mapped public error, while the
// local subscription is still dropped so a repeated off no longer calls the client.
HWTEST_F(ModelManagerNapiTest, OffUnregisterErrorMappedAndSubscriptionRemoved, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value modelName = MakeString(env_, "modelOffErr");
    napi_value callback = MakeFunction();
    napi_value argv[2] = { modelName, callback };

    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), 2, argv), nullptr);
    EXPECT_EQ(State().registerCallback.load(), 1);

    State().nextError = MANAGE_E_MODEL_NO_NEW_VERSION_CODE;
    napi_value result = CallEntry(GetExport("offModelStatusChange"), 2, argv);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, MMS_NO_NEW_VERSION);
    EXPECT_NE(error.code, MANAGE_E_MODEL_NO_NEW_VERSION_CODE);
    EXPECT_EQ(State().unregisterCallback.load(), 1);

    // The local subscription is gone: a second off does not reach the client.
    State().nextError = 0;
    EXPECT_NE(CallEntry(GetExport("offModelStatusChange"), 2, argv), nullptr);
    EXPECT_EQ(State().unregisterCallback.load(), 1);
}

HWTEST_F(ModelManagerNapiTest, SubscribeInvalidArgsRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();

    // Empty model name.
    napi_value emptyName = MakeString(env_, "");
    napi_value callback = MakeFunction();
    napi_value argv[2] = { emptyName, callback };
    napi_value result = CallEntry(GetExport("onModelStatusChange"), 2, argv);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);

    // Callback not a function.
    napi_value modelName = MakeString(env_, "modelA");
    napi_value notFunction = MakeInt32(env_, 1);
    napi_value badArgs[2] = { modelName, notFunction };
    result = CallEntry(GetExport("onModelStatusChange"), 2, badArgs);
    EXPECT_EQ(result, nullptr);
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);

    EXPECT_EQ(State().registerCallback.load(), 0);
}

HWTEST_F(ModelManagerNapiTest, UnsubscribeInvalidArgsRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();

    // First argument present but not a string.
    napi_value notString = MakeInt32(env_, 1);
    napi_value result = CallEntry(GetExport("offModelStatusChange"), 1, &notString);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);

    // Callback present but not a function.
    napi_value modelName = MakeString(env_, "modelA");
    napi_value notFunction = MakeInt32(env_, 1);
    napi_value argv[2] = { modelName, notFunction };
    result = CallEntry(GetExport("offModelStatusChange"), 2, argv);
    EXPECT_EQ(result, nullptr);
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
}

// ---------------------------------------------------------------------------
// js_utils: pure conversion helpers
// ---------------------------------------------------------------------------
HWTEST_F(ModelManagerNapiTest, IsValidModelNameBoundaries, TestSize.Level1)
{
    EXPECT_FALSE(IsValidModelName(""));
    EXPECT_TRUE(IsValidModelName("a"));
    EXPECT_TRUE(IsValidModelName(std::string(MAX_MODEL_NAME_LENGTH, 'a')));
    EXPECT_FALSE(IsValidModelName(std::string(MAX_MODEL_NAME_LENGTH + 1, 'a')));
}

HWTEST_F(ModelManagerNapiTest, ParseModelInfoValid, TestSize.Level1)
{
    napi_value object = MakeModelInfo("modelA", "1.0", "/data/models/a", "ext", 2048);
    ModelDownloadInfo info;
    ASSERT_TRUE(ParseModelInfo(env_, object, info));
    EXPECT_EQ(info.GetName(), "modelA");
    EXPECT_EQ(info.GetVersion(), "1.0");
    EXPECT_EQ(info.GetPath(), "/data/models/a");
    EXPECT_EQ(info.GetExtParam(), "ext");
    EXPECT_EQ(info.GetModelSize(), 2048u);
}

HWTEST_F(ModelManagerNapiTest, ParseModelInfoInvalid, TestSize.Level1)
{
    ModelDownloadInfo info;

    // Missing modelName.
    napi_value emptyObject = nullptr;
    napi_create_object(env_, &emptyObject);
    EXPECT_FALSE(ParseModelInfo(env_, emptyObject, info));

    // modelName not a string.
    napi_value wrongType = nullptr;
    napi_create_object(env_, &wrongType);
    napi_set_named_property(env_, wrongType, "modelName", MakeInt32(env_, 3));
    EXPECT_FALSE(ParseModelInfo(env_, wrongType, info));

    // modelVersion exceeds the limit.
    napi_value longVersion = MakeModelInfo("modelA", std::string(MAX_MODEL_VERSION_LENGTH + 1, 'v'));
    EXPECT_FALSE(ParseModelInfo(env_, longVersion, info));

    // Negative modelSize.
    napi_value negativeSize = nullptr;
    napi_create_object(env_, &negativeSize);
    napi_set_named_property(env_, negativeSize, "modelName", MakeString(env_, "modelA"));
    napi_set_named_property(env_, negativeSize, "modelSize", MakeInt32(env_, -5));
    EXPECT_FALSE(ParseModelInfo(env_, negativeSize, info));
}

HWTEST_F(ModelManagerNapiTest, ParseModelInfo_InvalidOptionalFields, TestSize.Level1)
{
    ModelDownloadInfo info;

    // modelPath exceeds the limit.
    napi_value longPath = MakeModelInfo("modelA", "", std::string(MAX_MODEL_PATH_LENGTH + 1, 'p'));
    EXPECT_FALSE(ParseModelInfo(env_, longPath, info));

    // extParam exceeds the limit.
    napi_value longExt = MakeModelInfo("modelA", "", "", std::string(MAX_EXT_PARAM_LENGTH + 1, 'e'));
    EXPECT_FALSE(ParseModelInfo(env_, longExt, info));

    // modelSize present but not a number.
    napi_value wrongSize = nullptr;
    napi_create_object(env_, &wrongSize);
    napi_set_named_property(env_, wrongSize, "modelName", MakeString(env_, "modelA"));
    napi_set_named_property(env_, wrongSize, "modelSize", MakeString(env_, "big"));
    EXPECT_FALSE(ParseModelInfo(env_, wrongSize, info));

    // modelVersion present but not a string.
    napi_value wrongVersion = nullptr;
    napi_create_object(env_, &wrongVersion);
    napi_set_named_property(env_, wrongVersion, "modelName", MakeString(env_, "modelA"));
    napi_set_named_property(env_, wrongVersion, "modelVersion", MakeInt32(env_, 1));
    EXPECT_FALSE(ParseModelInfo(env_, wrongVersion, info));
}

HWTEST_F(ModelManagerNapiTest, ConvertModelStatusInfoFields, TestSize.Level1)
{
    ModelDownloadInfo info("modelA");
    info.SetVersion("3.1").SetPath("/data/models/a").SetModelSize(8192)
        .SetStatus(ModelStatus::DOWNLOADING).SetIsEnabled(true);

    napi_value result = ConvertModelStatusInfo2Js(env_, info, 0);
    ASSERT_NE(result, nullptr);
    napi_valuetype type = napi_undefined;
    ASSERT_EQ(napi_typeof(env_, result, &type), napi_ok);
    EXPECT_EQ(type, napi_object);

    EXPECT_EQ(ReadStringProperty(env_, result, "modelName"), "modelA");
    EXPECT_EQ(ReadStringProperty(env_, result, "modelVersion"), "3.1");
    EXPECT_EQ(ReadStringProperty(env_, result, "modelPath"), "/data/models/a");
    int64_t modelSize = 0;
    ASSERT_TRUE(ReadInt64Property(env_, result, "modelSize", modelSize));
    EXPECT_EQ(modelSize, static_cast<int64_t>(8192));
    int32_t status = -1;
    ASSERT_TRUE(ReadInt32Property(env_, result, "status", status));
    EXPECT_EQ(status, static_cast<int32_t>(ModelStatus::DOWNLOADING));
    bool isEnabled = false;
    ASSERT_TRUE(ReadBoolProperty(env_, result, "isEnabled", isEnabled));
    EXPECT_TRUE(isEnabled);
    // errorCode is only emitted for a positive (failure) error; the success
    // case (error == E_OK) must not carry the field at all.
    int32_t errorCode = -1;
    EXPECT_FALSE(ReadInt32Property(env_, result, "errorCode", errorCode));
}

HWTEST_F(ModelManagerNapiTest, ConvertModelStatusInfoMapsErrorCode, TestSize.Level1)
{
    ModelDownloadInfo info("modelA");
    napi_value result = ConvertModelStatusInfo2Js(env_, info, MANAGE_E_MODEL_NO_NEW_VERSION_CODE);
    ASSERT_NE(result, nullptr);
    int32_t errorCode = -1;
    ASSERT_TRUE(ReadInt32Property(env_, result, "errorCode", errorCode));
    EXPECT_EQ(errorCode, MMS_NO_NEW_VERSION);
    EXPECT_NE(errorCode, MANAGE_E_MODEL_NO_NEW_VERSION_CODE);
}

// ---------------------------------------------------------------------------
// napi error helpers: empty-detail arm and direct BusinessError construction
// ---------------------------------------------------------------------------
HWTEST_F(ModelManagerNapiTest, CreateBusinessErrorBuildsObject, TestSize.Level1)
{
    napi_value error = CreateBusinessError(env_, ERR_INVALID_PARAM, "boom");
    ASSERT_NE(error, nullptr);
    napi_valuetype type = napi_undefined;
    ASSERT_EQ(napi_typeof(env_, error, &type), napi_ok);
    EXPECT_EQ(type, napi_object);
    int32_t code = 0;
    ASSERT_TRUE(ReadInt32Property(env_, error, "code", code));
    EXPECT_EQ(code, ERR_INVALID_PARAM);
    EXPECT_EQ(ReadStringProperty(env_, error, "message"), "boom");
}

HWTEST_F(ModelManagerNapiTest, ThrowBusinessErrorEmptyDetail, TestSize.Level1)
{
    ThrowBusinessError(env_, ERR_INVALID_PARAM, static_cast<int32_t>(MMSError::E_INVALID_PARAM), "");
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    EXPECT_FALSE(error.message.empty());
    // An empty detail must not append the ", " separator.
    ASSERT_GE(error.message.size(), 2u);
    EXPECT_NE(error.message.substr(error.message.size() - 2), ", ");
}

HWTEST_F(ModelManagerNapiTest, RejectPromiseEmptyDetail, TestSize.Level1)
{
    probes_.push_back(std::make_unique<PromiseProbe>());
    PromiseProbe &probe = *probes_.back();

    napi_value promise = nullptr;
    napi_deferred deferred = nullptr;
    ASSERT_EQ(napi_create_promise(env_, &deferred, &promise), napi_ok);
    ASSERT_NE(promise, nullptr);

    napi_value thenFunction = nullptr;
    ASSERT_EQ(napi_get_named_property(env_, promise, "then", &thenFunction), napi_ok);
    napi_value undefined = nullptr;
    napi_get_undefined(env_, &undefined);
    napi_value onRejected = nullptr;
    napi_create_function(env_, "onRejected", NAPI_AUTO_LENGTH, ProbeRejected, &probe, &onRejected);
    napi_value handlers[2] = { undefined, onRejected };
    napi_value chained = nullptr;
    napi_call_function(env_, promise, thenFunction, 2, handlers, &chained);

    RejectPromise(env_, deferred, ERR_INVALID_PARAM, static_cast<int32_t>(MMSError::E_INVALID_PARAM), "");
    DriveUntil(env_, [&probe]() { return probe.settled; });
    EXPECT_TRUE(probe.rejected);
    EXPECT_EQ(probe.code, ERR_INVALID_PARAM);
    EXPECT_FALSE(probe.message.empty());
}

// ---------------------------------------------------------------------------
// ModelStatusDispatcher fan-out branch coverage. The dispatcher is compiled into
// this target; MMSClient is the controllable stub above, so first/last
// registration and error-cleanup paths are deterministic.
// ---------------------------------------------------------------------------
class DispatcherTestListener : public IModelStatusCallback {
public:
    explicit DispatcherTestListener(int32_t &hits) : hits_(hits) {}
    int32_t OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        (void)error;
        (void)info;
        hits_++;
        return static_cast<int32_t>(MMSError::E_OK);
    }
    sptr<IRemoteObject> AsObject() override
    {
        return nullptr;
    }
private:
    int32_t &hits_;
};

HWTEST_F(ModelManagerNapiTest, Dispatcher_SubscribeInvalidParam, TestSize.Level1)
{
    auto dispatcher = ModelStatusDispatcher::GetInstance();
    int32_t hits = 0;
    sptr<DispatcherTestListener> listener = sptr<DispatcherTestListener>::MakeSptr(hits);
    EXPECT_EQ(dispatcher->Subscribe("", listener), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(dispatcher->Subscribe("dispatcher_invalid", nullptr),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

HWTEST_F(ModelManagerNapiTest, Dispatcher_SubscribeIdempotentAndNonFirst, TestSize.Level1)
{
    auto dispatcher = ModelStatusDispatcher::GetInstance();
    int32_t hits = 0;
    sptr<DispatcherTestListener> l1 = sptr<DispatcherTestListener>::MakeSptr(hits);
    sptr<DispatcherTestListener> l2 = sptr<DispatcherTestListener>::MakeSptr(hits);
    // first listener registers with the service
    EXPECT_EQ(dispatcher->Subscribe("dispatcher_multi", l1), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(State().registerCallback.load(), 1);
    // same listener again is idempotent, no extra registration
    EXPECT_EQ(dispatcher->Subscribe("dispatcher_multi", l1), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(State().registerCallback.load(), 1);
    // a different listener is appended and does not re-register
    EXPECT_EQ(dispatcher->Subscribe("dispatcher_multi", l2), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(State().registerCallback.load(), 1);
    // remove both so the singleton stays clean for other tests
    dispatcher->Unsubscribe("dispatcher_multi", l1);
    dispatcher->Unsubscribe("dispatcher_multi", l2);
}

HWTEST_F(ModelManagerNapiTest, Dispatcher_SubscribeRegisterFailCleanup, TestSize.Level1)
{
    auto dispatcher = ModelStatusDispatcher::GetInstance();
    int32_t hits = 0;
    sptr<DispatcherTestListener> listener = sptr<DispatcherTestListener>::MakeSptr(hits);
    State().nextError = static_cast<int32_t>(MMSError::E_FAULT);
    EXPECT_EQ(dispatcher->Subscribe("dispatcher_fail", listener),
        static_cast<int32_t>(MMSError::E_FAULT));
    // registration failed: the listener list entry must have been rolled back
    EXPECT_EQ(dispatcher->Unsubscribe("dispatcher_fail", listener), static_cast<int32_t>(MMSError::E_OK));
    // no dangling registration
    EXPECT_EQ(State().unregisterCallback.load(), 0);
}

HWTEST_F(ModelManagerNapiTest, Dispatcher_UnsubscribeInvalidAndMissing, TestSize.Level1)
{
    auto dispatcher = ModelStatusDispatcher::GetInstance();
    int32_t hits = 0;
    sptr<DispatcherTestListener> listener = sptr<DispatcherTestListener>::MakeSptr(hits);
    EXPECT_EQ(dispatcher->Unsubscribe("", listener), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(dispatcher->Unsubscribe("dispatcher_invalid", nullptr),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    // never subscribed -> no-op success
    EXPECT_EQ(dispatcher->Unsubscribe("dispatcher_missing", listener),
        static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelManagerNapiTest, Dispatcher_UnsubscribeNonLastThenLast, TestSize.Level1)
{
    auto dispatcher = ModelStatusDispatcher::GetInstance();
    int32_t hits = 0;
    sptr<DispatcherTestListener> l1 = sptr<DispatcherTestListener>::MakeSptr(hits);
    sptr<DispatcherTestListener> l2 = sptr<DispatcherTestListener>::MakeSptr(hits);
    ASSERT_EQ(dispatcher->Subscribe("dispatcher_last", l1), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(dispatcher->Subscribe("dispatcher_last", l2), static_cast<int32_t>(MMSError::E_OK));
    // non-last removal: no unregister
    EXPECT_EQ(dispatcher->Unsubscribe("dispatcher_last", l1), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(State().unregisterCallback.load(), 0);
    // last removal: unregister the dispatcher from the service
    EXPECT_EQ(dispatcher->Unsubscribe("dispatcher_last", l2), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(State().unregisterCallback.load(), 1);
}

HWTEST_F(ModelManagerNapiTest, Dispatcher_OnModelStatusChangedNoListener, TestSize.Level1)
{
    auto dispatcher = ModelStatusDispatcher::GetInstance();
    ModelDownloadInfo info("dispatcher_no_listener_model");
    EXPECT_EQ(dispatcher->OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::E_OK));
}

// ---------------------------------------------------------------------------
// Round 5: missing / invalid arguments for GetModelInfoArg, DownloadWithAuth
// and the offModelStatusChange name validation.
// ---------------------------------------------------------------------------

HWTEST_F(ModelManagerNapiTest, PauseDownloadMissingArgRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    // GetModelInfoArg sees argc == 0 and rejects before any parsing (line 127).
    napi_value result = CallEntry(GetExport("pauseDownload"), 0, nullptr);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    EXPECT_EQ(State().pause.load(), 0);
}

HWTEST_F(ModelManagerNapiTest, DownloadWithAuthInvalidModelInfoRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    // Valid authResult but an object missing modelName: ParseModelInfo fails
    // inside DownloadWithAuthorization (line 315).
    napi_value emptyObject = nullptr;
    napi_create_object(env_, &emptyObject);
    napi_value authResult = MakeInt32(env_, 0);
    napi_value argv[2] = { emptyObject, authResult };
    napi_value result = CallEntry(GetExport("downloadWithAuthorization"), 2, argv);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    EXPECT_EQ(State().downloadByAuth.load(), 0);
}

HWTEST_F(ModelManagerNapiTest, OffModelStatusChangeInvalidNameRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    // A non-empty argc with an invalid model name hits the name validation in
    // OffModelStatusChange (line 470).
    napi_value emptyName = MakeString(env_, "");
    napi_value result = CallEntry(GetExport("offModelStatusChange"), 1, &emptyName);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
}

// ---------------------------------------------------------------------------
// Round 6: operand-level argc/type combinations for the exported entry points.
// ---------------------------------------------------------------------------

HWTEST_F(ModelManagerNapiTest, ReportModelUsageMissingArgRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value result = CallEntry(GetExport("reportModelUsage"), 0, nullptr);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    EXPECT_EQ(State().reportUsage.load(), 0);
}

HWTEST_F(ModelManagerNapiTest, ReportModelUsageNumberArgRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    // argc == 1 but Convert2String fails for a numeric argument (line 112).
    napi_value numberArg = MakeInt32(env_, 42);
    napi_value result = CallEntry(GetExport("reportModelUsage"), 1, &numberArg);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    EXPECT_EQ(State().reportUsage.load(), 0);
}

HWTEST_F(ModelManagerNapiTest, ReportModelUsageInvalidNameRejected_Coverage_601, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    // argc == 1 and a string, but the name is invalid (line 112 last operand).
    napi_value emptyName = MakeString(env_, "");
    napi_value result = CallEntry(GetExport("reportModelUsage"), 1, &emptyName);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    EXPECT_EQ(State().reportUsage.load(), 0);
}

HWTEST_F(ModelManagerNapiTest, DownloadModelMissingArgRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    // DownloadModel sees argc == 0 (line 278 first operand).
    napi_value result = CallEntry(GetExport("downloadModel"), 0, nullptr);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    EXPECT_EQ(State().download.load(), 0);
}

HWTEST_F(ModelManagerNapiTest, DownloadWithAuthNonIntegerResultRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    // authResult is a string: napi_get_value_int32 fails (line 300 middle operand).
    napi_value modelInfo = MakeModelInfo("modelA");
    napi_value badAuth = MakeString(env_, "authorized");
    napi_value argv[2] = { modelInfo, badAuth };
    napi_value result = CallEntry(GetExport("downloadWithAuthorization"), 2, argv);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    EXPECT_EQ(State().downloadByAuth.load(), 0);
}

HWTEST_F(ModelManagerNapiTest, OnModelStatusChangeMissingArgsRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value result = CallEntry(GetExport("onModelStatusChange"), 0, nullptr);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
}

HWTEST_F(ModelManagerNapiTest, OnModelStatusChangeNumberNameRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    // Convert2String fails for a numeric modelName (line 421 second operand).
    napi_value argv[2] = { MakeInt32(env_, 7), MakeFunction() };
    napi_value result = CallEntry(GetExport("onModelStatusChange"), 2, argv);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
}

HWTEST_F(ModelManagerNapiTest, OnModelStatusChangeInvalidNameRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    // Valid string but invalid model name (line 421 third operand).
    napi_value argv[2] = { MakeString(env_, ""), MakeFunction() };
    napi_value result = CallEntry(GetExport("onModelStatusChange"), 2, argv);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
}

HWTEST_F(ModelManagerNapiTest, OnModelStatusChangeNonFunctionCallbackRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    // Valid name but the second argument is not a function (line 421 last operand).
    napi_value argv[2] = { MakeString(env_, "modelA"), MakeInt32(env_, 3) };
    napi_value result = CallEntry(GetExport("onModelStatusChange"), 2, argv);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
}

HWTEST_F(ModelManagerNapiTest, OffModelStatusChangeNumberNameRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    // argc >= 1 but argv[0] is not a string (line 452).
    napi_value numberName = MakeInt32(env_, 9);
    napi_value result = CallEntry(GetExport("offModelStatusChange"), 1, &numberName);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
}

HWTEST_F(ModelManagerNapiTest, OffModelStatusChangeNonFunctionCallbackRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    // Valid model name, but the optional second argument is not a function (line 462).
    napi_value argv[2] = { MakeString(env_, "modelA"), MakeInt32(env_, 5) };
    napi_value result = CallEntry(GetExport("offModelStatusChange"), 2, argv);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
}

// R7B: GetModelInfoArg parse-failure branches for checkModelUpdate / resumeDownload /
// cancelDownload. A non-object argument makes ParseModelInfo fail so the entry point
// must delete the async context and throw 401 without ever reaching the client.
HWTEST_F(ModelManagerNapiTest, CheckModelUpdateInvalidInfoRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value badInfo = MakeInt32(env_, 5);
    napi_value result = CallEntry(GetExport("checkModelUpdate"), 1, &badInfo);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    EXPECT_EQ(State().checkUpdate.load(), 0);
}

HWTEST_F(ModelManagerNapiTest, ResumeDownloadInvalidInfoRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value badInfo = MakeInt32(env_, 5);
    napi_value result = CallEntry(GetExport("resumeDownload"), 1, &badInfo);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    EXPECT_EQ(State().resume.load(), 0);
}

HWTEST_F(ModelManagerNapiTest, CancelDownloadInvalidInfoRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value badInfo = MakeInt32(env_, 5);
    napi_value result = CallEntry(GetExport("cancelDownload"), 1, &badInfo);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    EXPECT_EQ(State().cancel.load(), 0);
}

// R7B: subscribing the same model with a *different* callback makes
// HasMatchingSubscription walk the existing refs and take the not-matched branch.
HWTEST_F(ModelManagerNapiTest, SubscribeDifferentCallbackSameModel, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value modelName = MakeString(env_, "modelDiffCb");
    napi_value cb1 = MakeFunction("cb1");
    napi_value cb2 = MakeFunction("cb2");
    napi_value argv1[2] = { modelName, cb1 };
    napi_value argv2[2] = { modelName, cb2 };

    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), 2, argv1), nullptr);
    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), 2, argv2), nullptr);
    // Only the first listener of a model registers the dispatcher bridge.
    EXPECT_EQ(State().registerCallback.load(), 1);

    // Cleanup the whole model.
    EXPECT_NE(CallEntry(GetExport("offModelStatusChange"), 0, nullptr), nullptr);
}

// R7B: off() for a model that has no subscription must hit the model-not-found
// branch of RemoveMatching and leave the registered bridge untouched.
HWTEST_F(ModelManagerNapiTest, UnsubscribeUnknownModelNoOp, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value subName = MakeString(env_, "modelSubscribed");
    napi_value cb = MakeFunction();
    napi_value subArgv[2] = { subName, cb };
    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), 2, subArgv), nullptr);
    EXPECT_EQ(State().registerCallback.load(), 1);

    napi_value otherName = MakeString(env_, "modelNotSubscribed");
    napi_value offArgv[2] = { otherName, cb };
    napi_value result = CallEntry(GetExport("offModelStatusChange"), 2, offArgv);
    ASSERT_NE(result, nullptr);
    // No bridge unregistered because the model was never subscribed.
    EXPECT_EQ(State().unregisterCallback.load(), 0);

    EXPECT_NE(CallEntry(GetExport("offModelStatusChange"), 0, nullptr), nullptr);
    EXPECT_EQ(State().unregisterCallback.load(), 1);
}

// off(modelName) for a model this env never subscribed to asks the service whether the
// model is registered: an unregistered model is reported as not found (37002001) instead
// of a hollow success, and nothing is unregistered.
HWTEST_F(ModelManagerNapiTest, OffModelStatusChangeUnregisteredModelRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    State().nextError = MANAGE_E_MODEL_TYPE_NOT_FOUND_CODE;
    napi_value name = MakeString(env_, "no_such_model");
    napi_value result = CallEntry(GetExport("offModelStatusChange"), 1, &name);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, MMS_MODEL_NOT_FOUND);
    EXPECT_NE(error.code, MANAGE_E_MODEL_TYPE_NOT_FOUND_CODE);
    EXPECT_EQ(State().getInstallInfo.load(), 1);
    EXPECT_EQ(State().unregisterCallback.load(), 0);
}

// A registered model this env never subscribed to is still a no-op: the service knows the
// model even while it is not installed yet.
HWTEST_F(ModelManagerNapiTest, OffModelStatusChangeRegisteredModelWithoutSubscriptionNoOp, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    // Registered but not installed yet: the service answers "not pre-installed".
    State().nextError = MANAGE_E_MODEL_NOT_PRE_INSTALL_CODE;
    napi_value name = MakeString(env_, "registered_not_installed");
    napi_value result = CallEntry(GetExport("offModelStatusChange"), 1, &name);
    ASSERT_NE(result, nullptr);
    JsError error;
    EXPECT_FALSE(TakePendingError(env_, error));
    EXPECT_EQ(State().getInstallInfo.load(), 1);
    EXPECT_EQ(State().unregisterCallback.load(), 0);
}

// R7B: off(model, otherCallback) must skip the non-matching subscription and keep it.
HWTEST_F(ModelManagerNapiTest, UnsubscribeNonMatchingCallbackKeepsSubscription, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value modelName = MakeString(env_, "modelKeepSub");
    napi_value cb1 = MakeFunction("keepCb1");
    napi_value cb2 = MakeFunction("otherCb2");
    napi_value subArgv[2] = { modelName, cb1 };
    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), 2, subArgv), nullptr);
    EXPECT_EQ(State().registerCallback.load(), 1);

    napi_value offArgv[2] = { modelName, cb2 };
    napi_value result = CallEntry(GetExport("offModelStatusChange"), 2, offArgv);
    ASSERT_NE(result, nullptr);
    // The only subscription survives, so nothing is unregistered.
    EXPECT_EQ(State().unregisterCallback.load(), 0);

    // The original callback still removes the subscription.
    napi_value offMatch[2] = { modelName, cb1 };
    EXPECT_NE(CallEntry(GetExport("offModelStatusChange"), 2, offMatch), nullptr);
    EXPECT_EQ(State().unregisterCallback.load(), 1);
}

HWTEST_F(ModelManagerNapiTest, CheckModelUpdateMissingArgRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value result = CallEntry(GetExport("checkModelUpdate"), 0, nullptr);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    EXPECT_EQ(State().checkUpdate.load(), 0);
}

HWTEST_F(ModelManagerNapiTest, ResumeDownloadMissingArgRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value result = CallEntry(GetExport("resumeDownload"), 0, nullptr);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    EXPECT_EQ(State().resume.load(), 0);
}

HWTEST_F(ModelManagerNapiTest, CancelDownloadMissingArgRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value result = CallEntry(GetExport("cancelDownload"), 0, nullptr);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    EXPECT_EQ(State().cancel.load(), 0);
}

// R7B: off(modelName) without a callback removes every subscription for that model
// (hasCallback false skips the callback comparison and empties the per-model vector).
HWTEST_F(ModelManagerNapiTest, UnsubscribeModelWithoutCallbackRemovesAll, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value modelName = MakeString(env_, "modelOffNameOnly");
    napi_value cb1 = MakeFunction("cb1");
    napi_value cb2 = MakeFunction("cb2");
    napi_value sub1[2] = { modelName, cb1 };
    napi_value sub2[2] = { modelName, cb2 };
    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), 2, sub1), nullptr);
    ASSERT_NE(CallEntry(GetExport("onModelStatusChange"), 2, sub2), nullptr);
    // Only the first listener of a model registers the dispatcher bridge.
    EXPECT_EQ(State().registerCallback.load(), 1);

    napi_value result = CallEntry(GetExport("offModelStatusChange"), 1, &modelName);
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(State().unregisterCallback.load(), 1);
}

// R7B: onModelStatusChange with a valid model name but no callback (argc==1) hits the
// "missing callback" short-circuit of the argument validation.
HWTEST_F(ModelManagerNapiTest, OnModelStatusChangeOneArgRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value modelName = MakeString(env_, "modelA");
    napi_value result = CallEntry(GetExport("onModelStatusChange"), 1, &modelName);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    EXPECT_EQ(State().registerCallback.load(), 0);
}

// R7B: off with an empty-string model name passes the string conversion but fails the
// IsValidModelName check, so no subscription is touched.
HWTEST_F(ModelManagerNapiTest, OffModelStatusChangeEmptyNameRejected, TestSize.Level1)
{
    AllowSystemAppAndPermission();
    napi_value emptyName = MakeString(env_, "");
    napi_value result = CallEntry(GetExport("offModelStatusChange"), 1, &emptyName);
    EXPECT_EQ(result, nullptr);
    JsError error;
    ASSERT_TRUE(TakePendingError(env_, error));
    EXPECT_EQ(error.code, ERR_INVALID_PARAM);
    EXPECT_EQ(State().unregisterCallback.load(), 0);
}
} // namespace
} // namespace ModelManagerNapi
} // namespace ModelManagerService
} // namespace OHOS
