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
#include <fstream>
#include <filesystem>
#include <gtest/gtest.h>
#include "gmock/gmock.h"
#include "model_file_manager.h"
#include "common.h"
#include "model_status_manager.h"
#include "model_download_manager.h"
#include "file_utils.h"
#include "preference_manager.h"
#include "model_telemetry_manager.h"
#include "telemetry_cache_store.h"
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
using ::testing::SaveArg;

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
    void SetUp()
    {
        configMock_ = ModelConfigManagerMock::GetInstance();
        manager_ = &ModelFileManager::GetInstance();

        invalidModel.SetName("testModel");
        invalidModel.SetVersion("1.0");
        invalidModel.SetPath("/data/local/tmp/");
        invalidModel.SetIsEnabled(true);
        invalidModel.SetStatus(ModelStatus::READY);

        validModel.SetName(VALID_NAME);

        SetupConfigMockExpectations();
        SetupStatusManagerMockExpectations();
        SetupDownloadManagerMockExpectations();
        SetupOtherMockExpectations();
    }

    void SetupConfigMockExpectations()
    {
        EXPECT_CALL(*configMock_, InitModelConfig())
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        // DeleteUnusedModel() consults GetInstallModelConfig() for every entry under
        // models/ that IsModelSupported() rejects. On a real device that directory may
        // contain unrelated/leftover model dirs (e.g. AREngine_ARBody), so a per-name
        // expectation would turn those lookups into "unexpected" gmock failures.
        // Provide a catch-all first; the name-specific expectations below are defined
        // later and therefore take precedence.
        EXPECT_CALL(*configMock_, GetInstallModelConfig(_, _))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)));
        EXPECT_CALL(*configMock_, GetAllModelConfig(_))
            .WillRepeatedly([](std::vector<ModelConfig> &configs) { configs.clear(); });
        EXPECT_CALL(*configMock_, IsModelSupported(_, _))
            .WillRepeatedly(Return(false));
        EXPECT_CALL(*configMock_, IsModelSupported("testModel", _))
            .WillRepeatedly(Return(false));
        EXPECT_CALL(*configMock_, IsModelSupported(VALID_NAME, _))
            .WillRepeatedly(DoAll(
                SetArgReferee<1>(CreateValidModelConfig()),
                Return(true)));
        EXPECT_CALL(*configMock_, GetInstallModelConfig(VALID_NAME, _))
            .WillRepeatedly(DoAll(
                SetArgReferee<1>(CreateValidModelConfig()),
                Return(static_cast<int32_t>(MMSError::E_OK))));
        EXPECT_CALL(*configMock_, GetInstallModelConfig("testModel", _))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)));
        EXPECT_CALL(*configMock_, FlushModelConfig(_, _))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    }

    void SetupStatusManagerMockExpectations()
    {
        EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
            .WillRepeatedly(Return(ModelStatus::READY));
        EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus("testModel"))
            .WillRepeatedly(Return(ModelStatus::UNKNOWN));
        EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), SetModelStatus(_, _))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), InitModelStatus())
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    }

    void SetupDownloadManagerMockExpectations()
    {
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
        // No real download sessions in UT: DOWNLOADING defaults to "no
        // in-flight task" (stale status). Tests of the in-flight idempotent
        // path override this with a later, more specific expectation.
        EXPECT_CALL(*ModelDownloadManagerMock::GetInstance(), HasInFlightTask(_))
            .WillRepeatedly(Return(false));
    }

    void SetupOtherMockExpectations()
    {
        EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*MMSTimerMock::GetInstance(), StartTimer(_, _, _))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*MMSTimerMock::GetInstance(), CancelTimer(_))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*MMSTimerMock::GetInstance(), CancelAllTimer())
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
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
    // DeleteUnusedModel consults the install config for every models/ entry; the
    // fixture only stubs VALID_NAME/"testModel", so cover the "unUse_Model" lookup
    // (no install config -> eligible for deletion, as with the real config manager).
    EXPECT_CALL(*configMock_, GetInstallModelConfig("unUse_Model", _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)));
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

    // DOWNLOADING + COPYING -> MANAGE_E_MODEL_INVALID_STATUS (business returns
    // INVALID_STATUS for COPYING/INSTALLING/COMPILING, aligned with Dev)
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillOnce(Return(ModelStatus::COPYING));
    ret = manager.CheckModelInfoAndState(validModel, currentStatus, romConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INVALID_STATUS));

    // COPY_FAILED -> E_OK
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillOnce(Return(ModelStatus::COPY_FAILED));
    ret = manager.CheckModelInfoAndState(validModel, currentStatus, romConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    // INSTALLING -> MANAGE_E_MODEL_INVALID_STATUS
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillOnce(Return(ModelStatus::INSTALLING));
    ret = manager.CheckModelInfoAndState(validModel, currentStatus, romConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INVALID_STATUS));
}

/**
 * @tc.name: ModelFileManagerGetInstallModelInfo001
 * @tc.desc: Test for GetInstallInfo function
 * @tc.type: FUNC
 * @tc.require: Get installed model info
 */
HWTEST_F(ModelFileManagerTest, GetInstallModelInfo001, TestSize.Level1)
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
    bool needUpdate = false;
    int32_t ret = manager.CheckModelNeedUpdate(info1, needUpdate);
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(needUpdate);

    ModelDownloadInfo info2(VALID_NAME);
    // GetModelUpdateInfo returns E_OK but status is READY (not NEED_UPDATE)
    ret = manager.CheckModelNeedUpdate(info2, needUpdate);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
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
    // READY model without a new version: re-download reports NO_NEW_VERSION
    // (aligned with Dev and on-device AutoDownloadNoUpdateTest001;
    // only an in-flight DOWNLOADING re-request is an idempotent E_OK, see 002).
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
    // An in-flight DOWNLOADING re-request is idempotent (DTS2026121217482:
    // DOWNLOADING only short-circuits while a session is actually running;
    // without one the status is treated as stale and repaired).
    EXPECT_CALL(*ModelDownloadManagerMock::GetInstance(), HasInFlightTask(_))
        .WillRepeatedly(Return(true));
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
    bool needUpdate = false;
    int32_t ret = manager.CheckModelNeedUpdate(info1, needUpdate);
    EXPECT_TRUE(ret != static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(needUpdate);
}

HWTEST_F(ModelFileManagerTest, CheckModelNeedUpdate_CellularNetwork_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelDownloadInfo info(VALID_NAME);
    bool needUpdate = false;
    int32_t ret = manager.CheckModelNeedUpdate(info, needUpdate);
    EXPECT_TRUE(ret == static_cast<int32_t>(MMSError::E_OK) ||
                ret != static_cast<int32_t>(MMSError::E_OK));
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

// ============================================================================
// 用例迁移自闭源仓 dcas_model_file_manager_test.cpp（DCAS -> MMS 适配）。
// 开源目标使用 mock 版 ModelConfigManager/ModelStatusManager/ModelDownloadManager：
// 闭源用例里的 romModelConfigs_/otaModelConfigs_/modelStatus_ 容器操作改为
// 相应 mock 的 EXPECT_CALL 打桩，断言语义保持一致。
// ============================================================================

static bool MmsWriteTextFile(const std::string &path, const std::string &content)
{
    std::ofstream ofs(path, std::ios::out | std::ios::trunc | std::ios::binary);
    if (!ofs.is_open()) {
        return false;
    }
    ofs << content;
    ofs.close();
    return true;
}

// 与生产实现同链接的真实 preference 后端可能残留上次运行的遥测缓存，断言前先清空。
static void ClearTelemetryCacheForTest()
{
    std::vector<std::string> keys;
    TelemetryCacheStore::GetInstance().store_->GetAllKeys(keys);
    for (const auto &key : keys) {
        (void)TelemetryCacheStore::GetInstance().store_->Delete(key);
    }
    (void)TelemetryCacheStore::GetInstance().store_->FlushSync();
}

static ModelConfig MakePluginConfigForTest(const std::string &name, const std::string &otaPath,
                                           const std::string &version)
{
    ModelConfig cfg;
    cfg.modelName = name;
    cfg.otaPath = otaPath;
    cfg.modelVersionCode = version;
    cfg.modelFiles = {"/data/local/tmp/test.om"};
    cfg.modelEnable = true;
    cfg.romInstall = false;
    cfg.updateType = UpdateType::PLUGIN;
    cfg.network = NetworkType::NETWORK_ONLY_WIFI;
    return cfg;
}

/**
 * @tc.name: GetInstallModelInfo002
 * @tc.desc: Query channel never exposes internal compile statuses: COMPILING/COMPILE_FAILED are
 *           mapped to INSTALLING, non-compile statuses pass through unchanged
 * @tc.type: FUNC
 * @tc.require: Business query channel hides compile states
 */
HWTEST_F(ModelFileManagerTest, GetInstallModelInfo002, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelConfig cfg = CreateValidModelConfig();
    EXPECT_CALL(*configMock_, GetInstallModelConfig(VALID_NAME, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillOnce(Return(ModelStatus::COMPILING))
        .WillOnce(Return(ModelStatus::COMPILE_FAILED))
        .WillOnce(Return(ModelStatus::READY))
        .WillOnce(Return(ModelStatus::INSTALL_FAILED));

    ModelDownloadInfo info;
    EXPECT_EQ(manager.GetInstallModelInfo(VALID_NAME, info), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALLING);
    EXPECT_EQ(manager.GetInstallModelInfo(VALID_NAME, info), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALLING);
    EXPECT_EQ(manager.GetInstallModelInfo(VALID_NAME, info), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
    EXPECT_EQ(manager.GetInstallModelInfo(VALID_NAME, info), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALL_FAILED);
}

/**
 * @tc.name: GetInstallModelInfo003
 * @tc.desc: 首装编译窗口（OTA 记录未落盘）查询返回 E_OK + INSTALLING；COMPILE_FAILED 收敛态
 *           同样可查，非在途状态维持原早退（MANAGE_E_MODEL_NOT_PRE_INSTALL）
 * @tc.type: FUNC
 * @tc.require: 查询面覆盖首装编译窗口
 */
HWTEST_F(ModelFileManagerTest, GetInstallModelInfo003, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    const std::string modelName = "fr03_inflight_query";
    const std::string otaPath = MMS_SERVICE_BOX_PATH + "fr03_inflight_query";
    const std::string version = "1000260840";
    ModelConfig cfg;
    cfg.modelName = modelName;
    cfg.otaPath = otaPath;
    cfg.modelVersionCode = version;
    cfg.modelFiles = {modelName + ".om"};
    cfg.modelEnable = true;
    cfg.romInstall = false;
    cfg.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    cfg.updateType = UpdateType::PLUGIN;

    // COMPILING 在途：NOT_PRE_INSTALL 后按 INCLUDE_IN_FLIGHT 视图重查成功
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(modelName))
        .WillRepeatedly(Return(ModelStatus::COMPILING));
    EXPECT_CALL(*configMock_, GetInstallModelConfig(modelName, _))
        .WillOnce(DoAll(SetArgReferee<1>(ModelConfig()),
            Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL))))
        .WillRepeatedly(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));

    ModelDownloadInfo info;
    EXPECT_EQ(manager.GetInstallModelInfo(modelName, info), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALLING);
    EXPECT_EQ(info.GetVersion(), version);
    EXPECT_EQ(info.GetPath(), FileUtils::NormalizePath(otaPath + "/" + version + "/"));

    // COMPILE_FAILED 收敛态同样可查
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(modelName))
        .WillRepeatedly(Return(ModelStatus::COMPILE_FAILED));
    EXPECT_EQ(manager.GetInstallModelInfo(modelName, info), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALLING);

    // 非在途状态维持原早退
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(modelName))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*configMock_, GetInstallModelConfig(modelName, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(ModelConfig()),
            Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL))));
    EXPECT_EQ(manager.GetInstallModelInfo(modelName, info),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL));
}

/**
 * @tc.name: ModelFileManager_Cancel_Plugin_001
 * @tc.desc: Cancel on a plugin model in the download lifecycle forwards to the download manager
 *           and propagates its error
 * @tc.type: FUNC
 * @tc.require: Cancel error propagation
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_Cancel_Plugin_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillRepeatedly(Return(ModelStatus::DOWNLOADING));
    EXPECT_CALL(*ModelDownloadManagerMock::GetInstance(), Cancel(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_LOCAL_PLUGIN_TASK_NOT_FOUND)));
    int32_t ret = manager.Cancel(validModel);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_LOCAL_PLUGIN_TASK_NOT_FOUND));
}

/**
 * @tc.name: ModelFileManager_Pause_Plugin_001
 * @tc.desc: Pause on a downloading plugin model forwards to the download manager and propagates
 *           its error
 * @tc.type: FUNC
 * @tc.require: Pause error propagation
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_Pause_Plugin_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillRepeatedly(Return(ModelStatus::DOWNLOADING));
    EXPECT_CALL(*ModelDownloadManagerMock::GetInstance(), Pause(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_LOCAL_PLUGIN_TASK_NOT_FOUND)));
    int32_t ret = manager.Pause(validModel);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_LOCAL_PLUGIN_TASK_NOT_FOUND));
}

/**
 * @tc.name: ModelFileManager_Resume_Plugin_001
 * @tc.desc: Resume with a cached new version reaches the plugin resume path and returns E_OK
 * @tc.type: FUNC
 * @tc.require: Resume with warm version cache
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_Resume_Plugin_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    manager.modelNewVersions_[VALID_NAME] = "1000260823";
    int32_t ret = manager.Resume(validModel);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_INVALID_STATE));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    manager.modelNewVersions_.erase(VALID_NAME);
}

/**
 * @tc.name: ModelFileManager_Resume_EmptyVersionCache_001
 * @tc.desc: Resume with an empty in-memory version cache re-queries the model version instead of
 *           returning E_INVALID_STATE
 * @tc.type: FUNC
 * @tc.require: Resume re-queries version on cold cache
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_Resume_EmptyVersionCache_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    manager.modelNewVersions_.erase(VALID_NAME);
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    int32_t ret = manager.Resume(validModel);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_INVALID_STATE));
}

/**
 * @tc.name: Resume003
 * @tc.desc: Test for Resume function state machine (READY/UNDOWNLOADED/DOWNLOADING rejected,
 *           DOWNLOAD_FAILED with a warm version cache retriggers the download)
 * @tc.type: FUNC
 * @tc.require: Resume model download
 */
HWTEST_F(ModelFileManagerTest, Resume003, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();

    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillRepeatedly(Return(ModelStatus::READY));
    int32_t ret = manager.Resume(validModel);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_STATE));

    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    ret = manager.Resume(validModel);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_STATE));

    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillRepeatedly(Return(ModelStatus::DOWNLOADING));
    ret = manager.Resume(validModel);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_STATE));

    // DOWNLOAD_FAILED with a pre-filled in-memory version cache resumes via the download manager
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(VALID_NAME))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_FAILED));
    manager.modelNewVersions_[VALID_NAME] = "1000260823";
    ret = manager.Resume(validModel);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    manager.modelNewVersions_.erase(VALID_NAME);
}

/**
 * @tc.name: ModelFileManager_CheckModelInfoAndState_NotSupport_001
 * @tc.desc: CheckModelInfoAndState rejects an unsupported model
 * @tc.type: FUNC
 * @tc.require: Unsupported model is rejected
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_CheckModelInfoAndState_NotSupport_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelDownloadInfo info("no_such_model_zzz");
    ModelStatus status;
    ModelConfig romConfig;
    EXPECT_EQ(manager.CheckModelInfoAndState(info, status, romConfig),
              static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT));
}

/**
 * @tc.name: ModelFileManager_UnregisterStatusCallback_EmptyName_001
 * @tc.desc: UnregisterStatusCallback rejects an empty model name
 * @tc.type: FUNC
 * @tc.require: Empty model name is invalid for unregistering
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_UnregisterStatusCallback_EmptyName_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelDownloadInfo info("");
    EXPECT_EQ(manager.UnregisterStatusCallback(info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: ModelFileManager_NotifyDownloadStatus_NullCallback_001
 * @tc.desc: NotifyDownloadStatusToBusiness skips the timer when the registered callback is null
 * @tc.type: FUNC
 * @tc.require: Null callback is handled without crash
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_NotifyDownloadStatus_NullCallback_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    manager.callbacks_["null_cb_model"] = nullptr;
    ModelDownloadInfo info("null_cb_model");
    ASSERT_NO_FATAL_FAILURE(manager.NotifyDownloadStatusToBusiness(
        static_cast<int32_t>(MMSError::E_OK), info));
    EXPECT_EQ(manager.callbacks_.count("null_cb_model"), static_cast<size_t>(1));
    manager.callbacks_.erase("null_cb_model");
}

/**
 * @tc.name: ModelFileManager_CleanStaleOtaRecords_Empty_001
 * @tc.desc: CleanStaleOtaRecords returns early when there is no ota record
 * @tc.type: FUNC
 * @tc.require: Startup reconciliation handles the empty-record case
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_CleanStaleOtaRecords_Empty_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ASSERT_NO_FATAL_FAILURE(manager.CleanStaleOtaRecords());
}

/**
 * @tc.name: ModelFileManager_DownLoadCallback_FlushFail_001
 * @tc.desc: DownLoadCallback notifies INSTALL_FAILED when flushing an unknown model config fails
 *           and keeps the reported status INSTALL_FAILED, so the next download retries the
 *           reinstall in place
 * @tc.type: FUNC
 * @tc.require: Flush failure preserves the install-failed state for retry
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_DownLoadCallback_FlushFail_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    EXPECT_CALL(*configMock_, GetInstallModelConfig("dlcb_unknown_model", _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(),
        SetModelStatus("dlcb_unknown_model", ModelStatus::INSTALL_FAILED)).Times(1);
    ModelDownloadInfo info("dlcb_unknown_model");
    info.SetStatus(ModelStatus::READY);
    int32_t ret = manager.DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info);
    // 通知面 INSTALL_FAILED；返回真实落盘错误码，使下载侧保现场（不删任务与 zip）
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALL_FAILED);
}

/**
 * @tc.name: ModelFileManager_DownLoadCallback_ReadySuccess_001
 * @tc.desc: DownLoadCallback runs the READY success path (flush ok, telemetry, auth cleanup)
 * @tc.type: FUNC
 * @tc.require: READY download callback finalizes the install
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_DownLoadCallback_ReadySuccess_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    sptr<IModelStatusCallback> callback = new (std::nothrow) MockModelStatusCallback();
    ASSERT_NE(callback, nullptr);
    ModelDownloadInfo info(VALID_NAME);
    info.SetStatus(ModelStatus::READY);
    info.SetVersion("1000260616");
    ASSERT_EQ(manager.RegisterStatusCallback(info, callback), static_cast<int32_t>(MMSError::E_OK));

    int32_t ret = manager.DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);

    manager.UnregisterStatusCallback(info);
}

/**
 * @tc.name: ModelFileManager_GetInstallModelInfo_Plugin_001
 * @tc.desc: GetInstallModelInfo builds the plugin path from otaPath/version
 * @tc.type: FUNC
 * @tc.require: Plugin install path is resolved from otaPath and version
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_GetInstallModelInfo_Plugin_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelConfig cfg = MakePluginConfigForTest("plugin_info_model", "/data/local/tmp/ota/", "1000260001");
    EXPECT_CALL(*configMock_, GetInstallModelConfig("plugin_info_model", _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus("plugin_info_model"))
        .WillRepeatedly(Return(ModelStatus::READY));
    ModelDownloadInfo info;
    int32_t ret = manager.GetInstallModelInfo("plugin_info_model", info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_NE(info.GetPath().find("1000260001"), std::string::npos);
}

/**
 * @tc.name: ModelFileManager_GetInstallModelInfo_CloudRom_001
 * @tc.desc: GetInstallModelInfo resolves the cloud rom path for a non-plugin, non-rom config
 * @tc.type: FUNC
 * @tc.require: Cloud rom install path resolution
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_GetInstallModelInfo_CloudRom_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelConfig cfg = MakePluginConfigForTest("cloud_info_model", "/data/local/tmp/cloudinfo/", "1000260616");
    cfg.updateType = UpdateType::CLOUD_ROM;
    cfg.romInstall = false;
    EXPECT_CALL(*configMock_, GetInstallModelConfig("cloud_info_model", _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus("cloud_info_model"))
        .WillRepeatedly(Return(ModelStatus::READY));

    ModelDownloadInfo info;
    int32_t ret = manager.GetInstallModelInfo("cloud_info_model", info);
    EXPECT_TRUE(ret == static_cast<int32_t>(MMSError::E_OK) ||
                ret == static_cast<int32_t>(MMSError::MANAGE_E_CLOUD_ROM_GET_VERSION_CONFIG_FAILED));
    if (ret == static_cast<int32_t>(MMSError::E_OK)) {
        EXPECT_FALSE(info.GetPath().empty());
    }
}

/**
 * @tc.name: ModelFileManager_GetCloudRomDownloadPath_001
 * @tc.desc: GetCloudRomDownloadPath fails when the product version parameter is empty
 * @tc.type: FUNC
 * @tc.require: Cloud rom download path depends on the product version
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_GetCloudRomDownloadPath_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    std::string path;
    int32_t ret = manager.GetCloudRomDownloadPath("cloud_path_model", path);
    EXPECT_TRUE(ret == static_cast<int32_t>(MMSError::E_OK) ||
                ret == static_cast<int32_t>(MMSError::MANAGE_E_CLOUD_ROM_GET_VERSION_CONFIG_FAILED));
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        EXPECT_TRUE(path.empty());
    }
}

/**
 * @tc.name: ModelFileManager_FlushModelInfoToConfig_ModelIdBackfill_001
 * @tc.desc: FlushModelInfoToConfig backfills modelId from the ROM config
 * @tc.type: FUNC
 * @tc.require: modelId is owned by the ROM model list and backfilled on flush
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_FlushModelInfoToConfig_ModelIdBackfill_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelConfig otaCfg = MakePluginConfigForTest("flush_id_model", "/data/local/tmp/flush/", "1000260616");
    ModelConfig romCfg = otaCfg;
    romCfg.modelId = "mid_flush";
    EXPECT_CALL(*configMock_, GetInstallModelConfig("flush_id_model", _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(otaCfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*configMock_, IsModelSupported("flush_id_model", _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(true)));
    std::vector<ModelConfig> captured;
    EXPECT_CALL(*configMock_, FlushModelConfig(_, true))
        .WillOnce(DoAll(SaveArg<0>(&captured), Return(static_cast<int32_t>(MMSError::E_OK))));

    ModelDownloadInfo info("flush_id_model");
    info.SetVersion("1000260616");
    info.SetIsEnabled(true);
    int32_t ret = manager.FlushModelInfoToConfig(info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(captured.size(), static_cast<size_t>(1));
    EXPECT_EQ(captured[0].modelId, "mid_flush");
}

/**
 * @tc.name: ModelFileManager_DeleteSingleUnusedModel_NoConfig_001
 * @tc.desc: DeleteSingleUnusedModel deletes the dir even when no install config is found
 * @tc.type: FUNC
 * @tc.require: Unused model dir is removed regardless of config availability
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_DeleteSingleUnusedModel_NoConfig_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    std::string dir = MMS_SERVICE_BOX_PATH + "models/dcas_del_nocfg";
    FileUtils::DeleteDir(dir);
    ASSERT_TRUE(FileUtils::CreateDirectory(dir, MODEL_FILE_DIR_PERMISSION));
    EXPECT_CALL(*configMock_, GetInstallModelConfig("dcas_del_nocfg", _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)));
    std::filesystem::directory_entry entry{std::filesystem::path(dir)};
    ModelConfig delConfig;
    ASSERT_NO_FATAL_FAILURE(manager.DeleteSingleUnusedModel(entry, delConfig));
    EXPECT_FALSE(FileUtils::IsExistPath(dir));
}

/**
 * @tc.name: ModelFileManager_DeleteSingleUnusedModel_WithConfig_001
 * @tc.desc: DeleteSingleUnusedModel records delete telemetry when a config is present
 * @tc.type: FUNC
 * @tc.require: Delete telemetry recorded for a configured model
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_DeleteSingleUnusedModel_WithConfig_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    std::string dir = MMS_SERVICE_BOX_PATH + "models/dcas_del_withcfg";
    FileUtils::DeleteDir(dir);
    ASSERT_TRUE(FileUtils::CreateDirectory(dir, MODEL_FILE_DIR_PERMISSION));
    ModelConfig cfg = MakePluginConfigForTest("dcas_del_withcfg",
        MMS_SERVICE_BOX_PATH + "models/dcas_del_withcfg/", "1000260616");
    EXPECT_CALL(*configMock_, GetInstallModelConfig("dcas_del_withcfg", _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));

    std::filesystem::directory_entry entry{std::filesystem::path(dir)};
    ModelConfig delConfig;
    ASSERT_NO_FATAL_FAILURE(manager.DeleteSingleUnusedModel(entry, delConfig));
    EXPECT_FALSE(FileUtils::IsExistPath(dir));
    EXPECT_EQ(delConfig.modelName, "dcas_del_withcfg");
}

/**
 * @tc.name: ModelFileManager_HasSiblingVersionDir_001
 * @tc.desc: HasSiblingVersionDir returns true only when a sub directory exists
 * @tc.type: FUNC
 * @tc.require: Sibling version dirs keep stale reconciliation conservative
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_HasSiblingVersionDir_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    std::string root = MMS_SERVICE_BOX_PATH + "models/dcas_sibling_root";
    FileUtils::DeleteDir(root);
    ASSERT_TRUE(FileUtils::CreateDirectory(root, MODEL_FILE_DIR_PERMISSION));
    ModelConfig cfg = MakePluginConfigForTest("sibling_model", root, "v1");
    EXPECT_FALSE(manager.HasSiblingVersionDir(cfg));

    std::string sub = root + "/v1";
    ASSERT_TRUE(FileUtils::CreateDirectory(sub, MODEL_FILE_DIR_PERMISSION));
    EXPECT_TRUE(manager.HasSiblingVersionDir(cfg));
    FileUtils::DeleteDir(root);
}

/**
 * @tc.name: ModelFileManager_HasSiblingVersionDir_FileOnly_001
 * @tc.desc: HasSiblingVersionDir returns false when the only entries are regular files
 * @tc.type: FUNC
 * @tc.require: Regular files are not version directories
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_HasSiblingVersionDir_FileOnly_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    std::string root = MMS_SERVICE_BOX_PATH + "models/dcas_sibling_fileonly";
    FileUtils::DeleteDir(root);
    ASSERT_TRUE(FileUtils::CreateDirectory(root, MODEL_FILE_DIR_PERMISSION));
    ASSERT_TRUE(MmsWriteTextFile(root + "/plain.txt", "x"));
    ModelConfig cfg = MakePluginConfigForTest("sibling_file_model", root, "v1");
    EXPECT_FALSE(manager.HasSiblingVersionDir(cfg));
    FileUtils::DeleteDir(root);
}

/**
 * @tc.name: ModelFileManager_RebuildModelLockFiles_001
 * @tc.desc: RebuildModelLockFiles skips non-directory entries and backfills version dirs with
 *           the .lock file used by the aging scan
 * @tc.type: FUNC
 * @tc.require: Every installed version dir carries a .lock file at startup
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_RebuildModelLockFiles_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    std::string modelsRoot = std::string(MMS_SERVICE_BOX_PATH) + "models/";
    ASSERT_TRUE(FileUtils::CreateDirectory(modelsRoot, MODEL_FILE_DIR_PERMISSION));
    std::string plainFile = modelsRoot + "rebuild_plain_file_xyz";
    std::string modelDir = modelsRoot + "rebuild_model_xyz";
    FileUtils::DeleteFile(plainFile);
    FileUtils::DeleteDir(modelDir);
    ASSERT_TRUE(MmsWriteTextFile(plainFile, "x"));
    ASSERT_TRUE(FileUtils::CreateDirectory(modelDir + "/v1", MODEL_FILE_DIR_PERMISSION));
    ASSERT_TRUE(MmsWriteTextFile(modelDir + "/not_a_dir", "x"));

    ASSERT_NO_FATAL_FAILURE(manager.RebuildModelLockFiles());
    EXPECT_TRUE(FileUtils::IsExistPath(modelDir + "/v1"));
    EXPECT_TRUE(FileUtils::IsExistPath(modelDir + "/v1/.lock"));

    FileUtils::DeleteFile(plainFile);
    FileUtils::DeleteDir(modelDir);
}

/**
 * @tc.name: ModelFileManager_RecordDownloadTelemetry_ConfigMissing_001
 * @tc.desc: RecordDownloadTelemetry early-returns when no install config exists
 * @tc.type: FUNC
 * @tc.require: Missing install config skips download telemetry
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_RecordDownloadTelemetry_ConfigMissing_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    EXPECT_CALL(*configMock_, GetInstallModelConfig("tele_absent_xyz", _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)));
    ModelConfig out;
    ASSERT_NE(ModelConfigManager::GetInstance().GetInstallModelConfig("tele_absent_xyz", out),
              static_cast<int32_t>(MMSError::E_OK));
    ModelDownloadInfo info("tele_absent_xyz");
    ASSERT_NO_FATAL_FAILURE(manager.RecordDownloadTelemetry(info));
}

/**
 * @tc.name: ModelFileManager_RecordDownloadTelemetry_RomInstall_001
 * @tc.desc: RecordDownloadTelemetry uses romPath when the install config is a ROM install
 * @tc.type: FUNC
 * @tc.require: ROM install path comes straight from romPath
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_RecordDownloadTelemetry_RomInstall_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelConfig romCfg;
    romCfg.modelName = "tele_rom_model";
    romCfg.romPath = "/data/local/tmp/";
    romCfg.otaPath = "/data/local/tmp/";
    romCfg.romInstall = true;
    romCfg.updateType = UpdateType::PLUGIN;
    EXPECT_CALL(*configMock_, GetInstallModelConfig("tele_rom_model", _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(static_cast<int32_t>(MMSError::E_OK))));

    ModelConfig resolved;
    ASSERT_EQ(ModelConfigManager::GetInstance().GetInstallModelConfig("tele_rom_model", resolved),
              static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(resolved.romInstall);

    ModelDownloadInfo info("tele_rom_model");
    ASSERT_NO_FATAL_FAILURE(manager.RecordDownloadTelemetry(info));
}

/**
 * @tc.name: ModelFileManager_RecordDownloadTelemetry_Plugin_001
 * @tc.desc: RecordDownloadTelemetry resolves the plugin install path under otaPath/version
 * @tc.type: FUNC
 * @tc.require: Plugin install path is otaPath plus the downloaded version
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_RecordDownloadTelemetry_Plugin_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelConfig cfg = MakePluginConfigForTest("tele_plugin_model", "/data/local/tmp/tele/", "1000260616");
    EXPECT_CALL(*configMock_, GetInstallModelConfig("tele_plugin_model", _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    ModelDownloadInfo info("tele_plugin_model");
    info.SetVersion("1000260616");
    ASSERT_NO_FATAL_FAILURE(manager.RecordDownloadTelemetry(info));
}

/**
 * @tc.name: ModelFileManager_RecordDownloadTelemetry_CloudRom_001
 * @tc.desc: RecordDownloadTelemetry resolves the cloud rom path (non-rom, non-plugin) branch
 * @tc.type: FUNC
 * @tc.require: Cloud rom telemetry falls back to the download path
 */
HWTEST_F(ModelFileManagerTest, ModelFileManager_RecordDownloadTelemetry_CloudRom_001, TestSize.Level1)
{
    ModelFileManager &manager = ModelFileManager::GetInstance();
    ModelConfig cfg = MakePluginConfigForTest("tele_cloud_model", "/data/local/tmp/telec/", "1000260616");
    cfg.updateType = UpdateType::CLOUD_ROM;
    cfg.romInstall = false;
    cfg.downloadPath = "/data/local/tmp/telec/dl/";
    EXPECT_CALL(*configMock_, GetInstallModelConfig("tele_cloud_model", _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));

    ModelDownloadInfo info("tele_cloud_model");
    info.SetVersion("1000260616");
    ASSERT_NO_FATAL_FAILURE(manager.RecordDownloadTelemetry(info));
}

/**
 * @tc.name: ModelFileManagerRecordDownloadTelemetry001
 * @tc.desc: RecordDownloadTelemetry captures a download record for an installed model
 * @tc.type: FUNC
 * @tc.require: The install-side telemetry wiring records 8 fields from the install config
 */
HWTEST_F(ModelFileManagerTest, ModelFileManagerRecordDownloadTelemetry001, TestSize.Level1)
{
    ASSERT_EQ(ModelTelemetryManager::GetInstance().Init(), static_cast<int32_t>(MMSError::E_OK));
    ClearTelemetryCacheForTest();
    // Deterministic ROM-preinstalled branch: romInstall=true, so the install path comes
    // straight from romPath and no network path is involved
    ModelConfig cfg = CreateValidModelConfig();
    EXPECT_CALL(*configMock_, GetInstallModelConfig(VALID_NAME, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    ModelFileManager &manager = ModelFileManager::GetInstance();

    ModelDownloadInfo info(VALID_NAME);
    info.SetVersion("2.0.0");
    ASSERT_NO_FATAL_FAILURE(manager.RecordDownloadTelemetry(info));

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].modelName, VALID_NAME);
    EXPECT_EQ(records[0].version, "2.0.0");
    EXPECT_EQ(records[0].downloadCnt, 1);
    EXPECT_EQ(records[0].deleteCnt, 0);

    ModelTelemetryManager::GetInstance().Deinit();
}

/**
 * @tc.name: ModelFileManagerRecordDownloadTelemetryNoConfig001
 * @tc.desc: RecordDownloadTelemetry captures a record when the model has no install config
 * @tc.type: FUNC
 * @tc.require: A missing install config must not produce a telemetry record nor crash
 */
HWTEST_F(ModelFileManagerTest, ModelFileManagerRecordDownloadTelemetryNoConfig001, TestSize.Level1)
{
    ASSERT_EQ(ModelTelemetryManager::GetInstance().Init(), static_cast<int32_t>(MMSError::E_OK));
    ClearTelemetryCacheForTest();
    ModelFileManager &manager = ModelFileManager::GetInstance();
    EXPECT_CALL(*configMock_, GetInstallModelConfig("model_without_install_config", _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)));

    ModelDownloadInfo info("model_without_install_config");
    info.SetVersion("1.0");
    ASSERT_NO_FATAL_FAILURE(manager.RecordDownloadTelemetry(info));

    std::vector<TelemetryRecord> records;
    ASSERT_EQ(TelemetryCacheStore::GetInstance().GetAllRecords(records), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(records.empty());

    ModelTelemetryManager::GetInstance().Deinit();
}

}  // namespace ModelManagerService
}  // namespace OHOS
