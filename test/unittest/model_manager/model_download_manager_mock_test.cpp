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
#include <memory>

#include "mms_error_code.h"
#include "mms_ffrt.h"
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

}
}
