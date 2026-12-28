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

#define private public
#include <gtest/gtest.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>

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
using ::testing::Return;
using ::testing::_;
using ::testing::SetArgReferee;
using ::testing::DoAll;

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
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->Resume(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, Resume_DownloadFailed, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    manager_->activeDownloads_.clear();
    
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));

    int32_t ret = manager_->Resume(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));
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
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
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
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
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
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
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
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    // model1 is an active transfer; with free slots model2 launches in parallel.
    manager_->activeDownloads_["model1"] = config1;

    int32_t ret = manager_->Download(config2);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->activeDownloads_.count("model2"), 1);
}

HWTEST_F(ModelDownloadManagerMockTest, ExecuteNextDownload_EmptyQueue, TestSize.Level1)
{
    manager_->activeDownloads_.clear();
    manager_->downloadQueue_.clear();
    manager_->activeDownloads_[TEST_MODEL_NAME] = CreateTestConfig();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };

    EXPECT_TRUE(manager_->downloadQueue_.empty());

    int32_t ret = manager_->ExecuteNextDownload();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, ExecuteNextDownload_ExecuteFail_MoveBackToPending, TestSize.Level1)
{
    manager_->activeDownloads_.clear();
    manager_->downloadQueue_.clear();
    manager_->pendingDownloadQueue_.clear();
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
 
    ModelConfig config = CreateTestConfig("exec_fail_task", true, NetworkType::NETWORK_ONLY_WIFI);
    manager_->downloadQueue_[config.modelName] = config;
 
    // Download fails synchronously inside ExecuteDownloadModel -> DownloadSingleModel.
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_LOCAL_PLUGIN_TASK_NOT_FOUND)));
 
    int32_t ret = manager_->ExecuteNextDownload();
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));
    // Task must not be lost: moved back to the pending queue, download flag reset.
    EXPECT_EQ(manager_->downloadQueue_.count(config.modelName), 0);
    EXPECT_EQ(manager_->pendingDownloadQueue_.count(config.modelName), 1);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, CheckDownloadParam_WifiRequiredButUnavailable, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_ONLY_WIFI);
    
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));

    bool result = manager_->CheckDownloadParam(config);
    EXPECT_FALSE(result);
}

HWTEST_F(ModelDownloadManagerMockTest, CheckDownloadParam_ValidParams, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME, true, NetworkType::NETWORK_ONLY_WIFI);

    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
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
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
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
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->ExecuteDownloadModel(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelDownloadManagerMockTest, RemovePendingDownload_RemoveFromDownloadQueue, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadQueue_[TEST_MODEL_NAME] = config;
    
    manager_->RemovePendingDownload(TEST_MODEL_NAME);
    
    EXPECT_TRUE(manager_->downloadQueue_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, RemovePendingDownload_RemoveFromPendingQueue, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->pendingDownloadQueue_[TEST_MODEL_NAME] = config;
    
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
    manager_->downloadQueue_[TEST_MODEL_NAME] = config;
    manager_->activeDownloads_["other"] = CreateTestConfig("other");
    
    ModelConfig foundConfig;
    int32_t ret = manager_->FindDownloadConfig(TEST_MODEL_NAME, foundConfig);
    
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(foundConfig.modelName, TEST_MODEL_NAME);
}

HWTEST_F(ModelDownloadManagerMockTest, FindDownloadConfig_InPendingQueue, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->pendingDownloadQueue_[TEST_MODEL_NAME] = config;
    manager_->activeDownloads_["other"] = CreateTestConfig("other");
    manager_->downloadQueue_.clear();
    
    ModelConfig foundConfig;
    int32_t ret = manager_->FindDownloadConfig(TEST_MODEL_NAME, foundConfig);
    
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(foundConfig.modelName, TEST_MODEL_NAME);
}

HWTEST_F(ModelDownloadManagerMockTest, FindDownloadConfig_NotFound, TestSize.Level1)
{
    manager_->activeDownloads_["other"] = CreateTestConfig("other");
    manager_->downloadQueue_.clear();
    manager_->pendingDownloadQueue_.clear();
    
    ModelConfig foundConfig;
    int32_t ret = manager_->FindDownloadConfig(TEST_MODEL_NAME, foundConfig);
    
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_TASK_NOT_FOUND));
}

HWTEST_F(ModelDownloadManagerMockTest, FindDownloadConfig_InDownloadModelConfig, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig(TEST_MODEL_NAME);
    manager_->activeDownloads_[config.modelName] = config;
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
    manager_->activeDownloads_[config.modelName] = config;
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
    manager_->downloadQueue_[TEST_MODEL_NAME] = config;
    manager_->activeDownloads_[config.modelName] = config;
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
    manager_->downloadQueue_[TEST_MODEL_NAME] = config;
    manager_->activeDownloads_[config.modelName] = config;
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
    manager_->downloadQueue_[TEST_MODEL_NAME] = config;
    manager_->activeDownloads_[config.modelName] = config;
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
    manager_->downloadQueue_[TEST_MODEL_NAME] = config;
    manager_->activeDownloads_[config.modelName] = config;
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
    manager_->downloadQueue_[TEST_MODEL_NAME] = config;
    manager_->activeDownloads_[config.modelName] = config;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_PAUSE;
    info.progress = 50;
    info.currentPluginVersion = TEST_VERSION;
    
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    
    manager_->DownloadCallback(info);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, DownloadCallback_DownloadCancel, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadQueue_[TEST_MODEL_NAME] = config;
    manager_->activeDownloads_[config.modelName] = config;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    ModelUpdateCallbackInfo info;
    info.pluginName = TEST_MODEL_NAME;
    info.status = ModelUpgradeStatus::DOWNLOAD_CANCEL;
    info.progress = 50;
    info.currentPluginVersion = TEST_VERSION;
    
    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(config), Return(static_cast<int32_t>(MMSError::E_OK))));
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
    manager_->downloadQueue_[TEST_MODEL_NAME] = config;
    manager_->activeDownloads_[config.modelName] = config;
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
    manager_->downloadQueue_[TEST_MODEL_NAME] = config;
    manager_->activeDownloads_[config.modelName] = config;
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
    manager_->downloadQueue_[TEST_MODEL_NAME] = config;
    manager_->activeDownloads_[config.modelName] = config;
    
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
    manager_->downloadQueue_[TEST_MODEL_NAME] = config;
    manager_->activeDownloads_[config.modelName] = config;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(config), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED)));
    
    ModelDownloadInfo modelInfo(TEST_MODEL_NAME, "/data/download", TEST_VERSION,
                                ModelStatus::DOWNLOADING, true, 50);
    
    manager_->ProcessDownloadCancel(modelInfo);
    EXPECT_EQ(manager_->activeDownloads_.count(TEST_MODEL_NAME), 1);
}

HWTEST_F(ModelDownloadManagerMockTest, ProcessDownloadCancel_NotFoundInConfig, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->downloadQueue_[TEST_MODEL_NAME] = config;
    manager_->activeDownloads_[config.modelName] = config;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    
    ModelDownloadInfo modelInfo(TEST_MODEL_NAME, "/data/download", TEST_VERSION,
                                ModelStatus::DOWNLOADING, true, 50);
    
    manager_->ProcessDownloadCancel(modelInfo);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

// A task whose version query ends with NO_UPDATE entered DOWNLOADING in
// LaunchDownloadTask; the status is put back (READY for an installed model,
// UNDOWNLOADED otherwise) and the slot is released. A failed status store
// must not keep the slot, since no transfer owns the model any more.
HWTEST_F(ModelDownloadManagerMockTest, ProcessNoUpdateStatus_InstalledModelRestoredToReady, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = config;

    ModelStatus restoredStatus = ModelStatus::UNKNOWN;
    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(config), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(TEST_MODEL_NAME, _))
        .WillOnce(DoAll(SaveArg<1>(&restoredStatus), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessNoUpdateStatus(TEST_MODEL_NAME);
    EXPECT_EQ(restoredStatus, ModelStatus::READY);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, ProcessNoUpdateStatus_NotInstalledRestoredToUndownloaded, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = config;

    ModelStatus restoredStatus = ModelStatus::UNKNOWN;
    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(TEST_MODEL_NAME, _))
        .WillOnce(DoAll(SaveArg<1>(&restoredStatus), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessNoUpdateStatus(TEST_MODEL_NAME);
    EXPECT_EQ(restoredStatus, ModelStatus::UNDOWNLOADED);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, ProcessNoUpdateStatus_SetStatusFailedReleasesSlot, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = config;

    EXPECT_CALL(*modelConfigMock_, GetInstallModelConfig(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(config), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessNoUpdateStatus(TEST_MODEL_NAME);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, ProcessWifiConnected_FlushPending, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->pendingDownloadQueue_[TEST_MODEL_NAME] = config;
    manager_->activeDownloads_[TEST_MODEL_NAME] = config;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };

    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->ProcessWifiConnected();
    EXPECT_TRUE(manager_->pendingDownloadQueue_.empty());
}

// The network condition keeps governing the automatic path: while the Wi-Fi
// SDK still reports no connection when the Wi-Fi connect event is handled,
// the event alone does not restart a parked Wi-Fi-only task. Only a repeated
// explicit request does once the Wi-Fi is back (see
// EntryJudge_RepeatedDownloadStartsWifiParkedHttpsTask).
HWTEST_F(ModelDownloadManagerMockTest, ProcessWifiConnected_ParkedTaskStaysWhileWifiDown, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->pendingDownloadQueue_[TEST_MODEL_NAME] = config;
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _)).Times(0);

    manager_->ProcessWifiConnected();

    EXPECT_EQ(manager_->pendingDownloadQueue_.count(TEST_MODEL_NAME), 1);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, ProcessWifiDisConnected_NotDownloading, TestSize.Level1)
{
    manager_->activeDownloads_.clear();
    
    manager_->ProcessWifiDisConnected();
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

HWTEST_F(ModelDownloadManagerMockTest, ProcessWifiDisConnected_PauseFailed, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig();
    manager_->activeDownloads_[config.modelName] = config;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    
    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    
    manager_->ProcessWifiDisConnected();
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
    manager_->pendingDownloadQueue_[TEST_MODEL_NAME] = config;
    
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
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

HWTEST_F(ModelDownloadManagerMockTest, ExecuteNextDownload_LaunchesUpToThreeTasks, TestSize.Level1)
{
    constexpr int32_t maxConcurrentTasks = 3;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    for (const std::string &name : {"batch_a", "batch_b", "batch_c", "batch_d"}) {
        manager_->downloadQueue_[name] = CreateTestConfig(name);
    }

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .Times(maxConcurrentTasks)
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->ExecuteNextDownload();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->activeDownloads_.size(), static_cast<size_t>(maxConcurrentTasks));
    EXPECT_EQ(manager_->downloadQueue_.size(), static_cast<size_t>(1));
}

HWTEST_F(ModelDownloadManagerMockTest, Download_SlotsFull_TaskQueued, TestSize.Level1)
{
    constexpr int32_t maxConcurrentTasks = 3;
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    for (const std::string &name : {"slot_a", "slot_b", "slot_c"}) {
        manager_->activeDownloads_[name] = CreateTestConfig(name);
    }

    int32_t ret = manager_->Download(CreateTestConfig("slot_d"));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->activeDownloads_.size(), static_cast<size_t>(maxConcurrentTasks));
    EXPECT_EQ(manager_->activeDownloads_.count("slot_d"), 0);
    EXPECT_EQ(manager_->downloadQueue_.count("slot_d"), 1);
}

// Baseline behaviour (feature macro off): a model submitted again while it is
// downloading is queued once more. With MMS_USE_CONCURRENT_QUEUE the repeated
// request is idempotent, see EntryJudge_RepeatedDownloadOfRunningModel.
#ifndef MMS_USE_CONCURRENT_QUEUE
HWTEST_F(ModelDownloadManagerMockTest, Download_SameModelWhileActive_StaysQueued, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("dup_model");
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    manager_->activeDownloads_["dup_model"] = config;

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .Times(0);

    int32_t ret = manager_->Download(config);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->downloadQueue_.count("dup_model"), 1);
    EXPECT_EQ(manager_->activeDownloads_.count("dup_model"), 1);
}
#endif

HWTEST_F(ModelDownloadManagerMockTest, ProcessWifiDisConnected_PausesAllWifiOnlyTasks, TestSize.Level1)
{
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    manager_->activeDownloads_["wifi_a"] = CreateTestConfig("wifi_a");
    manager_->activeDownloads_["wifi_b"] = CreateTestConfig("wifi_b");
    manager_->activeDownloads_["cellular_c"] =
        CreateTestConfig("cellular_c", true, NetworkType::NETWORK_WIFI_AND_CELLULAR);

    EXPECT_CALL(downloadAdapterMock_, Pause(_))
        .Times(2)
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    EXPECT_NO_FATAL_FAILURE(manager_->ProcessWifiDisConnected());
    EXPECT_EQ(manager_->pendingDownloadQueue_.count("wifi_a"), 1);
    EXPECT_EQ(manager_->pendingDownloadQueue_.count("wifi_b"), 1);
    EXPECT_EQ(manager_->pendingDownloadQueue_.count("cellular_c"), 0);
}

HWTEST_F(ModelDownloadManagerMockTest, ProcessDownloadOver_ReleasesSlotForQueuedTask, TestSize.Level1)
{
    manager_->downloadCallback_ = [](int32_t, ModelDownloadInfo&) { return static_cast<int32_t>(MMSError::E_OK); };
    manager_->activeDownloads_["over_model"] = CreateTestConfig("over_model");
    manager_->downloadQueue_["queued_model"] = CreateTestConfig("queued_model");

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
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

#ifdef MMS_USE_CONCURRENT_QUEUE
namespace {
constexpr int32_t MAX_RUNNING_TASKS = 3;
constexpr int32_t MAX_WAITING_TASKS = 2;

// Fills the running set with MAX_RUNNING_TASKS tasks.
void OccupyRunningSlots(ModelDownloadManager* manager)
{
    for (const std::string& name : { "slot_a", "slot_b", "slot_c" }) {
        manager->activeDownloads_[name] = CreateTestConfig(name);
    }
}

// Accepts MAX_WAITING_TASKS further tasks through the Download entry while
// every running slot is taken, so that they wait in the download queue.
void FillWaitingQueue(ModelDownloadManager* manager)
{
    for (const std::string& name : { "waiting_d", "waiting_e" }) {
        EXPECT_EQ(manager->Download(CreateTestConfig(name)), static_cast<int32_t>(MMSError::E_OK));
    }
    EXPECT_EQ(manager->downloadQueue_.size(), static_cast<size_t>(MAX_WAITING_TASKS));
}

// Restores the auth check function of the singleton when a test leaves scope.
class AuthCheckGuard {
public:
    explicit AuthCheckGuard(const AuthCheckFunc& func)
    {
        ModelDownloadManager::GetInstance().authCheckFunc_ = func;
    }

    ~AuthCheckGuard()
    {
        ModelDownloadManager::GetInstance().authCheckFunc_ = nullptr;
    }
};

// Thread-safe download backend for the concurrency case. Every second launch
// is completed synchronously through its callback, so completions interleave
// with the submissions of the other threads; the other launches stay active.
class InterleavedCallbackAdapter : public IModelDownloadAdapter {
public:
    int32_t Download(const ModelConfig& config, const ModelDownloadCallback& callback) override
    {
        // Progress reported by a launch that completes synchronously.
        constexpr int32_t COMPLETED_PROGRESS = 50;
        bool completeNow = (++launchCount_) % 2 == 1;
        if (!completeNow) {
            return Ok();
        }
        ModelUpdateCallbackInfo info;
        info.pluginName = config.modelName;
        info.status = ModelUpgradeStatus::DOWNLOAD_FAIL;
        info.progress = COMPLETED_PROGRESS;
        ++completedCount_;
        callback(info);
        return Ok();
    }

    int32_t CheckModelInfo(ModelConfig& config, std::vector<ModelVersionInfo>& versions) override
    {
        return Ok();
    }

    int32_t Pause(const ModelConfig& config) override
    {
        return Ok();
    }

    int32_t Cancel(const ModelConfig& config) override
    {
        return Ok();
    }

    int32_t Delete(const ModelConfig& config) override
    {
        return Ok();
    }

    int32_t RegisterAutoUpgrade(const ModelConfig& config) override
    {
        return Ok();
    }

    int32_t Install(const std::vector<ModelConfig>& configs, const std::vector<int32_t>& fds) override
    {
        return Ok();
    }

    int32_t GetUpdateInfo(const ModelConfig& config, ModelDownloadInfo& info) override
    {
        return Ok();
    }

    int32_t RegisterDownloadCallback(const ModelConfig& config, const ModelDownloadCallback& callback) override
    {
        return Ok();
    }

    int32_t LaunchCount() const
    {
        return launchCount_;
    }

    // Launches completed synchronously through the callback.
    int32_t CompletedCount() const
    {
        return completedCount_;
    }

private:
    static int32_t Ok()
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    std::atomic<int32_t> launchCount_{0};
    std::atomic<int32_t> completedCount_{0};
};

// Submits the models threadIndex, threadIndex + threadCount, ... through the
// Download entry and counts the results: accepted with E_OK, rejected with
// E_NO_MORE_TASKS, and anything else as unexpected.
void SubmitModels(ModelDownloadManager* manager, int32_t threadIndex, int32_t threadCount, int32_t modelCount,
                  std::atomic<int32_t>& accepted, std::atomic<int32_t>& rejected,
                  std::atomic<int32_t>& unexpected)
{
    for (int32_t i = threadIndex; i < modelCount; i += threadCount) {
        int32_t ret = manager->Download(CreateTestConfig("concurrent_" + std::to_string(i)));
        if (ret == static_cast<int32_t>(MMSError::E_OK)) {
            ++accepted;
        } else if (ret == static_cast<int32_t>(MMSError::E_NO_MORE_TASKS)) {
            ++rejected;
        } else {
            ++unexpected;
        }
    }
}
}  // namespace

// Full load (3 running + 2 waiting): the request of a sixth, different model
// is rejected synchronously and leaves the tasks and the adapter untouched.
HWTEST_F(ModelDownloadManagerMockTest, EntryJudge_RejectsSixthTaskWhenLoaded, TestSize.Level1)
{
    OccupyRunningSlots(manager_);
    EXPECT_CALL(downloadAdapterMock_, Download(_, _)).Times(0);

    FillWaitingQueue(manager_);
    int32_t ret = manager_->Download(CreateTestConfig("model_f"));

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NO_MORE_TASKS));
    EXPECT_EQ(manager_->activeDownloads_.size(), static_cast<size_t>(MAX_RUNNING_TASKS));
    EXPECT_EQ(manager_->downloadQueue_.size(), static_cast<size_t>(MAX_WAITING_TASKS));
    EXPECT_EQ(manager_->pendingDownloadQueue_.size(), 0);
    EXPECT_EQ(manager_->downloadQueue_.count("model_f"), 0);
    EXPECT_EQ(manager_->pendingDownloadQueue_.count("model_f"), 0);
    EXPECT_EQ(manager_->activeDownloads_.count("model_f"), 0);
}

// The fifth task (3 running + 2 waiting) is still accepted.
HWTEST_F(ModelDownloadManagerMockTest, EntryJudge_AcceptsFifthTask, TestSize.Level1)
{
    OccupyRunningSlots(manager_);
    EXPECT_CALL(downloadAdapterMock_, Download(_, _)).Times(0);

    FillWaitingQueue(manager_);

    EXPECT_EQ(manager_->activeDownloads_.size(), static_cast<size_t>(MAX_RUNNING_TASKS));
    EXPECT_EQ(manager_->downloadQueue_.size(), static_cast<size_t>(MAX_WAITING_TASKS));
}

// The waiting tasks alone are capped at two, even when no task is running.
HWTEST_F(ModelDownloadManagerMockTest, EntryJudge_RejectsWhenWaitingQueueFull, TestSize.Level1)
{
    manager_->pendingDownloadQueue_["pending_a"] = CreateTestConfig("pending_a");
    manager_->pendingDownloadQueue_["pending_b"] = CreateTestConfig("pending_b");
    EXPECT_CALL(downloadAdapterMock_, Download(_, _)).Times(0);

    int32_t ret = manager_->Download(CreateTestConfig("model_c"));

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NO_MORE_TASKS));
    EXPECT_EQ(manager_->activeDownloads_.size(), 0);
    EXPECT_EQ(manager_->downloadQueue_.size(), 0);
    EXPECT_EQ(manager_->pendingDownloadQueue_.size(), static_cast<size_t>(MAX_WAITING_TASKS));
    EXPECT_EQ(manager_->pendingDownloadQueue_.count("model_c"), 0);
}

// A model that is downloading is neither queued a second time nor restarted
// when it is submitted again.
HWTEST_F(ModelDownloadManagerMockTest, EntryJudge_RepeatedDownloadOfRunningModel, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("dup_model");
    manager_->activeDownloads_["dup_model"] = config;
    EXPECT_CALL(downloadAdapterMock_, Download(_, _)).Times(0);

    int32_t ret = manager_->Download(config);

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->activeDownloads_.count("dup_model"), 1);
    EXPECT_EQ(manager_->downloadQueue_.count("dup_model"), 0);
    EXPECT_EQ(manager_->pendingDownloadQueue_.count("dup_model"), 0);
}

// A model that is waiting keeps its single slot when it is submitted again;
// the waiting task only takes the new config.
HWTEST_F(ModelDownloadManagerMockTest, EntryJudge_RepeatedDownloadOfWaitingModelKeepsSlot, TestSize.Level1)
{
    OccupyRunningSlots(manager_);
    EXPECT_CALL(downloadAdapterMock_, Download(_, _)).Times(0);
    ASSERT_EQ(manager_->Download(CreateTestConfig("wait_dup")), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(manager_->downloadQueue_.size(), 1);

    ModelConfig updated = CreateTestConfig("wait_dup");
    updated.modelVersionCode = "22200000002";
    int32_t ret = manager_->Download(updated);

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->downloadQueue_.size(), 1);
    EXPECT_EQ(manager_->pendingDownloadQueue_.count("wait_dup"), 0);
    auto it = manager_->downloadQueue_.find("wait_dup");
    ASSERT_NE(it, manager_->downloadQueue_.end());
    EXPECT_EQ(it->second.modelVersionCode, std::string("22200000002"));
}

// Hands the failure of a running transfer to the manager the way the adapter
// does: as a DOWNLOAD_FAIL status of the named model.
void ReportRouteFailure(ModelDownloadManager* manager, const std::string& modelName)
{
    ModelUpdateCallbackInfo failure;
    failure.pluginName = modelName;
    failure.status = ModelUpgradeStatus::DOWNLOAD_FAIL;
    manager->DownloadCallback(failure);
}

// One of the running downloads fails on its route (the adapter reports
// DOWNLOAD_FAIL): only that task ends, and the client gets the download
// error for it. The other running tasks are neither paused nor canceled. When
// the scheduler runs after the failure, the waiting tasks start in their
// acceptance order, not in the alphabetical order of their names.
HWTEST_F(ModelDownloadManagerMockTest, RouteFailure_OthersContinue_BackfillInAcceptanceOrder, TestSize.Level1)
{
    constexpr int32_t ok = static_cast<int32_t>(MMSError::E_OK);
    OccupyRunningSlots(manager_);
    // Accepted in this order on purpose: "alpha_second" sorts first.
    ASSERT_EQ(manager_->Download(CreateTestConfig("zeta_first")), ok);
    ASSERT_EQ(manager_->Download(CreateTestConfig("alpha_second")), ok);
    ASSERT_EQ(manager_->downloadQueue_.size(), static_cast<size_t>(MAX_WAITING_TASKS));

    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_)).WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _)).WillRepeatedly(Return(ok));
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState()).WillRepeatedly(Return(ok));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _)).WillRepeatedly(Return(ok));
    EXPECT_CALL(downloadAdapterMock_, Pause(_)).Times(0);
    EXPECT_CALL(downloadAdapterMock_, Cancel(_)).Times(0);
    std::vector<std::string> launched;
    EXPECT_CALL(downloadAdapterMock_, Download(_, _))
        .WillRepeatedly([&launched](const ModelConfig& config, const ModelDownloadCallback&) {
            launched.push_back(config.modelName);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    std::vector<int32_t> clientCodes;
    std::vector<ModelStatus> clientStatuses;
    manager_->downloadCallback_ = [&clientCodes, &clientStatuses](int32_t ret, ModelDownloadInfo& info) {
        clientCodes.push_back(ret);
        clientStatuses.push_back(info.GetStatus());
        return static_cast<int32_t>(MMSError::E_OK);
    };

    // The route of slot_b fails: the task ends with the download error, the others keep running.
    ReportRouteFailure(manager_, "slot_b");
    ASSERT_EQ(clientCodes.size(), 1u);
    EXPECT_EQ(clientCodes[0], static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED));
    EXPECT_EQ(clientStatuses[0], ModelStatus::DOWNLOAD_FAILED);
    EXPECT_EQ(manager_->activeDownloads_.count("slot_b"), 0);
    EXPECT_EQ(manager_->activeDownloads_.count("slot_a"), 1);
    EXPECT_EQ(manager_->activeDownloads_.count("slot_c"), 1);
    EXPECT_TRUE(launched.empty()) << "a waiting task starts only when the scheduler runs";

    // The scheduler timer of the ended task fires: the first accepted waiting task takes the free slot.
    EXPECT_EQ(manager_->ExecuteNextDownload(), ok);
    ASSERT_EQ(launched.size(), 1u);
    EXPECT_EQ(launched[0], "zeta_first");
    EXPECT_EQ(manager_->downloadQueue_.size(), 1u);
    EXPECT_EQ(manager_->downloadQueue_.count("alpha_second"), 1);

    // A second route failure frees the next slot for the second accepted task.
    ReportRouteFailure(manager_, "slot_a");
    EXPECT_EQ(manager_->ExecuteNextDownload(), ok);
    ASSERT_EQ(launched.size(), 2u);
    EXPECT_EQ(launched[1], "alpha_second");
    EXPECT_EQ(manager_->downloadQueue_.size(), 0);
    EXPECT_EQ(manager_->activeDownloads_.size(), static_cast<size_t>(MAX_RUNNING_TASKS));
}

// Idempotency is checked before overload: while the quota is used up, a
// repeated request is still accepted with E_OK and changes nothing.
HWTEST_F(ModelDownloadManagerMockTest, EntryJudge_RepeatedRequestWinsOverOverload, TestSize.Level1)
{
    OccupyRunningSlots(manager_);
    EXPECT_CALL(downloadAdapterMock_, Download(_, _)).Times(0);
    FillWaitingQueue(manager_);

    EXPECT_EQ(manager_->Download(CreateTestConfig("slot_a")), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->Download(CreateTestConfig("waiting_d")), static_cast<int32_t>(MMSError::E_OK));

    EXPECT_EQ(manager_->activeDownloads_.size(), static_cast<size_t>(MAX_RUNNING_TASKS));
    EXPECT_EQ(manager_->downloadQueue_.size(), static_cast<size_t>(MAX_WAITING_TASKS));
    EXPECT_EQ(manager_->pendingDownloadQueue_.size(), 0);
}

// A task parked in the pending queue (no cellular auth) keeps its slot, and a
// repeated request starts it once the auth has been granted.
HWTEST_F(ModelDownloadManagerMockTest, EntryJudge_RepeatedDownloadStartsPendingTaskWhenReady, TestSize.Level1)
{
    bool authorized = false;
    AuthCheckGuard authGuard([&authorized](const std::string&) { return authorized; });
    ModelConfig config = CreateTestConfig("cellular_task", true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_)).WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _)).WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState()).WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _)).Times(0);

    // No auth yet: the task is accepted and parked in the pending queue.
    EXPECT_EQ(manager_->Download(config), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(manager_->pendingDownloadQueue_.count("cellular_task"), 1);
    ASSERT_EQ(manager_->activeDownloads_.size(), 0);

    authorized = true;
    EXPECT_CALL(downloadAdapterMock_, Download(_, _)).WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_EQ(manager_->Download(config), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->pendingDownloadQueue_.size(), 0);
    EXPECT_EQ(manager_->downloadQueue_.size(), 0);
    EXPECT_EQ(manager_->activeDownloads_.count("cellular_task"), 1);
}

// A HTTPS task parked in the pending queue by a Wi-Fi loss is started again by
// a repeated request once the Wi-Fi is back. A repeated request is an explicit
// one: its network condition is that of a newly accepted request
// (IsNetworkReady; every download needs a real Wi-Fi connection).
HWTEST_F(ModelDownloadManagerMockTest, EntryJudge_RepeatedDownloadStartsWifiParkedHttpsTask, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("parked_https", true, NetworkType::NETWORK_ONLY_WIFI);
    config.updateType = UpdateType::HTTPS;
    manager_->pendingDownloadQueue_["parked_https"] = config;
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_)).WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _)).WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    // The CommonUtils mock reports a Wi-Fi connection.
    EXPECT_CALL(*commonUtilsMock_, IsWifiConnected()).WillRepeatedly(Return(true));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _)).WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    EXPECT_EQ(manager_->Resume(config), static_cast<int32_t>(MMSError::E_OK));

    EXPECT_EQ(manager_->activeDownloads_.count("parked_https"), 1);
    EXPECT_EQ(manager_->pendingDownloadQueue_.count("parked_https"), 0);
    EXPECT_EQ(manager_->downloadQueue_.count("parked_https"), 0);
}

// The network condition of the repeated request is still required: while it
// is not met, the parked task is neither moved nor launched and its status is
// not touched, so the request stays idempotent (E_OK, no new slot).
HWTEST_F(ModelDownloadManagerMockTest, EntryJudge_RepeatedDownloadKeepsTaskParkedWhileNetworkMissing, TestSize.Level1)
{
    // A Wi-Fi-only task of a non-HTTPS type: its network condition is
    // CheckWlanState itself.
    ModelConfig config = CreateTestConfig("parked_plugin", true, NetworkType::NETWORK_ONLY_WIFI);
    config.updateType = UpdateType::PLUGIN;
    manager_->pendingDownloadQueue_["parked_plugin"] = config;
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_)).WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _)).Times(0);
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _)).Times(0);

    EXPECT_EQ(manager_->Download(config), static_cast<int32_t>(MMSError::E_OK));

    EXPECT_EQ(manager_->pendingDownloadQueue_.count("parked_plugin"), 1);
    EXPECT_EQ(manager_->downloadQueue_.count("parked_plugin"), 0);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
}

// The network condition of the repeated request is also required for a HTTPS
// task, whose condition is the Wi-Fi connection itself: while the Wi-Fi is
// not connected the parked task stays parked and its status is not touched.
// This is the state the device acceptance case cannot produce (the Wi-Fi
// service keeps reporting a connection while only the Wi-Fi event is
// simulated), so it is pinned here.
HWTEST_F(ModelDownloadManagerMockTest, EntryJudge_RepeatedDownloadKeepsHttpsTaskParkedWhileWifiDown, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("parked_https_down", true, NetworkType::NETWORK_ONLY_WIFI);
    config.updateType = UpdateType::HTTPS;
    manager_->pendingDownloadQueue_["parked_https_down"] = config;
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_)).WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _)).Times(0);
    EXPECT_CALL(*commonUtilsMock_, IsWifiConnected()).WillRepeatedly(Return(false));
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _)).Times(0);

    EXPECT_EQ(manager_->Resume(config), static_cast<int32_t>(MMSError::E_OK));

    EXPECT_EQ(manager_->pendingDownloadQueue_.count("parked_https_down"), 1);
    EXPECT_EQ(manager_->downloadQueue_.count("parked_https_down"), 0);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
    // The Wi-Fi default of the singleton mock is restored for the tests that follow.
    (void)Mock::VerifyAndClearExpectations(commonUtilsMock_);
}

// Concurrent submissions keep the task limits: at most 3 tasks run, at most 2
// wait, every model is in at most one container and nothing is lost.
HWTEST_F(ModelDownloadManagerMockTest, EntryJudge_ConcurrentSubmissionsKeepTaskLimits, TestSize.Level1)
{
    InterleavedCallbackAdapter adapter;
    manager_->SetDownloadExtend(&adapter);
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_)).WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _)).WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState()).WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _)).WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    constexpr int32_t submitThreadCount = 3;
    constexpr int32_t modelCount = 9;
    std::atomic<int32_t> accepted(0);
    std::atomic<int32_t> rejected(0);
    std::atomic<int32_t> unexpected(0);
    std::vector<std::thread> threads;

    for (int32_t t = 0; t < submitThreadCount; ++t) {
        threads.emplace_back([this, t, &accepted, &rejected, &unexpected]() {
            SubmitModels(manager_, t, submitThreadCount, modelCount, accepted, rejected, unexpected);
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }

    size_t waiting = manager_->downloadQueue_.size() + manager_->pendingDownloadQueue_.size();
    int32_t acceptedCount = accepted.load();
    int32_t rejectedCount = rejected.load();
    int32_t completedCount = adapter.CompletedCount();
    EXPECT_EQ(unexpected.load(), 0);
    EXPECT_EQ(acceptedCount + rejectedCount, modelCount);
    // The first five submissions always fit into the quota; later ones are
    // accepted only while a slot of the running set or of the waiting queue
    // is free. Every second launch completes synchronously and frees its
    // slot, so the accepted count may grow beyond five, up to all nine.
    EXPECT_GE(acceptedCount, MAX_RUNNING_TASKS + MAX_WAITING_TASKS);
    EXPECT_LE(acceptedCount, modelCount);
    EXPECT_LE(manager_->activeDownloads_.size(), static_cast<size_t>(MAX_RUNNING_TASKS));
    EXPECT_LE(waiting, static_cast<size_t>(MAX_WAITING_TASKS));
    // Conservation: every accepted task is exactly one of running, waiting or
    // completed, so none is lost or duplicated.
    EXPECT_EQ(manager_->activeDownloads_.size() + waiting, static_cast<size_t>(acceptedCount - completedCount));
    // Every accepted task was launched once, except the ones still waiting.
    EXPECT_EQ(adapter.LaunchCount(), acceptedCount - static_cast<int32_t>(waiting));
    for (int32_t i = 0; i < modelCount; ++i) {
        std::string name = "concurrent_" + std::to_string(i);
        size_t locations = manager_->activeDownloads_.count(name) + manager_->downloadQueue_.count(name) +
            manager_->pendingDownloadQueue_.count(name);
        EXPECT_LE(locations, 1u);
    }
    manager_->SetDownloadExtend(&downloadAdapterMock_);
}

// A HTTPS task that also allows the cellular network is still subject to the
// launch gate of every HTTPS download: a real Wi-Fi connection. The pending
// queue applies the same condition, so a repeated request received while the
// Wi-Fi is down leaves the task parked with its status and its acceptance
// order number unchanged. Evaluated by the cellular auth alone, the task was
// moved to the download queue, set DOWNLOADING, rejected by the launch gate
// and put back as UNDOWNLOADED without any callback.
HWTEST_F(ModelDownloadManagerMockTest, EntryJudge_CellularHttpsTaskStaysParkedWhileWifiDown, TestSize.Level1)
{
    bool authorized = true;
    AuthCheckGuard authGuard([&authorized](const std::string&) { return authorized; });
    ModelConfig config = CreateTestConfig("parked_cellular_https", true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    config.updateType = UpdateType::HTTPS;
    manager_->pendingDownloadQueue_["parked_cellular_https"] = config;
    uint64_t seq = manager_->pendingDownloadQueue_.tasks_.begin()->first;
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_)).WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _)).Times(0);
    EXPECT_CALL(*commonUtilsMock_, IsWifiConnected()).WillRepeatedly(Return(false));
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _)).Times(0);

    EXPECT_EQ(manager_->Resume(config), static_cast<int32_t>(MMSError::E_OK));

    EXPECT_EQ(manager_->pendingDownloadQueue_.count("parked_cellular_https"), 1);
    EXPECT_EQ(manager_->pendingDownloadQueue_.tasks_.begin()->first, seq);
    EXPECT_EQ(manager_->downloadQueue_.count("parked_cellular_https"), 0);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
    (void)Mock::VerifyAndClearExpectations(commonUtilsMock_);
}

// The automatic evaluation of the pending queue (here on a user switch, with
// the cellular auth granted) applies the same condition: while the Wi-Fi is
// down, a parked HTTPS task that also allows the cellular network is neither
// moved nor launched and its status is not touched.
HWTEST_F(ModelDownloadManagerMockTest, PendingQueue_CellularHttpsTaskStaysParkedWhileWifiDown, TestSize.Level1)
{
    bool authorized = true;
    AuthCheckGuard authGuard([&authorized](const std::string&) { return authorized; });
    ModelConfig config = CreateTestConfig("pending_cellular_https", true, NetworkType::NETWORK_WIFI_AND_CELLULAR);
    config.updateType = UpdateType::HTTPS;
    manager_->pendingDownloadQueue_["pending_cellular_https"] = config;
    uint64_t seq = manager_->pendingDownloadQueue_.tasks_.begin()->first;
    EXPECT_CALL(*modelStatusMock_, GetModelStatus(_)).WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*modelStatusMock_, SetModelStatus(_, _)).Times(0);
    EXPECT_CALL(*commonUtilsMock_, IsWifiConnected()).WillRepeatedly(Return(false));
    EXPECT_CALL(*commonUtilsMock_, CheckWlanState())
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(downloadAdapterMock_, Download(_, _)).Times(0);

    manager_->ProcessUserSwitched();

    EXPECT_EQ(manager_->pendingDownloadQueue_.count("pending_cellular_https"), 1);
    EXPECT_EQ(manager_->pendingDownloadQueue_.tasks_.begin()->first, seq);
    EXPECT_EQ(manager_->downloadQueue_.count("pending_cellular_https"), 0);
    EXPECT_TRUE(manager_->activeDownloads_.empty());
    (void)Mock::VerifyAndClearExpectations(commonUtilsMock_);
}
#endif  // MMS_USE_CONCURRENT_QUEUE

// ---- integrity gate (decision D-4) ------------------------------------------
//
// The manager verifies the package of every adapter type but HTTPS itself (a
// HTTPS package has been verified by the adapter against the checksum of its
// cloud descriptor). When the adapter provides no checksum there is nothing
// to verify against: the package is not installed. The install directory of
// these cases is the model directory of the service box (present on the
// device), so the directory step succeeds and the gate is reached.

// The adapter answers the model-info query but leaves the checksum empty.
HWTEST_F(ModelDownloadManagerMockTest, VerifyAndExtractModel_AdapterGivesNoChecksum_NotInstalled, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("gate_empty_checksum");
    config.updateType = UpdateType::PLUGIN;
    config.downloadPath = "/data/service/el1/public/dcas_service/models/";
    ASSERT_TRUE(FileUtils::CreateDirectory(config.downloadPath, 0755))
        << "precondition: model directory of the service box";
    std::vector<ModelVersionInfo> noInfo;
    EXPECT_CALL(downloadAdapterMock_, CheckModelInfo(_, _))
        .WillOnce(DoAll(SetArgReferee<1>(noInfo), Return(static_cast<int32_t>(MMSError::E_OK))));

    int32_t ret = manager_->VerifyAndExtractModel(config);

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_MODEL_VERIFY_FAILED));
}

// The adapter cannot report the model info at all.
HWTEST_F(ModelDownloadManagerMockTest, VerifyAndExtractModel_AdapterInfoFailed_NotInstalled, TestSize.Level1)
{
    ModelConfig config = CreateTestConfig("gate_info_failed");
    config.updateType = UpdateType::PLUGIN;
    config.downloadPath = "/data/service/el1/public/dcas_service/models/";
    ASSERT_TRUE(FileUtils::CreateDirectory(config.downloadPath, 0755))
        << "precondition: model directory of the service box";
    EXPECT_CALL(downloadAdapterMock_, CheckModelInfo(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));

    int32_t ret = manager_->VerifyAndExtractModel(config);

    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_MODEL_VERIFY_FAILED));
}

}
}
