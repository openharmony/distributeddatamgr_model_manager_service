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

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <fstream>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

#include <gtest/gtest.h>

#include "iremote_broker.h"
#include "iremote_stub.h"
#include "model_status_callback_stub.h"
#include "mms_client.h"
#include "model_download_info.h"
#include "mms_error_code.h"

#include "include/c_api/context_c.h"
#include "include/c_api/model_c.h"
#include "include/c_api/tensor_c.h"
#include "include/c_api/types_c.h"
#include "accesstoken_kit.h"
#include "token_setproc.h"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {
namespace {
constexpr int32_t E_OK_VALUE = 0;
constexpr int32_t SUPPORT_WAIT_SECONDS = 30;
constexpr int32_t DOWNLOAD_TIMEOUT_SECONDS = 180;
constexpr int32_t POLL_INTERVAL_MS = 1000;
const char *DEFAULT_MODEL = "ml_face_isface";
const char *RESOURCE_DIR = "/data/test/resource/";
// The concurrent-download test needs three distinct cloud models.
const char *CONCURRENT_MODEL_A = "ml_face_isface";
const char *CONCURRENT_MODEL_B = "ml_face_gesture";
const char *CONCURRENT_MODEL_C = "ml_face_pose";
const char *SERVICE_BOX_PATH = "/data/service/el1/public/dcas_service";
const char *SERVICE_PROCESS = "dcas_service";
constexpr int32_t SERVICE_KILL_WAIT_SECONDS = 3;
const float OUTPUT_ATOL = 1e-3f;
const float OUTPUT_RTOL = 1e-3f;
// A real MindSpore .ms model for this demo is ~1.4 MB; the old placeholder
// payload is only tens of bytes. Treat anything below this as not a real model.
constexpr size_t MIN_VALID_MODEL_BYTES = 64 * 1024;
// Multiplier that folds one decimal digit into a token id while parsing.
constexpr uint64_t TOKEN_ID_BASE = 10;

// ---------------------------------------------------------------------------
// Token setup: borrow a native token that holds the DCAS permissions so this
// shell-spawned demo can call the service (same approach as the client SDK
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
        SetSelfTokenID(mockTokenId);
        printf("[infer demo] using token of '%s': %llu\n", process.c_str(),
            static_cast<unsigned long long>(mockTokenId));
    }
};

class DemoTokenEnvironment : public ::testing::Environment {
public:
    void SetUp() override
    {
        MockNativeToken::Mock("msdp");
    }
};

namespace {
struct DemoTokenEnvironmentRegister {
    DemoTokenEnvironmentRegister()
    {
        ::testing::AddGlobalTestEnvironment(new DemoTokenEnvironment());
    }
} g_demoTokenEnvRegister;
}

// Receives download/install status pushed by the service and unblocks the
// test once a terminal status is reached.
class SdkStatusCallback : public ModelStatusCallbackStub {
public:
    ErrCode OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        lastError_ = error;
        lastStatus_ = info.GetStatus();
        lastVersion_ = info.GetVersion();
        lastPath_ = info.GetPath();
        lastProgress_ = info.GetProgress();
        if (IsTerminal(lastStatus_, error)) {
            finished_ = true;
            cond_.notify_all();
        }
        return ERR_NONE;
    }

    bool WaitForFinish(int32_t timeoutSeconds, ModelStatus &status, int32_t &error)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        bool done = cond_.wait_for(lock, std::chrono::seconds(timeoutSeconds), [this] { return finished_; });
        status = lastStatus_;
        error = lastError_;
        return done;
    }

    static bool IsTerminal(ModelStatus status, int32_t error)
    {
        if (error != E_OK_VALUE) {
            return true;
        }
        return status == ModelStatus::READY;
    }

private:
    std::mutex mutex_;
    std::condition_variable cond_;
    bool finished_ = false;
    int32_t lastError_ = 0;
    ModelStatus lastStatus_ = ModelStatus::UNKNOWN;
    std::string lastVersion_;
    std::string lastPath_;
    uint8_t lastProgress_ = 0;
};

// One status event as seen by the client, tagged with the receiving time.
struct ConcurrentEvent {
    std::string model;
    ModelStatus status;
    int32_t error;
    std::chrono::steady_clock::time_point when;
};

// Collects the status stream of several models at once and keeps a timeline
// so the test can prove that the downloads were actually in flight at the
// same time (see ConcurrentDownloads_ThreeModels).
class ConcurrentStatusCollector : public ModelStatusCallbackStub {
public:
    ErrCode OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        events_.push_back({info.GetName(), info.GetStatus(), error, std::chrono::steady_clock::now()});
        if (IsTerminal(info.GetStatus(), error)) {
            finishedModels_.insert(info.GetName());
            cond_.notify_all();
        }
        return ERR_NONE;
    }

    bool WaitAllFinished(int32_t timeoutSeconds, const std::vector<std::string> &models)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        return cond_.wait_for(lock, std::chrono::seconds(timeoutSeconds), [&models, this] {
            for (const std::string &model : models) {
                if (finishedModels_.count(model) == 0) {
                    return false;
                }
            }
            return true;
        });
    }

    // True when the first READY event of "first" arrived before the first
    // READY event of "second". Used for the completion-order concurrency
    // proof (see ConcurrentDownloads_ThreeModels): client-side DOWNLOADING
    // timestamps are unreliable because the callback for a large package is
    // delayed by its network time-to-first-byte, while the READY callback
    // fires directly when the service finishes the model.
    bool ReadyBefore(const std::string &first, const std::string &second)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto firstReady = FirstReadyTimeLocked(first);
        auto secondReady = FirstReadyTimeLocked(second);
        if (firstReady == none_ || secondReady == none_) {
            return false;
        }
        return firstReady < secondReady;
    }

    void DumpTimeline()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        printf("[concurrent] event timeline:\n");
        for (const ConcurrentEvent &event : events_) {
            printf("[concurrent] model=%s status=%d error=%d\n", event.model.c_str(),
                static_cast<int>(event.status), event.error);
        }
    }

private:
    bool IsTerminal(ModelStatus status, int32_t error)
    {
        if (error != E_OK_VALUE) {
            return true;
        }
        if (status == ModelStatus::READY || status == ModelStatus::DOWNLOAD_FAILED ||
            status == ModelStatus::DOWNLOAD_PAUSED || status == ModelStatus::INSTALL_FAILED) {
            return true;
        }
        return false;
    }

    std::chrono::steady_clock::time_point FirstReadyTimeLocked(const std::string &model)
    {
        for (const ConcurrentEvent &event : events_) {
            if (event.model == model && event.error == E_OK_VALUE && event.status == ModelStatus::READY) {
                return event.when;
            }
        }
        return none_;
    }

    std::chrono::steady_clock::time_point none_ = std::chrono::steady_clock::time_point::min();
    std::mutex mutex_;
    std::condition_variable cond_;
    std::vector<ConcurrentEvent> events_;
    std::set<std::string> finishedModels_;
};

// Waits until the service recognizes the model. On first boot the support list
// is refreshed asynchronously over Wi-Fi, so the model may be unknown briefly.
bool WaitUntilModelSupported(const std::string &modelName, int32_t waitSeconds)
{
    for (int32_t elapsed = 0; elapsed < waitSeconds; ++elapsed) {
        ModelDownloadInfo probe;
        int32_t ret = MMSClient::GetInstance().GetInstallInfo(modelName, probe);
        if (ret == static_cast<int32_t>(MMSError::E_OK) ||
            ret == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(POLL_INTERVAL_MS));
    }
    return false;
}

// Runs a shell command quietly and reports whether it exited with 0.
bool RunShellCommand(const std::string &cmd)
{
    std::string full = cmd + " >/dev/null 2>&1";
    return system(full.c_str()) == 0;
}

// Resets the given models to not-installed and restarts the on-demand service
// so it reloads its state from disk. There is no client-side Uninstall API;
// this mirrors the flow test's reset (remove install dirs plus the persisted
// status preference, fix ownership, kill the service process; samgr re-spawns
// it on the next IPC call). The restart also re-fetches the cloud support
// list, so newly added models are recognized.
void ResetModelsToNotInstalled(const std::vector<std::string> &models)
{
    for (const std::string &model : models) {
        RunShellCommand(std::string("rm -rf ") + SERVICE_BOX_PATH + "/models/" + model);
    }
    RunShellCommand(std::string("rm -rf ") + SERVICE_BOX_PATH + "/preference_xml");
    RunShellCommand(std::string("chown -R dcas_service:dcas_service ") + SERVICE_BOX_PATH + "/models");
    RunShellCommand(std::string("for p in $(pidof ") + SERVICE_PROCESS + "); do kill $p; done");
    std::this_thread::sleep_for(std::chrono::seconds(SERVICE_KILL_WAIT_SECONDS));
}

// Polls CheckUpdate until the model reports an available update. The service
// refreshes the cloud support list asynchronously after restart, so a newly
// added model may take a moment to be recognized.
bool WaitUntilUpdateAvailable(const std::string &modelName, int32_t waitSeconds)
{
    for (int32_t elapsed = 0; elapsed < waitSeconds; ++elapsed) {
        ModelDownloadInfo checkInfo;
        checkInfo.SetName(modelName);
        bool updateAvailable = false;
        int32_t ret = MMSClient::GetInstance().CheckUpdate(checkInfo, updateAvailable);
        if (ret == E_OK_VALUE && updateAvailable) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(POLL_INTERVAL_MS));
    }
    return false;
}

// Reads a whole file into bytes. Returns false if the file cannot be opened or
// is empty.
bool ReadBinaryFile(const std::string &path, std::vector<char> &out)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        return false;
    }
    std::streamsize size = file.tellg();
    if (size <= 0) {
        return false;
    }
    file.seekg(0, std::ios::beg);
    out.resize(static_cast<size_t>(size));
    if (!file.read(out.data(), size)) {
        return false;
    }
    return true;
}

// Locates an inference fixture (input/expected-output). The test framework
// pushes fixtures to /data/test/resource, but when the binary is run manually
// they sit next to the executable under resource/. Try both, plus the current
// working directory, and return the first existing match.
std::string ResolveResource(const std::string &fileName)
{
    char exePath[4096] = {0};
    ssize_t len = readlink("/proc/self/exe", exePath, sizeof(exePath) - 1);
    std::string exeDir;
    if (len > 0) {
        std::string exe(exePath);
        size_t slash = exe.find_last_of('/');
        if (slash != std::string::npos) {
            exeDir = exe.substr(0, slash);
        }
    }

    const std::string candidates[] = {
        std::string(RESOURCE_DIR) + fileName,                      // framework push
        exeDir + "/resource/" + fileName,                          // next to binary
        exeDir + "/" + fileName,                                   // binary dir
        std::string("./resource/") + fileName,                     // cwd/resource
        std::string("./") + fileName,                              // cwd
    };
    for (const std::string &candidate : candidates) {
        std::ifstream probe(candidate, std::ios::binary);
        if (probe.good()) {
            return candidate;
        }
    }
    return std::string(RESOURCE_DIR) + fileName;  // fall back to default for logging
}

// Registers a status callback, triggers a download and waits for READY. On
// success fills installInfo from the service.
bool DownloadAndWaitReady(const std::string &modelName, ModelDownloadInfo &installInfo)
{
    sptr<SdkStatusCallback> callback = sptr<SdkStatusCallback>::MakeSptr();
    ModelDownloadInfo regInfo;
    regInfo.SetName(modelName);
    int32_t ret = MMSClient::GetInstance().RegisterStatusCallback(regInfo, callback);
    if (ret != E_OK_VALUE) {
        printf("[infer demo] RegisterStatusCallback failed, ret=%d\n", ret);
        return false;
    }

    ModelDownloadInfo downloadInfo;
    downloadInfo.SetName(modelName);
    ret = MMSClient::GetInstance().Download(downloadInfo);
    if (ret != E_OK_VALUE) {
        printf("[infer demo] Download trigger failed, ret=%d\n", ret);
        (void)MMSClient::GetInstance().UnregisterStatusCallback(regInfo);
        return false;
    }
    printf("[infer demo] download triggered for %s, waiting up to %ds\n", modelName.c_str(),
        DOWNLOAD_TIMEOUT_SECONDS);

    ModelStatus finalStatus = ModelStatus::UNKNOWN;
    int32_t finalError = 0;
    bool finished = callback->WaitForFinish(DOWNLOAD_TIMEOUT_SECONDS, finalStatus, finalError);
    (void)MMSClient::GetInstance().UnregisterStatusCallback(regInfo);
    if (!finished) {
        printf("[infer demo] download timed out after %ds\n", DOWNLOAD_TIMEOUT_SECONDS);
        return false;
    }
    if (finalError != E_OK_VALUE || finalStatus != ModelStatus::READY) {
        printf("[infer demo] download failed, error=%d finalStatus=%d\n", finalError,
            static_cast<int>(finalStatus));
        return false;
    }

    ret = MMSClient::GetInstance().GetInstallInfo(modelName, installInfo);
    if (ret != E_OK_VALUE || installInfo.GetStatus() != ModelStatus::READY) {
        printf("[infer demo] GetInstallInfo after download failed, ret=%d status=%d\n", ret,
            ret == E_OK_VALUE ? static_cast<int>(installInfo.GetStatus()) : -1);
        return false;
    }
    printf("[infer demo] download finished, installed version=%s path=%s\n",
        installInfo.GetVersion().c_str(), installInfo.GetPath().c_str());
    return true;
}

// Runs CheckUpdate -> Download and waits until the model reaches READY. When
// the model is already installed it simply verifies READY without downloading.
bool EnsureModelReady(const std::string &modelName, ModelDownloadInfo &installInfo)
{
    if (!WaitUntilModelSupported(modelName, SUPPORT_WAIT_SECONDS)) {
        printf("[infer demo] model %s not recognized within %ds\n", modelName.c_str(),
            SUPPORT_WAIT_SECONDS);
        return false;
    }

    ModelDownloadInfo checkInfo;
    checkInfo.SetName(modelName);
    bool isUpdateAvailable = false;
    int32_t ret = MMSClient::GetInstance().CheckUpdate(checkInfo, isUpdateAvailable);
    if (ret != E_OK_VALUE) {
        printf("[infer demo] CheckUpdate failed for %s, ret=%d\n", modelName.c_str(), ret);
        return false;
    }
    printf("[infer demo] CheckUpdate model=%s updateAvailable=%d\n", modelName.c_str(),
        static_cast<int>(isUpdateAvailable));

    // Probe the currently installed version before deciding whether to download.
    ModelDownloadInfo current;
    if (MMSClient::GetInstance().GetInstallInfo(modelName, current) == E_OK_VALUE) {
        printf("[infer demo] current install: version=%s status=%d path=%s\n",
            current.GetVersion().c_str(), static_cast<int>(current.GetStatus()), current.GetPath().c_str());
    } else {
        printf("[infer demo] model %s is not installed yet\n", modelName.c_str());
    }

    // An update (or first install) is available: download it.
    if (isUpdateAvailable) {
        return DownloadAndWaitReady(modelName, installInfo);
    }

    // Already installed and up to date: reuse it without downloading.
    ret = MMSClient::GetInstance().GetInstallInfo(modelName, installInfo);
    if (ret != E_OK_VALUE || installInfo.GetStatus() != ModelStatus::READY) {
        printf("[infer demo] no update but model not READY, ret=%d status=%d\n", ret,
            ret == E_OK_VALUE ? static_cast<int>(installInfo.GetStatus()) : -1);
        return false;
    }
    printf("[infer demo] reuse installed model version=%s path=%s\n",
        installInfo.GetVersion().c_str(), installInfo.GetPath().c_str());
    return true;
}

// Repacks float input from NCHW (the layout of the pushed .input fixture) to
// NHWC (the layout expected by this model's input tensor). For shape
// [N, H, W, C]: out[n*H*W*C + h*W*C + w*C + c] = in[n*C*H*W + c*H*W + h*W + w].
bool RepackNchwToNhwc(const std::vector<float> &nchw, const int64_t *shape, size_t rank,
                      std::vector<float> &nhwc)
{
    if (rank != 4 || shape == nullptr) {
        return false;
    }
    int64_t n = shape[0];
    int64_t h = shape[1];
    int64_t w = shape[2];
    int64_t c = shape[3];
    if (n <= 0 || h <= 0 || w <= 0 || c <= 0 ||
        n * h * w * c != static_cast<int64_t>(nchw.size())) {
        return false;
    }
    nhwc.assign(nchw.size(), 0.0f);
    for (int64_t ni = 0; ni < n; ++ni) {
        for (int64_t ci = 0; ci < c; ++ci) {
            for (int64_t hw = 0; hw < h * w; ++hw) {
                int64_t srcIdx = ni * c * h * w + ci * h * w + hw;
                int64_t dstIdx = ni * h * w * c + hw * c + ci;
                nhwc[static_cast<size_t>(dstIdx)] = nchw[static_cast<size_t>(srcIdx)];
            }
        }
    }
    return true;
}

// Fills every model input tensor from the corresponding pushed .input file
// (single input for this demo model).
bool FillInputs(OH_AI_TensorHandleArray inputs, const std::string &modelName)
{
    if (inputs.handle_num == 0 || inputs.handle_list == nullptr) {
        printf("[infer demo] model has no input tensors\n");
        return false;
    }
    printf("[infer demo] model inputs: %zu\n", inputs.handle_num);
    for (size_t i = 0; i < inputs.handle_num; ++i) {
        OH_AI_TensorHandle tensor = inputs.handle_list[i];
        void *data = OH_AI_TensorGetMutableData(tensor);
        int64_t elements = OH_AI_TensorGetElementNum(tensor);
        if (data == nullptr || elements <= 0) {
            printf("[infer demo] invalid input tensor %zu: data=%p elements=%lld\n", i, data,
                static_cast<long long>(elements));
            return false;
        }
        std::string inputName = modelName + "_" + std::to_string(i) + ".input";
        std::string inputPath = ResolveResource(inputName);
        std::vector<char> inputBytes;
        if (!ReadBinaryFile(inputPath, inputBytes)) {
            printf("[infer demo] missing input file: %s\n", inputPath.c_str());
            return false;
        }
        if (static_cast<int64_t>(inputBytes.size()) != elements * static_cast<int64_t>(sizeof(float))) {
            printf("[infer demo] input size mismatch for tensor %zu: file=%zu expect=%lld\n", i,
                inputBytes.size(), static_cast<long long>(elements * sizeof(float)));
            return false;
        }

        // The fixture is stored in NCHW; this model expects NHWC, so repack.
        size_t shapeNum = 0;
        const int64_t *shape = OH_AI_TensorGetShape(tensor, &shapeNum);
        std::vector<float> src(elements);
        std::copy(inputBytes.begin(), inputBytes.end(), reinterpret_cast<char *>(src.data()));
        std::vector<float> dst;
        bool repacked = RepackNchwToNhwc(src, shape, shapeNum, dst);
        const std::vector<float> &finalInput = repacked ? dst : src;
        if (!repacked) {
            printf("[infer demo] input tensor %zu rank=%zu is not rank-4 NHWC, using raw layout\n",
                i, shapeNum);
        }
        std::copy(reinterpret_cast<const char *>(finalInput.data()),
                  reinterpret_cast<const char *>(finalInput.data()) + inputBytes.size(),
                  static_cast<char *>(data));
        printf("[infer demo] input tensor %zu '%s' filled, elements=%lld (%zu bytes), transposed=%d\n",
            i, OH_AI_TensorGetName(tensor), static_cast<long long>(elements), inputBytes.size(),
            static_cast<int>(repacked));
    }
    return true;
}

// Expected outputs of the test resource are stored as an int32 shape header
// followed by float32 values. Locate the float payload and compare each output
// tensor element-wise within a tolerance.
bool CompareOutputs(OH_AI_TensorHandleArray outputs, const std::string &modelName)
{
    std::string expectPath = ResolveResource(modelName + "0.output");
    std::vector<char> expectBytes;
    if (!ReadBinaryFile(expectPath, expectBytes)) {
        printf("[infer demo] missing expected output: %s\n", expectPath.c_str());
        return false;
    }
    constexpr size_t HEADER_WORDS = 3;  // rank + two shape dims for this model
    size_t headerBytes = HEADER_WORDS * sizeof(int32_t);
    if (expectBytes.size() <= headerBytes) {
        printf("[infer demo] expected output file too small: %s (%zu bytes)\n", expectPath.c_str(),
            expectBytes.size());
        return false;
    }
    if (outputs.handle_num == 0 || outputs.handle_list == nullptr) {
        printf("[infer demo] model produced no output tensors\n");
        return false;
    }
    printf("[infer demo] model outputs: %zu\n", outputs.handle_num);

    const float *expect = reinterpret_cast<const float *>(expectBytes.data() + headerBytes);
    size_t expectCount = (expectBytes.size() - headerBytes) / sizeof(float);

    size_t offset = 0;
    for (size_t i = 0; i < outputs.handle_num; ++i) {
        OH_AI_TensorHandle tensor = outputs.handle_list[i];
        const float *actual = reinterpret_cast<const float *>(OH_AI_TensorGetMutableData(tensor));
        int64_t elements = OH_AI_TensorGetElementNum(tensor);
        if (actual == nullptr || elements <= 0 ||
            offset + static_cast<size_t>(elements) > expectCount) {
            printf("[infer demo] invalid output tensor %zu '%s': data=%p elements=%lld expectCount=%zu\n",
                i, OH_AI_TensorGetName(tensor), actual, static_cast<long long>(elements), expectCount);
            return false;
        }
        printf("[infer demo] output tensor %zu '%s' elements=%lld\n", i, OH_AI_TensorGetName(tensor),
            static_cast<long long>(elements));
        for (int64_t j = 0; j < elements; ++j) {
            float expected = expect[offset + static_cast<size_t>(j)];
            float diff = fabsf(actual[j] - expected);
            float allowed = OUTPUT_ATOL + OUTPUT_RTOL * fabsf(expected);
            if (diff > allowed) {
                printf("[infer demo] output mismatch tensor=%zu idx=%lld actual=%f expect=%f diff=%f allowed=%f\n",
                    i, static_cast<long long>(j), actual[j], expected, diff, allowed);
                return false;
            }
        }
        offset += static_cast<size_t>(elements);
    }
    printf("[infer demo] output verified, %zu float values match expected\n", offset);
    return true;
}

// Builds (loads) a MindSpore Lite model from the downloaded file on CPU.
// Returns a valid handle only when the build succeeds; on failure all
// allocated resources are released.
OH_AI_ModelHandle BuildDownloadedModel(const std::string &modelPath, OH_AI_ContextHandle &context)
{
    context = OH_AI_ContextCreate();
    if (context == nullptr) {
        return nullptr;
    }
    OH_AI_DeviceInfoHandle cpuInfo = OH_AI_DeviceInfoCreate(OH_AI_DEVICETYPE_CPU);
    if (cpuInfo == nullptr) {
        OH_AI_ContextDestroy(&context);
        return nullptr;
    }
    OH_AI_ContextAddDeviceInfo(context, cpuInfo);

    OH_AI_ModelHandle model = OH_AI_ModelCreate();
    if (model == nullptr) {
        OH_AI_ContextDestroy(&context);
        return nullptr;
    }
    OH_AI_Status buildRet =
        OH_AI_ModelBuildFromFile(model, modelPath.c_str(), OH_AI_MODELTYPE_MINDIR, context);
    if (buildRet != OH_AI_STATUS_SUCCESS) {
        printf("[infer demo] ModelBuildFromFile failed: %d, path=%s\n", buildRet, modelPath.c_str());
        OH_AI_ModelDestroy(&model);
        OH_AI_ContextDestroy(&context);
        return nullptr;
    }
    printf("[infer demo] ModelBuildFromFile succeeded (CPU backend)\n");
    return model;
}

// Fills inputs, runs one inference and compares outputs against the pushed
// expected result.
bool ExecuteAndVerify(OH_AI_ModelHandle model, const std::string &modelName)
{
    OH_AI_TensorHandleArray inputs = OH_AI_ModelGetInputs(model);
    if (!FillInputs(inputs, modelName)) {
        return false;
    }
    OH_AI_TensorHandleArray outputs;
    OH_AI_Status predictRet = OH_AI_ModelPredict(model, inputs, &outputs, nullptr, nullptr);
    if (predictRet != OH_AI_STATUS_SUCCESS) {
        printf("[infer demo] ModelPredict failed: %d\n", predictRet);
        return false;
    }
    printf("[infer demo] ModelPredict succeeded, verifying outputs\n");
    return CompareOutputs(outputs, modelName);
}

// Loads the downloaded model with MindSpore Lite, runs one inference and
// unloads it. The model file is the single extension-less entry inside the
// install version directory (path/<modelName>).
bool RunMindSporeInference(const ModelDownloadInfo &installInfo, const std::string &modelName)
{
    if (installInfo.GetPath().empty()) {
        printf("[infer demo] empty install path\n");
        return false;
    }
    std::string modelPath = installInfo.GetPath();
    if (modelPath.back() != '/') {
        modelPath.push_back('/');
    }
    modelPath += modelName;

    std::vector<char> probe;
    if (!ReadBinaryFile(modelPath, probe)) {
        printf("[infer demo] downloaded model file not readable: %s\n", modelPath.c_str());
        return false;
    }
    printf("[infer demo] loading downloaded model: %s (%zu bytes)\n", modelPath.c_str(), probe.size());
    if (probe.size() < MIN_VALID_MODEL_BYTES) {
        printf("[infer demo] WARNING: model file is only %zu bytes, far smaller than a real "
               "MindSpore model (>=%zu).\n", probe.size(), MIN_VALID_MODEL_BYTES);
        printf("[infer demo] This looks like the old placeholder package, not the real v2_1 model.\n");
        printf("[infer demo] install version=%s path=%s\n", installInfo.GetVersion().c_str(),
            installInfo.GetPath().c_str());
        printf("[infer demo] Fix: publish the updated model_repository_demo (v2_1 zip + version.json "
               "+ support_models.json) to the server, refresh the support list, then re-run.\n");
        return false;
    }

    // 1. Load/build the model downloaded by MMS.
    OH_AI_ContextHandle context = nullptr;
    OH_AI_ModelHandle model = BuildDownloadedModel(modelPath, context);
    if (model == nullptr) {
        printf("[infer demo] failed to build model file %s (install version=%s)\n", modelPath.c_str(),
            installInfo.GetVersion().c_str());
        return false;
    }

    // 2-3. Fill inputs, run inference and verify the result.
    bool verified = ExecuteAndVerify(model, modelName);

    // 4. Unload the model and release the context.
    OH_AI_ModelDestroy(&model);
    OH_AI_ContextDestroy(&context);
    if (verified) {
        printf("[infer demo] inference PASSED, model unloaded\n");
    } else {
        printf("[infer demo] inference FAILED, model unloaded\n");
    }
    return verified;
}
}  // namespace

class MmsDownloadDemo : public testing::Test {
public:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}
    void SetUp() {}
    void TearDown() {}
};

// Checks an update, downloads the model over HTTPS, and verifies the install
// info against the running service on a Wi-Fi connected device.
HWTEST_F(MmsDownloadDemo, DownloadModel_Ready, TestSize.Level1)
{
    const std::string modelName = DEFAULT_MODEL;
    ModelDownloadInfo installInfo;
    ASSERT_TRUE(EnsureModelReady(modelName, installInfo));
    EXPECT_EQ(installInfo.GetStatus(), ModelStatus::READY);
    EXPECT_FALSE(installInfo.GetVersion().empty());
    EXPECT_FALSE(installInfo.GetPath().empty());
}

// After the HTTPS download reaches READY, loads the downloaded model file with
// MindSpore Lite, runs one inference on the pushed input, verifies the result,
// and unloads the model.
HWTEST_F(MmsDownloadDemo, DownloadedModel_LoadInferUnload, TestSize.Level1)
{
    const std::string modelName = DEFAULT_MODEL;
    ModelDownloadInfo installInfo;
    ASSERT_TRUE(EnsureModelReady(modelName, installInfo));
    EXPECT_FALSE(installInfo.GetPath().empty());

    ASSERT_TRUE(RunMindSporeInference(installInfo, modelName));
}

// Triggers three distinct model downloads in one burst and verifies that the
// service runs them concurrently: model A is a real multi-megabyte package,
// while B and C are small packages that finish quickly. The concurrency proof
// uses completion order instead of DOWNLOADING timestamps, which are
// unreliable on the client side (the callback for a large package is delayed
// by its network time-to-first-byte): pose is the last task in both the
// submission order (A, B, C) and the dictionary order (B, A, C) the pending
// queue picks heads by, so on a serial pipeline pose can never finish before
// the large model; gesture finishing before A additionally rules out
// submission-order serial execution. Both small models reaching READY before
// A proves all three downloads ran at the same time.
HWTEST_F(MmsDownloadDemo, ConcurrentDownloads_ThreeModels, TestSize.Level1)
{
    const std::vector<std::string> models = {CONCURRENT_MODEL_A, CONCURRENT_MODEL_B, CONCURRENT_MODEL_C};

    // Reset all three to not-installed; the service restart also refreshes
    // the cloud support list so the newly added model is recognized.
    ResetModelsToNotInstalled(models);
    for (const std::string &model : models) {
        ASSERT_TRUE(WaitUntilUpdateAvailable(model, SUPPORT_WAIT_SECONDS))
            << "model " << model << " not recognized or no update available";
    }

    // One shared collector receives the status stream of all three models.
    sptr<ConcurrentStatusCollector> collector = sptr<ConcurrentStatusCollector>::MakeSptr();
    for (const std::string &model : models) {
        ModelDownloadInfo regInfo;
        regInfo.SetName(model);
        ASSERT_EQ(MMSClient::GetInstance().RegisterStatusCallback(regInfo, collector), E_OK_VALUE);
    }

    // Trigger the three downloads back to back; each Download IPC returns
    // immediately, so all three tasks enter the pipeline within milliseconds.
    for (const std::string &model : models) {
        ModelDownloadInfo downloadInfo;
        downloadInfo.SetName(model);
        ASSERT_EQ(MMSClient::GetInstance().Download(downloadInfo), E_OK_VALUE);
    }
    printf("[concurrent] three downloads triggered\n");

    // Every model must end READY.
    ASSERT_TRUE(collector->WaitAllFinished(DOWNLOAD_TIMEOUT_SECONDS, models));
    for (const std::string &model : models) {
        ModelDownloadInfo info;
        int32_t ret = MMSClient::GetInstance().GetInstallInfo(model, info);
        EXPECT_EQ(ret, E_OK_VALUE);
        if (ret == E_OK_VALUE) {
            EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
        }
    }

    // Concurrency proof via completion order: both small packages must have
    // reached READY before the large one. On any serial schedule (submission
    // order or dictionary order) pose is always the last task to finish, so
    // it can never precede the large model.
    if (!collector->ReadyBefore(CONCURRENT_MODEL_C, CONCURRENT_MODEL_A) ||
        !collector->ReadyBefore(CONCURRENT_MODEL_B, CONCURRENT_MODEL_A)) {
        printf("[concurrent] a small model did not finish before the large one\n");
        collector->DumpTimeline();
        FAIL();
    }
    printf("[concurrent] both small models finished before the large one\n");
}
}  // namespace ModelManagerService
}  // namespace OHOS
