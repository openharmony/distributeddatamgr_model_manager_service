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

// Host-side unit tests for the static (Taihe/ANI) model manager layer.
// Verifies the ModelManagerAni entry -> MMSClient chain:
// - system app / permission pre-checks (202 / 201, client untouched)
// - parameter validation (401, client untouched)
// - per-entry client contract (right method called, fields passed through)
// - client error mapping to public codes (internal codes never exposed)
//
// The taihe runtime is satisfied by compiling the shipped object.cpp /
// string.cpp (both null-safe without an ANI VM) and by a test-local
// taihe::set_business_error stub, which also serves as the observation
// point for the business error code / message.
//
// ANI callback objects are stand-ins built with the taihe host factory
// (taihe::into_holder): a SHAREABLE-mode DataBlockHead with a valid
// TypeInfo (same/hash/free point at host functions) and a valid vtable
// (invoke forwards to a recording functor), so On registration
// (tobj_dup), Off matching (operator== -> same_fptr) and subscription
// dispatch (operator() -> invoke) all run in the host gtest process.

#include <gtest/gtest.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

#include "accesstoken_kit.h"
#include "common.h"
#include "mms_client.h"
#include "mms_error_code.h"
#include "ipc_skeleton.h"
#include "model_download_info.h"
#include "modelmanager_public_error.h"
#include "ohos.data.modelManager.impl.h"
#include "tokenid_kit.h"

namespace {
namespace mm = ohos::data::modelManager;
namespace NapiErr = OHOS::ModelManagerService::ModelManagerNapi;

using OHOS::Security::AccessToken::AccessTokenKit;
using OHOS::Security::AccessToken::TokenIdKit;

constexpr int32_t MMS_MANAGE_BASE = 28192768;                        // 0x01AE3000
constexpr int32_t MANAGE_E_MODEL_NO_NEW_VERSION_CODE = MMS_MANAGE_BASE + 6; // 28192774
constexpr int32_t MANAGE_E_MODEL_TYPE_NOT_FOUND_CODE = MMS_MANAGE_BASE + 3; // 28192771
constexpr int32_t MANAGE_E_MODEL_NOT_PRE_INSTALL_CODE = MMS_MANAGE_BASE + 5; // 28192773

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
    std::string lastModelId;
    std::string lastExtParam;
    uint64_t lastModelSize = 0;
    int32_t lastAuthResult = -1;

    int32_t nextError = 0;
    // Per-method error injection for ReportModelUsage (0 = fall back to nextError).
    int32_t reportUsageError = 0;
    bool updateAvailable = false;
    OHOS::ModelManagerService::ModelDownloadInfo installInfo;

    // The service-side bridge object captured by RegisterStatusCallback; used
    // to drive OnModelStatusChanged dispatch in the host process.
    OHOS::sptr<OHOS::ModelManagerService::IModelStatusCallback> registeredCallback;

    // Fields recorded by the recording callback stand-in (guarded by mutex).
    std::atomic<int> invokeCount{0};
    std::string cbName;
    std::string cbVersion;
    std::string cbPath;
    std::string cbExtParam;
    uint64_t cbModelSize = 0;
    int32_t cbStatusKey = -1;
    int32_t cbProgress = -1;
    bool cbIsEnabled = false;
    bool cbHasErrorCode = false;
    int32_t cbErrorCode = -1;

    // Business error captured by the taihe::set_business_error stub.
    bool errorSet = false;
    int32_t lastErrorCode = 0;
    std::string lastErrorMessage;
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
        state.lastModelId.clear();
        state.lastExtParam.clear();
        state.lastModelSize = 0;
        state.lastAuthResult = -1;
        state.errorSet = false;
        state.lastErrorCode = 0;
        state.lastErrorMessage.clear();
        state.cbName.clear();
        state.cbVersion.clear();
        state.cbPath.clear();
        state.cbExtParam.clear();
        state.cbModelSize = 0;
        state.cbStatusKey = -1;
        state.cbProgress = -1;
        state.cbIsEnabled = false;
        state.cbHasErrorCode = false;
        state.cbErrorCode = -1;
    }
    state.invokeCount = 0;
    state.registeredCallback = nullptr;
    state.nextError = 0;
    state.reportUsageError = 0;
    state.updateAvailable = false;
    state.installInfo = OHOS::ModelManagerService::ModelDownloadInfo();
}

void CaptureInfo(const OHOS::ModelManagerService::ModelDownloadInfo &info)
{
    auto &state = State();
    std::lock_guard<std::mutex> lock(state.mutex);
    state.lastName = info.GetName();
    state.lastVersion = info.GetVersion();
    state.lastPath = info.GetPath();
    state.lastModelId = info.GetModelId();
    state.lastExtParam = info.GetExtParam();
    state.lastModelSize = info.GetModelSize();
}

int32_t TotalClientCalls()
{
    auto &state = State();
    return state.checkUpdate.load() + state.getInstallInfo.load() + state.download.load() +
           state.downloadByAuth.load() + state.pause.load() + state.resume.load() + state.cancel.load() +
           state.registerCallback.load() + state.unregisterCallback.load();
}

int32_t LastErrorCode()
{
    auto &state = State();
    std::lock_guard<std::mutex> lock(state.mutex);
    return state.lastErrorCode;
}

// Whether the static layer actually reported a business error to the ANI
// caller (distinct from a recorded code that happens to be 0).
bool ErrorWasSet()
{
    auto &state = State();
    std::lock_guard<std::mutex> lock(state.mutex);
    return state.errorSet;
}

std::string LastErrorMessage()
{
    auto &state = State();
    std::lock_guard<std::mutex> lock(state.mutex);
    return state.lastErrorMessage;
}

// Grant system app + given permissions for the caller token.
void SetCallerPrivilege(bool isSystemApp, bool permissionGranted)
{
    OHOS::IPCSkeleton::selfTokenId_ = 42;
    TokenIdKit::isSystemApp_ = isSystemApp;
    AccessTokenKit::granted_ = permissionGranted;
}

mm::ModelInfo MakeModelInfo(const std::string &name, const std::string &version = "",
    const std::string &path = "", const std::string &modelId = "", const std::string &extParam = "",
    int64_t modelSize = -1)
{
    return mm::ModelInfo{
        taihe::string(name.c_str()),
        taihe::optional<taihe::string>(std::in_place, version.c_str()),
        taihe::optional<taihe::string>(std::in_place, path.c_str()),
        taihe::optional<int64_t>(std::in_place, modelSize),
        taihe::optional<taihe::string>(std::in_place, modelId.c_str()),
        taihe::optional<taihe::string>(std::in_place, extParam.c_str()),
    };
}

using StatusCallbackView = taihe::callback_view<void(mm::ModelStatusInfo const &)>;
using StatusCallback = taihe::callback<void(mm::ModelStatusInfo const &)>;

// A callback view with a null handle: safe to copy / drop without an ANI VM
// (tobj_dup / tobj_drop are null-safe) and accepted by the entry signatures.
// Only suitable for paths that never reach the callback bridge construction.
StatusCallbackView NullCallbackView()
{
    return StatusCallbackView(StatusCallbackView::abi_type{nullptr, nullptr});
}

// Record the dispatched ModelStatusInfo fields into the mock state.
void RecordStatusInfo(const mm::ModelStatusInfo &info)
{
    auto &state = State();
    std::lock_guard<std::mutex> lock(state.mutex);
    state.invokeCount++;
    state.cbName = info.base.modelName.c_str();
    state.cbVersion = info.base.modelVersion.has_value() ? info.base.modelVersion.value().c_str() : "";
    state.cbPath = info.base.modelPath.has_value() ? info.base.modelPath.value().c_str() : "";
    state.cbExtParam = info.base.extParam.has_value() ? info.base.extParam.value().c_str() : "";
    state.cbModelSize = info.base.modelSize.has_value()
        ? static_cast<uint64_t>(info.base.modelSize.value()) : 0;
    state.cbStatusKey = static_cast<int32_t>(info.status.get_key());
    state.cbProgress = info.progress;
    state.cbIsEnabled = info.isEnabled;
    state.cbHasErrorCode = info.errorCode.has_value();
    state.cbErrorCode = info.errorCode.value_or(-1);
}

// Host-safe recording stand-in for an ANI callback object. taihe::into_holder
// builds a SHAREABLE-mode DataBlockHead with a valid TypeInfo (same/hash/free
// are host functions) and a valid vtable (invoke calls the functor), so the
// holder can be registered, matched and dispatched in the host gtest process.
struct RecordingStatusFunctor {
    void operator()(mm::ModelStatusInfo const &info) const
    {
        RecordStatusInfo(info);
    }
};

StatusCallback MakeRecordingCallback()
{
    auto holder = taihe::into_holder<StatusCallbackView>(RecordingStatusFunctor{});
    return StatusCallback(holder);
}

// A recording stand-in that increments a caller-owned counter, so multiple
// callbacks of the same model can be told apart during fan-out assertions.
struct CountingStatusFunctor {
    std::atomic<int> *counter = nullptr;
    void operator()(mm::ModelStatusInfo const &) const
    {
        if (counter != nullptr) {
            (*counter)++;
        }
    }
};

StatusCallback MakeCountingCallback(std::atomic<int> &counter)
{
    auto holder = taihe::into_holder<StatusCallbackView>(CountingStatusFunctor{&counter});
    return StatusCallback(holder);
}
} // namespace

// Test stand-in for the ANI runtime business error setter. The real one needs an
// ani_env; this version records the public code + message so tests can assert
// both the mapping result and that no internal code leaks to callers.
namespace taihe {
void set_business_error(int32_t errCode, taihe::common_string_view msg)
{
    auto &state = State();
    std::lock_guard<std::mutex> lock(state.mutex);
    state.errorSet = true;
    state.lastErrorCode = errCode;
    state.lastErrorMessage = std::string(taihe::string_view(msg).c_str());
}
} // namespace taihe

// Definitions of the MMSClient members referenced by the static layer. The real
// SDK client is deliberately not linked; every operation is served by the mock
// state above so the ani entry -> MMSClient call path can be asserted.
namespace OHOS {
namespace ModelManagerService {

MMSClient &MMSClient::GetInstance()
{
    static MMSClient instance;
    return instance;
}

MMSClient::MMSClient() = default;
MMSClient::~MMSClient() = default;

int32_t MMSClient::CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable)
{
    auto &state = ::State();
    state.checkUpdate++;
    CaptureInfo(modelInfo);
    isUpdateAvailable = state.updateAvailable;
    return state.nextError;
}

int32_t MMSClient::GetInstallInfo(const std::string &modelName, ModelDownloadInfo &info)
{
    auto &state = ::State();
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
    auto &state = ::State();
    if (state.nextError == 0) {
        infos.push_back(state.installInfo);
    }
    return state.nextError;
}

int32_t MMSClient::CleanModel(const ModelDownloadInfo &info)
{
    auto &state = ::State();
    CaptureInfo(info);
    return state.nextError;
}

int32_t MMSClient::Download(const ModelDownloadInfo &info)
{
    auto &state = ::State();
    state.download++;
    CaptureInfo(info);
    return state.nextError;
}

int32_t MMSClient::DownloadByAuth(const ModelDownloadInfo &info, DownloadAuthResult authResult)
{
    auto &state = ::State();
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
    auto &state = ::State();
    state.pause++;
    CaptureInfo(info);
    return state.nextError;
}

int32_t MMSClient::Resume(const ModelDownloadInfo &info)
{
    auto &state = ::State();
    state.resume++;
    CaptureInfo(info);
    return state.nextError;
}

int32_t MMSClient::Cancel(const ModelDownloadInfo &info)
{
    auto &state = ::State();
    state.cancel++;
    CaptureInfo(info);
    return state.nextError;
}

int32_t MMSClient::RegisterStatusCallback(const ModelDownloadInfo &info,
    const sptr<IModelStatusCallback> &statusCallback)
{
    auto &state = ::State();
    state.registerCallback++;
    state.registeredCallback = statusCallback;
    CaptureInfo(info);
    return state.nextError;
}

int32_t MMSClient::UnregisterStatusCallback(const ModelDownloadInfo &info)
{
    auto &state = ::State();
    state.unregisterCallback++;
    CaptureInfo(info);
    return state.nextError;
}

int32_t MMSClient::ReportModelUsage(const std::string &modelName)
{
    auto &state = ::State();
    state.reportUsage++;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.lastName = modelName;
    }
    return state.reportUsageError != 0 ? state.reportUsageError : state.nextError;
}
} // namespace ModelManagerService
} // namespace OHOS

namespace {
using testing::ext::TestSize;

class ModelManagerAniTest : public testing::Test {
public:
    void SetUp() override
    {
        ResetMockState();
        SetCallerPrivilege(true, true);
    }

    void TearDown() override
    {
        // The subscription map inside impl.cpp is process-global and cannot be
        // reset from tests; make sure no subscription survives any case.
        CleanupAllSubscriptions();
        SetCallerPrivilege(false, false);
    }

    // Drain the global subscription table by granting privilege and calling Off all.
    static void CleanupAllSubscriptions()
    {
        SetCallerPrivilege(true, true);
        OHOS::ModelManagerService::ModelManagerAni::OffModelStatusChange(std::nullopt,
            std::nullopt);
    }
};

// ---------------------------------------------------------------------------
// Permission pre-checks
// ---------------------------------------------------------------------------

// Scenario: caller is not a system app. Expected: every entry fails with the
// universal 202 code and the client layer is never reached.
HWTEST_F(ModelManagerAniTest, PermissionRejectedNotSystemApp, TestSize.Level1)
{
    SetCallerPrivilege(false, true);

    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    auto info = MakeModelInfo("modelA");

    EXPECT_FALSE(Ani::CheckModelUpdateSync(info));
    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_NOT_SYSTEM_APP);

    auto status = Ani::GetInstallModelInfoSync(taihe::string_view("modelA"));
    EXPECT_EQ(std::string(status.base.modelName.c_str()), "");
    EXPECT_EQ(status.status.get_key(), mm::ModelStatus::key_t::UNKNOWN);
    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_NOT_SYSTEM_APP);

    Ani::DownloadModelSync(info);
    Ani::DownloadWithAuthorizationSync(info, mm::DownloadAuthResult(mm::DownloadAuthResult::key_t::AUTHORIZED));
    Ani::PauseDownloadSync(info);
    Ani::ResumeDownloadSync(info);
    Ani::CancelDownloadSync(info);
    Ani::ReportModelUsageSync(taihe::string_view("modelA"));
    Ani::OnModelStatusChange(taihe::string_view("modelA"), NullCallbackView());
    Ani::OffModelStatusChange(std::nullopt, std::nullopt);

    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_NOT_SYSTEM_APP);
    EXPECT_EQ(TotalClientCalls(), 0);
    EXPECT_EQ(State().reportUsage.load(), 0);
}

// Scenario: system app without the required permission. Expected: the
// permission-guarded entries fail with 201 and the client is never reached.
HWTEST_F(ModelManagerAniTest, PermissionRejectedMissingPermission, TestSize.Level1)
{
    SetCallerPrivilege(true, false);

    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    auto info = MakeModelInfo("modelB");

    EXPECT_FALSE(Ani::CheckModelUpdateSync(info));
    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_NO_PERMISSION);

    auto status = Ani::GetInstallModelInfoSync(taihe::string_view("modelB"));
    EXPECT_EQ(status.status.get_key(), mm::ModelStatus::key_t::UNKNOWN);
    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_NO_PERMISSION);

    Ani::DownloadModelSync(info);
    Ani::DownloadWithAuthorizationSync(info, mm::DownloadAuthResult(mm::DownloadAuthResult::key_t::AUTHORIZED));
    Ani::PauseDownloadSync(info);
    Ani::ResumeDownloadSync(info);
    Ani::CancelDownloadSync(info);
    Ani::ReportModelUsageSync(taihe::string_view("modelB"));

    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_NO_PERMISSION);
    EXPECT_EQ(TotalClientCalls(), 0);
    EXPECT_EQ(State().reportUsage.load(), 0);
}

// ---------------------------------------------------------------------------
// Parameter validation
// ---------------------------------------------------------------------------

// Scenario: model name empty / over 256 bytes, or optional fields over their
// limits. Expected: 401 and the client is never reached.
HWTEST_F(ModelManagerAniTest, InvalidModelNameRejected, TestSize.Level1)
{
    auto &state = State();
    const std::string tooLongName(257, 'a');
    const std::string maxName(256, 'a');

    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;

    // GetInstallModelInfoSync: empty name.
    auto status = Ani::GetInstallModelInfoSync(taihe::string_view(""));
    EXPECT_EQ(status.status.get_key(), mm::ModelStatus::key_t::UNKNOWN);
    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_INVALID_PARAM);
    // GetInstallModelInfoSync: over-long name.
    status = Ani::GetInstallModelInfoSync(taihe::string_view(tooLongName.c_str()));
    EXPECT_EQ(status.status.get_key(), mm::ModelStatus::key_t::UNKNOWN);
    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_INVALID_PARAM);
    // GetInstallModelInfoSync: 256 bytes is still valid (boundary), reaches client.
    (void)Ani::GetInstallModelInfoSync(taihe::string_view(maxName.c_str()));
    EXPECT_EQ(state.getInstallInfo.load(), 1);

    EXPECT_EQ(TotalClientCalls(), 1);
}

// Scenario: ModelInfo-based entries reject empty / over-long model name and
// over-long version (64) / path (1024) / extParam (4096) with 401.
HWTEST_F(ModelManagerAniTest, InvalidModelInfoFieldsRejected, TestSize.Level1)
{
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;

    // Empty model name.
    Ani::DownloadModelSync(MakeModelInfo(""));
    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_INVALID_PARAM);
    // Over-long model name.
    Ani::DownloadModelSync(MakeModelInfo(std::string(257, 'a')));
    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_INVALID_PARAM);
    // Over-long model version.
    Ani::DownloadModelSync(MakeModelInfo("modelC", std::string(65, 'v')));
    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_INVALID_PARAM);
    // Over-long model path.
    Ani::DownloadModelSync(MakeModelInfo("modelC", "", std::string(1025, 'p')));
    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_INVALID_PARAM);
    // Over-long extParam.
    Ani::DownloadModelSync(MakeModelInfo("modelC", "", "", "", std::string(4097, 'e')));
    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_INVALID_PARAM);

    EXPECT_EQ(TotalClientCalls(), 0);
}

// Scenario: fields at exactly their length limits (name 256 / version 64 /
// path 1024 / extParam 4096). Expected: accepted and passed through to the
// client (boundary counterpart of the rejection cases above).
HWTEST_F(ModelManagerAniTest, BoundaryLengthFieldsAccepted, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;

    Ani::DownloadModelSync(MakeModelInfo(std::string(256, 'a'), std::string(64, 'v'),
        std::string(1024, 'p'), "", std::string(4096, 'e'), 1));

    EXPECT_EQ(state.download.load(), 1);
    EXPECT_EQ(state.lastName.size(), 256);
    EXPECT_EQ(state.lastVersion.size(), 64);
    EXPECT_EQ(state.lastPath.size(), 1024);
    EXPECT_EQ(state.lastExtParam.size(), 4096);
    EXPECT_FALSE(ErrorWasSet());
}

// ---------------------------------------------------------------------------
// CheckModelUpdateSync
// ---------------------------------------------------------------------------

// Scenario: client reports an update / no update. Expected: the boolean result
// is passed through and the model name reaches CheckUpdate.
HWTEST_F(ModelManagerAniTest, CheckModelUpdateSyncPassesThroughResult, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;

    state.updateAvailable = true;
    EXPECT_TRUE(Ani::CheckModelUpdateSync(MakeModelInfo("modelUpdate")));
    EXPECT_EQ(state.checkUpdate.load(), 1);
    EXPECT_EQ(state.lastName, "modelUpdate");
    EXPECT_FALSE(ErrorWasSet());

    state.updateAvailable = false;
    EXPECT_FALSE(Ani::CheckModelUpdateSync(MakeModelInfo("modelUpdate")));
    EXPECT_EQ(state.checkUpdate.load(), 2);
    EXPECT_FALSE(ErrorWasSet());
    EXPECT_EQ(TotalClientCalls(), 2);
}

// Scenario: CheckUpdate fails with the internal "no new version" error.
// Expected: mapped public code 37002004, and neither the code nor the message
// leaks the internal MMSError value.
HWTEST_F(ModelManagerAniTest, CheckModelUpdateSyncMapsClientError, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;

    state.nextError = MANAGE_E_MODEL_NO_NEW_VERSION_CODE;
    EXPECT_FALSE(Ani::CheckModelUpdateSync(MakeModelInfo("modelUpdate")));

    EXPECT_EQ(LastErrorCode(), NapiErr::MMS_NO_NEW_VERSION);
    const std::string message = LastErrorMessage();
    EXPECT_NE(message.find("No new version available"), std::string::npos);
    EXPECT_EQ(message.find("28192774"), std::string::npos);
    EXPECT_EQ(message.find("28192"), std::string::npos);
    EXPECT_EQ(state.checkUpdate.load(), 1);
}

// ---------------------------------------------------------------------------
// GetInstallModelInfoSync
// ---------------------------------------------------------------------------

// Scenario: installed model info is returned. Expected: every ModelDownloadInfo
// field maps onto the corresponding ModelStatusInfo field.
HWTEST_F(ModelManagerAniTest, GetInstallModelInfoSyncMapsFields, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;

    state.installInfo.SetName("modelInstalled")
        .SetVersion("1.0.0")
        .SetPath("/data/service/el1/public/mms_service/models/modelInstalled")
        .SetModelSize(1024)
        .SetStatus(OHOS::ModelManagerService::ModelStatus::READY)
        .SetIsEnabled(true);
    state.installInfo.SetExtParam("k=v");

    auto status = Ani::GetInstallModelInfoSync(taihe::string_view("modelInstalled"));

    EXPECT_EQ(state.getInstallInfo.load(), 1);
    EXPECT_EQ(state.lastName, "modelInstalled");
    EXPECT_EQ(std::string(status.base.modelName.c_str()), "modelInstalled");
    ASSERT_TRUE(status.base.modelVersion.has_value());
    EXPECT_EQ(std::string(status.base.modelVersion.value().c_str()), "1.0.0");
    ASSERT_TRUE(status.base.modelPath.has_value());
    EXPECT_EQ(std::string(status.base.modelPath.value().c_str()),
        "/data/service/el1/public/mms_service/models/modelInstalled");
    ASSERT_TRUE(status.base.modelSize.has_value());
    EXPECT_EQ(status.base.modelSize.value(), 1024);
    ASSERT_TRUE(status.base.extParam.has_value());
    EXPECT_EQ(std::string(status.base.extParam.value().c_str()), "k=v");
    EXPECT_EQ(status.status.get_key(), mm::ModelStatus::key_t::READY);
    EXPECT_EQ(status.progress, 0);
    EXPECT_TRUE(status.isEnabled);
    EXPECT_FALSE(status.errorCode.has_value());
}

// Scenario: GetInstallInfo fails. Expected: a neutral empty status (empty model
// name, UNKNOWN status) plus the mapped public error.
HWTEST_F(ModelManagerAniTest, GetInstallModelInfoSyncClientErrorReturnsEmptyStatus, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;

    state.nextError = MANAGE_E_MODEL_NO_NEW_VERSION_CODE;
    auto status = Ani::GetInstallModelInfoSync(taihe::string_view("modelInstalled"));

    EXPECT_EQ(state.getInstallInfo.load(), 1);
    EXPECT_EQ(std::string(status.base.modelName.c_str()), "");
    EXPECT_EQ(status.status.get_key(), mm::ModelStatus::key_t::UNKNOWN);
    EXPECT_FALSE(status.isEnabled);
    EXPECT_EQ(LastErrorCode(), NapiErr::MMS_NO_NEW_VERSION);
}

// ---------------------------------------------------------------------------
// Download family: client contract and field pass-through
// ---------------------------------------------------------------------------

// Scenario: DownloadModelSync with every optional field set. Expected: the six
// fields are forwarded to MMSClient::Download unchanged.
HWTEST_F(ModelManagerAniTest, DownloadModelSyncPassesAllFields, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;

    Ani::DownloadModelSync(MakeModelInfo("modelDl", "2.0.0", "/models/modelDl", "modelDl_id", "ext=1", 4096));

    EXPECT_EQ(state.download.load(), 1);
    EXPECT_EQ(TotalClientCalls(), 1);
    EXPECT_EQ(state.lastName, "modelDl");
    EXPECT_EQ(state.lastVersion, "2.0.0");
    EXPECT_EQ(state.lastPath, "/models/modelDl");
    EXPECT_EQ(state.lastModelId, "modelDl_id");
    EXPECT_EQ(state.lastExtParam, "ext=1");
    EXPECT_EQ(state.lastModelSize, 4096);
    EXPECT_FALSE(ErrorWasSet());
}

// Scenario: DownloadWithAuthorizationSync. Expected: the auth decision is
// forwarded to MMSClient::DownloadByAuth with the model fields.
HWTEST_F(ModelManagerAniTest, DownloadWithAuthorizationSyncPassesAuthResult, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;

    Ani::DownloadWithAuthorizationSync(MakeModelInfo("modelAuth"),
        mm::DownloadAuthResult(mm::DownloadAuthResult::key_t::AUTHORIZED));
    EXPECT_EQ(state.downloadByAuth.load(), 1);
    EXPECT_EQ(state.lastAuthResult, 1);
    EXPECT_EQ(state.lastName, "modelAuth");

    Ani::DownloadWithAuthorizationSync(MakeModelInfo("modelAuth"),
        mm::DownloadAuthResult(mm::DownloadAuthResult::key_t::DENIED));
    EXPECT_EQ(state.downloadByAuth.load(), 2);
    EXPECT_EQ(state.lastAuthResult, 0);
    EXPECT_EQ(TotalClientCalls(), 2);
}

// Scenario: Pause / Resume / Cancel. Expected: each entry calls exactly the
// matching MMSClient method with the model name.
HWTEST_F(ModelManagerAniTest, PauseResumeCancelCallMatchingClientMethods, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    auto info = MakeModelInfo("modelCtl");

    Ani::PauseDownloadSync(info);
    EXPECT_EQ(state.pause.load(), 1);
    EXPECT_EQ(state.lastName, "modelCtl");

    Ani::ResumeDownloadSync(info);
    EXPECT_EQ(state.resume.load(), 1);

    Ani::CancelDownloadSync(info);
    EXPECT_EQ(state.cancel.load(), 1);

    EXPECT_EQ(state.download.load(), 0);
    EXPECT_EQ(state.checkUpdate.load(), 0);
    EXPECT_EQ(TotalClientCalls(), 3);
}

// Scenario: Download fails with an internal service error. Expected: the
// download entry maps it to the public code without leaking the internal value.
HWTEST_F(ModelManagerAniTest, DownloadModelSyncMapsClientError, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;

    state.nextError = MANAGE_E_MODEL_NO_NEW_VERSION_CODE;
    Ani::DownloadModelSync(MakeModelInfo("modelDl"));

    EXPECT_EQ(state.download.load(), 1);
    EXPECT_EQ(LastErrorCode(), NapiErr::MMS_NO_NEW_VERSION);
    EXPECT_EQ(LastErrorMessage().find("28192774"), std::string::npos);
}

// ---------------------------------------------------------------------------
// ReportModelUsageSync
// ---------------------------------------------------------------------------

// Scenario: reportModelUsage with a valid model name. Expected: the name is
// forwarded to MMSClient::ReportModelUsage and no business error is set.
HWTEST_F(ModelManagerAniTest, ReportModelUsageSyncPassesModelName, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;

    Ani::ReportModelUsageSync(taihe::string_view("modelUsage"));

    EXPECT_EQ(state.reportUsage.load(), 1);
    EXPECT_EQ(state.lastName, "modelUsage");
    EXPECT_FALSE(ErrorWasSet());
    EXPECT_EQ(TotalClientCalls(), 0);
}

// Scenario: reportModelUsage with an empty / over-long model name. Expected:
// 401 and the client is never reached; the 256-byte boundary is accepted.
HWTEST_F(ModelManagerAniTest, ReportModelUsageSyncInvalidNameRejected, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;

    Ani::ReportModelUsageSync(taihe::string_view(""));
    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_INVALID_PARAM);
    EXPECT_EQ(state.reportUsage.load(), 0);

    const std::string tooLongName(257, 'a');
    Ani::ReportModelUsageSync(taihe::string_view(tooLongName.c_str()));
    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_INVALID_PARAM);
    EXPECT_EQ(state.reportUsage.load(), 0);

    // Boundary counterpart: 256 bytes is valid and reaches the client.
    // The error stub is sticky within a test, so clear the flags set by the
    // two rejected calls above before asserting on the accepted call.
    const std::string maxName(256, 'a');
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.errorSet = false;
        state.lastErrorCode = 0;
        state.lastErrorMessage.clear();
    }
    Ani::ReportModelUsageSync(taihe::string_view(maxName.c_str()));
    EXPECT_EQ(state.reportUsage.load(), 1);
    EXPECT_FALSE(ErrorWasSet());
}

// Scenario: MMSClient::ReportModelUsage fails with an internal service error
// (injected through the per-method reportUsageError field). Expected: the
// mapped public code is set without leaking the internal MMSError value.
HWTEST_F(ModelManagerAniTest, ReportModelUsageSyncMapsClientError, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;

    state.reportUsageError = MANAGE_E_MODEL_NO_NEW_VERSION_CODE;
    Ani::ReportModelUsageSync(taihe::string_view("modelUsage"));

    EXPECT_EQ(state.reportUsage.load(), 1);
    EXPECT_EQ(LastErrorCode(), NapiErr::MMS_NO_NEW_VERSION);
    const std::string message = LastErrorMessage();
    EXPECT_EQ(message.find("28192774"), std::string::npos);
    EXPECT_EQ(message.find("28192"), std::string::npos);
}

// ---------------------------------------------------------------------------
// On / Off model status change
// ---------------------------------------------------------------------------

// Scenario: On registers the bridge via MMSClient::RegisterStatusCallback and
// Off all removes it via UnregisterStatusCallback.
HWTEST_F(ModelManagerAniTest, OnModelStatusChangeRegistersAndOffAllRemoves, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    auto cb = MakeRecordingCallback();

    Ani::OnModelStatusChange(taihe::string_view("modelOnA"), cb);
    EXPECT_EQ(state.registerCallback.load(), 1);
    EXPECT_EQ(state.lastName, "modelOnA");
    EXPECT_FALSE(ErrorWasSet());
    EXPECT_EQ(state.invokeCount.load(), 0);

    Ani::OffModelStatusChange(std::nullopt, std::nullopt);
    EXPECT_EQ(state.unregisterCallback.load(), 1);
    EXPECT_EQ(state.lastName, "modelOnA");
}

// Scenario: UnregisterStatusCallback fails while removing a subscription.
// Expected: the subscription is still dropped from the table and the mapped
// public error is reported to the caller (off no longer swallows the failure).
HWTEST_F(ModelManagerAniTest, OffAllToleratesUnregisterFailure, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    auto cb = MakeRecordingCallback();

    Ani::OnModelStatusChange(taihe::string_view("modelOnF"), cb);
    EXPECT_EQ(state.registerCallback.load(), 1);

    state.nextError = MANAGE_E_MODEL_NO_NEW_VERSION_CODE;
    Ani::OffModelStatusChange(std::nullopt, std::nullopt);
    EXPECT_EQ(state.unregisterCallback.load(), 1);
    EXPECT_TRUE(ErrorWasSet());
    EXPECT_EQ(LastErrorCode(), NapiErr::MMS_NO_NEW_VERSION);

    // A second Off all finds an empty table and does not call the client again.
    state.nextError = 0;
    Ani::OffModelStatusChange(std::nullopt, std::nullopt);
    EXPECT_EQ(state.unregisterCallback.load(), 1);
}

// Scenario: On with an empty / over-long model name. Expected: 401 and no
// registration.
HWTEST_F(ModelManagerAniTest, OnModelStatusChangeInvalidNameRejected, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    auto cb = MakeRecordingCallback();

    Ani::OnModelStatusChange(taihe::string_view(""), cb);
    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_INVALID_PARAM);

    const std::string tooLongName(257, 'a');
    Ani::OnModelStatusChange(taihe::string_view(tooLongName.c_str()), cb);
    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_INVALID_PARAM);

    EXPECT_EQ(state.registerCallback.load(), 0);
    EXPECT_EQ(TotalClientCalls(), 0);
}

// Scenario: RegisterStatusCallback fails. Expected: the mapped public error is
// set and the failed subscription never enters the table, so a later Off all
// does not call UnregisterStatusCallback.
HWTEST_F(ModelManagerAniTest, OnModelStatusChangeClientErrorKeepsTableEmpty, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    auto cb = MakeRecordingCallback();

    state.nextError = MANAGE_E_MODEL_NO_NEW_VERSION_CODE;
    Ani::OnModelStatusChange(taihe::string_view("modelOnB"), cb);
    EXPECT_EQ(state.registerCallback.load(), 1);
    EXPECT_EQ(LastErrorCode(), NapiErr::MMS_NO_NEW_VERSION);
    EXPECT_EQ(LastErrorMessage().find("28192774"), std::string::npos);

    state.nextError = 0;
    Ani::OffModelStatusChange(std::nullopt, std::nullopt);
    EXPECT_EQ(state.unregisterCallback.load(), 0);
}

// Scenario: Off with a specific model name and callback removes only the
// subscription whose callback identity matches (Matches equal branch); a
// different callback does not remove anything (Matches unequal branch).
HWTEST_F(ModelManagerAniTest, OffModelStatusChangeRemovesOnlyTargetModel, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;

    auto cbC = MakeRecordingCallback();
    Ani::OnModelStatusChange(taihe::string_view("modelOnC"), cbC);
    auto cbD = MakeRecordingCallback();
    Ani::OnModelStatusChange(taihe::string_view("modelOnD"), cbD);
    EXPECT_EQ(state.registerCallback.load(), 2);

    taihe::string nameC("modelOnC");
    auto cbOther = MakeRecordingCallback();

    // Different callback identity: nothing is removed, client not called.
    state.unregisterCallback = 0;
    Ani::OffModelStatusChange(taihe::optional_view<taihe::string>(&nameC),
        taihe::optional_view<StatusCallback>(&cbOther));
    EXPECT_EQ(state.unregisterCallback.load(), 0);

    // Matching callback identity: only that subscription is removed.
    state.lastName.clear();
    Ani::OffModelStatusChange(taihe::optional_view<taihe::string>(&nameC),
        taihe::optional_view<StatusCallback>(&cbC));
    EXPECT_EQ(state.unregisterCallback.load(), 1);
    EXPECT_EQ(state.lastName, "modelOnC");

    // The other model is still subscribed: a second Off for it unregisters,
    // while a repeated Off for the removed model is a no-op.
    state.unregisterCallback = 0;
    taihe::string other("modelOnD");
    Ani::OffModelStatusChange(taihe::optional_view<taihe::string>(&other), std::nullopt);
    EXPECT_EQ(state.unregisterCallback.load(), 1);

    state.unregisterCallback = 0;
    Ani::OffModelStatusChange(taihe::optional_view<taihe::string>(&nameC), std::nullopt);
    EXPECT_EQ(state.unregisterCallback.load(), 0);

    Ani::OffModelStatusChange(std::nullopt, std::nullopt);
    EXPECT_EQ(state.unregisterCallback.load(), 0);
}

// Scenario: Off with an invalid model name is rejected with 401 and does not
// touch the subscriptions.
HWTEST_F(ModelManagerAniTest, OffModelStatusChangeInvalidNameRejected, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    auto cb = MakeRecordingCallback();

    Ani::OnModelStatusChange(taihe::string_view("modelOnE"), cb);
    EXPECT_EQ(state.registerCallback.load(), 1);

    taihe::string bad("");
    Ani::OffModelStatusChange(taihe::optional_view<taihe::string>(&bad), std::nullopt);
    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_INVALID_PARAM);
    EXPECT_EQ(state.unregisterCallback.load(), 0);

    CleanupAllSubscriptions();
    EXPECT_EQ(state.unregisterCallback.load(), 1);
}

// Scenario: Off names a model this process never subscribed to. Expected: the service
// is asked whether the model is registered; an unregistered model is rejected with the
// public "model not found" code and nothing is unregistered.
HWTEST_F(ModelManagerAniTest, OffModelStatusChangeUnregisteredModelRejected, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;

    state.nextError = MANAGE_E_MODEL_TYPE_NOT_FOUND_CODE;
    taihe::string name("no_such_model");
    Ani::OffModelStatusChange(taihe::optional_view<taihe::string>(&name), std::nullopt);
    EXPECT_TRUE(ErrorWasSet());
    EXPECT_EQ(LastErrorCode(), NapiErr::MMS_MODEL_NOT_FOUND);
    EXPECT_EQ(state.getInstallInfo.load(), 1);
    EXPECT_EQ(state.unregisterCallback.load(), 0);
}

// Scenario: the model is registered but not installed yet. Expected: Off without a
// subscription of this process stays a no-op.
HWTEST_F(ModelManagerAniTest, OffModelStatusChangeRegisteredModelWithoutSubscriptionNoOp, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;

    state.nextError = MANAGE_E_MODEL_NOT_PRE_INSTALL_CODE;
    taihe::string name("registered_not_installed");
    Ani::OffModelStatusChange(taihe::optional_view<taihe::string>(&name), std::nullopt);
    EXPECT_FALSE(ErrorWasSet());
    EXPECT_EQ(state.getInstallInfo.load(), 1);
    EXPECT_EQ(state.unregisterCallback.load(), 0);
}

// Scenario: the service reports a model status change with an internal error.
// Expected: the bridge forwards the status to the registered ANI callback with
// every ModelStatusInfo field mapped and the error mapped to its public code.
HWTEST_F(ModelManagerAniTest, OnModelStatusChangedDispatchesFieldsAndMapsErrorCode, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    auto cb = MakeRecordingCallback();

    Ani::OnModelStatusChange(taihe::string_view("modelDisp"), cb);
    ASSERT_NE(state.registeredCallback.GetRefPtr(), nullptr);

    OHOS::ModelManagerService::ModelDownloadInfo info;
    info.SetName("modelDisp")
        .SetVersion("3.1.0")
        .SetPath("/models/modelDisp")
        .SetModelSize(2048)
        .SetStatus(OHOS::ModelManagerService::ModelStatus::DOWNLOADING)
        .SetIsEnabled(false)
        .SetExtParam("k=v");

    int32_t ret = state.registeredCallback->OnModelStatusChanged(MANAGE_E_MODEL_NO_NEW_VERSION_CODE, info);

    EXPECT_EQ(ret, static_cast<int32_t>(OHOS::ModelManagerService::MMSError::E_OK));
    EXPECT_EQ(state.invokeCount.load(), 1);
    EXPECT_EQ(state.cbName, "modelDisp");
    EXPECT_EQ(state.cbVersion, "3.1.0");
    EXPECT_EQ(state.cbPath, "/models/modelDisp");
    EXPECT_EQ(state.cbExtParam, "k=v");
    EXPECT_EQ(state.cbModelSize, 2048);
    EXPECT_EQ(state.cbStatusKey, 3); // mm::ModelStatus::key_t::DOWNLOADING
    EXPECT_EQ(state.cbProgress, 0);
    EXPECT_FALSE(state.cbIsEnabled);
    ASSERT_TRUE(state.cbHasErrorCode);
    EXPECT_EQ(state.cbErrorCode, NapiErr::MMS_NO_NEW_VERSION);
}

// Scenario: the install fails because the device is out of disk space.
// Expected: the event carries the public "No disk space" code (37003005), not
// the generic internal/model-processing code.
HWTEST_F(ModelManagerAniTest, OnModelStatusChangedDiskFullMapsToNoDiskSpace, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    auto cb = MakeRecordingCallback();

    Ani::OnModelStatusChange(taihe::string_view("modelDiskFull"), cb);
    ASSERT_NE(state.registeredCallback.GetRefPtr(), nullptr);

    OHOS::ModelManagerService::ModelDownloadInfo info;
    info.SetName("modelDiskFull")
        .SetStatus(OHOS::ModelManagerService::ModelStatus::INSTALL_FAILED);

    int32_t ret = state.registeredCallback->OnModelStatusChanged(
        static_cast<int32_t>(OHOS::ModelManagerService::MMSError::E_NO_DISK_SPACE), info);

    EXPECT_EQ(ret, static_cast<int32_t>(OHOS::ModelManagerService::MMSError::E_OK));
    EXPECT_EQ(state.invokeCount.load(), 1);
    ASSERT_TRUE(state.cbHasErrorCode);
    EXPECT_EQ(state.cbErrorCode, NapiErr::MMS_NO_DISK_SPACE);
    EXPECT_NE(state.cbErrorCode, NapiErr::MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_NE(state.cbErrorCode, NapiErr::MMS_MODEL_PROCESS_ERROR);
}

// Scenario: a model larger than 4GB (modelSize is int64 in ModelInfo /
// ModelStatusInfo). Expected: the size survives both the sync query and the
// status-callback dispatch without 32-bit truncation.
HWTEST_F(ModelManagerAniTest, ModelSizeBeyond4GBNotTruncated, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    const uint64_t hugeSize = 5ULL * 1024ULL * 1024ULL * 1024ULL; // 5GiB = 5368709120

    // Input direction: MakeModelInfo carries an int64 modelSize to the client.
    Ani::DownloadModelSync(MakeModelInfo("modelBig", "1.0", "/models/modelBig", "", "",
        static_cast<int64_t>(hugeSize)));
    EXPECT_EQ(state.lastModelSize, hugeSize);
    EXPECT_FALSE(ErrorWasSet());

    // Query direction: GetInstallModelInfoSync reports the full 64-bit value.
    state.installInfo.SetName("modelBig").SetModelSize(hugeSize)
        .SetStatus(OHOS::ModelManagerService::ModelStatus::READY);
    auto status = Ani::GetInstallModelInfoSync(taihe::string_view("modelBig"));
    ASSERT_TRUE(status.base.modelSize.has_value());
    EXPECT_EQ(status.base.modelSize.value(), static_cast<int64_t>(hugeSize));
    // Regression guard: a uint32 truncation would yield 5GiB mod 2^32 = 1073741824.
    EXPECT_NE(status.base.modelSize.value(), static_cast<int64_t>(1073741824));

    // Callback dispatch direction: the registered ANI callback reads it back.
    ResetMockState();
    auto cb = MakeRecordingCallback();
    Ani::OnModelStatusChange(taihe::string_view("modelBig"), cb);
    ASSERT_NE(state.registeredCallback.GetRefPtr(), nullptr);
    OHOS::ModelManagerService::ModelDownloadInfo info;
    info.SetName("modelBig").SetModelSize(hugeSize)
        .SetStatus(OHOS::ModelManagerService::ModelStatus::DOWNLOADING);
    int32_t ret = state.registeredCallback->OnModelStatusChanged(0, info);
    EXPECT_EQ(ret, static_cast<int32_t>(OHOS::ModelManagerService::MMSError::E_OK));
    EXPECT_EQ(state.cbModelSize, hugeSize);
}

// Scenario: the service reports a negative progress marker (no terminal error).
// Expected: the dispatch succeeds and the ModelStatusInfo carries no errorCode.
HWTEST_F(ModelManagerAniTest, OnModelStatusChangedNegativeErrorOmitsErrorCode, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    auto cb = MakeRecordingCallback();

    Ani::OnModelStatusChange(taihe::string_view("modelDisp"), cb);
    ASSERT_NE(state.registeredCallback.GetRefPtr(), nullptr);

    OHOS::ModelManagerService::ModelDownloadInfo info;
    info.SetName("modelDisp").SetStatus(OHOS::ModelManagerService::ModelStatus::DOWNLOADING);

    int32_t ret = state.registeredCallback->OnModelStatusChanged(-1, info);

    EXPECT_EQ(ret, static_cast<int32_t>(OHOS::ModelManagerService::MMSError::E_OK));
    EXPECT_EQ(state.invokeCount.load(), 1);
    EXPECT_EQ(state.cbStatusKey, 3);
    EXPECT_FALSE(state.cbHasErrorCode);
    EXPECT_EQ(state.cbErrorCode, -1);
}

// M1 regression: when RegisterStatusCallback fails, OnModelStatusChange must
// return without leaking the bridge allocation and without leaving residue in
// the subscription table; a clean re-subscribe of the same model must succeed
// and the fresh bridge must dispatch to the ANI callback.
HWTEST_F(ModelManagerAniTest, RegisterFailureAllowsCleanResubscribe, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    auto cb = MakeRecordingCallback();

    // First registration fails on the SA side.
    state.nextError = MANAGE_E_MODEL_NO_NEW_VERSION_CODE;
    Ani::OnModelStatusChange(taihe::string_view("modelRegFail"), cb);
    EXPECT_EQ(state.registerCallback.load(), 1);
    EXPECT_EQ(LastErrorCode(), NapiErr::MMS_NO_NEW_VERSION);

    // No residue: once the SA error is gone, re-subscribing the same model
    // with the same callback succeeds from a clean table.
    state.nextError = 0;
    state.registeredCallback = nullptr;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.errorSet = false;
        state.lastErrorCode = 0;
        state.lastErrorMessage.clear();
    }
    Ani::OnModelStatusChange(taihe::string_view("modelRegFail"), cb);
    EXPECT_EQ(state.registerCallback.load(), 2);
    EXPECT_FALSE(ErrorWasSet());
    ASSERT_NE(state.registeredCallback.GetRefPtr(), nullptr);

    // The fresh bridge dispatches synchronously to the ANI callback.
    OHOS::ModelManagerService::ModelDownloadInfo info;
    info.SetName("modelRegFail").SetStatus(OHOS::ModelManagerService::ModelStatus::DOWNLOADING);
    int32_t ret = state.registeredCallback->OnModelStatusChanged(0, info);
    EXPECT_EQ(ret, static_cast<int32_t>(OHOS::ModelManagerService::MMSError::E_OK));
    EXPECT_EQ(state.invokeCount.load(), 1);
    EXPECT_EQ(state.cbName, "modelRegFail");

    // Off all triggers exactly one SA unregister for the live subscription.
    Ani::OffModelStatusChange(std::nullopt, std::nullopt);
    EXPECT_EQ(state.unregisterCallback.load(), 1);
    EXPECT_EQ(state.lastName, "modelRegFail");
}

// M2 (ANI) regression: after Off removes the subscription (collected in-lock,
// UnregisterBridge issued out-of-lock), a later dispatch through the
// still-referenced bridge is silently dropped instead of invoking the removed
// callback.
HWTEST_F(ModelManagerAniTest, OffSilencesSubsequentDispatch, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    auto cb = MakeRecordingCallback();
    taihe::string name("modelOffSilent");

    Ani::OnModelStatusChange(taihe::string_view("modelOffSilent"), cb);
    ASSERT_NE(state.registeredCallback.GetRefPtr(), nullptr);

    OHOS::ModelManagerService::ModelDownloadInfo info;
    info.SetName("modelOffSilent").SetStatus(OHOS::ModelManagerService::ModelStatus::DOWNLOADING);

    // Pre-condition: dispatch reaches the subscribed callback.
    int32_t ret = state.registeredCallback->OnModelStatusChanged(0, info);
    EXPECT_EQ(ret, static_cast<int32_t>(OHOS::ModelManagerService::MMSError::E_OK));
    EXPECT_EQ(state.invokeCount.load(), 1);

    // Off by model: exactly one SA unregister.
    Ani::OffModelStatusChange(taihe::optional_view<taihe::string>(&name), std::nullopt);
    EXPECT_EQ(state.unregisterCallback.load(), 1);
    EXPECT_EQ(state.lastName, "modelOffSilent");

    // Post-condition: the removed callback is no longer invoked.
    state.invokeCount = 0;
    ret = state.registeredCallback->OnModelStatusChanged(0, info);
    EXPECT_EQ(ret, static_cast<int32_t>(OHOS::ModelManagerService::MMSError::E_OK));
    EXPECT_EQ(state.invokeCount.load(), 0);
}

// F-1 regression: On with the same callback twice for one model registers the
// dispatcher once and dispatches the event to the callback only once.
HWTEST_F(ModelManagerAniTest, DuplicateOnSameCallbackRegistersOnce, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    auto cb = MakeRecordingCallback();

    Ani::OnModelStatusChange(taihe::string_view("modelDupAni"), cb);
    Ani::OnModelStatusChange(taihe::string_view("modelDupAni"), cb);
    EXPECT_EQ(state.registerCallback.load(), 1);

    ASSERT_NE(state.registeredCallback.GetRefPtr(), nullptr);
    OHOS::ModelManagerService::ModelDownloadInfo info;
    info.SetName("modelDupAni").SetStatus(OHOS::ModelManagerService::ModelStatus::DOWNLOADING);
    EXPECT_EQ(state.registeredCallback->OnModelStatusChanged(0, info),
        static_cast<int32_t>(OHOS::ModelManagerService::MMSError::E_OK));
    EXPECT_EQ(state.invokeCount.load(), 1);

    Ani::OffModelStatusChange(std::nullopt, std::nullopt);
    EXPECT_EQ(state.unregisterCallback.load(), 1);
}

// OTA permission is required for off: a system app without the permission gets
// 201 and the client is never reached.
HWTEST_F(ModelManagerAniTest, OffWithoutPermissionSets201, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    auto cb = MakeRecordingCallback();

    Ani::OnModelStatusChange(taihe::string_view("modelOffPerm"), cb);
    EXPECT_EQ(state.registerCallback.load(), 1);

    SetCallerPrivilege(true, false);
    Ani::OffModelStatusChange(std::nullopt, std::nullopt);
    EXPECT_EQ(LastErrorCode(), NapiErr::ERR_NO_PERMISSION);
    EXPECT_EQ(state.unregisterCallback.load(), 0);

    // Restore privilege so the subscription can be drained within this case.
    SetCallerPrivilege(true, true);
    Ani::OffModelStatusChange(std::nullopt, std::nullopt);
    EXPECT_EQ(state.unregisterCallback.load(), 1);
}

// F-1 regression: two distinct callbacks subscribed to the same model both
// receive a single dispatched event (one dispatcher registration, fan-out 2).
HWTEST_F(ModelManagerAniTest, TwoCallbacksSameModelBothReceive, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    auto cb1 = MakeRecordingCallback();
    auto cb2 = MakeRecordingCallback();

    Ani::OnModelStatusChange(taihe::string_view("modelTwo"), cb1);
    Ani::OnModelStatusChange(taihe::string_view("modelTwo"), cb2);
    EXPECT_EQ(state.registerCallback.load(), 1);

    ASSERT_NE(state.registeredCallback.GetRefPtr(), nullptr);
    OHOS::ModelManagerService::ModelDownloadInfo info;
    info.SetName("modelTwo").SetStatus(OHOS::ModelManagerService::ModelStatus::DOWNLOADING);
    EXPECT_EQ(state.registeredCallback->OnModelStatusChanged(0, info),
        static_cast<int32_t>(OHOS::ModelManagerService::MMSError::E_OK));
    EXPECT_EQ(state.invokeCount.load(), 2);

    Ani::OffModelStatusChange(std::nullopt, std::nullopt);
    EXPECT_EQ(state.unregisterCallback.load(), 1);
}

// F-1 regression: off with one callback removes only that subscription; the
// other callback of the same model keeps receiving events, and the removed one
// does not.
HWTEST_F(ModelManagerAniTest, OffOneCallbackKeepsOtherSubscribed, TestSize.Level1)
{
    auto &state = State();
    namespace Ani = OHOS::ModelManagerService::ModelManagerAni;
    std::atomic<int> count1{0};
    std::atomic<int> count2{0};
    auto cb1 = MakeCountingCallback(count1);
    auto cb2 = MakeCountingCallback(count2);

    Ani::OnModelStatusChange(taihe::string_view("modelIso"), cb1);
    Ani::OnModelStatusChange(taihe::string_view("modelIso"), cb2);
    EXPECT_EQ(state.registerCallback.load(), 1);
    ASSERT_NE(state.registeredCallback.GetRefPtr(), nullptr);

    taihe::string name("modelIso");
    Ani::OffModelStatusChange(taihe::optional_view<taihe::string>(&name),
        taihe::optional_view<StatusCallback>(&cb1));
    // Removing one of two callbacks must not unregister the bridge.
    EXPECT_EQ(state.unregisterCallback.load(), 0);

    OHOS::ModelManagerService::ModelDownloadInfo info;
    info.SetName("modelIso").SetStatus(OHOS::ModelManagerService::ModelStatus::DOWNLOADING);
    EXPECT_EQ(state.registeredCallback->OnModelStatusChanged(0, info),
        static_cast<int32_t>(OHOS::ModelManagerService::MMSError::E_OK));
    EXPECT_EQ(count1.load(), 0);
    EXPECT_EQ(count2.load(), 1);

    // Removing the last callback unregisters the bridge exactly once.
    Ani::OffModelStatusChange(taihe::optional_view<taihe::string>(&name),
        taihe::optional_view<StatusCallback>(&cb2));
    EXPECT_EQ(state.unregisterCallback.load(), 1);
}
} // namespace
