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

// On-device combined download-flow test against the real service
// (dcas_service) over the cloud HTTPS path. Unlike mms_download_demo it does
// not run MindSpore inference; it focuses purely on the download-control
// state machine exposed by the client SDK:
//
//   1. DownloadFlow_CheckUpdateToReady:
//      reset -> CheckUpdate(update available) -> Download -> READY ->
//      GetInstallInfo -> CheckUpdate(no update).
//   2. PauseResumeFlow_PauseDuringDownload:
//      reset -> Download -> Pause -> DOWNLOAD_PAUSED -> Resume -> READY.
//   3. CancelFlow_CancelThenRedownload:
//      reset -> Download -> Cancel -> redownload -> READY.
//   4. ControlFlow_StateContracts:
//      control APIs on a READY model keep the documented contracts and do
//      not disturb the installed state.
//
// Intermediate states (DOWNLOADING/DOWNLOAD_PAUSED) are only observable
// through the status callback: GetInstallInfo answers with
// MANAGE_E_MODEL_NOT_PRE_INSTALL and no status until the model is actually
// installed, so all waiting here is event-driven on the callback.
//
// Race tolerance: the downloadable fixture (ml_face_isface v2.1.0, ~1.4 MB)
// finishes within a few seconds, so a Pause/Cancel issued right after
// Download() may race with completion. Both outcomes are legal and each case
// asserts the contract of the branch it actually observed:
//   - Pause: DOWNLOAD_PAUSED -> Resume, or already READY -> Resume is an
//     invalid-state transition (E_INVALID_STATE).
//   - Cancel: transfer stopped (terminal non-READY event, or no further
//     events at all) -> the model must be re-downloadable, or already READY.
//
// Wi-Fi flap tolerance: a Wi-Fi drop during a wait auto-pauses an in-flight
// NETWORK_ONLY_WIFI download server-side (the client sees DOWNLOAD_PAUSED);
// the service resumes it when the Wi-Fi reconnect event arrives, and every
// download wait here also resumes explicitly, so that the wait does not
// depend on the timing of that event.
//
// Environment (same as mms_download_demo):
//   - Runs as a shell-spawned root process and borrows the "msdp" native
//     token for the DCAS_OTA_PERMISSION/DCAS_RUN_MODEL permission checks
//     (no client-side Uninstall API exists, so resetting a model to
//     "not installed" removes the install directory plus the persisted
//     status preference directly and restarts the on-demand service).

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "iremote_broker.h"
#include "iremote_stub.h"
#include "model_status_callback_stub.h"
#include "mms_client.h"
#include "model_download_info.h"
#include "mms_error_code.h"

#include "accesstoken_kit.h"
#include "token_setproc.h"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {
namespace {
constexpr int32_t E_OK_VALUE = 0;
// Cold service restart: samgr re-spawns the SA on the next IPC, but the
// first GetInstallInfo may fail for a few seconds while it initializes.
constexpr int32_t SERVICE_RESTART_WAIT_SECONDS = 90;
constexpr int32_t DOWNLOAD_TIMEOUT_SECONDS = 180;
constexpr int32_t CONTROL_SETTLE_SECONDS = 60;
constexpr int32_t POLL_INTERVAL_MS = 500;
// Grace period after killing the service process before polling it again.
constexpr int32_t SERVICE_KILL_WAIT_SECONDS = 2;
// Multiplier that folds one decimal digit into a token id while parsing.
constexpr uint64_t TOKEN_ID_BASE = 10;
const char *DEFAULT_MODEL = "ml_face_isface";
const char *SERVICE_BOX_PATH = "/data/service/el1/public/dcas_service";
const char *SERVICE_PROCESS = "dcas_service";

// ---------------------------------------------------------------------------
// Token setup: borrow a native token that holds the DCAS permissions so this
// shell-spawned test can call the service (same approach as the client SDK
// test in test/unittest/client/mms_sdk_test.cpp, which impersonates "msdp").
// ---------------------------------------------------------------------------
class MockNativeToken {
public:
    static uint64_t GetNativeTokenIdFromProcess(const std::string &process)
    {
        std::string dumpInfo;
        OHOS::Security::AccessToken::AtmToolsParamInfo info;
        info.processName = process;
        OHOS::Security::AccessToken::AccessTokenKit::DumpTokenInfo(info, dumpInfo);
        size_t pos = dumpInfo.find("\"tokenID\": ");
        if (pos == std::string::npos) {
            return 0;
        }
        pos += std::string("\"tokenID\": ").length();
        std::string numStr;
        while (pos < dumpInfo.length() && dumpInfo[pos] >= '0' && dumpInfo[pos] <= '9') {
            numStr += dumpInfo[pos];
            ++pos;
        }
        if (numStr.empty()) {
            return 0;
        }
        uint64_t tokenID = 0;
        for (char c : numStr) {
            tokenID = tokenID * TOKEN_ID_BASE + static_cast<uint64_t>(c - '0');
        }
        return tokenID;
    }

    static void Mock(const std::string &process)
    {
        uint64_t mockTokenId = GetNativeTokenIdFromProcess(process);
        if (mockTokenId == 0) {
            // Nothing found: either the process does not exist or the dump was
            // refused because this process already runs under the borrowed
            // token (mms_download_spec_flow_test.cpp may switch it first).
            printf("[flow test] token of '%s' not found, keeping the current token\n", process.c_str());
            return;
        }
        SetSelfTokenID(mockTokenId);
        printf("[flow test] using token of '%s': %llu\n", process.c_str(),
            static_cast<unsigned long long>(mockTokenId));
    }
};

class FlowTokenEnvironment : public ::testing::Environment {
public:
    void SetUp() override
    {
        MockNativeToken::Mock("msdp");
    }
};

struct FlowTokenEnvironmentRegister {
    FlowTokenEnvironmentRegister()
    {
        ::testing::AddGlobalTestEnvironment(new FlowTokenEnvironment());
    }
} g_flowTokenEnvRegister;

// One status event pushed by the service.
struct StatusEvent {
    int32_t error = 0;
    ModelStatus status = ModelStatus::UNKNOWN;
    uint8_t progress = 0;
};

// Receives every status push from the service and keeps them as an event
// log. Waiting is cursor-based: a case snapshots EventCount() before
// triggering an operation and waits for an event matching a predicate at or
// after that cursor, so history from earlier operations never matches.
//
// While waiting, the loop keeps sending a light GetInstallInfo every
// keepaliveIntervalSeconds: the on-demand SA is stopped by samgr after a
// short idle window with no IPC traffic, which would kill an in-flight
// redownload (observed: "SA stopping while deployment active").
class FlowStatusCallback : public ModelStatusCallbackStub {
public:
    explicit FlowStatusCallback(std::string keepaliveModel)
        : keepaliveModel_(std::move(keepaliveModel))
    {
    }

    ErrCode OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        StatusEvent event;
        event.error = error;
        event.status = info.GetStatus();
        event.progress = info.GetProgress();
        events_.push_back(event);
        printf("[flow test] callback: error=%d status=%d progress=%u\n", event.error,
            static_cast<int>(event.status), event.progress);
        cond_.notify_all();
        return ERR_NONE;
    }

    size_t EventCount()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return events_.size();
    }

    // Waits until an event matching pred appears at or after startIdx.
    // Returns its index, or -1 on timeout. out carries the matched event.
    int WaitForEvent(size_t startIdx, int32_t timeoutSeconds, bool (*pred)(const StatusEvent &),
                     StatusEvent &out)
    {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSeconds);
        while (std::chrono::steady_clock::now() < deadline) {
            bool matched = false;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                matched = cond_.wait_for(lock, std::chrono::seconds(keepaliveIntervalSeconds), [&] {
                    return FindMatchLocked(startIdx, pred, out);
                });
            }
            if (matched) {
                return static_cast<int>(lastMatchIdx_);
            }
            // Keepalive IPC so samgr does not idle-stop the on-demand service
            // during a long silent wait (e.g. after a cancelled download,
            // which by design produces no callback push).
            ModelDownloadInfo keepalive;
            (void)MMSClient::GetInstance().GetInstallInfo(keepaliveModel_, keepalive);
        }
        return -1;
    }

private:
    static constexpr int32_t keepaliveIntervalSeconds = 5;

    bool FindMatchLocked(size_t startIdx, bool (*pred)(const StatusEvent &), StatusEvent &out)
    {
        for (size_t i = startIdx; i < events_.size(); ++i) {
            if (pred(events_[i])) {
                out = events_[i];
                lastMatchIdx_ = i;
                return true;
            }
        }
        return false;
    }

    std::string keepaliveModel_;
    std::mutex mutex_;
    std::condition_variable cond_;
    std::vector<StatusEvent> events_;
    size_t lastMatchIdx_ = 0;
};

// Event predicates used by the cases below.
bool PredReady(const StatusEvent &event)
{
    return event.error == E_OK_VALUE && event.status == ModelStatus::READY;
}

bool PredPausedOrReady(const StatusEvent &event)
{
    return event.error == E_OK_VALUE &&
           (event.status == ModelStatus::DOWNLOAD_PAUSED || event.status == ModelStatus::READY);
}

// READY, an unexpected pause, or a settled failure (fail fast instead of
// waiting out the full timeout when the transfer already died).
bool PredPausedReadyOrError(const StatusEvent &event)
{
    if (event.error != E_OK_VALUE) {
        return true;
    }
    switch (event.status) {
        case ModelStatus::READY:
        case ModelStatus::DOWNLOAD_PAUSED:
        case ModelStatus::DOWNLOAD_FAILED:
        case ModelStatus::COPY_FAILED:
        case ModelStatus::INSTALL_FAILED:
            return true;
        default:
            return false;
    }
}

// Any settled outcome: READY, an error push, or a terminal failure status.
bool PredSettled(const StatusEvent &event)
{
    if (event.error != E_OK_VALUE) {
        return true;
    }
    switch (event.status) {
        case ModelStatus::READY:
        case ModelStatus::DOWNLOAD_FAILED:
        case ModelStatus::COPY_FAILED:
        case ModelStatus::INSTALL_FAILED:
        case ModelStatus::UNDOWNLOADED:
        case ModelStatus::DOWNLOAD_PAUSED:
            return true;
        default:
            return false;
    }
}

bool RunShell(const std::string &cmd)
{
    std::string full = cmd + " >/dev/null 2>&1";
    return system(full.c_str()) == 0;
}

// Resets the model to "not installed" and restarts the on-demand service so
// it reloads its state from disk. There is no client-side Uninstall API, so
// this removes the install directory (which also holds the staged ZIP, see
// MMS_MODEL_PACKAGE_PATH) plus the persisted status preference and kills the
// service process; samgr re-spawns it on the next IPC call.
// The chown guard restores ownership of the service data tree: a shell-spawned
// root process may have created files/dirs under the service box (a known
// environment pitfall on shared devices), which would make the download
// fail with EACCES since dcas_service (uid 6300) cannot write into
// root-owned directories.
void UninstallModelForTest(const std::string &modelName)
{
    printf("[flow test] resetting %s to not-installed state\n", modelName.c_str());
    RunShell(std::string("rm -rf ") + SERVICE_BOX_PATH + "/models/" + modelName);
    RunShell(std::string("rm -rf ") + SERVICE_BOX_PATH + "/preference_xml");
    RunShell(std::string("rm -rf ") + SERVICE_BOX_PATH + "/preference");
    RunShell(std::string("chown -R dcas_service:dcas_service ") + SERVICE_BOX_PATH + "/models");
    RunShell(std::string("for p in $(pidof ") + SERVICE_PROCESS + "); do kill $p; done");
    std::this_thread::sleep_for(std::chrono::seconds(SERVICE_KILL_WAIT_SECONDS));
}

// Waits until the restarted service answers GetInstallInfo again. Accepts
// MANAGE_E_MODEL_NOT_PRE_INSTALL as "service is back and the model is known
// but has nothing installed".
bool WaitServiceReady(const std::string &modelName, ModelDownloadInfo &info)
{
    auto deadline = std::chrono::steady_clock::now() +
                    std::chrono::seconds(SERVICE_RESTART_WAIT_SECONDS);
    while (std::chrono::steady_clock::now() < deadline) {
        int32_t ret = MMSClient::GetInstance().GetInstallInfo(modelName, info);
        if (ret == E_OK_VALUE ||
            ret == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)) {
            printf("[flow test] service back, GetInstallInfo ret=%d status=%d\n", ret,
                static_cast<int>(info.GetStatus()));
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(POLL_INTERVAL_MS));
    }
    printf("[flow test] service did not come back within %ds\n", SERVICE_RESTART_WAIT_SECONDS);
    return false;
}

ModelDownloadInfo MakeInfo(const std::string &modelName)
{
    ModelDownloadInfo info;
    info.SetName(modelName);
    return info;
}

// Outcome of a READY-oriented wait.
enum class ReadyOutcome { READY, FAILED_EVENT, RESUMES_EXHAUSTED, TIMED_OUT };

// Waits for READY after a Download/Resume trigger, tolerating unexpected
// pauses: a Wi-Fi drop makes the service auto-pause an in-flight
// NETWORK_ONLY_WIFI download (the client sees DOWNLOAD_PAUSED); the service
// resumes it on the Wi-Fi reconnect event, and the client also Resumes here
// so that the wait does not depend on the timing of that event. Error pushes
// and terminal failure statuses fail fast. Each pause consumes one resume
// attempt; E_INVALID_STATE from Resume is accepted (the transfer may have
// been resumed concurrently on reconnect).
ReadyOutcome WaitForReadyToleratingPauses(const sptr<FlowStatusCallback> &callback, size_t startIdx,
    const ModelDownloadInfo &control, int32_t timeoutSeconds)
{
    constexpr int32_t maxResumeAttempts = 4;
    size_t waitIdx = startIdx;
    StatusEvent event;
    for (int32_t attempt = 0; attempt <= maxResumeAttempts; ++attempt) {
        int idx = callback->WaitForEvent(waitIdx, timeoutSeconds, PredPausedReadyOrError, event);
        if (idx < 0) {
            return ReadyOutcome::TIMED_OUT;
        }
        waitIdx = static_cast<size_t>(idx) + 1;
        if (event.error != E_OK_VALUE) {
            printf("[flow test] download failed, error=%d status=%d\n", event.error,
                static_cast<int>(event.status));
            return ReadyOutcome::FAILED_EVENT;
        }
        if (event.status == ModelStatus::READY) {
            return ReadyOutcome::READY;
        }
        if (event.status != ModelStatus::DOWNLOAD_PAUSED) {
            printf("[flow test] download settled in failure status=%d\n",
                static_cast<int>(event.status));
            return ReadyOutcome::FAILED_EVENT;
        }
        if (attempt == maxResumeAttempts) {
            return ReadyOutcome::RESUMES_EXHAUSTED;
        }
        int32_t ret = MMSClient::GetInstance().Resume(control);
        if (ret != E_OK_VALUE && ret != static_cast<int32_t>(MMSError::E_INVALID_STATE)) {
            printf("[flow test] resume after unexpected pause failed, ret=%d\n", ret);
            return ReadyOutcome::FAILED_EVENT;
        }
        printf("[flow test] unexpected pause (resume attempt %d, ret=%d)\n", attempt + 1, ret);
    }
    return ReadyOutcome::RESUMES_EXHAUSTED;
}
}  // namespace

class MmsDownloadFlowTest : public testing::Test {
public:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}
    void SetUp() {}
    void TearDown() {}
};

// Full happy path: reset -> CheckUpdate reports a fresh install ->
// RegisterStatusCallback -> Download -> READY -> GetInstallInfo carries the
// installed version/path -> UnregisterStatusCallback -> CheckUpdate reports
// no further update.
HWTEST_F(MmsDownloadFlowTest, DownloadFlow_CheckUpdateToReady, TestSize.Level1)
{
    const std::string modelName = DEFAULT_MODEL;

    UninstallModelForTest(modelName);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(modelName, info));

    // Nothing installed yet: an update (fresh install) must be available.
    ModelDownloadInfo checkInfo = MakeInfo(modelName);
    bool isUpdateAvailable = false;
    ASSERT_EQ(MMSClient::GetInstance().CheckUpdate(checkInfo, isUpdateAvailable), E_OK_VALUE);
    EXPECT_TRUE(isUpdateAvailable);

    sptr<FlowStatusCallback> callback =
        sptr<FlowStatusCallback>::MakeSptr(std::string(DEFAULT_MODEL));
    ModelDownloadInfo regInfo = MakeInfo(modelName);
    ASSERT_EQ(MMSClient::GetInstance().RegisterStatusCallback(regInfo, callback), E_OK_VALUE);

    // Snapshot the event cursor before the trigger: the ~1.4 MB download can
    // finish before Download() returns.
    size_t cursor = callback->EventCount();
    ASSERT_EQ(MMSClient::GetInstance().Download(MakeInfo(modelName)), E_OK_VALUE);

    ASSERT_EQ(WaitForReadyToleratingPauses(callback, cursor, MakeInfo(modelName),
        DOWNLOAD_TIMEOUT_SECONDS), ReadyOutcome::READY);

    ASSERT_EQ(MMSClient::GetInstance().UnregisterStatusCallback(regInfo), E_OK_VALUE);

    ASSERT_EQ(MMSClient::GetInstance().GetInstallInfo(modelName, info), E_OK_VALUE);
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
    EXPECT_FALSE(info.GetVersion().empty());
    EXPECT_FALSE(info.GetPath().empty());
    printf("[flow test] installed version=%s path=%s\n", info.GetVersion().c_str(),
        info.GetPath().c_str());

    // Up to date now: no further update.
    isUpdateAvailable = true;
    checkInfo = MakeInfo(modelName);
    ASSERT_EQ(MMSClient::GetInstance().CheckUpdate(checkInfo, isUpdateAvailable), E_OK_VALUE);
    EXPECT_FALSE(isUpdateAvailable);
}

// Pause/Resume combination. The fixture model (~1.4 MB) may finish before the
// Pause lands, so both legal outcomes are handled:
//   - DOWNLOAD_PAUSED observed -> Resume returns E_OK -> READY.
//   - READY observed first     -> Resume on READY must be E_INVALID_STATE.
HWTEST_F(MmsDownloadFlowTest, PauseResumeFlow_PauseDuringDownload, TestSize.Level1)
{
    const std::string modelName = DEFAULT_MODEL;

    UninstallModelForTest(modelName);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(modelName, info));

    sptr<FlowStatusCallback> callback =
        sptr<FlowStatusCallback>::MakeSptr(std::string(DEFAULT_MODEL));
    ModelDownloadInfo regInfo = MakeInfo(modelName);
    ASSERT_EQ(MMSClient::GetInstance().RegisterStatusCallback(regInfo, callback), E_OK_VALUE);

    ModelDownloadInfo downloadInfo = MakeInfo(modelName);
    size_t cursor = callback->EventCount();
    ASSERT_EQ(MMSClient::GetInstance().Download(downloadInfo), E_OK_VALUE);

    // Pause right after the trigger. E_OK either way: the transfer is
    // paused, or it already finished and Pause is a documented no-op.
    ASSERT_EQ(MMSClient::GetInstance().Pause(downloadInfo), E_OK_VALUE);

    StatusEvent event;
    int pauseIdx = callback->WaitForEvent(cursor, DOWNLOAD_TIMEOUT_SECONDS, PredPausedOrReady,
        event);
    ASSERT_GE(pauseIdx, 0);

    if (event.status == ModelStatus::DOWNLOAD_PAUSED) {
        printf("[flow test] pause took effect, resuming\n");
        // The service occasionally re-pushes DOWNLOAD_PAUSED once while
        // winding down the paused transfer; resume again in that case (the
        // goal of the case is to prove the paused model can be resumed to
        // READY, however many times the pause side surfaces).
        constexpr int32_t maxResumeAttempts = 3;
        size_t waitIdx = static_cast<size_t>(pauseIdx) + 1;
        for (int32_t attempt = 0; attempt < maxResumeAttempts; ++attempt) {
            ASSERT_EQ(MMSClient::GetInstance().Resume(downloadInfo), E_OK_VALUE);
            int idx = callback->WaitForEvent(waitIdx, DOWNLOAD_TIMEOUT_SECONDS,
                PredPausedOrReady, event);
            ASSERT_GE(idx, 0);
            waitIdx = static_cast<size_t>(idx) + 1;
            if (event.status == ModelStatus::READY) {
                break;
            }
            printf("[flow test] pause re-pushed after resume, retrying (attempt %d)\n", attempt + 1);
        }
        ASSERT_EQ(event.status, ModelStatus::READY);
    } else {
        printf("[flow test] download finished before the pause landed, READY\n");
        // Contract: resuming a READY model is an invalid-state transition.
        EXPECT_EQ(MMSClient::GetInstance().Resume(downloadInfo),
            static_cast<int32_t>(MMSError::E_INVALID_STATE));
    }

    ASSERT_EQ(MMSClient::GetInstance().UnregisterStatusCallback(regInfo), E_OK_VALUE);
    ASSERT_EQ(MMSClient::GetInstance().GetInstallInfo(modelName, info), E_OK_VALUE);
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
}

// Cancel combination. Cancel right after the Download trigger may catch the
// in-flight task (E_OK, transfer stops) or miss it because the transfer
// already finished (E_TASK_NOT_FOUND, no active task). Either way the model
// must end up downloadable again:
//   - cancel took effect: no READY event arrives (or a terminal non-READY
//     event does); the redownload must reach READY.
//   - cancel missed: the READY event arrives.
HWTEST_F(MmsDownloadFlowTest, CancelFlow_CancelThenRedownload, TestSize.Level1)
{
    const std::string modelName = DEFAULT_MODEL;

    UninstallModelForTest(modelName);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(modelName, info));

    sptr<FlowStatusCallback> callback =
        sptr<FlowStatusCallback>::MakeSptr(std::string(DEFAULT_MODEL));
    ModelDownloadInfo regInfo = MakeInfo(modelName);
    ASSERT_EQ(MMSClient::GetInstance().RegisterStatusCallback(regInfo, callback), E_OK_VALUE);

    ModelDownloadInfo downloadInfo = MakeInfo(modelName);
    size_t cursor = callback->EventCount();
    ASSERT_EQ(MMSClient::GetInstance().Download(downloadInfo), E_OK_VALUE);

    int32_t cancelRet = MMSClient::GetInstance().Cancel(downloadInfo);
    printf("[flow test] Cancel ret=%d\n", cancelRet);
    EXPECT_TRUE(cancelRet == E_OK_VALUE ||
                cancelRet == static_cast<int32_t>(MMSError::E_TASK_NOT_FOUND));

    // Wait for any settled event. A cancelled transfer may also produce no
    // further pushes at all, in which case the wait times out and the
    // redownload below proves the model is still operable.
    StatusEvent event;
    int eventIdx = callback->WaitForEvent(cursor, CONTROL_SETTLE_SECONDS, PredSettled, event);
    bool reachedReady = eventIdx >= 0 && PredReady(event);
    if (!reachedReady) {
        printf("[flow test] cancel took effect (eventIdx=%d), redownloading\n", eventIdx);
        // A cancelled model must be downloadable again (fresh download or an
        // internal resume from the failed/paused terminal state).
        size_t redownloadCursor = callback->EventCount();
        ASSERT_EQ(MMSClient::GetInstance().Download(downloadInfo), E_OK_VALUE);
        ASSERT_EQ(WaitForReadyToleratingPauses(callback, redownloadCursor, downloadInfo,
            DOWNLOAD_TIMEOUT_SECONDS), ReadyOutcome::READY);
    } else {
        printf("[flow test] download finished before the cancel landed, READY\n");
    }

    ASSERT_EQ(MMSClient::GetInstance().UnregisterStatusCallback(regInfo), E_OK_VALUE);
    ASSERT_EQ(MMSClient::GetInstance().GetInstallInfo(modelName, info), E_OK_VALUE);
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
}

// Control-API contracts on a READY model: Pause is a no-op (E_OK), Resume is
// an invalid-state transition (E_INVALID_STATE), Cancel finds no active task
// (E_TASK_NOT_FOUND), and none of them disturbs the installed state.
HWTEST_F(MmsDownloadFlowTest, ControlFlow_StateContracts, TestSize.Level1)
{
    const std::string modelName = DEFAULT_MODEL;

    // Make sure the model is READY first (reuses the install if present).
    sptr<FlowStatusCallback> callback =
        sptr<FlowStatusCallback>::MakeSptr(std::string(DEFAULT_MODEL));
    ModelDownloadInfo regInfo = MakeInfo(modelName);
    ASSERT_EQ(MMSClient::GetInstance().RegisterStatusCallback(regInfo, callback), E_OK_VALUE);

    ModelDownloadInfo info;
    int32_t installRet = MMSClient::GetInstance().GetInstallInfo(modelName, info);
    if (installRet != E_OK_VALUE || info.GetStatus() != ModelStatus::READY) {
        size_t cursor = callback->EventCount();
        ASSERT_EQ(MMSClient::GetInstance().Download(MakeInfo(modelName)), E_OK_VALUE);
        ASSERT_EQ(WaitForReadyToleratingPauses(callback, cursor, MakeInfo(modelName),
            DOWNLOAD_TIMEOUT_SECONDS), ReadyOutcome::READY);
    }
    ASSERT_EQ(MMSClient::GetInstance().UnregisterStatusCallback(regInfo), E_OK_VALUE);

    ModelDownloadInfo controlInfo = MakeInfo(modelName);
    EXPECT_EQ(MMSClient::GetInstance().Pause(controlInfo), E_OK_VALUE);
    EXPECT_EQ(MMSClient::GetInstance().Resume(controlInfo),
        static_cast<int32_t>(MMSError::E_INVALID_STATE));
    EXPECT_EQ(MMSClient::GetInstance().Cancel(controlInfo),
        static_cast<int32_t>(MMSError::E_TASK_NOT_FOUND));

    // The control calls must not have disturbed the installed model.
    ASSERT_EQ(MMSClient::GetInstance().GetInstallInfo(modelName, info), E_OK_VALUE);
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
}
}  // namespace ModelManagerService
}  // namespace OHOS
