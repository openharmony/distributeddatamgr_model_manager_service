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
// On-device acceptance flows of the three model-manager changes against the
// real service (dcas_service): task admission/order (A), cloud config
// persistence (B) and breakpoint resume (C). Companion of
// mms_download_flow_test.cpp and built into the same executable; it shares
// that file's environment (root shell process borrowing the "msdp" token,
// on-demand service kept alive with GetInstallInfo polls).

// Case names carry the change they belong to and the acceptance criterion
// they exercise, e.g. C_Retrigger_... is AC-1.3 of the resume change.

// Two groups of cases:
//  1. runnable with whatever the cloud repository currently lists (one
//     downloadable model is enough);
//  2. cases that need cloud content which the repository may not carry yet
//     (several distinct models, a second version of a model, a broken
//     entry). They are selected through environment variables and skip with
//     a "parked: ..." message when the content is missing.

// Environment variables (all optional):
//   MMS_FLOW_MODELS=m1,m2,...          distinct cloud models (HTTPS packages,
//                                      preferably >= 5 MB each)
//   MMS_FLOW_BROKEN_MODEL=<name>       a listed model whose package cannot be
//                                      fetched (A AC-2.2)
//   MMS_FLOW_CLOUD_BROKEN=1            the cloud list is illegal JSON right now
//                                      (B AC-1.3)
//   MMS_FLOW_UPDATE_PHASE=1|2          two-phase update case (B AC-2.2,
//                                      C AC-2.1/2.2); phase 1 runs with v1
//                                      installed, phase 2 after the cloud
//                                      offers v2 (a higher version inside
//                                      the installed major version)
//   MMS_FLOW_UPDATE_MODEL=<name>       the model with several cloud versions
//                                      (default for the two-phase case: the
//                                      default model); also selects the
//                                      three B_Update_* cases that run with
//                                      no model installed
//   MMS_FLOW_BAD_CHECKSUM_MODEL=<name> a listed model whose checksum entry is
//                                      wrong (C EB-5)
//   MMS_FLOW_NO_CHECKSUM_MODEL=<name>  a listed model whose version descriptor
//                                      has no checksum (integrity gate)

// Wi-Fi is the only network of the device, so "non-Wi-Fi" is produced by
// taking wlan0 down; the WLAN auto-download switch is read from the
// settings database because the service gates the automatic resume on
// it. A Wi-Fi loss that interrupts a running transfer is simulated as an
// access point going away instead (see StallCloud): taking wlan0 down
// makes the transfer fail within a second, earlier than the service
// handles the Wi-Fi event, which is not what an access point loss looks
// like to the service.

// The sandbox criterion (C AC-1.4) has two parts. The discretionary part
// (the install list and its backup are unreadable for the shell user) is
// asserted everywhere. The SELinux part needs an enforcing kernel, the
// SELinux policy of the service in the image and this test running in an
// unprivileged domain; it skips with the unmet condition otherwise.

// The in-flight state of the concurrency cases (A AC-1.1/1.2) is observed
// through the growth of the part files of the service: the package endpoint
// of the repository delivers a fresh package as a chunked transfer, so the
// adapter has no length to derive progress from and a fresh download sends
// no DOWNLOADING push before its end. Whether the DOWNLOADING state is also
// visible in the callbacks is checked by its own case, which skips when the
// cloud reports no progress.

// The API of the model repository also throttles its callers (HTTP 429) for
// tens of minutes; the cases of change A end a download refused that way at
// once and skip with the unmet condition.

#include "mms_download_spec_flow_test.h"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {
namespace {
using namespace SpecFlow;

// ===========================================================================
// Steps of the test cases below. A step that prepares the device or the
// service reports its outcome and the test case keeps the fatal check; a
// step that only evaluates an observation keeps the non-fatal expectations.
// ===========================================================================

// Preparation shared by the cases that watch one model through its own
// callback: the model is reset, the service is up, the callback is registered
// and a fresh download is requested (logged under `label`). Returns false
// when a step did not succeed.
bool StartFreshDownload(const std::string &model, const char *label, ModelDownloadInfo &info,
    CallbackGuard &guard)
{
    ResetModel(model);
    if (!WaitServiceReady(model, info) || !RegisterFor(guard, model)) {
        return false;
    }
    return ErrorOf(label, MMSClient::GetInstance().Download(MakeInfo(model))) == E_OK_VALUE;
}

// Logs the WLAN auto-download switch of the device; true when it is on.
bool LogWlanSwitch()
{
    const std::string wlanSwitch = QueryWlanSwitch();
    printf("[flow-spec] wlan_auto_download_switch=%s\n", wlanSwitch.c_str());
    return wlanSwitch == "1";
}

// The pushes of one model: READY exactly once and a progress that never
// falls back (a restart of the transfer would show as a fallback).
void CheckSingleReadyAndRisingProgress(const std::vector<SpecEvent> &events, const std::string &model)
{
    size_t readyCount = 0;
    uint8_t lastProgress = 0;
    for (const SpecEvent &item : events) {
        if (item.name != model) {
            continue;
        }
        if (item.status == ModelStatus::READY) {
            ++readyCount;
        }
        if (item.status == ModelStatus::DOWNLOADING) {
            EXPECT_GE(item.progress, lastProgress) << "progress went backwards: a restart happened";
            lastProgress = item.progress;
        }
    }
    EXPECT_EQ(readyCount, 1u);
    printf("[flow-spec] events=%u lastProgress=%u\n", static_cast<unsigned>(events.size()),
        static_cast<unsigned>(lastProgress));
}

// Number of DOWNLOADING pushes of the model below its completion in the
// events, logged for the fresh-download probe of the callback case.
size_t LogProgressPushes(const std::vector<SpecEvent> &events, const std::string &model)
{
    const size_t pushes = ProgressPushes(events, model);
    printf("[flow-spec] fresh download of %s: %u DOWNLOADING push(es) below 100%%\n", model.c_str(),
        static_cast<unsigned>(pushes));
    return pushes;
}

// Index of the first event with a terminal status, -1 when there is none.
int FirstSettledIndex(const std::vector<SpecEvent> &events)
{
    for (size_t i = 0; i < events.size(); ++i) {
        if (IsTerminalStatus(events[i].status)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// Index of the first DOWNLOADING push of the model reported below its
// completion, -1 when there is none.
int DownloadingIndex(const std::vector<SpecEvent> &events, const std::string &model)
{
    for (size_t i = 0; i < events.size(); ++i) {
        if (events[i].name == model && events[i].status == ModelStatus::DOWNLOADING &&
            events[i].progress < COMPLETE_PROGRESS) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// Every model reported DOWNLOADING below its completion before the first
// model settled: the transfers ran at the same time.
void CheckDownloadingBeforeSettled(const std::vector<SpecEvent> &events, const std::vector<std::string> &models,
    int firstSettled)
{
    for (const std::string &model : models) {
        const int downloadingIdx = DownloadingIndex(events, model);
        EXPECT_GE(downloadingIdx, 0) << model << " never reported DOWNLOADING";
        EXPECT_LT(downloadingIdx, firstSettled) << model << " reported DOWNLOADING only after a model settled";
    }
}

// The two waiting tasks (the ones after the in-flight limit) are submitted in
// reverse lexicographic order: a backfill that follows the model name instead
// of the acceptance order then starts them the wrong way round.
void OrderWaitingTasksReverse(std::vector<std::string> &models)
{
    if (models[FIRST_WAITING_INDEX] < models[SECOND_WAITING_INDEX]) {
        std::swap(models[FIRST_WAITING_INDEX], models[SECOND_WAITING_INDEX]);
    }
}

// Every model of the five-task case finished, and the models admitted
// directly grew their part files before the first one finished.
void CheckDirectAdmission(const std::vector<std::string> &models, const FlightObservation &observation)
{
    for (size_t i = 0; i < models.size(); ++i) {
        EXPECT_GE(observation.finishedMs[i], 0) << models[i] << " did not finish";
    }
    for (size_t i = 0; i < IN_FLIGHT_LIMIT && i < models.size(); ++i) {
        EXPECT_GE(observation.firstGrowthMs[i], 0) << models[i] << " never transferred";
        EXPECT_LT(observation.firstGrowthMs[i], observation.firstFinishedMs) << models[i] <<
            " was not admitted directly";
    }
}

// The waiting tasks got their part files only after a slot became free, and
// in acceptance order.
void CheckBackfillOrder(const std::vector<std::string> &models, const FlightObservation &observation)
{
    for (size_t i = IN_FLIGHT_LIMIT; i < models.size(); ++i) {
        EXPECT_GE(observation.firstPartMs[i], 0) << models[i] << " never started";
        EXPECT_GE(observation.firstPartMs[i], observation.firstFinishedMs) << models[i] <<
            " started before a slot became free";
        if (i > IN_FLIGHT_LIMIT) {
            EXPECT_GE(observation.firstPartMs[i], observation.firstPartMs[i - 1]) << models[i] <<
                " overtook the waiting queue";
            // Equal sample times would leave the order undecided: the case
            // does not count as passed then.
            EXPECT_GT(observation.firstPartMs[i], observation.firstPartMs[i - 1]) << models[i - 1] << " and " <<
                models[i] << " started within one sample of " << PART_SAMPLE_MS <<
                " ms; the backfill order is not separable in this run";
        }
    }
}

// The first backfill uses a slot that a finished transfer freed: at least
// one of the directly admitted transfers had finished when the fourth task
// started, and not all three, so the number of transfers in flight went
// back towards the limit while the others were still running. An
// implementation without admission starts the waiting tasks before any
// transfer has finished.
void CheckBackfillUsedFreedSlot(const FlightObservation &observation)
{
    size_t finishedBeforeBackfill = 0;
    for (size_t i = 0; i < IN_FLIGHT_LIMIT; ++i) {
        if (observation.finishedMs[i] >= 0 && observation.finishedMs[i] <= observation.firstPartMs[IN_FLIGHT_LIMIT]) {
            ++finishedBeforeBackfill;
        }
    }
    printf("[flow-spec] transfers finished when the first waiting task started: %zu of %zu (in flight then: %zu)\n",
        finishedBeforeBackfill, IN_FLIGHT_LIMIT, IN_FLIGHT_LIMIT - finishedBeforeBackfill + 1);
    EXPECT_GE(finishedBeforeBackfill, 1u) << "a waiting task started before any transfer had finished";
    EXPECT_LT(finishedBeforeBackfill, IN_FLIGHT_LIMIT) <<
        "the waiting tasks were not started before all three transfers had finished";
}

// The models of the route-failure case: the broken route first, then the
// listed models other than the broken one: two that have to survive the
// failure and two waiting tasks whose backfill order can be observed.
std::vector<std::string> RouteFailureModels(const std::string &broken, const std::vector<std::string> &listed)
{
    std::vector<std::string> models = { broken };
    for (const std::string &model : listed) {
        if (model != broken && models.size() < FIVE_TASK_MODEL_COUNT) {
            models.push_back(model);
        }
    }
    return models;
}

// Milliseconds passed since `start`.
long long MillisSince(const std::chrono::steady_clock::time_point &start)
{
    return static_cast<long long>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
}

// Logs when the waiting tasks got their part files and checks that they
// started only after the failure and in acceptance order.
void CheckWaitingTasksAfterFailure(const SizeMonitor &first, const SizeMonitor &second, long long failureMs,
    const std::vector<std::string> &models)
{
    printf("[flow-spec] failure seen at %lld ms; waiting part files first seen at %lld ms and %lld ms\n", failureMs,
        first.FirstSeenMs(), second.FirstSeenMs());
    EXPECT_GE(first.FirstSeenMs(), failureMs - BACKFILL_TOLERANCE_MS) << models[FIRST_WAITING_INDEX] <<
        " started before the failure";
    EXPECT_GE(second.FirstSeenMs(), failureMs - BACKFILL_TOLERANCE_MS) << models[SECOND_WAITING_INDEX] <<
        " started before the failure";
    EXPECT_LE(first.FirstSeenMs(), second.FirstSeenMs()) << models[SECOND_WAITING_INDEX] << " was started before " <<
        models[FIRST_WAITING_INDEX];
}

// Waits until every model after the first one (the broken route) reports
// READY; false when one of them did not in time.
bool WaitOthersReady(CallbackGuard &guard, const std::vector<std::string> &models)
{
    for (size_t i = 1; i < models.size(); ++i) {
        SpecEvent event;
        const int readyIdx = guard.cb->Wait(0, DOWNLOAD_TIMEOUT_SECONDS, HasStatus(models[i], ModelStatus::READY),
            event);
        if (readyIdx < 0) {
            printf("[flow-spec] %s did not reach READY\n", models[i].c_str());
            return false;
        }
    }
    return true;
}

// Starts the monitor when the part file existed at the failure.
void StartWhenFileExists(SizeMonitor &monitor, long long size)
{
    if (size >= 0) {
        monitor.Start();
    }
}

// The surviving transfer kept its progress: its part file never got smaller
// than it was when the other transfer failed.
void ExpectProgressKept(const SizeMonitor &monitor, long long sizeAtFailure, const std::string &model,
    const std::string &broken)
{
    if (sizeAtFailure >= 0) {
        EXPECT_GE(monitor.Min(), sizeAtFailure) << model << " lost progress when " << broken << " failed";
    }
}

// Name of the model with two cloud versions (MMS_FLOW_UPDATE_MODEL); the
// default model when it is not set.
std::string UpdateModel()
{
    const std::string value = GetEnv("MMS_FLOW_UPDATE_MODEL");
    return value.empty() ? std::string(DEFAULT_MODEL) : value;
}

// The installation after the update: READY with the version of the completed
// transfer, which is the one CheckUpdate reported.
void ExpectInstalledAtUpdatedVersion(const ModelDownloadInfo &info, const std::string &installed,
    const ModelDownloadInfo &checkInfo, const SpecEvent &ready)
{
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
    EXPECT_NE(info.GetVersion(), installed);
    EXPECT_EQ(info.GetVersion(), ready.version);
    // The installed version is the one CheckUpdate reported.
    EXPECT_FALSE(checkInfo.GetVersion().empty());
    EXPECT_EQ(info.GetVersion(), checkInfo.GetVersion());
}

// Nothing reaches the parked task while the access point is away: no status
// push and no data.
void ExpectTaskParkedWhileOffline(SpecCallback &cb, int pausedIdx, const std::string &part, long long parkedSize)
{
    KeepAliveWait(QUIET_WINDOW_SECONDS);
    EXPECT_EQ(cb.Count(), static_cast<size_t>(pausedIdx) + 1) << "a status was pushed while the network was lost";
    EXPECT_EQ(FileSize(part), parkedSize) << "data arrived while the network was lost";
}

// Logs the status of the model as the business sees it while it is parked.
void LogStatusWhilePaused(const std::string &model, ModelDownloadInfo &info)
{
    (void)ErrorOf("GetInstallInfo (paused)", MMSClient::GetInstance().GetInstallInfo(model, info));
    printf("[flow-spec] status while paused: %d (DOWNLOAD_PAUSED=%d)\n", static_cast<int>(info.GetStatus()),
        static_cast<int>(ModelStatus::DOWNLOAD_PAUSED));
}

// Samples the part file while the service resumes the task by itself and
// waits for READY. Returns the index of the READY event, -1 when it did not
// come in time.
int WatchAutomaticResume(SpecCallback &cb, const std::string &model, int from, SizeMonitor &monitor)
{
    SpecEvent event;
    monitor.Start();
    const int readyIdx = cb.Wait(static_cast<size_t>(from) + 1, DOWNLOAD_TIMEOUT_SECONDS,
        HasStatus(model, ModelStatus::READY), event);
    monitor.Stop();
    printf("[flow-spec] part size while resuming: min=%lld max=%lld samples=%lld\n", monitor.Min(), monitor.Max(),
        monitor.Samples());
    return readyIdx;
}

// The part file was sampled while the download resumed and never got smaller
// than at the interruption: the transfer continued from the stored offset.
void ExpectResumedFromBreakpoint(const SizeMonitor &monitor, long long parkedSize)
{
    EXPECT_GT(monitor.Samples(), 0) << "the part file was not sampled while resuming";
    EXPECT_GE(monitor.Min(), parkedSize) << "the part file was truncated instead of resumed";
}

// The part file was seen while the resumed download ran and never got
// smaller than at the parking: the transfer continued from the stored offset
// instead of starting over.
void ExpectContinuedFromParkedSize(const PartSampler &sampler, long long parkedSize)
{
    long long smallest = -1;
    for (const PartSample &sample : sampler.Samples()) {
        for (long long size : sample.sizes) {
            // The part file is gone once the package is complete.
            if (size > 0 && (smallest < 0 || size < smallest)) {
                smallest = size;
            }
        }
    }
    printf("[flow-spec] smallest part size while resuming=%lld (parked at %lld)\n", smallest, parkedSize);
    EXPECT_GE(smallest, 0) << "the part file was not seen while the download resumed";
    EXPECT_GE(smallest, parkedSize) <<
        "the resumed download started over instead of continuing from the breakpoint";
}

// The business resumes the parked task through the given entry ("Resume" or a
// repeated "Download"). Returns the number of events seen when the request
// was made; the sampler runs from the request on.
size_t ResumeParkedTaskExplicitly(CallbackGuard &guard, const std::string &model, const std::string &entry,
    PartSampler &sampler)
{
    // The business resumes the parked task. Its progress continues from the
    // stored offset: the part file is never cut back.
    const size_t cursor = guard.cb->Count();
    sampler.Start();
    const bool viaDownload = entry == "Download";
    printf("[flow-spec] explicit entry=%s\n", entry.c_str());
    const ModelDownloadInfo request = MakeInfo(model);
    int32_t ret = E_OK_VALUE;
    if (viaDownload) {
        ret = ErrorOf(entry + " (parked)", MMSClient::GetInstance().Download(request));
    } else {
        ret = ErrorOf(entry + " (parked)", MMSClient::GetInstance().Resume(request));
    }
    EXPECT_TRUE(ret == E_OK_VALUE || (!viaDownload && ret == static_cast<int32_t>(MMSError::E_INVALID_STATE))) <<
        entry << " ret=" << ret;
    SpecEvent event;
    const int resumedIdx = guard.cb->Wait(cursor, QUIET_WINDOW_SECONDS, HasStatus(model, ModelStatus::DOWNLOADING),
        event);
    EXPECT_GE(resumedIdx, 0) << "the explicit " << entry << " did not restart the parked download";
    return cursor;
}

// Labels of the installed model files, of the install list and of its
// backup, for the record.
void LogSandboxLabels(const std::string &path, const std::string &backup)
{
    const std::string labels = Capture("ls -lZd " + path + " " + path + "*/ ; ls -lZ " + path + "*/ ; ls -lZ " +
        InstallListPath() + " " + backup);
    printf("[flow-spec] sandbox labels:\n%s", labels.c_str());
}

// Removes a file when it goes out of scope (the control file of the sandbox
// case).
class UnlinkGuard {
public:
    explicit UnlinkGuard(std::string path) : path_(std::move(path)) {}

    ~UnlinkGuard()
    {
        unlink(path_.c_str());
    }

private:
    std::string path_;
};

// Regular files below the directory.
std::vector<std::string> ModelFilesUnder(const std::string &path)
{
    std::vector<std::string> files;
    std::istringstream stream(Capture("find " + path + " -type f"));
    std::string file;
    while (std::getline(stream, file)) {
        file = Trim(file);
        if (!file.empty()) {
            files.push_back(file);
        }
    }
    return files;
}

// Logs which model files the unprivileged reader could open.
void LogModelFileAccess(const std::vector<std::string> &modelFiles, const std::vector<int> &modelErrors)
{
    size_t readable = 0;
    for (size_t i = 0; i < modelFiles.size(); ++i) {
        printf("[flow-spec] model file %s: %s\n", modelFiles[i].c_str(),
            modelErrors[i] == 0 ? "readable" : strerror(modelErrors[i]));
        readable += modelErrors[i] == 0 ? 1 : 0;
    }
    printf("[flow-spec] observation: %zu of %zu model files are readable for the shell user under the discretionary "
           "rules; they are protected by SELinux alone (see C_Sandbox_SelinuxUnprivilegedReadRejected)\n",
        readable, modelFiles.size());
}

}  // namespace

class MmsDownloadSpecFlowTest : public testing::Test {
public:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}
    void SetUp() {}
    void TearDown() {}
};

// ===========================================================================
// Change A: task admission and ordering
// ===========================================================================

// A AC-1.3 (single-model part): a download submitted while no task of the
// model exists is admitted at once and goes in flight without any further
// business call.
HWTEST_F(MmsDownloadSpecFlowTest, A_Admission_IdleModelGoesInFlight, TestSize.Level1)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ResetModel(model);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));

    ASSERT_EQ(ErrorOf("Download", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);

    // No further call from here on: the model has to reach READY by itself.
    // A DOWNLOADING push is not required: the adapter only pushes it when
    // the percentage changes, which a small package on a fast link may skip
    // entirely. That the task went in flight right after the admission is
    // taken from the service log ("Starting download for model: <name>"
    // without an intermediate business call).
    SpecEvent readyEvent;
    const ReadyEnd readyEnd = WaitReady(guard, model, readyEvent);
    if (readyEnd == ReadyEnd::CLOUD_REFUSED) {
        GTEST_SKIP() << CloudRefusalMessage(readyEvent, false);
    }
    ASSERT_EQ(readyEnd, ReadyEnd::READY) << readyEvent.name;

    size_t downloadingPushes = 0;
    for (const SpecEvent &item : guard.cb->Snapshot()) {
        if (item.name == model && item.status == ModelStatus::DOWNLOADING) {
            ++downloadingPushes;
        }
    }
    // The first push of the download reports DOWNLOADING, and nothing that
    // looks like a parked task is pushed before READY: the task went in
    // flight directly and was not picked up again by a later event.
    bool first = true;
    bool reachedReady = false;
    for (const SpecEvent &item : guard.cb->Snapshot()) {
        if (item.name != model || reachedReady) {
            continue;
        }
        if (first) {
            EXPECT_EQ(item.status, ModelStatus::DOWNLOADING) << "the first push of the download is not DOWNLOADING";
            first = false;
        }
        EXPECT_NE(item.status, ModelStatus::DOWNLOAD_PAUSED) << "the task was parked before it started";
        EXPECT_NE(item.status, ModelStatus::UNDOWNLOADED) << "the task was moved back to pending before it started";
        if (item.status == ModelStatus::READY) {
            reachedReady = true;
        }
    }
    printf("[flow-spec] DOWNLOADING pushes seen=%u (informational)\n", static_cast<unsigned>(downloadingPushes));
    ASSERT_EQ(ErrorOf("GetInstallInfo", MMSClient::GetInstance().GetInstallInfo(model, info)), E_OK_VALUE);
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
}

// A AC-2.3 (in-flight part): submitting the same model again while it is
// downloading is accepted idempotently: E_OK, no restart (the progress
// pushes never fall back), one READY.
HWTEST_F(MmsDownloadSpecFlowTest, A_Idempotent_ResubmitWhileInFlight, TestSize.Level1)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ResetModel(model);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));

    ASSERT_EQ(ErrorOf("Download#1", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);

    // The repeated requests are issued once the transfer has written data. A
    // restart would then show as the part file getting smaller than it was at
    // the repeated request. The progress pushes cannot show it on this cloud:
    // a fresh download is reported once, at its end.
    const auto resubmitDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(RESUBMIT_WAIT_SECONDS);
    while (FileSize(PartPath(model)) < RESUBMIT_PART_BYTES && std::chrono::steady_clock::now() < resubmitDeadline &&
           guard.cb->Count() == 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    const long long sizeAtResubmit = FileSize(PartPath(model));
    SizeMonitor afterResubmit(PartPath(model));
    afterResubmit.Start();
    EXPECT_EQ(ErrorOf("Download#2", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);
    EXPECT_EQ(ErrorOf("Download#3", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);

    SpecEvent readyEvent;
    const ReadyEnd readyEnd = WaitReady(guard, model, readyEvent);
    if (readyEnd == ReadyEnd::CLOUD_REFUSED) {
        GTEST_SKIP() << CloudRefusalMessage(readyEvent, false);
    }
    ASSERT_EQ(readyEnd, ReadyEnd::READY) << readyEvent.name;
    afterResubmit.Stop();
    printf("[flow-spec] part size at the repeated request=%lld, smallest size seen afterwards=%lld (%lld samples)\n",
        sizeAtResubmit, afterResubmit.Min(), afterResubmit.Samples());
    if (sizeAtResubmit >= RESUBMIT_PART_BYTES) {
        EXPECT_GE(afterResubmit.Min(), sizeAtResubmit) << "the part file shrank after the repeated request";
    } else {
        printf("[flow-spec] the transfer had not written %lld bytes before it ended; the size check does not apply\n",
            RESUBMIT_PART_BYTES);
    }

    CheckSingleReadyAndRisingProgress(guard.cb->Snapshot(), model);
}

// A AC-2.3 (parked task) and the resume after a Wi-Fi loss. A download parked
// by a Wi-Fi loss is not resumed by the reconnect event alone while the WLAN
// auto-download switch is off; an explicit request of the business (Resume,
// or a repeated Download) then completes it, continuing from the stored
// offset (not from zero). With the
// switch on the reconnect event resumes it (change C,
// C_AutoResume_AfterNetworkRecovery_NoBusinessCall). Regression of the
// task-admission change: the repeated request was evaluated with the
// automatic-background rule only, so with the switch off it returned E_OK and
// the model stayed DOWNLOAD_PAUSED for good.

// Device limit: the loss of the access point is simulated by the Wi-Fi event
// only (see "Wi-Fi loss simulation" below the helpers: taking wlan0 down
// fails the transfer within a second instead of parking it, and the Wi-Fi
// service keeps reporting a connection while the interface is down). During
// the parked phase the service therefore still sees a Wi-Fi connection and
// answers a repeated request at once, as an explicit resume. A repeated
// request while the network is really away (it has to leave the task parked)
// is covered by the unit cases
// EntryJudge_RepeatedDownloadKeepsTaskParkedWhileNetworkMissing and
// EntryJudge_RepeatedDownloadKeepsHttpsTaskParkedWhileWifiDown.
static void RunParkedTaskExplicitRequest(const std::string &entry)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    const bool switchOn = LogWlanSwitch();
    (void)RunShell(CLOUD_STALL_RULE_DEL);  // nothing left behind by an aborted run
    CloudStallGuard stallGuard;
    ModelDownloadInfo info;
    CallbackGuard guard;
    ASSERT_TRUE(StartFreshDownload(model, "Download#1", info, guard));
    SpecEvent event;
    // The task has to be caught while it is still transferring.
    const std::string part = PartPath(model);
    int partState = WaitPartOrSettled(*guard.cb, model, part, PART_MIN_BYTES, event);
    if (partState == 0) {
        GTEST_SKIP() << "the package finished before it could be parked (needs a larger package)";
    }
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES <<
        " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);

    // The access point goes away.
    ASSERT_TRUE(stallGuard.Stall());
    ASSERT_TRUE(PublishWifiState(WIFI_STATE_DISCONNECTED));
    ASSERT_GE(guard.cb->Wait(0, QUIET_WINDOW_SECONDS, IsSettled(model), event), 0) <<
        "nothing happened after the Wi-Fi loss";
    if (event.status == ModelStatus::READY) {
        GTEST_SKIP() << "the package finished before the Wi-Fi loss took effect (needs a larger package)";
    }
    ASSERT_EQ(event.status, ModelStatus::DOWNLOAD_PAUSED) << "error=" << event.error;
    const long long parkedSize = FileSize(part);
    printf("[flow-spec] parked, part size=%lld\n", parkedSize);
    ASSERT_GE(parkedSize, 0);

    // The access point is back.
    ASSERT_TRUE(stallGuard.Release());
    ASSERT_TRUE(PublishWifiState(WIFI_STATE_CONNECTED));
    size_t cursor = guard.cb->Count();
    int resumedIdx = guard.cb->Wait(cursor, QUIET_WINDOW_SECONDS, HasStatus(model, ModelStatus::DOWNLOADING), event);
    PartSampler sampler({ model });
    if (!switchOn) {
        // Automatic resume is gated on the switch: the task stays parked.
        EXPECT_LT(resumedIdx, 0) << "the reconnect event resumed the parked task although the switch is off";
        EXPECT_EQ(FileSize(part), parkedSize);

        cursor = ResumeParkedTaskExplicitly(guard, model, entry, sampler);
    } else {
        EXPECT_GE(resumedIdx, 0) << "with the switch on the reconnect event resumes the parked task";
    }

    ASSERT_GE(guard.cb->Wait(cursor, DOWNLOAD_TIMEOUT_SECONDS, HasStatus(model, ModelStatus::READY), event), 0);
    sampler.Stop();
    if (!switchOn) {
        ExpectContinuedFromParkedSize(sampler, parkedSize);
    }
    ASSERT_EQ(ErrorOf("GetInstallInfo", MMSClient::GetInstance().GetInstallInfo(model, info)), E_OK_VALUE);
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
}

HWTEST_F(MmsDownloadSpecFlowTest, A_ParkedTask_ResumedByExplicitRequestAfterWifiRecovery, TestSize.Level1)
{
    RunParkedTaskExplicitRequest("Resume");
}

// The same scenario with the other business entry: a repeated Download for
// the parked model is an explicit request as well and restarts the parked
// download from the stored offset.
HWTEST_F(MmsDownloadSpecFlowTest, A_ParkedTask_ResumedByRepeatedDownloadAfterWifiRecovery, TestSize.Level1)
{
    RunParkedTaskExplicitRequest("Download");
}

// A AC-1.1 (state and network side): three models submitted while idle are
// in flight at the same time: their part files grow in the same sampling
// window and each of them starts before any of them finishes. The service
// sets the DOWNLOADING state when it launches a task (service log "Starting
// download for model"); whether that state is also pushed to the callbacks
// before the end of a fresh download is the subject of
// A_Concurrency_DownloadingObservableByCallbacks. Needs three distinct cloud
// models.
HWTEST_F(MmsDownloadSpecFlowTest, A_Concurrency_ThreeModelsInFlight, TestSize.Level1)
{
    std::vector<std::string> listed = SplitList(GetEnv("MMS_FLOW_MODELS"));
    if (listed.size() < 3 || !IsKnownModel(listed[0]) || !IsKnownModel(listed[1]) || !IsKnownModel(listed[2])) {
        GTEST_SKIP() << "parked: the cloud has to list >= 3 distinct HTTPS models (MMS_FLOW_MODELS), found " <<
            listed.size();
    }
    const std::vector<std::string> models(listed.begin(), listed.begin() + 3);
    ASSERT_TRUE(EnsureWifiUp());
    ResetModels(models);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(models[0], info));
    CallbackGuard guard;
    for (const std::string &model : models) {
        ASSERT_TRUE(RegisterFor(guard, model));
    }

    PartSampler sampler(models);
    sampler.Start();
    for (const std::string &model : models) {
        ASSERT_EQ(ErrorOf("Download " + model, MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);
    }
    SpecEvent readyEvent;
    const ReadyEnd readyEnd = WaitAllReady(guard, models, readyEvent);
    if (readyEnd == ReadyEnd::CLOUD_REFUSED) {
        GTEST_SKIP() << CloudRefusalMessage(readyEvent, true);
    }
    ASSERT_EQ(readyEnd, ReadyEnd::READY) << readyEvent.name;
    sampler.Stop();

    const FlightObservation observation = ObserveFlights(sampler.Samples(), models.size());
    PrintFlightObservation(models, observation);
    for (size_t i = 0; i < models.size(); ++i) {
        EXPECT_GE(observation.firstGrowthMs[i], 0) << models[i] << " never transferred";
        EXPECT_GE(observation.finishedMs[i], 0) << models[i] << " did not finish";
    }
    ASSERT_GE(observation.firstFinishedMs, 0);
    EXPECT_EQ(observation.maxInFlight, IN_FLIGHT_LIMIT) << "the models did not all transfer at the same time";
    for (size_t i = 0; i < models.size(); ++i) {
        EXPECT_LT(observation.firstGrowthMs[i], observation.firstFinishedMs) << models[i] <<
            " started only after another model finished";
    }
    for (const std::string &model : models) {
        ASSERT_EQ(ErrorOf("GetInstallInfo", MMSClient::GetInstance().GetInstallInfo(model, info)), E_OK_VALUE);
        EXPECT_EQ(info.GetStatus(), ModelStatus::READY) << model;
    }
    const std::vector<SpecEvent> events = guard.cb->Snapshot();
    for (const std::string &model : models) {
        printf("[flow-spec] DOWNLOADING pushes below 100%% seen by the client for %s: %u\n", model.c_str(),
            static_cast<unsigned>(ProgressPushes(events, model)));
    }
}

// A AC-1.1 (callback side): the DOWNLOADING state of each of three
// concurrent tasks is visible through its own status callback. The adapter
// reports progress only when the response carries a Content-Length; the
// package endpoint of the repository answers a fresh download with a chunked
// transfer, so on that cloud a fresh download carries no DOWNLOADING push
// before its end, concurrent or not. The case first establishes with one
// fresh download whether the cloud reports progress at all, and skips when
// it does not. Needs three distinct cloud models.
HWTEST_F(MmsDownloadSpecFlowTest, A_Concurrency_DownloadingObservableByCallbacks, TestSize.Level1)
{
    std::vector<std::string> listed = SplitList(GetEnv("MMS_FLOW_MODELS"));
    if (listed.size() < 3 || !IsKnownModel(listed[0]) || !IsKnownModel(listed[1]) || !IsKnownModel(listed[2])) {
        GTEST_SKIP() << "parked: the cloud has to list >= 3 distinct HTTPS models (MMS_FLOW_MODELS), found " <<
            listed.size();
    }
    const std::vector<std::string> models(listed.begin(), listed.begin() + 3);
    ASSERT_TRUE(EnsureWifiUp());

    // One fresh download: does the client see anything of the transfer?
    ResetModels({ models[0] });
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(models[0], info));
    CallbackGuard probe;
    ASSERT_TRUE(RegisterFor(probe, models[0]));
    ASSERT_EQ(ErrorOf("Download " + models[0], MMSClient::GetInstance().Download(MakeInfo(models[0]))), E_OK_VALUE);
    SpecEvent readyEvent;
    const ReadyEnd readyEnd = WaitReady(probe, models[0], readyEvent);
    if (readyEnd == ReadyEnd::CLOUD_REFUSED) {
        GTEST_SKIP() << CloudRefusalMessage(readyEvent, false);
    }
    ASSERT_EQ(readyEnd, ReadyEnd::READY) << readyEvent.name;
    const size_t probePushes = LogProgressPushes(probe.cb->Snapshot(), models[0]);
    if (probePushes == 0) {
        GTEST_SKIP() << "condition not met: the cloud delivers a fresh package without a Content-Length (chunked "
                        "transfer), the adapter reports no progress and the callback carries no DOWNLOADING state "
                        "before the end of a fresh download; needs a cloud that reports the package length";
    }

    ResetModels(models);
    ASSERT_TRUE(WaitServiceReady(models[0], info));
    CallbackGuard guard;
    for (const std::string &model : models) {
        ASSERT_TRUE(RegisterFor(guard, model));
    }
    for (const std::string &model : models) {
        ASSERT_EQ(ErrorOf("Download " + model, MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);
    }
    SpecEvent laterEvent;
    const ReadyEnd laterEnd = WaitAllReady(guard, models, laterEvent);
    if (laterEnd == ReadyEnd::CLOUD_REFUSED) {
        GTEST_SKIP() << CloudRefusalMessage(laterEvent, true);
    }
    ASSERT_EQ(laterEnd, ReadyEnd::READY) << laterEvent.name;
    std::vector<SpecEvent> events = guard.cb->Snapshot();
    const int firstSettled = FirstSettledIndex(events);
    ASSERT_GE(firstSettled, 0);
    CheckDownloadingBeforeSettled(events, models, firstSettled);
}

// A AC-1.2: five models: three in flight, two waiting; when one completes
// the head of the waiting queue starts and never more than three run at
// once. The first three requests are admitted directly and start before any
// transfer finishes; the waiting tasks get a part file only after a slot
// became free, in acceptance order. Needs five distinct cloud models.
HWTEST_F(MmsDownloadSpecFlowTest, A_Concurrency_FiveTasks_BackfillInOrder, TestSize.Level1)
{
    std::vector<std::string> listed = SplitList(GetEnv("MMS_FLOW_MODELS"));
    if (listed.size() < 5) {
        GTEST_SKIP() << "parked: the cloud has to list >= 5 distinct HTTPS models (MMS_FLOW_MODELS), found " <<
            listed.size();
    }
    std::vector<std::string> models(listed.begin(), listed.begin() + 5);
    OrderWaitingTasksReverse(models);
    for (const std::string &model : models) {
        if (!IsKnownModel(model)) {
            GTEST_SKIP() << "parked: " << model << " is not listed by the cloud";
        }
    }
    ASSERT_TRUE(EnsureWifiUp());
    ResetModels(models);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(models[0], info));
    CallbackGuard guard;
    for (const std::string &model : models) {
        ASSERT_TRUE(RegisterFor(guard, model));
    }

    PartSampler sampler(models);
    sampler.Start();
    for (const std::string &model : models) {
        ASSERT_EQ(ErrorOf("Download " + model, MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);
    }
    SpecEvent readyEvent;
    const ReadyEnd readyEnd = WaitAllReady(guard, models, readyEvent);
    if (readyEnd == ReadyEnd::CLOUD_REFUSED) {
        GTEST_SKIP() << CloudRefusalMessage(readyEvent, true);
    }
    ASSERT_EQ(readyEnd, ReadyEnd::READY) << readyEvent.name;
    sampler.Stop();

    const FlightObservation observation = ObserveFlights(sampler.Samples(), models.size());
    PrintFlightObservation(models, observation);
    ASSERT_GE(observation.firstFinishedMs, 0);
    EXPECT_LE(observation.maxInFlight, IN_FLIGHT_LIMIT);
    CheckDirectAdmission(models, observation);
    CheckBackfillOrder(models, observation);
    // The first backfill used a slot that a finished transfer freed.
    CheckBackfillUsedFreedSlot(observation);
    for (const std::string &model : models) {
        ASSERT_EQ(ErrorOf("GetInstallInfo", MMSClient::GetInstance().GetInstallInfo(model, info)), E_OK_VALUE);
        EXPECT_EQ(info.GetStatus(), ModelStatus::READY) << model;
    }
}

// A AC-2.1 and AC-2.3 (queue-full part): with three in flight and two
// waiting, a sixth model is rejected with E_NO_MORE_TASKS and never starts,
// while repeated requests for the in-flight and waiting models are accepted
// with E_OK. Needs six distinct cloud models.
HWTEST_F(MmsDownloadSpecFlowTest, A_Quota_SixthRejected_IdempotentWhenFull, TestSize.Level1)
{
    std::vector<std::string> listed = SplitList(GetEnv("MMS_FLOW_MODELS"));
    if (listed.size() < 6) {
        GTEST_SKIP() << "parked: the cloud has to list >= 6 distinct HTTPS models (MMS_FLOW_MODELS), found " <<
            listed.size();
    }
    const std::vector<std::string> models(listed.begin(), listed.begin() + 6);
    for (const std::string &model : models) {
        if (!IsKnownModel(model)) {
            GTEST_SKIP() << "parked: " << model << " is not listed by the cloud";
        }
    }
    ASSERT_TRUE(EnsureWifiUp());
    ResetModels(models);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(models[0], info));
    CallbackGuard guard;
    for (const std::string &model : models) {
        ASSERT_TRUE(RegisterFor(guard, model));
    }
    for (size_t i = 0; i < 5; ++i) {
        ASSERT_EQ(ErrorOf("Download " + models[i], MMSClient::GetInstance().Download(MakeInfo(models[i]))),
            E_OK_VALUE);
    }
    EXPECT_EQ(ErrorOf("Download " + models[5], MMSClient::GetInstance().Download(MakeInfo(models[5]))),
        static_cast<int32_t>(MMSError::E_NO_MORE_TASKS));
    EXPECT_EQ(ErrorOf("Download again " + models[0], MMSClient::GetInstance().Download(MakeInfo(models[0]))),
        E_OK_VALUE);
    EXPECT_EQ(ErrorOf("Download again " + models[3], MMSClient::GetInstance().Download(MakeInfo(models[3]))),
        E_OK_VALUE);

    std::vector<std::string> accepted(models.begin(), models.begin() + 5);
    SpecEvent readyEvent;
    const ReadyEnd readyEnd = WaitAllReady(guard, accepted, readyEvent);
    if (readyEnd == ReadyEnd::CLOUD_REFUSED) {
        GTEST_SKIP() << CloudRefusalMessage(readyEvent, true);
    }
    ASSERT_EQ(readyEnd, ReadyEnd::READY) << readyEvent.name;
    std::vector<SpecEvent> events = guard.cb->Snapshot();
    for (const SpecEvent &item : events) {
        EXPECT_NE(item.name, models[5]) << "the rejected model was queued after all";
    }

    // Once the queue has drained the model is accepted again.
    ASSERT_EQ(ErrorOf("Download " + models[5], MMSClient::GetInstance().Download(MakeInfo(models[5]))), E_OK_VALUE);
    SpecEvent laterEvent;
    const ReadyEnd laterEnd = WaitReady(guard, models[5], laterEvent);
    if (laterEnd == ReadyEnd::CLOUD_REFUSED) {
        GTEST_SKIP() << CloudRefusalMessage(laterEvent, false);
    }
    ASSERT_EQ(laterEnd, ReadyEnd::READY) << laterEvent.name;
}

// A AC-2.2: one of three concurrent downloads fails; the other two are not
// affected and the waiting task starts in its place. Needs
// MMS_FLOW_BROKEN_MODEL (a listed model whose package cannot be fetched)
// and three downloadable models in MMS_FLOW_MODELS.
HWTEST_F(MmsDownloadSpecFlowTest, A_RouteFailure_OthersContinueAndBackfill, TestSize.Level1)
{
    const std::string broken = Trim(GetEnv("MMS_FLOW_BROKEN_MODEL"));
    std::vector<std::string> listed = SplitList(GetEnv("MMS_FLOW_MODELS"));
    if (broken.empty() || listed.size() < 3) {
        GTEST_SKIP() << "parked: needs MMS_FLOW_BROKEN_MODEL and >= 3 models in MMS_FLOW_MODELS";
    }
    std::vector<std::string> models = RouteFailureModels(broken, listed);
    if (models.size() < 5) {
        GTEST_SKIP() << "parked: MMS_FLOW_MODELS must hold four models other than the broken one";
    }
    // The two waiting tasks are submitted in reverse lexicographic order (see
    // A_Concurrency_FiveTasks_BackfillInOrder).
    if (models[3] < models[4]) {
        std::swap(models[3], models[4]);
    }
    ASSERT_TRUE(EnsureWifiUp());
    ResetModels(models);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(models[1], info));
    CallbackGuard guard;
    for (const std::string &model : models) {
        ASSERT_TRUE(RegisterFor(guard, model));
    }
    // The part files tell when a transfer runs. This cloud reports a fresh
    // download with one push at its end only, so the pushes cannot show
    // whether a waiting task started before the failure.
    SizeMonitor waiting3(PartPath(models[3]));
    SizeMonitor waiting4(PartPath(models[4]));
    waiting3.Start();
    waiting4.Start();
    const auto startedAt = std::chrono::steady_clock::now();
    for (const std::string &model : models) {
        ASSERT_EQ(ErrorOf("Download " + model, MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);
    }

    SpecEvent event;
    int failedIdx = guard.cb->Wait(0, DOWNLOAD_TIMEOUT_SECONDS, HasStatus(broken, ModelStatus::DOWNLOAD_FAILED), event);
    waiting3.Stop();
    waiting4.Stop();
    const long long failureMs = MillisSince(startedAt);
    ASSERT_GE(failedIdx, 0) << "the broken route did not report DOWNLOAD_FAILED";
    EXPECT_EQ(event.error, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED));
    CheckWaitingTasksAfterFailure(waiting3, waiting4, failureMs, models);

    // The two other transfers keep their progress: their part files never get
    // smaller than they were when the failure was seen.
    const long long size1 = FileSize(PartPath(models[1]));
    const long long size2 = FileSize(PartPath(models[2]));
    SizeMonitor survivor1(PartPath(models[1]));
    SizeMonitor survivor2(PartPath(models[2]));
    StartWhenFileExists(survivor1, size1);
    StartWhenFileExists(survivor2, size2);
    ASSERT_TRUE(WaitOthersReady(guard, models)) << "a surviving transfer did not reach READY";
    survivor1.Stop();
    survivor2.Stop();
    ExpectProgressKept(survivor1, size1, models[1], broken);
    ExpectProgressKept(survivor2, size2, models[2], broken);
}

// ===========================================================================
// Change B: cloud config persistence and install information
// ===========================================================================

// B AC-1.1: without Wi-Fi neither CheckUpdate nor a service restart fetches
// the cloud list; the stored list stays byte-for-byte the same and still
// answers queries.
HWTEST_F(MmsDownloadSpecFlowTest, B_Config_NoWifi_NoFetchAndListUnchanged, TestSize.Level1)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));

    // The daily gate is evaluated before the Wi-Fi check: while the last
    // successful fetch is younger than 24 h neither trigger below reaches the
    // Wi-Fi gate. The stored fetch time is removed (with the service stopped)
    // so that both triggers find the refresh due, and the service log is
    // checked for the gate itself, not only for an unchanged list.
    ASSERT_TRUE(MakeCloudRefreshDue()) << "the stored fetch time could not be removed";
    WifiRestoreGuard wifiGuard;
    const long long log0 = LogLineCount();
    ASSERT_TRUE(WifiDown());
    KeepAliveWait(WIFI_DOWN_SETTLE_SECONDS);
    const std::string before = ReadTextFile(InstallListPath());
    printf("[flow-spec] list before restart: %s\n", before.c_str());
    ASSERT_FALSE(before.empty()) << "no stored cloud list to compare with";

    ModelDownloadInfo checkInfo = MakeInfo(model);
    bool isUpdateAvailable = true;
    EXPECT_EQ(ErrorOf("CheckUpdate (offline)", MMSClient::GetInstance().CheckUpdate(checkInfo, isUpdateAvailable)),
        E_OK_VALUE);
    EXPECT_EQ(ReadTextFile(InstallListPath()), before) << "CheckUpdate changed the list while offline";
    // The check started the service and asked for the list itself: the
    // refresh paths of both stopped at the Wi-Fi gate, and nothing was fetched.
    KeepAliveWait(2);
    const long long afterCheck = LogCountSince("Cloud config refresh skipped: Wi-Fi not connected", log0);
    EXPECT_GE(afterCheck, 1) << "the update check did not reach the Wi-Fi gate of the refresh";
    EXPECT_EQ(LogCountSince("Cloud config refresh failed: could not fetch", log0), 0) <<
        "the cloud list was requested without Wi-Fi";
    EXPECT_EQ(LogCountSince("Cloud config refresh skipped: not due", log0), 0) <<
        "the daily gate came before the Wi-Fi check";
    const long long log1 = LogLineCount();

    RestartService();
    ASSERT_TRUE(WaitServiceReady(model, info));
    KeepAliveWait(QUIET_WINDOW_SECONDS);
    EXPECT_EQ(ReadTextFile(InstallListPath()), before) << "the offline restart changed the list";
    int32_t ret = ErrorOf("GetInstallInfo (offline)", MMSClient::GetInstance().GetInstallInfo(model, info));
    EXPECT_TRUE(ret == E_OK_VALUE || ret == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL));
    // The restart alone stopped at the Wi-Fi gate as well.
    EXPECT_GE(LogCountSince("Cloud config refresh skipped: Wi-Fi not connected", log1), 1) <<
        "the service restart did not reach the Wi-Fi gate";
    EXPECT_EQ(LogCountSince("Cloud config refresh failed: could not fetch", log1), 0) <<
        "the cloud list was requested without Wi-Fi";
    EXPECT_EQ(LogCountSince("Cloud config refresh finished: support_models.json fetched and merged", log0), 0) <<
        "a cloud list was fetched and merged without Wi-Fi";

    // Restore the network for the following cases.
    ASSERT_TRUE(WifiUpAndWait());
}

// B AC-1.2: with Wi-Fi an empty install table is filled from the cloud and
// the fetched list survives a service restart.
HWTEST_F(MmsDownloadSpecFlowTest, B_Config_WifiFetch_PersistAcrossRestart, TestSize.Level1)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ResetModel(model);
    RunShell(std::string("rm -f ") + InstallListPath());
    printf("[flow-spec] list removed, restarting with Wi-Fi\n");

    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    std::string fetched;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(WIFI_RECONNECT_WAIT_SECONDS);
    while (std::chrono::steady_clock::now() < deadline) {
        fetched = ReadTextFile(InstallListPath());
        if (!fetched.empty()) {
            break;
        }
        KeepAliveWait(1);
    }
    printf("[flow-spec] fetched list: %s\n", fetched.c_str());
    ASSERT_FALSE(fetched.empty()) << "the cloud list was not written into the sandbox";
    EXPECT_NE(fetched.find(model), std::string::npos) << "the fetched list does not name the model";
    EXPECT_EQ(FileSize(InstallListPath()), static_cast<long long>(fetched.size()));

    RestartService();
    ASSERT_TRUE(WaitServiceReady(model, info));
    KeepAliveWait(QUIET_WINDOW_SECONDS);
    EXPECT_EQ(ReadTextFile(InstallListPath()), fetched) << "the list changed across the restart";
    EXPECT_EQ(ErrorOf("GetInstallInfo (not installed)", MMSClient::GetInstance().GetInstallInfo(model, info)),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL));
}

// B AC-2.1: after a READY push GetInstallInfo reports the same name, the
// installed (cloud) version and READY.
HWTEST_F(MmsDownloadSpecFlowTest, B_InstallInfo_ConsistentWithReadyPush, TestSize.Level1)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ResetModel(model);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));
    ASSERT_EQ(ErrorOf("Download", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);

    SpecEvent ready;
    ASSERT_GE(guard.cb->Wait(0, DOWNLOAD_TIMEOUT_SECONDS, HasStatus(model, ModelStatus::READY), ready), 0);
    ASSERT_EQ(ErrorOf("GetInstallInfo", MMSClient::GetInstance().GetInstallInfo(model, info)), E_OK_VALUE);
    EXPECT_EQ(info.GetName(), model);
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
    EXPECT_FALSE(ready.version.empty());
    EXPECT_EQ(info.GetVersion(), ready.version);
    EXPECT_FALSE(info.GetPath().empty());
    printf("[flow-spec] installed name=%s version=%s path=%s\n", info.GetName().c_str(),
        info.GetVersion().c_str(), info.GetPath().c_str());
    struct stat st = {};
    EXPECT_EQ(stat(info.GetPath().c_str(), &st), 0) << "the reported install path does not exist";
}

// B AC-2.3: for a listed model that is not installed GetInstallInfo returns
// MANAGE_E_MODEL_NOT_PRE_INSTALL and creates nothing.
HWTEST_F(MmsDownloadSpecFlowTest, B_InstallInfo_NotInstalled_NoEmptyEntry, TestSize.Level1)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ResetModel(model);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    const std::string listBefore = ReadTextFile(InstallListPath());

    EXPECT_EQ(ErrorOf("GetInstallInfo (not installed)", MMSClient::GetInstance().GetInstallInfo(model, info)),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL));
    EXPECT_EQ(FileSize(std::string(SERVICE_BOX_PATH) + "/models/" + model), -1) <<
        "GetInstallInfo created an install directory";
    EXPECT_EQ(ReadTextFile(InstallListPath()), listBefore) << "GetInstallInfo changed the install list";
}

// B AC-1.3: an illegal cloud list is rejected and the stored list stays as
// it was. Needs the cloud to return illegal JSON at the time of the run.
HWTEST_F(MmsDownloadSpecFlowTest, B_Config_IllegalCloudJson_Rejected, TestSize.Level1)
{
    if (GetEnv("MMS_FLOW_CLOUD_BROKEN") != "1") {
        GTEST_SKIP() << "parked: the cloud has to return an illegal list (set MMS_FLOW_CLOUD_BROKEN=1 then)";
    }
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ModelDownloadInfo info;
    // The stored fetch time is removed first (with the service stopped):
    // otherwise the daily gate returns before the fetch and the case would
    // pass without the cloud having been asked.
    ASSERT_TRUE(MakeCloudRefreshDue()) << "the stored fetch time could not be removed";
    const std::string before = ReadTextFile(InstallListPath());
    ASSERT_FALSE(before.empty());
    const long long log0 = LogLineCount();

    RestartService();
    ASSERT_TRUE(WaitServiceReady(model, info));
    ModelDownloadInfo checkInfo = MakeInfo(model);
    bool isUpdateAvailable = true;
    (void)ErrorOf("CheckUpdate (broken cloud)", MMSClient::GetInstance().CheckUpdate(checkInfo, isUpdateAvailable));
    KeepAliveWait(QUIET_WINDOW_SECONDS);
    EXPECT_EQ(ReadTextFile(InstallListPath()), before) << "the illegal cloud list was written";
    // The cloud was asked during the window and its answer was rejected; an
    // illegal list is never merged.
    EXPECT_GE(LogCountSince("Cloud config refresh failed: support_models.json fetched but is invalid JSON", log0), 1) <<
        "the illegal list was not fetched, or it was not rejected";
    EXPECT_EQ(LogCountSince("Cloud config refresh finished: support_models.json fetched and merged", log0), 0) <<
        "a list was merged although the cloud serves an illegal list";
    EXPECT_EQ(ErrorOf("GetInstallInfo", MMSClient::GetInstance().GetInstallInfo(model, info)),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL));
}

// B AC-2.2: an installed v1 is updated to the cloud's v2 and GetInstallInfo
// reports v2/READY. Phase 1 installs v1; phase 2 runs once the cloud offers
// v2.
HWTEST_F(MmsDownloadSpecFlowTest, B_Update_InstalledVersionFollowsCloud, TestSize.Level1)
{
    const std::string phase = Trim(GetEnv("MMS_FLOW_UPDATE_PHASE"));
    if (phase.empty()) {
        GTEST_SKIP() << "parked: needs a model with two cloud versions (run with MMS_FLOW_UPDATE_PHASE=1, publish "
                      "v2, then MMS_FLOW_UPDATE_PHASE=2)";
    }
    const std::string model = UpdateModel();
    ASSERT_TRUE(EnsureWifiUp());
    ModelDownloadInfo info;
    if (phase == "1") {
        ResetModel(model);
    }
    ASSERT_TRUE(WaitServiceReady(model, info));
    if (phase != "1") {
        // "Installed at an older version" is established here, before the
        // callback is registered (the service is restarted for it).
        ASSERT_TRUE(EstablishInstalledAtOlderVersion(model, OlderVersionForUpdate()));
        ASSERT_TRUE(WaitServiceReady(model, info));
    }
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));

    if (phase == "1") {
        ASSERT_EQ(ErrorOf("Download (v1)", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);
        SpecEvent ready;
        ASSERT_GE(guard.cb->Wait(0, DOWNLOAD_TIMEOUT_SECONDS, HasStatus(model, ModelStatus::READY), ready), 0);
        ASSERT_EQ(ErrorOf("GetInstallInfo (v1)", MMSClient::GetInstance().GetInstallInfo(model, info)), E_OK_VALUE);
        printf("[flow-spec] phase 1 installed version=%s\n", info.GetVersion().c_str());
        return;
    }
    ASSERT_TRUE(WaitServiceReady(model, info));
    ASSERT_EQ(ErrorOf("GetInstallInfo (before update)", MMSClient::GetInstance().GetInstallInfo(model, info)),
        E_OK_VALUE);
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY) << "the model is not installed at READY before the update";
    const std::string installed = info.GetVersion();
    EXPECT_EQ(installed, OlderVersionForUpdate());
    ModelDownloadInfo checkInfo = MakeInfo(model);
    bool isUpdateAvailable = false;
    ASSERT_EQ(ErrorOf("CheckUpdate", MMSClient::GetInstance().CheckUpdate(checkInfo, isUpdateAvailable)), E_OK_VALUE);
    ASSERT_TRUE(isUpdateAvailable) << "the cloud does not offer a newer version than " << installed;

    ASSERT_EQ(ErrorOf("Download (update)", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);
    SpecEvent ready;
    ASSERT_GE(guard.cb->Wait(0, DOWNLOAD_TIMEOUT_SECONDS, HasStatus(model, ModelStatus::READY), ready), 0);
    ASSERT_EQ(ErrorOf("GetInstallInfo (after update)", MMSClient::GetInstance().GetInstallInfo(model, info)),
        E_OK_VALUE);
    ExpectInstalledAtUpdatedVersion(info, installed, checkInfo, ready);
    printf("[flow-spec] updated %s -> %s (CheckUpdate reported %s)\n", installed.c_str(), info.GetVersion().c_str(),
        checkInfo.GetVersion().c_str());
}

// The three cases below run with a model that has more than one version in
// the cloud (MMS_FLOW_UPDATE_MODEL) and no model installed: an update is only
// looked for inside the major version that is installed, so a device without
// the model takes the latest version the cloud lists.

// B AC-2.1 / C AC-2.1 (query half) for a model that is not installed:
// CheckUpdate succeeds and pushes no status. Whether a model that was never
// installed counts as "update available", and the version it is offered, are
// recorded as observations.
HWTEST_F(MmsDownloadSpecFlowTest, B_Update_NotInstalled_CheckUpdateSucceedsWithoutCallback, TestSize.Level1)
{
    const std::string model = Trim(GetEnv("MMS_FLOW_UPDATE_MODEL"));
    if (model.empty()) {
        GTEST_SKIP() << "parked: needs a model with more than one cloud version (MMS_FLOW_UPDATE_MODEL)";
    }
    ASSERT_TRUE(EnsureWifiUp());
    ResetModel(model);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    ASSERT_NE(ErrorOf("GetInstallInfo (not installed)", MMSClient::GetInstance().GetInstallInfo(model, info)),
        E_OK_VALUE) << "the model is installed although it was reset";
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));

    ModelDownloadInfo checkInfo = MakeInfo(model);
    bool isUpdateAvailable = false;
    ASSERT_EQ(ErrorOf("CheckUpdate", MMSClient::GetInstance().CheckUpdate(checkInfo, isUpdateAvailable)), E_OK_VALUE);
    printf("[flow-spec] not installed: isUpdateAvailable=%d offered version=%s\n", isUpdateAvailable ? 1 : 0,
        checkInfo.GetVersion().c_str());
    KeepAliveWait(QUIET_WINDOW_SECONDS);
    EXPECT_EQ(guard.cb->Count(), 0u) << "CheckUpdate pushed a status";
}

// B AC-2.1 with a model that has more than one cloud version: a device
// without the model installs the latest version the cloud offers, and
// GetInstallInfo reports that version.
HWTEST_F(MmsDownloadSpecFlowTest, B_Update_FreshInstallGetsLatestVersion, TestSize.Level1)
{
    const std::string model = Trim(GetEnv("MMS_FLOW_UPDATE_MODEL"));
    if (model.empty()) {
        GTEST_SKIP() << "parked: needs a model with more than one cloud version (MMS_FLOW_UPDATE_MODEL)";
    }
    ASSERT_TRUE(EnsureWifiUp());
    ResetModel(model);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));
    // The version the cloud offers to a device without the model.
    ModelDownloadInfo checkInfo = MakeInfo(model);
    bool isUpdateAvailable = false;
    ASSERT_EQ(ErrorOf("CheckUpdate", MMSClient::GetInstance().CheckUpdate(checkInfo, isUpdateAvailable)), E_OK_VALUE);
    const std::string offered = checkInfo.GetVersion();
    ASSERT_FALSE(offered.empty());

    ASSERT_EQ(ErrorOf("Download (latest)", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);
    SpecEvent ready;
    ASSERT_GE(guard.cb->Wait(0, DOWNLOAD_TIMEOUT_SECONDS, HasStatus(model, ModelStatus::READY), ready), 0);
    ASSERT_EQ(ErrorOf("GetInstallInfo (latest)", MMSClient::GetInstance().GetInstallInfo(model, info)), E_OK_VALUE);
    EXPECT_EQ(info.GetName(), model);
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
    EXPECT_EQ(info.GetVersion(), offered);
    EXPECT_EQ(info.GetVersion(), ready.version);
    EXPECT_FALSE(info.GetPath().empty());
    printf("[flow-spec] fresh install name=%s version=%s path=%s\n", info.GetName().c_str(),
        info.GetVersion().c_str(), info.GetPath().c_str());
    struct stat st = {};
    EXPECT_EQ(stat(info.GetPath().c_str(), &st), 0) << "the reported install path does not exist";
}

// C AC-2.3 with the latest version installed: the cloud offers nothing newer,
// so CheckUpdate reports no update and pushes no status, and the model stays
// READY with the installed version.
HWTEST_F(MmsDownloadSpecFlowTest, B_Update_InstalledLatest_NoUpdateNoCallback, TestSize.Level1)
{
    const std::string model = Trim(GetEnv("MMS_FLOW_UPDATE_MODEL"));
    if (model.empty()) {
        GTEST_SKIP() << "parked: needs a model with more than one cloud version (MMS_FLOW_UPDATE_MODEL)";
    }
    ASSERT_TRUE(EnsureWifiUp());
    ResetModel(model);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));
    ASSERT_TRUE(BringToReady(guard, model));
    ASSERT_EQ(ErrorOf("GetInstallInfo (installed)", MMSClient::GetInstance().GetInstallInfo(model, info)),
        E_OK_VALUE);
    const std::string installed = info.GetVersion();
    ASSERT_FALSE(installed.empty());

    size_t cursor = guard.cb->Count();
    ModelDownloadInfo checkInfo = MakeInfo(model);
    bool isUpdateAvailable = true;
    ASSERT_EQ(ErrorOf("CheckUpdate", MMSClient::GetInstance().CheckUpdate(checkInfo, isUpdateAvailable)), E_OK_VALUE);
    EXPECT_FALSE(isUpdateAvailable) << "the cloud offers " << checkInfo.GetVersion() << " to a device with " <<
        installed;
    ASSERT_EQ(ErrorOf("GetInstallInfo (after check)", MMSClient::GetInstance().GetInstallInfo(model, info)),
        E_OK_VALUE);
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
    EXPECT_EQ(info.GetVersion(), installed);
    KeepAliveWait(QUIET_WINDOW_SECONDS);
    EXPECT_EQ(guard.cb->Count(), cursor) << "CheckUpdate pushed a status";
    printf("[flow-spec] latest installed: version=%s isUpdateAvailable=%d\n", installed.c_str(),
        isUpdateAvailable ? 1 : 0);
}

// ===========================================================================
// Change C: breakpoint resume
// ===========================================================================

// C AC-1.1: without Wi-Fi a download request starts no transfer and
// pushes no status. The return value follows the decision of the
// requirement owner (D-1, 2026-12-23): a model that is limited to Wi-Fi
// networks is accepted with E_OK and parked until the network is back; it
// starts when Wi-Fi is connected again. The service does not refuse such
// a request at the interface. A model that also allows another network is
// refused with E_WLAN_UNAVAILABLE (that branch of the gate is covered by
// the unit tests of the manager; the device has no such model). The
// criterion text still names E_WLAN_UNAVAILABLE; its revision is proposed
// to the requirement owner (spec wording proposal C-1).
HWTEST_F(MmsDownloadSpecFlowTest, C_Gate_DownloadWithoutWifi_NoTransferNoPush, TestSize.Level1)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ResetModel(model);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));

    WifiRestoreGuard wifiGuard;
    ASSERT_TRUE(WifiDown());
    KeepAliveWait(WIFI_DOWN_SETTLE_SECONDS);
    const long long partBefore = FileSize(PartPath(model));
    size_t cursor = guard.cb->Count();
    const long long gateLog0 = LogLineCount();
    int32_t ret = ErrorOf("Download (no Wi-Fi)", MMSClient::GetInstance().Download(MakeInfo(model)));
    printf("[flow-spec] observation: Download without Wi-Fi returned %d (decision D-1: E_OK=%d; the criterion "
           "text names E_WLAN_UNAVAILABLE=%d)\n",
        ret, E_OK_VALUE, static_cast<int>(MMSError::E_WLAN_UNAVAILABLE));
    EXPECT_EQ(ret, E_OK_VALUE) << "decision D-1: a model limited to Wi-Fi is accepted and parked without Wi-Fi";
    KeepAliveWait(QUIET_WINDOW_SECONDS);
    EXPECT_EQ(guard.cb->Count(), cursor) << "a status was pushed for a request without a transfer";
    EXPECT_EQ(FileSize(PartPath(model)), partBefore) << "data was downloaded without Wi-Fi";
    // The request was stopped by the Wi-Fi gate of the service (its own log
    // line), not only by the absent network: without the gate the task would
    // be started and fail one step later, with the same observable results.
    EXPECT_GE(LogCountSince("Wlan unavailable, no need precess NETWORK_ONLY_WIFI task", gateLog0), 1) <<
        "the Wi-Fi gate of the service did not see the request";
    int32_t infoRet = MMSClient::GetInstance().GetInstallInfo(model, info);
    printf("[flow-spec] observation: without Wi-Fi GetInstallInfo returned %d, status=%d (UNDOWNLOADED=%d "
           "DOWNLOADING=%d)\n",
        infoRet, static_cast<int>(info.GetStatus()), static_cast<int>(ModelStatus::UNDOWNLOADED),
        static_cast<int>(ModelStatus::DOWNLOADING));

    // Leave a parked request (if any) behind for nobody: cancel it once the
    // network is back.
    ASSERT_TRUE(WifiUpAndWait());
    (void)ErrorOf("Cancel (cleanup)", MMSClient::GetInstance().Cancel(MakeInfo(model)));
}

// C AC-1.2: a download interrupted by a Wi-Fi loss is paused ("下载任务
// 暂停", EB-2) and continues by itself after the network is back, without
// a business call, from the stored offset. The Wi-Fi loss is simulated as
// an access point going away (see StallCloud); the automatic resume is
// gated on the WLAN auto-download switch of the device.
HWTEST_F(MmsDownloadSpecFlowTest, C_AutoResume_AfterNetworkRecovery_NoBusinessCall, TestSize.Level1)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    const std::string wlanSwitch = QueryWlanSwitch();
    printf("[flow-spec] wlan_auto_download_switch=%s\n", wlanSwitch.c_str());
    if (wlanSwitch != "1") {
        GTEST_SKIP() << "condition not met: the WLAN auto-download switch is " << wlanSwitch <<
            "; the service resumes a paused download by itself only with the switch on";
    }
    (void)RunShell(CLOUD_STALL_RULE_DEL);  // nothing left behind by an aborted run
    CloudStallGuard stallGuard;
    ModelDownloadInfo info;
    CallbackGuard guard;
    ASSERT_TRUE(StartFreshDownload(model, "Download", info, guard));

    SpecEvent event;
    const std::string part = PartPath(model);
    int partState = WaitPartOrSettled(*guard.cb, model, part, PART_MIN_BYTES, event);
    if (partState == 0) {
        GTEST_SKIP() << "the package finished before it could be interrupted (needs a larger package)";
    }
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES <<
        " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);

    // The access point goes away.
    ASSERT_TRUE(stallGuard.Stall());
    ASSERT_TRUE(PublishWifiState(WIFI_STATE_DISCONNECTED));
    int pausedIdx = guard.cb->Wait(0, QUIET_WINDOW_SECONDS, IsSettled(model), event);
    ASSERT_GE(pausedIdx, 0) << "nothing happened after the Wi-Fi loss";
    ASSERT_EQ(event.status, ModelStatus::DOWNLOAD_PAUSED) << "status=" << static_cast<int>(event.status) << " error=" <<
        event.error;
    const long long parkedSize = FileSize(part);
    printf("[flow-spec] paused at part size=%lld\n", parkedSize);
    ASSERT_GE(parkedSize, PART_MIN_BYTES);
    ExpectTaskParkedWhileOffline(*guard.cb, pausedIdx, part, parkedSize);
    LogStatusWhilePaused(model, info);

    // The access point is back. No business call from here on: only keep-alives.
    ASSERT_TRUE(stallGuard.Release());
    ASSERT_TRUE(PublishWifiState(WIFI_STATE_CONNECTED));
    SizeMonitor monitor(part);
    const int readyIdx = WatchAutomaticResume(*guard.cb, model, pausedIdx, monitor);
    if (readyIdx < 0) {
        (void)ErrorOf("Resume (cleanup)", MMSClient::GetInstance().Resume(MakeInfo(model)));
        FAIL() << "no automatic resume after the network came back";
    }
    ExpectResumedFromBreakpoint(monitor, parkedSize);
    ASSERT_EQ(ErrorOf("GetInstallInfo (after resume)", MMSClient::GetInstance().GetInstallInfo(model, info)),
        E_OK_VALUE);
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
    printf("[flow-spec] resumed by the service to READY, version=%s\n", info.GetVersion().c_str());
}

// Observation for the same criterion with the other interruption the
// device offers: the Wi-Fi interface is taken down. The transfer then
// fails within a second, before the service handles the Wi-Fi event one
// second late, so the task does not end in DOWNLOAD_PAUSED. The outcome
// is recorded; asserted is only what holds for both designs: the task
// settles, the part file is kept and a new request continues from the
// stored offset.
HWTEST_F(MmsDownloadSpecFlowTest, C_InterfaceDown_SettlesAndRetriggerContinues, TestSize.Level1)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ResetModel(model);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));
    ASSERT_EQ(ErrorOf("Download", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);

    SpecEvent event;
    const std::string part = PartPath(model);
    int partState = WaitPartOrSettled(*guard.cb, model, part, PART_MIN_BYTES, event);
    if (partState == 0) {
        GTEST_SKIP() << "the package finished before it could be interrupted (needs a larger package)";
    }
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES <<
        " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);

    ASSERT_TRUE(WifiDown());
    int settledIdx = guard.cb->Wait(0, WIFI_RECONNECT_WAIT_SECONDS, IsSettled(model), event);
    ASSERT_GE(settledIdx, 0) << "nothing happened after the interface was taken down";
    printf("[flow-spec] observation: interface down -> status=%d error=%d (DOWNLOAD_PAUSED=%d DOWNLOAD_FAILED=%d)\n",
        static_cast<int>(event.status), event.error, static_cast<int>(ModelStatus::DOWNLOAD_PAUSED),
        static_cast<int>(ModelStatus::DOWNLOAD_FAILED));
    ASSERT_NE(event.status, ModelStatus::READY) << "the package finished before the interruption took effect";
    const long long keptSize = FileSize(part);
    printf("[flow-spec] part file kept with %lld bytes\n", keptSize);
    ASSERT_GE(keptSize, PART_MIN_BYTES) << "the part file was not kept";

    ASSERT_TRUE(WifiUpAndWait());
    const size_t cursor = guard.cb->Count();
    KeepAliveWait(QUIET_WINDOW_SECONDS);
    (void)ErrorOf("GetInstallInfo (after network recovery)", MMSClient::GetInstance().GetInstallInfo(model, info));
    printf("[flow-spec] observation: after the network came back without a business call: pushes=%u status=%d\n",
        static_cast<unsigned>(guard.cb->Count() - cursor), static_cast<int>(info.GetStatus()));
    if (guard.cb->Find(cursor, HasStatus(model, ModelStatus::READY), event) >= 0) {
        printf("[flow-spec] observation: the download continued by itself after the network came back\n");
        return;
    }

    SizeMonitor monitor(part);
    monitor.Start();
    ASSERT_EQ(ErrorOf("Download (re-trigger)", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);
    ASSERT_GE(guard.cb->Wait(cursor, DOWNLOAD_TIMEOUT_SECONDS, HasStatus(model, ModelStatus::READY), event), 0);
    monitor.Stop();
    printf("[flow-spec] part size after the re-trigger: min=%lld max=%lld samples=%lld\n", monitor.Min(), monitor.Max(),
        monitor.Samples());
    EXPECT_GT(monitor.Samples(), 0);
    EXPECT_GE(monitor.Min(), keptSize) << "the part file was truncated instead of resumed";
}

// C AC-1.3: a paused download resumed by the business continues from the
// stored offset (the part file is never truncated).
HWTEST_F(MmsDownloadSpecFlowTest, C_Retrigger_PauseResume_ContinuesFromOffset, TestSize.Level1)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ResetModel(model);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));
    ASSERT_EQ(ErrorOf("Download", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);

    SpecEvent event;
    const std::string part = PartPath(model);
    int partState = WaitPartOrSettled(*guard.cb, model, part, PART_MIN_BYTES, event);
    if (partState == 0) {
        GTEST_SKIP() << "the package is smaller than " << PART_MIN_BYTES << " bytes";
    }
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES <<
        " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);
    ASSERT_EQ(ErrorOf("Pause", MMSClient::GetInstance().Pause(MakeInfo(model))), E_OK_VALUE);
    int pausedIdx = guard.cb->Wait(0, DOWNLOAD_TIMEOUT_SECONDS, IsSettled(model), event);
    ASSERT_GE(pausedIdx, 0);
    if (event.status == ModelStatus::READY) {
        GTEST_SKIP() << "the package completed before the pause landed";
    }
    ASSERT_EQ(event.status, ModelStatus::DOWNLOAD_PAUSED) << "status=" << static_cast<int>(event.status);
    const long long parkedSize = FileSize(part);
    printf("[flow-spec] paused at part size=%lld\n", parkedSize);
    ASSERT_GE(parkedSize, PART_MIN_BYTES);

    SizeMonitor monitor(part);
    monitor.Start();
    ASSERT_EQ(ErrorOf("Resume", MMSClient::GetInstance().Resume(MakeInfo(model))), E_OK_VALUE);
    ASSERT_GE(guard.cb->Wait(static_cast<size_t>(pausedIdx) + 1, DOWNLOAD_TIMEOUT_SECONDS,
        HasStatus(model, ModelStatus::READY), event), 0);
    monitor.Stop();
    printf("[flow-spec] part size after resume: min=%lld max=%lld samples=%lld\n", monitor.Min(), monitor.Max(),
        monitor.Samples());
    EXPECT_GT(monitor.Samples(), 0);
    EXPECT_GE(monitor.Min(), parkedSize) << "the part file was truncated instead of resumed";
}

// C AC-1.3 (service restart part): re-triggering after a service restart
// continues from the part file left behind.
HWTEST_F(MmsDownloadSpecFlowTest, C_Retrigger_AfterSaRestart_ContinuesFromOffset, TestSize.Level1)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ResetModel(model);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));
    ASSERT_EQ(ErrorOf("Download", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);

    SpecEvent event;
    const std::string part = PartPath(model);
    int partState = WaitPartOrSettled(*guard.cb, model, part, PART_MIN_BYTES, event);
    if (partState == 0) {
        GTEST_SKIP() << "the package is smaller than " << PART_MIN_BYTES << " bytes";
    }
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES <<
        " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);
    ASSERT_EQ(ErrorOf("Pause", MMSClient::GetInstance().Pause(MakeInfo(model))), E_OK_VALUE);
    int pausedIdx = guard.cb->Wait(0, DOWNLOAD_TIMEOUT_SECONDS, IsSettled(model), event);
    ASSERT_GE(pausedIdx, 0);
    if (event.status == ModelStatus::READY) {
        GTEST_SKIP() << "the package completed before the pause landed";
    }
    ASSERT_EQ(event.status, ModelStatus::DOWNLOAD_PAUSED);
    const long long parkedSize = FileSize(part);
    printf("[flow-spec] paused at part size=%lld, restarting the service\n", parkedSize);
    ASSERT_GE(parkedSize, PART_MIN_BYTES);

    RestartService();
    ASSERT_TRUE(WaitServiceReady(model, info));
    ASSERT_TRUE(RegisterFor(guard, model));
    ASSERT_EQ(FileSize(part), parkedSize) << "the part file changed across the restart";

    SizeMonitor monitor(part);
    monitor.Start();
    ASSERT_EQ(ErrorOf("Download (after restart)", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);
    ASSERT_GE(guard.cb->Wait(0, DOWNLOAD_TIMEOUT_SECONDS, HasStatus(model, ModelStatus::READY), event), 0);
    monitor.Stop();
    printf("[flow-spec] part size after re-trigger: min=%lld max=%lld samples=%lld\n", monitor.Min(), monitor.Max(),
        monitor.Samples());
    EXPECT_GT(monitor.Samples(), 0);
    EXPECT_GE(monitor.Min(), parkedSize) << "the part file was truncated instead of resumed";
}

// C AC-1.5: after the service was killed and restarted nothing is resumed on
// its own; the next Download continues from the stored offset.
HWTEST_F(MmsDownloadSpecFlowTest, C_SaRestart_NoAutoResume_ThenDownloadContinues, TestSize.Level1)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ResetModel(model);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));
    ASSERT_EQ(ErrorOf("Download", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);

    SpecEvent event;
    const std::string part = PartPath(model);
    int partState = WaitPartOrSettled(*guard.cb, model, part, PART_MIN_BYTES, event);
    if (partState == 0) {
        GTEST_SKIP() << "the package is smaller than " << PART_MIN_BYTES << " bytes";
    }
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES <<
        " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);
    ASSERT_EQ(ErrorOf("Pause", MMSClient::GetInstance().Pause(MakeInfo(model))), E_OK_VALUE);
    int pausedIdx = guard.cb->Wait(0, DOWNLOAD_TIMEOUT_SECONDS, IsSettled(model), event);
    ASSERT_GE(pausedIdx, 0);
    if (event.status == ModelStatus::READY) {
        GTEST_SKIP() << "the package completed before the pause landed";
    }
    ASSERT_EQ(event.status, ModelStatus::DOWNLOAD_PAUSED);
    const long long parkedSize = FileSize(part);
    ASSERT_GE(parkedSize, PART_MIN_BYTES);
    printf("[flow-spec] paused at part size=%lld, restarting the service\n", parkedSize);

    RestartService();
    ASSERT_TRUE(WaitServiceReady(model, info));
    ASSERT_TRUE(RegisterFor(guard, model));
    size_t cursor = guard.cb->Count();
    KeepAliveWait(QUIET_WINDOW_SECONDS);
    EXPECT_EQ(guard.cb->Count(), cursor) << "a status was pushed without any business call";
    EXPECT_EQ(FileSize(part), parkedSize) << "data was downloaded without any business call";

    SizeMonitor monitor(part);
    monitor.Start();
    ASSERT_EQ(ErrorOf("Download (after restart)", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);
    ASSERT_GE(guard.cb->Wait(cursor, DOWNLOAD_TIMEOUT_SECONDS, HasStatus(model, ModelStatus::READY), event), 0);
    monitor.Stop();
    printf("[flow-spec] part size after re-trigger: min=%lld max=%lld samples=%lld\n", monitor.Min(), monitor.Max(),
        monitor.Samples());
    EXPECT_GT(monitor.Samples(), 0);
    EXPECT_GE(monitor.Min(), parkedSize) << "the part file was truncated instead of resumed";
}

// C AC-1.5 (review item C1-T3-SCOPE-02): the service ends while the download
// is running, so the status the service restores at its restart is
// DOWNLOADING, not PAUSED. An implementation that resumed downloading tasks
// on its own at the restart would pass the paused variant above; this case
// tells it apart. Nothing is resumed on its own; the next Download continues
// from the stored offset.
HWTEST_F(MmsDownloadSpecFlowTest, C_SaKilledWhileDownloading_NoAutoResume_ThenDownloadContinues, TestSize.Level1)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ResetModel(model);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));
    ASSERT_EQ(ErrorOf("Download", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);

    SpecEvent event;
    const std::string part = PartPath(model);
    int partState = WaitPartOrSettled(*guard.cb, model, part, PART_MIN_BYTES, event);
    if (partState == 0) {
        GTEST_SKIP() << "the package is smaller than " << PART_MIN_BYTES << " bytes";
    }
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES <<
        " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);
    // No Pause: the transfer is running when the service goes away.
    const long long killedSize = FileSize(part);
    printf("[flow-spec] ending the service while the download runs, part size=%lld\n", killedSize);
    ASSERT_GE(killedSize, PART_MIN_BYTES);
    RestartService();
    ASSERT_TRUE(WaitServiceReady(model, info));
    ASSERT_TRUE(RegisterFor(guard, model));
    const long long parkedSize = FileSize(part);
    printf("[flow-spec] after the restart: status reported=%d, part size=%lld (before the kill: %lld)\n",
        static_cast<int>(info.GetStatus()), parkedSize, killedSize);
    EXPECT_GE(parkedSize, killedSize) << "the part file was removed or truncated at the restart";

    size_t cursor = guard.cb->Count();
    KeepAliveWait(QUIET_WINDOW_SECONDS);
    EXPECT_EQ(guard.cb->Count(), cursor) << "a status was pushed without any business call";
    EXPECT_EQ(FileSize(part), parkedSize) << "data was downloaded without any business call";

    SizeMonitor monitor(part);
    monitor.Start();
    ASSERT_EQ(ErrorOf("Download (after restart)", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);
    ASSERT_GE(guard.cb->Wait(cursor, DOWNLOAD_TIMEOUT_SECONDS, HasStatus(model, ModelStatus::READY), event), 0) <<
        "the download started by the business call after the restart did not reach READY";
    monitor.Stop();
    printf("[flow-spec] part size after re-trigger: min=%lld max=%lld samples=%lld\n", monitor.Min(), monitor.Max(),
        monitor.Samples());
    EXPECT_GT(monitor.Samples(), 0);
    EXPECT_GE(monitor.Min(), killedSize) << "the part file was truncated instead of resumed";
}

// C AC-1.3 (service restart part, Resume entry): design.md says a task left
// behind by a service restart can be re-triggered through Download or Resume.
// The case above covers Download; this one covers Resume.
HWTEST_F(MmsDownloadSpecFlowTest, C_Retrigger_AfterSaRestart_ResumeContinuesFromOffset, TestSize.Level1)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ResetModel(model);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));
    ASSERT_EQ(ErrorOf("Download", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);

    SpecEvent event;
    const std::string part = PartPath(model);
    int partState = WaitPartOrSettled(*guard.cb, model, part, PART_MIN_BYTES, event);
    if (partState == 0) {
        GTEST_SKIP() << "the package is smaller than " << PART_MIN_BYTES << " bytes";
    }
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES <<
        " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);
    ASSERT_EQ(ErrorOf("Pause", MMSClient::GetInstance().Pause(MakeInfo(model))), E_OK_VALUE);
    int pausedIdx = guard.cb->Wait(0, DOWNLOAD_TIMEOUT_SECONDS, IsSettled(model), event);
    ASSERT_GE(pausedIdx, 0);
    if (event.status == ModelStatus::READY) {
        GTEST_SKIP() << "the package completed before the pause landed";
    }
    ASSERT_EQ(event.status, ModelStatus::DOWNLOAD_PAUSED);
    const long long parkedSize = FileSize(part);
    printf("[flow-spec] paused at part size=%lld, restarting the service\n", parkedSize);
    ASSERT_GE(parkedSize, PART_MIN_BYTES);

    RestartService();
    ASSERT_TRUE(WaitServiceReady(model, info));
    ASSERT_TRUE(RegisterFor(guard, model));
    ASSERT_EQ(FileSize(part), parkedSize) << "the part file changed across the restart";

    SizeMonitor monitor(part);
    monitor.Start();
    ASSERT_EQ(ErrorOf("Resume (after restart)", MMSClient::GetInstance().Resume(MakeInfo(model))), E_OK_VALUE);
    ASSERT_GE(guard.cb->Wait(0, DOWNLOAD_TIMEOUT_SECONDS, HasStatus(model, ModelStatus::READY), event), 0);
    monitor.Stop();
    printf("[flow-spec] part size after Resume: min=%lld max=%lld samples=%lld\n", monitor.Min(), monitor.Max(),
        monitor.Samples());
    EXPECT_GT(monitor.Samples(), 0);
    EXPECT_GE(monitor.Min(), parkedSize) << "the part file was truncated instead of resumed";
}

// C EB-4: a part file with corrupted content is not trusted. The package
// assembled from it fails the SHA-256 gate, and the same trigger then
// downloads the whole package again from zero in one go; the result
// passes the checksum and is installed.
HWTEST_F(MmsDownloadSpecFlowTest, C_EB4_CorruptedPart_FullRedownloadAndVerified, TestSize.Level1)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ModelDownloadInfo info;
    CallbackGuard guard;
    ASSERT_TRUE(StartFreshDownload(model, "Download", info, guard));

    SpecEvent event;
    const std::string part = PartPath(model);
    int partState = WaitPartOrSettled(*guard.cb, model, part, PART_MIN_BYTES, event);
    if (partState == 0) {
        GTEST_SKIP() << "the package is smaller than " << PART_MIN_BYTES << " bytes";
    }
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES <<
        " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);
    ASSERT_EQ(ErrorOf("Pause", MMSClient::GetInstance().Pause(MakeInfo(model))), E_OK_VALUE);
    int pausedIdx = guard.cb->Wait(0, DOWNLOAD_TIMEOUT_SECONDS, IsSettled(model), event);
    ASSERT_GE(pausedIdx, 0);
    if (event.status == ModelStatus::READY) {
        GTEST_SKIP() << "the package completed before the pause landed";
    }
    ASSERT_EQ(event.status, ModelStatus::DOWNLOAD_PAUSED);
    const long long parkedSize = FileSize(part);
    ASSERT_GE(parkedSize, PART_MIN_BYTES);
    ASSERT_TRUE(CorruptFile(part, parkedSize / 2, 512));
    printf("[flow-spec] corrupted 512 bytes at offset %lld of the part file\n", parkedSize / 2);

    // One trigger: the service continues from the part file, rejects the
    // result at the checksum and downloads the package again from zero.
    SizeMonitor monitor(part);
    monitor.Start();
    ASSERT_EQ(ErrorOf("Resume (corrupt part)", MMSClient::GetInstance().Resume(MakeInfo(model))), E_OK_VALUE);
    int settledIdx = guard.cb->Wait(static_cast<size_t>(pausedIdx) + 1, DOWNLOAD_TIMEOUT_SECONDS, IsSettled(model),
        event);
    monitor.Stop();
    printf("[flow-spec] part size during the re-download: min=%lld max=%lld samples=%lld\n", monitor.Min(),
        monitor.Max(), monitor.Samples());
    ASSERT_GE(settledIdx, 0) << "the download did not settle after the trigger";
    SpecEvent failure;
    EXPECT_EQ(guard.cb->Find(static_cast<size_t>(pausedIdx) + 1, HasStatus(model, ModelStatus::DOWNLOAD_FAILED),
        failure), -1) << "the business was told that the download failed although one trigger is enough";
    EXPECT_EQ(guard.cb->Find(static_cast<size_t>(pausedIdx) + 1, HasStatus(model, ModelStatus::INSTALL_FAILED),
        failure), -1) << "the business was told that the install failed although one trigger is enough";
    EXPECT_EQ(event.status, ModelStatus::READY) << "status=" << static_cast<int>(event.status) << " error=" <<
        event.error;
    EXPECT_GT(monitor.Samples(), 0);
    EXPECT_LT(monitor.Min(), PART_MIN_BYTES) << "the package was not downloaded again from zero";
    ASSERT_EQ(ErrorOf("GetInstallInfo", MMSClient::GetInstance().GetInstallInfo(model, info)), E_OK_VALUE);
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
    printf("[flow-spec] installed after the full re-download, version=%s\n", info.GetVersion().c_str());
    printf("[flow-spec] observation: files left after the install: part=%lld package=%lld (-1 = removed)\n",
        FileSize(part), FileSize(ZipPath(model)));
}

// C AC-1.4 (discretionary part): the install list and its backup are
// readable by the service alone; a process of the shell user cannot open
// them. The installed model files are readable under the discretionary
// rules (the model consumer loads them through the path reported by
// GetInstallInfo) and are protected by SELinux alone; their labels are
// printed for the record and the companion case checks the SELinux part
// on a device that meets its conditions.
HWTEST_F(MmsDownloadSpecFlowTest, C_Sandbox_UnprivilegedReadRejected, TestSize.Level1)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));
    ASSERT_TRUE(BringToReady(guard, model));
    ASSERT_EQ(ErrorOf("GetInstallInfo", MMSClient::GetInstance().GetInstallInfo(model, info)), E_OK_VALUE);
    ASSERT_EQ(info.GetStatus(), ModelStatus::READY);
    const std::string path = info.GetPath();
    const std::string backup = std::string(SERVICE_BOX_PATH) + "/install_models_backup.json";
    LogSandboxLabels(path, backup);

    // Control: a 0600 file of root that the shell user must not be able to
    // read. Without it an allowed or refused open below proves nothing
    // about the files of the service.
    const std::string control = "/data/local/tmp/mms_flow_control";
    unlink(control.c_str());
    int controlFd = open(control.c_str(), O_CREAT | O_EXCL | O_WRONLY, S_IRUSR | S_IWUSR);
    ASSERT_GE(controlFd, 0) << strerror(errno);
    const ssize_t controlWritten = write(controlFd, "control", 7);
    close(controlFd);
    ASSERT_EQ(controlWritten, static_cast<ssize_t>(7));
    UnlinkGuard controlGuard(control);
    std::vector<int> controlErrors;
    std::string credentials;
    ASSERT_TRUE(ReadAsShellUser({ control }, controlErrors, credentials)) <<
        "the unprivileged reader could not be run\n" << credentials;
    printf("[flow-spec] reader credentials:\n%s", credentials.c_str());
    if (controlErrors[0] == 0) {
        GTEST_SKIP() << "condition not met: the shell user could read a 0600 file of root (" << control <<
            "); the device does not enforce the discretionary rules for the reader";
    }

    // Files readable by the service alone.
    std::vector<std::string> privateFiles = { InstallListPath() };
    if (FileSize(backup) >= 0) {
        privateFiles.push_back(backup);
    }
    std::vector<int> errors;
    ASSERT_TRUE(ReadAsShellUser(privateFiles, errors, credentials)) << "the unprivileged reader could not be run\n" <<
        credentials;
    for (size_t i = 0; i < privateFiles.size(); ++i) {
        printf("[flow-spec] the shell user opens %s: %s\n", privateFiles[i].c_str(),
            errors[i] == 0 ? "succeeded" : strerror(errors[i]));
        EXPECT_EQ(errors[i], EACCES) << privateFiles[i] << " is readable for the shell user\n" << credentials;
    }

    // Model files: readable for everyone under the discretionary rules.
    const std::vector<std::string> modelFiles = ModelFilesUnder(path);
    ASSERT_GT(modelFiles.size(), 0u) << "no model files found under " << path;
    std::vector<int> modelErrors;
    ASSERT_TRUE(ReadAsShellUser(modelFiles, modelErrors, credentials)) <<
        "the unprivileged reader could not be run\n" << credentials;
    LogModelFileAccess(modelFiles, modelErrors);
}

// C AC-1.4 (SELinux part): with SELinux enforcing and the policy of the
// service loaded, a process of an unprivileged domain cannot open the
// installed model files although the discretionary rules allow it. The
// reader inherits the SELinux domain of this process, and the "su" domain
// of a root shell is allowed everything and cannot switch to another
// domain, so the case needs an unprivileged domain and skips otherwise.
HWTEST_F(MmsDownloadSpecFlowTest, C_Sandbox_SelinuxUnprivilegedReadRejected, TestSize.Level1)
{
    const std::string testDomain = Trim(ReadTextFile("/proc/self/attr/current"));
    const int enforcing = SelinuxEnforcing();
    const std::string serviceDomain = Trim(Capture(
        "for p in $(pidof " + std::string(SERVICE_PROCESS) + "); do cat /proc/$p/attr/current; done"));
    printf("[flow-spec] selinux enforcing=%d, domain of the test=%s, domain of the service=%s\n", enforcing,
        testDomain.c_str(), serviceDomain.c_str());
    if (enforcing != 1) {
        GTEST_SKIP() << "condition not met: SELinux is " << (enforcing == 0 ? "permissive" : "in an unknown state") <<
            "; the criterion needs an enforcing device whose image carries the SELinux policy of the "
            "service";
    }
    if (testDomain != SHELL_DOMAIN) {
        GTEST_SKIP() << "condition not met: the test runs in the SELinux domain " << testDomain <<
            " and cannot switch to an unprivileged one; start it from an unprivileged shell (" << SHELL_DOMAIN << ")";
    }

    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));
    ASSERT_TRUE(BringToReady(guard, model));
    ASSERT_EQ(ErrorOf("GetInstallInfo", MMSClient::GetInstance().GetInstallInfo(model, info)), E_OK_VALUE);
    ASSERT_EQ(info.GetStatus(), ModelStatus::READY);
    const std::string path = info.GetPath();
    printf("[flow-spec] sandbox labels:\n%s",
        Capture("ls -lZd " + path + " " + path + "*/ ; ls -lZ " + path + "*/").c_str());

    std::vector<std::string> modelFiles;
    std::istringstream stream(Capture("find " + path + " -type f"));
    std::string file;
    while (std::getline(stream, file)) {
        file = Trim(file);
        if (!file.empty()) {
            modelFiles.push_back(file);
        }
    }
    ASSERT_GT(modelFiles.size(), 0u) << "no model files found under " << path;
    std::vector<int> errors;
    std::string credentials;
    ASSERT_TRUE(ReadAsShellUser(modelFiles, errors, credentials)) << "the unprivileged reader could not be run\n" <<
        credentials;
    for (size_t i = 0; i < modelFiles.size(); ++i) {
        printf("[flow-spec] the shell domain opens %s: %s\n", modelFiles[i].c_str(),
            errors[i] == 0 ? "succeeded" : strerror(errors[i]));
        EXPECT_EQ(errors[i], EACCES) << modelFiles[i] << " is readable for an unprivileged domain\n" << credentials;
    }
}

// C AC-2.3: with the cloud version equal to the installed one CheckUpdate is
// a pure query: E_OK, false, no status push, the model stays READY.
HWTEST_F(MmsDownloadSpecFlowTest, C_SameVersion_PureQuery_NoCallback, TestSize.Level1)
{
    const std::string model = DEFAULT_MODEL;
    ASSERT_TRUE(EnsureWifiUp());
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));
    ASSERT_TRUE(BringToReady(guard, model));

    size_t cursor = guard.cb->Count();
    ModelDownloadInfo checkInfo = MakeInfo(model);
    bool isUpdateAvailable = true;
    ASSERT_EQ(ErrorOf("CheckUpdate", MMSClient::GetInstance().CheckUpdate(checkInfo, isUpdateAvailable)), E_OK_VALUE);
    EXPECT_FALSE(isUpdateAvailable);
    ASSERT_EQ(ErrorOf("GetInstallInfo", MMSClient::GetInstance().GetInstallInfo(model, info)), E_OK_VALUE);
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
    KeepAliveWait(QUIET_WINDOW_SECONDS);
    EXPECT_EQ(guard.cb->Count(), cursor) << "CheckUpdate pushed a status";
}

// C AC-2.1 / AC-2.2: CheckUpdate reports an available update through its
// return value only (no push) and the update ends in READY with the cloud
// version. Phase 2 of the two-phase update case.
HWTEST_F(MmsDownloadSpecFlowTest, C_NewVersion_CheckUpdateReportsUpdateWithoutCallback, TestSize.Level1)
{
    if (GetEnv("MMS_FLOW_UPDATE_PHASE") != "2") {
        GTEST_SKIP() << "parked: needs a model with two cloud versions (run B_Update_InstalledVersionFollowsCloud "
                      "phase 1 first, publish v2, then MMS_FLOW_UPDATE_PHASE=2)";
    }
    const std::string model = GetEnv("MMS_FLOW_UPDATE_MODEL").empty() ? std::string(DEFAULT_MODEL)
                                                                      : GetEnv("MMS_FLOW_UPDATE_MODEL");
    ASSERT_TRUE(EnsureWifiUp());
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    // "Installed at an older version" is established here, before the
    // callback is registered (the service is restarted for it).
    ASSERT_TRUE(EstablishInstalledAtOlderVersion(model, OlderVersionForUpdate()));
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));
    ASSERT_EQ(ErrorOf("GetInstallInfo (v1)", MMSClient::GetInstance().GetInstallInfo(model, info)), E_OK_VALUE);
    const std::string installedBefore = info.GetVersion();
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
    EXPECT_EQ(installedBefore, OlderVersionForUpdate());

    size_t cursor = guard.cb->Count();
    ModelDownloadInfo checkInfo = MakeInfo(model);
    bool isUpdateAvailable = false;
    ASSERT_EQ(ErrorOf("CheckUpdate", MMSClient::GetInstance().CheckUpdate(checkInfo, isUpdateAvailable)), E_OK_VALUE);
    EXPECT_TRUE(isUpdateAvailable);
    KeepAliveWait(QUIET_WINDOW_SECONDS);
    EXPECT_EQ(guard.cb->Count(), cursor) << "CheckUpdate pushed a status";

    ASSERT_EQ(ErrorOf("Download (update)", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);
    SpecEvent ready;
    ASSERT_GE(guard.cb->Wait(cursor, DOWNLOAD_TIMEOUT_SECONDS, HasStatus(model, ModelStatus::READY), ready), 0);
    ASSERT_EQ(ErrorOf("GetInstallInfo (v2)", MMSClient::GetInstance().GetInstallInfo(model, info)), E_OK_VALUE);
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
    EXPECT_EQ(info.GetVersion(), ready.version);
    // The version really changed, and it is the one CheckUpdate reported.
    EXPECT_NE(installedBefore, checkInfo.GetVersion()) << "CheckUpdate reported the installed version as newer";
    EXPECT_EQ(info.GetVersion(), checkInfo.GetVersion()) << "the installed version is not the one CheckUpdate reported";
    printf("[flow-spec] updated from version=%s to version=%s\n", installedBefore.c_str(), info.GetVersion().c_str());
}

// C EB-5: a package whose checksum does not match the cloud entry is not
// installed: INSTALL_FAILED is pushed with MANAGE_E_MODEL_INSTALL_FAILED.
HWTEST_F(MmsDownloadSpecFlowTest, C_EB5_ChecksumMismatch_NotInstalled, TestSize.Level1)
{
    const std::string model = Trim(GetEnv("MMS_FLOW_BAD_CHECKSUM_MODEL"));
    if (model.empty()) {
        GTEST_SKIP() << "parked: needs a cloud model with a wrong checksum entry (MMS_FLOW_BAD_CHECKSUM_MODEL)";
    }
    ASSERT_TRUE(EnsureWifiUp());
    ResetModel(model);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));
    ASSERT_EQ(ErrorOf("Download", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);

    SpecEvent event;
    int settledIdx = guard.cb->Wait(0, DOWNLOAD_TIMEOUT_SECONDS, IsSettled(model), event);
    ASSERT_GE(settledIdx, 0);
    EXPECT_NE(event.status, ModelStatus::READY) << "a package with a wrong checksum was installed";
    EXPECT_EQ(event.status, ModelStatus::INSTALL_FAILED) << "status=" << static_cast<int>(event.status);
    EXPECT_EQ(event.error, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INSTALL_FAILED)) << "error=" << event.error;
    int32_t ret = ErrorOf("GetInstallInfo", MMSClient::GetInstance().GetInstallInfo(model, info));
    EXPECT_TRUE(ret != E_OK_VALUE || info.GetStatus() != ModelStatus::READY);
}

// Integrity gate (decision D-4, review finding C1-T1-SEC-01): a model whose
// version descriptor carries no checksum is not installed. Nothing of its
// package is requested and INSTALL_FAILED is pushed with
// MANAGE_E_MODEL_INSTALL_FAILED.
HWTEST_F(MmsDownloadSpecFlowTest, C_NoChecksum_NotDownloaded_NotInstalled, TestSize.Level1)
{
    const std::string model = Trim(GetEnv("MMS_FLOW_NO_CHECKSUM_MODEL"));
    if (model.empty()) {
        GTEST_SKIP() << "parked: needs a cloud model whose version descriptor has no checksum "
                        "(MMS_FLOW_NO_CHECKSUM_MODEL)";
    }
    ASSERT_TRUE(EnsureWifiUp());
    ResetModel(model);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));
    ASSERT_EQ(ErrorOf("Download", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);

    SpecEvent event;
    int settledIdx = guard.cb->Wait(0, DOWNLOAD_TIMEOUT_SECONDS, IsSettled(model), event);
    ASSERT_GE(settledIdx, 0);
    EXPECT_NE(event.status, ModelStatus::READY) << "a package without a checksum was installed";
    EXPECT_EQ(event.status, ModelStatus::INSTALL_FAILED) << "status=" << static_cast<int>(event.status);
    EXPECT_EQ(event.error, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INSTALL_FAILED)) << "error=" << event.error;
    // Nothing of the package was requested: the model has no part file.
    EXPECT_EQ(FileSize(PartPath(model)), -1) << "package data was requested without a checksum";
    int32_t ret = ErrorOf("GetInstallInfo", MMSClient::GetInstance().GetInstallInfo(model, info));
    EXPECT_TRUE(ret != E_OK_VALUE || info.GetStatus() != ModelStatus::READY);
}

// Parameter boundary regression: malformed model names are rejected by every
// entry point and leave the service state untouched.
HWTEST_F(MmsDownloadSpecFlowTest, C_ParamBoundary_MalformedNamesRejected, TestSize.Level1)
{
    ASSERT_TRUE(EnsureWifiUp());
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(DEFAULT_MODEL, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, DEFAULT_MODEL));

    const std::vector<std::string> badNames = {
        "", std::string(300, 'a'), "../etc", "ml_face_isface/..", "ml face", std::string("ml\1face", 7),
    };
    const std::vector<int32_t> rejectedCodes = {
        static_cast<int32_t>(MMSError::E_INVALID_PARAM),
        static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INVALID_STATUS),
        static_cast<int32_t>(MMSError::E_MODEL_VERIFY_FAILED),
        static_cast<int32_t>(MMSError::E_INVALID_STATE),
        static_cast<int32_t>(MMSError::E_TASK_NOT_FOUND),
    };
    ModelDownloadInfo before;
    ASSERT_TRUE(WaitServiceReady(DEFAULT_MODEL, before));
    for (const std::string &name : badNames) {
        ModelDownloadInfo bad = MakeInfo(name);
        int32_t downloadRet = ErrorOf("Download <malformed name>", MMSClient::GetInstance().Download(bad));
        int32_t infoRet = ErrorOf("GetInstallInfo <malformed name>",
            MMSClient::GetInstance().GetInstallInfo(name, info));
        ModelDownloadInfo checkInfo = MakeInfo(name);
        bool isUpdateAvailable = true;
        int32_t checkRet = ErrorOf("CheckUpdate <malformed name>",
            MMSClient::GetInstance().CheckUpdate(checkInfo, isUpdateAvailable));
        EXPECT_NE(downloadRet, E_OK_VALUE) << "name length " << name.size();
        EXPECT_NE(infoRet, E_OK_VALUE) << "name length " << name.size();
        EXPECT_TRUE(std::find(rejectedCodes.begin(), rejectedCodes.end(), downloadRet) != rejectedCodes.end()) <<
            "Download ret=" << downloadRet;
        EXPECT_TRUE(std::find(rejectedCodes.begin(), rejectedCodes.end(), infoRet) != rejectedCodes.end()) <<
            "GetInstallInfo ret=" << infoRet;
        EXPECT_TRUE(checkRet != E_OK_VALUE || !isUpdateAvailable) <<
            "CheckUpdate reported an update for a malformed name";
    }
    KeepAliveWait(KEEPALIVE_SECONDS);
    EXPECT_EQ(guard.cb->Count(), 0u) << "a malformed name produced a status push";
    ModelDownloadInfo after;
    ASSERT_TRUE(WaitServiceReady(DEFAULT_MODEL, after));
    EXPECT_EQ(after.GetStatus(), before.GetStatus());
}

}  // namespace ModelManagerService
}  // namespace OHOS
