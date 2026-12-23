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
//
// Case names carry the change they belong to and the acceptance criterion
// they exercise, e.g. C_Retrigger_... is AC-1.3 of the resume change.
//
// Two groups of cases:
//  1. runnable with whatever the cloud repository currently lists (one
//     downloadable model is enough);
//  2. cases that need cloud content which the repository may not carry yet
//     (several distinct models, a second version of a model, a broken
//     entry). They are selected through environment variables and skip with
//     a "parked: ..." message when the content is missing.
//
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
//
// Wi-Fi is the only network of the device, so "non-Wi-Fi" is produced by
// taking wlan0 down; the WLAN auto-download switch is read from the
// settings database because the service gates the automatic resume on
// it. A Wi-Fi loss that interrupts a running transfer is simulated as an
// access point going away instead (see StallCloud): taking wlan0 down
// makes the transfer fail within a second, earlier than the service
// handles the Wi-Fi event, which is not what an access point loss looks
// like to the service.
//
// The sandbox criterion (C AC-1.4) has two parts. The discretionary part
// (the install list and its backup are unreadable for the shell user) is
// asserted everywhere. The SELinux part needs an enforcing kernel, the
// SELinux policy of the service in the image and this test running in an
// unprivileged domain; it skips with the unmet condition otherwise.
//
// The in-flight state of the concurrency cases (A AC-1.1/1.2) is observed
// through the growth of the part files of the service: the package endpoint
// of the repository delivers a fresh package as a chunked transfer, so the
// adapter has no length to derive progress from and a fresh download sends
// no DOWNLOADING push before its end. Whether the DOWNLOADING state is also
// visible in the callbacks is checked by its own case, which skips when the
// cloud reports no progress.
//
// The API of the model repository also throttles its callers (HTTP 429) for
// tens of minutes; the cases of change A end a download refused that way at
// once and skip with the unmet condition.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <errno.h>
#include <fcntl.h>
#include <fstream>
#include <functional>
#include <grp.h>
#include <limits.h>
#include <mutex>
#include <signal.h>
#include <sstream>
#include <string>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include <gtest/gtest.h>

#include "common_event_manager.h"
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
constexpr int32_t SERVICE_RESTART_WAIT_SECONDS = 90;
constexpr int32_t DOWNLOAD_TIMEOUT_SECONDS = 180;
// Several transfers share the one link of the device, so a model that is
// downloaded next to others finishes later than alone.
constexpr int32_t SHARED_LINK_TIMEOUT_SECONDS = 360;
// At most this many transfers run at the same time (change A, BR-1).
constexpr size_t IN_FLIGHT_LIMIT = 3;
constexpr int32_t POLL_INTERVAL_MS = 500;
constexpr int32_t SERVICE_KILL_WAIT_SECONDS = 2;
constexpr int32_t KEEPALIVE_SECONDS = 4;
// The Wi-Fi link state needs a moment to propagate to wifi_manager_service
// and to the service's common-event subscriber.
constexpr int32_t WIFI_DOWN_SETTLE_SECONDS = 8;
constexpr int32_t WIFI_UP_SETTLE_SECONDS = 8;
// Time the Wi-Fi framework gets to reconnect by itself before the service restart.
constexpr int32_t WIFI_UP_FIRST_WAIT_SECONDS = 20;
constexpr int32_t WIFI_RECONNECT_WAIT_SECONDS = 60;
constexpr int32_t QUIET_WINDOW_SECONDS = 20;
constexpr uint64_t TOKEN_ID_BASE = 10;
// Pause point of the resume cases: far enough into the package for a resume
// from a non-zero offset, early enough for the pause to land before the end.
constexpr long long PART_MIN_BYTES = 200 * 1024;
const char *DEFAULT_MODEL = "ml_face_isface";
const char *SERVICE_BOX_PATH = "/data/service/el1/public/dcas_service";
const char *SERVICE_PROCESS = "dcas_service";
const char *SETTINGS_DB_PATH =
    "/data/app/el1/0/database/com.ohos.settingsdata/entry/rdb/settingsdata.db";
// Preference file in which the service keeps the status and the installed
// version of every model (PREFERENCE_FILE_NAME of its PreferenceManager).
const char *STATUS_FILE_NAME = "dcasModelStatus";
// A AC-2.3: bytes the part file has to hold before the download request is
// repeated, and how long to wait for that.
constexpr long long RESUBMIT_PART_BYTES = 256 * 1024;
constexpr int32_t RESUBMIT_WAIT_SECONDS = 10;
// A AC-2.2: the failure push reaches this process later than the service
// reacts to the failure, so a waiting task may already have started.
constexpr long long BACKFILL_TOLERANCE_MS = 1000;
const char *CAPTURE_PATH = "/data/local/tmp/mms_flow_capture.txt";

// ---------------------------------------------------------------------------
// Token setup: identical to mms_download_flow_test.cpp (borrows the native
// token of "msdp", which holds the DCAS permissions).
// ---------------------------------------------------------------------------
class SpecNativeToken {
public:
    // Switches this process to the token of the named process. mms_download_flow_test.cpp
    // (same executable) does the same for its own cases; whichever of the two
    // runs second gets its dump refused because the process already runs under
    // the borrowed token, so nothing found means "keep the current token".
    static void Mock(const std::string &process)
    {
        std::string dumpInfo;
        OHOS::Security::AccessToken::AtmToolsParamInfo info;
        info.processName = process;
        OHOS::Security::AccessToken::AccessTokenKit::DumpTokenInfo(info, dumpInfo);
        const std::string key = "\"tokenID\": ";
        size_t pos = dumpInfo.find(key);
        uint64_t mockTokenId = 0;
        if (pos != std::string::npos) {
            pos += key.length();
            while (pos < dumpInfo.length() && dumpInfo[pos] >= '0' && dumpInfo[pos] <= '9') {
                mockTokenId = mockTokenId * TOKEN_ID_BASE + static_cast<uint64_t>(dumpInfo[pos] - '0');
                ++pos;
            }
        }
        if (mockTokenId == 0) {
            printf("[flow-spec] token of '%s' not found, keeping the current token\n", process.c_str());
            return;
        }
        SetSelfTokenID(mockTokenId);
        printf("[flow-spec] using token of '%s': %llu\n", process.c_str(),
            static_cast<unsigned long long>(mockTokenId));
    }
};

class SpecTokenEnvironment : public ::testing::Environment {
public:
    void SetUp() override
    {
        SpecNativeToken::Mock("msdp");
    }
};

struct SpecTokenEnvironmentRegister {
    SpecTokenEnvironmentRegister()
    {
        ::testing::AddGlobalTestEnvironment(new SpecTokenEnvironment());
    }
} g_specTokenEnvRegister;

// ---------------------------------------------------------------------------
// Status callback with an event log
// ---------------------------------------------------------------------------
struct SpecEvent {
    int32_t error = 0;
    ModelStatus status = ModelStatus::UNKNOWN;
    uint8_t progress = 0;
    std::string name;
    std::string version;
};

bool IsTerminalStatus(ModelStatus status)
{
    switch (status) {
        case ModelStatus::READY:
        case ModelStatus::DOWNLOAD_FAILED:
        case ModelStatus::COPY_FAILED:
        case ModelStatus::INSTALL_FAILED:
        case ModelStatus::UNDOWNLOADED:
            return true;
        default:
            return false;
    }
}

using EventPred = std::function<bool(const SpecEvent &)>;

EventPred HasStatus(const std::string &model, ModelStatus status)
{
    return [model, status](const SpecEvent &event) { return event.name == model && event.status == status; };
}

// READY, a pause or a settled failure of the model.
EventPred IsSettled(const std::string &model)
{
    return [model](const SpecEvent &event) {
        if (event.name != model) {
            return false;
        }
        return event.error != E_OK_VALUE || IsTerminalStatus(event.status) ||
               event.status == ModelStatus::DOWNLOAD_PAUSED;
    };
}

class SpecCallback : public ModelStatusCallbackStub {
public:
    ErrCode OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        SpecEvent event;
        event.error = error;
        event.status = info.GetStatus();
        event.progress = info.GetProgress();
        event.name = info.GetName();
        event.version = info.GetVersion();
        events_.push_back(event);
        printf("[flow-spec] callback: model=%s error=%d status=%d progress=%u version=%s\n",
            event.name.c_str(), event.error, static_cast<int>(event.status), static_cast<unsigned>(event.progress),
            event.version.c_str());
        cond_.notify_all();
        return ERR_NONE;
    }

    size_t Count()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return events_.size();
    }

    // Non-blocking variant of Wait: index of the first event at or after
    // startIdx that matches pred, or -1.
    int Find(size_t startIdx, const EventPred &pred, SpecEvent &out)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return FindLocked(startIdx, pred, out) ? lastMatchIdx_ : -1;
    }

    std::vector<SpecEvent> Snapshot()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return events_;
    }

    // Index of the first event at or after startIdx that matches pred, or -1
    // on timeout. Sends a GetInstallInfo keepalive while waiting so samgr
    // does not idle-stop the on-demand service.
    int Wait(size_t startIdx, int32_t timeoutSeconds, const EventPred &pred, SpecEvent &out)
    {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSeconds);
        while (std::chrono::steady_clock::now() < deadline) {
            bool matched = false;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                matched = cond_.wait_for(lock, std::chrono::seconds(KEEPALIVE_SECONDS), [&] {
                    return FindLocked(startIdx, pred, out);
                });
            }
            if (matched) {
                return lastMatchIdx_;
            }
            KeepAlive();
        }
        return -1;
    }

private:
    // Called with mutex_ held; records the index of the match in lastMatchIdx_.
    bool FindLocked(size_t startIdx, const EventPred &pred, SpecEvent &out)
    {
        for (size_t i = startIdx; i < events_.size(); ++i) {
            if (pred(events_[i])) {
                out = events_[i];
                lastMatchIdx_ = static_cast<int>(i);
                return true;
            }
        }
        return false;
    }

    static void KeepAlive()
    {
        ModelDownloadInfo keepalive;
        (void)MMSClient::GetInstance().GetInstallInfo(DEFAULT_MODEL, keepalive);
    }

    std::mutex mutex_;
    std::condition_variable cond_;
    std::vector<SpecEvent> events_;
    int lastMatchIdx_ = -1;
};

// Registers the callback for the models added to it and unregisters them
// when the case ends.
struct CallbackGuard {
    sptr<SpecCallback> cb = sptr<SpecCallback>::MakeSptr();
    std::vector<std::string> models;

    ~CallbackGuard()
    {
        for (const std::string &model : models) {
            ModelDownloadInfo info;
            info.SetName(model);
            (void)MMSClient::GetInstance().UnregisterStatusCallback(info);
        }
    }
};

bool RegisterFor(CallbackGuard &guard, const std::string &model)
{
    ModelDownloadInfo info;
    info.SetName(model);
    int32_t ret = MMSClient::GetInstance().RegisterStatusCallback(info, guard.cb);
    if (ret != E_OK_VALUE) {
        printf("[flow-spec] RegisterStatusCallback(%s) failed, ret=%d\n", model.c_str(), ret);
        return false;
    }
    guard.models.push_back(model);
    return true;
}

// ---------------------------------------------------------------------------
// Environment helpers
// ---------------------------------------------------------------------------
bool RunShell(const std::string &cmd)
{
    std::string full = cmd + " >/dev/null 2>&1";
    return system(full.c_str()) == 0;
}

std::string ReadTextFile(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return std::string();
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

std::string Trim(const std::string &text)
{
    size_t begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        return std::string();
    }
    size_t end = text.find_last_not_of(" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

// Runs cmd with its output captured and returns it.
std::string Capture(const std::string &cmd)
{
    std::string tmp = cmd + " >" + CAPTURE_PATH + " 2>&1";
    (void)system(tmp.c_str());
    return ReadTextFile(CAPTURE_PATH);
}

std::string GetEnv(const char *name)
{
    const char *value = getenv(name);
    return value == nullptr ? std::string() : std::string(value);
}

std::vector<std::string> SplitList(const std::string &text)
{
    std::vector<std::string> items;
    std::istringstream stream(text);
    std::string item;
    while (std::getline(stream, item, ',')) {
        item = Trim(item);
        if (!item.empty()) {
            items.push_back(item);
        }
    }
    return items;
}

long long FileSize(const std::string &path)
{
    struct stat st = {};
    if (stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
        return -1;
    }
    return static_cast<long long>(st.st_size);
}

std::string InstallListPath()
{
    return std::string(SERVICE_BOX_PATH) + "/install_models.json";
}

std::string PartPath(const std::string &model)
{
    return std::string(SERVICE_BOX_PATH) + "/models/" + model + ".zip.part";
}

std::string ZipPath(const std::string &model)
{
    return std::string(SERVICE_BOX_PATH) + "/models/" + model + ".zip";
}

// ---------------------------------------------------------------------------
// Part file sampler (change A)
//
// The adapter derives its progress reports from the Content-Length of the
// response. The package endpoint of the model repository answers a fresh
// download with a chunked transfer (no length), so a fresh download reports
// no progress at all, concurrent or not, and a client sees no DOWNLOADING
// push before its end (resumed transfers carry a length and do report).
// The in-flight state is therefore observed where the bytes land: the part
// file of every model under the service's models directory. A model is
// transferring in a sample when its part file grew within the last
// GROWTH_WINDOW_MS milliseconds.
constexpr int32_t PART_SAMPLE_MS = 250;
constexpr int32_t GROWTH_WINDOW_MS = 1000;

struct PartSample {
    long long ms = 0;               // relative to the first sample
    std::vector<long long> sizes;   // -1: no part file
};

long long SteadyMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

class PartSampler {
public:
    explicit PartSampler(const std::vector<std::string> &models) : models_(models) {}

    ~PartSampler()
    {
        Stop();
    }

    void Start()
    {
        stop_ = false;
        base_ = SteadyMs();
        thread_ = std::thread([this] { Loop(); });
    }

    // Ends the sampling loop and takes one last sample. The model that
    // settles last loses its part file only tens of milliseconds before its
    // READY callback returns the test thread from its wait, which is shorter
    // than the sampling period; without the final sample the end of that
    // transfer would not be in the samples.
    void Stop()
    {
        stop_ = true;
        if (thread_.joinable()) {
            thread_.join();
            TakeSample();
        }
    }

    std::vector<PartSample> Samples() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return samples_;
    }

private:
    void TakeSample()
    {
        PartSample sample;
        sample.ms = SteadyMs() - base_;
        for (const std::string &model : models_) {
            sample.sizes.push_back(FileSize(PartPath(model)));
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            samples_.push_back(sample);
        }
    }

    void Loop()
    {
        while (!stop_) {
            TakeSample();
            std::this_thread::sleep_for(std::chrono::milliseconds(PART_SAMPLE_MS));
        }
    }

    std::vector<std::string> models_;
    std::vector<PartSample> samples_;
    mutable std::mutex mutex_;
    std::thread thread_;
    std::atomic<bool> stop_{false};
    long long base_ = 0;
};

// What the samples say about the transfers, in milliseconds since the first
// sample; -1 when the event was not seen.
struct FlightObservation {
    size_t maxInFlight = 0;
    std::vector<long long> firstPartMs;    // part file seen for the first time
    std::vector<long long> firstGrowthMs;  // part file grew for the first time
    std::vector<long long> finishedMs;     // part file gone after it had existed
    long long firstFinishedMs = -1;
};

FlightObservation ObserveFlights(const std::vector<PartSample> &samples, size_t count)
{
    FlightObservation observation;
    observation.firstPartMs.assign(count, -1);
    observation.firstGrowthMs.assign(count, -1);
    observation.finishedMs.assign(count, -1);
    const size_t window = static_cast<size_t>(GROWTH_WINDOW_MS / PART_SAMPLE_MS);
    for (size_t k = 0; k < samples.size(); ++k) {
        size_t inFlight = 0;
        for (size_t i = 0; i < count; ++i) {
            const long long size = samples[k].sizes[i];
            if (size > 0 && observation.firstPartMs[i] < 0) {
                observation.firstPartMs[i] = samples[k].ms;
            }
            // Grew from sample j-1 to sample j, j inside the window ending at k.
            for (size_t j = (k > window ? k - window : 0) + 1; j <= k; ++j) {
                if (samples[j].sizes[i] > samples[j - 1].sizes[i] && samples[j].sizes[i] > 0) {
                    if (observation.firstGrowthMs[i] < 0) {
                        observation.firstGrowthMs[i] = samples[j].ms;
                    }
                    ++inFlight;
                    break;
                }
            }
            if (size < 0 && observation.firstPartMs[i] >= 0 && observation.finishedMs[i] < 0) {
                observation.finishedMs[i] = samples[k].ms;
            }
        }
        observation.maxInFlight = std::max(observation.maxInFlight, inFlight);
    }
    for (size_t i = 0; i < count; ++i) {
        if (observation.finishedMs[i] >= 0 &&
            (observation.firstFinishedMs < 0 || observation.finishedMs[i] < observation.firstFinishedMs)) {
            observation.firstFinishedMs = observation.finishedMs[i];
        }
    }
    return observation;
}

void PrintFlightObservation(const std::vector<std::string> &models, const FlightObservation &observation)
{
    printf("[flow-spec] samples: part file growth in the same %d ms window, at most %u model(s) transferring\n",
        GROWTH_WINDOW_MS, static_cast<unsigned>(observation.maxInFlight));
    for (size_t i = 0; i < models.size(); ++i) {
        printf("[flow-spec] %s: part file first seen %lld ms, first growth %lld ms, transfer finished %lld ms\n",
            models[i].c_str(), observation.firstPartMs[i], observation.firstGrowthMs[i], observation.finishedMs[i]);
    }
}

// Number of DOWNLOADING pushes of the model that carry a progress below 100:
// what a client sees of the transfer itself.
size_t ProgressPushes(const std::vector<SpecEvent> &events, const std::string &model)
{
    size_t count = 0;
    for (const SpecEvent &item : events) {
        if (item.name == model && item.status == ModelStatus::DOWNLOADING && item.progress < 100) {
            ++count;
        }
    }
    return count;
}

// ---------------------------------------------------------------------------
// End of a download
// ---------------------------------------------------------------------------

// How the wait for READY ended.
enum class ReadyEnd {
    READY,          // the model reached READY
    CLOUD_REFUSED,  // settled with DOWNLOAD_FAILED while the service log shows HTTP 429
    FAILED,         // settled with another state or with an error code
    TIMEOUT,        // still not settled when the wait ran out
};

// Whether the service log carries the status of a refused cloud request. The
// API of the model repository throttles its callers with HTTP 429 for tens of
// minutes, and a download started in such a window fails at once. Best effort:
// the test process runs in the root shell domain and may read the log buffer.
bool CloudRefusedRequests()
{
    const std::string count = Trim(Capture("hilog -x 2>/dev/null | grep -c 'http: 429'"));
    return !count.empty() && count != "0";
}

ReadyEnd WaitReady(CallbackGuard &guard, const std::string &model, SpecEvent &event)
{
    const int idx = guard.cb->Wait(0, SHARED_LINK_TIMEOUT_SECONDS, [model](const SpecEvent &item) {
        return item.name == model && (item.error != E_OK_VALUE || IsTerminalStatus(item.status));
    }, event);
    if (idx < 0) {
        printf("[flow-spec] %s: no READY within %d s\n", model.c_str(), SHARED_LINK_TIMEOUT_SECONDS);
        return ReadyEnd::TIMEOUT;
    }
    if (event.status == ModelStatus::READY && event.error == E_OK_VALUE) {
        return ReadyEnd::READY;
    }
    printf("[flow-spec] %s settled with status=%d error=%d\n", model.c_str(), static_cast<int>(event.status),
        event.error);
    if (event.status == ModelStatus::DOWNLOAD_FAILED && CloudRefusedRequests()) {
        return ReadyEnd::CLOUD_REFUSED;
    }
    return ReadyEnd::FAILED;
}

ReadyEnd WaitAllReady(CallbackGuard &guard, const std::vector<std::string> &models, SpecEvent &event)
{
    for (const std::string &model : models) {
        const ReadyEnd end = WaitReady(guard, model, event);
        if (end != ReadyEnd::READY) {
            return end;
        }
    }
    return ReadyEnd::READY;
}

// Waits for the models to be READY. A download refused by the cloud skips the
// case with the unmet condition instead of failing it; any other end fails it.
#define ASSERT_READY(guard, model)                                                                         \
    do {                                                                                                   \
        SpecEvent endEvent;                                                                                \
        const ReadyEnd end = WaitReady((guard), (model), endEvent);                                        \
        if (end == ReadyEnd::CLOUD_REFUSED) {                                                              \
            GTEST_SKIP() << "condition not met: the cloud refused the download request (HTTP 429 in the "   \
                            "service log: the API of the model repository is throttled); "                 \
                         << endEvent.name << " settled with status=" << static_cast<int>(endEvent.status)  \
                         << " error=" << endEvent.error;                                                    \
        }                                                                                                  \
        ASSERT_EQ(end, ReadyEnd::READY) << endEvent.name;                                                  \
    } while (false)

#define ASSERT_ALL_READY(guard, models)                                                                    \
    do {                                                                                                   \
        SpecEvent endEvent;                                                                                \
        const ReadyEnd end = WaitAllReady((guard), (models), endEvent);                                    \
        if (end == ReadyEnd::CLOUD_REFUSED) {                                                              \
            GTEST_SKIP() << "condition not met: the cloud refused the download requests (HTTP 429 in the "  \
                            "service log: the API of the model repository is throttled); "                 \
                         << endEvent.name << " settled with status=" << static_cast<int>(endEvent.status)  \
                         << " error=" << endEvent.error;                                                    \
        }                                                                                                  \
        ASSERT_EQ(end, ReadyEnd::READY) << endEvent.name;                                                  \
    } while (false)

// Value of the WLAN auto-download switch in the settings database, or
// "<absent>" when the row does not exist.
std::string QueryWlanSwitch()
{
    std::string cmd = std::string("sqlite3 ") + SETTINGS_DB_PATH +
        " \"select VALUE from SETTINGSDATA where KEYWORD='wlan_auto_download_switch';\"";
    std::string value = Trim(Capture(cmd));
    return value.empty() ? std::string("<absent>") : value;
}

ModelDownloadInfo MakeInfo(const std::string &modelName)
{
    ModelDownloadInfo info;
    info.SetName(modelName);
    return info;
}

void KeepAlive()
{
    ModelDownloadInfo info;
    (void)MMSClient::GetInstance().GetInstallInfo(DEFAULT_MODEL, info);
}

// Sleeps while keeping the on-demand service alive.
void KeepAliveWait(int32_t seconds)
{
    for (int32_t elapsed = 1; elapsed <= seconds; ++elapsed) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        if (elapsed % KEEPALIVE_SECONDS == 0) {
            KeepAlive();
        }
    }
}

// Removes the install directory and the persisted records (status and
// installed version) of the given models and restarts the on-demand service so
// that it reloads its state from disk. The records of the other models are kept:
// they live in the same file, and a model whose records are gone reads as "not
// downloaded" again after the restart, even while its files are still there.
void ResetModels(const std::vector<std::string> &models)
{
    // The service keeps its records in memory and writes them back, so it is
    // stopped before its files are changed.
    RunShell(std::string("for p in $(pidof ") + SERVICE_PROCESS + "); do kill $p; done");
    std::this_thread::sleep_for(std::chrono::seconds(SERVICE_KILL_WAIT_SECONDS));
    // RunShell() appends ">/dev/null 2>&1" to the command. A redirection written on
    // that same simple command is overridden after the file was truncated, which
    // emptied the status file at every reset: the service then started with an
    // empty table and every other model read as "not downloaded". The file is
    // therefore written inside a group and the result is checked.
    std::string records = std::string("F=") + SERVICE_BOX_PATH + "/preference_xml/" + STATUS_FILE_NAME +
                          "; [ -f $F ] || exit 0; S=$(cat $F); "
                          "N0=$(printf '%s\\n' \"$S\" | grep -o '<int key=\"' | wc -l); ";
    for (const std::string &model : models) {
        printf("[flow-spec] resetting %s to not-installed state\n", model.c_str());
        RunShell(std::string("rm -rf ") + SERVICE_BOX_PATH + "/models/" + model);
        // A part file left behind by an earlier transfer would turn the fresh
        // download of the case into a resumed one.
        RunShell(std::string("rm -f ") + PartPath(model));
        // The two records of the model: <int key="<model>" value="n"/> and
        // <string key="mms_install_version_<model>">...</string>.
        records += "S=$(printf '%s\\n' \"$S\" | sed -e 's/<int key=\"" + model +
                   "\" value=\"[^\"]*\"\\/>//g' -e 's/<string key=\"mms_install_version_" + model +
                   "\">[^<]*<\\/string>//g'); ";
    }
    // Rewritten in place, so the owner, the mode and the SELinux label of the
    // file stay as the service created them. The rewrite is accepted only if the
    // number of status records decreased by at most the number of the given
    // models and the document is still complete; otherwise the case fails here
    // instead of running against an empty status table.
    records += "N1=$(printf '%s\\n' \"$S\" | grep -o '<int key=\"' | wc -l); "
               "if [ $((N1 - N0)) -le 0 ] && [ $((N1 - (N0 - " +
               std::to_string(models.size()) + "))) -ge 0 ] && printf '%s\\n' \"$S\" | grep -q '</preferences>'; "
               "then { printf '%s\\n' \"$S\" > $F; } || exit 3; grep -q '</preferences>' $F || exit 4; "
               "else exit 5; fi";
    if (!RunShell(records)) {
        ADD_FAILURE() << "the status file was not rewritten as intended; the records of the other models are"
                         " not guaranteed for this case";
    }
    RunShell(std::string("chown -R dcas_service:dcas_service ") + SERVICE_BOX_PATH + "/models");
    // Stopped once more: a process that came up in between would still hold the
    // records that were just removed.
    RunShell(std::string("for p in $(pidof ") + SERVICE_PROCESS + "); do kill $p; done");
    std::this_thread::sleep_for(std::chrono::seconds(SERVICE_KILL_WAIT_SECONDS));
}

void ResetModel(const std::string &model)
{
    ResetModels({model});
}

// Removes the persisted time of the last successful cloud-list fetch while the
// service is stopped, so that the next refresh finds the daily gate open
// (CloudConfigManager::IsRefreshDue). The gate is evaluated before the Wi-Fi
// check: without this step a case about the Wi-Fi gate passes on a device that
// fetched the list less than 24 h ago without ever reaching the gate.
bool MakeCloudRefreshDue()
{
    RunShell(std::string("for p in $(pidof ") + SERVICE_PROCESS + "); do kill $p; done");
    std::this_thread::sleep_for(std::chrono::seconds(SERVICE_KILL_WAIT_SECONDS));
    // The record is a <long key="mms_cloud_refresh_time" value="..."/> element
    // of the file that also holds the status records. The file is rewritten in
    // place (owner, mode and label stay), and only when at most that one
    // record is gone and the document is still complete.
    const std::string key = "<long key=\"mms_cloud_refresh_time\"";
    std::string cmd = std::string("F=") + SERVICE_BOX_PATH + "/preference_xml/" + STATUS_FILE_NAME +
                      "; [ -f $F ] || exit 0; S=$(cat $F); K='" + key +
                      "'; N0=$(printf '%s\\n' \"$S\" | grep -o -F \"$K\" | wc -l); "
                      "S=$(printf '%s\\n' \"$S\" | sed -e 's#'\"$K\"' value=\"[-0-9]*\" */>##g'); "
                      "N1=$(printf '%s\\n' \"$S\" | grep -o -F \"$K\" | wc -l); "
                      "if [ $((N0 - N1)) -le 1 ] && printf '%s\\n' \"$S\" | grep -q '</preferences>'; "
                      "then { printf '%s\\n' \"$S\" > $F; } || exit 3; grep -q '</preferences>' $F || exit 4; "
                      "else exit 5; fi";
    if (!RunShell(cmd)) {
        return false;
    }
    // Stopped once more: a process that came up in between would still hold
    // the record that was just removed.
    RunShell(std::string("for p in $(pidof ") + SERVICE_PROCESS + "); do kill $p; done");
    std::this_thread::sleep_for(std::chrono::seconds(SERVICE_KILL_WAIT_SECONDS));
    return true;
}

// Lines of the current hilog buffer. The batch script clears the buffer when
// the batch starts and enlarges it for the duration of the batch, so a count
// taken from such a line on covers exactly what was logged in between.
long long LogLineCount()
{
    return strtoll(Trim(Capture("hilog -x 2>/dev/null | wc -l")).c_str(), nullptr, 10);
}

// Lines added to the hilog buffer after line `from` that contain the text.
// Lines that left the buffer in spite of its size are not counted.
long long LogCountSince(const std::string &text, long long from)
{
    return strtoll(Trim(Capture("hilog -x 2>/dev/null | tail -n +" + std::to_string(from + 1) +
                                " | grep -c '" + text + "'")).c_str(), nullptr, 10);
}

// Rewrites the persisted installed version of a model to the given value while
// the service is stopped. The model has to be installed (exactly one version
// record); its files are left as they are. Used to establish "installed at an
// older version" for a cloud that no longer offers that version.
bool SeedOlderInstalledVersion(const std::string &model, const std::string &version)
{
    RunShell(std::string("for p in $(pidof ") + SERVICE_PROCESS + "); do kill $p; done");
    std::this_thread::sleep_for(std::chrono::seconds(SERVICE_KILL_WAIT_SECONDS));
    const std::string open = "<string key=\"mms_install_version_" + model + "\">";
    std::string cmd = std::string("F=") + SERVICE_BOX_PATH + "/preference_xml/" + STATUS_FILE_NAME +
                      "; [ -f $F ] || exit 0; S=$(cat $F); K='" + open + "'; V='" + version +
                      "'; N0=$(printf '%s\\n' \"$S\" | grep -o -F \"$K\" | wc -l); [ \"$N0\" -eq 1 ] || exit 6; "
                      "S=$(printf '%s\\n' \"$S\" | sed -e 's#'\"$K\"'[^<]*</string>#'\"$K$V\"'</string>#'); "
                      "printf '%s\\n' \"$S\" | grep -q -F \"$K$V</string>\" || exit 7; "
                      "if printf '%s\\n' \"$S\" | grep -q '</preferences>'; then { printf '%s\\n' \"$S\" > $F; } "
                      "|| exit 3; grep -q '</preferences>' $F || exit 4; else exit 5; fi";
    if (!RunShell(cmd)) {
        return false;
    }
    RunShell(std::string("for p in $(pidof ") + SERVICE_PROCESS + "); do kill $p; done");
    std::this_thread::sleep_for(std::chrono::seconds(SERVICE_KILL_WAIT_SECONDS));
    return true;
}

// Kills the service process; samgr re-spawns it on the next IPC.
void RestartService()
{
    RunShell(std::string("for p in $(pidof ") + SERVICE_PROCESS + "); do kill $p; done");
    std::this_thread::sleep_for(std::chrono::seconds(SERVICE_KILL_WAIT_SECONDS));
}

// Waits until the service answers GetInstallInfo for the model again: E_OK
// (installed) or a "known model, nothing installed / not listed" answer.
bool WaitServiceReady(const std::string &model, ModelDownloadInfo &info)
{
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(SERVICE_RESTART_WAIT_SECONDS);
    while (std::chrono::steady_clock::now() < deadline) {
        int32_t ret = MMSClient::GetInstance().GetInstallInfo(model, info);
        if (ret == E_OK_VALUE || ret == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL) ||
            ret == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)) {
            printf("[flow-spec] service back, GetInstallInfo(%s) ret=%d status=%d\n", model.c_str(), ret,
                static_cast<int>(info.GetStatus()));
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(POLL_INTERVAL_MS));
    }
    printf("[flow-spec] service did not come back within %ds\n", SERVICE_RESTART_WAIT_SECONDS);
    return false;
}

bool WifiHasIp()
{
    return system("ifconfig wlan0 2>/dev/null | grep -q 'inet '") == 0;
}

// Makes sure wlan0 is up and has an address, then lets the Wi-Fi link state
// settle before the case relies on it.
bool EnsureWifiUp()
{
    if (!WifiHasIp()) {
        RunShell("ifconfig wlan0 up");
        auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::seconds(WIFI_RECONNECT_WAIT_SECONDS);
        while (std::chrono::steady_clock::now() < deadline) {
            if (WifiHasIp()) {
                break;
            }
            KeepAliveWait(1);
        }
        if (!WifiHasIp()) {
            printf("[flow-spec] wlan0 did not get an address\n");
            return false;
        }
    }
    KeepAliveWait(WIFI_UP_SETTLE_SECONDS);
    return true;
}

bool WifiDown()
{
    printf("[flow-spec] taking wlan0 down\n");
    return RunShell("ifconfig wlan0 down");
}

// Waits until wlan0 has an IPv4 address.
bool WaitForWifiAddress(int32_t timeoutSeconds)
{
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSeconds);
    while (std::chrono::steady_clock::now() < deadline) {
        if (WifiHasIp()) {
            return true;
        }
        KeepAliveWait(1);
    }
    return false;
}

// Brings wlan0 up again and waits for the reconnect (address assigned, then
// a settle time for the Wi-Fi connect common event).
bool WifiUpAndWait()
{
    printf("[flow-spec] bringing wlan0 up\n");
    RunShell("ifconfig wlan0 up");
    if (!WaitForWifiAddress(WIFI_UP_FIRST_WAIT_SECONDS)) {
        // The Wi-Fi framework of the device does not connect again by itself
        // when the interface was down for a longer time (wpa_supplicant stays
        // "disconnected, do not scan"). Restarting the service takes the same
        // path as at boot and connects to the saved network.
        printf("[flow-spec] no address after up, restarting wifi_manager_service\n");
        RunShell("service_control stop wifi_manager_service");
        KeepAliveWait(2);
        RunShell("service_control start wifi_manager_service");
    }
    const bool hasIp = WaitForWifiAddress(WIFI_RECONNECT_WAIT_SECONDS);
    printf("[flow-spec] wlan0 address %s after up\n", hasIp ? "assigned" : "NOT assigned");
    KeepAliveWait(WIFI_UP_SETTLE_SECONDS);
    return hasIp;
}

// Brings wlan0 back up when a case returns early: a failed ASSERT skips the
// restore step at the end of the case. Does nothing while the interface has an
// address.
struct WifiRestoreGuard {
    ~WifiRestoreGuard()
    {
        if (!WifiHasIp()) {
            printf("[flow-spec] early return: bringing wlan0 up again\n");
            (void)WifiUpAndWait();
        }
    }
};

// Waits until the part file holds at least `bytes` or the model settles.
// Returns 1 when the part file is ready; 0 when the model reached READY
// first (the package is too small to be interrupted); -1 when it settled
// another way or nothing happened in time (`event` describes the outcome).
// The file is sampled every 5 ms: the transfer of a small package lasts a
// few seconds only, so no blocking wait may skip it.
int WaitPartOrSettled(SpecCallback &cb, const std::string &model, const std::string &partPath, long long bytes,
    SpecEvent &event)
{
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(DOWNLOAD_TIMEOUT_SECONDS);
    int32_t waitedMs = 0;
    while (std::chrono::steady_clock::now() < deadline) {
        if (FileSize(partPath) >= bytes) {
            return 1;
        }
        if (cb.Find(0, IsSettled(model), event) >= 0) {
            return event.error == E_OK_VALUE && event.status == ModelStatus::READY ? 0 : -1;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        waitedMs += 5;
        if (waitedMs >= KEEPALIVE_SECONDS * 1000) {
            waitedMs = 0;
            KeepAlive();
        }
    }
    return -1;
}

// Samples the size of a file every 2 ms while running. Min() is the smallest
// size seen (ignoring the moments where the file does not exist), so a
// resume that continues a part file never reports a value below the size it
// started from, while a restart from zero passes through a much smaller one.
class SizeMonitor {
public:
    explicit SizeMonitor(std::string path) : path_(std::move(path)) {}

    // A monitor left behind by an early return (failed ASSERT) is stopped
    // here; its sampling thread must not outlive the object.
    ~SizeMonitor()
    {
        Stop();
    }

    SizeMonitor(const SizeMonitor &) = delete;
    SizeMonitor &operator=(const SizeMonitor &) = delete;

    void Start()
    {
        Stop();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_ = false;
        }
        min_ = LLONG_MAX;
        max_ = -1;
        samples_ = 0;
        trace_.clear();
        thread_ = std::thread([this] { Run(); });
    }

    void Stop()
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!thread_.joinable()) {
                return;
            }
            stop_ = true;
        }
        thread_.join();
    }

    long long Min() const { return min_; }
    // Milliseconds after Start() at which the file was seen for the first
    // time; -1 when it was never seen.
    long long FirstSeenMs() const
    {
        return trace_.empty() ? -1 : trace_.front().first;
    }
    long long Max() const { return max_; }
    long long Samples() const { return samples_; }

private:
    void Run()
    {
        const auto started = std::chrono::steady_clock::now();
        while (true) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (stop_) {
                    return;
                }
            }
            long long size = FileSize(path_);
            if (size >= 0) {
                min_ = std::min(min_, size);
                max_ = std::max(max_, size);
                ++samples_;
                const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - started).count();
                trace_.emplace_back(static_cast<long long>(ms), size);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }

    std::string path_;
    std::thread thread_;
    std::mutex mutex_;
    bool stop_ = false;
    long long min_ = LLONG_MAX;
    long long max_ = -1;
    long long samples_ = 0;
    std::vector<std::pair<long long, long long>> trace_;
};

// Overwrites bytesToFlip bytes in the middle of the file with a pattern.
bool CorruptFile(const std::string &path, long long offset, long long bytesToFlip)
{
    FILE *file = fopen(path.c_str(), "r+b");
    if (file == nullptr) {
        return false;
    }
    if (fseek(file, static_cast<long>(offset), SEEK_SET) != 0) {
        fclose(file);
        return false;
    }
    std::string pattern(static_cast<size_t>(bytesToFlip), static_cast<char>(0xA5));
    size_t written = fwrite(pattern.data(), 1, pattern.size(), file);
    fclose(file);
    return written == pattern.size();
}

// ---------------------------------------------------------------------------
// Wi-Fi loss simulation (C AC-1.2)
//
// An access point going away looks like this to the service: the cloud
// stops answering (the transfer stalls, nothing fails right away) and the
// Wi-Fi connection-state common event reports DISCONNECTED. Taking wlan0
// down is different: the kernel reports an error on the sockets at once,
// so the transfer fails within a second, earlier than the service handles
// the Wi-Fi event (it processes the event one second late). The cases
// therefore stall the path to the cloud with a firewall rule and publish
// the connection-state event themselves.
//
// The event is a system common event: only a process holding a native
// token may publish it (the common event service refuses the root shell
// and its "cem" tool). This executable runs under the borrowed native
// token of "msdp", which qualifies.
// ---------------------------------------------------------------------------
// CommonEventSupport::COMMON_EVENT_WIFI_CONN_STATE
const char *WIFI_CONN_STATE_EVENT = "usual.event.wifi.CONN_STATE";
// OHOS::Wifi::ConnState (wifi_msg.h): SCANNING 0, CONNECTING 1,
// AUTHENTICATING 2, OBTAINING_IPADDR 3, CONNECTED 4, DISCONNECTING 5,
// DISCONNECTED 6.
constexpr int32_t WIFI_STATE_CONNECTED = 4;
constexpr int32_t WIFI_STATE_DISCONNECTED = 6;
// Packets from wlan0 to the HTTPS port are dropped: the cloud is gone for
// every process of the device while the rule exists.
const char *CLOUD_STALL_RULE_ADD = "iptables -I OUTPUT 1 -o wlan0 -p tcp --dport 443 -j DROP";
const char *CLOUD_STALL_RULE_DEL = "iptables -D OUTPUT -o wlan0 -p tcp --dport 443 -j DROP";

// Publishes the Wi-Fi connection-state event with the given state code.
bool PublishWifiState(int32_t state)
{
    AAFwk::Want want;
    want.SetAction(WIFI_CONN_STATE_EVENT);
    EventFwk::CommonEventData data;
    data.SetWant(want);
    data.SetCode(state);
    EventFwk::CommonEventPublishInfo publishInfo;
    publishInfo.SetOrdered(false);
    publishInfo.SetSticky(false);
    const bool published = EventFwk::CommonEventManager::PublishCommonEvent(data, publishInfo);
    printf("[flow-spec] published %s code=%d: %s\n", WIFI_CONN_STATE_EVENT, state, published ? "accepted" : "REFUSED");
    return published;
}

bool StallCloud()
{
    const bool ok = RunShell(CLOUD_STALL_RULE_ADD);
    printf("[flow-spec] path to the cloud stalled by a firewall rule: %s\n", ok ? "yes" : "NO");
    return ok;
}

bool ReleaseCloud()
{
    const bool ok = RunShell(CLOUD_STALL_RULE_DEL);
    printf("[flow-spec] firewall rule removed: %s\n", ok ? "yes" : "NO");
    return ok;
}

// Removes the firewall rule when the case leaves before releasing the
// cloud itself.
struct CloudStallGuard {
    bool armed = false;

    ~CloudStallGuard()
    {
        if (armed) {
            (void)RunShell(CLOUD_STALL_RULE_DEL);
        }
    }
};

// ---------------------------------------------------------------------------
// Unprivileged reader (C AC-1.4)
//
// The installed model files are readable for every user under the
// discretionary rules (the model consumer loads them through the path
// reported by GetInstallInfo); the install list and its backup are
// readable by the service alone (0700). The reader drops root (shell
// user, no supplementary groups, no capabilities) and reports the errno
// of every open through a pipe. Its SELinux domain is the domain of this
// process.
// ---------------------------------------------------------------------------
constexpr mode_t SHELL_UID = 2000;
const char *SHELL_DOMAIN = "u:r:shell:s0";
// Shapes of the capset(2) call of Linux.
constexpr uint32_t READER_CAP_VERSION = 0x20080522;  // _LINUX_CAPABILITY_VERSION_3
struct ReaderCapHeader {
    uint32_t version;
    int32_t pid;
};
struct ReaderCapData {
    uint32_t effective;
    uint32_t permitted;
    uint32_t inheritable;
};

// Gives up every capability: the bounding set first (that needs a
// capability itself), then the permitted, effective and inheritable sets.
// The kernel of the device lets a process that gives up uid 0 keep its
// capabilities (seen with the root shell of hdc), so switching to the shell
// user alone leaves a reader that may override the discretionary rules.
bool DropCapabilities()
{
    for (unsigned long cap = 0; cap < 64; ++cap) {
        if (prctl(PR_CAPBSET_DROP, cap, 0UL, 0UL, 0UL) != 0 && errno == EINVAL) {
            break;
        }
    }
    (void)prctl(PR_SET_NO_NEW_PRIVS, 1UL, 0UL, 0UL, 0UL);
    ReaderCapHeader header = { READER_CAP_VERSION, 0 };
    ReaderCapData data[2] = {};
    return syscall(SYS_capset, &header, data) == 0;
}

// The identity and capability lines of /proc/self/status, for the record
// of what the unprivileged reader really is.
std::string ReaderCredentials()
{
    static const char *const prefixes[] = { "Uid:", "Gid:", "Groups:", "CapInh:", "CapPrm:", "CapEff:", "CapBnd:",
        "CapAmb:" };
    std::string report;
    const std::string text = ReadTextFile("/proc/self/status");
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            end = text.size();
        }
        const std::string line = text.substr(start, end - start);
        for (const char *prefix : prefixes) {
            if (line.compare(0, strlen(prefix), prefix) == 0) {
                report += line + "\n";
                break;
            }
        }
        start = end + 1;
    }
    if (report.empty()) {
        report = "/proc/self/status could not be read\n";
    }
    return report;
}

// Opens each file read-only as the shell user. Returns false when the
// privileges could not be dropped; otherwise errors[i] is 0 when the open
// succeeded and the errno otherwise, and "credentials" holds the identity
// and capability lines the reader saw in its own /proc/self/status.
bool ReadAsShellUser(const std::vector<std::string> &files, std::vector<int> &errors, std::string &credentials)
{
    errors.assign(files.size(), 0);
    credentials.clear();
    int fds[2] = { -1, -1 };
    if (pipe(fds) != 0) {
        return false;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return false;
    }
    if (pid == 0) {
        close(fds[0]);
        // Clearing the supplementary groups needs CAP_SETGID. A process that
        // already runs unprivileged (the shell domain of an Enforcing device)
        // does not have it and gets EPERM; that is accepted, because such a
        // process has no supplementary groups to drop that would matter.
        const bool groupsCleared = setgroups(0, nullptr) == 0 || errno == EPERM;
        const bool dropped = groupsCleared && setgid(SHELL_UID) == 0 && setuid(SHELL_UID) == 0 &&
                             getuid() == SHELL_UID && DropCapabilities();
        std::vector<int> result(files.size(), 0);
        if (dropped) {
            for (size_t i = 0; i < files.size(); ++i) {
                int fd = open(files[i].c_str(), O_RDONLY);
                if (fd < 0) {
                    result[i] = errno;
                } else {
                    close(fd);
                }
            }
        }
        std::string payload(reinterpret_cast<const char *>(result.data()), result.size() * sizeof(int));
        payload += ReaderCredentials();
        size_t offset = 0;
        while (offset < payload.size()) {
            ssize_t written = write(fds[1], payload.data() + offset, payload.size() - offset);
            if (written <= 0) {
                break;
            }
            offset += static_cast<size_t>(written);
        }
        close(fds[1]);
        _exit(dropped ? 0 : 1);
    }
    close(fds[1]);
    std::string payload;
    char buffer[512];
    ssize_t got = 0;
    while ((got = read(fds[0], buffer, sizeof(buffer))) > 0) {
        payload.append(buffer, static_cast<size_t>(got));
    }
    close(fds[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    const size_t count = errors.size() * sizeof(int);
    if (payload.size() < count) {
        return false;
    }
    credentials = payload.substr(count);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        return false;
    }
    memcpy(errors.data(), payload.data(), count);
    return true;
}

// 1 when SELinux enforces, 0 when it is permissive, -1 when unknown.
int SelinuxEnforcing()
{
    const std::string value = Trim(ReadTextFile("/sys/fs/selinux/enforce"));
    return value.empty() ? -1 : (value == "0" ? 0 : 1);
}

bool IsKnownModel(const std::string &model)
{
    ModelDownloadInfo info;
    int32_t ret = MMSClient::GetInstance().GetInstallInfo(model, info);
    return ret == E_OK_VALUE || ret == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL);
}

int ErrorOf(const std::string &what, int32_t ret)
{
    printf("[flow-spec] %s ret=%d\n", what.c_str(), ret);
    return ret;
}

// Downloads the model (fresh or not installed) and waits for READY.
bool BringToReady(const CallbackGuard &guard, const std::string &model)
{
    ModelDownloadInfo info;
    int32_t ret = MMSClient::GetInstance().GetInstallInfo(model, info);
    if (ret == E_OK_VALUE && info.GetStatus() == ModelStatus::READY) {
        return true;
    }
    size_t cursor = guard.cb->Count();
    if (ErrorOf("Download(" + model + ")", MMSClient::GetInstance().Download(MakeInfo(model))) != E_OK_VALUE) {
        return false;
    }
    SpecEvent event;
    return guard.cb->Wait(cursor, DOWNLOAD_TIMEOUT_SECONDS, HasStatus(model, ModelStatus::READY), event) >= 0;
}

// The version an update case records as installed before the update. The
// cloud used for the verification no longer offers v2.0.0, so the record is
// written instead of being installed from the cloud; another value can be
// given in MMS_FLOW_UPDATE_OLD_VERSION.
std::string OlderVersionForUpdate()
{
    const std::string value = Trim(GetEnv("MMS_FLOW_UPDATE_OLD_VERSION"));
    return value.empty() ? std::string("v2.0.0") : value;
}

// Establishes "installed at an older version than the cloud offers" for a
// model: when the model is not installed (READY), its current cloud version is
// installed first; then the persisted installed version is rewritten to
// `older` (SeedOlderInstalledVersion). A case that does this does not depend
// on what an earlier case of the batch left behind. The service is left
// stopped and starts again on the next request, so a callback has to be
// registered afterwards.
bool EstablishInstalledAtOlderVersion(const std::string &model, const std::string &older)
{
    ModelDownloadInfo info;
    if (MMSClient::GetInstance().GetInstallInfo(model, info) != E_OK_VALUE ||
        info.GetStatus() != ModelStatus::READY) {
        printf("[flow-spec] %s is not installed at READY: installing the current cloud version first\n",
            model.c_str());
        // Polled, because no callback is registered at this point.
        if (ErrorOf("Download (seed install)", MMSClient::GetInstance().Download(MakeInfo(model))) != E_OK_VALUE) {
            return false;
        }
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(DOWNLOAD_TIMEOUT_SECONDS);
        while (std::chrono::steady_clock::now() < deadline) {
            (void)MMSClient::GetInstance().GetInstallInfo(model, info);
            if (info.GetStatus() == ModelStatus::READY) {
                break;
            }
            if (info.GetStatus() == ModelStatus::DOWNLOAD_FAILED ||
                info.GetStatus() == ModelStatus::INSTALL_FAILED) {
                printf("[flow-spec] the seed download of %s ended in status %d\n", model.c_str(),
                    static_cast<int>(info.GetStatus()));
                return false;
            }
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        if (info.GetStatus() != ModelStatus::READY) {
            printf("[flow-spec] the seed download of %s did not reach READY in time\n", model.c_str());
            return false;
        }
    }
    printf("[flow-spec] %s installed; its persisted version is now recorded as %s (older than the cloud version)\n",
        model.c_str(), older.c_str());
    return SeedOlderInstalledVersion(model, older);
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
    ASSERT_READY(guard, model);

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

    ASSERT_READY(guard, model);
    afterResubmit.Stop();
    printf("[flow-spec] part size at the repeated request=%lld, smallest size seen afterwards=%lld (%lld samples)\n",
        sizeAtResubmit, afterResubmit.Min(), afterResubmit.Samples());
    if (sizeAtResubmit >= RESUBMIT_PART_BYTES) {
        EXPECT_GE(afterResubmit.Min(), sizeAtResubmit) << "the part file shrank after the repeated request";
    } else {
        printf("[flow-spec] the transfer had not written %lld bytes before it ended; the size check does not apply\n",
            RESUBMIT_PART_BYTES);
    }

    std::vector<SpecEvent> events = guard.cb->Snapshot();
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
//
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
    const std::string wlanSwitch = QueryWlanSwitch();
    const bool switchOn = wlanSwitch == "1";
    printf("[flow-spec] wlan_auto_download_switch=%s\n", wlanSwitch.c_str());
    (void)RunShell(CLOUD_STALL_RULE_DEL);  // nothing left behind by an aborted run
    CloudStallGuard stallGuard;
    ResetModel(model);
    ModelDownloadInfo info;
    ASSERT_TRUE(WaitServiceReady(model, info));
    CallbackGuard guard;
    ASSERT_TRUE(RegisterFor(guard, model));

    ASSERT_EQ(ErrorOf("Download#1", MMSClient::GetInstance().Download(MakeInfo(model))), E_OK_VALUE);
    SpecEvent event;
    // The task has to be caught while it is still transferring.
    const std::string part = PartPath(model);
    int partState = WaitPartOrSettled(*guard.cb, model, part, PART_MIN_BYTES, event);
    if (partState == 0) {
        GTEST_SKIP() << "the package finished before it could be parked (needs a larger package)";
    }
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES
                           << " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);

    // The access point goes away.
    ASSERT_TRUE(StallCloud());
    stallGuard.armed = true;
    ASSERT_TRUE(PublishWifiState(WIFI_STATE_DISCONNECTED));
    ASSERT_GE(guard.cb->Wait(0, QUIET_WINDOW_SECONDS, IsSettled(model), event), 0)
        << "nothing happened after the Wi-Fi loss";
    if (event.status == ModelStatus::READY) {
        GTEST_SKIP() << "the package finished before the Wi-Fi loss took effect (needs a larger package)";
    }
    ASSERT_EQ(event.status, ModelStatus::DOWNLOAD_PAUSED) << "error=" << event.error;
    const long long parkedSize = FileSize(part);
    printf("[flow-spec] parked, part size=%lld\n", parkedSize);
    ASSERT_GE(parkedSize, 0);

    // The access point is back.
    ASSERT_TRUE(ReleaseCloud());
    stallGuard.armed = false;
    ASSERT_TRUE(PublishWifiState(WIFI_STATE_CONNECTED));
    size_t cursor = guard.cb->Count();
    int resumedIdx = guard.cb->Wait(cursor, QUIET_WINDOW_SECONDS, HasStatus(model, ModelStatus::DOWNLOADING), event);
    std::vector<std::string> sampledModels = { model };
    PartSampler sampler(sampledModels);
    if (!switchOn) {
        // Automatic resume is gated on the switch: the task stays parked.
        EXPECT_LT(resumedIdx, 0) << "the reconnect event resumed the parked task although the switch is off";
        EXPECT_EQ(FileSize(part), parkedSize);
        cursor = guard.cb->Count();

        // The business resumes the parked task. Its progress continues from
        // the stored offset: the part file is never cut back.
        sampler.Start();
        const bool viaDownload = entry == "Download";
        printf("[flow-spec] explicit entry=%s\n", entry.c_str());
        int32_t ret = ErrorOf(entry + " (parked)", viaDownload ? MMSClient::GetInstance().Download(MakeInfo(model))
                                                              : MMSClient::GetInstance().Resume(MakeInfo(model)));
        EXPECT_TRUE(ret == E_OK_VALUE || (!viaDownload && ret == static_cast<int32_t>(MMSError::E_INVALID_STATE)))
            << entry << " ret=" << ret;
        resumedIdx = guard.cb->Wait(cursor, QUIET_WINDOW_SECONDS, HasStatus(model, ModelStatus::DOWNLOADING), event);
        EXPECT_GE(resumedIdx, 0) << "the explicit " << entry << " did not restart the parked download";
    } else {
        EXPECT_GE(resumedIdx, 0) << "with the switch on the reconnect event resumes the parked task";
    }

    ASSERT_GE(guard.cb->Wait(cursor, DOWNLOAD_TIMEOUT_SECONDS, HasStatus(model, ModelStatus::READY), event), 0);
    sampler.Stop();
    if (!switchOn) {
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
        EXPECT_GE(smallest, parkedSize) << "the resumed download started over instead of continuing from the breakpoint";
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
        GTEST_SKIP() << "parked: the cloud has to list >= 3 distinct HTTPS models (MMS_FLOW_MODELS), found "
                   << listed.size();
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
    ASSERT_ALL_READY(guard, models);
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
        EXPECT_LT(observation.firstGrowthMs[i], observation.firstFinishedMs)
            << models[i] << " started only after another model finished";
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
        GTEST_SKIP() << "parked: the cloud has to list >= 3 distinct HTTPS models (MMS_FLOW_MODELS), found "
                   << listed.size();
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
    ASSERT_READY(probe, models[0]);
    const size_t probePushes = ProgressPushes(probe.cb->Snapshot(), models[0]);
    printf("[flow-spec] fresh download of %s: %u DOWNLOADING push(es) below 100%%\n", models[0].c_str(),
        static_cast<unsigned>(probePushes));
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
    ASSERT_ALL_READY(guard, models);
    std::vector<SpecEvent> events = guard.cb->Snapshot();
    int firstSettled = -1;
    for (size_t i = 0; i < events.size(); ++i) {
        if (IsTerminalStatus(events[i].status)) {
            firstSettled = static_cast<int>(i);
            break;
        }
    }
    ASSERT_GE(firstSettled, 0);
    for (const std::string &model : models) {
        int downloadingIdx = -1;
        for (size_t i = 0; i < events.size(); ++i) {
            if (events[i].name == model && events[i].status == ModelStatus::DOWNLOADING && events[i].progress < 100) {
                downloadingIdx = static_cast<int>(i);
                break;
            }
        }
        EXPECT_GE(downloadingIdx, 0) << model << " never reported DOWNLOADING";
        EXPECT_LT(downloadingIdx, firstSettled) << model << " reported DOWNLOADING only after a model settled";
    }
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
        GTEST_SKIP() << "parked: the cloud has to list >= 5 distinct HTTPS models (MMS_FLOW_MODELS), found "
                   << listed.size();
    }
    std::vector<std::string> models(listed.begin(), listed.begin() + 5);
    // The two waiting tasks are submitted in reverse lexicographic order: a
    // backfill that follows the model name instead of the acceptance order
    // then starts them the wrong way round.
    if (models[IN_FLIGHT_LIMIT] < models[IN_FLIGHT_LIMIT + 1]) {
        std::swap(models[IN_FLIGHT_LIMIT], models[IN_FLIGHT_LIMIT + 1]);
    }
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
    ASSERT_ALL_READY(guard, models);
    sampler.Stop();

    const FlightObservation observation = ObserveFlights(sampler.Samples(), models.size());
    PrintFlightObservation(models, observation);
    ASSERT_GE(observation.firstFinishedMs, 0);
    EXPECT_LE(observation.maxInFlight, IN_FLIGHT_LIMIT);
    for (size_t i = 0; i < models.size(); ++i) {
        EXPECT_GE(observation.finishedMs[i], 0) << models[i] << " did not finish";
    }
    for (size_t i = 0; i < IN_FLIGHT_LIMIT && i < models.size(); ++i) {
        EXPECT_GE(observation.firstGrowthMs[i], 0) << models[i] << " never transferred";
        EXPECT_LT(observation.firstGrowthMs[i], observation.firstFinishedMs)
            << models[i] << " was not admitted directly";
    }
    for (size_t i = IN_FLIGHT_LIMIT; i < models.size(); ++i) {
        EXPECT_GE(observation.firstPartMs[i], 0) << models[i] << " never started";
        EXPECT_GE(observation.firstPartMs[i], observation.firstFinishedMs)
            << models[i] << " started before a slot became free";
        if (i > IN_FLIGHT_LIMIT) {
            EXPECT_GE(observation.firstPartMs[i], observation.firstPartMs[i - 1])
                << models[i] << " overtook the waiting queue";
            // Equal sample times would leave the order undecided: the case
            // does not count as passed then.
            EXPECT_GT(observation.firstPartMs[i], observation.firstPartMs[i - 1])
                << models[i - 1] << " and " << models[i] << " started within one sample of " << PART_SAMPLE_MS
                << " ms; the backfill order is not separable in this run";
        }
    }
    // The first backfill uses a slot that a finished transfer freed: at least
    // one of the directly admitted transfers had finished when the fourth task
    // started, and not all three, so the number of transfers in flight went
    // back towards the limit while the others were still running. An
    // implementation without admission starts the waiting tasks before any
    // transfer has finished.
    size_t finishedBeforeBackfill = 0;
    for (size_t i = 0; i < IN_FLIGHT_LIMIT; ++i) {
        if (observation.finishedMs[i] >= 0 && observation.finishedMs[i] <= observation.firstPartMs[IN_FLIGHT_LIMIT]) {
            ++finishedBeforeBackfill;
        }
    }
    printf("[flow-spec] transfers finished when the first waiting task started: %zu of %zu (in flight then: %zu)\n",
        finishedBeforeBackfill, IN_FLIGHT_LIMIT, IN_FLIGHT_LIMIT - finishedBeforeBackfill + 1);
    EXPECT_GE(finishedBeforeBackfill, 1u) << "a waiting task started before any transfer had finished";
    EXPECT_LT(finishedBeforeBackfill, IN_FLIGHT_LIMIT)
        << "the waiting tasks were not started before all three transfers had finished";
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
        GTEST_SKIP() << "parked: the cloud has to list >= 6 distinct HTTPS models (MMS_FLOW_MODELS), found "
                   << listed.size();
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
    ASSERT_ALL_READY(guard, accepted);
    std::vector<SpecEvent> events = guard.cb->Snapshot();
    for (const SpecEvent &item : events) {
        EXPECT_NE(item.name, models[5]) << "the rejected model was queued after all";
    }

    // Once the queue has drained the model is accepted again.
    ASSERT_EQ(ErrorOf("Download " + models[5], MMSClient::GetInstance().Download(MakeInfo(models[5]))), E_OK_VALUE);
    ASSERT_READY(guard, models[5]);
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
    std::vector<std::string> models = {broken};
    for (const std::string &model : listed) {
        // The broken route, two transfers that have to survive it and two
        // waiting tasks whose backfill order can be observed.
        if (model != broken && models.size() < 5) {
            models.push_back(model);
        }
    }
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
    const long long failureMs = static_cast<long long>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startedAt).count());
    ASSERT_GE(failedIdx, 0) << "the broken route did not report DOWNLOAD_FAILED";
    EXPECT_EQ(event.error, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED));
    printf("[flow-spec] failure seen at %lld ms; waiting part files first seen at %lld ms and %lld ms\n", failureMs,
        waiting3.FirstSeenMs(), waiting4.FirstSeenMs());
    // The waiting tasks started only after the failure and in acceptance order.
    EXPECT_GE(waiting3.FirstSeenMs(), failureMs - BACKFILL_TOLERANCE_MS)
        << models[3] << " started before the failure";
    EXPECT_GE(waiting4.FirstSeenMs(), failureMs - BACKFILL_TOLERANCE_MS)
        << models[4] << " started before the failure";
    EXPECT_LE(waiting3.FirstSeenMs(), waiting4.FirstSeenMs()) << models[4] << " was started before " << models[3];

    // The two other transfers keep their progress: their part files never get
    // smaller than they were when the failure was seen.
    const long long size1 = FileSize(PartPath(models[1]));
    const long long size2 = FileSize(PartPath(models[2]));
    SizeMonitor survivor1(PartPath(models[1]));
    SizeMonitor survivor2(PartPath(models[2]));
    if (size1 >= 0) {
        survivor1.Start();
    }
    if (size2 >= 0) {
        survivor2.Start();
    }
    for (size_t i = 1; i < models.size(); ++i) {
        ASSERT_GE(guard.cb->Wait(0, DOWNLOAD_TIMEOUT_SECONDS, HasStatus(models[i], ModelStatus::READY), event), 0)
            << models[i];
    }
    survivor1.Stop();
    survivor2.Stop();
    if (size1 >= 0) {
        EXPECT_GE(survivor1.Min(), size1) << models[1] << " lost progress when " << broken << " failed";
    }
    if (size2 >= 0) {
        EXPECT_GE(survivor2.Min(), size2) << models[2] << " lost progress when " << broken << " failed";
    }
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
    EXPECT_EQ(LogCountSince("Cloud config refresh failed: could not fetch", log0), 0)
        << "the cloud list was requested without Wi-Fi";
    EXPECT_EQ(LogCountSince("Cloud config refresh skipped: not due", log0), 0)
        << "the daily gate came before the Wi-Fi check";
    const long long log1 = LogLineCount();

    RestartService();
    ASSERT_TRUE(WaitServiceReady(model, info));
    KeepAliveWait(QUIET_WINDOW_SECONDS);
    EXPECT_EQ(ReadTextFile(InstallListPath()), before) << "the offline restart changed the list";
    int32_t ret = ErrorOf("GetInstallInfo (offline)", MMSClient::GetInstance().GetInstallInfo(model, info));
    EXPECT_TRUE(ret == E_OK_VALUE || ret == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL));
    // The restart alone stopped at the Wi-Fi gate as well.
    EXPECT_GE(LogCountSince("Cloud config refresh skipped: Wi-Fi not connected", log1), 1) << "the service restart did not reach the Wi-Fi gate";
    EXPECT_EQ(LogCountSince("Cloud config refresh failed: could not fetch", log1), 0)
        << "the cloud list was requested without Wi-Fi";
    EXPECT_EQ(LogCountSince("Cloud config refresh finished: support_models.json fetched and merged", log0), 0)
        << "a cloud list was fetched and merged without Wi-Fi";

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
    EXPECT_EQ(FileSize(std::string(SERVICE_BOX_PATH) + "/models/" + model), -1)
        << "GetInstallInfo created an install directory";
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
    EXPECT_GE(LogCountSince("Cloud config refresh failed: support_models.json fetched but is invalid JSON", log0), 1)
        << "the illegal list was not fetched, or it was not rejected";
    EXPECT_EQ(LogCountSince("Cloud config refresh finished: support_models.json fetched and merged", log0), 0)
        << "a list was merged although the cloud serves an illegal list";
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
    const std::string model = GetEnv("MMS_FLOW_UPDATE_MODEL").empty() ? std::string(DEFAULT_MODEL)
                                                                      : GetEnv("MMS_FLOW_UPDATE_MODEL");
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
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
    EXPECT_NE(info.GetVersion(), installed);
    EXPECT_EQ(info.GetVersion(), ready.version);
    // The installed version is the one CheckUpdate reported.
    EXPECT_FALSE(checkInfo.GetVersion().empty());
    EXPECT_EQ(info.GetVersion(), checkInfo.GetVersion());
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
    EXPECT_FALSE(isUpdateAvailable) << "the cloud offers " << checkInfo.GetVersion() << " to a device with "
                                    << installed;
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
    EXPECT_GE(LogCountSince("Wlan unavailable, no need precess NETWORK_ONLY_WIFI task", gateLog0), 1)
        << "the Wi-Fi gate of the service did not see the request";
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
        GTEST_SKIP() << "condition not met: the WLAN auto-download switch is " << wlanSwitch
                     << "; the service resumes a paused download by itself only with the switch on";
    }
    (void)RunShell(CLOUD_STALL_RULE_DEL);  // nothing left behind by an aborted run
    CloudStallGuard stallGuard;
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
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES
                           << " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);

    // The access point goes away.
    ASSERT_TRUE(StallCloud());
    stallGuard.armed = true;
    ASSERT_TRUE(PublishWifiState(WIFI_STATE_DISCONNECTED));
    int pausedIdx = guard.cb->Wait(0, QUIET_WINDOW_SECONDS, IsSettled(model), event);
    ASSERT_GE(pausedIdx, 0) << "nothing happened after the Wi-Fi loss";
    ASSERT_EQ(event.status, ModelStatus::DOWNLOAD_PAUSED)
        << "status=" << static_cast<int>(event.status) << " error=" << event.error;
    const long long parkedSize = FileSize(part);
    printf("[flow-spec] paused at part size=%lld\n", parkedSize);
    ASSERT_GE(parkedSize, PART_MIN_BYTES);
    KeepAliveWait(QUIET_WINDOW_SECONDS);
    EXPECT_EQ(guard.cb->Count(), static_cast<size_t>(pausedIdx) + 1)
        << "a status was pushed while the network was lost";
    EXPECT_EQ(FileSize(part), parkedSize) << "data arrived while the network was lost";
    (void)ErrorOf("GetInstallInfo (paused)", MMSClient::GetInstance().GetInstallInfo(model, info));
    printf("[flow-spec] status while paused: %d (DOWNLOAD_PAUSED=%d)\n", static_cast<int>(info.GetStatus()),
        static_cast<int>(ModelStatus::DOWNLOAD_PAUSED));

    // The access point is back. No business call from here on: only keep-alives.
    ASSERT_TRUE(ReleaseCloud());
    stallGuard.armed = false;
    ASSERT_TRUE(PublishWifiState(WIFI_STATE_CONNECTED));
    SizeMonitor monitor(part);
    monitor.Start();
    int readyIdx = guard.cb->Wait(static_cast<size_t>(pausedIdx) + 1, DOWNLOAD_TIMEOUT_SECONDS,
        HasStatus(model, ModelStatus::READY), event);
    monitor.Stop();
    printf("[flow-spec] part size while resuming: min=%lld max=%lld samples=%lld\n", monitor.Min(), monitor.Max(),
        monitor.Samples());
    if (readyIdx < 0) {
        (void)ErrorOf("Resume (cleanup)", MMSClient::GetInstance().Resume(MakeInfo(model)));
        FAIL() << "no automatic resume after the network came back";
    }
    EXPECT_GT(monitor.Samples(), 0) << "the part file was not sampled while resuming";
    EXPECT_GE(monitor.Min(), parkedSize) << "the part file was truncated instead of resumed";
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
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES
                           << " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);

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
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES
                           << " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);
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
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES
                           << " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);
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
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES
                           << " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);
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
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES
                           << " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);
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
    ASSERT_GE(guard.cb->Wait(cursor, DOWNLOAD_TIMEOUT_SECONDS, HasStatus(model, ModelStatus::READY), event), 0)
        << "the download started by the business call after the restart did not reach READY";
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
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES
                           << " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);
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
    ASSERT_EQ(partState, 1) << "the download settled before the part file reached " << PART_MIN_BYTES
                           << " bytes: error=" << event.error << " status=" << static_cast<int>(event.status);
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
        failure), -1)
        << "the business was told that the download failed although one trigger is enough";
    EXPECT_EQ(guard.cb->Find(static_cast<size_t>(pausedIdx) + 1, HasStatus(model, ModelStatus::INSTALL_FAILED),
        failure), -1)
        << "the business was told that the install failed although one trigger is enough";
    EXPECT_EQ(event.status, ModelStatus::READY) << "status=" << static_cast<int>(event.status) << " error="
                                               << event.error;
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
    printf("[flow-spec] sandbox labels:\n%s",
        Capture("ls -lZd " + path + " " + path + "*/ ; ls -lZ " + path + "*/ ; ls -lZ " + InstallListPath() + " " +
                backup)
            .c_str());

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
    struct ControlGuard {
        std::string path;
        ~ControlGuard()
        {
            unlink(path.c_str());
        }
    } controlGuard{ control };
    std::vector<int> controlErrors;
    std::string credentials;
    ASSERT_TRUE(ReadAsShellUser({ control }, controlErrors, credentials))
        << "the unprivileged reader could not be run\n" << credentials;
    printf("[flow-spec] reader credentials:\n%s", credentials.c_str());
    if (controlErrors[0] == 0) {
        GTEST_SKIP() << "condition not met: the shell user could read a 0600 file of root (" << control
                     << "); the device does not enforce the discretionary rules for the reader";
    }

    // Files readable by the service alone.
    std::vector<std::string> privateFiles = { InstallListPath() };
    if (FileSize(backup) >= 0) {
        privateFiles.push_back(backup);
    }
    std::vector<int> errors;
    ASSERT_TRUE(ReadAsShellUser(privateFiles, errors, credentials))
        << "the unprivileged reader could not be run\n" << credentials;
    for (size_t i = 0; i < privateFiles.size(); ++i) {
        printf("[flow-spec] the shell user opens %s: %s\n", privateFiles[i].c_str(),
            errors[i] == 0 ? "succeeded" : strerror(errors[i]));
        EXPECT_EQ(errors[i], EACCES) << privateFiles[i] << " is readable for the shell user\n" << credentials;
    }

    // Model files: readable for everyone under the discretionary rules.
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
    std::vector<int> modelErrors;
    ASSERT_TRUE(ReadAsShellUser(modelFiles, modelErrors, credentials))
        << "the unprivileged reader could not be run\n" << credentials;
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
        GTEST_SKIP() << "condition not met: SELinux is " << (enforcing == 0 ? "permissive" : "in an unknown state")
                     << "; the criterion needs an enforcing device whose image carries the SELinux policy of the "
                        "service";
    }
    if (testDomain != SHELL_DOMAIN) {
        GTEST_SKIP() << "condition not met: the test runs in the SELinux domain " << testDomain
                     << " and cannot switch to an unprivileged one; start it from an unprivileged shell ("
                     << SHELL_DOMAIN << ")";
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
    ASSERT_TRUE(ReadAsShellUser(modelFiles, errors, credentials))
        << "the unprivileged reader could not be run\n" << credentials;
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
        int32_t infoRet = ErrorOf("GetInstallInfo <malformed name>", MMSClient::GetInstance().GetInstallInfo(name, info));
        ModelDownloadInfo checkInfo = MakeInfo(name);
        bool isUpdateAvailable = true;
        int32_t checkRet = ErrorOf("CheckUpdate <malformed name>",
            MMSClient::GetInstance().CheckUpdate(checkInfo, isUpdateAvailable));
        EXPECT_NE(downloadRet, E_OK_VALUE) << "name length " << name.size();
        EXPECT_NE(infoRet, E_OK_VALUE) << "name length " << name.size();
        EXPECT_TRUE(std::find(rejectedCodes.begin(), rejectedCodes.end(), downloadRet) != rejectedCodes.end())
            << "Download ret=" << downloadRet;
        EXPECT_TRUE(std::find(rejectedCodes.begin(), rejectedCodes.end(), infoRet) != rejectedCodes.end())
            << "GetInstallInfo ret=" << infoRet;
        EXPECT_TRUE(checkRet != E_OK_VALUE || !isUpdateAvailable)
            << "CheckUpdate reported an update for a malformed name";
    }
    KeepAliveWait(KEEPALIVE_SECONDS);
    EXPECT_EQ(guard.cb->Count(), 0u) << "a malformed name produced a status push";
    ModelDownloadInfo after;
    ASSERT_TRUE(WaitServiceReady(DEFAULT_MODEL, after));
    EXPECT_EQ(after.GetStatus(), before.GetStatus());
}

}  // namespace ModelManagerService
}  // namespace OHOS
