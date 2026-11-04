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
#include <mutex>
#include <string>
#include <thread>

#include <gtest/gtest.h>

#include "iremote_broker.h"
#include "iremote_stub.h"
#include "model_status_callback_stub.h"
#include "mms_client.h"
#include "model_download_info.h"
#include "mms_error_code.h"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {
namespace {
constexpr int32_t E_OK_VALUE = 0;
constexpr int32_t SUPPORT_WAIT_SECONDS = 30;
constexpr int32_t DOWNLOAD_TIMEOUT_SECONDS = 120;
constexpr int32_t POLL_INTERVAL_MS = 1000;
const char *DEFAULT_MODEL = "ml_face_isface";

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

    // 0. Wait for the asynchronously refreshed support list.
    ASSERT_TRUE(WaitUntilModelSupported(modelName, SUPPORT_WAIT_SECONDS));

    // 1. Check update (local comparison, no network).
    ModelDownloadInfo checkInfo;
    checkInfo.SetName(modelName);
    bool isUpdateAvailable = false;
    int32_t ret = MMSClient::GetInstance().CheckUpdate(checkInfo, isUpdateAvailable);
    EXPECT_EQ(ret, E_OK_VALUE);
    ASSERT_EQ(ret, E_OK_VALUE);

    // 2. Register a status callback before downloading.
    sptr<SdkStatusCallback> callback = sptr<SdkStatusCallback>::MakeSptr();
    ModelDownloadInfo regInfo;
    regInfo.SetName(modelName);
    ret = MMSClient::GetInstance().RegisterStatusCallback(regInfo, callback);
    EXPECT_EQ(ret, E_OK_VALUE);
    ASSERT_EQ(ret, E_OK_VALUE);

    // 3. Trigger the download.
    ModelDownloadInfo downloadInfo;
    downloadInfo.SetName(modelName);
    ret = MMSClient::GetInstance().Download(downloadInfo);
    EXPECT_EQ(ret, E_OK_VALUE);
    ASSERT_EQ(ret, E_OK_VALUE);

    // 4. Wait for the terminal status.
    ModelStatus finalStatus = ModelStatus::UNKNOWN;
    int32_t finalError = 0;
    bool finished = callback->WaitForFinish(DOWNLOAD_TIMEOUT_SECONDS, finalStatus, finalError);
    EXPECT_TRUE(finished);
    EXPECT_EQ(finalError, E_OK_VALUE);
    EXPECT_EQ(finalStatus, ModelStatus::READY);

    // 5. Verify the install info after download.
    ModelDownloadInfo installInfo;
    ret = MMSClient::GetInstance().GetInstallInfo(modelName, installInfo);
    EXPECT_EQ(ret, E_OK_VALUE);
    EXPECT_EQ(installInfo.GetStatus(), ModelStatus::READY);
    EXPECT_FALSE(installInfo.GetVersion().empty());
    EXPECT_FALSE(installInfo.GetPath().empty());

    (void)MMSClient::GetInstance().UnregisterStatusCallback(regInfo);
}
}  // namespace ModelManagerService
}  // namespace OHOS
