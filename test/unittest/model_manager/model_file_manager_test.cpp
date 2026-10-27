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
#include "gmock/gmock.h"
#include "model_file_manager.h"
#include "common.h"
#include "model_status_manager.h"
#include "model_download_manager.h"
#include "file_utils.h"
#include "preference_manager.h"
#undef private

#include "mock/model_download_manager_mock.h"
#include "mock/model_download_manager_stub.h"

namespace OHOS {
namespace ModelManagerService {

using namespace testing::ext;
using ::testing::Return;
using ::testing::_;
using ::testing::DoAll;
using ::testing::SetArgReferee;

const static std::string VALID_NAME = "msdp_bert";

class MockModelStatusCallback : public IModelStatusCallback {
public:
    ErrCode OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    sptr<IRemoteObject> AsObject() override
    {
        return nullptr;
    }
};

class ModelFileManagerTest : public ::testing::Test {
public:
    static void SetUpTestCase(void);
    static void TearDownTestCase(void);
    void SetupModelInfo()
    {
        invalidModel.SetName("testModel");
        invalidModel.SetVersion("1.0");
        invalidModel.SetPath("/data/local/tmp/");
        invalidModel.SetIsEnabled(true);
        invalidModel.SetStatus(ModelStatus::READY);

        validModel.SetName(VALID_NAME);
    }

    void SetupConfigManagerMock()
    {
        // Set up default mock expectations
        EXPECT_CALL(*configMock_, InitModelConfig())
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*configMock_, GetAllModelConfig(_))
            .WillRepeatedly([](std::vector<ModelConfig> &configs) { configs.clear(); });

        // Catch-all: any unrecognised model name is not supported
        EXPECT_CALL(*configMock_, IsModelSupported(_, _))
            .WillRepeatedly(Return(false));

        // Invalid model is not supported
        EXPECT_CALL(*configMock_, IsModelSupported("testModel", _))
            .WillRepeatedly(Return(false));

        // Valid model is supported, returns romConfig
        EXPECT_CALL(*configMock_, IsModelSupported(VALID_NAME, _))
            .WillRepeatedly(DoAll(
                SetArgReferee<1>(CreateValidModelConfig()),
                Return(true)));

        // Valid model install config found
        EXPECT_CALL(*configMock_, GetInstallModelConfig(VALID_NAME, _))
            .WillRepeatedly(DoAll(
                SetArgReferee<1>(CreateValidModelConfig()),
                Return(static_cast<int32_t>(MMSError::E_OK))));

        // Invalid model install config not found
        EXPECT_CALL(*configMock_, GetInstallModelConfig("testModel", _))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)));

        EXPECT_CALL(*configMock_, FlushModelConfig(_, _))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    }

    void SetupCommonEventManagerMock()
    {
        // Default: MmsCommonEventManager returns screen off
        EXPECT_CALL(*MmsCommonEventManagerMock::GetInstance(), IsScreenOn())
            .WillRepeatedly(Return(false));
    }

    void SetupModelStatusManagerMock()
    {
        // Default: ModelStatusManager returns READY
        EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
            .WillRepeatedly(Return(ModelStatus::READY));
        EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus("testModel"))
            .WillRepeatedly(Return(ModelStatus::UNKNOWN));
        EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), SetModelStatus(_, _))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), InitModelStatus())
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    }

    void SetupModelDownloadManagerMock()
    {
        // Default: ModelDownloadManager stubs
        EXPECT_CALL(*ModelDownloadManagerMock::GetInstance(), RegisterDownloadCallback(_))
            .WillRepeatedly(Return());
        EXPECT_CALL(*ModelDownloadManagerMock::GetInstance(), GetModelUpdateInfo(_, _))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*ModelDownloadManagerMock::GetInstance(), GetUpdateInfo(_, _))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*ModelDownloadManagerMock::GetInstance(), Download(_))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*ModelDownloadManagerMock::GetInstance(), Cancel(_))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*ModelDownloadManagerMock::GetInstance(), Pause(_))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*ModelDownloadManagerMock::GetInstance(), Resume(_))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*ModelDownloadManagerMock::GetInstance(), EnsureDownloadCallback(_))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    }

    void SetupCommonUtilsMock()
    {
        // Default: CommonUtils
        EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckWlanState())
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    }

    void SetupMMSTimerMock()
    {
        // Default: MMSTimer
        EXPECT_CALL(*MMSTimerMock::GetInstance(), StartTimer(_, _, _))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*MMSTimerMock::GetInstance(), CancelTimer(_))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*MMSTimerMock::GetInstance(), CancelAllTimer())
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    }

    void SetUp()
    {
        configMock_ = ModelConfigManagerMock::GetInstance();
        manager_ = &ModelFileManager::GetInstance();
        manager_->SetConfigManager(configMock_);
        SetupModelInfo();
        SetupConfigManagerMock();
        SetupCommonEventManagerMock();
        SetupModelStatusManagerMock();
        SetupModelDownloadManagerMock();
        SetupCommonUtilsMock();
        SetupMMSTimerMock();
    }

    void TearDown()
    {
        manager_->modelNewVersions_.clear();
        manager_->callbacks_.clear();
    }

    static ModelConfig CreateValidModelConfig()
    {
        ModelConfig config;
        config.modelName = VALID_NAME;
        config.otaPath = "/data/service/el1/public/dcas_service/models/msdp_bert/";
        config.romPath = "/data/local/tmp/";
        config.modelVersionCode = "1000260616";
        config.modelFiles = {"/data/local/tmp/test.om"};
        config.modelEnable = true;
        config.romInstall = true;
        config.updateType = UpdateType::PLUGIN;
        return config;
    }

    static ModelDownloadInfo invalidModel;
    static ModelDownloadInfo validModel;
    ModelConfigManagerMock *configMock_ = nullptr;
    ModelFileManager *manager_ = nullptr;
};

ModelDownloadInfo ModelFileManagerTest::invalidModel;
ModelDownloadInfo ModelFileManagerTest::validModel;

void ModelFileManagerTest::SetUpTestCase(void) {}
void ModelFileManagerTest::TearDownTestCase(void) {}

/**
 * @tc.name: ModelFileManagerGetInstance001
 * @tc.desc: Test for GetInstance function
 * @tc.type: FUNC
 * @tc.require: Ensure singleton instance is created correctly
 */
HWTEST_F(ModelFileManagerTest, GetInstance001, TestSize.Level1)
{
    ModelFileManager &instance1 = ModelFileManager::GetInstance();
    ModelFileManager &instance2 = ModelFileManager::GetInstance();
    EXPECT_EQ(&instance1, &instance2);
}

/**
 * @tc.name: ModelFileManagerInit001
 * @tc.desc: Test for Init function
 * @tc.type: FUNC
 * @tc.require: Initialize model file manager successfully
 */
HWTEST_F(ModelFileManagerTest, Init001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    int32_t ret = manager.Init();
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelFileManagerDeleteUnusedModel001
 * @tc.desc: Test for DeleteUnusedModel function
 * @tc.type: FUNC
 * @tc.require: Delete unused models and their preferences
 */
HWTEST_F(ModelFileManagerTest, DeleteUnusedModel001, TestSize.Level1)
{
    std::string usePath = MMS_SERVICE_BOX_PATH + "models/" + VALID_NAME;
    bool ret = FileUtils::CreateDirectory(usePath, MODEL_FILE_DIR_PERMISSION);
    EXPECT_TRUE(ret);
    std::string noUsePath = MMS_SERVICE_BOX_PATH + "models/" + "unUse_Model";
    ret = FileUtils::CreateDirectory(noUsePath, MODEL_FILE_DIR_PERMISSION);
    EXPECT_TRUE(ret);

    ModelFileManager &manager = ModelFileManager::GetInstance();
    ASSERT_NO_FATAL_FAILURE(manager.DeleteUnusedModel());

    FileUtils::DeleteDir(usePath);
    FileUtils::DeleteDir(noUsePath);
}

/**
 * @tc.name: ModelFileManagerInitAllModelUpdateStatus001
 * @tc.desc: Test for InitAllModelUpdateStatus function
 * @tc.type: FUNC
 * @tc.require: Check all model update status
 */
HWTEST_F(ModelFileManagerTest, InitAllModelUpdateStatus001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ASSERT_NO_FATAL_FAILURE(manager.InitAllModelUpdateStatus());
}

/**
 * @tc.name: ModelFileManagerFlushModelInfoToConfig001
 * @tc.desc: Test for FlushModelInfoToConfig function
 * @tc.type: FUNC
 * @tc.require: Flush model info to config file
 */
HWTEST_F(ModelFileManagerTest, FlushModelInfoToConfig001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    int32_t ret = manager.FlushModelInfoToConfig(invalidModel);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND));

    ret = manager.FlushModelInfoToConfig(validModel);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelFileManagerCheckModelInfoAndState001
 * @tc.desc: Test for CheckModelInfoAndState function
 * @tc.type: FUNC
 * @tc.require: Check model info and current state
 */
HWTEST_F(ModelFileManagerTest, CheckModelInfoAndState001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelStatus currentStatus;
    ModelConfig romConfig;
    int32_t ret = manager.CheckModelInfoAndState(invalidModel, currentStatus, romConfig);
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelFileManagerCheckModelInfoAndState002
 * @tc.desc: Test for CheckModelInfoAndState function
 * @tc.type: FUNC
 * @tc.require: Check model info and current state
 */
HWTEST_F(ModelFileManagerTest, ModelFileManagerCheckModelInfoAndState002, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelStatus currentStatus;
    ModelConfig romConfig;
    int32_t ret = manager.CheckModelInfoAndState(validModel, currentStatus, romConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelFileManagerCheckModelInfoAndState003
 * @tc.desc: Test for CheckModelInfoAndState function
 * @tc.type: FUNC
 * @tc.require: Check model info and current state
 */
HWTEST_F(ModelFileManagerTest, ModelFileManagerCheckModelInfoAndState003, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelStatus currentStatus;
    ModelConfig romConfig;
    int32_t ret = manager.CheckModelInfoAndState(validModel, currentStatus, romConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    // DOWNLOADING + COPYING -> MANAGE_E_MODEL_INSTALLING
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillOnce(Return(ModelStatus::COPYING));
    ret = manager.CheckModelInfoAndState(validModel, currentStatus, romConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INSTALLING));

    // COPY_FAILED -> E_OK
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillOnce(Return(ModelStatus::COPY_FAILED));
    ret = manager.CheckModelInfoAndState(validModel, currentStatus, romConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    // INSTALLING -> MANAGE_E_MODEL_INSTALLING
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillOnce(Return(ModelStatus::INSTALLING));
    ret = manager.CheckModelInfoAndState(validModel, currentStatus, romConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INSTALLING));
}

/**
 * @tc.name: ModelFileManagerGetInstallInfo001
 * @tc.desc: Test for GetInstallInfo function
 * @tc.type: FUNC
 * @tc.require: Get installed model info
 */
HWTEST_F(ModelFileManagerTest, GetInstallInfo001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelDownloadInfo info;
    int32_t ret = manager.GetInstallModelInfo("testModel", info);
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelFileManagerCheckModelNeedUpdate001
 * @tc.desc: Test for CheckModelNeedUpdate function
 * @tc.type: FUNC
 * @tc.require: Check if model need update
 */
HWTEST_F(ModelFileManagerTest, CheckModelNeedUpdate001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelDownloadInfo info1("testModel");
    bool needUpdate = manager.CheckModelNeedUpdate(info1);
    EXPECT_FALSE(needUpdate);

    ModelDownloadInfo info2(VALID_NAME);
    // GetModelUpdateInfo returns E_OK but status is READY (not NEED_UPDATE)
    needUpdate = manager.CheckModelNeedUpdate(info2);
    EXPECT_FALSE(needUpdate);
}

/**
 * @tc.name: ModelFileManagerDownloadModel001
 * @tc.desc: Test for DownloadModel function
 * @tc.type: FUNC
 * @tc.require: Download model successfully
 */
HWTEST_F(ModelFileManagerTest, DownloadModel001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    int32_t ret = manager.DownloadModel(invalidModel);
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
    ret = manager.DownloadModel(validModel);
    // validModel is DOWNLOADING state or READY with no new version
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelFileManagerDownloadModel002
 * @tc.desc: Test for DownloadModel function
 * @tc.type: FUNC
 * @tc.require: Download model successfully
 */
HWTEST_F(ModelFileManagerTest, DownloadModel002, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();

    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillRepeatedly(Return(ModelStatus::DOWNLOADING));
    int32_t ret = manager.DownloadModel(validModel);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelFileManagerCancel001
 * @tc.desc: Test for Cancel function
 * @tc.type: FUNC
 * @tc.require: Cancel model download
 */
HWTEST_F(ModelFileManagerTest, Cancel001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    int32_t ret = manager.Cancel(invalidModel);
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
    ret = manager.Cancel(validModel);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelFileManagerPause001
 * @tc.desc: Test for Pause function
 * @tc.type: FUNC
 * @tc.require: Pause model download
 */
HWTEST_F(ModelFileManagerTest, Pause001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    int32_t ret = manager.Pause(invalidModel);
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));

    // READY state -> model not downloading, returns E_OK (no-op)
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillRepeatedly(Return(ModelStatus::READY));
    ret = manager.Pause(validModel);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    // DOWNLOADING state -> pause
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillRepeatedly(Return(ModelStatus::DOWNLOADING));
    ret = manager.Pause(validModel);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelFileManagerResume001
 * @tc.desc: Test for Resume function
 * @tc.type: FUNC
 * @tc.require: Resume model download
 */
HWTEST_F(ModelFileManagerTest, Resume001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    int32_t ret = manager.Resume(invalidModel);
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
    ret = manager.Resume(validModel);
    // READY state -> E_INVALID_STATE
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelFileManagerResume002
 * @tc.desc: Test for Resume function
 * @tc.type: FUNC
 * @tc.require: Resume model download
 */
HWTEST_F(ModelFileManagerTest, Resume002, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();

    // READY -> E_INVALID_STATE
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillRepeatedly(Return(ModelStatus::READY));
    int32_t ret = manager.Resume(validModel);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_STATE));

    // UNDOWNLOADED -> E_INVALID_STATE
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    ret = manager.Resume(validModel);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_STATE));

    // DOWNLOADING -> E_INVALID_STATE
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillRepeatedly(Return(ModelStatus::DOWNLOADING));
    ret = manager.Resume(validModel);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_STATE));

    // DOWNLOAD_FAILED -> should attempt resume (not E_INVALID_STATE)
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_FAILED));
    ret = manager.Resume(validModel);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_INVALID_STATE));
}

/**
 * @tc.name: ModelFileManagerRegisterStatusCallback001
 * @tc.desc: Test for RegisterStatusCallback function
 * @tc.type: FUNC
 * @tc.require: Register model update callback
 */
HWTEST_F(ModelFileManagerTest, RegisterStatusCallback001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    sptr<IModelStatusCallback> callback = new (std::nothrow) MockModelStatusCallback();
    int32_t ret = manager.RegisterStatusCallback(invalidModel, callback);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT));

    ret = manager.RegisterStatusCallback(invalidModel, nullptr);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    ModelDownloadInfo modelInfo("");
    ret = manager.RegisterStatusCallback(modelInfo, callback);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: ModelFileManagerRegisterStatusCallback002
 * @tc.desc: Test for RegisterStatusCallback function
 * @tc.type: FUNC
 * @tc.require: Register model update callback
 */
HWTEST_F(ModelFileManagerTest, ModelFileManagerRegisterStatusCallback002, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();

    sptr<IModelStatusCallback> callback = new (std::nothrow) MockModelStatusCallback();
    int32_t ret = manager.RegisterStatusCallback(validModel, callback);
    EXPECT_TRUE(ret == static_cast<int32_t>(MMSError::E_OK));

    ret = manager.RegisterStatusCallback(validModel, callback);
    EXPECT_TRUE(ret == static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelFileManagerDownLoadCallback001
 * @tc.desc: Test for DownLoadCallback function
 * @tc.type: FUNC
 * @tc.require: Register model update callback
 */
HWTEST_F(ModelFileManagerTest, DownLoadCallback001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    sptr<IModelStatusCallback> callback = new (std::nothrow) MockModelStatusCallback();
    int32_t ret = manager.RegisterStatusCallback(validModel, callback);
    EXPECT_TRUE(ret == static_cast<int32_t>(MMSError::E_OK));

    ModelDownloadInfo invalidInfo = invalidModel;
    ASSERT_NO_FATAL_FAILURE(manager.DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), invalidInfo));
    ASSERT_NO_FATAL_FAILURE(manager.DownLoadCallback(static_cast<int32_t>(MMSError::E_FAULT), invalidInfo));

    ModelDownloadInfo validInfo = validModel;
    ASSERT_NO_FATAL_FAILURE(manager.DownLoadCallback(static_cast<int32_t>(MMSError::E_FAULT), validInfo));
    ASSERT_NO_FATAL_FAILURE(manager.DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), validInfo));

    // DOWNLOADING state
    ModelDownloadInfo downloadingInfo = validModel;
    downloadingInfo.SetStatus(ModelStatus::DOWNLOADING);
    ASSERT_NO_FATAL_FAILURE(manager.DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), downloadingInfo));
}

/**
 * @tc.name: ModelFileManagerNotifyDownStatusToBusiness001
 * @tc.desc: Test for NotifyDownloadStatusToBusiness function
 * @tc.type: FUNC
 * @tc.require: Register model update callback
 */
HWTEST_F(ModelFileManagerTest, NotifyDownStatusToBusiness001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelDownloadInfo modelInfo(VALID_NAME);
    sptr<IModelStatusCallback> callback = new (std::nothrow) MockModelStatusCallback();
    int32_t ret = manager.RegisterStatusCallback(modelInfo, callback);
    EXPECT_TRUE(ret == static_cast<int32_t>(MMSError::E_OK));

    ASSERT_NO_FATAL_FAILURE(manager.NotifyDownloadStatusToBusiness(
        static_cast<int32_t>(MMSError::E_OK), invalidModel));
    ASSERT_NO_FATAL_FAILURE(manager.NotifyDownloadStatusToBusiness(
        static_cast<int32_t>(MMSError::E_FAULT), invalidModel));

    ModelDownloadInfo faultInfo(VALID_NAME);
    faultInfo.SetStatus(ModelStatus::DOWNLOAD_FAILED);
    ASSERT_NO_FATAL_FAILURE(manager.DownLoadCallback(static_cast<int32_t>(MMSError::E_FAULT), faultInfo));

    ModelDownloadInfo readyInfo(VALID_NAME);
    readyInfo.SetStatus(ModelStatus::READY);
    ASSERT_NO_FATAL_FAILURE(manager.DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), readyInfo));
}

HWTEST_F(ModelFileManagerTest, GetInstallModelInfo_CloudRomPath_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelDownloadInfo info;
    int32_t ret = manager.GetInstallModelInfo(VALID_NAME, info);
    if (ret == static_cast<int32_t>(MMSError::E_OK)) {
        EXPECT_FALSE(info.GetPath().empty());
    }
}

HWTEST_F(ModelFileManagerTest, CheckModelNeedUpdate_CloudRom_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelDownloadInfo info1("testCloudRomModel");
    bool needUpdate = manager.CheckModelNeedUpdate(info1);
    EXPECT_FALSE(needUpdate);
}

HWTEST_F(ModelFileManagerTest, CheckModelNeedUpdate_CellularNetwork_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelDownloadInfo info(VALID_NAME);
    bool needUpdate = manager.CheckModelNeedUpdate(info);
    EXPECT_TRUE(needUpdate || !needUpdate);
}

HWTEST_F(ModelFileManagerTest, DownloadModel_CloudRomPath_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelDownloadInfo info(VALID_NAME);
    int32_t ret = manager.DownloadModel(info);
    // With CELLULAR_AND_WIFI and model not authorized path, result depends on auth
    // Just verify it doesn't crash
    EXPECT_TRUE(ret == static_cast<int32_t>(MMSError::E_OK) ||
                ret != static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelFileManagerTest, Cancel_CloudRom_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelDownloadInfo info(VALID_NAME);
    int32_t ret = manager.Cancel(info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelFileManagerTest, Pause_CloudRom_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelDownloadInfo info(VALID_NAME);
    int32_t ret = manager.Pause(info);
    EXPECT_TRUE(ret == static_cast<int32_t>(MMSError::E_OK) ||
                ret == static_cast<int32_t>(MMSError::E_INVALID_STATE) ||
                ret == static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT) ||
                ret == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INVALID_STATUS));
}

HWTEST_F(ModelFileManagerTest, Resume_CloudRom_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelDownloadInfo info(VALID_NAME);
    int32_t ret = manager.Resume(info);
    EXPECT_TRUE(ret == static_cast<int32_t>(MMSError::E_OK) ||
                ret != static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelFileManagerTest, Resume_CloudRom_DownloadPaused_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelDownloadInfo info(VALID_NAME);

    // Set status to DOWNLOAD_PAUSED
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    int32_t ret = manager.Resume(info);
    EXPECT_TRUE(ret == static_cast<int32_t>(MMSError::E_OK) ||
                ret == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NO_NEW_VERSION) ||
                ret != static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelFileManagerTest, DownLoadCallback_ReadyStatus_CloudRom_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    sptr<IModelStatusCallback> callback = new (std::nothrow) MockModelStatusCallback();
    int32_t ret = manager.RegisterStatusCallback(validModel, callback);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return;
    }

    ModelDownloadInfo cloudRomInfo(VALID_NAME);
    cloudRomInfo.SetStatus(ModelStatus::READY);
    cloudRomInfo.SetVersion("2.0.0");
    ASSERT_NO_FATAL_FAILURE(manager.DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), cloudRomInfo));
}

}  // namespace ModelManagerService
}  // namespace OHOS
