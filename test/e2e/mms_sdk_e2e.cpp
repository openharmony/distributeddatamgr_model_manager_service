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

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

#include "iremote_broker.h"
#include "iremote_stub.h"
#include "model_status_callback_stub.h"
#include "mms_client.h"
#include "model_download_info.h"
#include "mms_error_code.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
constexpr int32_t E_OK_VALUE = 0;

// Receives download/install status pushed by the service and unblocks the
// main thread once a terminal status is reached.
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

std::string ToString(ModelStatus status)
{
    switch (status) {
        case ModelStatus::UNKNOWN: return "UNKNOWN";
        case ModelStatus::READY: return "READY";
        case ModelStatus::UNDOWNLOADED: return "UNDOWNLOADED";
        case ModelStatus::DOWNLOADING: return "DOWNLOADING";
        case ModelStatus::DOWNLOAD_FAILED: return "DOWNLOAD_FAILED";
        case ModelStatus::DOWNLOAD_PAUSED: return "DOWNLOAD_PAUSED";
        case ModelStatus::NEED_UPDATE: return "NEED_UPDATE";
        case ModelStatus::COPYING: return "COPYING";
        case ModelStatus::COPY_FAILED: return "COPY_FAILED";
        case ModelStatus::INSTALLING: return "INSTALLING";
        case ModelStatus::INSTALL_FAILED: return "INSTALL_FAILED";
        case ModelStatus::WAITING_AUTH: return "WAITING_AUTH";
        default: return "RUNTIME_STATE";
    }
}

void PrintInstallInfo(const std::string &modelName)
{
    ModelDownloadInfo info;
    int32_t ret = MMSClient::GetInstance().GetInstallInfo(modelName, info);
    printf("[GetInstallInfo] ret=%d name=%s version=%s status=%s enable=%d path=%s\n",
        ret, info.GetName().c_str(), info.GetVersion().c_str(),
        ToString(info.GetStatus()).c_str(), static_cast<int>(info.IsEnable()), info.GetPath().c_str());
}
}  // namespace

// Waits until the service recognizes the model. On first boot the support list
// is refreshed asynchronously over Wi-Fi, so the model may be unknown for a
// short while. GetInstallInfo returns TYPE_NOT_FOUND until then; once it
// returns OK or NOT_PRE_INSTALL the model is in the support list.
bool WaitUntilModelSupported(const std::string &modelName, int32_t waitSeconds)
{
    constexpr int32_t kIntervalMs = 1000;
    for (int32_t elapsed = 0; elapsed < waitSeconds; ++elapsed) {
        ModelDownloadInfo probe;
        int32_t ret = MMSClient::GetInstance().GetInstallInfo(modelName, probe);
        if (ret == static_cast<int32_t>(MMSError::E_OK) ||
            ret == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(kIntervalMs));
    }
    return false;
}

// Runs the SDK-side end-to-end flow:
//   1. CheckUpdate  (local comparison)
//   2. RegisterStatusCallback
//   3. Download (wait until READY / failure)
//   4. GetInstallInfo (verify installed version/path)
int32_t E2eRun(const std::string &modelName, int32_t timeoutSeconds)
{
    printf("==== MMS SDK end-to-end start, model=%s ====\n", modelName.c_str());

    // 0. Wait for the asynchronously refreshed support list to include the model.
    constexpr int32_t SUPPORT_WAIT_SECONDS = 30;
    if (!WaitUntilModelSupported(modelName, SUPPORT_WAIT_SECONDS)) {
        printf("[FAIL] Model not supported by the cloud list within %d seconds: %s\n",
            SUPPORT_WAIT_SECONDS, modelName.c_str());
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND);
    }

    // 1. Check update. This is a local comparison; no network is triggered.
    ModelDownloadInfo checkInfo;
    checkInfo.SetName(modelName);
    bool isUpdateAvailable = false;
    int32_t ret = MMSClient::GetInstance().CheckUpdate(checkInfo, isUpdateAvailable);
    printf("[CheckUpdate] ret=%d available=%d currentVersion=%s status=%s\n",
        ret, static_cast<int>(isUpdateAvailable), checkInfo.GetVersion().c_str(),
        ToString(checkInfo.GetStatus()).c_str());
    if (ret != E_OK_VALUE) {
        printf("[FAIL] CheckUpdate failed\n");
        return ret;
    }

    // 2. Register a status callback before starting the download.
    sptr<SdkStatusCallback> callback = sptr<SdkStatusCallback>::MakeSptr();
    ModelDownloadInfo regInfo;
    regInfo.SetName(modelName);
    ret = MMSClient::GetInstance().RegisterStatusCallback(regInfo, callback);
    printf("[RegisterStatusCallback] ret=%d\n", ret);
    if (ret != E_OK_VALUE) {
        printf("[FAIL] RegisterStatusCallback failed\n");
        return ret;
    }

    // 3. Query the install info before download for a baseline.
    PrintInstallInfo(modelName);

    // 4. Trigger the download.
    ModelDownloadInfo downloadInfo;
    downloadInfo.SetName(modelName);
    ret = MMSClient::GetInstance().Download(downloadInfo);
    printf("[Download] ret=%d\n", ret);
    if (ret != E_OK_VALUE) {
        printf("[FAIL] Download trigger failed\n");
        return ret;
    }

    // 5. Wait for the terminal status pushed through the callback.
    ModelStatus finalStatus = ModelStatus::UNKNOWN;
    int32_t finalError = 0;
    bool finished = callback->WaitForFinish(timeoutSeconds, finalStatus, finalError);
    printf("[Wait] finished=%d finalStatus=%s finalError=%d\n",
        static_cast<int>(finished), ToString(finalStatus).c_str(), finalError);
    if (!finished) {
        printf("[FAIL] Download did not finish within %d seconds\n", timeoutSeconds);
        return -1;
    }
    if (finalError != E_OK_VALUE || finalStatus != ModelStatus::READY) {
        printf("[FAIL] Download/install failed\n");
        return finalError != E_OK_VALUE ? finalError : -1;
    }

    // 6. Query the install info again and confirm the model is installed.
    PrintInstallInfo(modelName);

    (void)MMSClient::GetInstance().UnregisterStatusCallback(regInfo);
    printf("[PASS] MMS SDK end-to-end finished, model=%s\n", modelName.c_str());
    return E_OK_VALUE;
}
}  // namespace ModelManagerService
}  // namespace OHOS

int main(int argc, char *argv[])
{
    std::string modelName = "ml_face_isface";
    int32_t timeoutSeconds = 120;
    if (argc >= 2) {
        modelName = argv[1];
    }
    if (argc >= 3) {
        timeoutSeconds = std::atoi(argv[2]);
    }
    return OHOS::ModelManagerService::E2eRun(modelName, timeoutSeconds);
}
