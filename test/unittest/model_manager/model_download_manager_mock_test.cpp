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

// std headers must be included before private is redefined.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <future>
#include <initializer_list>
#include <thread>
#include <unistd.h>

#define private public
#include <gtest/gtest.h>
#include <memory>

#include "mms_error_code.h"
#include "mms_ffrt.h"
#include "file_utils.h"
#include "model_download_info.h"
#include "model_download_manager.h"
#undef private

#include "mock/model_download_manager_mock.h"
#include "mock/model_download_adapter_mock.h"

namespace OHOS {
namespace ModelManagerService {
using namespace testing;
using namespace testing::ext;
namespace {
// downloadQueue_/pendingDownloadQueue_ are deques of (name, config) pairs.
size_t DequeCount(const std::deque<std::pair<std::string, ModelConfig>> &queue, const std::string &name)
{
    return static_cast<size_t>(std::count_if(queue.begin(), queue.end(),
        [&name](const std::pair<std::string, ModelConfig> &item) { return item.first == name; }));
}

// The network mock is a singleton shared by every case: a case that reports the
// network as unavailable restores "available" when it ends.
void RestoreNetworkMock()
{
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
}

// Started from inside the download callback: tells whether another thread can take a
// lock of the manager while the callback runs. A lock still held there is one the
// callback chain may wait for on another thread, which deadlocks the two.
// Seconds a lock probe waits for the lock before it counts as held.
constexpr int LOCK_PROBE_TIMEOUT_SECONDS = 5;

class LockProbe {
public:
    explicit LockProbe(std::function<void()> acquire)
    {
        result_ = std::async(std::launch::async, [acquire]() {
            acquire();
            return true;
        });
    }

    bool TakenInTime()
    {
        return result_.wait_for(std::chrono::seconds(LOCK_PROBE_TIMEOUT_SECONDS)) == std::future_status::ready;
    }

    // Called once the code under test has returned, so that a blocked thread is released.
    void Wait()
    {
        result_.wait();
    }

private:
    std::future<bool> result_;
};

// What the business was told about a status the service restored after a cancel.
struct RestoreRecord {
    int32_t count = 0;
    int32_t err = static_cast<int32_t>(MMSError::E_FAULT);
    ModelStatus status = ModelStatus::UNKNOWN;
    std::string name;
    std::string version;
    std::string path;
};

// Makes the manager record every restored status it reports.
void RecordRestores(ModelDownloadManager *manager, RestoreRecord &record)
{
    manager->statusRestoredCallback_ = [&record](int32_t err, ModelDownloadInfo &info) {
        ++record.count;
        record.err = err;
        record.status = info.GetStatus();
        record.name = info.GetName();
        record.version = info.GetVersion();
        record.path = info.GetPath();
        return static_cast<int32_t>(MMSError::E_OK);
    };
}

// Calls HandleNetworkPausedTask for a pause the service did not ask for.
int32_t HandleAdapterPause(ModelDownloadManager *manager, const ModelConfig &config)
{
    bool pausedByService = false;
    return manager->HandleNetworkPausedTask(config, pausedByService);
}
}  // namespace
using ::testing::Return;
using ::testing::_;
using ::testing::DoAll;
using ::testing::Invoke;
using ::testing::SetArgReferee;
using ::testing::StrEq;

const std::string TEST_MODEL_NAME = "test_model";
const std::string TEST_VERSION = "11100000001";

class ModelDownloadManagerMockTest : public testing::Test {
public:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}

    void SetUp() override
    {
        modelStatusMock_ = ModelStatusManagerMock::GetInstance();
        modelConfigMock_ = ModelConfigManagerMock::GetInstance();
        commonUtilsMock_ = CommonUtilsMock::GetInstance();
        eventManagerMock_ = MmsCommonEventManagerMock::GetInstance();
        timerMock_ = MMSTimerMock::GetInstance();
        xmlParserMock_ = ModelXmlParserMock::GetInstance();
        manager_ = &ModelDownloadManager::GetInstance();
        manager_->SetDownloadExtend(&downloadAdapterMock_);
        manager_->downloadQueue_.clear();
        manager_->pendingDownloadQueue_.clear();
        manager_->activeDownloads_.clear();
        manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
        EXPECT_CALL(*timerMock_, CancelAllTimer()).WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    }

    void TearDown() override
    {
        manager_->downloadQueue_.clear();
        manager_->pendingDownloadQueue_.clear();
        manager_->activeDownloads_.clear();
        manager_->downloadCallback_ = nullptr;
        manager_->statusRestoredCallback_ = nullptr;
        // State touched only by the migrated cases; a thrown test can leave the
        // scheduling latch or a stale latch/auth hook behind otherwise.
        manager_->userPausedModels_.clear();
        manager_->authCheckFunc_ = nullptr;
        manager_->isScheduling_ = false;
        manager_->rescheduleRequested_ = false;
    }

protected:
    ModelStatusManagerMock *modelStatusMock_ = nullptr;
    ModelConfigManagerMock *modelConfigMock_ = nullptr;
    ModelDownloadAdapterMock downloadAdapterMock_;
    CommonUtilsMock *commonUtilsMock_ = nullptr;
    MmsCommonEventManagerMock *eventManagerMock_ = nullptr;
    MMSTimerMock *timerMock_ = nullptr;
    ModelXmlParserMock *xmlParserMock_ = nullptr;
    ModelDownloadManager *manager_ = nullptr;
};

ModelConfig CreateTestConfig(const std::string& modelName = TEST_MODEL_NAME,
                             bool modelEnable = true,
                             NetworkType network = NetworkType::NETWORK_ONLY_WIFI)
{
    ModelConfig config;
    config.modelName = modelName;
    config.modelVersionCode = TEST_VERSION;
    config.serviceName = "mms_service";
    config.otaPath = "/data/ota";
    config.downloadPath = "/data/download";
    config.modelEnable = modelEnable;
    config.network = network;
    return config;
}

HWTEST_F(ModelDownloadManagerMockTest, Pause_ModelNotDownloading, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->Pause(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, Pause_Success, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->Pause(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, Pause_PauseDownloadModelFailed, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));

    int32_t ret = manager_->Pause(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_FAULT));
}

HWTEST_F(ModelDownloadManagerMockTest, Cancel_Success, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    EXPECT_CALL(downloadAdapterMock_, Cancel(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->Cancel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, Cancel_CancelDownloadModelFailed, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    EXPECT_CALL(downloadAdapterMock_, Cancel(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));

    int32_t ret = manager_->Cancel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_FAULT));
}

HWTEST_F(ModelDownloadManagerMockTest, Resume_ModelNotPaused, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    manager_->activeDownloads_.clear();
    
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::DOWNLOADING));

    int32_t ret = manager_->Resume(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_STATE));
}

HWTEST_F(ModelDownloadManagerMockTest, Resume_Success, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    manager_->activeDownloads_.clear();
    
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->Resume(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

// Engine start rejection on resume shares the fresh-download terminal
// semantics (DTS2026121217482): the request is acknowledged with E_OK (async
// semantics) and the failure surfaces through the download callback as
// DOWNLOAD_FAILED carrying the engine error; the active slot is released.
HWTEST_F(ModelDownloadManagerMockTest, Resume_DownloadFailed, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    int32_t cbCount = 0;
    ModelStatus notifiedStatus = ModelStatus::UNKNOWN;
    int32_t notifiedRet = static_cast<int32_t>(MMSError::E_OK);
    manager_->downloadCallback_ = [&](int32_t ret, ModelDownloadInfo &info) {
        ++cbCount;
        notifiedRet = ret;
        notifiedStatus = info.GetStatus();
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager_->activeDownloads_.clear();

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));

    int32_t ret = manager_->Resume(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(cbCount, 1);
    EXPECT_EQ(notifiedStatus, ModelStatus::DOWNLOAD_FAILED);
    EXPECT_EQ(notifiedRet, static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

// A resume that restarts the transfer reports the unmet network condition to the
// caller instead of parking the task silently in the pending queue.
HWTEST_F(ModelDownloadManagerMockTest, Resume_NetworkUnavailable_ReturnsNetworkError, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_.clear();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _)).Times(0);

    int32_t ret = manager_->Resume(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));
    EXPECT_TRUE(manager_->downloadQueue_.empty());
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
    RestoreNetworkMock();
}

HWTEST_F(ModelDownloadManagerMockTest, Resume_WithDownloadFailedStatus, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    manager_->activeDownloads_.clear();
    
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_FAILED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->Resume(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, Resume_WithCopyFailedStatus, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    manager_->activeDownloads_.clear();
    
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::COPY_FAILED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->Resume(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, Resume_WithInstallFailedStatus, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    manager_->activeDownloads_.clear();
    
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::INSTALL_FAILED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->Resume(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, Download_AlreadyDownloadingOtherTask, TestSize.Level1)
{
    ModelConfig config1 = CreateTestConfig("model1");
    ModelConfig config2 = CreateTestConfig("model2");
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    // Concurrency is not supported (MMS_MAX_CONCURRENT_DOWNLOADS defaults to 1):
    // while model1 is an active transfer, model2 must stay in the FIFO queue.
    EXPECT_CALL(downloadAdapterMock_, Download(_, _)).Times(0);

    manager_->activeDownloads_["model1"].config = config1;

    int32_t ret = manager_->Download(config2);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->activeDownloads_.count("model2"), 0);
    EXPECT_EQ(DequeCount(manager_->downloadQueue_, "model2"), 1);
}

HWTEST_F(ModelDownloadManagerMockTest, ExecuteNextDownload_EmptyQueue, TestSize.Level1)
{
    manager_->activeDownloads_.clear();
    manager_->downloadQueue_.clear();
    manager_->activeDownloads_[TEST_MODEL_NAME].config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };

    EXPECT_TRUE(manager_->downloadQueue_.empty());

    int32_t ret = manager_->ExecuteNextDownload();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

// ---------------------------------------------------------------------------
// Launch failure semantics: an engine-start rejection (adapter Download returns
// 100) terminates the task immediately as DOWNLOAD_FAILED with no delayed
// retry; failures before the adapter call roll the task back to the pending
// queue and surface the error synchronously.
// ---------------------------------------------------------------------------

// Engine start rejection: the failure callback fires immediately with
// DOWNLOAD_FAILED, the active slot is released, and no 5 s retry timer is
// scheduled. The request is acknowledged with E_OK (async semantics).
HWTEST_F(ModelDownloadManagerMockTest, ExecuteNextDownload_AdapterStartFail_ReportsDownloadFailed, TestSize.Level1)
{
    manager_->activeDownloads_.clear();
    manager_->downloadQueue_.clear();
    manager_->pendingDownloadQueue_.clear();

    int32_t cbCount = 0;
    ModelStatus notifiedStatus = ModelStatus::UNKNOWN;
    int32_t notifiedRet = static_cast<int32_t>(MMSError::E_OK);
    manager_->downloadCallback_ = [&](int32_t ret, ModelDownloadInfo& info) {
        ++cbCount;
        notifiedRet = ret;
        notifiedStatus = info.GetStatus();
        return static_cast<int32_t>(MMSError::E_OK);
    };

    ModelConfig config = CreateTestConfig("exec_fail_task", true, NetworkType::NETWORK_ONLY_WIFI);
    manager_->downloadQueue_.push_back({config.modelName, config});

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillRepeatedly(Return(100));  // engine start rejection
    // The terminal path reschedules the queue via ExecuteNextDownload but must
    // never arm a 5 s LaunchRetry timer. Declared after the catch-all so the
    // Times(0) expectation (most recently defined) takes precedence.
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(StrEq("LaunchRetry_exec_fail_task"), 5000, _)).Times(0);

    int32_t ret = manager_->ExecuteNextDownload();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(cbCount, 1);
    EXPECT_EQ(notifiedStatus, ModelStatus::DOWNLOAD_FAILED);
    EXPECT_EQ(notifiedRet, 100);
    EXPECT_EQ(DequeCount(manager_->downloadQueue_, config.modelName), 0);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, config.modelName), 0);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

// Failure before the adapter call (null adapter): the task rolls back to the
// pending queue and the error is returned synchronously.
HWTEST_F(ModelDownloadManagerMockTest, ExecuteNextDownload_PreAdapterFail_MoveBackToPending, TestSize.Level1)
{
    manager_->activeDownloads_.clear();
    manager_->downloadQueue_.clear();
    manager_->pendingDownloadQueue_.clear();
    // SetDownloadExtend ignores nullptr (runtime backend selection keeps the
    // adapter once set), so null the member directly to make
    // ExecuteDownloadModel fail before the adapter call.
    manager_->downloadAdapter_ = nullptr;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };

    ModelConfig config = CreateTestConfig("pre_adapter_fail_task", true, NetworkType::NETWORK_ONLY_WIFI);
    manager_->downloadQueue_.push_back({config.modelName, config});

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->ExecuteNextDownload();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));
    // Task must not be lost: moved back to the pending queue, download flag reset.
    EXPECT_EQ(DequeCount(manager_->downloadQueue_, config.modelName), 0);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, config.modelName), 1);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, CheckDownloadParam_WifiRequiredButUnavailable, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_ONLY_WIFI);
    
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));

    bool result = manager_->CheckDownloadParam(config);
    EXPECT_FALSE(result);
}

HWTEST_F(ModelDownloadManagerMockTest, CheckDownloadParam_ValidParams, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_ONLY_WIFI);

    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    bool result = manager_->CheckDownloadParam(config);
    EXPECT_TRUE(result);
}

HWTEST_F(ModelDownloadManagerMockTest, ExecuteDownloadModel_ModelCopying, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::COPYING));

    int32_t ret = manager_->ExecuteDownloadModel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, ExecuteDownloadModel_ModelInstalling, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::INSTALLING));

    int32_t ret = manager_->ExecuteDownloadModel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, ExecuteDownloadModel_CopyFailed, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::COPY_FAILED));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->ExecuteDownloadModel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, ExecuteDownloadModel_InstallFailed, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::INSTALL_FAILED));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->ExecuteDownloadModel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, ExecuteDownloadModel_WlanNotAvailable, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));

    int32_t ret = manager_->ExecuteDownloadModel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));
}

HWTEST_F(ModelDownloadManagerMockTest, ExecuteDownloadModel_DownloadSuccess, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->ExecuteDownloadModel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, RemovePendingDownload_RemoveFromDownloadQueue, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadQueue_.push_back({TEST_MODEL_NAME, config});
    
    manager_->RemovePendingDownload(TEST_MODEL_NAME);
    
    EXPECT_TRUE(manager_->downloadQueue_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, RemovePendingDownload_RemoveFromPendingQueue, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->pendingDownloadQueue_.push_back({TEST_MODEL_NAME, config});
    
    manager_->RemovePendingDownload(TEST_MODEL_NAME);
    
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, GetModelUpdateInfo_Success, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    ModelDownloadInfo info;
    std::vector<ModelVersionInfo> versions;
    ModelVersionInfo versionInfo;
    versionInfo.pluginVersionCode = "22200000002";
    versions.push_back(versionInfo);
    
    EXPECT_CALL(downloadAdapterMock_, CheckModelInfo(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(versions), Return(static_cast<int32_t>(MMSError::E_OK))));

    int32_t ret = manager_->GetModelUpdateInfo(config, info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, GetModelUpdateInfo_CheckModelInfoFailed, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    ModelDownloadInfo info;
    
    EXPECT_CALL(downloadAdapterMock_, CheckModelInfo(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));

    int32_t ret = manager_->GetModelUpdateInfo(config, info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_FAULT));
}

HWTEST_F(ModelDownloadManagerMockTest, FindDownloadConfig_InDownloadQueue, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadQueue_.push_back({TEST_MODEL_NAME, config});
    manager_->activeDownloads_["other"].config = CreateTestConfig("other");
    
    ModelConfig foundConfig;
    int32_t ret = manager_->FindDownloadConfig(TEST_MODEL_NAME, foundConfig);
    
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(foundConfig.modelName, TEST_MODEL_NAME);
}

HWTEST_F(ModelDownloadManagerMockTest, FindDownloadConfig_InPendingQueue, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->pendingDownloadQueue_.push_back({TEST_MODEL_NAME, config});
    manager_->activeDownloads_["other"].config = CreateTestConfig("other");
    manager_->downloadQueue_.clear();
    
    ModelConfig foundConfig;
    int32_t ret = manager_->FindDownloadConfig(TEST_MODEL_NAME, foundConfig);
    
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(foundConfig.modelName, TEST_MODEL_NAME);
}

HWTEST_F(ModelDownloadManagerMockTest, FindDownloadConfig_NotFound, TestSize.Level1)
{
    manager_->activeDownloads_["other"].config = CreateTestConfig("other");
    manager_->downloadQueue_.clear();
    manager_->pendingDownloadQueue_.clear();
    
    ModelConfig foundConfig;
    int32_t ret = manager_->FindDownloadConfig(TEST_MODEL_NAME, foundConfig);
    
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_TASK_NOT_FOUND));
}

HWTEST_F(ModelDownloadManagerMockTest, FindDownloadConfig_InDownloadModelConfig, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME);
    manager_->activeDownloads_[config.modelName].config = config;
    manager_->downloadQueue_.clear();
    manager_->pendingDownloadQueue_.clear();
    
    ModelConfig foundConfig;
    int32_t ret = manager_->FindDownloadConfig(TEST_MODEL_NAME, foundConfig);
    
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(foundConfig.modelName, TEST_MODEL_NAME);
}

HWTEST_F(ModelDownloadManagerMockTest, GetZipFile, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    std::string zipPath = manager_->GetZipFile(config);
    EXPECT_EQ(zipPath, "/data/download/test_model.zip");
}

HWTEST_F(ModelDownloadManagerMockTest, GetXmlPath, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    std::string xmlPath = manager_->GetXmlPath(config);
    EXPECT_EQ(xmlPath, "/data/download/versionInfo.xml");
}

HWTEST_F(ModelDownloadManagerMockTest, IsModelVersionCompatible_True, TestSize.Level1)
{
    EXPECT_TRUE(manager_->IsModelVersionCompatible("1110000001", "1110000000"));
    EXPECT_TRUE(manager_->IsModelVersionCompatible("1110000001", "1110000001"));
    EXPECT_TRUE(manager_->IsModelVersionCompatible("2220000001", "1110000001"));
}

HWTEST_F(ModelDownloadManagerMockTest, IsModelVersionCompatible_False, TestSize.Level1)
{
    EXPECT_FALSE(manager_->IsModelVersionCompatible("1110000000", "1110000001"));
    EXPECT_FALSE(manager_->IsModelVersionCompatible("1000000000", "1110000001"));
    EXPECT_FALSE(manager_->IsModelVersionCompatible("111000000", "1110000001"));
    EXPECT_FALSE(manager_->IsModelVersionCompatible("abc0000001", "1110000001"));
}

HWTEST_F(ModelDownloadManagerMockTest, DeleteZipFile, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    bool ret = manager_->DeleteZipFile(config);
    EXPECT_FALSE(ret);
}

HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_Downloading, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    config.modelEnable = true;
    manager_->activeDownloads_[config.modelName].config = config;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOADING;
    info.progress = 50;
    info.currentPluginVersion = TEST_VERSION;
    
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    
    manager_->DownloadCallback(info);
    EXPECT_EQ(manager_->activeDownloads_.count(TEST_MODEL_NAME), 1);
}

HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_PackageTransing, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadQueue_.push_back({TEST_MODEL_NAME, config});
    manager_->activeDownloads_[config.modelName].config = config;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::PACKAGE_TRANSING;
    info.progress = 80;
    info.currentPluginVersion = TEST_VERSION;
    
    manager_->DownloadCallback(info);
    EXPECT_EQ(manager_->activeDownloads_.count(TEST_MODEL_NAME), 1);
}

HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_DownloadSuccess, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadQueue_.push_back({TEST_MODEL_NAME, config});
    manager_->activeDownloads_[config.modelName].config = config;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_SUCCESS;
    info.progress = 100;
    info.currentPluginVersion = TEST_VERSION;
    
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    
    manager_->DownloadCallback(info);
    // The slot stays held through the install phase (timer only schedules it
    // here); it is released when InstallModel finishes.
    EXPECT_EQ(manager_->activeDownloads_.count(TEST_MODEL_NAME), 1);
}

HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_PackageTransSuccess, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadQueue_.push_back({TEST_MODEL_NAME, config});
    manager_->activeDownloads_[config.modelName].config = config;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_SUCCESS;
    info.progress = 100;
    info.currentPluginVersion = TEST_VERSION;
    
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    
    manager_->DownloadCallback(info);
    // Same as DownloadSuccess: install is scheduled but not finished, so the
    // download slot is still held by the task.
    EXPECT_EQ(manager_->activeDownloads_.count(TEST_MODEL_NAME), 1);
}

HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_DownloadFail, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadQueue_.push_back({TEST_MODEL_NAME, config});
    manager_->activeDownloads_[config.modelName].config = config;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_FAIL;
    info.progress = 50;
    info.currentPluginVersion = TEST_VERSION;
    
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    
    manager_->DownloadCallback(info);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_DownloadPause, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadQueue_.push_back({TEST_MODEL_NAME, config});
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };

    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_PAUSE;
    info.progress = 50;
    info.currentPluginVersion = TEST_VERSION;

    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    // DOWNLOAD_PAUSE branch calls HandleNetworkPausedTask -> CheckNetworkState(network);
    // later FlushDownloadAndPendingQueue may query it again, so allow repeats.
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));

    manager_->DownloadCallback(info);
    EXPECT_TRUE(manager_->activeDownloads_.find(TEST_MODEL_NAME) == manager_->activeDownloads_.end());
    // Network-paused task is kept for auto resume, not dropped (Dev behavior).
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, TEST_MODEL_NAME), 1);
}

HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_DownloadCancel, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadQueue_.push_back({TEST_MODEL_NAME, config});
    manager_->activeDownloads_[config.modelName].config = config;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_CANCEL;
    info.progress = 50;
    info.currentPluginVersion = TEST_VERSION;
    
    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(config), Return(static_cast<int32_t>(MMSError::E_OK))));
    // The cancel settles the model from its current status.
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::DOWNLOADING));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    
    manager_->DownloadCallback(info);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_PackageTransFail, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadQueue_.push_back({TEST_MODEL_NAME, config});
    manager_->activeDownloads_[config.modelName].config = config;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::PACKAGE_TRANS_FAIL;
    info.progress = 90;
    info.currentPluginVersion = TEST_VERSION;
    
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    
    manager_->DownloadCallback(info);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_UnknownStatus, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadQueue_.push_back({TEST_MODEL_NAME, config});
    manager_->activeDownloads_[config.modelName].config = config;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = static_cast<ModelUpgradeStatus>(999);
    info.progress = 50;
    info.currentPluginVersion = TEST_VERSION;
    
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    
    manager_->DownloadCallback(info);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, ProcessDownloadOver_WithCallback, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadQueue_.push_back({TEST_MODEL_NAME, config});
    manager_->activeDownloads_[config.modelName].config = config;
    
    bool callbackCalled = false;
    manager_->downloadCallback_ = [&callbackCalled](int32_t ret, ModelDownloadInfo& info) {
        callbackCalled = true;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    
    ModelDownloadInfo modelInfo(TEST_MODEL_NAME, "/data/download", TEST_VERSION,
                                ModelStatus::DOWNLOAD_FAILED, true, 100);
    
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    
    manager_->ProcessDownloadOver(static_cast<int32_t>(MMSError::E_OK), modelInfo);
    EXPECT_TRUE(callbackCalled);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, ProcessDownloadCancel_SetStatusFailed, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadQueue_.push_back({TEST_MODEL_NAME, config});
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };

    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(config), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::DOWNLOADING));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED)));
    // Even if the status restore fails, the download slot must be released and the
    // next queued task scheduled (aligned with Dev).
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo modelInfo(TEST_MODEL_NAME, "/data/download", TEST_VERSION,
                                ModelStatus::DOWNLOADING, true, 50);

    manager_->ProcessDownloadCancel(modelInfo);
    EXPECT_TRUE(manager_->activeDownloads_.find(TEST_MODEL_NAME) == manager_->activeDownloads_.end());
}

HWTEST_F(ModelDownloadManagerMockTest, ProcessDownloadCancel_NotFoundInConfig, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadQueue_.push_back({TEST_MODEL_NAME, config});
    manager_->activeDownloads_[config.modelName].config = config;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)));
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::DOWNLOADING));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    
    ModelDownloadInfo modelInfo(TEST_MODEL_NAME, "/data/download", TEST_VERSION,
                                ModelStatus::DOWNLOADING, true, 50);
    
    manager_->ProcessDownloadCancel(modelInfo);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

// ---------------------------------------------------------------------------
// A cancelled download settles the model. The status the service restored is
// reported to the business once, through statusRestoredCallback_: a restored
// READY only says the installed model is usable again and must never reach the
// download callback, whose READY runs the install completion handling.
// ---------------------------------------------------------------------------

/**
 * @tc.name: ProcessDownloadCancel_ReportsRestoredReady_001
 * @tc.desc: the engine reports the cancel of a download whose model still has an installed
 *           version: the status is restored to READY and reported once with E_OK through the
 *           status-restored channel, never through the download callback
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessDownloadCancel_ReportsRestoredReady_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName].config = config;
    int32_t downloadCbCount = 0;
    manager_->downloadCallback_ = [&](int32_t, ModelDownloadInfo &) {
        ++downloadCbCount;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    RestoreRecord restored;
    RecordRestores(manager_, restored);

    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce([](const std::string &name, ModelConfig &out) {
            EXPECT_EQ(name, TEST_MODEL_NAME);
            out = CreateTestConfig();
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::DOWNLOADING));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillOnce([](const std::string &name, const ModelStatus &status) {
            EXPECT_EQ(name, TEST_MODEL_NAME);
            EXPECT_EQ(status, ModelStatus::READY);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo modelInfo(TEST_MODEL_NAME, config.downloadPath, TEST_VERSION,
        ModelStatus::DOWNLOADING, true, 50);
    manager_->ProcessDownloadCancel(modelInfo);

    EXPECT_EQ(restored.count, 1);
    EXPECT_EQ(restored.err, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(restored.status, ModelStatus::READY);
    EXPECT_EQ(restored.name, TEST_MODEL_NAME);
    // What the report of the task carried, as for any other status: nothing is added.
    EXPECT_EQ(restored.version, TEST_VERSION);
    EXPECT_EQ(restored.path, config.downloadPath);
    // The restored READY is not an install completion.
    EXPECT_EQ(downloadCbCount, 0);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

/**
 * @tc.name: ProcessDownloadCancel_ReportsRestoredUndownloaded_002
 * @tc.desc: cancelling the download of a model that was never installed restores UNDOWNLOADED
 *           and reports that status once with E_OK
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessDownloadCancel_ReportsRestoredUndownloaded_002, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName].config = config;
    RestoreRecord restored;
    RecordRestores(manager_, restored);

    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)));
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::DOWNLOADING));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillOnce([](const std::string &name, const ModelStatus &status) {
            EXPECT_EQ(name, TEST_MODEL_NAME);
            EXPECT_EQ(status, ModelStatus::UNDOWNLOADED);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo modelInfo(TEST_MODEL_NAME, config.downloadPath, TEST_VERSION,
        ModelStatus::DOWNLOADING, true, 50);
    manager_->ProcessDownloadCancel(modelInfo);

    EXPECT_EQ(restored.count, 1);
    EXPECT_EQ(restored.err, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(restored.status, ModelStatus::UNDOWNLOADED);
}

/**
 * @tc.name: ProcessDownloadCancel_StatusUnchanged_NoReport_003
 * @tc.desc: a cancel that leaves the status where it already was reports nothing to the business
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessDownloadCancel_StatusUnchanged_NoReport_003, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName].config = config;
    int32_t restoredCount = 0;
    manager_->statusRestoredCallback_ = [&](int32_t, ModelDownloadInfo &) {
        ++restoredCount;
        return static_cast<int32_t>(MMSError::E_OK);
    };

    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(config), Return(static_cast<int32_t>(MMSError::E_OK))));
    // Already READY: restoring READY is a no-op.
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::READY));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillOnce([](const std::string &name, const ModelStatus &status) {
            EXPECT_EQ(name, TEST_MODEL_NAME);
            EXPECT_EQ(status, ModelStatus::READY);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo modelInfo(TEST_MODEL_NAME, config.downloadPath, TEST_VERSION,
        ModelStatus::DOWNLOADING, true, 50);
    manager_->ProcessDownloadCancel(modelInfo);

    EXPECT_EQ(restoredCount, 0);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

/**
 * @tc.name: ProcessDownloadCancel_RestoreRejected_NoReport_004
 * @tc.desc: when the status manager rejects the restore the status did not change: nothing is
 *           reported, while the download slot is still released and the scheduler kicked
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessDownloadCancel_RestoreRejected_NoReport_004, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    int32_t restoredCount = 0;
    manager_->statusRestoredCallback_ = [&](int32_t, ModelDownloadInfo &) {
        ++restoredCount;
        return static_cast<int32_t>(MMSError::E_OK);
    };

    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(config), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::COPYING));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillOnce([](const std::string &name, const ModelStatus &status) {
            EXPECT_EQ(name, TEST_MODEL_NAME);
            EXPECT_EQ(status, ModelStatus::READY);
            return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED);
        });
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo modelInfo(TEST_MODEL_NAME, config.downloadPath, TEST_VERSION,
        ModelStatus::DOWNLOADING, true, 50);
    manager_->ProcessDownloadCancel(modelInfo);

    EXPECT_EQ(restoredCount, 0);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

/**
 * @tc.name: Cancel_PausedTask_SettlesModel_001
 * @tc.desc: the engine reports nothing for a cancelled paused task, so the cancel request itself
 *           restores the status and reports it once; a pause report still on its way owns the
 *           download slot, which is freed for the next task
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, Cancel_PausedTask_SettlesModel_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, false};
    int32_t downloadCbCount = 0;
    manager_->downloadCallback_ = [&](int32_t, ModelDownloadInfo &) {
        ++downloadCbCount;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    RestoreRecord restored;
    RecordRestores(manager_, restored);

    EXPECT_CALL(downloadAdapterMock_, Cancel(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    // Consulted twice: to tell the paused task, and for the status before the restore.
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillOnce([](const std::string &name, const ModelStatus &status) {
            EXPECT_EQ(name, TEST_MODEL_NAME);
            EXPECT_EQ(status, ModelStatus::READY);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(config), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    EXPECT_EQ(manager_->Cancel(config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(restored.count, 1);
    EXPECT_EQ(restored.err, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(restored.status, ModelStatus::READY);
    // Like the report of any other status of the task.
    EXPECT_EQ(restored.version, TEST_VERSION);
    EXPECT_EQ(restored.path, config.downloadPath);
    EXPECT_EQ(downloadCbCount, 0);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

/**
 * @tc.name: Cancel_PausedTask_NoSlotNoScheduler_002
 * @tc.desc: a paused task without a download slot is settled without touching the scheduler
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, Cancel_PausedTask_NoSlotNoScheduler_002, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    int32_t restoredCount = 0;
    manager_->statusRestoredCallback_ = [&](int32_t, ModelDownloadInfo &) {
        ++restoredCount;
        return static_cast<int32_t>(MMSError::E_OK);
    };

    EXPECT_CALL(downloadAdapterMock_, Cancel(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillOnce([](const std::string &name, const ModelStatus &status) {
            EXPECT_EQ(name, TEST_MODEL_NAME);
            EXPECT_EQ(status, ModelStatus::UNDOWNLOADED);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _)).Times(0);

    EXPECT_EQ(manager_->Cancel(config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(restoredCount, 1);
}

/**
 * @tc.name: Cancel_DownloadingTask_LeavesSettleToEngineReport_003
 * @tc.desc: the cancel of a transfer is reported by the engine: the cancel request restores
 *           nothing and reports nothing by itself
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, Cancel_DownloadingTask_LeavesSettleToEngineReport_003, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    int32_t restoredCount = 0;
    manager_->statusRestoredCallback_ = [&](int32_t, ModelDownloadInfo &) {
        ++restoredCount;
        return static_cast<int32_t>(MMSError::E_OK);
    };

    EXPECT_CALL(downloadAdapterMock_, Cancel(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::DOWNLOADING));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _)).Times(0);

    EXPECT_EQ(manager_->Cancel(config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(restoredCount, 0);
}

// ---------------------------------------------------------------------------
// A pause the engine reports may name its own reason. The service uses it
// when it cannot name the cause itself, typically because the network is
// already back when the report is handled.
// ---------------------------------------------------------------------------

/**
 * @tc.name: DownloadCallback_DownloadPause_UsesEnginePauseErr_001
 * @tc.desc: the network is back when the pause report is handled, so the service cannot name a
 *           cause: the report carries the network error the engine paused for
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_DownloadPause_UsesEnginePauseErr_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    int32_t cbCount = 0;
    int32_t cbErr = static_cast<int32_t>(MMSError::E_FAULT);
    manager_->downloadCallback_ = [&](int32_t err, ModelDownloadInfo &) {
        ++cbCount;
        cbErr = err;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_PAUSE;
    info.progress = 30;
    info.pauseErr = static_cast<int32_t>(MMSError::E_BAD_INTERNET);
    manager_->DownloadCallback(info);

    EXPECT_EQ(cbCount, 1);
    EXPECT_EQ(cbErr, static_cast<int32_t>(MMSError::E_BAD_INTERNET));
    RestoreNetworkMock();
}

/**
 * @tc.name: DownloadCallback_DownloadPause_NonNetworkPauseErr_Ignored_002
 * @tc.desc: an engine pause reason that is not a network condition is not reported as one
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_DownloadPause_NonNetworkPauseErr_Ignored_002, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    int32_t cbErr = static_cast<int32_t>(MMSError::E_FAULT);
    manager_->downloadCallback_ = [&](int32_t err, ModelDownloadInfo &) {
        cbErr = err;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_PAUSE;
    info.pauseErr = static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED);
    manager_->DownloadCallback(info);

    EXPECT_EQ(cbErr, static_cast<int32_t>(MMSError::E_OK));
    RestoreNetworkMock();
}

/**
 * @tc.name: DownloadCallback_DownloadPause_ServiceReasonWins_003
 * @tc.desc: when the service itself finds the network unmet, that condition is reported and the
 *           engine pause reason is not consulted
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_DownloadPause_ServiceReasonWins_003, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    int32_t cbErr = static_cast<int32_t>(MMSError::E_FAULT);
    manager_->downloadCallback_ = [&](int32_t err, ModelDownloadInfo &) {
        cbErr = err;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_PAUSE;
    info.pauseErr = static_cast<int32_t>(MMSError::E_BAD_INTERNET);
    manager_->DownloadCallback(info);

    EXPECT_EQ(cbErr, static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));
    RestoreNetworkMock();
}

/**
 * @tc.name: Cancel_FailedTask_SettlesModel_004
 * @tc.desc: the cancel of a task whose download failed is not reported by the engine: the
 *           cancel request settles the model itself, to READY while a version is installed,
 *           and tells the business once
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, Cancel_FailedTask_SettlesModel_004, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    int32_t restoredCount = 0;
    int32_t restoredErr = static_cast<int32_t>(MMSError::E_FAULT);
    ModelStatus restoredStatus = ModelStatus::UNKNOWN;
    manager_->statusRestoredCallback_ = [&](int32_t err, ModelDownloadInfo &info) {
        ++restoredCount;
        restoredErr = err;
        restoredStatus = info.GetStatus();
        return static_cast<int32_t>(MMSError::E_OK);
    };

    EXPECT_CALL(downloadAdapterMock_, Cancel(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_FAILED));
    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce([](const std::string &, ModelConfig &out) {
            out = CreateTestConfig();
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillOnce([](const std::string &name, const ModelStatus &status) {
            EXPECT_EQ(status, ModelStatus::READY);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _)).Times(0);

    EXPECT_EQ(manager_->Cancel(config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(restoredCount, 1);
    EXPECT_EQ(restoredErr, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(restoredStatus, ModelStatus::READY);
}

/**
 * @tc.name: Cancel_FailedTask_NotInstalled_SettlesUndownloaded_005
 * @tc.desc: the cancel of a failed task of a model that was never installed settles it to
 *           UNDOWNLOADED and tells the business once
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, Cancel_FailedTask_NotInstalled_SettlesUndownloaded_005, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    int32_t restoredCount = 0;
    ModelStatus restoredStatus = ModelStatus::UNKNOWN;
    manager_->statusRestoredCallback_ = [&](int32_t, ModelDownloadInfo &info) {
        ++restoredCount;
        restoredStatus = info.GetStatus();
        return static_cast<int32_t>(MMSError::E_OK);
    };

    EXPECT_CALL(downloadAdapterMock_, Cancel(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_FAILED));
    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillOnce([](const std::string &name, const ModelStatus &status) {
            EXPECT_EQ(status, ModelStatus::UNDOWNLOADED);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _)).Times(0);

    EXPECT_EQ(manager_->Cancel(config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(restoredCount, 1);
    EXPECT_EQ(restoredStatus, ModelStatus::UNDOWNLOADED);
}

// ---------------------------------------------------------------------------
// A network pause is reported to the business only with the queue lock released.
// The business callback chain takes locks of the model file manager, whose callers
// take the queue lock themselves: reporting under the lock deadlocks the two.
// ---------------------------------------------------------------------------

/**
 * @tc.name: ProcessNetworkDisConnected_NotifiesOutsideQueueLock_001
 * @tc.desc: while the business is told about the network pause, other threads can take the
 *           queue lock and the callback lock of the manager
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkDisConnected_NotifiesOutsideQueueLock_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    std::unique_ptr<LockProbe> queueProbe;
    std::unique_ptr<LockProbe> callbackProbe;
    bool queueLockTaken = false;
    bool callbackLockTaken = false;
    manager_->downloadCallback_ = [&](int32_t, ModelDownloadInfo &) {
        queueProbe = std::make_unique<LockProbe>([manager = manager_] {
            std::lock_guard<std::recursive_mutex> lock(manager->mapMutex_);
        });
        callbackProbe = std::make_unique<LockProbe>([manager = manager_] {
            std::lock_guard<std::mutex> lock(manager->cbMutex_);
        });
        queueLockTaken = queueProbe->TakenInTime();
        callbackLockTaken = callbackProbe->TakenInTime();
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessNetworkDisConnected();
    ASSERT_NE(queueProbe, nullptr);
    ASSERT_NE(callbackProbe, nullptr);
    queueProbe->Wait();
    callbackProbe->Wait();

    EXPECT_TRUE(queueLockTaken);
    EXPECT_TRUE(callbackLockTaken);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, config.modelName), 1);
}

/**
 * @tc.name: ProcessNetworkConnected_NotifiesOutsideQueueLock_002
 * @tc.desc: a task paused because the network switched no longer matching it is reported
 *           with the queue lock released
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkConnected_NotifiesOutsideQueueLock_002, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    std::unique_ptr<LockProbe> queueProbe;
    bool queueLockTaken = false;
    manager_->downloadCallback_ = [&](int32_t, ModelDownloadInfo &) {
        queueProbe = std::make_unique<LockProbe>([manager = manager_] {
            std::lock_guard<std::recursive_mutex> lock(manager->mapMutex_);
        });
        queueLockTaken = queueProbe->TakenInTime();
        return static_cast<int32_t>(MMSError::E_OK);
    };
    // The new network does not match the task, and keeps it waiting.
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessNetworkConnected();
    ASSERT_NE(queueProbe, nullptr);
    queueProbe->Wait();

    EXPECT_TRUE(queueLockTaken);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, config.modelName), 1);
    RestoreNetworkMock();
}

/**
 * @tc.name: ProcessUserSwitched_NotifiesOutsideQueueLock_003
 * @tc.desc: cellular tasks paused because the active user is not authorized are reported
 *           with the queue lock released
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessUserSwitched_NotifiesOutsideQueueLock_003, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    manager_->authCheckFunc_ = [](const std::string &) { return false; };
    std::unique_ptr<LockProbe> queueProbe;
    bool queueLockTaken = false;
    manager_->downloadCallback_ = [&](int32_t, ModelDownloadInfo &) {
        queueProbe = std::make_unique<LockProbe>([manager = manager_] {
            std::lock_guard<std::recursive_mutex> lock(manager->mapMutex_);
        });
        queueLockTaken = queueProbe->TakenInTime();
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessUserSwitched();
    ASSERT_NE(queueProbe, nullptr);
    queueProbe->Wait();

    EXPECT_TRUE(queueLockTaken);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, config.modelName), 1);
}

/**
 * @tc.name: PauseCellularUnauthorized_NotifiesOutsideQueueLock_004
 * @tc.desc: the pause of a task whose cellular authorization was lost is reported with the
 *           queue lock released
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, PauseCellularUnauthorized_NotifiesOutsideQueueLock_004, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    manager_->authCheckFunc_ = [](const std::string &) { return false; };
    std::unique_ptr<LockProbe> queueProbe;
    bool queueLockTaken = false;
    manager_->downloadCallback_ = [&](int32_t, ModelDownloadInfo &) {
        queueProbe = std::make_unique<LockProbe>([manager = manager_] {
            std::lock_guard<std::recursive_mutex> lock(manager->mapMutex_);
        });
        queueLockTaken = queueProbe->TakenInTime();
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->PauseCellularDownloadIfUnauthorized(config, 30);
    ASSERT_NE(queueProbe, nullptr);
    queueProbe->Wait();

    EXPECT_TRUE(queueLockTaken);
}

/**
 * @tc.name: NotifyDownloadCallback_RunsCallbackWithoutCallbackLock_005
 * @tc.desc: the download callback runs with the callback lock released, so the callback
 *           chain may take the locks of callers that take the callback lock themselves
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, NotifyDownloadCallback_RunsCallbackWithoutCallbackLock_005, TestSize.Level1)
{
    std::unique_ptr<LockProbe> callbackProbe;
    bool callbackLockTaken = false;
    manager_->downloadCallback_ = [&](int32_t, ModelDownloadInfo &) {
        callbackProbe = std::make_unique<LockProbe>([manager = manager_] {
            std::lock_guard<std::mutex> lock(manager->cbMutex_);
        });
        callbackLockTaken = callbackProbe->TakenInTime();
        return static_cast<int32_t>(MMSError::E_OK);
    };

    ModelDownloadInfo modelInfo(TEST_MODEL_NAME, "/data/download", TEST_VERSION, ModelStatus::DOWNLOADING, true, 10);
    EXPECT_EQ(manager_->NotifyDownloadCallback(static_cast<int32_t>(MMSError::E_OK), modelInfo),
        static_cast<int32_t>(MMSError::E_OK));
    ASSERT_NE(callbackProbe, nullptr);
    callbackProbe->Wait();

    EXPECT_TRUE(callbackLockTaken);
}

// ---------------------------------------------------------------------------
// One network loss, one notification. The pause the service asks for and
// the pause the adapter reports are the same pause, whichever comes first.
// ---------------------------------------------------------------------------

/**
 * @tc.name: NetworkPause_WifiOnly_ServiceFirst_ReportedOnce_001
 * @tc.desc: a Wi-Fi-only task loses the network: the service pauses it and reports it
 *           with the unmet Wi-Fi condition; the pause the adapter reports afterwards
 *           only confirms it and is not reported again
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, NetworkPause_WifiOnly_ServiceFirst_ReportedOnce_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_ONLY_WIFI);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    std::vector<int32_t> callbackErrs;
    manager_->downloadCallback_ = [&](int32_t err, ModelDownloadInfo &info) {
        EXPECT_EQ(info.GetStatus(), ModelStatus::DOWNLOAD_PAUSED);
        callbackErrs.push_back(err);
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    // The service learns of the network loss first.
    manager_->ProcessNetworkDisConnected();
    ASSERT_EQ(callbackErrs.size(), static_cast<size_t>(1));
    EXPECT_EQ(callbackErrs[0], static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));

    // Then the adapter reports the pause it was asked for.
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_PAUSE;
    info.progress = 30;
    manager_->DownloadCallback(info);

    EXPECT_EQ(callbackErrs.size(), static_cast<size_t>(1));
    // The report still ends the task's use of the download slot and keeps it for a resume.
    EXPECT_TRUE(manager_->activeDownloads_.empty());
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, TEST_MODEL_NAME), 1);
    RestoreNetworkMock();
}

/**
 * @tc.name: NetworkPause_WifiOnly_AdapterFirst_ReportedOnce_002
 * @tc.desc: the adapter reports the network pause before the service handles the network
 *           event: the business is told once, and the network event adds nothing
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, NetworkPause_WifiOnly_AdapterFirst_ReportedOnce_002, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_ONLY_WIFI);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    std::vector<int32_t> callbackErrs;
    manager_->downloadCallback_ = [&](int32_t err, ModelDownloadInfo &) {
        callbackErrs.push_back(err);
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_PAUSE;
    manager_->DownloadCallback(info);
    ASSERT_EQ(callbackErrs.size(), static_cast<size_t>(1));
    EXPECT_EQ(callbackErrs[0], static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));

    // The network event of the service arrives afterwards.
    EXPECT_CALL(downloadAdapterMock_, Pause(_)).Times(0);
    manager_->ProcessNetworkDisConnected();
    EXPECT_EQ(callbackErrs.size(), static_cast<size_t>(1));
    RestoreNetworkMock();
}

/**
 * @tc.name: NetworkPause_CellularModel_NoNetwork_ReportedOnce_003
 * @tc.desc: a task allowed over Wi-Fi and cellular loses every network: it is reported
 *           once, with the network-unavailable condition
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, NetworkPause_CellularModel_NoNetwork_ReportedOnce_003, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    std::vector<int32_t> callbackErrs;
    manager_->downloadCallback_ = [&](int32_t err, ModelDownloadInfo &) {
        callbackErrs.push_back(err);
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessNetworkDisConnected();
    ASSERT_EQ(callbackErrs.size(), static_cast<size_t>(1));
    EXPECT_EQ(callbackErrs[0], static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE));

    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE)));
    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_PAUSE;
    manager_->DownloadCallback(info);
    EXPECT_EQ(callbackErrs.size(), static_cast<size_t>(1));
    RestoreNetworkMock();
}

/**
 * @tc.name: AuthPause_AdapterReport_NotReportedAgain_004
 * @tc.desc: a task the service paused because the active user lost the cellular
 *           authorization is reported once; the pause the adapter reports afterwards is
 *           not reported again
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, AuthPause_AdapterReport_NotReportedAgain_004, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    manager_->authCheckFunc_ = [](const std::string &) { return false; };
    std::vector<int32_t> callbackErrs;
    manager_->downloadCallback_ = [&](int32_t err, ModelDownloadInfo &) {
        callbackErrs.push_back(err);
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->PauseCellularDownloadIfUnauthorized(config, 20);
    ASSERT_EQ(callbackErrs.size(), static_cast<size_t>(1));
    EXPECT_EQ(callbackErrs[0], static_cast<int32_t>(MMSError::MANAGE_E_USER_SWITCH_PAUSED));

    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_PAUSE;
    manager_->DownloadCallback(info);
    EXPECT_EQ(callbackErrs.size(), static_cast<size_t>(1));
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

// ---------------------------------------------------------------------------
// A report for a model that owns no task any more (e.g. the queues were lost
// with a service restart) is dropped, except for the cancel result, which
// still settles the model.
// ---------------------------------------------------------------------------

/**
 * @tc.name: DownloadCallback_NotInQueue_IgnoresOtherStatuses_001
 * @tc.desc: progress, failure, install and init reports for a model that is in none of the
 *           queues are ignored: no status is written and the business is not told
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_NotInQueue_IgnoresOtherStatuses_001, TestSize.Level1)
{
    int32_t cbCount = 0;
    manager_->downloadCallback_ = [&](int32_t, ModelDownloadInfo &) {
        ++cbCount;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _)).Times(0);

    for (ModelUpgradeStatus status : { ModelUpgradeStatus::DOWNLOADING, ModelUpgradeStatus::DOWNLOAD_FAIL,
         ModelUpgradeStatus::DOWNLOAD_SUCCESS, ModelUpgradeStatus::INSTALL_SUCCESS, ModelUpgradeStatus::INIT }) {
        ModelUpdateCallbackInfo info;
        info.pluginName = TEST_MODEL_NAME;
        info.status = status;
        info.progress = 50;
        manager_->DownloadCallback(info);
    }

    EXPECT_EQ(cbCount, 0);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

/**
 * @tc.name: DownloadCallback_NotInQueue_KeepsCancelReport_002
 * @tc.desc: the cancel result still settles a model that is in none of the queues, as after a
 *           service restart: the status is restored and reported once through the
 *           status-restored channel
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_NotInQueue_KeepsCancelReport_002, TestSize.Level1)
{
    ModelConfig installConfig = CreateTestConfig();
    installConfig.modelVersionCode = "11100000000";
    int32_t downloadCbCount = 0;
    manager_->downloadCallback_ = [&](int32_t, ModelDownloadInfo &) {
        ++downloadCbCount;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    int32_t restoredCount = 0;
    int32_t restoredErr = static_cast<int32_t>(MMSError::E_FAULT);
    ModelStatus restoredStatus = ModelStatus::UNKNOWN;
    manager_->statusRestoredCallback_ = [&](int32_t err, ModelDownloadInfo &info) {
        ++restoredCount;
        restoredErr = err;
        restoredStatus = info.GetStatus();
        return static_cast<int32_t>(MMSError::E_OK);
    };

    // A download interrupted by the restart is DOWNLOAD_FAILED afterwards.
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::DOWNLOAD_FAILED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillOnce([](const std::string &name, const ModelStatus &status) {
            EXPECT_EQ(name, TEST_MODEL_NAME);
            EXPECT_EQ(status, ModelStatus::READY);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(installConfig), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_CANCEL;
    info.progress = 50;
    manager_->DownloadCallback(info);

    EXPECT_EQ(restoredCount, 1);
    EXPECT_EQ(restoredErr, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(restoredStatus, ModelStatus::READY);
    EXPECT_EQ(downloadCbCount, 0);
}

HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkConnected_FlushPending, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->pendingDownloadQueue_.push_back({TEST_MODEL_NAME, config});
    manager_->activeDownloads_[TEST_MODEL_NAME].config = config;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };

    // FlushDownloadAndPendingQueue/IsPendingTaskReady may query the network state
    // more than once per task; use WillRepeatedly like the Dev case.
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessNetworkConnected();
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkDisConnected_NotDownloading, TestSize.Level1)
{
    manager_->activeDownloads_.clear();
    
    manager_->ProcessNetworkDisConnected();
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkDisConnected_PauseFailed, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    
    manager_->ProcessNetworkDisConnected();
    EXPECT_EQ(manager_->pendingDownloadQueue_.size(), 1);
}

HWTEST_F(ModelDownloadManagerMockTest, FlushDownloadAndPendingQueue_EmptyQueue, TestSize.Level1)
{
    manager_->pendingDownloadQueue_.clear();
    manager_->FlushDownloadAndPendingQueue();
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, FlushDownloadAndPendingQueue_WlanUnavailable, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->pendingDownloadQueue_.push_back({TEST_MODEL_NAME, config});
    
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    
    manager_->FlushDownloadAndPendingQueue();
    EXPECT_FALSE(manager_->pendingDownloadQueue_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, VerifyZipHash_FileNotExist, TestSize.Level1)
{
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    int32_t ret = manager_->VerifyZipHash("/nonexistent/path.zip", "abcd1234");
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, GetUpdateInfo_Success, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    ModelDownloadInfo info;
    info.SetStatus(ModelStatus::READY);

    EXPECT_CALL(downloadAdapterMock_, GetUpdateInfo(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(info), Return(static_cast<int32_t>(MMSError::E_OK))));

    int32_t ret = manager_->GetUpdateInfo(config, info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
}

HWTEST_F(ModelDownloadManagerMockTest, GetUpdateInfo_AdapterFailed, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    ModelDownloadInfo info;

    EXPECT_CALL(downloadAdapterMock_, GetUpdateInfo(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));

    int32_t ret = manager_->GetUpdateInfo(config, info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_FAULT));
}

HWTEST_F(ModelDownloadManagerMockTest, EnsureDownloadCallback_Success, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();

    EXPECT_CALL(downloadAdapterMock_, RegisterDownloadCallback(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->EnsureDownloadCallback(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, EnsureDownloadCallback_Failed, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();

    EXPECT_CALL(downloadAdapterMock_, RegisterDownloadCallback(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));

    int32_t ret = manager_->EnsureDownloadCallback(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_FAULT));
}

HWTEST_F(ModelDownloadManagerMockTest, DeleteModel_Success, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();

    EXPECT_CALL(downloadAdapterMock_, Delete(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->DeleteModel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, DeleteModel_Failed, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();

    EXPECT_CALL(downloadAdapterMock_, Delete(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));

    int32_t ret = manager_->DeleteModel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_FAULT));
}

HWTEST_F(ModelDownloadManagerMockTest, ExecuteNextDownload_LaunchesSingleTaskQueuesRest, TestSize.Level1)
{
    // Concurrency is not supported (MMS_MAX_CONCURRENT_DOWNLOADS defaults to 1):
    // one scheduling pass launches only the head task; the rest stay queued.
    constexpr size_t expectedActiveTasks = 1;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    for (const std::string &name : {"batch_a", "batch_b", "batch_c", "batch_d"}) {
        manager_->downloadQueue_.push_back({name, CreateTestConfig(name)});
    }

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .Times(static_cast<int>(expectedActiveTasks))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->ExecuteNextDownload();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->activeDownloads_.size(), expectedActiveTasks);
    EXPECT_EQ(manager_->activeDownloads_.count("batch_a"), 1);
    EXPECT_EQ(manager_->downloadQueue_.size(), static_cast<size_t>(3));
}

HWTEST_F(ModelDownloadManagerMockTest, Download_SlotsFull_TaskQueued, TestSize.Level1)
{
    constexpr int32_t maxConcurrentTasks = 3;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    for (const std::string &name : {"slot_a", "slot_b", "slot_c"}) {
        manager_->activeDownloads_[name].config = CreateTestConfig(name);
    }

    int32_t ret = manager_->Download(CreateTestConfig("slot_d"));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->activeDownloads_.size(), static_cast<size_t>(maxConcurrentTasks));
    EXPECT_EQ(manager_->activeDownloads_.count("slot_d"), 0);
    EXPECT_EQ(DequeCount(manager_->downloadQueue_, "slot_d"), 1);
}

HWTEST_F(ModelDownloadManagerMockTest, Download_SameModelWhileActive_StaysQueued, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("dup_model");
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    manager_->activeDownloads_["dup_model"].config = config;

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .Times(0);

    int32_t ret = manager_->Download(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(DequeCount(manager_->downloadQueue_, "dup_model"), 1);
    EXPECT_EQ(manager_->activeDownloads_.count("dup_model"), 1);
}

HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkDisConnected_PausesAllTransferringTasks, TestSize.Level1)
{
    // With no network at all every configured download type is unsatisfied, so all
    // transferring tasks are paused and parked in the pending queue (business behaves
    // the same in the Dev tree; WIFI_ONLY vs CELLULAR only matters on
    // a network *switch*, not on a disconnect).
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    manager_->activeDownloads_["wifi_a"] = DownloadingTask{CreateTestConfig("wifi_a"), true};
    manager_->activeDownloads_["wifi_b"] = DownloadingTask{CreateTestConfig("wifi_b"), true};
    manager_->activeDownloads_["cellular_c"] =
        DownloadingTask{CreateTestConfig("cellular_c", true, NetworkType::NETWORK_WIFI_AND_CELLULAR), true};

    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .Times(3)
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    EXPECT_NO_FATAL_FAILURE(manager_->ProcessNetworkDisConnected());
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, "wifi_a"), 1);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, "wifi_b"), 1);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, "cellular_c"), 1);
}

HWTEST_F(ModelDownloadManagerMockTest, ProcessDownloadOver_ReleasesSlotForQueuedTask, TestSize.Level1)
{
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    manager_->activeDownloads_["over_model"].config = CreateTestConfig("over_model");
    manager_->downloadQueue_.push_back({"queued_model", CreateTestConfig("queued_model")});

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo modelInfo("over_model", "/data/download", TEST_VERSION,
                                ModelStatus::DOWNLOAD_FAILED, true, 100);
    EXPECT_NO_FATAL_FAILURE(manager_->ProcessDownloadOver(static_cast<int32_t>(MMSError::E_OK), modelInfo));
    EXPECT_EQ(manager_->activeDownloads_.count("over_model"), 0);
    // Simulate the ExecuteNextDownload timer firing: the queued task fills the
    // released slot.
    EXPECT_NO_FATAL_FAILURE(manager_->ExecuteNextDownload());
    EXPECT_EQ(manager_->activeDownloads_.count("queued_model"), 1);
}

// ---------------------------------------------------------------------------
// Cases migrated from the repository. The open-source manager
// replaces the update-manager mock with the per-fixture
// ModelDownloadAdapterMock (SetDownloadExtend) and downloadingTasks_ with the
// activeDownloads_ slot map, so stubs and state assertions are adapted to the
// open-source contracts; model/download behaviors under test stay unchanged.
// ---------------------------------------------------------------------------

/**
 * @tc.name: Download_ModelNotEnabled_AddedToQueue
 * @tc.desc: a disabled model still ends up queued for download when the network mismatches
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, Download_ModelNotEnabled_AddedToQueue, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    config.modelEnable = false;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };

    // WLAN unavailable is the only condition that moves a task into the pending queue
    // after screen control was removed from the download path.
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));

    int32_t ret = manager_->Download(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->pendingDownloadQueue_.size(), 1);
}

/**
 * @tc.name: Download_EmptyModelName_AddedToQueue
 * @tc.desc: an empty model name does not reject the download request early
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, Download_EmptyModelName_AddedToQueue, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    config.modelName = "";
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };

    // WLAN unavailable is the only condition that moves a task into the pending queue
    // after screen control was removed from the download path.
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));

    int32_t ret = manager_->Download(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->pendingDownloadQueue_.size(), 1);
}

/**
 * @tc.name: ExecuteNextDownload_CellularUnauthorized_001
 * @tc.desc: unauthorized cellular task is moved to the pending queue, not dropped
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ExecuteNextDownload_CellularUnauthorized_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->downloadQueue_.push_back({config.modelName, config});
    manager_->activeDownloads_.clear();
    manager_->authCheckFunc_ = [](const std::string &) { return false; };
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->ExecuteNextDownload();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(DequeCount(manager_->downloadQueue_, TEST_MODEL_NAME), 0);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, TEST_MODEL_NAME), 1);
}

/**
 * @tc.name: DownloadSingleModel_WlanNotAvailable
 * @tc.desc: single-model download aborts when the configured WLAN is unavailable
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DownloadSingleModel_WlanNotAvailable, TestSize.Level1)
{
    // The open-source manager folds the DownloadSingleModel path
    // into ExecuteDownloadModel (status check -> network gate -> adapter call).
    ModelConfig config = CreateTestConfig();

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));

    int32_t ret = manager_->ExecuteDownloadModel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));
}

/**
 * @tc.name: DownloadSingleModel_Success
 * @tc.desc: single-model download starts the adapter transfer when parameters are valid
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DownloadSingleModel_Success, TestSize.Level1)
{
    // The open-source manager folds the DownloadSingleModel path
    // into ExecuteDownloadModel (status check -> network gate -> adapter call).
    ModelConfig config = CreateTestConfig();

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->ExecuteDownloadModel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: GetModelUpdateInfo_NoAvailableVersions_001
 * @tc.desc: no available version keeps the install version and leaves status unset
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, GetModelUpdateInfo_NoAvailableVersions_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    std::vector<ModelVersionInfo> emptyVersions;
    EXPECT_CALL(downloadAdapterMock_, CheckModelInfo(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(emptyVersions), Return(static_cast<int32_t>(MMSError::E_OK))));

    ModelDownloadInfo info;
    int32_t ret = manager_->GetModelUpdateInfo(config, info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetVersion(), TEST_VERSION);
    EXPECT_NE(info.GetStatus(), ModelStatus::NEED_UPDATE);
}

/**
 * @tc.name: IsCellularAuthValid_Branches_001
 * @tc.desc: wifi-only is always valid; cellular depends on authCheckFunc_ presence/result
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, IsCellularAuthValid_Branches_001, TestSize.Level1)
{
    ModelConfig wifi = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_ONLY_WIFI);
    EXPECT_TRUE(manager_->IsCellularAuthValid(wifi));

    ModelConfig cell = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->authCheckFunc_ = nullptr;
    EXPECT_TRUE(manager_->IsCellularAuthValid(cell));

    manager_->authCheckFunc_ = [](const std::string &) { return false; };
    EXPECT_FALSE(manager_->IsCellularAuthValid(cell));

    manager_->authCheckFunc_ = [](const std::string &) { return true; };
    EXPECT_TRUE(manager_->IsCellularAuthValid(cell));
}

/**
 * @tc.name: PauseCellularDownloadIfUnauthorized_WifiOnly_001
 * @tc.desc: wifi-only task is not affected by cellular auth
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, PauseCellularDownloadIfUnauthorized_WifiOnly_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_ONLY_WIFI);
    manager_->authCheckFunc_ = [](const std::string &) { return false; };

    manager_->PauseCellularDownloadIfUnauthorized(config, 10);
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

/**
 * @tc.name: PauseCellularDownloadIfUnauthorized_Authorized_001
 * @tc.desc: authorized cellular task keeps downloading
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, PauseCellularDownloadIfUnauthorized_Authorized_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->authCheckFunc_ = [](const std::string &) { return true; };

    manager_->PauseCellularDownloadIfUnauthorized(config, 10);
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

/**
 * @tc.name: PauseCellularDownloadIfUnauthorized_PauseFailed_001
 * @tc.desc: unauthorized cellular task whose adapter pause fails releases the download slot
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, PauseCellularDownloadIfUnauthorized_PauseFailed_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    manager_->authCheckFunc_ = [](const std::string &) { return false; };

    int32_t cbCount = 0;
    int32_t cbErr = 0;
    manager_->downloadCallback_ = [&](int32_t err, ModelDownloadInfo &) {
        ++cbCount;
        cbErr = err;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_FAULT)));

    manager_->PauseCellularDownloadIfUnauthorized(config, 40);
    EXPECT_EQ(cbCount, 1);
    EXPECT_EQ(cbErr, static_cast<int32_t>(MMSError::MANAGE_E_USER_SWITCH_PAUSED));
    EXPECT_TRUE(manager_->activeDownloads_.find(TEST_MODEL_NAME) == manager_->activeDownloads_.end());
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, TEST_MODEL_NAME), 1);
}

/**
 * @tc.name: PauseCellularDownloadIfUnauthorized_PauseSuccess_001
 * @tc.desc: unauthorized cellular task paused successfully keeps the slot until adapter callback
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, PauseCellularDownloadIfUnauthorized_PauseSuccess_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    manager_->authCheckFunc_ = [](const std::string &) { return false; };

    int32_t cbCount = 0;
    manager_->downloadCallback_ = [&](int32_t, ModelDownloadInfo &) {
        ++cbCount;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->PauseCellularDownloadIfUnauthorized(config, 20);
    EXPECT_EQ(cbCount, 1);
    EXPECT_TRUE(manager_->activeDownloads_.find(TEST_MODEL_NAME) != manager_->activeDownloads_.end());
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, TEST_MODEL_NAME), 1);
}

/**
 * @tc.name: HandleNetworkPausedTask_EmptyName_001
 * @tc.desc: empty model name is ignored
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, HandleNetworkPausedTask_EmptyName_001, TestSize.Level1)
{
    ModelConfig config;
    config.modelName = "";
    bool pausedByService = true;
    manager_->HandleNetworkPausedTask(config, pausedByService);
    EXPECT_FALSE(pausedByService);
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

/**
 * @tc.name: HandleNetworkPausedTask_UserPaused_001
 * @tc.desc: business-paused task is not re-queued for auto resume
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, HandleNetworkPausedTask_UserPaused_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->userPausedModels_.insert(TEST_MODEL_NAME);
    HandleAdapterPause(manager_, config);
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

/**
 * @tc.name: HandleNetworkPausedTask_NetworkOk_001
 * @tc.desc: task whose network is available is not kept in the pending queue
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, HandleNetworkPausedTask_NetworkOk_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    HandleAdapterPause(manager_, config);
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

/**
 * @tc.name: HandleNetworkPausedTask_KeepForResume_001
 * @tc.desc: task whose network is unavailable is kept for later resume
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, HandleNetworkPausedTask_KeepForResume_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    HandleAdapterPause(manager_, config);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, TEST_MODEL_NAME), 1);
}

/**
 * @tc.name: IsPendingTaskReady_Branches_001
 * @tc.desc: pending task readiness depends on network state and cellular auth
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, IsPendingTaskReady_Branches_001, TestSize.Level1)
{
    ModelConfig wifi = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_ONLY_WIFI);
    EXPECT_FALSE(manager_->IsPendingTaskReady(wifi, false));

    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_FALSE(manager_->IsPendingTaskReady(wifi, true));

    ModelConfig cell = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    manager_->authCheckFunc_ = [](const std::string &) { return false; };
    EXPECT_FALSE(manager_->IsPendingTaskReady(cell, true));

    manager_->authCheckFunc_ = nullptr;
    EXPECT_TRUE(manager_->IsPendingTaskReady(wifi, true));
}

/**
 * @tc.name: ProcessUserSwitched_NotDownloading_001
 * @tc.desc: no in-flight download simply re-evaluates the pending queue
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessUserSwitched_NotDownloading_001, TestSize.Level1)
{
    manager_->activeDownloads_.clear();
    manager_->ProcessUserSwitched();
    EXPECT_TRUE(manager_->activeDownloads_.find(TEST_MODEL_NAME) == manager_->activeDownloads_.end());
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

/**
 * @tc.name: ProcessUserSwitched_CellularUnauthorized_001
 * @tc.desc: user switch that invalidates cellular auth pauses the in-flight task
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessUserSwitched_CellularUnauthorized_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    manager_->authCheckFunc_ = [](const std::string &) { return false; };

    int32_t cbCount = 0;
    manager_->downloadCallback_ = [&](int32_t, ModelDownloadInfo &) {
        ++cbCount;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessUserSwitched();
    EXPECT_EQ(cbCount, 1);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, TEST_MODEL_NAME), 1);
}

/**
 * @tc.name: ProcessNetworkConnected_TaskReady
 * @tc.desc: pending task whose conditions are satisfied is flushed and starts downloading
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkConnected_TaskReady, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->pendingDownloadQueue_.push_back({TEST_MODEL_NAME, config});
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };

    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessNetworkConnected();
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

/**
 * @tc.name: ProcessNetworkConnected_SwitchKeepsCellularTask
 * @tc.desc: network switch that still matches the cellular config does not pause the task
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkConnected_SwitchKeepsCellularTask, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};

    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Pause(_)).Times(0);

    manager_->ProcessNetworkConnected();
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

/**
 * @tc.name: ProcessNetworkConnected_SwitchPausesWifiOnlyTask
 * @tc.desc: network switch away from wifi-only config moves the in-flight task to the pending queue
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkConnected_SwitchPausesWifiOnlyTask, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_ONLY_WIFI);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };

    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessNetworkConnected();
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, TEST_MODEL_NAME), 1);
}

/**
 * @tc.name: ProcessNetworkConnected_PauseFailed_001
 * @tc.desc: network switch whose pause is rejected releases the download slot
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkConnected_PauseFailed_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_ONLY_WIFI);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};

    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessNetworkConnected();
    EXPECT_TRUE(manager_->activeDownloads_.find(TEST_MODEL_NAME) == manager_->activeDownloads_.end());
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, TEST_MODEL_NAME), 1);
}

/**
 * @tc.name: ProcessNetworkDisConnected_PausesCellularTask
 * @tc.desc: total disconnect pauses an in-flight cellular task into the pending queue
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkDisConnected_PausesCellularTask, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};

    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessNetworkDisConnected();
    EXPECT_EQ(manager_->pendingDownloadQueue_.size(), 1);
}

/**
 * @tc.name: ProcessNetworkDisConnected_TransferNotActive_001
 * @tc.desc: disconnect with no active network transfer is a no-op
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkDisConnected_TransferNotActive_001, TestSize.Level1)
{
    manager_->activeDownloads_[TEST_MODEL_NAME] = DownloadingTask{ModelConfig(), false};
    manager_->ProcessNetworkDisConnected();
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

/**
 * @tc.name: ProcessNetworkDisConnected_ReportsPauseReason_001
 * @tc.desc: a Wi-Fi-only transfer paused because the network is lost is reported to the business
 *           as DOWNLOAD_PAUSED carrying the unmet Wi-Fi condition E_WLAN_UNAVAILABLE, so the
 *           pause reason is observable
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkDisConnected_ReportsPauseReason_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};

    int32_t cbCount = 0;
    int32_t cbErr = static_cast<int32_t>(MMSError::E_OK);
    ModelStatus cbStatus = ModelStatus::UNKNOWN;
    manager_->downloadCallback_ = [&](int32_t err, ModelDownloadInfo &info) {
        ++cbCount;
        cbErr = err;
        cbStatus = info.GetStatus();
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessNetworkDisConnected();

    EXPECT_EQ(cbCount, 1);
    EXPECT_EQ(cbStatus, ModelStatus::DOWNLOAD_PAUSED);
    EXPECT_EQ(cbErr, static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, config.modelName), 1);
}

/**
 * @tc.name: ProcessNetworkDisConnected_PauseRejected_ReportsPauseReason_002
 * @tc.desc: when the backend rejects the pause no DOWNLOAD_PAUSE callback will follow, so the
 *           network pause reason must still reach the business from the event path
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkDisConnected_PauseRejected_ReportsPauseReason_002, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};

    int32_t cbCount = 0;
    int32_t cbErr = static_cast<int32_t>(MMSError::E_OK);
    manager_->downloadCallback_ = [&](int32_t err, ModelDownloadInfo &) {
        ++cbCount;
        cbErr = err;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessNetworkDisConnected();

    EXPECT_EQ(cbCount, 1);
    EXPECT_EQ(cbErr, static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));
    EXPECT_EQ(manager_->activeDownloads_.count(config.modelName), 0u);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, config.modelName), 1);
}

/**
 * @tc.name: ProcessNetworkConnected_Mismatch_ReportsPauseReason_003
 * @tc.desc: a WiFi-only task paused because the network switched to cellular is reported with the
 *           unmet WiFi condition as its pause reason
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkConnected_Mismatch_ReportsPauseReason_003, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_ONLY_WIFI);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};

    int32_t cbCount = 0;
    int32_t cbErr = static_cast<int32_t>(MMSError::E_OK);
    ModelStatus cbStatus = ModelStatus::UNKNOWN;
    manager_->downloadCallback_ = [&](int32_t err, ModelDownloadInfo &info) {
        ++cbCount;
        cbErr = err;
        cbStatus = info.GetStatus();
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessNetworkConnected();

    EXPECT_EQ(cbCount, 1);
    EXPECT_EQ(cbStatus, ModelStatus::DOWNLOAD_PAUSED);
    EXPECT_EQ(cbErr, static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, config.modelName), 1);
    RestoreNetworkMock();
}

/**
 * @tc.name: DownloadCallback_Downloading_CellularUnauthorized_001
 * @tc.desc: progress callback for an unauthorized cellular task pauses the download
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_Downloading_CellularUnauthorized_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    manager_->authCheckFunc_ = [](const std::string &) { return false; };

    int32_t cbCount = 0;
    int32_t cbErr = 0;
    manager_->downloadCallback_ = [&](int32_t err, ModelDownloadInfo &) {
        ++cbCount;
        cbErr = err;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOADING;
    info.progress = 30;
    info.currentPluginVersion = TEST_VERSION;
    manager_->DownloadCallback(info);

    EXPECT_EQ(cbCount, 1);
    EXPECT_EQ(cbErr, static_cast<int32_t>(MMSError::MANAGE_E_USER_SWITCH_PAUSED));
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, TEST_MODEL_NAME), 1);
}

/**
 * @tc.name: DownloadCallback_DownloadPause_NetworkLost
 * @tc.desc: adapter pause caused by a lost network keeps the task for auto resume
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_DownloadPause_NetworkLost, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};

    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_PAUSE;
    info.progress = 30;
    manager_->DownloadCallback(info);
    EXPECT_EQ(manager_->pendingDownloadQueue_.size(), 1);
}

/**
 * @tc.name: DownloadCallback_DownloadPause_UserPaused
 * @tc.desc: business-paused task is not re-queued on an adapter pause callback
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_DownloadPause_UserPaused, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    manager_->userPausedModels_.insert(TEST_MODEL_NAME);

    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_PAUSE;
    info.progress = 30;
    manager_->DownloadCallback(info);
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

/**
 * @tc.name: DownloadCallback_DownloadPause_ReportsNetworkError
 * @tc.desc: an adapter pause reported while the configured network is unavailable reaches the
 *           business as DOWNLOAD_PAUSED carrying the unmet network condition
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_DownloadPause_ReportsNetworkError, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};

    int32_t cbCount = 0;
    int32_t cbErr = static_cast<int32_t>(MMSError::E_OK);
    ModelStatus cbStatus = ModelStatus::UNKNOWN;
    manager_->downloadCallback_ = [&](int32_t err, ModelDownloadInfo &info) {
        ++cbCount;
        cbErr = err;
        cbStatus = info.GetStatus();
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_PAUSE;
    info.progress = 30;
    manager_->DownloadCallback(info);

    EXPECT_EQ(cbCount, 1);
    EXPECT_EQ(cbStatus, ModelStatus::DOWNLOAD_PAUSED);
    EXPECT_EQ(cbErr, static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, TEST_MODEL_NAME), 1);
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
}

/**
 * @tc.name: DownloadCallback_DownloadPause_ByBusiness_ReportsOk
 * @tc.desc: a pause the business requested itself is still reported with E_OK and does not consult
 *           the network
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_DownloadPause_ByBusiness_ReportsOk, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    manager_->userPausedModels_.insert(TEST_MODEL_NAME);

    int32_t cbErr = static_cast<int32_t>(MMSError::E_FAULT);
    manager_->downloadCallback_ = [&](int32_t err, ModelDownloadInfo &) {
        cbErr = err;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_)).Times(0);
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_PAUSE;
    info.progress = 30;
    manager_->DownloadCallback(info);

    EXPECT_EQ(cbErr, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
    RestoreNetworkMock();
}

/**
 * @tc.name: DownloadCallback_DownloadSuccess_TimerNameContainsModel_001
 * @tc.desc: PLUGIN download success schedules CopyModel with a model-suffixed timer name
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_DownloadSuccess_TimerNameContainsModel_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    config.updateType = UpdateType::PLUGIN;
    manager_->downloadQueue_.push_back({TEST_MODEL_NAME, config});
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};

    EXPECT_CALL(*timerMock_, StartTimer(StrEq("ExecuteNextDownload_test_model"), _, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_SUCCESS;
    info.progress = 100;
    info.currentPluginVersion = TEST_VERSION;

    manager_->DownloadCallback(info);
    // The slot stays held until the copy timer finishes; only the network
    // transfer flag is reset.
    auto it = manager_->activeDownloads_.find(TEST_MODEL_NAME);
    ASSERT_NE(it, manager_->activeDownloads_.end());
    EXPECT_FALSE(it->second.networkTransferActive);
}

/**
 * @tc.name: DownloadCallback_PackageTransSuccess_TimerNameContainsModel_001
 * @tc.desc: PACKAGE_TRANS_SUCCESS schedules InstallModel with a model-suffixed timer name
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_PackageTransSuccess_TimerNameContainsModel_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadQueue_.push_back({TEST_MODEL_NAME, config});
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};

    EXPECT_CALL(*timerMock_, StartTimer(StrEq("ExecuteNextDownload_test_model"), _, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::PACKAGE_TRANS_SUCCESS;
    info.progress = 100;
    info.currentPluginVersion = TEST_VERSION;

    manager_->DownloadCallback(info);
    // Install is deferred to the timer; the slot is released only when it completes.
    EXPECT_NE(manager_->activeDownloads_.find(TEST_MODEL_NAME), manager_->activeDownloads_.end());
}

/**
 * @tc.name: ProcessDownloadOver_TimerNameContainsModel_001
 * @tc.desc: ProcessDownloadOver schedules the next-download timer as ExecuteNextDownload_<model>
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessDownloadOver_TimerNameContainsModel_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};
    int32_t cbCount = 0;
    manager_->downloadCallback_ = [&](int32_t, ModelDownloadInfo &) {
        ++cbCount;
        return static_cast<int32_t>(MMSError::E_OK);
    };

    EXPECT_CALL(*timerMock_, StartTimer(StrEq("ExecuteNextDownload_test_model"), _, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo modelInfo(TEST_MODEL_NAME, "/data/download", TEST_VERSION,
                                ModelStatus::DOWNLOAD_FAILED, true, 100);
    manager_->ProcessDownloadOver(static_cast<int32_t>(MMSError::E_OK), modelInfo);
    EXPECT_EQ(cbCount, 1);
    EXPECT_TRUE(manager_->activeDownloads_.find(TEST_MODEL_NAME) == manager_->activeDownloads_.end());
}

/**
 * @tc.name: ExecuteNextDownload_ReentrantRequest_Consumed_001
 * @tc.desc: a re-entrant ExecuteNextDownload returns E_OK, sets rescheduleRequested_ and the
 *           running pass consumes the flag before exiting (no lost wakeup)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ExecuteNextDownload_ReentrantRequest_Consumed_001, TestSize.Level1)
{
    manager_->activeDownloads_.clear();
    manager_->downloadQueue_.clear();
    manager_->pendingDownloadQueue_.clear();
    ModelConfig config1 = CreateTestConfig("model1");
    ModelConfig config2 = CreateTestConfig("model2");
    manager_->downloadQueue_.push_back({config1.modelName, config1});

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t reentryRet = -1;
    // Re-enter ExecuteNextDownload from inside the adapter call (as a download
    // callback thread would) and enqueue a new task concurrently.
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillOnce(Invoke([&](const ModelConfig &, const ModelDownloadCallback &) -> int32_t {
            manager_->downloadQueue_.push_back({config2.modelName, config2});
            reentryRet = manager_->ExecuteNextDownload();
            return static_cast<int32_t>(MMSError::E_OK);
        }))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->ExecuteNextDownload();
    // The re-entrant call returns early without an error.
    EXPECT_EQ(reentryRet, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    // The running pass consumed the re-entrant request before exiting; both
    // the latch and the flag are reset, the wakeup is not lost.
    EXPECT_FALSE(manager_->rescheduleRequested_);
    EXPECT_FALSE(manager_->isScheduling_);
    EXPECT_TRUE(manager_->activeDownloads_.find("model1") != manager_->activeDownloads_.end());
    // model2 stays in the download queue waiting for a free slot (the
    // scheduler acknowledged the request, it was not dropped).
    EXPECT_EQ(DequeCount(manager_->downloadQueue_, "model2"), 1);
    // Latch reset: an external scheduling request is not swallowed.
    int32_t again = manager_->ExecuteNextDownload();
    EXPECT_EQ(again, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(manager_->isScheduling_);
}

/**
 * @tc.name: ExecuteNextDownload_OtaCallOutsideLock_001
 * @tc.desc: the adapter call runs outside mapMutex_: during a blocking adapter call another
 *           thread can still lock the mutex in FindDownloadConfig
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ExecuteNextDownload_OtaCallOutsideLock_001, TestSize.Level1)
{
    manager_->activeDownloads_.clear();
    manager_->downloadQueue_.clear();
    manager_->pendingDownloadQueue_.clear();
    ModelConfig config = CreateTestConfig("lock_probe_task");
    manager_->downloadQueue_.push_back({config.modelName, config});

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    // While the adapter call is in flight, another thread locks the mutex and
    // queries the task. If the adapter call still ran inside the critical
    // section, FindDownloadConfig would block until the timeout.
    std::promise<bool> probeDone;
    std::future<bool> probeResult = probeDone.get_future();
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillOnce(Invoke([&](const ModelConfig &, const ModelDownloadCallback &) -> int32_t {
            std::thread probe([&promise = probeDone]() {
                ModelConfig found;
                ModelDownloadManager &mgr = ModelDownloadManager::GetInstance();
                bool ok = mgr.FindDownloadConfig("lock_probe_task", found) ==
                    static_cast<int32_t>(MMSError::E_OK);
                promise.set_value(ok);
            });
            probe.detach();
            return static_cast<int32_t>(MMSError::E_OK);
        }))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->ExecuteNextDownload();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    // Another thread must have acquired mapMutex_ and found the task in time.
    ASSERT_EQ(probeResult.wait_for(std::chrono::seconds(2)), std::future_status::ready);
    EXPECT_TRUE(probeResult.get());
    EXPECT_TRUE(manager_->activeDownloads_.find("lock_probe_task") != manager_->activeDownloads_.end());
}

/**
 * @tc.name: Cancel_DeleteZipFail_001
 * @tc.desc: cancel succeeds even when the staged zip file cannot be deleted
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, Cancel_DeleteZipFail_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    // Cancel is a CancelDownloadModel equivalent on the adapter.
    EXPECT_CALL(downloadAdapterMock_, Cancel(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    int32_t ret = manager_->Cancel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: CopySingleModelFromOta_CreateDirFail_001
 * @tc.desc: directory creation failure aborts the copy with MANAGE_E_MODEL_DOWNLOAD_FAILED
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, CopySingleModelFromOta_CreateDirFail_001, TestSize.Level1)
{
    // The open-source signature is CopySingleModelFromOta(config): the plugin
    // name is carried by the config itself.
    ModelConfig config = CreateTestConfig();
    config.downloadPath = "/data/download";  // not in the FileUtils whitelist
    int32_t ret = manager_->CopySingleModelFromOta(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED));
}

// ---------------------------------------------------------------------------
// Coverage for the status advance at copy-phase entry (DTS2026121217482):
// entering CopyModel from DOWNLOADING / COPY_FAILED must advance the persisted
// status to COPYING so copy failure lands on the valid COPYING -> COPY_FAILED
// edge and the retry's completion callbacks stay on legal edges; entering from
// COPYING skips the write; a failed advance only warns and does not block the
// copy.
// ---------------------------------------------------------------------------

/**
 * @tc.name: CopyModel_StatusDownloading_AdvancesToCopying_001
 * @tc.desc: 进入复制阶段时持久状态为 DOWNLOADING：先推进为 COPYING 再复制，复制失败落在合法
 *           COPYING -> COPY_FAILED 边上，单次回调通知后收尾
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, CopyModel_StatusDownloading_AdvancesToCopying_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    config.modelName = "";  // empty model name -> copy fails early

    int32_t cbCount = 0;
    manager_->downloadCallback_ = [&](int32_t, ModelDownloadInfo &) {
        ++cbCount;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager_->activeDownloads_[config.modelName] = {config, false};
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::DOWNLOADING));
    std::vector<ModelStatus> advanced;
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&advanced](const std::string &, const ModelStatus &status) {
            advanced.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->CopyModel(config);
    EXPECT_EQ(cbCount, 1);
    ASSERT_EQ(advanced.size(), 1U);
    EXPECT_EQ(advanced[0], ModelStatus::COPYING);
}

/**
 * @tc.name: CopyModel_StatusCopyFailed_AdvancesToCopying_001
 * @tc.desc: COPY_FAILED 重试进入复制阶段时先回推进 COPYING，重试成功/失败的回调均落在合法边上
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, CopyModel_StatusCopyFailed_AdvancesToCopying_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    config.modelName = "";  // empty model name -> copy fails early

    int32_t cbCount = 0;
    manager_->downloadCallback_ = [&](int32_t, ModelDownloadInfo &) {
        ++cbCount;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager_->activeDownloads_[config.modelName] = {config, false};
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::COPY_FAILED));
    std::vector<ModelStatus> advanced;
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&advanced](const std::string &, const ModelStatus &status) {
            advanced.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->CopyModel(config);
    EXPECT_EQ(cbCount, 1);
    ASSERT_EQ(advanced.size(), 1U);
    EXPECT_EQ(advanced[0], ModelStatus::COPYING);
}

/**
 * @tc.name: CopyModel_StatusAlreadyCopying_SkipsStatusWrite_001
 * @tc.desc: 持久状态已是 COPYING 时免写状态，直接进入复制
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, CopyModel_StatusAlreadyCopying_SkipsStatusWrite_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    config.modelName = "";  // empty model name -> copy fails early

    int32_t cbCount = 0;
    manager_->downloadCallback_ = [&](int32_t, ModelDownloadInfo &) {
        ++cbCount;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager_->activeDownloads_[config.modelName] = {config, false};
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::COPYING));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _)).Times(0);
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->CopyModel(config);
    EXPECT_EQ(cbCount, 1);
}

/**
 * @tc.name: CopyModel_AdvanceFail_ContinuesCopy_001
 * @tc.desc: 推进 COPYING 写入失败仅告警，不阻断复制流程，仍以复制失败回调收尾
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, CopyModel_AdvanceFail_ContinuesCopy_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    config.modelName = "";  // empty model name -> copy fails early

    int32_t cbCount = 0;
    manager_->downloadCallback_ = [&](int32_t, ModelDownloadInfo &) {
        ++cbCount;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager_->activeDownloads_[config.modelName] = {config, false};
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::DOWNLOADING));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, ModelStatus::COPYING))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->CopyModel(config);
    EXPECT_EQ(cbCount, 1);
}

// ---------------------------------------------------------------------------
// LaunchDownloadTask synchronous failure semantics.
// ---------------------------------------------------------------------------

/**
 * @tc.name: LaunchDownloadTask_AdapterReject_ReportsDownloadFailed_001
 * @tc.desc: 引擎启动拒绝（adapter Download 返回 100）时立即经下载回调通道以 DOWNLOAD_FAILED
 *           上报终局失败并释放 activeDownloads_ 槽位，请求侧返回 E_OK；不再安排 5s 重试定时器
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, LaunchDownloadTask_AdapterReject_ReportsDownloadFailed_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("adapter_reject");

    int32_t cbCount = 0;
    ModelStatus notifiedStatus = ModelStatus::UNKNOWN;
    int32_t notifiedRet = static_cast<int32_t>(MMSError::E_OK);
    manager_->downloadCallback_ = [&](int32_t ret, ModelDownloadInfo &info) {
        ++cbCount;
        notifiedRet = ret;
        notifiedStatus = info.GetStatus();
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillRepeatedly(Return(100));  // engine start rejection
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(StrEq("LaunchRetry_adapter_reject"), 5000, _)).Times(0);

    int32_t ret = manager_->LaunchDownloadTask(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(cbCount, 1);
    EXPECT_EQ(notifiedStatus, ModelStatus::DOWNLOAD_FAILED);
    EXPECT_EQ(notifiedRet, 100);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

/**
 * @tc.name: LaunchDownloadTask_LaunchSuccess_RegistersActive_001
 * @tc.desc: 引擎成功启动下载时任务登记在活跃下载表中，不回退 pending 队列
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, LaunchDownloadTask_LaunchSuccess_RegistersActive_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("launch_success");
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->LaunchDownloadTask(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->activeDownloads_.count(config.modelName), 1U);
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

/**
 * @tc.name: HasInFlightTask_NoSession_False_001
 * @tc.desc: DOWNLOADING 状态但 active/两个队列均无该模型任务时返回 false，
 *           供 DownloadModelInner 识别脏状态并自愈，无需重启 SA
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, HasInFlightTask_NoSession_False_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("stale_status");
    manager_->activeDownloads_.clear();
    manager_->downloadQueue_.clear();
    manager_->pendingDownloadQueue_.clear();
    EXPECT_FALSE(manager_->HasInFlightTask(config.modelName));
}

/**
 * @tc.name: HasInFlightTask_ActiveOrQueued_True_001
 * @tc.desc: 模型在 activeDownloads_、downloadQueue_、pendingDownloadQueue_ 任一处
 *           均视为有在途下载会话，返回 true
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, HasInFlightTask_ActiveOrQueued_True_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("inflight_probe");
    manager_->activeDownloads_.clear();
    manager_->downloadQueue_.clear();
    manager_->pendingDownloadQueue_.clear();

    manager_->activeDownloads_[config.modelName] = DownloadingTask{};
    EXPECT_TRUE(manager_->HasInFlightTask(config.modelName));
    manager_->activeDownloads_.clear();

    manager_->EnqueueTask(manager_->downloadQueue_, config);
    EXPECT_TRUE(manager_->HasInFlightTask(config.modelName));
    manager_->downloadQueue_.clear();

    manager_->EnqueueTask(manager_->pendingDownloadQueue_, config);
    EXPECT_TRUE(manager_->HasInFlightTask(config.modelName));
    manager_->pendingDownloadQueue_.clear();
    EXPECT_FALSE(manager_->HasInFlightTask(config.modelName));
}

/**
 * @tc.name: LaunchDownloadTask_RegistersActiveBeforeDownloading_001
 * @tc.desc: LaunchDownloadTask 先注册 activeDownloads_ 再置 DOWNLOADING，
 *           保证"DOWNLOADING ⇒ 有在途任务"不变式在适配器被拒期间同样成立
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, LaunchDownloadTask_RegistersActiveBeforeDownloading_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("invariant_probe");
    manager_->activeDownloads_.clear();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillOnce(Invoke([&config, this](const std::string &name, ModelStatus status) {
            // SetModelStatus 回调发生时任务必须已在 activeDownloads_ 中
            EXPECT_EQ(name, config.modelName);
            EXPECT_TRUE(manager_->HasInFlightTask(name));
            return static_cast<int32_t>(MMSError::E_OK);
        }))
        .RetiresOnSaturation();
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillRepeatedly(Return((100)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->LaunchDownloadTask(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    // Adapter rejection terminates the task: the slot registered before
    // DOWNLOADING is released once the failure is reported.
    EXPECT_TRUE(manager_->activeDownloads_.empty());
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

/**
 * @tc.name: InstallModel_VerifyFail_WithCallback_001
 * @tc.desc: install failure notifies the callback and releases the download slot
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, InstallModel_VerifyFail_WithCallback_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    config.downloadPath = "/data/download";  // not in whitelist -> CreateDirectory fails

    int32_t cbCount = 0;
    manager_->downloadCallback_ = [&](int32_t, ModelDownloadInfo &) {
        ++cbCount;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};

    manager_->InstallModel(config);
    EXPECT_EQ(cbCount, 1);
    EXPECT_TRUE(manager_->activeDownloads_.find(TEST_MODEL_NAME) == manager_->activeDownloads_.end());
}

/**
 * @tc.name: InstallModel_VerifyFail_NoCallback_001
 * @tc.desc: install failure with no callback still releases the download slot
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, InstallModel_VerifyFail_NoCallback_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = nullptr;
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};

    manager_->InstallModel(config);
    EXPECT_TRUE(manager_->activeDownloads_.find(TEST_MODEL_NAME) == manager_->activeDownloads_.end());
}

/**
 * @tc.name: VerifyAndExtractModel_CreateDirFail_001
 * @tc.desc: directory creation failure aborts with E_DIRECTORY_CREATE_FAILED
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, VerifyAndExtractModel_CreateDirFail_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    config.downloadPath = "/data/download";  // not in the FileUtils whitelist
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo &) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    int32_t ret = manager_->VerifyAndExtractModel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_DIRECTORY_CREATE_FAILED));
}

/**
 * @tc.name: VerifyAndExtractModel_HashFail_001
 * @tc.desc: a missing staged zip makes hash verification fail
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, VerifyAndExtractModel_HashFail_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    // Whitelisted download dir (MMS_SERVICE_BOX_PATH prefix); the zip itself
    // does not exist on purpose. The code fetched the expected
    // hash via GetModelVersionInfo; the open-source code resolves it from the
    // adapter's CheckModelInfo (config.hash), stubbed to succeed here.
    config.downloadPath = "/data/service/el1/public/dcas_service/models/";
    config.hash = "a1b2c3d4e5f6a7b8a1b2c3d4e5f6a7b8a1b2c3d4e5f6a7b8a1b2c3d4e5f6a7b8";
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo &) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(downloadAdapterMock_, CheckModelInfo(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->VerifyAndExtractModel(config);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: VerifyXmlAndInstallModel_Incompatible_001
 * @tc.desc: incompatible model deletes the package and returns E_MODEL_INCOMPATIBLE
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, VerifyXmlAndInstallModel_Incompatible_001, TestSize.Level1)
{
    ModelConfig newConfig = CreateTestConfig();
    newConfig.otaPath = "/data/ota";
    newConfig.modelVersionCode = "11100000001";
    ModelConfig oldConfig;
    oldConfig.otaPath = "/data/ota";
    oldConfig.modelVersionCode = "11100000000";

    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(oldConfig), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*xmlParserMock_, Parse(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    // The DeleteModel maps to the unified adapter Delete.
    EXPECT_CALL(downloadAdapterMock_, Delete(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo modelInfo(TEST_MODEL_NAME);
    int32_t ret = manager_->VerifyXmlAndInstallModel(newConfig, modelInfo, "/data/download/test_model.zip");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_MODEL_INCOMPATIBLE));
}

/**
 * @tc.name: IsModelCompatible_VersionIncompatible_001
 * @tc.desc: a short current version is rejected as incompatible
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, IsModelCompatible_VersionIncompatible_001, TestSize.Level1)
{
    EXPECT_CALL(*xmlParserMock_, Parse(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    ModelDownloadInfo info(TEST_MODEL_NAME);
    bool compatible = manager_->IsModelCompatible("/data/download/versionInfo.xml", info, "short");
    EXPECT_FALSE(compatible);
}

// ---------------------------------------------------------------------------
// Download adapter absent (degraded deployment) and HTTPS finalize branches.
// ---------------------------------------------------------------------------

/**
 * @tc.name: GetModelUpdateInfo_HttpsNoAdapter_001
 * @tc.desc: HTTPS update info with no loaded adapter degrades to E_MODEL_NOT_SUPPORT (line 652)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, GetModelUpdateInfo_HttpsNoAdapter_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    config.updateType = UpdateType::HTTPS;
    manager_->downloadAdapter_ = nullptr;
    ModelDownloadInfo info;
    EXPECT_EQ(manager_->GetModelUpdateInfo(config, info),
        static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT));
}

/**
 * @tc.name: VerifyPackageSign_NoAdapter_001
 * @tc.desc: VerifyPackageSign returns E_NULL_POINTER when no adapter is loaded (line 813)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, VerifyPackageSign_NoAdapter_001, TestSize.Level1)
{
    manager_->downloadAdapter_ = nullptr;
    EXPECT_EQ(manager_->VerifyPackageSign("/data/download/plugin.zip"),
        static_cast<int32_t>(MMSError::E_NULL_POINTER));
}

/**
 * @tc.name: VerifyPackageSign_SignFail_001
 * @tc.desc: an adapter signature-verification failure maps to MANAGE_E_PLUGIN_VERIFY_SIGN_FAILED
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, VerifyPackageSign_SignFail_001, TestSize.Level1)
{
    EXPECT_CALL(downloadAdapterMock_, VerifyPluginPackage(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    EXPECT_EQ(manager_->VerifyPackageSign("/data/download/plugin.zip"),
        static_cast<int32_t>(MMSError::MANAGE_E_PLUGIN_VERIFY_SIGN_FAILED));
}

/**
 * @tc.name: RegisterModelAutoUpgrade_NoAdapter_001
 * @tc.desc: RegisterModelAutoUpgrade returns E_NULL_POINTER with no adapter (line 940)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, RegisterModelAutoUpgrade_NoAdapter_001, TestSize.Level1)
{
    manager_->downloadAdapter_ = nullptr;
    ModelConfig config = CreateTestConfig();
    EXPECT_EQ(manager_->RegisterModelAutoUpgrade(config),
        static_cast<int32_t>(MMSError::E_NULL_POINTER));
}

/**
 * @tc.name: GetUpdateInfo_NoAdapter_001
 * @tc.desc: GetUpdateInfo returns E_NULL_POINTER with no adapter (line 1448)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, GetUpdateInfo_NoAdapter_001, TestSize.Level1)
{
    manager_->downloadAdapter_ = nullptr;
    ModelConfig config = CreateTestConfig();
    ModelDownloadInfo info;
    EXPECT_EQ(manager_->GetUpdateInfo(config, info), static_cast<int32_t>(MMSError::E_NULL_POINTER));
}

/**
 * @tc.name: DeleteModel_NoAdapter_001
 * @tc.desc: DeleteModel returns E_NULL_POINTER with no adapter (line 1458)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DeleteModel_NoAdapter_001, TestSize.Level1)
{
    manager_->downloadAdapter_ = nullptr;
    ModelConfig config = CreateTestConfig();
    EXPECT_EQ(manager_->DeleteModel(config), static_cast<int32_t>(MMSError::E_NULL_POINTER));
}

/**
 * @tc.name: EnsureDownloadCallback_NoAdapter_001
 * @tc.desc: EnsureDownloadCallback returns E_NULL_POINTER with no adapter (line 1473)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, EnsureDownloadCallback_NoAdapter_001, TestSize.Level1)
{
    manager_->downloadAdapter_ = nullptr;
    ModelConfig config = CreateTestConfig();
    EXPECT_EQ(manager_->EnsureDownloadCallback(config), static_cast<int32_t>(MMSError::E_NULL_POINTER));
}

/**
 * @tc.name: EmitHttpsReady_NullCallback_001
 * @tc.desc: EmitHttpsReady succeeds without invoking anything when no callback is registered (line 1122)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, EmitHttpsReady_NullCallback_001, TestSize.Level1)
{
    manager_->downloadCallback_ = nullptr;
    ModelDownloadInfo info(TEST_MODEL_NAME);
    EXPECT_EQ(manager_->EmitHttpsReady(info), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: SetDownloadExtend_NullKeepsAdapter_001
 * @tc.desc: SetDownloadExtend(nullptr) is a no-op that keeps the existing adapter (line 702)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, SetDownloadExtend_NullKeepsAdapter_001, TestSize.Level1)
{
    auto before = manager_->downloadAdapter_;
    ASSERT_NE(before, nullptr);
    manager_->SetDownloadExtend(nullptr);
    EXPECT_EQ(manager_->downloadAdapter_, before);
}

/**
 * @tc.name: FinalizeHttpsInstall_ValidVersion_001
 * @tc.desc: a valid HTTPS version finalizes as READY and notifies the callback
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, FinalizeHttpsInstall_ValidVersion_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    config.updateType = UpdateType::HTTPS;
    config.otaPath = "/data/service/el1/public/dcas_service/models/m/";
    config.modelVersionCode = "v1.2.0";
    ModelDownloadInfo info(TEST_MODEL_NAME);
    std::atomic<int> callbacks{0};
    manager_->downloadCallback_ = [&callbacks](int32_t, ModelDownloadInfo &) {
        callbacks++;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_EQ(manager_->FinalizeHttpsInstall(config, info, config.otaPath + "staging.zip"),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
    EXPECT_EQ(callbacks.load(), 1);
}

/**
 * @tc.name: FinalizeHttpsInstall_InvalidVersion_002
 * @tc.desc: an unparseable version skips old-minor cleanup but still finalizes READY
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, FinalizeHttpsInstall_InvalidVersion_002, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    config.updateType = UpdateType::HTTPS;
    config.otaPath = "/data/service/el1/public/dcas_service/models/m/";
    config.modelVersionCode = "not_a_version";
    ModelDownloadInfo info(TEST_MODEL_NAME);
    EXPECT_EQ(manager_->FinalizeHttpsInstall(config, info, config.otaPath + "staging.zip"),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
}

// ---------------------------------------------------------------------------
// Round 2 supplementation: network pause rollback, queue updates, no-update
// release, adapter-backed paths, install finalization and copy-from-ota.
// ---------------------------------------------------------------------------

const std::string R2_BOX = "/data/service/el1/public/dcas_service/";

/**
 * @tc.name: ProcessNetworkDisConnected_PauseFail_201
 * @tc.desc: a rejected network pause releases the slot and re-queues the task
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkDisConnected_PauseFail_201, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("net_disconnect_pausefail");
    DownloadingTask task;
    task.config = config;
    task.networkTransferActive = true;
    manager_->activeDownloads_[config.modelName] = task;
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    ASSERT_NO_FATAL_FAILURE(manager_->ProcessNetworkDisConnected());
    EXPECT_EQ(manager_->activeDownloads_.count(config.modelName), 0u);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, config.modelName), 1u);
}

/**
 * @tc.name: UpdateDownloadConfig_AllQueues_202
 * @tc.desc: the config is refreshed wherever the model currently lives
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, UpdateDownloadConfig_AllQueues_202, TestSize.Level1)
{
    ModelConfig active = CreateTestConfig("upd_active");
    active.modelVersionCode = "v1";
    DownloadingTask task;
    task.config = active;
    manager_->activeDownloads_[active.modelName] = task;
    ModelConfig queued = CreateTestConfig("upd_download");
    manager_->downloadQueue_.emplace_back(queued.modelName, queued);
    ModelConfig pending = CreateTestConfig("upd_pending");
    manager_->pendingDownloadQueue_.emplace_back(pending.modelName, pending);

    active.modelVersionCode = "v2";
    queued.modelVersionCode = "v2";
    pending.modelVersionCode = "v2";
    manager_->UpdateDownloadConfig(active);
    manager_->UpdateDownloadConfig(queued);
    manager_->UpdateDownloadConfig(pending);

    EXPECT_EQ(manager_->activeDownloads_[active.modelName].config.modelVersionCode, "v2");
    EXPECT_EQ(manager_->downloadQueue_.front().second.modelVersionCode, "v2");
    EXPECT_EQ(manager_->pendingDownloadQueue_.front().second.modelVersionCode, "v2");
}

/**
 * @tc.name: ApplyNetworkPolicy_InFlightTransfer_PausesWhenNotAllowed_001
 * @tc.desc: narrowing the policy of a running transfer pauses it and re-queues it with the new network
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ApplyNetworkPolicy_InFlightTransfer_PausesWhenNotAllowed_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};

    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ApplyNetworkPolicy(TEST_MODEL_NAME, NetworkType::NETWORK_ONLY_WIFI_AUTH);

    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, TEST_MODEL_NAME), 1u);
    EXPECT_EQ(manager_->pendingDownloadQueue_.front().second.network, NetworkType::NETWORK_ONLY_WIFI_AUTH);
}

/**
 * @tc.name: ApplyNetworkPolicy_InFlightTransfer_KeepsRunningWhenAllowed_001
 * @tc.desc: a transfer that already runs on a network the new policy allows is not interrupted
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ApplyNetworkPolicy_InFlightTransfer_KeepsRunningWhenAllowed_001,
    TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};

    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Pause(_)).Times(0);

    manager_->ApplyNetworkPolicy(TEST_MODEL_NAME, NetworkType::NETWORK_ONLY_WIFI_AUTH);

    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
    EXPECT_EQ(manager_->activeDownloads_[TEST_MODEL_NAME].config.network, NetworkType::NETWORK_ONLY_WIFI_AUTH);
}

/**
 * @tc.name: ApplyNetworkPolicy_CopyPhase_NoPause_001
 * @tc.desc: a task whose network transfer already finished is never paused for the network
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ApplyNetworkPolicy_CopyPhase_NoPause_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, false};

    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_)).Times(0);
    EXPECT_CALL(downloadAdapterMock_, Pause(_)).Times(0);

    manager_->ApplyNetworkPolicy(TEST_MODEL_NAME, NetworkType::NETWORK_ONLY_WIFI_AUTH);

    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
    EXPECT_EQ(manager_->activeDownloads_[TEST_MODEL_NAME].config.network, NetworkType::NETWORK_ONLY_WIFI_AUTH);
}

/**
 * @tc.name: ApplyNetworkPolicy_QueuedTask_UpdatesNetwork_001
 * @tc.desc: a task that has not started yet only gets its network policy refreshed
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ApplyNetworkPolicy_QueuedTask_UpdatesNetwork_001, TestSize.Level1)
{
    ModelConfig queued = CreateTestConfig("apply_queued", true, NetworkType::NETWORK_ONLY_WIFI);
    ModelConfig pending = CreateTestConfig("apply_pending", true, NetworkType::NETWORK_ONLY_WIFI);
    manager_->downloadQueue_.emplace_back(queued.modelName, queued);
    manager_->pendingDownloadQueue_.emplace_back(pending.modelName, pending);

    EXPECT_CALL(downloadAdapterMock_, Pause(_)).Times(0);

    manager_->ApplyNetworkPolicy("apply_queued", NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->ApplyNetworkPolicy("apply_pending", NetworkType::NETWORK_ONLY_WIFI_AUTH);

    EXPECT_EQ(manager_->downloadQueue_.front().second.network, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    EXPECT_EQ(manager_->pendingDownloadQueue_.front().second.network, NetworkType::NETWORK_ONLY_WIFI_AUTH);
}

/**
 * @tc.name: ApplyNetworkPolicy_PauseRejected_ReleasesSlot_001
 * @tc.desc: a pause rejected by the backend releases the download slot and re-queues the task
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ApplyNetworkPolicy_PauseRejected_ReleasesSlot_001, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->activeDownloads_[config.modelName] = DownloadingTask{config, true};

    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ApplyNetworkPolicy(TEST_MODEL_NAME, NetworkType::NETWORK_ONLY_WIFI_AUTH);

    EXPECT_EQ(manager_->activeDownloads_.count(TEST_MODEL_NAME), 0u);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, TEST_MODEL_NAME), 1u);
}

/**
 * @tc.name: ProcessNoUpdateStatus_Direct_203
 * @tc.desc: a NO_UPDATE status releases the active slot without failing
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessNoUpdateStatus_Direct_203, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("no_update_model");
    DownloadingTask task;
    task.config = config;
    task.networkTransferActive = true;
    manager_->activeDownloads_[config.modelName] = task;
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    ASSERT_NO_FATAL_FAILURE(manager_->ProcessNoUpdateStatus(config.modelName));
    EXPECT_EQ(manager_->activeDownloads_.count(config.modelName), 0u);
}

/**
 * @tc.name: GetModelUpdateInfo_HttpsAdapter_204
 * @tc.desc: HTTPS update info is delegated to the loaded adapter
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, GetModelUpdateInfo_HttpsAdapter_204, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    config.updateType = UpdateType::HTTPS;
    ModelDownloadInfo info(TEST_MODEL_NAME);
    EXPECT_CALL(downloadAdapterMock_, GetUpdateInfo(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_EQ(manager_->GetModelUpdateInfo(config, info), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: RegisterModelAutoUpgrade_AdapterSuccess_205
 * @tc.desc: auto-upgrade registration is delegated to the loaded adapter
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, RegisterModelAutoUpgrade_AdapterSuccess_205, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    EXPECT_CALL(downloadAdapterMock_, RegisterAutoUpgrade(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_EQ(manager_->RegisterModelAutoUpgrade(config), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: LaunchDownloadTask_DownloadFail_206
 * @tc.desc: an engine (adapter) start rejection is terminal: ProcessDownloadOver reports
 *           the download failure, LaunchDownloadTask returns E_OK, and the task is NOT
 *           moved back to the pending queue (engine re-registers the version context on retry)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, LaunchDownloadTask_DownloadFail_206, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("launch_fail_model");
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    EXPECT_EQ(manager_->LaunchDownloadTask(config), static_cast<int32_t>(MMSError::E_OK));
    // 终态失败不回灌 pending 队列：下次点击由引擎重新搜包注册版本上下文
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, config.modelName), 0u);
    EXPECT_EQ(manager_->activeDownloads_.count(config.modelName), 0u);
}

/**
 * @tc.name: IsModelCompatible_SystemVersionIncompatible_207
 * @tc.desc: a compatible model version with an incompatible system version is rejected
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, IsModelCompatible_SystemVersionIncompatible_207, TestSize.Level1)
{
    ModelXmlConfig xml;
    xml.modelVersionCode = "1110000001";
    xml.minCompatibleVersion = "1110000000";
    xml.systemVersion = "999.0.0";
    EXPECT_CALL(*xmlParserMock_, Parse(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(xml), Return(static_cast<int32_t>(MMSError::E_OK))));
    ModelDownloadInfo info(TEST_MODEL_NAME);
    EXPECT_FALSE(manager_->IsModelCompatible("/any/versionInfo.xml", info, "1110000001"));
}

/**
 * @tc.name: VerifyXmlAndInstallModel_CallbackFail_208
 * @tc.desc: a failing ready callback marks the result and skips the cleanup
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, VerifyXmlAndInstallModel_CallbackFail_208, TestSize.Level1)
{
    ModelConfig newConfig = CreateTestConfig("verify_cb_fail");
    newConfig.otaPath = R2_BOX + "models/verify_cb_fail/";
    newConfig.modelVersionCode = "1110000001";
    ModelConfig oldConfig = newConfig;
    oldConfig.modelVersionCode = "1110000000";
    // Use the same universal matcher form as the passing
    // VerifyXmlAndInstallModel_Incompatible_001 case: a literal std::string
    // matcher on this virtual mock trips the CFI check under cfi=true.
    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(oldConfig), Return(static_cast<int32_t>(MMSError::E_OK))));
    ModelXmlConfig xml;
    xml.modelVersionCode = "1110000001";
    xml.minCompatibleVersion = "0000000000";
    xml.systemVersion = "";
    EXPECT_CALL(*xmlParserMock_, Parse(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(xml), Return(static_cast<int32_t>(MMSError::E_OK))));
    // Mirror the passing Success_209 mock config so an unexpected tail call can
    // never abort the process; WillRepeatedly tolerates zero calls on this path.
    EXPECT_CALL(downloadAdapterMock_, Delete(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo &) {
        return static_cast<int32_t>(MMSError::E_FAULT);
    };
    ModelDownloadInfo info(newConfig.modelName);
    bool callbackNotified = false;
    EXPECT_EQ(manager_->VerifyXmlAndInstallModel(newConfig, info, newConfig.otaPath + "m.zip", &callbackNotified),
        static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_TRUE(callbackNotified);
}

/**
 * @tc.name: VerifyXmlAndInstallModel_Success_209
 * @tc.desc: a compatible package finalizes READY and schedules old-dir cleanup
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, VerifyXmlAndInstallModel_Success_209, TestSize.Level1)
{
    ModelConfig newConfig = CreateTestConfig("verify_ok");
    newConfig.otaPath = R2_BOX + "models/verify_ok/";
    newConfig.modelVersionCode = "1110000001";
    ModelConfig oldConfig = newConfig;
    oldConfig.modelVersionCode = "1110000000";
    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(oldConfig), Return(static_cast<int32_t>(MMSError::E_OK))));
    ModelXmlConfig xml;
    xml.modelVersionCode = "1110000001";
    xml.minCompatibleVersion = "0000000000";
    xml.systemVersion = "";
    EXPECT_CALL(*xmlParserMock_, Parse(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(xml), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(downloadAdapterMock_, Delete(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo &) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    ModelDownloadInfo info(newConfig.modelName);
    bool callbackNotified = false;
    EXPECT_EQ(manager_->VerifyXmlAndInstallModel(newConfig, info, newConfig.otaPath + "absent.zip", &callbackNotified),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
    EXPECT_FALSE(callbackNotified);
}

/**
 * @tc.name: CopySingleModelFromOta_Success_210
 * @tc.desc: a writable target and a successful adapter install return E_OK
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, CopySingleModelFromOta_Success_210, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("copy_ota_ok");
    config.downloadPath = R2_BOX + "models/copy_ota_ok/";
    config.packagePath.clear();
    FileUtils::DeleteDir(config.downloadPath);
    EXPECT_CALL(downloadAdapterMock_, Install(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_EQ(manager_->CopySingleModelFromOta(config), static_cast<int32_t>(MMSError::E_OK));
    FileUtils::DeleteDir(config.downloadPath);
}

/**
 * @tc.name: CopySingleModelFromOta_InstallFail_211
 * @tc.desc: an adapter install failure is propagated
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, CopySingleModelFromOta_InstallFail_211, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("copy_ota_fail");
    config.downloadPath = R2_BOX + "models/copy_ota_fail/";
    config.packagePath.clear();
    FileUtils::DeleteDir(config.downloadPath);
    EXPECT_CALL(downloadAdapterMock_, Install(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    EXPECT_EQ(manager_->CopySingleModelFromOta(config), static_cast<int32_t>(MMSError::E_FAULT));
    FileUtils::DeleteDir(config.downloadPath);
}

/**
 * @tc.name: EnqueueTask_Duplicate_212
 * @tc.desc: enqueuing the same model twice keeps a single entry
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, EnqueueTask_Duplicate_212, TestSize.Level1)
{
    manager_->pendingDownloadQueue_.clear();
    ModelConfig config = CreateTestConfig("enqueue_dup");
    manager_->EnqueueTask(manager_->pendingDownloadQueue_, config);
    manager_->EnqueueTask(manager_->pendingDownloadQueue_, config);
    EXPECT_EQ(manager_->pendingDownloadQueue_.size(), 1u);
}

/**
 * @tc.name: DeleteZipFile_NotFound_213
 * @tc.desc: deleting a non-existent zip reports failure without throwing
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DeleteZipFile_NotFound_213, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("delzip_absent");
    config.downloadPath = R2_BOX + "models/delzip_absent/";
    config.packagePath.clear();
    EXPECT_FALSE(manager_->DeleteZipFile(config));
}

/**
 * @tc.name: ProcessDownloadSuccess_CloudRom_214
 * @tc.desc: a CloudROM success is reported as INSTALLING without a copy timer
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessDownloadSuccess_CloudRom_214, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("success_cloud_rom");
    config.updateType = UpdateType::CLOUD_ROM;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo &) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    ModelDownloadInfo info(config.modelName);
    ASSERT_NO_FATAL_FAILURE(manager_->ProcessDownloadSuccess(info, config));
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALLING);
}

/**
 * @tc.name: ProcessDownloadSuccess_Plugin_215
 * @tc.desc: a PLUGIN success schedules the copy step via the timer
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessDownloadSuccess_Plugin_215, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("success_plugin");
    config.updateType = UpdateType::PLUGIN;
    int32_t callbackCount = 0;
    manager_->downloadCallback_ = [&callbackCount](int32_t, ModelDownloadInfo &) {
        ++callbackCount;
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    ModelDownloadInfo info(config.modelName);
    // PLUGIN does not change the status here; the copy/install step scheduled by
    // the timer owns the INSTALLING transition. Seed a known in-flight status and
    // verify ProcessDownloadSuccess leaves it untouched while scheduling the copy.
    info.SetStatus(ModelStatus::DOWNLOADING);
    ASSERT_NO_FATAL_FAILURE(manager_->ProcessDownloadSuccess(info, config));
    EXPECT_EQ(info.GetStatus(), ModelStatus::DOWNLOADING);
    EXPECT_EQ(callbackCount, 1);
}

/**
 * @tc.name: GetModelUpdateInfo_HttpsNullAdapter_216
 * @tc.desc: an HTTPS model without a loaded adapter reports not-supported
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, GetModelUpdateInfo_HttpsNullAdapter_216, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("https_no_adapter");
    config.updateType = UpdateType::HTTPS;
    manager_->downloadAdapter_ = nullptr;
    ModelDownloadInfo info(config.modelName);
    EXPECT_EQ(manager_->GetModelUpdateInfo(config, info),
        static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT));
}

/**
 * @tc.name: FindDownloadConfig_Active_217
 * @tc.desc: an active task is found and its config copied out
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, FindDownloadConfig_Active_217, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("find_active");
    DownloadingTask task;
    task.config = config;
    manager_->activeDownloads_[config.modelName] = task;
    ModelConfig found;
    EXPECT_EQ(manager_->FindDownloadConfig(config.modelName, found), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(found.modelName, config.modelName);
}

// ==================== round3 branch-coverage additions ====================

/**
 * @tc.name: CommEventCallback_NetworkConnected_300
 * @tc.desc: network connected event with no active task drains empty queues without crashing
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, CommEventCallback_NetworkConnected_300, TestSize.Level1)
{
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    manager_->CommEventCallback(MmsCommonEvent::EVENT_NETWORK_CONNECTED);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

/**
 * @tc.name: CommEventCallback_NetworkDisconnectedEmpty_301
 * @tc.desc: disconnect event with no transfer task hits the "No downloading task" early return
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, CommEventCallback_NetworkDisconnectedEmpty_301, TestSize.Level1)
{
    manager_->CommEventCallback(MmsCommonEvent::EVENT_NETWORK_DISCONNECTED);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

/**
 * @tc.name: CommEventCallback_UserSwitchedEmpty_302
 * @tc.desc: user switched event with no active task drains queues without crashing
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, CommEventCallback_UserSwitchedEmpty_302, TestSize.Level1)
{
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    manager_->CommEventCallback(MmsCommonEvent::EVENT_USER_SWITCHED);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

/**
 * @tc.name: CommEventCallback_Unknown_303
 * @tc.desc: an unknown event hits the default switch arm
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, CommEventCallback_Unknown_303, TestSize.Level1)
{
    manager_->CommEventCallback(static_cast<MmsCommonEvent>(999));
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

/**
 * @tc.name: ProcessNetworkConnected_MismatchPauseFail_304
 * @tc.desc: a network switch that no longer matches the task pauses it; a failed pause releases the slot
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkConnected_MismatchPauseFail_304, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_net_mismatch");
    DownloadingTask task;
    task.config = config;
    task.networkTransferActive = true;
    manager_->activeDownloads_[config.modelName] = task;
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_INIT_FAILED)));
    manager_->ProcessNetworkConnected();
    EXPECT_TRUE(manager_->activeDownloads_.empty());
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, config.modelName), 1u);
}

/**
 * @tc.name: ProcessNetworkDisConnected_PauseFail_305
 * @tc.desc: a disconnected network pauses transfer tasks; a failed pause releases the slot
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkDisConnected_PauseFail_305, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_net_disconnect");
    DownloadingTask task;
    task.config = config;
    task.networkTransferActive = true;
    manager_->activeDownloads_[config.modelName] = task;
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_INIT_FAILED)));
    manager_->ProcessNetworkDisConnected();
    EXPECT_TRUE(manager_->activeDownloads_.empty());
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, config.modelName), 1u);
}

/**
 * @tc.name: IsCellularAuthValid_WifiTask_306
 * @tc.desc: a wifi-only task is always authorized
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, IsCellularAuthValid_WifiTask_306, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_wifi", true, NetworkType::NETWORK_ONLY_WIFI);
    EXPECT_TRUE(manager_->IsCellularAuthValid(config));
}

/**
 * @tc.name: IsCellularAuthValid_CellularNoFunc_307
 * @tc.desc: a cellular task without an auth hook is treated as authorized
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, IsCellularAuthValid_CellularNoFunc_307, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_cell_nofunc", true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->RegisterAuthCheckFunc(nullptr);
    EXPECT_TRUE(manager_->IsCellularAuthValid(config));
}

/**
 * @tc.name: IsCellularAuthValid_CellularWithFunc_308
 * @tc.desc: a cellular task evaluates the registered auth hook
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, IsCellularAuthValid_CellularWithFunc_308, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_cell_func", true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->RegisterAuthCheckFunc([](const std::string &) { return false; });
    EXPECT_FALSE(manager_->IsCellularAuthValid(config));
}

/**
 * @tc.name: PauseCellularDownloadIfUnauthorized_WifiTask_309
 * @tc.desc: wifi-only tasks are ignored by the cellular auth gate
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, PauseCellularDownloadIfUnauthorized_WifiTask_309, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_pause_wifi", true, NetworkType::NETWORK_ONLY_WIFI);
    manager_->PauseCellularDownloadIfUnauthorized(config, 0);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

/**
 * @tc.name: PauseCellularDownloadIfUnauthorized_Authorized_310
 * @tc.desc: an authorized cellular task returns before pausing
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, PauseCellularDownloadIfUnauthorized_Authorized_310, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_pause_auth", true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    manager_->RegisterAuthCheckFunc([](const std::string &) { return true; });
    manager_->PauseCellularDownloadIfUnauthorized(config, 0);
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

/**
 * @tc.name: HandleNetworkPausedTask_EmptyName_311
 * @tc.desc: an empty model name is ignored by the network-paused handler
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, HandleNetworkPausedTask_EmptyName_311, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("");
    HandleAdapterPause(manager_, config);
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

/**
 * @tc.name: HandleNetworkPausedTask_UserPaused_312
 * @tc.desc: a business-paused task is not re-queued by the network handler
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, HandleNetworkPausedTask_UserPaused_312, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_userpaused");
    manager_->userPausedModels_.insert(config.modelName);
    HandleAdapterPause(manager_, config);
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

/**
 * @tc.name: HandleNetworkPausedTask_NetworkOk_313
 * @tc.desc: when the network matches, the paused task is not re-queued
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, HandleNetworkPausedTask_NetworkOk_313, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_netok");
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    HandleAdapterPause(manager_, config);
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

/**
 * @tc.name: HandleNetworkPausedTask_Enqueue_314
 * @tc.desc: an unmatched network keeps the task in the pending queue for resume
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, HandleNetworkPausedTask_Enqueue_314, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_netbad");
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    HandleAdapterPause(manager_, config);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, config.modelName), 1u);
}

/**
 * @tc.name: FlushDownloadAndPendingQueue_Empty_315
 * @tc.desc: an empty pending queue returns early
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, FlushDownloadAndPendingQueue_Empty_315, TestSize.Level1)
{
    manager_->FlushDownloadAndPendingQueue();
    EXPECT_TRUE(manager_->downloadQueue_.empty());
}

/**
 * @tc.name: IsPendingTaskReady_NetworkNotOk_316
 * @tc.desc: a task is never ready while the network is globally unavailable
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, IsPendingTaskReady_NetworkNotOk_316, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_pending_net");
    EXPECT_FALSE(manager_->IsPendingTaskReady(config, false));
}

/**
 * @tc.name: GetExtendUpdateInfo_AdapterNull_317
 * @tc.desc: PLUGIN/CLOUD_ROM update info without a loaded adapter reports E_MODEL_NOT_SUPPORT
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, GetExtendUpdateInfo_AdapterNull_317, TestSize.Level1)
{
    // SetDownloadExtend(nullptr) is a no-op (model_download_manager.cpp:702-704), so clear the
    // member directly to reach the null-adapter guard at :665-668.
    manager_->downloadAdapter_ = nullptr;
    ModelConfig config = CreateTestConfig("r3_ext_null");
    ModelDownloadInfo info(config.modelName);
    EXPECT_EQ(manager_->GetExtendUpdateInfo(config, info),
        static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT));
    manager_->SetDownloadExtend(&downloadAdapterMock_);
}

/**
 * @tc.name: GetExtendUpdateInfo_CheckModelInfoFail_318
 * @tc.desc: a failed CheckModelInfo is propagated by GetExtendUpdateInfo
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, GetExtendUpdateInfo_CheckModelInfoFail_318, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_ext_fail");
    ModelDownloadInfo info(config.modelName);
    EXPECT_CALL(downloadAdapterMock_, CheckModelInfo(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_INIT_FAILED)));
    EXPECT_EQ(manager_->GetExtendUpdateInfo(config, info),
        static_cast<int32_t>(MMSError::E_INIT_FAILED));
}

/**
 * @tc.name: GetExtendUpdateInfo_EmptyVersions_319
 * @tc.desc: CheckModelInfo succeeding with no available versions yields E_OK and no update
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, GetExtendUpdateInfo_EmptyVersions_319, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_ext_empty");
    ModelDownloadInfo info(config.modelName);
    EXPECT_CALL(downloadAdapterMock_, CheckModelInfo(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_EQ(manager_->GetExtendUpdateInfo(config, info), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: GetExtendUpdateInfo_AvailableVersion_320
 * @tc.desc: the first available version populates version, path, status and size
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, GetExtendUpdateInfo_AvailableVersion_320, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_ext_avail");
    ModelDownloadInfo info(config.modelName);
    std::vector<ModelVersionInfo> versions(1);
    versions[0].pluginVersionCode = "v900";
    versions[0].pluginPackageSize = 4096u;
    EXPECT_CALL(downloadAdapterMock_, CheckModelInfo(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(versions), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_EQ(manager_->GetExtendUpdateInfo(config, info), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetVersion(), "v900");
    EXPECT_EQ(info.GetStatus(), ModelStatus::NEED_UPDATE);
    EXPECT_EQ(info.GetModelSize(), 4096u);
}

/**
 * @tc.name: GetModelUpdateInfo_HttpsAdapterNull_321
 * @tc.desc: an HTTPS model without a loaded adapter reports E_MODEL_NOT_SUPPORT
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, GetModelUpdateInfo_HttpsAdapterNull_321, TestSize.Level1)
{
    // SetDownloadExtend(nullptr) is a no-op (model_download_manager.cpp:702-704); clear the
    // member directly to reach the HTTPS null-adapter guard at :652-654.
    manager_->downloadAdapter_ = nullptr;
    ModelConfig config = CreateTestConfig("r3_https_null");
    config.updateType = UpdateType::HTTPS;
    ModelDownloadInfo info(config.modelName);
    EXPECT_EQ(manager_->GetModelUpdateInfo(config, info),
        static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT));
    manager_->SetDownloadExtend(&downloadAdapterMock_);
}

/**
 * @tc.name: DispatchUpgradeStatus_InstallSuccess_322
 * @tc.desc: INSTALL_SUCCESS marks READY and returns true to finish the download
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DispatchUpgradeStatus_InstallSuccess_322, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_dispatch_ok");
    ModelDownloadInfo info(config.modelName);
    int32_t ret = 0;
    EXPECT_TRUE(manager_->DispatchUpgradeStatus(ModelUpgradeStatus::INSTALL_SUCCESS, info, config, ret));
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
}

/**
 * @tc.name: DispatchUpgradeStatus_InstallFailed_323
 * @tc.desc: INSTALL_FAILED marks INSTALL_FAILED and returns true
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DispatchUpgradeStatus_InstallFailed_323, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_dispatch_if");
    ModelDownloadInfo info(config.modelName);
    int32_t ret = 0;
    EXPECT_TRUE(manager_->DispatchUpgradeStatus(ModelUpgradeStatus::INSTALL_FAILED, info, config, ret));
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALL_FAILED);
}

/**
 * @tc.name: DispatchUpgradeStatus_DownloadFail_324
 * @tc.desc: DOWNLOAD_FAIL sets the download-failed status and error code
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DispatchUpgradeStatus_DownloadFail_324, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_dispatch_df");
    ModelDownloadInfo info(config.modelName);
    int32_t ret = 0;
    EXPECT_TRUE(manager_->DispatchUpgradeStatus(ModelUpgradeStatus::DOWNLOAD_FAIL, info, config, ret));
    EXPECT_EQ(info.GetStatus(), ModelStatus::DOWNLOAD_FAILED);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED));
}

/**
 * @tc.name: DispatchUpgradeStatus_PackageTransFail_325
 * @tc.desc: PACKAGE_TRANS_FAIL reports COPY_FAILED and the copy error code
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DispatchUpgradeStatus_PackageTransFail_325, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_dispatch_ptf");
    ModelDownloadInfo info(config.modelName);
    int32_t ret = 0;
    EXPECT_TRUE(manager_->DispatchUpgradeStatus(ModelUpgradeStatus::PACKAGE_TRANS_FAIL, info, config, ret));
    EXPECT_EQ(info.GetStatus(), ModelStatus::COPY_FAILED);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COPY_FAILED));
}

/**
 * @tc.name: DispatchUpgradeStatus_Unknown_326
 * @tc.desc: an unknown upgrade status maps to the download-failed error code
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DispatchUpgradeStatus_Unknown_326, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_dispatch_unk");
    ModelDownloadInfo info(config.modelName);
    int32_t ret = 0;
    EXPECT_TRUE(manager_->DispatchUpgradeStatus(static_cast<ModelUpgradeStatus>(999), info, config, ret));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED));
}

/**
 * @tc.name: DispatchUpgradeStatus_Downloading_327
 * @tc.desc: DOWNLOADING reports progress and returns false (keeps the task active)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DispatchUpgradeStatus_Downloading_327, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_dispatch_dl");
    ModelDownloadInfo info(config.modelName);
    int32_t ret = 0;
    EXPECT_FALSE(manager_->DispatchUpgradeStatus(ModelUpgradeStatus::DOWNLOADING, info, config, ret));
}

/**
 * @tc.name: ProcessDownloadCancel_InstallConfigMissing_328
 * @tc.desc: cancel restores UNDOWNLOADED when the install config is missing and releases the slot
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessDownloadCancel_InstallConfigMissing_328, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_cancel");
    DownloadingTask task;
    task.config = config;
    manager_->activeDownloads_[config.modelName] = task;
    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_TASK_NOT_FOUND)));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_INIT_FAILED)));
    ModelDownloadInfo info(config.modelName);
    manager_->ProcessDownloadCancel(info);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

/**
 * @tc.name: ProcessDownloadSuccess_CloudRom_329
 * @tc.desc: a CLOUD_ROM transfer success sets INSTALLING and notifies without scheduling copy
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessDownloadSuccess_CloudRom_329, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_success_cloud");
    config.updateType = UpdateType::CLOUD_ROM;
    DownloadingTask task;
    task.config = config;
    task.networkTransferActive = true;
    manager_->activeDownloads_[config.modelName] = task;
    ModelDownloadInfo info(config.modelName);
    manager_->ProcessDownloadSuccess(info, config);
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALLING);
    EXPECT_FALSE(manager_->activeDownloads_[config.modelName].networkTransferActive);
}

/**
 * @tc.name: DispatchUpgradeStatus_PackageTransing_330
 * @tc.desc: PACKAGE_TRANSING marks COPYING and returns false
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DispatchUpgradeStatus_PackageTransing_330, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_dispatch_pt");
    ModelDownloadInfo info(config.modelName);
    int32_t ret = 0;
    EXPECT_FALSE(manager_->DispatchUpgradeStatus(ModelUpgradeStatus::PACKAGE_TRANSING, info, config, ret));
    EXPECT_EQ(info.GetStatus(), ModelStatus::COPYING);
}

/**
 * @tc.name: DispatchUpgradeStatus_Installing_331
 * @tc.desc: INSTALLING marks INSTALLING and returns false
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DispatchUpgradeStatus_Installing_331, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_dispatch_inst");
    ModelDownloadInfo info(config.modelName);
    int32_t ret = 0;
    EXPECT_FALSE(manager_->DispatchUpgradeStatus(ModelUpgradeStatus::INSTALLING, info, config, ret));
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALLING);
}

/**
 * @tc.name: DispatchUpgradeStatus_PackageTransSuccess_332
 * @tc.desc: PACKAGE_TRANS_SUCCESS marks INSTALLING and schedules install, returning false
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DispatchUpgradeStatus_PackageTransSuccess_332, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_dispatch_pts");
    ModelDownloadInfo info(config.modelName);
    int32_t ret = 0;
    EXPECT_FALSE(manager_->DispatchUpgradeStatus(ModelUpgradeStatus::PACKAGE_TRANS_SUCCESS, info, config, ret));
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALLING);
}

/**
 * @tc.name: DispatchUpgradeStatus_DownloadPause_333
 * @tc.desc: DOWNLOAD_PAUSE marks DOWNLOAD_PAUSED and returns true after the pause handler
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DispatchUpgradeStatus_DownloadPause_333, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r3_dispatch_pause");
    ModelDownloadInfo info(config.modelName);
    int32_t ret = 0;
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_TRUE(manager_->DispatchUpgradeStatus(ModelUpgradeStatus::DOWNLOAD_PAUSE, info, config, ret));
    EXPECT_EQ(info.GetStatus(), ModelStatus::DOWNLOAD_PAUSED);
}

// ---------------------------------------------------------------------------
// Round 5: HTTPS / PLUGIN install-finalize and copy branches.
// ---------------------------------------------------------------------------

/**
 * @tc.name: GetTargetZipHash_HttpsEmpty_501
 * @tc.desc: HTTPS downloads skip the manager-side hash by returning an empty string (line 1006 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, GetTargetZipHash_HttpsEmpty_501, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r5_hash_https");
    config.updateType = UpdateType::HTTPS;
    config.hash = "deadbeef";
    EXPECT_EQ(manager_->GetTargetZipHash(config), "");
}

/**
 * @tc.name: VerifyAndExtractModel_PluginSignFailDeleteFail_502
 * @tc.desc: PLUGIN signature failure returns VERIFY_SIGN_FAILED and tolerates a failed zip delete (786/788/791)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, VerifyAndExtractModel_PluginSignFailDeleteFail_502, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r5_plugin_signfail");
    config.downloadPath = R2_BOX + "models/r5_plugin_signfail/";
    config.packagePath.clear();
    config.updateType = UpdateType::PLUGIN;
    config.hash.clear();
    FileUtils::DeleteDir(config.downloadPath);
    EXPECT_CALL(downloadAdapterMock_, CheckModelInfo(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, VerifyPluginPackage(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo &) {
        return static_cast<int32_t>(MMSError::E_OK);
    };

    // The staged zip deliberately does not exist, so DeleteFile in the failure
    // handler also fails (791 true).
    int32_t ret = manager_->VerifyAndExtractModel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_PLUGIN_VERIFY_SIGN_FAILED));
    FileUtils::DeleteDir(config.downloadPath);
}

/**
 * @tc.name: VerifyAndExtractModel_ExtractZipFail_503
 * @tc.desc: a missing zip makes ExtractZip fail for a non-HTTPS model (line 799 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, VerifyAndExtractModel_ExtractZipFail_503, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r5_extract_fail");
    config.downloadPath = R2_BOX + "models/r5_extract_fail/";
    config.packagePath.clear();
    config.updateType = UpdateType::CLOUD_ROM;
    config.hash.clear();
    FileUtils::DeleteDir(config.downloadPath);
    EXPECT_CALL(downloadAdapterMock_, CheckModelInfo(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo &) {
        return static_cast<int32_t>(MMSError::E_OK);
    };

    int32_t ret = manager_->VerifyAndExtractModel(config);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));
    FileUtils::DeleteDir(config.downloadPath);
}

/**
 * @tc.name: CopySingleModelFromOta_NoAdapter_504
 * @tc.desc: a missing adapter after the zip is opened returns E_NULL_POINTER (line 1319 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, CopySingleModelFromOta_NoAdapter_504, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r5_copy_noadapter");
    config.downloadPath = R2_BOX + "models/r5_copy_noadapter/";
    config.packagePath.clear();
    FileUtils::DeleteDir(config.downloadPath);
    // SetDownloadExtend(nullptr) is a no-op; clear the adapter directly so the
    // post-open null-adapter guard is exercised.
    manager_->downloadAdapter_ = nullptr;

    int32_t ret = manager_->CopySingleModelFromOta(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));
    FileUtils::DeleteDir(config.downloadPath);
}

/**
 * @tc.name: CopyModel_Success_505
 * @tc.desc: a successful copy returns before emitting COPY_FAILED (line 1276 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, CopyModel_Success_505, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r5_copy_model_ok");
    config.downloadPath = R2_BOX + "models/r5_copy_model_ok/";
    config.packagePath.clear();
    FileUtils::DeleteDir(config.downloadPath);
    EXPECT_CALL(downloadAdapterMock_, Install(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _)).Times(0);

    manager_->CopyModel(config);
    FileUtils::DeleteDir(config.downloadPath);
}

/**
 * @tc.name: FinalizeHttpsInstall_DeleteSuccess_506
 * @tc.desc: an existing staging zip is deleted on the HTTPS finalize success path (line 1108 false)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, FinalizeHttpsInstall_DeleteSuccess_506, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r5_finalize_ok");
    config.updateType = UpdateType::HTTPS;
    config.otaPath = R2_BOX + "models/r5_finalize_ok/";
    config.modelVersionCode = "v1.2.0";
    FileUtils::CreateDirectory(config.otaPath, 0755);
    std::string zipPath = config.otaPath + "staging.zip";
    {
        std::ofstream ofs(zipPath, std::ios::out | std::ios::trunc);
        ofs << "dummy";
    }
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo &) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo info(config.modelName);
    EXPECT_EQ(manager_->FinalizeHttpsInstall(config, info, zipPath), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
    FileUtils::DeleteDir(config.otaPath);
}

/**
 * @tc.name: Cancel_PluginDeleteZipSuccess_507
 * @tc.desc: PLUGIN cancel removes an existing staged zip (line 891 false)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, Cancel_PluginDeleteZipSuccess_507, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r5_cancel_zip_ok");
    config.downloadPath = R2_BOX + "models/r5_cancel_zip_ok/";
    config.packagePath.clear();
    config.updateType = UpdateType::PLUGIN;
    FileUtils::CreateDirectory(config.downloadPath, 0755);
    {
        std::ofstream ofs(manager_->GetZipFile(config), std::ios::out | std::ios::trunc);
        ofs << "dummy";
    }
    EXPECT_CALL(downloadAdapterMock_, Cancel(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    EXPECT_EQ(manager_->Cancel(config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(FileUtils::IsExistPath(manager_->GetZipFile(config)));
    FileUtils::DeleteDir(config.downloadPath);
}

/**
 * @tc.name: Cancel_NonPluginSkipDelete_508
 * @tc.desc: non-PLUGIN cancel does not touch the staged zip (line 890 false)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, Cancel_NonPluginSkipDelete_508, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r5_cancel_cloudrom");
    config.updateType = UpdateType::CLOUD_ROM;
    EXPECT_CALL(downloadAdapterMock_, Cancel(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    EXPECT_EQ(manager_->Cancel(config), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: GetTargetZipHash_AdapterNull_509
 * @tc.desc: a non-HTTPS model with no adapter yields an empty hash (line 1009 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, GetTargetZipHash_AdapterNull_509, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r5_hash_noadapter");
    config.updateType = UpdateType::CLOUD_ROM;
    config.hash = "deadbeef";
    // SetDownloadExtend(nullptr) is a no-op; clear the adapter directly.
    manager_->downloadAdapter_ = nullptr;
    EXPECT_EQ(manager_->GetTargetZipHash(config), "");
}

/**
 * @tc.name: VerifyPackageSign_Success_510
 * @tc.desc: an adapter signature-verification success maps to E_OK (line 818 false)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, VerifyPackageSign_Success_510, TestSize.Level1)
{
    EXPECT_CALL(downloadAdapterMock_, VerifyPluginPackage(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_EQ(manager_->VerifyPackageSign("/data/download/plugin.zip"), static_cast<int32_t>(MMSError::E_OK));
}

// ---------------------------------------------------------------------------
// Round 6: version cleanup, network/user-switch scheduling and install-finalize.
// ---------------------------------------------------------------------------

/**
 * @tc.name: CleanupSameMajorOldMinors_ViaTimer_511
 * @tc.desc: same-major older minor/patch dirs are removed while other majors, invalid and regular entries stay
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, CleanupSameMajorOldMinors_ViaTimer_511, TestSize.Level1)
{
    std::string modelDir = R2_BOX + "models/r6_cleanup/";
    FileUtils::DeleteDir(modelDir);
    FileUtils::CreateDirectory(modelDir, 0755);
    for (const char *dir : { "v1.0.0", "v1.1.0", "v1.2.4", "v1.2.5", "v2.0.0", "junk" }) {
        FileUtils::CreateDirectory(modelDir + dir + "/", 0755);
    }
    {
        std::ofstream ofs(modelDir + "afile", std::ios::out | std::ios::trunc);
        ofs << "x";
    }
    // WillOnce retires after the single schedule call, so the captured locals are
    // never left dangling on the singleton timer mock.
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillOnce(Invoke([](const std::string &, int32_t, TimerCallback callback) {
            if (callback) {
                callback("r6");
            }
            return static_cast<int32_t>(MMSError::E_OK);
        }));
    manager_->ScheduleOldMinorCleanup(modelDir, ParseModelVersion("v1.2.5"));

    EXPECT_FALSE(FileUtils::IsExistPath(modelDir + "v1.0.0/"));
    EXPECT_FALSE(FileUtils::IsExistPath(modelDir + "v1.1.0/"));
    EXPECT_FALSE(FileUtils::IsExistPath(modelDir + "v1.2.4/"));
    EXPECT_TRUE(FileUtils::IsExistPath(modelDir + "v1.2.5/"));
    EXPECT_TRUE(FileUtils::IsExistPath(modelDir + "v2.0.0/"));
    EXPECT_TRUE(FileUtils::IsExistPath(modelDir + "junk/"));
    FileUtils::DeleteDir(modelDir);
}

/**
 * @tc.name: ProcessNetworkConnected_SkipInactive_512
 * @tc.desc: a task whose transfer is finished is skipped, only the active mismatched task is paused (line 198)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkConnected_SkipInactive_512, TestSize.Level1)
{
    ModelConfig inactive = CreateTestConfig("r6_net_inactive");
    ModelConfig active = CreateTestConfig("r6_net_active");
    DownloadingTask inactiveTask;
    inactiveTask.config = inactive;
    inactiveTask.networkTransferActive = false;
    DownloadingTask activeTask;
    activeTask.config = active;
    activeTask.networkTransferActive = true;
    manager_->activeDownloads_[inactive.modelName] = inactiveTask;
    manager_->activeDownloads_[active.modelName] = activeTask;
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessNetworkConnected();
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, inactive.modelName), 0u);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, active.modelName), 1u);
}

/**
 * @tc.name: ProcessNetworkDisConnected_NoTransfer_513
 * @tc.desc: an inactive-only task set leaves the download untouched (line 227 false)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessNetworkDisConnected_NoTransfer_513, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r6_disc_inactive");
    DownloadingTask task;
    task.config = config;
    task.networkTransferActive = false;
    manager_->activeDownloads_[config.modelName] = task;
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_)).Times(0);

    manager_->ProcessNetworkDisConnected();
    EXPECT_EQ(manager_->activeDownloads_.count(config.modelName), 1u);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, config.modelName), 0u);
}

/**
 * @tc.name: ProcessUserSwitched_CellularUnauthorized_514
 * @tc.desc: a cellular task with invalid auth is paused and re-queued (line 322 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessUserSwitched_CellularUnauthorized_514, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r6_user_cellular");
    config.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    DownloadingTask task;
    task.config = config;
    task.networkTransferActive = true;
    manager_->activeDownloads_[config.modelName] = task;
    manager_->authCheckFunc_ = [](const std::string &) { return false; };
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessUserSwitched();
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, config.modelName), 1u);
}

/**
 * @tc.name: IsPendingTaskReady_NetworkCombos_515
 * @tc.desc: network-not-ok, per-task network failure, auth failure and the ready path (line 365)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, IsPendingTaskReady_NetworkCombos_515, TestSize.Level1)
{
    ModelConfig wifi = CreateTestConfig("r6_pending_wifi");
    wifi.network = NetworkType::NETWORK_ONLY_WIFI;
    EXPECT_FALSE(manager_->IsPendingTaskReady(wifi, false));

    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(NetworkType::NETWORK_ONLY_WIFI))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_FALSE(manager_->IsPendingTaskReady(wifi, true));
    EXPECT_TRUE(manager_->IsPendingTaskReady(wifi, true));

    ModelConfig cellular = CreateTestConfig("r6_pending_cellular");
    cellular.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    manager_->authCheckFunc_ = [](const std::string &) { return false; };
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(NetworkType::NETWORK_WIFI_AND_CELLULAR))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_FALSE(manager_->IsPendingTaskReady(cellular, true));
}

/**
 * @tc.name: FlushDownloadAndPendingQueue_MixedReady_516
 * @tc.desc: only the task whose network matches is moved to the download queue (line 349)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, FlushDownloadAndPendingQueue_MixedReady_516, TestSize.Level1)
{
    ModelConfig wifi = CreateTestConfig("r6_flush_wifi");
    wifi.network = NetworkType::NETWORK_ONLY_WIFI;
    ModelConfig cellular = CreateTestConfig("r6_flush_cellular");
    cellular.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    manager_->pendingDownloadQueue_.clear();
    manager_->downloadQueue_.clear();
    manager_->EnqueueTask(manager_->pendingDownloadQueue_, wifi);
    manager_->EnqueueTask(manager_->pendingDownloadQueue_, cellular);
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Invoke([](NetworkType network) {
            return network == NetworkType::NETWORK_WIFI_AND_CELLULAR ?
                static_cast<int32_t>(MMSError::E_OK) : static_cast<int32_t>(MMSError::E_FAULT);
        }));

    manager_->FlushDownloadAndPendingQueue();
    EXPECT_EQ(DequeCount(manager_->downloadQueue_, cellular.modelName), 1u);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, wifi.modelName), 1u);
}

/**
 * @tc.name: ProcessDownloadSuccess_CloudRom_517
 * @tc.desc: a CloudROM success marks INSTALLING and schedules no copy (line 428 false/false)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessDownloadSuccess_CloudRom_517, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r6_success_cloudrom");
    config.updateType = UpdateType::CLOUD_ROM;
    DownloadingTask task;
    task.config = config;
    task.networkTransferActive = true;
    manager_->activeDownloads_[config.modelName] = task;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo &) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo info(config.modelName);
    manager_->ProcessDownloadSuccess(info, config);
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALLING);
    EXPECT_FALSE(manager_->activeDownloads_[config.modelName].networkTransferActive);
}

/**
 * @tc.name: DownloadCallback_CellularAuthLost_518
 * @tc.desc: a DOWNLOADING progress callback for an unauthorized cellular task pauses it (line 567)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_CellularAuthLost_518, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r6_cb_cellular");
    config.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    manager_->activeDownloads_[config.modelName].config = config;
    manager_->authCheckFunc_ = [](const std::string &) { return false; };
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo &) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelUpdateCallbackInfo info;
    info.pluginName = config.modelName;
    info.status = ModelUpgradeStatus::DOWNLOADING;
    info.progress = 10;
    info.currentPluginVersion = TEST_VERSION;
    manager_->DownloadCallback(info);
    EXPECT_EQ(DequeCount(manager_->pendingDownloadQueue_, config.modelName), 1u);
}

/**
 * @tc.name: InstallModel_SignVerifyFailed_519
 * @tc.desc: a plugin signature failure reports INSTALLING/INSTALL_FAILED and flips status to DOWNLOAD_FAILED (749 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, InstallModel_SignVerifyFailed_519, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r6_install_signfail");
    config.downloadPath = R2_BOX + "models/r6_install_signfail/";
    config.packagePath.clear();
    config.updateType = UpdateType::PLUGIN;
    config.hash.clear();
    FileUtils::DeleteDir(config.downloadPath);
    EXPECT_CALL(downloadAdapterMock_, CheckModelInfo(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    // Use WillRepeatedly so a second call can never saturate the expectation.
    EXPECT_CALL(downloadAdapterMock_, VerifyPluginPackage(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    // Single catch-all with wildcard matchers only: a std::string / enum value
    // matcher on this cfi=true target can abort. The status is compared inside
    // the action, captured by value so the singleton expectation cannot dangle.
    auto statusFlipped = std::make_shared<bool>(false);
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Invoke([statusFlipped](const std::string &, const ModelStatus &status) {
            if (status == ModelStatus::DOWNLOAD_FAILED) {
                *statusFlipped = true;
            }
            return static_cast<int32_t>(MMSError::E_OK);
        }));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo &) {
        return static_cast<int32_t>(MMSError::E_OK);
    };

    manager_->InstallModel(config);
    EXPECT_TRUE(*statusFlipped);
    FileUtils::DeleteDir(config.downloadPath);
}

// ---------------------------------------------------------------------------
// Round 7A: hash-verify failure, delete-on-sign-fail success, pending queue
// update, directory-iteration error, HTTPS branches and symlinked zip chmod.
// ---------------------------------------------------------------------------

/**
 * @tc.name: VerifyAndExtractModel_HashNonEmptyFail_520
 * @tc.desc: a non-empty expected hash over a missing zip fails verification (line 775 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, VerifyAndExtractModel_HashNonEmptyFail_520, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r7_hash_fail");
    config.downloadPath = R2_BOX + "models/r7_hash_fail/";
    config.packagePath.clear();
    config.updateType = UpdateType::PLUGIN;
    config.hash = "deadbeefdeadbeefdeadbeefdeadbeef";
    FileUtils::DeleteDir(config.downloadPath);
    EXPECT_CALL(downloadAdapterMock_, CheckModelInfo(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo &) {
        return static_cast<int32_t>(MMSError::E_OK);
    };

    int32_t ret = manager_->VerifyAndExtractModel(config);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));
    FileUtils::DeleteDir(config.downloadPath);
}

/**
 * @tc.name: VerifyAndExtractModel_PluginSignFailDeleteSuccess_521
 * @tc.desc: a real staged zip is deleted after signature verification fails (line 791 false)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, VerifyAndExtractModel_PluginSignFailDeleteSuccess_521, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r7_sign_del");
    config.downloadPath = R2_BOX + "models/r7_sign_del/";
    config.packagePath.clear();
    config.updateType = UpdateType::PLUGIN;
    config.hash.clear();
    FileUtils::DeleteDir(config.downloadPath);
    EXPECT_CALL(downloadAdapterMock_, CheckModelInfo(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, VerifyPluginPackage(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo &) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    ASSERT_TRUE(FileUtils::CreateDirectory(config.downloadPath, 0755));
    const std::string zipPath = manager_->GetZipFile(config);
    { std::ofstream ofs(zipPath, std::ios::out | std::ios::trunc); ofs << "dummy"; }
    ASSERT_TRUE(FileUtils::IsExistPath(zipPath));

    int32_t ret = manager_->VerifyAndExtractModel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_PLUGIN_VERIFY_SIGN_FAILED));
    EXPECT_FALSE(FileUtils::IsExistPath(zipPath));
    FileUtils::DeleteDir(config.downloadPath);
}

/**
 * @tc.name: UpdateDownloadConfig_PendingMatch_522
 * @tc.desc: a config already in the pending queue is refreshed in place (line 495 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, UpdateDownloadConfig_PendingMatch_522, TestSize.Level1)
{
    ModelConfig original = CreateTestConfig("r7_pending_cfg");
    original.modelVersionCode = "v1";
    manager_->activeDownloads_.clear();
    manager_->downloadQueue_.clear();
    manager_->pendingDownloadQueue_.clear();
    manager_->EnqueueTask(manager_->pendingDownloadQueue_, original);

    ModelConfig updated = original;
    updated.modelVersionCode = "v2";
    manager_->UpdateDownloadConfig(updated);
    ASSERT_EQ(manager_->pendingDownloadQueue_.size(), 1u);
    EXPECT_EQ(manager_->pendingDownloadQueue_.front().second.modelVersionCode, "v2");
}

/**
 * @tc.name: CleanupSameMajorOldMinors_DirIterError_523
 * @tc.desc: a regular-file model dir makes directory iteration fail (line 128 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, CleanupSameMajorOldMinors_DirIterError_523, TestSize.Level1)
{
    FileUtils::CreateDirectory(R2_BOX + "models/", 0755);
    const std::string filePath = R2_BOX + "models/r7_cleanup_file";
    FileUtils::DeleteFile(filePath);
    { std::ofstream ofs(filePath, std::ios::out | std::ios::trunc); ofs << "x"; }
    ASSERT_TRUE(FileUtils::IsExistPath(filePath));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillOnce(Invoke([](const std::string &, int32_t, TimerCallback callback) {
            if (callback) {
                callback("r7");
            }
            return static_cast<int32_t>(MMSError::E_OK);
        }));
    manager_->ScheduleOldMinorCleanup(filePath, ParseModelVersion("v1.0.0"));
    EXPECT_TRUE(FileUtils::IsExistPath(filePath));
    FileUtils::DeleteFile(filePath);
}

/**
 * @tc.name: ProcessDownloadSuccess_HttpsTask_524
 * @tc.desc: an HTTPS success drives the InstallModel HTTPS branch on the scheduled task (line 434 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, ProcessDownloadSuccess_HttpsTask_524, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r7_success_https");
    config.updateType = UpdateType::HTTPS;
    config.downloadPath = R2_BOX + "models/r7_success_https/";
    config.packagePath.clear();
    FileUtils::DeleteDir(config.downloadPath);
    DownloadingTask task;
    task.config = config;
    task.networkTransferActive = true;
    manager_->activeDownloads_[config.modelName] = task;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo &) {
        return static_cast<int32_t>(MMSError::E_OK);
    };
    EXPECT_CALL(downloadAdapterMock_, CheckModelInfo(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillOnce(Invoke([](const std::string &, int32_t, TimerCallback callback) {
            if (callback) {
                callback("r7");
            }
            return static_cast<int32_t>(MMSError::E_OK);
        }))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo info(config.modelName);
    manager_->ProcessDownloadSuccess(info, config);
    EXPECT_FALSE(manager_->activeDownloads_[config.modelName].networkTransferActive);
    FileUtils::DeleteDir(config.downloadPath);
}

/**
 * @tc.name: CopySingleModelFromOta_ChmodFailViaSymlink_525
 * @tc.desc: a zip symlink resolving outside the whitelist makes chmod fail (line 1302 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelDownloadManagerMockTest, CopySingleModelFromOta_ChmodFailViaSymlink_525, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("r7_copy_chmod");
    config.downloadPath = R2_BOX + "models/r7_copy_chmod/";
    config.packagePath.clear();
    FileUtils::DeleteDir(config.downloadPath);
    ASSERT_TRUE(FileUtils::CreateDirectory(config.downloadPath, 0755));
    const std::string zipPath = manager_->GetZipFile(config);
    const std::string targetPath = "/data/local/tmp/r7_symlink_target";
    std::remove(targetPath.c_str());
    ASSERT_EQ(symlink(targetPath.c_str(), zipPath.c_str()), 0);

    int32_t ret = manager_->CopySingleModelFromOta(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED));
    std::remove(targetPath.c_str());
    FileUtils::DeleteDir(config.downloadPath);
}

}
}
