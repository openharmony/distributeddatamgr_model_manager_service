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

// Behaviour tests of the built-in HTTPS download adapter: the .part file as
// breakpoint, Range resume, the from-zero fallback when the server rejects
// the stored offset, SHA-256 cleanup, the assets left behind by pause/cancel,
// the progress reports, and the integrity gate (a package is requested only
// when a checksum is known). A scripted HTTP stub on the loopback interface
// stands in for the cloud, so no real network is involved. Two cases cover
// the requests that run at the same time: their connection setups are
// serialized, their bodies are not.

#include <gtest/gtest.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "common.h"
#include "file_utils.h"
#include "http_download_adapter.h"
#include "mms_error_code.h"
#include "mms_sha256_hasher.h"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {
namespace {

constexpr int32_t OK = static_cast<int32_t>(MMSError::E_OK);
// The service box is the only prefix FileUtils::CreateDirectory accepts, so
// the sandbox of this test lives below it; every case removes it again.
const std::string SANDBOX_ROOT = MMS_SERVICE_BOX_PATH + "ut_http_adapter/";
const std::string PACKAGE_DIR = SANDBOX_ROOT + "pkg/";
constexpr size_t BODY_SIZE = 512 * 1024;
constexpr int WAIT_SECONDS = 30;
// Progress of a completed download.
constexpr int COMPLETE_PROGRESS = 100;
// Slow delivery for the pause/cancel cases: they need a transfer that is
// still running when they act (BODY_SIZE / chunk * delay = total time).
constexpr size_t SLOW_CHUNK_SIZE = 8 * 1024;
constexpr int SLOW_CHUNK_DELAY_MS = 50;
// How long the stub waits before it answers the first request of the
// connection-setup cases: the second request must be well inside this window.
constexpr int HEAD_DELAY_MS = 1500;

// Steady-clock time in milliseconds (the order of events of the stubs).
long long NowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string MakeBody(size_t size, uint32_t seed)
{
    // Middle bits of the generator state: the low bits of a linear congruential
    // generator repeat too quickly.
    constexpr uint32_t byteShift = 16;
    std::string body(size, '\0');
    uint32_t state = seed * 2654435761u + 1u;
    for (size_t i = 0; i < size; ++i) {
        state = state * 1103515245u + 12345u;
        body[i] = static_cast<char>((state >> byteShift) & 0xFF);
    }
    return body;
}

bool WriteFile(const std::string &path, const std::string &content)
{
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file.is_open()) {
        return false;
    }
    file.write(content.data(), static_cast<std::streamsize>(content.size()));
    return file.good();
}

std::string ReadFile(const std::string &path)
{
    std::ifstream file(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

std::string Sha256Of(const std::string &content)
{
    const std::string path = SANDBOX_ROOT + "sha_input.bin";
    std::string hash;
    if (!WriteFile(path, content) || MmsSha256FileHasher::Calculate(path, hash) != OK) {
        return "";
    }
    FileUtils::DeleteFile(path);
    return hash;
}

// ---- scripted HTTP stub ----------------------------------------------------

struct StubScript {
    enum class Behaviour {
        // 206 from the requested offset (416 when it is unsatisfiable), 200 without Range
        HONOUR_RANGE,
        // always 200 with the full body, as a server without range support does
        IGNORE_RANGE,
        // like HONOUR_RANGE, but the connection is cut after dropAfter bytes
        DROP_AFTER,
        // like HONOUR_RANGE, in chunked transfer coding without a
        // Content-Length header (the way the cloud delivers its packages)
        CHUNKED,
    };
    Behaviour behaviour = Behaviour::HONOUR_RANGE;
    std::string body;
    size_t chunkSize = 0;  // 0 sends the whole body at once
    int chunkDelayMs = 0;  // wait after every chunk
    size_t dropAfter = 0;  // DROP_AFTER: bytes sent before the connection is cut
    // Version descriptor. A request whose path ends with /version.json gets
    // descriptorBody with descriptorStatus as the status line; 0 (not
    // configured) answers every request as a package request.
    int descriptorStatus = 0;
    std::string descriptorBody;
    // Waits between the request and the response: a server that is slow to answer.
    int headDelayMs = 0;
};

std::string Trim(const std::string &text)
{
    size_t begin = text.find_first_not_of(" \t");
    if (begin == std::string::npos) {
        return "";
    }
    return text.substr(begin, text.find_last_not_of(" \t") - begin + 1);
}

// Target path of the request line ("GET /models/m/v1/version.json HTTP/1.1").
std::string RequestPath(const std::string &request)
{
    size_t begin = request.find_first_not_of(" \t");
    if (begin == std::string::npos) {
        return "";
    }
    begin = request.find(' ', begin);
    if (begin == std::string::npos) {
        return "";
    }
    begin = request.find_first_not_of(' ', begin);
    if (begin == std::string::npos) {
        return "";
    }
    return request.substr(begin, request.find(' ', begin) - begin);
}

std::string HeaderValue(const std::string &request, const std::string &name)
{
    size_t pos = request.find("\r\n");
    while (pos != std::string::npos) {
        size_t end = request.find("\r\n", pos + 2);
        if (end == std::string::npos) {
            break;
        }
        std::string line = request.substr(pos + 2, end - pos - 2);
        if (line.size() > name.size() && strcasecmp(line.substr(0, name.size()).c_str(), name.c_str()) == 0) {
            return Trim(line.substr(name.size()));
        }
        pos = end;
    }
    return "";
}

// Offset of the open-ended range libcurl sends when it resumes.
size_t RangeOffset(const std::string &range)
{
    size_t equal = range.find('=');
    if (equal == std::string::npos || range.compare(0, equal, "bytes") != 0) {
        return SIZE_MAX;
    }
    std::string digits;
    for (size_t i = equal + 1; i < range.size() && std::isdigit(static_cast<unsigned char>(range[i])); ++i) {
        digits += range[i];
    }
    return digits.empty() ? SIZE_MAX : static_cast<size_t>(std::stoull(digits));
}

bool SendAll(int fd, const std::string &data)
{
    size_t sent = 0;
    while (sent < data.size()) {
        ssize_t n = send(fd, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) {
            return false;  // the client stopped its transfer and closed the socket
        }
        sent += static_cast<size_t>(n);
    }
    return true;
}

void SendDescriptor(int fd, const StubScript &script)
{
    const std::string &body = script.descriptorBody;
    std::string head = script.descriptorStatus == 200
        ? "HTTP/1.1 200 OK\r\n"
        : "HTTP/1.1 " + std::to_string(script.descriptorStatus) + " Error\r\n";
    head += "Content-Length: " + std::to_string(body.size()) +
        "\r\nContent-Type: application/json\r\nConnection: close\r\n\r\n";
    SendAll(fd, head + body);
}

// Status line of a package answer, with the Content-Range of a partial one.
std::string PackageStatusHead(bool partial, size_t offset, size_t total)
{
    if (!partial) {
        return "HTTP/1.1 200 OK\r\n";
    }
    return "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + std::to_string(offset) + "-" +
        std::to_string(total - 1) + "/" + std::to_string(total) + "\r\n";
}

// Size of a chunk as the chunked transfer coding spells it: hexadecimal.
std::string HexSize(size_t value)
{
    constexpr size_t hexShift = 4;
    constexpr size_t hexMask = 0xF;
    static const char *digits = "0123456789abcdef";
    std::string text = value == 0 ? "0" : "";
    while (value > 0) {
        text.insert(text.begin(), digits[value & hexMask]);
        value >>= hexShift;
    }
    return text;
}

// The body in chunked transfer coding: per chunk its size, the data and an
// empty line; a zero-size chunk ends the body. No length is announced, so a
// client cannot tell how far a transfer has progressed.
void SendChunked(int fd, const std::string &data, const StubScript &script)
{
    size_t sent = 0;
    while (sent < data.size()) {
        size_t chunk = script.chunkSize == 0 ? data.size() - sent : std::min(script.chunkSize, data.size() - sent);
        std::string piece = data.substr(sent, chunk);
        if (!SendAll(fd, HexSize(piece.size()) + "\r\n" + piece + "\r\n")) {
            return;
        }
        sent += chunk;
        if (script.chunkDelayMs > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(script.chunkDelayMs));
        }
    }
    SendAll(fd, "0\r\n\r\n");
}

void SendResponse(int fd, const std::string &range, const StubScript &script)
{
    const std::string &body = script.body;
    size_t offset = 0;
    bool partial = false;
    if (script.behaviour != StubScript::Behaviour::IGNORE_RANGE && !range.empty()) {
        offset = RangeOffset(range);
        if (offset >= body.size()) {
            SendAll(fd, "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            return;
        }
        partial = true;
    }
    std::string head = PackageStatusHead(partial, offset, body.size());
    const std::string tail = "\r\nContent-Type: application/octet-stream\r\nConnection: close\r\n\r\n";
    if (script.behaviour == StubScript::Behaviour::CHUNKED) {
        if (SendAll(fd, head + "Transfer-Encoding: chunked" + tail)) {
            SendChunked(fd, body.substr(offset), script);
        }
        return;
    }
    head += "Content-Length: " + std::to_string(body.size() - offset) + tail;
    if (!SendAll(fd, head)) {
        return;
    }
    size_t total = body.size() - offset;
    size_t sent = 0;
    while (sent < total) {
        if (script.behaviour == StubScript::Behaviour::DROP_AFTER && sent >= script.dropAfter) {
            return;  // the network is "lost" here: the socket is closed by the caller
        }
        size_t chunk = script.chunkSize == 0 ? total - sent : std::min(script.chunkSize, total - sent);
        if (!SendAll(fd, body.substr(offset + sent, chunk))) {
            return;
        }
        sent += chunk;
        if (script.chunkDelayMs > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(script.chunkDelayMs));
        }
    }
}

// Minimal HTTP/1.1 server on the loopback interface. Every request is
// answered from the current script; the Range header of each request is
// recorded so the cases can assert what libcurl asked for. Connection
// handlers are detached and keep the server alive through a shared_ptr, so a
// handler that is still serving a stopped transfer never touches a destroyed
// object.
class StubServer : public std::enable_shared_from_this<StubServer> {
public:
    StubServer() = default;
    ~StubServer() = default;
    StubServer(const StubServer &) = delete;
    StubServer &operator=(const StubServer &) = delete;

    bool Start()
    {
        listenFd_ = socket(AF_INET, SOCK_STREAM, 0);
        if (listenFd_ < 0) {
            return false;
        }
        int reuse = 1;
        setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;  // any free port
        // Pending connections the kernel keeps before it refuses one.
        constexpr int listenBacklog = 8;
        if (bind(listenFd_, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0 ||
            listen(listenFd_, listenBacklog) != 0) {
            close(listenFd_);
            listenFd_ = -1;
            return false;
        }
        socklen_t len = sizeof(addr);
        getsockname(listenFd_, reinterpret_cast<sockaddr *>(&addr), &len);
        port_ = ntohs(addr.sin_port);
        acceptThread_ = std::thread([self = shared_from_this()] { self->AcceptLoop(); });
        return true;
    }

    void Stop()
    {
        if (listenFd_ >= 0) {
            // shutdown() wakes the blocked accept(); close() alone does not.
            shutdown(listenFd_, SHUT_RDWR);
            close(listenFd_);
            listenFd_ = -1;
        }
        if (acceptThread_.joinable()) {
            acceptThread_.join();
        }
    }

    void SetScript(const StubScript &script)
    {
        std::lock_guard<std::mutex> guard(mutex_);
        script_ = script;
    }

    std::string Url() const
    {
        return "http://127.0.0.1:" + std::to_string(port_) + "/model.zip";
    }

    // Steady-clock time (see NowMs) of the latest accepted connection and of
    // the moment the first response was sent; 0 while there was none.
    long long AcceptMs() const
    {
        return acceptMs_.load();
    }

    long long ResponseMs() const
    {
        return responseMs_.load();
    }

    // Range header of every request so far, in order ("" when absent).
    std::vector<std::string> RangeHeaders()
    {
        std::lock_guard<std::mutex> guard(mutex_);
        return ranges_;
    }

    // Request path of every request so far, in order.
    std::vector<std::string> Paths()
    {
        std::lock_guard<std::mutex> guard(mutex_);
        return paths_;
    }

private:
    void AcceptLoop()
    {
        while (listenFd_ >= 0) {
            int fd = accept(listenFd_, nullptr, nullptr);
            if (fd < 0) {
                return;
            }
            acceptMs_.store(NowMs());
            std::thread([self = shared_from_this(), fd] { self->Handle(fd); }).detach();
        }
    }

    void Handle(int fd)
    {
        // Bounds a client that connects but never sends, or that stops reading.
        constexpr int socketTimeoutSeconds = 5;
        // Upper bound of the request head, so that a client which never sends
        // the end-of-head marker cannot stall its handler for good.
        constexpr size_t maxRequestSize = 64 * 1024;
        timeval timeout = {};
        timeout.tv_sec = socketTimeoutSeconds;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
        std::string request;
        char buf[2048];
        while (request.find("\r\n\r\n") == std::string::npos && request.size() < maxRequestSize) {
            ssize_t n = recv(fd, buf, sizeof(buf), 0);
            if (n <= 0) {
                close(fd);
                return;
            }
            request.append(buf, static_cast<size_t>(n));
        }
        std::string range;
        std::string path = RequestPath(request);
        StubScript script;
        {
            std::lock_guard<std::mutex> guard(mutex_);
            // The script is fixed per request: a later SetScript() only
            // affects the requests that follow.
            range = HeaderValue(request, "Range:");
            ranges_.push_back(range);
            paths_.push_back(path);
            script = script_;
        }
        // A descriptor request is answered from the descriptor part of the
        // script when one is configured; every other request is a package
        // request.
        if (script.headDelayMs > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(script.headDelayMs));
        }
        long long none = 0;
        responseMs_.compare_exchange_strong(none, NowMs());
        const std::string descriptorSuffix = "/version.json";
        if (script.descriptorStatus != 0 && path.size() >= descriptorSuffix.size() &&
            path.compare(path.size() - descriptorSuffix.size(), descriptorSuffix.size(), descriptorSuffix) == 0) {
            SendDescriptor(fd, script);
        } else {
            SendResponse(fd, range, script);
        }
        shutdown(fd, SHUT_WR);
        close(fd);
    }

    int listenFd_ = -1;
    uint16_t port_ = 0;
    std::mutex mutex_;
    StubScript script_;
    std::vector<std::string> ranges_;
    std::vector<std::string> paths_;  // request path of every request, in order
    std::atomic<long long> acceptMs_ { 0 };
    std::atomic<long long> responseMs_ { 0 };
    std::thread acceptThread_;
};

// ---- callback recorder -----------------------------------------------------

class CallbackRecorder {
public:
    ModelDownloadCallback Callback()
    {
        return [this](const ModelUpdateCallbackInfo &info) { Record(info); };
    }

    // True once a terminal status was reported (within the timeout).
    bool WaitForTerminal(int seconds = WAIT_SECONDS)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        return cv_.wait_for(lock, std::chrono::seconds(seconds),
            [this] { return terminal_ != ModelUpgradeStatus::INIT; });
    }

    ModelUpgradeStatus Terminal()
    {
        std::lock_guard<std::mutex> guard(mutex_);
        return terminal_;
    }

    std::vector<ModelUpgradeStatus> Statuses()
    {
        std::lock_guard<std::mutex> guard(mutex_);
        return statuses_;
    }

    int MaxProgress()
    {
        std::lock_guard<std::mutex> guard(mutex_);
        return maxProgress_;
    }

    // Progress of every DOWNLOADING callback, in callback order.
    std::vector<int> Progresses()
    {
        std::lock_guard<std::mutex> guard(mutex_);
        return progresses_;
    }

    // Runs action once, inside the first progress callback that has visible
    // progress: the transfer is by construction still running at that point.
    void ActOnFirstProgress(std::function<void()> action)
    {
        std::lock_guard<std::mutex> guard(mutex_);
        action_ = std::move(action);
    }

private:
    void Record(const ModelUpdateCallbackInfo &info)
    {
        std::function<void()> action;
        {
            std::lock_guard<std::mutex> guard(mutex_);
            statuses_.push_back(info.status);
            if (info.status == ModelUpgradeStatus::DOWNLOADING) {
                progresses_.push_back(info.progress);
                maxProgress_ = std::max(maxProgress_, info.progress);
                if (info.progress > 0 && action_ != nullptr) {
                    action = std::move(action_);
                    action_ = nullptr;
                }
            } else {
                terminal_ = info.status;
                cv_.notify_all();
            }
        }
        if (action != nullptr) {
            action();  // outside the lock: it may trigger further callbacks
        }
    }

    std::mutex mutex_;
    std::condition_variable cv_;
    std::vector<ModelUpgradeStatus> statuses_;
    std::vector<int> progresses_;  // progress of every DOWNLOADING callback
    ModelUpgradeStatus terminal_ = ModelUpgradeStatus::INIT;
    int maxProgress_ = 0;
    std::function<void()> action_;
};

size_t CountStatus(const std::vector<ModelUpgradeStatus> &statuses, ModelUpgradeStatus status)
{
    return static_cast<size_t>(std::count(statuses.begin(), statuses.end(), status));
}

// DOWNLOADING callbacks whose progress lies strictly between the start and
// the end of the transfer.
size_t CountIntermediateProgress(const std::vector<int> &progresses)
{
    return static_cast<size_t>(std::count_if(progresses.begin(), progresses.end(),
        [](int progress) { return progress > 0 && progress < COMPLETE_PROGRESS; }));
}

class HttpDownloadAdapterTest : public testing::Test {
protected:
    static void TearDownTestCase()
    {
        FileUtils::DeleteDir(SANDBOX_ROOT);
    }

    void SetUp() override
    {
        constexpr mode_t packageDirPermission = 0755;
        // Fixed so that every case runs against the same pseudo-random body.
        constexpr uint32_t bodySeed = 7;
        ASSERT_TRUE(FileUtils::CreateDirectory(PACKAGE_DIR, packageDirPermission));
        body_ = MakeBody(BODY_SIZE, bodySeed);
        stub_ = std::make_shared<StubServer>();
        ASSERT_TRUE(stub_->Start());
    }

    void TearDown() override
    {
        stub_->Stop();
        stub_.reset();
        if (second_) {
            second_->Stop();
            second_.reset();
        }
        FileUtils::DeleteDir(SANDBOX_ROOT);
    }

    // A second stub for a request that must not go to the stub of the fixture;
    // TearDown stops it. Null when it could not be started.
    std::shared_ptr<StubServer> StartSecondStub()
    {
        second_ = std::make_shared<StubServer>();
        if (!second_->Start()) {
            second_.reset();
            return nullptr;
        }
        return second_;
    }

    // True once the stub of the fixture has received the given number of
    // requests (checked for a few seconds).
    bool WaitForRequests(size_t count)
    {
        constexpr int attempts = 300;
        for (int i = 0; i < attempts && stub_->Paths().size() < count; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return stub_->Paths().size() >= count;
    }

    ModelConfig MakeConfig(const std::string &modelName, const std::string &checksum)
    {
        ModelConfig config;
        config.modelName = modelName;
        config.downloadUrl = stub_->Url();
        config.packagePath = PACKAGE_DIR;
        config.downloadPath = PACKAGE_DIR;  // extraction is not part of the adapter
        config.modelVersionCode = "v1.0.0";
        config.installedVersion = MMS_MODEL_VERSION_UNINSTALLED;  // never installed: download proceeds
        config.downloadChecksum = checksum;
        return config;
    }

    // Inputs of the update rule: GetUpdateInfo reads only the support list and
    // the installed baseline (no network).
    static ModelConfig MakeUpdateConfig(const std::vector<std::string> &supportVersions, const std::string &installed)
    {
        ModelConfig config;
        config.modelName = "rule_model";
        config.updateType = UpdateType::HTTPS;
        config.otaPath = PACKAGE_DIR;
        config.modelVersionCode = MMS_MODEL_VERSION_UNINSTALLED;
        config.supportVersions = supportVersions;
        config.installedVersion = installed;
        return config;
    }

    StubScript MakeScript(StubScript::Behaviour behaviour, bool slow = false)
    {
        StubScript script;
        script.behaviour = behaviour;
        script.body = body_;
        if (slow) {
            script.chunkSize = SLOW_CHUNK_SIZE;
            script.chunkDelayMs = SLOW_CHUNK_DELAY_MS;
        }
        return script;
    }

    // Puts the first bytes of the package on disk as an existing breakpoint
    // (bytes beyond the package length are padding, for the stale-offset case).
    bool SeedPart(const std::string &modelName, size_t bytes)
    {
        std::string content = bytes <= body_.size() ? body_.substr(0, bytes)
                                                    : body_ + std::string(bytes - body_.size(), 'x');
        return WriteFile(PartPath(modelName), content);
    }

    // Same paths the adapter derives (it normalizes packagePath).
    static std::string ZipPath(const std::string &modelName)
    {
        return FileUtils::NormalizePath(PACKAGE_DIR + "/" + modelName + ".zip");
    }

    static std::string PartPath(const std::string &modelName)
    {
        return ZipPath(modelName) + ".part";
    }

    // The version descriptor the adapter queries for a model of major 1.
    std::string DescriptorUrl() const
    {
        const std::string url = stub_->Url();
        return url.substr(0, url.find("/model.zip")) + "/models/rule_model/v1/version.json";
    }

    // A cloud descriptor; an empty checksum leaves the field out.
    static std::string MakeDescriptor(const std::string &versionCode, const std::string &checksum)
    {
        return "{\"modelType\": \"MSL\", \"versionCode\": \"" + versionCode + "\"" +
               (checksum.empty() ? "" : ", \"checksum\": \"" + checksum + "\"") + "}";
    }

    // Number of package requests (every request except descriptor requests).
    size_t PackageRequests()
    {
        size_t count = 0;
        for (const std::string &path : stub_->Paths()) {
            if (path.find("/version.json") == std::string::npos) {
                ++count;
            }
        }
        return count;
    }

    int32_t Download(const ModelConfig &config, CallbackRecorder &recorder)
    {
        return HttpDownloadAdapter::GetInstance().Download(config, recorder.Callback());
    }

    std::shared_ptr<StubServer> stub_;
    std::shared_ptr<StubServer> second_;
    std::string body_;
};

HWTEST_F(HttpDownloadAdapterTest, HttpResume_FreshDownloadHasNoRange, TestSize.Level1)
{
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("fresh_model", Sha256Of(body_));
    stub_->SetScript(MakeScript(StubScript::Behaviour::HONOUR_RANGE));
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::DOWNLOAD_SUCCESS);
    EXPECT_EQ(recorder.MaxProgress(), 100);
    std::vector<std::string> ranges = stub_->RangeHeaders();
    ASSERT_EQ(ranges.size(), 1u);
    EXPECT_TRUE(ranges[0].empty()) << "a fresh download must not send Range, got: " << ranges[0];
    EXPECT_EQ(ReadFile(ZipPath(config.modelName)), body_);
    EXPECT_FALSE(FileUtils::IsExistPath(PartPath(config.modelName)));
}

HWTEST_F(HttpDownloadAdapterTest, HttpResume_PartOffsetIsBreakpoint, TestSize.Level1)
{
    const size_t offset = BODY_SIZE / 3;
    ASSERT_TRUE(SeedPart("range_model", offset));
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("range_model", Sha256Of(body_));
    stub_->SetScript(MakeScript(StubScript::Behaviour::HONOUR_RANGE));
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::DOWNLOAD_SUCCESS);
    // The part file length is the breakpoint: the request continues exactly there.
    std::vector<std::string> ranges = stub_->RangeHeaders();
    ASSERT_EQ(ranges.size(), 1u);
    EXPECT_EQ(ranges[0], "bytes=" + std::to_string(offset) + "-");
    EXPECT_EQ(ReadFile(ZipPath(config.modelName)), body_);
    EXPECT_FALSE(FileUtils::IsExistPath(PartPath(config.modelName)));
}

HWTEST_F(HttpDownloadAdapterTest, HttpResume_Response200Fallback, TestSize.Level1)
{
    const size_t offset = BODY_SIZE / 3;
    ASSERT_TRUE(SeedPart("ignored_range_model", offset));
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("ignored_range_model", Sha256Of(body_));
    stub_->SetScript(MakeScript(StubScript::Behaviour::IGNORE_RANGE));
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    // One Download() call suffices: when the server ignores Range the offset
    // is abandoned and the package is rewritten from zero in the same
    // download (design D-3, layer 1).
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::DOWNLOAD_SUCCESS);
    std::vector<std::string> ranges = stub_->RangeHeaders();
    ASSERT_EQ(ranges.size(), 2u);
    EXPECT_EQ(ranges[0], "bytes=" + std::to_string(offset) + "-");
    EXPECT_TRUE(ranges[1].empty()) << "the restart must not send Range, got: " << ranges[1];
    EXPECT_EQ(ReadFile(ZipPath(config.modelName)), body_);
    EXPECT_FALSE(FileUtils::IsExistPath(PartPath(config.modelName)));
}

HWTEST_F(HttpDownloadAdapterTest, HttpResume_StaleOffsetFallback, TestSize.Level1)
{
    // A part file longer than the package (the package was republished as a
    // smaller file): the server cannot satisfy the Range request (416).
    const size_t offset = BODY_SIZE + 4096;
    ASSERT_TRUE(SeedPart("stale_part_model", offset));
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("stale_part_model", Sha256Of(body_));
    stub_->SetScript(MakeScript(StubScript::Behaviour::HONOUR_RANGE));
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    // An unusable breakpoint is not retried: the package is downloaded whole.
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::DOWNLOAD_SUCCESS);
    std::vector<std::string> ranges = stub_->RangeHeaders();
    ASSERT_EQ(ranges.size(), 2u);
    EXPECT_EQ(ranges[0], "bytes=" + std::to_string(offset) + "-");
    EXPECT_TRUE(ranges[1].empty()) << "the restart must not send Range, got: " << ranges[1];
    EXPECT_EQ(ReadFile(ZipPath(config.modelName)), body_);
    EXPECT_FALSE(FileUtils::IsExistPath(PartPath(config.modelName)));
}

HWTEST_F(HttpDownloadAdapterTest, HttpResume_ShaMismatchCleanup, TestSize.Level1)
{
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("bad_hash_model", std::string(64, '0'));
    stub_->SetScript(MakeScript(StubScript::Behaviour::HONOUR_RANGE));
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    // The checksum gate belongs to the install chain (spec EB-5): the failure
    // is reported as INSTALL_FAILED, which the manager maps to
    // MANAGE_E_MODEL_INSTALL_FAILED. A whole package that fails is not
    // downloaded again (only a resumed one is, see the next case).
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::INSTALL_FAILED);
    EXPECT_EQ(stub_->RangeHeaders().size(), 1u);
    // A package that fails the checksum is not left behind in any form.
    EXPECT_FALSE(FileUtils::IsExistPath(ZipPath(config.modelName)));
    EXPECT_FALSE(FileUtils::IsExistPath(PartPath(config.modelName)));
}

HWTEST_F(HttpDownloadAdapterTest, HttpResume_CorruptedPartDownloadedWhole, TestSize.Level1)
{
    // A breakpoint whose content is damaged (the bytes on disk are not the
    // first bytes of the package): resuming from it assembles a package that
    // fails the checksum. One Download() call must still end with the
    // complete, verified package: the resumed attempt is dropped and the
    // package is downloaded from offset 0 in the same download (spec EB-4).
    const size_t offset = BODY_SIZE / 3;
    std::string damaged = body_.substr(0, offset);
    damaged[damaged.size() / 2] = static_cast<char>(damaged[damaged.size() / 2] ^ 0xFF);
    ASSERT_TRUE(WriteFile(PartPath("damaged_part_model"), damaged));
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("damaged_part_model", Sha256Of(body_));
    stub_->SetScript(MakeScript(StubScript::Behaviour::HONOUR_RANGE));
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::DOWNLOAD_SUCCESS);
    EXPECT_EQ(CountStatus(recorder.Statuses(), ModelUpgradeStatus::INSTALL_FAILED), 0u);
    EXPECT_EQ(CountStatus(recorder.Statuses(), ModelUpgradeStatus::DOWNLOAD_FAIL), 0u);
    std::vector<std::string> ranges = stub_->RangeHeaders();
    ASSERT_EQ(ranges.size(), 2u);
    EXPECT_EQ(ranges[0], "bytes=" + std::to_string(offset) + "-") << "the stored breakpoint is tried first";
    EXPECT_TRUE(ranges[1].empty()) << "the restart must not send Range, got: " << ranges[1];
    EXPECT_EQ(ReadFile(ZipPath(config.modelName)), body_);
    EXPECT_FALSE(FileUtils::IsExistPath(PartPath(config.modelName)));
}

HWTEST_F(HttpDownloadAdapterTest, HttpResume_NetworkLossKeepsPart, TestSize.Level1)
{
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("flaky_model", Sha256Of(body_));
    StubScript cut = MakeScript(StubScript::Behaviour::DROP_AFTER);
    cut.chunkSize = 16 * 1024;
    cut.dropAfter = 64 * 1024;
    stub_->SetScript(cut);
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    // The attempt fails, but what was received stays as the breakpoint.
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::DOWNLOAD_FAIL);
    ASSERT_TRUE(FileUtils::IsExistPath(PartPath(config.modelName)));
    uint64_t breakpoint = FileUtils::GetFileSize(PartPath(config.modelName));
    EXPECT_EQ(breakpoint, cut.dropAfter);
    EXPECT_FALSE(FileUtils::IsExistPath(ZipPath(config.modelName)));

    // The next download continues from that offset and completes the package.
    stub_->SetScript(MakeScript(StubScript::Behaviour::HONOUR_RANGE));
    CallbackRecorder resumed;
    ASSERT_EQ(Download(config, resumed), OK);
    ASSERT_TRUE(resumed.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    EXPECT_EQ(resumed.Terminal(), ModelUpgradeStatus::DOWNLOAD_SUCCESS);
    std::vector<std::string> ranges = stub_->RangeHeaders();
    ASSERT_EQ(ranges.size(), 2u);
    EXPECT_EQ(ranges[1], "bytes=" + std::to_string(breakpoint) + "-");
    EXPECT_EQ(ReadFile(ZipPath(config.modelName)), body_);
    EXPECT_FALSE(FileUtils::IsExistPath(PartPath(config.modelName)));
}

// The package cannot be reached at all: the route to it fails, the connection
// is closed before the first byte of the body. The download fails and nothing
// is published. The failure is confined to this transfer: a later request
// through a working route downloads the package whole.
HWTEST_F(HttpDownloadAdapterTest, HttpDownload_PackageUnreachable_DownloadFailNoPublish, TestSize.Level1)
{
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("unreachable_model", Sha256Of(body_));
    StubScript unreachable = MakeScript(StubScript::Behaviour::DROP_AFTER);
    unreachable.dropAfter = 0;
    stub_->SetScript(unreachable);
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::DOWNLOAD_FAIL);
    EXPECT_EQ(CountStatus(recorder.Statuses(), ModelUpgradeStatus::DOWNLOAD_SUCCESS), 0u);
    EXPECT_FALSE(FileUtils::IsExistPath(ZipPath(config.modelName)));

    // The route works again: nothing was received from the failed one, so
    // there is no breakpoint and the package is downloaded from zero.
    stub_->SetScript(MakeScript(StubScript::Behaviour::HONOUR_RANGE));
    CallbackRecorder retried;
    ASSERT_EQ(Download(config, retried), OK);
    ASSERT_TRUE(retried.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    EXPECT_EQ(retried.Terminal(), ModelUpgradeStatus::DOWNLOAD_SUCCESS);
    std::vector<std::string> ranges = stub_->RangeHeaders();
    ASSERT_EQ(ranges.size(), 2u);
    EXPECT_TRUE(ranges[1].empty()) << "the retry must not resume from the failed route, got: " << ranges[1];
    EXPECT_EQ(ReadFile(ZipPath(config.modelName)), body_);
    EXPECT_FALSE(FileUtils::IsExistPath(PartPath(config.modelName)));
}

HWTEST_F(HttpDownloadAdapterTest, HttpResume_PauseKeepsPart, TestSize.Level1)
{
    HttpDownloadAdapter &adapter = HttpDownloadAdapter::GetInstance();
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("pause_model", Sha256Of(body_));
    stub_->SetScript(MakeScript(StubScript::Behaviour::HONOUR_RANGE, true));
    recorder.ActOnFirstProgress([&adapter, &config] { EXPECT_EQ(adapter.Pause(config), OK); });
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::DOWNLOAD_PAUSE);
    // The part file survives the pause and holds exactly what was received.
    ASSERT_TRUE(FileUtils::IsExistPath(PartPath(config.modelName)));
    uint64_t breakpoint = FileUtils::GetFileSize(PartPath(config.modelName));
    EXPECT_GT(breakpoint, 0u);
    EXPECT_LT(breakpoint, static_cast<uint64_t>(BODY_SIZE));
    EXPECT_FALSE(FileUtils::IsExistPath(ZipPath(config.modelName)));

    // The next download continues from that offset and completes the package.
    stub_->SetScript(MakeScript(StubScript::Behaviour::HONOUR_RANGE));
    CallbackRecorder resumed;
    ASSERT_EQ(Download(config, resumed), OK);
    ASSERT_TRUE(resumed.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    EXPECT_EQ(resumed.Terminal(), ModelUpgradeStatus::DOWNLOAD_SUCCESS);
    std::vector<std::string> ranges = stub_->RangeHeaders();
    ASSERT_EQ(ranges.size(), 2u);
    EXPECT_TRUE(ranges[0].empty());
    EXPECT_EQ(ranges[1], "bytes=" + std::to_string(breakpoint) + "-");
    EXPECT_EQ(ReadFile(ZipPath(config.modelName)), body_);
    EXPECT_FALSE(FileUtils::IsExistPath(PartPath(config.modelName)));
}

HWTEST_F(HttpDownloadAdapterTest, HttpResume_CancelDeletesPart, TestSize.Level1)
{
    HttpDownloadAdapter &adapter = HttpDownloadAdapter::GetInstance();
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("cancel_model", Sha256Of(body_));
    stub_->SetScript(MakeScript(StubScript::Behaviour::HONOUR_RANGE, true));
    recorder.ActOnFirstProgress([&adapter, &config] { EXPECT_EQ(adapter.Cancel(config), OK); });
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::DOWNLOAD_CANCEL);
    EXPECT_LT(recorder.MaxProgress(), 100);
    // A canceled download leaves nothing behind.
    EXPECT_FALSE(FileUtils::IsExistPath(PartPath(config.modelName)));
    EXPECT_FALSE(FileUtils::IsExistPath(ZipPath(config.modelName)));
}

HWTEST_F(HttpDownloadAdapterTest, HttpResume_SupersededTransferStaysSilent, TestSize.Level1)
{
    // Cancel and immediately download the same model again, while the first
    // transfer is still running: it is superseded. It must stop without
    // writing to the part file any more and report nothing from then on
    // (invariant I-3); only the new transfer reports, with a complete package.
    HttpDownloadAdapter &adapter = HttpDownloadAdapter::GetInstance();
    CallbackRecorder superseded;
    CallbackRecorder current;
    ModelConfig config = MakeConfig("superseded_model", Sha256Of(body_));
    stub_->SetScript(MakeScript(StubScript::Behaviour::HONOUR_RANGE, true));
    superseded.ActOnFirstProgress([&adapter, &config, &current, this] {
        EXPECT_EQ(adapter.Cancel(config), OK);
        // Requests from now on are answered at full speed; the running
        // request of the first transfer keeps its slow script.
        stub_->SetScript(MakeScript(StubScript::Behaviour::HONOUR_RANGE));
        EXPECT_EQ(adapter.Download(config, current.Callback()), OK);
    });
    ASSERT_EQ(Download(config, superseded), OK);
    ASSERT_TRUE(current.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    // Give the superseded worker time to reach its silent exit.
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    EXPECT_EQ(current.Terminal(), ModelUpgradeStatus::DOWNLOAD_SUCCESS);
    EXPECT_EQ(ReadFile(ZipPath(config.modelName)), body_);
    EXPECT_EQ(superseded.Terminal(), ModelUpgradeStatus::INIT) << "a superseded transfer must not report";
    EXPECT_EQ(CountStatus(superseded.Statuses(), ModelUpgradeStatus::DOWNLOAD_FAIL), 0u);
    EXPECT_EQ(CountStatus(current.Statuses(), ModelUpgradeStatus::DOWNLOAD_FAIL), 0u);
    EXPECT_FALSE(FileUtils::IsExistPath(PartPath(config.modelName)));
}

// ---- progress reporting -----------------------------------------------------
// DOWNLOADING is reported from the transfer progress of libcurl, which can
// only tell how far a transfer has got when the size of the package is known.

// The size of the package is announced with Content-Length: DOWNLOADING is
// reported while the body is being delivered, with a progress strictly
// between the start and the end of the transfer.
HWTEST_F(HttpDownloadAdapterTest, HttpProgress_BodyWithContentLength_ReportsIntermediateDownloading, TestSize.Level1)
{
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("progress_model", Sha256Of(body_));
    stub_->SetScript(MakeScript(StubScript::Behaviour::HONOUR_RANGE, true));
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::DOWNLOAD_SUCCESS);
    std::vector<ModelUpgradeStatus> statuses = recorder.Statuses();
    ASSERT_FALSE(statuses.empty());
    ASSERT_EQ(statuses.back(), ModelUpgradeStatus::DOWNLOAD_SUCCESS);
    // Everything before the terminal status is a progress report ...
    EXPECT_EQ(CountStatus(statuses, ModelUpgradeStatus::DOWNLOADING), statuses.size() - 1);
    // ... and at least one of them lies strictly between the start and the end.
    EXPECT_GT(CountIntermediateProgress(recorder.Progresses()), 0u);
    EXPECT_LE(recorder.MaxProgress(), COMPLETE_PROGRESS);
    EXPECT_EQ(ReadFile(ZipPath(config.modelName)), body_);
}

// The package is delivered in chunked transfer coding without a
// Content-Length header (the way the cloud delivers its packages): the total
// is unknown, so no progress can be computed and no DOWNLOADING status is
// reported. The download nevertheless completes with a whole package.
HWTEST_F(HttpDownloadAdapterTest, HttpProgress_ChunkedWithoutContentLength_NoProgressReported, TestSize.Level1)
{
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("chunked_model", Sha256Of(body_));
    // As slow as the case above: with a known total this delivery reports progress for seconds.
    stub_->SetScript(MakeScript(StubScript::Behaviour::CHUNKED, true));
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::DOWNLOAD_SUCCESS);
    EXPECT_EQ(CountStatus(recorder.Statuses(), ModelUpgradeStatus::DOWNLOADING), 0u);
    EXPECT_EQ(PackageRequests(), 1u);
    std::vector<std::string> ranges = stub_->RangeHeaders();
    ASSERT_EQ(ranges.size(), 1u);
    EXPECT_TRUE(ranges[0].empty());
    EXPECT_EQ(ReadFile(ZipPath(config.modelName)), body_);
    EXPECT_FALSE(FileUtils::IsExistPath(PartPath(config.modelName)));
}

// ---- concurrent requests -----------------------------------------------------
//
// The libcurl of the small system resolves host names with gethostbyname(),
// which is not thread-safe: two requests that set up their connection at the
// same time can damage the heap of the process. The adapter therefore lets
// the connection setups of its requests run one after the other, and only
// them: the bodies are still transferred at the same time.

// The connection setup of a request runs alone. The stub of the first request
// delays its response, and the second request is started meanwhile: it may
// connect only after the first response has begun to arrive, which the
// times of the two stubs show.
HWTEST_F(HttpDownloadAdapterTest, HttpSetup_ConnectionSetupsRunOneAfterTheOther, TestSize.Level1)
{
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("setup_model_a", Sha256Of(body_));
    StubScript script = MakeScript(StubScript::Behaviour::HONOUR_RANGE);
    script.headDelayMs = HEAD_DELAY_MS;
    stub_->SetScript(script);
    ASSERT_EQ(Download(config, recorder), OK);
    // The first request has reached its stub and now waits for the response.
    ASSERT_TRUE(WaitForRequests(1)) << "the first request did not reach the stub";
    ASSERT_EQ(stub_->ResponseMs(), 0) << "the stub answered earlier than configured";
    std::shared_ptr<StubServer> second = StartSecondStub();
    ASSERT_NE(second, nullptr);
    second->SetScript(MakeScript(StubScript::Behaviour::HONOUR_RANGE));
    CallbackRecorder recorderB;
    ModelConfig configB = MakeConfig("setup_model_b", Sha256Of(body_));
    configB.downloadUrl = second->Url();
    ASSERT_EQ(Download(configB, recorderB), OK);
    ASSERT_TRUE(recorderB.WaitForTerminal()) << "no terminal status of the second request within " << WAIT_SECONDS << " s";
    EXPECT_EQ(recorderB.Terminal(), ModelUpgradeStatus::DOWNLOAD_SUCCESS);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status of the first request within " << WAIT_SECONDS << " s";
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::DOWNLOAD_SUCCESS);
    EXPECT_GE(second->AcceptMs(), stub_->ResponseMs())
        << "the second request connected before the first response began (accepted at "
        << second->AcceptMs() << " ms, first response at " << stub_->ResponseMs() << " ms)";
    EXPECT_EQ(ReadFile(ZipPath(config.modelName)), body_);
    EXPECT_EQ(ReadFile(ZipPath(configB.modelName)), body_);
}

// Only the connection setup waits. The first transfer delivers its body slowly
// (seconds); the second one starts with the first progress of the first one
// and is fast: it is finished while the first one is still running.
HWTEST_F(HttpDownloadAdapterTest, HttpSetup_BodiesStillTransferAtTheSameTime, TestSize.Level1)
{
    std::shared_ptr<StubServer> second = StartSecondStub();
    ASSERT_NE(second, nullptr);
    second->SetScript(MakeScript(StubScript::Behaviour::HONOUR_RANGE));
    CallbackRecorder recorderB;
    ModelConfig configB = MakeConfig("parallel_model_b", Sha256Of(body_));
    configB.downloadUrl = second->Url();
    int32_t rcB = OK;
    bool startedB = false;
    CallbackRecorder recorder;
    recorder.ActOnFirstProgress([this, &configB, &recorderB, &rcB, &startedB] {
        rcB = Download(configB, recorderB);
        startedB = true;
    });
    ModelConfig config = MakeConfig("parallel_model_a", Sha256Of(body_));
    stub_->SetScript(MakeScript(StubScript::Behaviour::HONOUR_RANGE, true));
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorderB.WaitForTerminal())
        << "the second transfer did not end within " << WAIT_SECONDS << " s (started: "
        << (startedB ? "yes" : "no") << ")";
    EXPECT_EQ(rcB, OK);
    EXPECT_EQ(recorderB.Terminal(), ModelUpgradeStatus::DOWNLOAD_SUCCESS);
    // The slow first transfer is still running when the fast second one has completed.
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::INIT) << "the second transfer waited for the end of the first one";
    EXPECT_LT(recorder.MaxProgress(), COMPLETE_PROGRESS);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status of the first transfer within " << WAIT_SECONDS << " s";
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::DOWNLOAD_SUCCESS);
    EXPECT_EQ(ReadFile(ZipPath(config.modelName)), body_);
    EXPECT_EQ(ReadFile(ZipPath(configB.modelName)), body_);
}

// ---- integrity gate ---------------------------------------------------------
//
// A package is installed only after its SHA-256 matched a checksum, and the
// checksum of a cloud model comes from its version descriptor. Without a
// checksum nothing is requested: the package would be installed unverified.

// The descriptor was obtained but carries no checksum: a failure of the
// install chain (like a checksum mismatch, EB-5), reported as INSTALL_FAILED.
HWTEST_F(HttpDownloadAdapterTest, HttpChecksum_DescriptorWithoutChecksum_NotDownloaded, TestSize.Level1)
{
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("no_checksum_model", "");  // the descriptor is the only checksum source
    config.versionUrl = DescriptorUrl();
    StubScript script = MakeScript(StubScript::Behaviour::HONOUR_RANGE);
    script.descriptorStatus = 200;
    script.descriptorBody = MakeDescriptor("v1.0.0", "");
    stub_->SetScript(script);
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::INSTALL_FAILED);
    EXPECT_EQ(PackageRequests(), 0u) << "the package was requested although its checksum is unknown";
    EXPECT_FALSE(FileUtils::IsExistPath(ZipPath(config.modelName)));
    EXPECT_FALSE(FileUtils::IsExistPath(PartPath(config.modelName)));
}

// The descriptor cannot be obtained (here: not found) and no checksum is
// configured: the download stage failed before any package request, so the
// outcome is the one of every other failed download.
HWTEST_F(HttpDownloadAdapterTest, HttpChecksum_DescriptorUnreachable_NotDownloaded, TestSize.Level1)
{
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("no_descriptor_model", "");
    config.versionUrl = DescriptorUrl();
    StubScript script = MakeScript(StubScript::Behaviour::HONOUR_RANGE);
    script.descriptorStatus = 404;
    stub_->SetScript(script);
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::DOWNLOAD_FAIL);
    EXPECT_EQ(PackageRequests(), 0u) << "the package was requested although its checksum is unknown";
    EXPECT_FALSE(FileUtils::IsExistPath(ZipPath(config.modelName)));
    EXPECT_FALSE(FileUtils::IsExistPath(PartPath(config.modelName)));
}

// Review finding C1-T1-SEC-01: a version query that fails while a part file
// exists must neither append to the unverified prefix nor publish it. The
// prefix stays as it is for a later request that knows the checksum.
HWTEST_F(HttpDownloadAdapterTest, HttpChecksum_QueryFailedWithPart_PartKeptNotPublished, TestSize.Level1)
{
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("stale_part_model", "");
    config.versionUrl = DescriptorUrl();
    const size_t prefix = 100 * 1024;
    ASSERT_TRUE(SeedPart(config.modelName, prefix));
    StubScript script = MakeScript(StubScript::Behaviour::HONOUR_RANGE);
    script.descriptorStatus = 404;
    stub_->SetScript(script);
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::DOWNLOAD_FAIL);
    EXPECT_EQ(PackageRequests(), 0u) << "the package was requested although its checksum is unknown";
    std::vector<std::string> paths = stub_->Paths();
    ASSERT_EQ(paths.size(), 1u);
    EXPECT_NE(paths[0].find("/version.json"), std::string::npos);
    ASSERT_TRUE(FileUtils::IsExistPath(PartPath(config.modelName)));
    EXPECT_EQ(FileUtils::GetFileSize(PartPath(config.modelName)), static_cast<uint64_t>(prefix));
    EXPECT_FALSE(FileUtils::IsExistPath(ZipPath(config.modelName)));
}

// Control: with the checksum taken from the descriptor the package is
// downloaded and verified, and the descriptor is asked for first.
HWTEST_F(HttpDownloadAdapterTest, HttpChecksum_DescriptorChecksum_DownloadedAndVerified, TestSize.Level1)
{
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("descriptor_model", "");
    config.versionUrl = DescriptorUrl();
    StubScript script = MakeScript(StubScript::Behaviour::HONOUR_RANGE);
    script.descriptorStatus = 200;
    script.descriptorBody = MakeDescriptor("v1.0.0", Sha256Of(body_));
    stub_->SetScript(script);
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::DOWNLOAD_SUCCESS);
    std::vector<std::string> paths = stub_->Paths();
    ASSERT_EQ(paths.size(), 2u);
    EXPECT_NE(paths[0].find("/version.json"), std::string::npos);
    EXPECT_EQ(paths[1], "/model.zip");
    EXPECT_EQ(ReadFile(ZipPath(config.modelName)), body_);
    EXPECT_FALSE(FileUtils::IsExistPath(PartPath(config.modelName)));
}

// The package was downloaded, but its SHA-256 differs from the checksum the
// cloud descriptor names: the package is neither published nor requested a
// second time, and the outcome is the one of a failed verification of the
// install chain (EB-5).
HWTEST_F(HttpDownloadAdapterTest, HttpChecksum_DescriptorChecksumMismatch_InstallFailedNotPublished, TestSize.Level1)
{
    CallbackRecorder recorder;
    ModelConfig config = MakeConfig("descriptor_mismatch_model", "");
    config.versionUrl = DescriptorUrl();
    StubScript script = MakeScript(StubScript::Behaviour::HONOUR_RANGE);
    script.descriptorStatus = 200;
    script.descriptorBody = MakeDescriptor("v1.0.0", Sha256Of(body_ + "differs"));
    stub_->SetScript(script);
    ASSERT_EQ(Download(config, recorder), OK);
    ASSERT_TRUE(recorder.WaitForTerminal()) << "no terminal status within " << WAIT_SECONDS << " s";
    EXPECT_EQ(recorder.Terminal(), ModelUpgradeStatus::INSTALL_FAILED);
    EXPECT_EQ(CountStatus(recorder.Statuses(), ModelUpgradeStatus::DOWNLOAD_SUCCESS), 0u);
    EXPECT_EQ(PackageRequests(), 1u) << "a whole package with a wrong checksum is not requested again";
    EXPECT_FALSE(FileUtils::IsExistPath(ZipPath(config.modelName)));
    EXPECT_FALSE(FileUtils::IsExistPath(PartPath(config.modelName)));
}

// ---- update rule ------------------------------------------------------------
//
// GetUpdateInfo derives the candidate version from the cloud support list and
// the installed baseline without any network access. A model that was never
// installed takes the highest version the cloud lists. An installed model is
// only offered a higher version inside its own major version; a model that is
// already at its highest listed version is not offered anything.

HWTEST_F(HttpDownloadAdapterTest, UpdateRule_NotInstalled_OffersHighestListedVersion, TestSize.Level1)
{
    ModelDownloadInfo info;
    ModelConfig config = MakeUpdateConfig({"v1.0.0", "v2.0.0"}, "");
    ASSERT_EQ(HttpDownloadAdapter::GetInstance().GetUpdateInfo(config, info), OK);
    EXPECT_EQ(info.GetStatus(), ModelStatus::NEED_UPDATE);
    EXPECT_EQ(info.GetVersion(), "v2.0.0");
    EXPECT_EQ(info.GetPath(), FileUtils::NormalizePath(PACKAGE_DIR + "/v2_0_0"));
}

HWTEST_F(HttpDownloadAdapterTest, UpdateRule_Installed_HigherMinorInSameMajorIsUpdate, TestSize.Level1)
{
    ModelDownloadInfo info;
    ModelConfig config = MakeUpdateConfig({"v1.0.0", "v2.0.0", "v2.1.0"}, "v2.0.0");
    ASSERT_EQ(HttpDownloadAdapter::GetInstance().GetUpdateInfo(config, info), OK);
    EXPECT_EQ(info.GetStatus(), ModelStatus::NEED_UPDATE);
    EXPECT_EQ(info.GetVersion(), "v2.1.0");
    EXPECT_EQ(info.GetPath(), FileUtils::NormalizePath(PACKAGE_DIR + "/v2_1_0"));
}

HWTEST_F(HttpDownloadAdapterTest, UpdateRule_Installed_HigherPatchInSameMajorIsUpdate, TestSize.Level1)
{
    ModelDownloadInfo info;
    ModelConfig config = MakeUpdateConfig({"v2.0.0", "v2.0.1"}, "v2.0.0");
    ASSERT_EQ(HttpDownloadAdapter::GetInstance().GetUpdateInfo(config, info), OK);
    EXPECT_EQ(info.GetStatus(), ModelStatus::NEED_UPDATE);
    EXPECT_EQ(info.GetVersion(), "v2.0.1");
}

// A higher major version alone is not an update for an installed model: a
// device with v1.0.0 is not offered v2.0.0.
HWTEST_F(HttpDownloadAdapterTest, UpdateRule_Installed_HigherMajorOnlyIsNoUpdate, TestSize.Level1)
{
    ModelDownloadInfo info;
    ModelConfig config = MakeUpdateConfig({"v1.0.0", "v2.0.0"}, "v1.0.0");
    ASSERT_EQ(HttpDownloadAdapter::GetInstance().GetUpdateInfo(config, info), OK);
    EXPECT_NE(info.GetStatus(), ModelStatus::NEED_UPDATE);
    EXPECT_NE(info.GetVersion(), "v2.0.0") << "a higher major version was offered to an installed model";
}

HWTEST_F(HttpDownloadAdapterTest, UpdateRule_Installed_HighestListedIsNoUpdate, TestSize.Level1)
{
    ModelDownloadInfo info;
    ModelConfig config = MakeUpdateConfig({"v1.0.0", "v2.0.0"}, "v2.0.0");
    ASSERT_EQ(HttpDownloadAdapter::GetInstance().GetUpdateInfo(config, info), OK);
    EXPECT_NE(info.GetStatus(), ModelStatus::NEED_UPDATE);
    EXPECT_NE(info.GetVersion(), "v1.0.0") << "a lower version was offered";
}

// ---- CA bundle --------------------------------------------------------------
//
// libcurl verifies the server against the bundle the adapter names or, when
// none is named, against the store built into libcurl. The lite libcurl has
// no such store, so on the small system the adapter must name the bundle the
// component installs with the image and that file must be readable; the
// standard system must name none, so that its libcurl keeps the built-in store.
#ifdef OHOS_ARCH_LITE
HWTEST_F(HttpDownloadAdapterTest, HttpsCa_LiteNamesInstalledBundle, TestSize.Level1)
{
    const std::string path = HttpDownloadAdapter::GetCaBundlePath();
    EXPECT_EQ(path, "/system/etc/ssl/certs/cacert.pem");
    EXPECT_EQ(access(path.c_str(), R_OK), 0) << "the CA bundle is missing on the device";
}
#else
HWTEST_F(HttpDownloadAdapterTest, HttpsCa_StandardSystemNamesNoBundle, TestSize.Level1)
{
    EXPECT_EQ(HttpDownloadAdapter::GetCaBundlePath(), "");
}
#endif

}  // namespace

}  // namespace ModelManagerService
}  // namespace OHOS
