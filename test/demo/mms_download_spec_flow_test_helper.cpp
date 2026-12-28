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

#include <securec.h>

#include "mms_download_spec_flow_test.h"

namespace OHOS {
namespace ModelManagerService {
namespace SpecFlow {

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

EventPred HasStatus(const std::string &model, ModelStatus status)
{
    return [model, status](const SpecEvent &event) { return event.name == model && event.status == status; };
}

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

int StoredStatus(const std::string &model)
{
    const std::string text =
        ReadTextFile(std::string(SERVICE_BOX_PATH) + "/preference_xml/" + STATUS_FILE_NAME);
    const std::string open = "<int key=\"" + model + "\" value=\"";
    const size_t at = text.find(open);
    if (at == std::string::npos) {
        return -1;
    }
    const size_t begin = at + open.size();
    const size_t end = text.find('"', begin);
    if (end == std::string::npos || end == begin) {
        return -1;
    }
    return atoi(text.substr(begin, end - begin).c_str());
}

std::string ZipPath(const std::string &model)
{
    return std::string(SERVICE_BOX_PATH) + "/models/" + model + ".zip";
}

long long SteadyMs()
{
    const auto sinceEpoch = std::chrono::steady_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(sinceEpoch).count();
}

long long FirstGrowthMs(const std::vector<PartSample> &samples, size_t first, size_t last, size_t model)
{
    for (size_t j = first + 1; j <= last; ++j) {
        if (samples[j].sizes[model] > samples[j - 1].sizes[model] && samples[j].sizes[model] > 0) {
            return samples[j].ms;
        }
    }
    return -1;
}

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
            // Grew between two samples inside the window ending at k.
            const size_t first = k > window ? k - window : 0;
            const long long growthMs = FirstGrowthMs(samples, first, k, i);
            if (growthMs >= 0) {
                ++inFlight;
                observation.firstGrowthMs[i] = observation.firstGrowthMs[i] < 0 ? growthMs :
                    observation.firstGrowthMs[i];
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

size_t ProgressPushes(const std::vector<SpecEvent> &events, const std::string &model)
{
    size_t count = 0;
    for (const SpecEvent &item : events) {
        if (item.name == model && item.status == ModelStatus::DOWNLOADING && item.progress < COMPLETE_PROGRESS) {
            ++count;
        }
    }
    return count;
}

std::string CloudRefusalMessage(const SpecEvent &event, bool allModels)
{
    // Text of the skip message of the former ASSERT_READY / ASSERT_ALL_READY.
    const char *requests = allModels ? "requests" : "request";
    return std::string("condition not met: the cloud refused the download ") + requests +
        " (HTTP 429 in the service log: the API of the model repository is throttled); " + event.name +
        " settled with status=" + std::to_string(static_cast<int>(event.status)) + " error=" +
        std::to_string(event.error);
}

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

void KeepAliveWait(int32_t seconds)
{
    for (int32_t elapsed = 1; elapsed <= seconds; ++elapsed) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        if (elapsed % KEEPALIVE_SECONDS == 0) {
            KeepAlive();
        }
    }
}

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

long long LogLineCount()
{
    return strtoll(Trim(Capture("hilog -x 2>/dev/null | wc -l")).c_str(), nullptr, DECIMAL_BASE);
}

long long LogCountSince(const std::string &text, long long from)
{
    const std::string command = "hilog -x 2>/dev/null | tail -n +" + std::to_string(from + 1) +
        " | grep -c '" + text + "'";
    return strtoll(Trim(Capture(command)).c_str(), nullptr, DECIMAL_BASE);
}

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

void RestartService()
{
    RunShell(std::string("for p in $(pidof ") + SERVICE_PROCESS + "); do kill $p; done");
    std::this_thread::sleep_for(std::chrono::seconds(SERVICE_KILL_WAIT_SECONDS));
}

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
        KeepAliveWait(WIFI_SERVICE_RESTART_WAIT_SECONDS);
        RunShell("service_control start wifi_manager_service");
    }
    const bool hasIp = WaitForWifiAddress(WIFI_RECONNECT_WAIT_SECONDS);
    printf("[flow-spec] wlan0 address %s after up\n", hasIp ? "assigned" : "NOT assigned");
    KeepAliveWait(WIFI_UP_SETTLE_SECONDS);
    return hasIp;
}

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
        std::this_thread::sleep_for(std::chrono::milliseconds(PART_POLL_INTERVAL_MS));
        waitedMs += PART_POLL_INTERVAL_MS;
        if (waitedMs >= KEEPALIVE_SECONDS * MILLISECONDS_PER_SECOND) {
            waitedMs = 0;
            KeepAlive();
        }
    }
    return -1;
}

bool CorruptFile(const std::string &path, long long offset, long long bytesToFlip)
{
    FILE *file = fopen(path.c_str(), "r+b");
    if (file == nullptr) {
        return false;
    }
    const bool positioned = fseek(file, static_cast<long>(offset), SEEK_SET) == 0;
    std::string pattern(static_cast<size_t>(bytesToFlip), static_cast<char>(0xA5));
    const size_t written = positioned ? fwrite(pattern.data(), 1, pattern.size(), file) : 0;
    const bool closed = fclose(file) == 0;
    return positioned && closed && written == pattern.size();
}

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

bool DropCapabilities()
{
    for (unsigned long cap = 0; cap < MAX_CAPABILITIES; ++cap) {
        if (prctl(PR_CAPBSET_DROP, cap, 0UL, 0UL, 0UL) != 0 && errno == EINVAL) {
            break;
        }
    }
    (void)prctl(PR_SET_NO_NEW_PRIVS, 1UL, 0UL, 0UL, 0UL);
    ReaderCapHeader header = { READER_CAP_VERSION, 0 };
    ReaderCapData data[2] = {};
    return syscall(SYS_capset, &header, data) == 0;
}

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

bool DropReaderPrivileges()
{
    // Clearing the supplementary groups needs CAP_SETGID. A process that
    // already runs unprivileged gets EPERM and has no groups left to drop.
    const bool groupsCleared = setgroups(0, nullptr) == 0 || errno == EPERM;
    return groupsCleared && setgid(SHELL_UID) == 0 && setuid(SHELL_UID) == 0 && getuid() == SHELL_UID &&
        DropCapabilities();
}

void OpenFilesAsReader(const std::vector<std::string> &files, std::vector<int> &result)
{
    for (size_t i = 0; i < files.size(); ++i) {
        int fd = open(files[i].c_str(), O_RDONLY);
        if (fd < 0) {
            result[i] = errno;
        } else {
            close(fd);
        }
    }
}

void WriteAll(int fd, const std::string &payload)
{
    size_t offset = 0;
    while (offset < payload.size()) {
        ssize_t written = write(fd, payload.data() + offset, payload.size() - offset);
        if (written <= 0) {
            return;
        }
        offset += static_cast<size_t>(written);
    }
}

[[noreturn]] void RunShellReader(int fd, const std::vector<std::string> &files)
{
    const bool dropped = DropReaderPrivileges();
    std::vector<int> result(files.size(), 0);
    if (dropped) {
        OpenFilesAsReader(files, result);
    }
    std::string payload(reinterpret_cast<const char *>(result.data()), result.size() * sizeof(int));
    payload += ReaderCredentials();
    WriteAll(fd, payload);
    close(fd);
    _exit(dropped ? 0 : 1);
}

void ReadPipe(int fd, std::string &payload)
{
    char buffer[512];
    ssize_t got = 0;
    while ((got = read(fd, buffer, sizeof(buffer))) > 0) {
        payload.append(buffer, static_cast<size_t>(got));
    }
}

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
        RunShellReader(fds[1], files);
    }
    close(fds[1]);
    std::string payload;
    ReadPipe(fds[0], payload);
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
    return memcpy_s(errors.data(), count, payload.data(), count) == EOK;
}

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

std::string OlderVersionForUpdate()
{
    const std::string value = Trim(GetEnv("MMS_FLOW_UPDATE_OLD_VERSION"));
    return value.empty() ? std::string("v2.0.0") : value;
}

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

SpecTokenEnvironmentRegister g_specTokenEnvRegister;

}  // namespace SpecFlow
}  // namespace ModelManagerService
}  // namespace OHOS
