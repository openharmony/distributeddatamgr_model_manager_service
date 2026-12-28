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

// Shared helpers of the on-device acceptance flows (task admission, cloud
// configuration and breakpoint resume). The test cases live in
// mms_download_spec_flow_test.cpp; this header keeps only types, constants
// and declarations.

#ifndef MMS_DOWNLOAD_SPEC_FLOW_TEST_H
#define MMS_DOWNLOAD_SPEC_FLOW_TEST_H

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
#include <cerrno>
#include <fcntl.h>
#include <fstream>
#include <functional>
#include <grp.h>
#include <mutex>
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

namespace OHOS {
namespace ModelManagerService {
namespace SpecFlow {

constexpr int32_t E_OK_VALUE = 0;
constexpr int32_t SERVICE_RESTART_WAIT_SECONDS = 90;
constexpr int32_t DOWNLOAD_TIMEOUT_SECONDS = 180;
// Several transfers share the one link of the device, so a model that is
// downloaded next to others finishes later than alone.
constexpr int32_t SHARED_LINK_TIMEOUT_SECONDS = 360;
// At most this many transfers run at the same time (change A, BR-1).
constexpr size_t IN_FLIGHT_LIMIT = 3;
// A AC-1.1: how often, and for how long, the stored status of the three
// models is read after their download requests, until all three are
// DOWNLOADING.
constexpr int32_t IN_FLIGHT_POLL_MS = 50;
constexpr int32_t IN_FLIGHT_SEEN_WAIT_MS = 5000;
// The five-model cases (three in flight, two waiting): number of models and
// positions of the two waiting tasks.
constexpr size_t FIVE_TASK_MODEL_COUNT = IN_FLIGHT_LIMIT + 2;
constexpr size_t FIRST_WAITING_INDEX = IN_FLIGHT_LIMIT;
constexpr size_t SECOND_WAITING_INDEX = IN_FLIGHT_LIMIT + 1;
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
constexpr const char *DEFAULT_MODEL = "ml_face_isface";
constexpr const char *SERVICE_BOX_PATH = "/data/service/el1/public/dcas_service";
constexpr const char *SERVICE_PROCESS = "dcas_service";
// Preference file in which the service keeps the status and the installed
// version of every model (PREFERENCE_FILE_NAME of its PreferenceManager).
constexpr const char *STATUS_FILE_NAME = "dcasModelStatus";
// A AC-2.3: bytes the part file has to hold before the download request is
// repeated, and how long to wait for that.
constexpr long long RESUBMIT_PART_BYTES = 256 * 1024;
constexpr int32_t RESUBMIT_WAIT_SECONDS = 10;
// A AC-2.2: the failure push reaches this process later than the service
// reacts to the failure, so a waiting task may already have started.
constexpr long long BACKFILL_TOLERANCE_MS = 1000;
// Progress in percent at the end of a transfer.
constexpr uint8_t COMPLETE_PROGRESS = 100;
// Base of the numbers read from the device log.
constexpr int32_t DECIMAL_BASE = 10;
// Poll interval of WaitPartOrSettled.
constexpr int32_t PART_POLL_INTERVAL_MS = 5;
constexpr int32_t MILLISECONDS_PER_SECOND = 1000;
// Time for the Wi-Fi service to come up again after its restart.
constexpr int32_t WIFI_SERVICE_RESTART_WAIT_SECONDS = 2;
// Capability numbers above this are not tried when the bounding set is dropped.
constexpr unsigned long MAX_CAPABILITIES = 64;
constexpr const char *CAPTURE_PATH = "/data/local/tmp/mms_flow_capture.txt";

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
};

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

bool IsTerminalStatus(ModelStatus status);

using EventPred = std::function<bool(const SpecEvent &)>;

EventPred HasStatus(const std::string &model, ModelStatus status);

// READY, a pause or a settled failure of the model.
EventPred IsSettled(const std::string &model);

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

bool RegisterFor(CallbackGuard &guard, const std::string &model);

// ---------------------------------------------------------------------------
// Environment helpers
// ---------------------------------------------------------------------------
bool RunShell(const std::string &cmd);

std::string ReadTextFile(const std::string &path);

std::string Trim(const std::string &text);

// Runs cmd with its output captured and returns it.
std::string Capture(const std::string &cmd);

std::string GetEnv(const char *name);

std::vector<std::string> SplitList(const std::string &text);

long long FileSize(const std::string &path);

std::string InstallListPath();

std::string PartPath(const std::string &model);

// Status of the model as the service keeps it in its status file (-1 when
// the model has no record there): the value of its <int key="<model>"
// value="n"/> element. The service writes the file before it answers the
// request that changed the status.
int StoredStatus(const std::string &model);

std::string ZipPath(const std::string &model);

// ---------------------------------------------------------------------------
// Part file sampler (change A)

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
constexpr int32_t SIZE_SAMPLE_INTERVAL_MS = 2;
constexpr int32_t GROWTH_WINDOW_MS = 1000;

struct PartSample {
    long long ms = 0;               // relative to the first sample
    std::vector<long long> sizes;   // -1: no part file
};

long long SteadyMs();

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

FlightObservation ObserveFlights(const std::vector<PartSample> &samples, size_t count);

void PrintFlightObservation(const std::vector<std::string> &models, const FlightObservation &observation);

// Number of DOWNLOADING pushes of the model that carry a progress below 100:
// what a client sees of the transfer itself.
size_t ProgressPushes(const std::vector<SpecEvent> &events, const std::string &model);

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
bool CloudRefusedRequests();

ReadyEnd WaitReady(CallbackGuard &guard, const std::string &model, SpecEvent &event);

ReadyEnd WaitAllReady(CallbackGuard &guard, const std::vector<std::string> &models, SpecEvent &event);

std::string CloudRefusalMessage(const SpecEvent &event, bool allModels);

ModelDownloadInfo MakeInfo(const std::string &modelName);

void KeepAlive();

// Sleeps while keeping the on-demand service alive.
void KeepAliveWait(int32_t seconds);

// Removes the install directory and the persisted records (status and
// installed version) of the given models and restarts the on-demand service so
// that it reloads its state from disk. The records of the other models are kept:
// they live in the same file, and a model whose records are gone reads as "not
// downloaded" again after the restart, even while its files are still there.
void ResetModels(const std::vector<std::string> &models);

void ResetModel(const std::string &model);

// Removes the persisted time of the last successful cloud-list fetch while the
// service is stopped, so that the next refresh finds the daily gate open
// (CloudConfigManager::IsRefreshDue). The gate is evaluated before the Wi-Fi
// check: without this step a case about the Wi-Fi gate passes on a device that
// fetched the list less than 24 h ago without ever reaching the gate.
bool MakeCloudRefreshDue();

// Lines of the current hilog buffer. The batch script clears the buffer when
// the batch starts and enlarges it for the duration of the batch, so a count
// taken from such a line on covers exactly what was logged in between.
long long LogLineCount();

// Lines added to the hilog buffer after line `from` that contain the text.
// Lines that left the buffer in spite of its size are not counted.
long long LogCountSince(const std::string &text, long long from);

// Rewrites the persisted installed version of a model to the given value while
// the service is stopped. The model has to be installed (exactly one version
// record); its files are left as they are. Used to establish "installed at an
// older version" for a cloud that no longer offers that version.
bool SeedOlderInstalledVersion(const std::string &model, const std::string &version);

// Kills the service process; samgr re-spawns it on the next IPC.
void RestartService();

// Waits until the service answers GetInstallInfo for the model again: E_OK
// (installed) or a "known model, nothing installed / not listed" answer.
bool WaitServiceReady(const std::string &model, ModelDownloadInfo &info);

bool WifiHasIp();

// Makes sure wlan0 is up and has an address, then lets the Wi-Fi link state
// settle before the case relies on it.
bool EnsureWifiUp();

bool WifiDown();

// Waits until wlan0 has an IPv4 address.
bool WaitForWifiAddress(int32_t timeoutSeconds);

// Brings wlan0 up again and waits for the reconnect (address assigned, then
// a settle time for the Wi-Fi connect common event).
bool WifiUpAndWait();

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
    SpecEvent &event);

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
    bool IsStopped()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return stop_;
    }

    void Sample(const std::chrono::steady_clock::time_point &started)
    {
        long long size = FileSize(path_);
        if (size >= 0) {
            min_ = std::min(min_, size);
            max_ = std::max(max_, size);
            ++samples_;
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - started).count();
            trace_.emplace_back(static_cast<long long>(ms), size);
        }
    }

    void Run()
    {
        const auto started = std::chrono::steady_clock::now();
        while (!IsStopped()) {
            Sample(started);
            std::this_thread::sleep_for(std::chrono::milliseconds(SIZE_SAMPLE_INTERVAL_MS));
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
bool CorruptFile(const std::string &path, long long offset, long long bytesToFlip);

// ---------------------------------------------------------------------------
// Wi-Fi loss simulation (C AC-1.2)

// An access point going away looks like this to the service: the cloud
// stops answering (the transfer stalls, nothing fails right away) and the
// Wi-Fi connection-state common event reports DISCONNECTED. Taking wlan0
// down is different: the kernel reports an error on the sockets at once,
// so the transfer fails within a second, earlier than the service handles
// the Wi-Fi event (it processes the event one second late). The cases
// therefore stall the path to the cloud with a firewall rule and publish
// the connection-state event themselves.

// The event is a system common event: only a process holding a native
// token may publish it (the common event service refuses the root shell
// and its "cem" tool). This executable runs under the borrowed native
// token of "msdp", which qualifies.
// ---------------------------------------------------------------------------
// CommonEventSupport::COMMON_EVENT_WIFI_CONN_STATE
constexpr const char *WIFI_CONN_STATE_EVENT = "usual.event.wifi.CONN_STATE";
// OHOS::Wifi::ConnState (wifi_msg.h): SCANNING 0, CONNECTING 1,
// AUTHENTICATING 2, OBTAINING_IPADDR 3, CONNECTED 4, DISCONNECTING 5,
// DISCONNECTED 6.
constexpr int32_t WIFI_STATE_CONNECTED = 4;
constexpr int32_t WIFI_STATE_DISCONNECTED = 6;
// Packets from wlan0 to the HTTPS port are dropped: the cloud is gone for
// every process of the device while the rule exists.
constexpr const char *CLOUD_STALL_RULE_ADD = "iptables -I OUTPUT 1 -o wlan0 -p tcp --dport 443 -j DROP";
constexpr const char *CLOUD_STALL_RULE_DEL = "iptables -D OUTPUT -o wlan0 -p tcp --dport 443 -j DROP";

// Publishes the Wi-Fi connection-state event with the given state code.
bool PublishWifiState(int32_t state);

bool StallCloud();

bool ReleaseCloud();

// Removes the firewall rule when the case leaves before releasing the
// cloud itself; Stall() and Release() keep the flag in step with the cloud.
struct CloudStallGuard {
    bool armed = false;

    ~CloudStallGuard()
    {
        if (armed) {
            (void)RunShell(CLOUD_STALL_RULE_DEL);
        }
    }

    // The access point goes away.
    bool Stall()
    {
        armed = StallCloud();
        return armed;
    }

    // The access point is back.
    bool Release()
    {
        const bool released = ReleaseCloud();
        armed = !released;
        return released;
    }
};

// ---------------------------------------------------------------------------
// Unprivileged reader (C AC-1.4)

// The installed model files are readable for every user under the
// discretionary rules (the model consumer loads them through the path
// reported by GetInstallInfo); the install list and its backup are
// readable by the service alone (0700). The reader drops root (shell
// user, no supplementary groups, no capabilities) and reports the errno
// of every open through a pipe. Its SELinux domain is the domain of this
// process.
// ---------------------------------------------------------------------------
constexpr mode_t SHELL_UID = 2000;
constexpr const char *SHELL_DOMAIN = "u:r:shell:s0";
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
bool DropCapabilities();

// The identity and capability lines of /proc/self/status, for the record
// of what the unprivileged reader really is.
std::string ReaderCredentials();

// Opens each file read-only as the shell user. Returns false when the
// privileges could not be dropped; otherwise errors[i] is 0 when the open
// succeeded and the errno otherwise, and "credentials" holds the identity
// and capability lines the reader saw in its own /proc/self/status.
bool ReadAsShellUser(const std::vector<std::string> &files, std::vector<int> &errors, std::string &credentials);

// 1 when SELinux enforces, 0 when it is permissive, -1 when unknown.
int SelinuxEnforcing();

bool IsKnownModel(const std::string &model);

int ErrorOf(const std::string &what, int32_t ret);

// Downloads the model (fresh or not installed) and waits for READY.
bool BringToReady(const CallbackGuard &guard, const std::string &model);

// The version an update case records as installed before the update. The
// cloud used for the verification no longer offers v2.0.0, so the record is
// written instead of being installed from the cloud; another value can be
// given in MMS_FLOW_UPDATE_OLD_VERSION.
std::string OlderVersionForUpdate();

// Establishes "installed at an older version than the cloud offers" for a
// model: when the model is not installed (READY), its current cloud version is
// installed first; then the persisted installed version is rewritten to
// `older` (SeedOlderInstalledVersion). A case that does this does not depend
// on what an earlier case of the batch left behind. The service is left
// stopped and starts again on the next request, so a callback has to be
// registered afterwards.
bool EstablishInstalledAtOlderVersion(const std::string &model, const std::string &older);

}  // namespace SpecFlow
}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_DOWNLOAD_SPEC_FLOW_TEST_H
