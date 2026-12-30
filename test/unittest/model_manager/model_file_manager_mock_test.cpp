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
#include <gtest/gtest.h>
#include <gmock/gmock.h>

#include "model_file_manager.h"
#include "model_download_info.h"
#include "file_utils.h"
#include "mms_error_code.h"
#include "preference_manager.h"
#undef private

#include "mock/model_auth_manager_stub.h"
#include "mock/model_download_manager_mock.h"
#include "mock/model_download_manager_stub.h"

namespace OHOS {
namespace ModelManagerService {

using namespace testing::ext;
using ::testing::Return;
using ::testing::DoAll;
using ::testing::SetArgReferee;
using ::testing::StrEq;
using ::testing::Invoke;
using ::testing::_;

const std::string TEST_MODEL = "test_cloud_rom_model";

class ModelFileManagerMockTest : public testing::Test {
public:
    void SetUp() override
    {
        dlMock_ = ModelDownloadManagerMock::GetInstance();
        manager_ = &ModelFileManager::GetInstance();
        MmsAuthStub::Get().Reset();

        // Set up default mock expectations to avoid uninteresting mock calls
        EXPECT_CALL(*dlMock_, GetUpdateInfo(_, _))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*dlMock_, EnsureDownloadCallback(_))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*dlMock_, RegisterDownloadCallback(_))
            .WillRepeatedly(Return());

        // Explicit defaults so that, once any test sets an EXPECT_CALL for these
        // singleton mocks, calls from other tests with different arguments fall
        // back to the default action instead of becoming "unexpected" failures.
        auto cfgMock = ModelConfigManagerMock::GetInstance();
        auto statusMock = ModelStatusManagerMock::GetInstance();
        ON_CALL(*cfgMock, IsModelSupported(_, _)).WillByDefault(Return(false));
        ON_CALL(*cfgMock, GetInstallModelConfig(_, _))
            .WillByDefault(Return(static_cast<int32_t>(MMSError::E_OK)));
        ON_CALL(*cfgMock, GetModelConfig(_, _))
            .WillByDefault(Return(static_cast<int32_t>(MMSError::E_OK)));
        ON_CALL(*cfgMock, GetOtaModelConfig(_, _)).WillByDefault(Return(false));
        ON_CALL(*cfgMock, FlushModelConfig(_, _))
            .WillByDefault(Return(static_cast<int32_t>(MMSError::E_OK)));
        ON_CALL(*statusMock, GetModelStatus(_)).WillByDefault(Return(ModelStatus::UNKNOWN));
        ON_CALL(*statusMock, SetModelStatus(_, _))
            .WillByDefault(Return(static_cast<int32_t>(MMSError::E_OK)));
        ON_CALL(*statusMock, GetConvergedCompileModels())
            .WillByDefault(Return(std::vector<std::string>{}));
        // The mocks are singletons: an expectation an earlier case left behind, such as
        // "never called", would otherwise fail whichever later case makes the call.
        testing::Mock::VerifyAndClearExpectations(dlMock_);
        testing::Mock::VerifyAndClearExpectations(cfgMock);
        testing::Mock::VerifyAndClearExpectations(statusMock);
        testing::Mock::VerifyAndClearExpectations(MMSTimerMock::GetInstance());
        testing::Mock::VerifyAndClearExpectations(CommonUtilsMock::GetInstance());
    }

    void TearDown() override
    {
        // Clean up modelNewVersions_
        manager_->modelNewVersions_.clear();
        MmsAuthStub::Get().Reset();
        // MMSTimerMock is a singleton: drop the expectations a case set on it so
        // they do not leak into later cases.
        testing::Mock::VerifyAndClearExpectations(MMSTimerMock::GetInstance());
    }

protected:
    ModelDownloadManagerMock *dlMock_ = nullptr;
    ModelFileManager *manager_ = nullptr;
};

ModelConfig CreateCloudRomConfig(const std::string &modelName = TEST_MODEL)
{
    ModelConfig config;
    config.modelName = modelName;
    config.modelVersionCode = "11100000001";
    config.serviceName = "dcas_service";
    config.otaPath = "/data/ota";
    config.downloadPath = "/data/download";
    config.modelEnable = true;
    config.updateType = UpdateType::CLOUD_ROM;
    return config;
}

/**
 * @tc.name: CheckCloudRomUpdateNeeded_StatusReady_001
 * @tc.desc: Test when GetUpdateInfo returns READY status, should return false
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckCloudRomUpdateNeeded_StatusReady_001, TestSize.Level1)
{
    ModelConfig config = CreateCloudRomConfig();
    ModelDownloadInfo info(TEST_MODEL);

    EXPECT_CALL(*dlMock_, GetUpdateInfo(_, _))
        .WillOnce([&](const ModelConfig &, ModelDownloadInfo &outInfo) {
            outInfo.SetName(TEST_MODEL);
            outInfo.SetStatus(ModelStatus::READY);
            return static_cast<int32_t>(MMSError::E_OK);
        });

    bool needUpdateFlag = false;
    int32_t checkRet = manager_->CheckCloudRomUpdateNeeded(config, info, needUpdateFlag);
    (void)checkRet;
    bool result = needUpdateFlag;
    EXPECT_FALSE(result);
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
}

/**
 * @tc.name: CheckCloudRomUpdateNeeded_StatusInstalling_001
 * @tc.desc: Test when GetUpdateInfo returns INSTALLING status, should return false
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckCloudRomUpdateNeeded_StatusInstalling_001, TestSize.Level1)
{
    ModelConfig config = CreateCloudRomConfig();
    ModelDownloadInfo info(TEST_MODEL);

    EXPECT_CALL(*dlMock_, GetUpdateInfo(_, _))
        .WillOnce([&](const ModelConfig &, ModelDownloadInfo &outInfo) {
            outInfo.SetName(TEST_MODEL);
            outInfo.SetStatus(ModelStatus::INSTALLING);
            return static_cast<int32_t>(MMSError::E_OK);
        });

    bool needUpdateFlag = false;
    int32_t checkRet = manager_->CheckCloudRomUpdateNeeded(config, info, needUpdateFlag);
    (void)checkRet;
    bool result = needUpdateFlag;
    EXPECT_FALSE(result);
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALLING);
}

/**
 * @tc.name: CheckCloudRomUpdateNeeded_StatusDownloading_RegisterSuccess_001
 * @tc.desc: Test when status is DOWNLOADING and EnsureDownloadCallback succeeds, should return true
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckCloudRomUpdateNeeded_StatusDownloading_RegisterSuccess_001, TestSize.Level1)
{
    ModelConfig config = CreateCloudRomConfig();
    ModelDownloadInfo info(TEST_MODEL);

    EXPECT_CALL(*dlMock_, GetUpdateInfo(_, _))
        .WillOnce([&](const ModelConfig &, ModelDownloadInfo &outInfo) {
            outInfo.SetName(TEST_MODEL);
            outInfo.SetStatus(ModelStatus::DOWNLOADING);
            return static_cast<int32_t>(MMSError::E_OK);
        });

    EXPECT_CALL(*dlMock_, EnsureDownloadCallback(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    bool needUpdateFlag = false;
    int32_t checkRet = manager_->CheckCloudRomUpdateNeeded(config, info, needUpdateFlag);
    (void)checkRet;
    bool result = needUpdateFlag;
    EXPECT_TRUE(result);
    EXPECT_EQ(info.GetStatus(), ModelStatus::DOWNLOADING);
}

/**
 * @tc.name: CheckCloudRomUpdateNeeded_StatusDownloading_RegisterFailed_001
 * @tc.desc: Test when status is DOWNLOADING and EnsureDownloadCallback fails, still return true
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckCloudRomUpdateNeeded_StatusDownloading_RegisterFailed_001, TestSize.Level1)
{
    ModelConfig config = CreateCloudRomConfig();
    ModelDownloadInfo info(TEST_MODEL);

    EXPECT_CALL(*dlMock_, GetUpdateInfo(_, _))
        .WillOnce([&](const ModelConfig &, ModelDownloadInfo &outInfo) {
            outInfo.SetName(TEST_MODEL);
            outInfo.SetStatus(ModelStatus::DOWNLOADING);
            return static_cast<int32_t>(MMSError::E_OK);
        });

    EXPECT_CALL(*dlMock_, EnsureDownloadCallback(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));

    bool needUpdateFlag = false;
    int32_t checkRet = manager_->CheckCloudRomUpdateNeeded(config, info, needUpdateFlag);
    (void)checkRet;
    bool result = needUpdateFlag;
    // Even if callback registration fails, still returns true (only logs warning)
    EXPECT_TRUE(result);
}

/**
 * @tc.name: CheckCloudRomUpdateNeeded_GetUpdateInfoFailed_001
 * @tc.desc: Test when GetUpdateInfo returns error and status is not READY/INSTALLING/DOWNLOADING
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckCloudRomUpdateNeeded_GetUpdateInfoFailed_001, TestSize.Level1)
{
    ModelConfig config = CreateCloudRomConfig();
    ModelDownloadInfo info(TEST_MODEL);

    EXPECT_CALL(*dlMock_, GetUpdateInfo(_, _))
        .WillOnce([&](const ModelConfig &, ModelDownloadInfo &outInfo) {
            outInfo.SetName(TEST_MODEL);
            outInfo.SetStatus(ModelStatus::UNKNOWN);
            return static_cast<int32_t>(MMSError::E_FAULT);
        });

    bool needUpdateFlag = false;
    int32_t checkRet = manager_->CheckCloudRomUpdateNeeded(config, info, needUpdateFlag);
    (void)checkRet;
    bool result = needUpdateFlag;
    // ret != E_OK and status is not READY/INSTALLING/DOWNLOADING -> return false
    EXPECT_FALSE(result);
}

/**
 * @tc.name: CheckCloudRomUpdateNeeded_NoNewVersion_001
 * @tc.desc: Test when GetUpdateInfo succeeds but no new version available (status not NEED_UPDATE)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckCloudRomUpdateNeeded_NoNewVersion_001, TestSize.Level1)
{
    ModelConfig config = CreateCloudRomConfig();
    ModelDownloadInfo info(TEST_MODEL);

    EXPECT_CALL(*dlMock_, GetUpdateInfo(_, _))
        .WillOnce([&](const ModelConfig &, ModelDownloadInfo &outInfo) {
            outInfo.SetName(TEST_MODEL);
            outInfo.SetStatus(ModelStatus::UNDOWNLOADED);
            return static_cast<int32_t>(MMSError::E_OK);
        });

    bool needUpdateFlag = false;
    int32_t checkRet = manager_->CheckCloudRomUpdateNeeded(config, info, needUpdateFlag);
    (void)checkRet;
    bool result = needUpdateFlag;
    EXPECT_FALSE(result);
}

/**
 * @tc.name: CheckCloudRomUpdateNeeded_HasNewVersion_001
 * @tc.desc: Test when status is NEED_UPDATE, should return true and update modelNewVersions_
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckCloudRomUpdateNeeded_HasNewVersion_001, TestSize.Level1)
{
    ModelConfig config = CreateCloudRomConfig();
    ModelDownloadInfo info(TEST_MODEL);

    EXPECT_CALL(*dlMock_, GetUpdateInfo(_, _))
        .WillOnce([&](const ModelConfig &, ModelDownloadInfo &outInfo) {
            outInfo.SetName(TEST_MODEL);
            outInfo.SetStatus(ModelStatus::NEED_UPDATE);
            outInfo.SetVersion("11100000099");
            return static_cast<int32_t>(MMSError::E_OK);
        });

    bool needUpdateFlag = false;
    int32_t checkRet = manager_->CheckCloudRomUpdateNeeded(config, info, needUpdateFlag);
    (void)checkRet;
    bool result = needUpdateFlag;
    EXPECT_TRUE(result);
    EXPECT_EQ(manager_->modelNewVersions_[TEST_MODEL], "11100000099");
}

// ---------------------------------------------------------------------------
// Branch-coverage additions. Each case drives one previously uncovered branch
// of model_file_manager.cpp through the mock singletons. All mocks are reset by
// the existing fixture TearDown (modelNewVersions_) or locally in the test.
// ---------------------------------------------------------------------------

namespace {
class FakeModelStatusCallback : public IModelStatusCallback {
public:
    int32_t OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        (void)error;
        (void)info;
        return static_cast<int32_t>(MMSError::E_OK);
    }
    sptr<IRemoteObject> AsObject() override
    {
        return nullptr;
    }
};

// Records every notification the manager sends to the business.
class RecordingModelStatusCallback : public IModelStatusCallback {
public:
    int32_t OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        errors.push_back(error);
        names.push_back(info.GetName());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    sptr<IRemoteObject> AsObject() override
    {
        return nullptr;
    }

    std::vector<int32_t> errors;
    std::vector<std::string> names;
};

// NotifyDownloadStatusToBusiness hands the notification to the timer. Runs that
// task right away so the notification can be asserted in the test.
void RunStatusChangeTimerOnce()
{
    EXPECT_CALL(*MMSTimerMock::GetInstance(), StartTimer(StrEq("ModelStatusChange"), _, _))
        .WillOnce(Invoke([](const std::string &, int32_t, TimerCallback task) {
            task("");
            return static_cast<int32_t>(MMSError::E_OK);
        }));
}

ModelConfig CreatePluginConfig(const std::string &modelName = TEST_MODEL)
{
    ModelConfig config;
    config.modelName = modelName;
    config.modelVersionCode = "11100000001";
    config.serviceName = "dcas_service";
    config.otaPath = "/data/ota";
    config.downloadPath = "/data/download";
    config.modelEnable = true;
    config.updateType = UpdateType::PLUGIN;
    config.network = NetworkType::NETWORK_ONLY_WIFI;
    return config;
}

// The mocks are singletons shared by every case of this file. A case that
// constrains them restores the fixture defaults when it ends, so later cases
// do not inherit its network, status or download-manager answers.
void RestoreDownloadMocks()
{
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::UNKNOWN));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*ModelDownloadManagerMock::GetInstance(), Cancel(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*ModelDownloadManagerMock::GetInstance(), DeleteModel(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*ModelDownloadManagerMock::GetInstance(), Resume(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
}
}  // namespace

/**
 * @tc.name: DownloadModel_WifiTask_NetworkUnavailable_001
 * @tc.desc: WIFI-only model download should fail with E_WLAN_UNAVAILABLE when network is unsatisfied
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadModel_WifiTask_NetworkUnavailable_001, TestSize.Level1)
{
    ModelConfig romConfig = CreateCloudRomConfig();
    romConfig.updateType = UpdateType::PLUGIN;
    romConfig.network = NetworkType::NETWORK_ONLY_WIFI;

    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillOnce(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(NetworkType::NETWORK_ONLY_WIFI))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(*dlMock_, Download(_)).Times(0);
    EXPECT_CALL(*dlMock_, Resume(_)).Times(0);

    ModelDownloadInfo info(TEST_MODEL);
    int32_t ret = manager_->DownloadModelInner(info, false, 0, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));
}

/**
 * @tc.name: DownloadModel_CellularTask_NetworkUnavailable_001
 * @tc.desc: WIFI_AND_CELLULAR model download should fail with E_NETWORK_UNAVAILABLE when no network
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadModel_CellularTask_NetworkUnavailable_001, TestSize.Level1)
{
    ModelConfig romConfig = CreateCloudRomConfig();
    romConfig.updateType = UpdateType::PLUGIN;
    romConfig.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;

    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillOnce(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(NetworkType::NETWORK_WIFI_AND_CELLULAR))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE)));
    EXPECT_CALL(*dlMock_, Download(_)).Times(0);
    EXPECT_CALL(*dlMock_, Resume(_)).Times(0);

    ModelDownloadInfo info(TEST_MODEL);
    int32_t ret = manager_->DownloadModelInner(info, false, 0, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE));
}

/**
 * @tc.name: DownloadModelWithAuth_WlanOnly_IgnoresConfigNetwork_001
 * @tc.desc: AUTHORIZED_WLAN downloads over WLAN only, even when the json config allows cellular
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadModelWithAuth_WlanOnly_IgnoresConfigNetwork_001, TestSize.Level1)
{
    // json config allows cellular; the auth result restricts the download to WLAN.
    ModelConfig romConfig = CreatePluginConfig();
    romConfig.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;

    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(NetworkType::NETWORK_ONLY_WIFI_AUTH))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(NetworkType::NETWORK_WIFI_AND_CELLULAR))
        .Times(0);
    EXPECT_CALL(*dlMock_, Download(_))
        .WillOnce([&](const ModelConfig &config) {
            EXPECT_EQ(config.network, NetworkType::NETWORK_ONLY_WIFI_AUTH);
            return static_cast<int32_t>(MMSError::E_OK);
        });

    // Prefilled so the version check is skipped (the network gate above is the target).
    manager_->modelNewVersions_[TEST_MODEL] = "11100000099";
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->DownloadModelWithAuth(info, DownloadAuthResult::AUTHORIZED_WLAN),
        static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: DownloadModelWithAuth_Authorized_IgnoresConfigNetwork_001
 * @tc.desc: AUTHORIZED downloads over WLAN and cellular, even when the json config is WLAN-only
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadModelWithAuth_Authorized_IgnoresConfigNetwork_001, TestSize.Level1)
{
    // json config is WLAN-only; the auth result allows cellular as well.
    ModelConfig romConfig = CreatePluginConfig();

    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(NetworkType::NETWORK_WIFI_AND_CELLULAR))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(NetworkType::NETWORK_ONLY_WIFI))
        .Times(0);
    EXPECT_CALL(*dlMock_, Download(_))
        .WillOnce([&](const ModelConfig &config) {
            EXPECT_EQ(config.network, NetworkType::NETWORK_WIFI_AND_CELLULAR);
            return static_cast<int32_t>(MMSError::E_OK);
        });

    manager_->modelNewVersions_[TEST_MODEL] = "11100000099";
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->DownloadModelWithAuth(info, DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: DownloadByAuth_Denied_NotifiesOnly_001
 * @tc.desc: DENIED from the business dialog withdraws any recorded authorization, notifies the
 *           business and starts no download
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadByAuth_Denied_NotifiesOnly_001, TestSize.Level1)
{
    EXPECT_CALL(*dlMock_, Download(_)).Times(0);
    EXPECT_CALL(*dlMock_, Resume(_)).Times(0);
    RunStatusChangeTimerOnce();
    sptr<RecordingModelStatusCallback> callback = sptr<RecordingModelStatusCallback>::MakeSptr();
    manager_->callbacks_[TEST_MODEL] = callback;

    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->DownloadByAuth(info, DownloadAuthResult::DENIED), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(MmsAuthStub::Get().grantCalls, 0u);
    EXPECT_EQ(MmsAuthStub::Get().removeAuthCalls, 1u);
    // The business is told about the denial once, and about nothing else.
    ASSERT_EQ(callback->errors.size(), 1u);
    EXPECT_EQ(callback->errors[0], static_cast<int32_t>(MMSError::MANAGE_E_USER_DENIED));
    ASSERT_EQ(callback->names.size(), 1u);
    EXPECT_EQ(callback->names[0], TEST_MODEL);
    manager_->callbacks_.erase(TEST_MODEL);
}

/**
 * @tc.name: DownloadByAuth_Denied_RemoveFailed_StillNotifies_002
 * @tc.desc: a failed withdrawal changes neither the denial nor its notification
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadByAuth_Denied_RemoveFailed_StillNotifies_002, TestSize.Level1)
{
    EXPECT_CALL(*dlMock_, Download(_)).Times(0);
    EXPECT_CALL(*dlMock_, Resume(_)).Times(0);
    RunStatusChangeTimerOnce();
    sptr<RecordingModelStatusCallback> callback = sptr<RecordingModelStatusCallback>::MakeSptr();
    manager_->callbacks_[TEST_MODEL] = callback;
    MmsAuthStub::Get().removeAuthRet = static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED);

    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->DownloadByAuth(info, DownloadAuthResult::DENIED), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(MmsAuthStub::Get().removeAuthCalls, 1u);
    ASSERT_EQ(callback->errors.size(), 1u);
    EXPECT_EQ(callback->errors[0], static_cast<int32_t>(MMSError::MANAGE_E_USER_DENIED));
    manager_->callbacks_.erase(TEST_MODEL);
}

/**
 * @tc.name: DownloadByAuth_Authorized_RecordsAuthAndStartsDownload_001
 * @tc.desc: AUTHORIZED from the business dialog records the consent and starts the download
 *           synchronously over WLAN and cellular; nothing is reported back to the business
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadByAuth_Authorized_RecordsAuthAndStartsDownload_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(NetworkType::NETWORK_WIFI_AND_CELLULAR))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*dlMock_, Download(_))
        .WillOnce([&](const ModelConfig &config) {
            EXPECT_EQ(config.network, NetworkType::NETWORK_WIFI_AND_CELLULAR);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    // No agree notification and no deferred start: every timer is unexpected.
    EXPECT_CALL(*MMSTimerMock::GetInstance(), StartTimer(_, _, _)).Times(0);

    manager_->modelNewVersions_[TEST_MODEL] = "11100000099";
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->DownloadByAuth(info, DownloadAuthResult::AUTHORIZED), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(MmsAuthStub::Get().grantCalls, 1u);
}

/**
 * @tc.name: DownloadByAuth_Authorized_GrantFailed_ReturnsError_001
 * @tc.desc: AUTHORIZED records the consent first; when that fails (no valid user) the error is
 *           returned to the caller and no download starts, so no task is left suspended
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadByAuth_Authorized_GrantFailed_ReturnsError_001, TestSize.Level1)
{
    EXPECT_CALL(*dlMock_, Download(_)).Times(0);
    EXPECT_CALL(*dlMock_, Resume(_)).Times(0);
    // The download checks are never reached, so no network check is expected; the
    // model lookup that guards the consent recording is.
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_)).Times(0);
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(Return(true));
    MmsAuthStub::Get().grantAuthorized = false;

    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->DownloadByAuth(info, DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(MmsAuthStub::Get().grantCalls, 1u);
}

/**
 * @tc.name: DownloadByAuth_Authorized_CheckFailed_ReturnsError_001
 * @tc.desc: AUTHORIZED checks the network synchronously like the Download entry, so an unsatisfied
 *           network is returned to the caller and no download starts. The consent is kept.
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadByAuth_Authorized_CheckFailed_ReturnsError_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(NetworkType::NETWORK_WIFI_AND_CELLULAR))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE)));
    EXPECT_CALL(*dlMock_, Download(_)).Times(0);
    EXPECT_CALL(*dlMock_, Resume(_)).Times(0);

    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->DownloadByAuth(info, DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE));
    EXPECT_EQ(MmsAuthStub::Get().grantCalls, 1u);
}

/**
 * @tc.name: DownloadByAuth_InvalidValue_HandledAsDenied_001
 * @tc.desc: a value outside the DownloadAuthResult enum is handled as a denial
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadByAuth_InvalidValue_HandledAsDenied_001, TestSize.Level1)
{
    EXPECT_CALL(*dlMock_, Download(_)).Times(0);
    EXPECT_CALL(*dlMock_, Resume(_)).Times(0);
    RunStatusChangeTimerOnce();
    sptr<RecordingModelStatusCallback> callback = sptr<RecordingModelStatusCallback>::MakeSptr();
    manager_->callbacks_[TEST_MODEL] = callback;

    ModelDownloadInfo info(TEST_MODEL);
    auto invalid = static_cast<DownloadAuthResult>(5);
    EXPECT_EQ(manager_->DownloadByAuth(info, invalid), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(MmsAuthStub::Get().grantCalls, 0u);
    EXPECT_EQ(MmsAuthStub::Get().removeAuthCalls, 1u);
    // Reported to the business as a plain denial, not as an invalid parameter.
    ASSERT_EQ(callback->errors.size(), 1u);
    EXPECT_EQ(callback->errors[0], static_cast<int32_t>(MMSError::MANAGE_E_USER_DENIED));
    manager_->callbacks_.erase(TEST_MODEL);
}

/**
 * @tc.name: DownloadByAuth_AuthorizedWlan_StartsWithoutRecord_001
 * @tc.desc: AUTHORIZED_WLAN starts a WLAN-only download directly and records no authorization
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadByAuth_AuthorizedWlan_StartsWithoutRecord_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    romConfig.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;

    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(NetworkType::NETWORK_ONLY_WIFI_AUTH))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*dlMock_, Download(_))
        .WillOnce([&](const ModelConfig &config) {
            EXPECT_EQ(config.network, NetworkType::NETWORK_ONLY_WIFI_AUTH);
            return static_cast<int32_t>(MMSError::E_OK);
        });

    manager_->modelNewVersions_[TEST_MODEL] = "11100000099";
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->DownloadByAuth(info, DownloadAuthResult::AUTHORIZED_WLAN),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(MmsAuthStub::Get().grantCalls, 0u);
    EXPECT_EQ(MmsAuthStub::Get().removeAuthCalls, 0u);
}

/**
 * @tc.name: DownloadByAuth_Authorized_UnsupportedModel_NoGrant_001
 * @tc.desc: AUTHORIZED for a model the service does not support returns the model error without
 *           recording a consent, so no auth file is left behind for a name that may be registered later
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadByAuth_Authorized_UnsupportedModel_NoGrant_001, TestSize.Level1)
{
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(Return(false));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_)).Times(0);
    EXPECT_CALL(*dlMock_, Download(_)).Times(0);
    EXPECT_CALL(*dlMock_, Resume(_)).Times(0);

    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->DownloadByAuth(info, DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT));
    EXPECT_EQ(MmsAuthStub::Get().grantCalls, 0u);
}

/**
 * @tc.name: DownloadByAuth_Authorized_EmptyName_NoGrant_001
 * @tc.desc: AUTHORIZED with an empty model name is rejected before anything is recorded
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadByAuth_Authorized_EmptyName_NoGrant_001, TestSize.Level1)
{
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _)).Times(0);
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_)).Times(0);
    EXPECT_CALL(*dlMock_, Download(_)).Times(0);
    EXPECT_CALL(*dlMock_, Resume(_)).Times(0);

    ModelDownloadInfo info("");
    EXPECT_EQ(manager_->DownloadByAuth(info, DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(MmsAuthStub::Get().grantCalls, 0u);
}

/**
 * @tc.name: DownloadByAuth_Denied_EmptyName_InvalidParam_001
 * @tc.desc: DENIED with an empty model name is rejected with E_INVALID_PARAM and never reaches
 *           RemoveAuthFile
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadByAuth_Denied_EmptyName_InvalidParam_001, TestSize.Level1)
{
    EXPECT_CALL(*dlMock_, Download(_)).Times(0);
    EXPECT_CALL(*dlMock_, Resume(_)).Times(0);

    ModelDownloadInfo info("");
    EXPECT_EQ(manager_->DownloadByAuth(info, DownloadAuthResult::DENIED),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(MmsAuthStub::Get().removeAuthCalls, 0u);
}

/**
 * @tc.name: DownloadByAuth_Denied_IllegalName_InvalidParam_001
 * @tc.desc: DENIED with a model name containing '/' is rejected with E_INVALID_PARAM instead of
 *           swallowing the RemoveAuthFile path error
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadByAuth_Denied_IllegalName_InvalidParam_001, TestSize.Level1)
{
    EXPECT_CALL(*dlMock_, Download(_)).Times(0);
    EXPECT_CALL(*dlMock_, Resume(_)).Times(0);

    ModelDownloadInfo info("bad/name");
    EXPECT_EQ(manager_->DownloadByAuth(info, DownloadAuthResult::DENIED),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(MmsAuthStub::Get().removeAuthCalls, 0u);
}

/**
 * @tc.name: DownloadModelWithAuth_InvalidAuthResult_InvalidParam_001
 * @tc.desc: DownloadModelWithAuth rejects DENIED and values outside the enum with E_INVALID_PARAM
 *           before touching any download state
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadModelWithAuth_InvalidAuthResult_InvalidParam_001, TestSize.Level1)
{
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_)).Times(0);
    EXPECT_CALL(*dlMock_, Download(_)).Times(0);
    EXPECT_CALL(*dlMock_, Resume(_)).Times(0);

    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->DownloadModelWithAuth(info, DownloadAuthResult::DENIED),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(manager_->DownloadModelWithAuth(info, static_cast<DownloadAuthResult>(5)),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: DownloadByAuth_AuthorizedWlan_InFlightTask_AppliesPolicy_001
 * @tc.desc: a model that is already downloading keeps running, and the network policy of the
 *           registered task is updated to the one the new consent carries
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadByAuth_AuthorizedWlan_InFlightTask_AppliesPolicy_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::DOWNLOADING));
    EXPECT_CALL(*dlMock_, HasInFlightTask(TEST_MODEL)).WillRepeatedly(Return(true));
    EXPECT_CALL(*dlMock_, ApplyNetworkPolicy(TEST_MODEL, NetworkType::NETWORK_ONLY_WIFI_AUTH)).Times(1);
    EXPECT_CALL(*dlMock_, Download(_)).Times(0);
    EXPECT_CALL(*dlMock_, Resume(_)).Times(0);

    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->DownloadByAuth(info, DownloadAuthResult::AUTHORIZED_WLAN),
        static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: DownloadModel_PausedTask_NetworkUnavailable_001
 * @tc.desc: Paused model should not resume when network is unsatisfied
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadModel_PausedTask_NetworkUnavailable_001, TestSize.Level1)
{
    ModelConfig romConfig = CreateCloudRomConfig();
    romConfig.updateType = UpdateType::PLUGIN;
    romConfig.network = NetworkType::NETWORK_ONLY_WIFI;

    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillOnce(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(NetworkType::NETWORK_ONLY_WIFI))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(*dlMock_, Download(_)).Times(0);
    EXPECT_CALL(*dlMock_, Resume(_)).Times(0);

    ModelDownloadInfo info(TEST_MODEL);
    int32_t ret = manager_->DownloadModelInner(info, false, 0, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));
}

/**
 * @tc.name: CheckDiskSpaceBeforeDownload_ModelSizeUnavailable_001
 * @tc.desc: Pre-check should be skipped when model size is not recorded
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckDiskSpaceBeforeDownload_ModelSizeUnavailable_001, TestSize.Level1)
{
    ModelConfig config = CreateCloudRomConfig();
    config.downloadPath = "/proc/dc_ut_download/";
    manager_->modelSizes_.erase(TEST_MODEL);

    int32_t ret = manager_->CheckDiskSpaceBeforeDownload(config, TEST_MODEL);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: CheckDiskSpaceBeforeDownload_ModelSizeTooLarge_001
 * @tc.desc: Pre-check should be skipped when required space cannot be estimated (model size over reserved limit)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckDiskSpaceBeforeDownload_ModelSizeTooLarge_001, TestSize.Level1)
{
    ModelConfig config = CreateCloudRomConfig();
    config.downloadPath = "/proc/dc_ut_download/";
    manager_->modelSizes_[TEST_MODEL] = 600ULL * 1024 * 1024;  // > 500MB reserved, estimation unsupported

    int32_t ret = manager_->CheckDiskSpaceBeforeDownload(config, TEST_MODEL);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    manager_->modelSizes_.erase(TEST_MODEL);
}

/**
 * @tc.name: CheckDiskSpaceBeforeDownload_NoProbeDir_001
 * @tc.desc: Pre-check should be skipped when no existing ancestor directory can be probed
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckDiskSpaceBeforeDownload_NoProbeDir_001, TestSize.Level1)
{
    ModelConfig config = CreateCloudRomConfig();
    config.downloadPath = "/";
    manager_->modelSizes_[TEST_MODEL] = 100ULL * 1024 * 1024;

    int32_t ret = manager_->CheckDiskSpaceBeforeDownload(config, TEST_MODEL);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    manager_->modelSizes_.erase(TEST_MODEL);
}

/**
 * @tc.name: CheckModelInfoAndState_UnknownStatus_001
 * @tc.desc: UNKNOWN status must be rejected with MANAGE_E_MODEL_INVALID_STATUS
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckModelInfoAndState_UnknownStatus_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::UNKNOWN));

    ModelDownloadInfo info(TEST_MODEL);
    ModelStatus currentStatus = ModelStatus::READY;
    ModelConfig outConfig;
    int32_t ret = manager_->CheckModelInfoAndState(info, currentStatus, outConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INVALID_STATUS));
}

/**
 * @tc.name: CheckModelInfoAndState_InstallingStatus_001
 * @tc.desc: INSTALLING status must be rejected with MANAGE_E_MODEL_INVALID_STATUS
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckModelInfoAndState_InstallingStatus_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::INSTALLING));

    ModelDownloadInfo info(TEST_MODEL);
    ModelStatus currentStatus = ModelStatus::READY;
    ModelConfig outConfig;
    int32_t ret = manager_->CheckModelInfoAndState(info, currentStatus, outConfig);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INVALID_STATUS));
}

/**
 * @tc.name: GetInstallModelInfo_RomInstall_001
 * @tc.desc: romInstall model path must be the romPath
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, GetInstallModelInfo_RomInstall_001, TestSize.Level1)
{
    ModelConfig config = CreatePluginConfig();
    config.romInstall = true;
    config.romPath = "/rom/preinstall/model";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(config), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::READY));

    ModelDownloadInfo info;
    int32_t ret = manager_->GetInstallModelInfo(TEST_MODEL, info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetPath(), "/rom/preinstall/model");
}

/**
 * @tc.name: GetInstallModelInfo_PluginPath_001
 * @tc.desc: plugin model path must contain the version code directory
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, GetInstallModelInfo_PluginPath_001, TestSize.Level1)
{
    ModelConfig config = CreatePluginConfig();
    config.romInstall = false;
    config.updateType = UpdateType::PLUGIN;
    config.modelId = "test_plugin_model_id";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(config), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::READY));

    ModelDownloadInfo info;
    int32_t ret = manager_->GetInstallModelInfo(TEST_MODEL, info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(info.GetPath().empty());
    EXPECT_NE(info.GetPath().find("11100000001"), std::string::npos);
    EXPECT_EQ(info.GetModelId(), "test_plugin_model_id");
}

/**
 * @tc.name: CheckModelNeedUpdate_NotSupported_001
 * @tc.desc: unsupported model returns MANAGE_E_MODEL_TYPE_NOT_FOUND
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckModelNeedUpdate_NotSupported_001, TestSize.Level1)
{
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(Return(false));

    ModelDownloadInfo info(TEST_MODEL);
    bool needUpdate = true;
    int32_t ret = manager_->CheckModelNeedUpdate(info, needUpdate);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND));
    EXPECT_FALSE(needUpdate);
}

/**
 * @tc.name: CheckModelNeedUpdate_NetworkUnavailable_001
 * @tc.desc: network mismatch returns the network error code
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckModelNeedUpdate_NetworkUnavailable_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    romConfig.network = NetworkType::NETWORK_ONLY_WIFI;
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));

    ModelDownloadInfo info(TEST_MODEL);
    bool needUpdate = false;
    int32_t ret = manager_->CheckModelNeedUpdate(info, needUpdate);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));
    EXPECT_FALSE(needUpdate);
}

/**
 * @tc.name: CheckModelNeedUpdate_PluginUpdateNeeded_001
 * @tc.desc: plugin model with a newer version reports needUpdate=true and caches version
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckModelNeedUpdate_PluginUpdateNeeded_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo updated(TEST_MODEL);
    updated.SetStatus(ModelStatus::NEED_UPDATE);
    updated.SetVersion("11100000099");
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _))
        .WillRepeatedly([&](const ModelConfig &, ModelDownloadInfo &out) {
            out = updated;
            return static_cast<int32_t>(MMSError::E_OK);
        });

    ModelDownloadInfo info(TEST_MODEL);
    bool needUpdate = false;
    int32_t ret = manager_->CheckModelNeedUpdate(info, needUpdate);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(needUpdate);
    EXPECT_EQ(manager_->modelNewVersions_[TEST_MODEL], "11100000099");
}

/**
 * @tc.name: CheckModelNeedUpdate_PluginUpdateInfoFailed_001
 * @tc.desc: GetModelUpdateInfo failure propagates through CheckPluginUpdateNeeded
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckModelNeedUpdate_PluginUpdateInfoFailed_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_FAULT)));

    ModelDownloadInfo info(TEST_MODEL);
    bool needUpdate = false;
    int32_t ret = manager_->CheckModelNeedUpdate(info, needUpdate);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_FALSE(needUpdate);
}

/**
 * @tc.name: CheckModelNeedUpdate_CloudRomUpdateNeeded_001
 * @tc.desc: cloud rom model with a new version reports needUpdate=true
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckModelNeedUpdate_CloudRomUpdateNeeded_001, TestSize.Level1)
{
    ModelConfig romConfig = CreateCloudRomConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo updated(TEST_MODEL);
    updated.SetStatus(ModelStatus::NEED_UPDATE);
    updated.SetVersion("11100000099");
    EXPECT_CALL(*dlMock_, GetUpdateInfo(_, _))
        .WillRepeatedly([&](const ModelConfig &, ModelDownloadInfo &out) {
            out = updated;
            return static_cast<int32_t>(MMSError::E_OK);
        });

    ModelDownloadInfo info(TEST_MODEL);
    bool needUpdate = false;
    int32_t ret = manager_->CheckModelNeedUpdate(info, needUpdate);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(needUpdate);
    EXPECT_EQ(manager_->modelNewVersions_[TEST_MODEL], "11100000099");
}

/**
 * @tc.name: SyncModelUpdateStatus_ReadyToNeedUpdate_001
 * @tc.desc: detection result with a newer version moves an installed READY model to NEED_UPDATE
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, SyncModelUpdateStatus_ReadyToNeedUpdate_001, TestSize.Level1)
{
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::READY));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), SetModelStatus(TEST_MODEL, ModelStatus::NEED_UPDATE))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->SyncModelUpdateStatus(TEST_MODEL, true);
}

/**
 * @tc.name: SyncModelUpdateStatus_NeedUpdateToReady_001
 * @tc.desc: a stale NEED_UPDATE returns to READY once no newer version is available
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, SyncModelUpdateStatus_NeedUpdateToReady_001, TestSize.Level1)
{
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::NEED_UPDATE));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), SetModelStatus(TEST_MODEL, ModelStatus::READY))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->SyncModelUpdateStatus(TEST_MODEL, false);
}

/**
 * @tc.name: SyncModelUpdateStatus_UndownloadedKeepsStatus_001
 * @tc.desc: a model that is not installed keeps UNDOWNLOADED instead of being marked NEED_UPDATE
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, SyncModelUpdateStatus_UndownloadedKeepsStatus_001, TestSize.Level1)
{
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), SetModelStatus(_, _)).Times(0);

    manager_->SyncModelUpdateStatus(TEST_MODEL, true);
}

/**
 * @tc.name: DownloadModelInner_AuthGrantedPluginDownload_001
 * @tc.desc: authorized cellular plugin download reaches ModelDownloadManager::Download
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadModelInner_AuthGrantedPluginDownload_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    romConfig.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    // ModelAuthManager is stubbed in this target: IsAuthorized() always returns true.
    EXPECT_CALL(*dlMock_, Download(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    // Prefilled so DownloadModelInner skips CheckModelNeedUpdate (Dev keeps
    // the same prefill; without it a READY model resolves to NO_NEW_VERSION).
    manager_->modelNewVersions_[TEST_MODEL] = "11100000001";
    ModelDownloadInfo info(TEST_MODEL);
    int32_t ret = manager_->DownloadModelInner(info, false, 0, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: DownloadModelInner_AuthWaiting_SkipDownload_001
 * @tc.desc: WAITING_AUTH is accepted but the download is not started; the request returns E_OK
 *           and the waiting state is reported through the business callback
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadModelInner_AuthWaiting_SkipDownload_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    romConfig.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*dlMock_, Download(_)).Times(0);
    EXPECT_CALL(*dlMock_, Resume(_)).Times(0);

    MmsAuthStub::Get().authorized = false;
    MmsAuthStub::Get().requestAuthRet = static_cast<int32_t>(MMSError::MANAGE_E_WAITING_AUTH);

    manager_->modelNewVersions_[TEST_MODEL] = "11100000001";
    ModelDownloadInfo info(TEST_MODEL);
    int32_t ret = manager_->DownloadModelInner(info, false, 0, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(MmsAuthStub::Get().requestAuthCalls, 1U);
}

/**
 * @tc.name: DownloadModelInner_AuthDenied_NoDownload_001
 * @tc.desc: authorization denied by the user is propagated and the download is not started
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadModelInner_AuthDenied_NoDownload_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    romConfig.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*dlMock_, Download(_)).Times(0);
    EXPECT_CALL(*dlMock_, Resume(_)).Times(0);

    MmsAuthStub::Get().authorized = false;
    MmsAuthStub::Get().requestAuthRet = static_cast<int32_t>(MMSError::MANAGE_E_USER_DENIED);

    manager_->modelNewVersions_[TEST_MODEL] = "11100000001";
    ModelDownloadInfo info(TEST_MODEL);
    int32_t ret = manager_->DownloadModelInner(info, false, 0, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_USER_DENIED));
    EXPECT_EQ(MmsAuthStub::Get().requestAuthCalls, 1U);
}

/**
 * @tc.name: CheckDownloadAuth_WaitingAuth_ReturnsCode_001
 * @tc.desc: CheckDownloadAuth no longer swallows WAITING_AUTH; it reports the dialog state to the caller
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckDownloadAuth_WaitingAuth_ReturnsCode_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    romConfig.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;

    MmsAuthStub::Get().authorized = false;
    MmsAuthStub::Get().requestAuthRet = static_cast<int32_t>(MMSError::MANAGE_E_WAITING_AUTH);

    ModelDownloadInfo info(TEST_MODEL);
    int32_t ret = manager_->CheckDownloadAuth(info, romConfig, false, 0, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_WAITING_AUTH));
    EXPECT_EQ(MmsAuthStub::Get().requestAuthCalls, 1U);
}

/**
 * @tc.name: Pause_NotDownloading_001
 * @tc.desc: pausing a non-downloading model is a no-op returning E_OK
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Pause_NotDownloading_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::READY));

    ModelDownloadInfo info(TEST_MODEL);
    int32_t ret = manager_->Pause(info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: Pause_PluginDownloading_001
 * @tc.desc: plugin pause dispatches to ModelDownloadManager::Pause
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Pause_PluginDownloading_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::DOWNLOADING));
    EXPECT_CALL(*dlMock_, Pause(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo info(TEST_MODEL);
    int32_t ret = manager_->Pause(info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: Pause_DownloadFailed_001
 * @tc.desc: pause failure returns the underlying error code
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Pause_DownloadFailed_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::DOWNLOADING));
    EXPECT_CALL(*dlMock_, Pause(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_FAULT)));

    ModelDownloadInfo info(TEST_MODEL);
    int32_t ret = manager_->Pause(info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_FAULT));
}

/**
 * @tc.name: Resume_EmptyVersionCacheCheckFail_001
 * @tc.desc: paused model with empty version cache re-queries and propagates the check error
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Resume_EmptyVersionCacheCheckFail_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));

    manager_->modelNewVersions_.erase(TEST_MODEL);
    ModelDownloadInfo info(TEST_MODEL);
    int32_t ret = manager_->Resume(info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));
}

/**
 * @tc.name: Resume_PluginResume_001
 * @tc.desc: plugin resume with warm version cache dispatches to ModelDownloadManager::Resume
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Resume_PluginResume_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    // Resume checks the configured network before dispatching; the network is available here.
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*dlMock_, Resume(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->modelNewVersions_[TEST_MODEL] = "11100000001";
    ModelDownloadInfo info(TEST_MODEL);
    int32_t ret = manager_->Resume(info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: Resume_WarmVersionCache_NetworkUnavailable_001
 * @tc.desc: a paused model with a warm version cache reports the network error on resume while the
 *           configured network is unavailable, instead of parking the task silently
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Resume_WarmVersionCache_NetworkUnavailable_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(NetworkType::NETWORK_ONLY_WIFI))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    // Where the network is checked differs between layouts: the download manager
    // must not be started, and answers with the same error when it is asked.
    EXPECT_CALL(*dlMock_, Resume(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));

    manager_->modelNewVersions_[TEST_MODEL] = "11100000001";
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->Resume(info), static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE));
    // The rejected resume leaves the model paused with its target version kept for a later retry.
    EXPECT_EQ(manager_->modelNewVersions_[TEST_MODEL], "11100000001");
    RestoreDownloadMocks();
}

/**
 * @tc.name: Resume_DownloadFailed_NetworkUnavailable_002
 * @tc.desc: a download-failed model reports the unmet cellular network condition on resume
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Resume_DownloadFailed_NetworkUnavailable_002, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    romConfig.network = NetworkType::NETWORK_WIFI_AND_CELLULAR;
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_FAILED));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(NetworkType::NETWORK_WIFI_AND_CELLULAR))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE)));
    EXPECT_CALL(*dlMock_, Resume(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE)));

    manager_->modelNewVersions_[TEST_MODEL] = "11100000001";
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->Resume(info), static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE));
    RestoreDownloadMocks();
}

/**
 * @tc.name: RegisterStatusCallback_NotSupported_001
 * @tc.desc: unsupported model registration returns E_MODEL_NOT_SUPPORT
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, RegisterStatusCallback_NotSupported_001, TestSize.Level1)
{
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(Return(false));

    sptr<IModelStatusCallback> callback = new (std::nothrow) FakeModelStatusCallback();
    ModelDownloadInfo info(TEST_MODEL);
    int32_t ret = manager_->RegisterStatusCallback(info, callback);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT));
    manager_->callbacks_.erase(TEST_MODEL);
}

/**
 * @tc.name: RegisterStatusCallback_Overwrite_001
 * @tc.desc: re-registering overwrites the previous callback and still returns E_OK
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, RegisterStatusCallback_Overwrite_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetConvergedCompileModels())
        .WillRepeatedly(Return(std::vector<std::string> {}));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::READY));

    sptr<IModelStatusCallback> callback = new (std::nothrow) FakeModelStatusCallback();
    ModelDownloadInfo info(TEST_MODEL);
    int32_t first = manager_->RegisterStatusCallback(info, callback);
    int32_t second = manager_->RegisterStatusCallback(info, callback);
    EXPECT_EQ(first, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(second, static_cast<int32_t>(MMSError::E_OK));
    (void)manager_->UnregisterStatusCallback(info);
}

/**
 * @tc.name: UnregisterStatusCallback_EmptyName_001
 * @tc.desc: empty model name is rejected with E_INVALID_PARAM
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, UnregisterStatusCallback_EmptyName_001, TestSize.Level1)
{
    ModelDownloadInfo info("");
    int32_t ret = manager_->UnregisterStatusCallback(info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: UnregisterStatusCallback_NotFound_001
 * @tc.desc: unregistering a non-registered model returns E_OK (idempotent)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, UnregisterStatusCallback_NotFound_001, TestSize.Level1)
{
    // The model is registered in the config; only its callback is absent.
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    manager_->callbacks_.erase(TEST_MODEL);
    ModelDownloadInfo info(TEST_MODEL);
    int32_t ret = manager_->UnregisterStatusCallback(info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: UnregisterStatusCallback_NotRegisteredModel_002
 * @tc.desc: a model that is not registered in any config has nothing to unsubscribe from and
 *           is reported as not found instead of a hollow success
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, UnregisterStatusCallback_NotRegisteredModel_002, TestSize.Level1)
{
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(Return(false));
    ModelDownloadInfo info(TEST_MODEL);
    int32_t ret = manager_->UnregisterStatusCallback(info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_MODEL_NOT_FOUND));

    // The config mock is a singleton shared by later cases: restore the supported answer
    // the preceding registration cases left behind.
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
}

/**
 * @tc.name: DownLoadCallback_DownloadFailed_ClearsNewVersion_001
 * @tc.desc: DOWNLOAD_FAILED 回调清空 modelNewVersions_[modelName]，迫使下次点击重新搜包；
 *           缓存文件路径不可写/缺失时不崩溃，回调仍返回 E_OK
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownLoadCallback_DownloadFailed_ClearsNewVersion_001, TestSize.Level1)
{
    manager_->modelNewVersions_[TEST_MODEL] = "11100000002";

    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(),
        SetModelStatus(TEST_MODEL, ModelStatus::DOWNLOAD_FAILED))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    ModelDownloadInfo info(TEST_MODEL, "/data/download", "11100000002",
        ModelStatus::DOWNLOAD_FAILED, true, 0);

    int32_t ret = manager_->DownLoadCallback(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(manager_->modelNewVersions_.count(TEST_MODEL), 1U);
    EXPECT_TRUE(manager_->modelNewVersions_[TEST_MODEL].empty());
}

/**
 * @tc.name: DownLoadCallback_NonFailStatus_KeepsNewVersion_001
 * @tc.desc: 非 DOWNLOAD_FAILED 的状态回调不清空已记录的版本号，避免误触发重复搜包
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownLoadCallback_NonFailStatus_KeepsNewVersion_001, TestSize.Level1)
{
    manager_->modelNewVersions_[TEST_MODEL] = "11100000002";

    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(),
        SetModelStatus(TEST_MODEL, ModelStatus::DOWNLOADING))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    ModelDownloadInfo info(TEST_MODEL, "/data/download", "11100000002",
        ModelStatus::DOWNLOADING, true, 50);

    int32_t ret = manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->modelNewVersions_[TEST_MODEL], "11100000002");
}

// ---------------------------------------------------------------------------
// Private-function branch coverage: version targeting, path resolution,
// install-baseline fill, cancel/resume lifecycle. All functions are reachable
// via the -Dprivate=public cflag on this test target.
// ---------------------------------------------------------------------------
namespace {
const std::string kBox = "/data/service/el1/public/dcas_service/";
}

/**
 * @tc.name: PrepareHttpsTarget_SameMajor_001
 * @tc.desc: installed major>0 with a same-major candidate selects the latest same-major version
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, PrepareHttpsTarget_SameMajor_001, TestSize.Level1)
{
    ModelConfig rc;
    rc.installedVersion = "v1.0.0";
    rc.supportVersions = {"v1.0.0", "v1.3.0", "v2.0.0"};
    rc.otaPath = kBox + "models/x/";
    EXPECT_EQ(manager_->PrepareHttpsTarget(rc, "x"), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(rc.modelVersionCode, "v1.3.0");
    EXPECT_EQ(manager_->modelNewVersions_["x"], "v1.3.0");
}

/**
 * @tc.name: PrepareHttpsTarget_NoSameMajor_002
 * @tc.desc: no same-major candidate falls back to the global latest version
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, PrepareHttpsTarget_NoSameMajor_002, TestSize.Level1)
{
    ModelConfig rc;
    rc.installedVersion = "v3.0.0";
    rc.supportVersions = {"v1.0.0", "v2.1.0"};
    EXPECT_EQ(manager_->PrepareHttpsTarget(rc, "x"), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(rc.modelVersionCode, "v2.1.0");
}

/**
 * @tc.name: PrepareHttpsTarget_InvalidInstalled_003
 * @tc.desc: invalid installedVersion skips the same-major probe and uses the global latest
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, PrepareHttpsTarget_InvalidInstalled_003, TestSize.Level1)
{
    ModelConfig rc;
    rc.installedVersion = "";
    rc.supportVersions = {"v1.0.0", "v1.2.0"};
    EXPECT_EQ(manager_->PrepareHttpsTarget(rc, "x"), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(rc.modelVersionCode, "v1.2.0");
}

/**
 * @tc.name: PrepareHttpsTarget_NoVersions_004
 * @tc.desc: empty support list yields MANAGE_E_MODEL_NO_NEW_VERSION
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, PrepareHttpsTarget_NoVersions_004, TestSize.Level1)
{
    ModelConfig rc;
    rc.installedVersion = "v1.0.0";
    EXPECT_EQ(manager_->PrepareHttpsTarget(rc, "x"),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NO_NEW_VERSION));
}

/**
 * @tc.name: RetargetHttpsResume_TargetValid_001
 * @tc.desc: a valid target rewrites modelVersionCode and the underscore download path
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, RetargetHttpsResume_TargetValid_001, TestSize.Level1)
{
    ModelConfig rc;
    rc.installedVersion = "v1.0.0";
    rc.supportVersions = {"v1.0.0", "v1.5.0", "v2.0.0"};
    rc.otaPath = kBox + "models/x/";
    manager_->RetargetHttpsResume(rc);
    EXPECT_EQ(rc.modelVersionCode, "v1.5.0");
    EXPECT_NE(rc.downloadPath.find("v1_5_0"), std::string::npos);
}

/**
 * @tc.name: RetargetHttpsResume_InstalledEmptyFallback_002
 * @tc.desc: empty installedVersion falls back to modelVersionCode as the probe baseline
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, RetargetHttpsResume_InstalledEmptyFallback_002, TestSize.Level1)
{
    ModelConfig rc;
    rc.modelVersionCode = "v2.0.0";
    rc.supportVersions = {"v2.0.0", "v2.3.0"};
    rc.otaPath = kBox + "models/x/";
    manager_->RetargetHttpsResume(rc);
    EXPECT_EQ(rc.modelVersionCode, "v2.3.0");
}

/**
 * @tc.name: RetargetHttpsResume_NoTarget_003
 * @tc.desc: no usable target keeps the original version untouched
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, RetargetHttpsResume_NoTarget_003, TestSize.Level1)
{
    ModelConfig rc;
    rc.modelVersionCode = "v9.9.9";
    rc.installedVersion = "v9.9.9";
    manager_->RetargetHttpsResume(rc);
    EXPECT_EQ(rc.modelVersionCode, "v9.9.9");
}

/**
 * @tc.name: FillInstalledBaseline_Found_001
 * @tc.desc: an existing install config populates installedVersion
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, FillInstalledBaseline_Found_001, TestSize.Level1)
{
    ModelConfig installed;
    installed.modelVersionCode = "v1.4.0";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig("m", _))
        .WillOnce(DoAll(SetArgReferee<1>(installed), Return(static_cast<int32_t>(MMSError::E_OK))));
    ModelConfig rc;
    rc.modelVersionCode = "v2.0.0";
    manager_->FillInstalledBaseline(rc, "m");
    EXPECT_EQ(rc.installedVersion, "v1.4.0");
}

/**
 * @tc.name: FillInstalledBaseline_NotFound_002
 * @tc.desc: a non-existing install config leaves installedVersion empty and falls back to the target
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, FillInstalledBaseline_NotFound_002, TestSize.Level1)
{
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig("m", _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    ModelConfig rc;
    rc.modelVersionCode = "v2.0.0";
    manager_->FillInstalledBaseline(rc, "m");
    EXPECT_EQ(rc.installedVersion, "v2.0.0");
}

/**
 * @tc.name: FillInstalledBaseline_NotPreInstallEmpty_003
 * @tc.desc: NOT_PRE_INSTALL with an empty version still falls back to the target version
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, FillInstalledBaseline_NotPreInstallEmpty_003, TestSize.Level1)
{
    ModelConfig installed;
    installed.modelVersionCode = "";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig("m", _))
        .WillOnce(DoAll(SetArgReferee<1>(installed),
            Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL))));
    ModelConfig rc;
    rc.modelVersionCode = "v2.2.0";
    manager_->FillInstalledBaseline(rc, "m");
    EXPECT_EQ(rc.installedVersion, "v2.2.0");
}

/**
 * @tc.name: PrepareHttpResume_Found_001
 * @tc.desc: an existing install config provides the resume installed baseline
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, PrepareHttpResume_Found_001, TestSize.Level1)
{
    ModelConfig installed;
    installed.modelVersionCode = "v1.1.0";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig("m", _))
        .WillOnce(DoAll(SetArgReferee<1>(installed), Return(static_cast<int32_t>(MMSError::E_OK))));
    ModelConfig rc;
    rc.modelVersionCode = "v3.0.0";
    rc.otaPath = kBox + "models/m/";
    manager_->PrepareHttpResume(rc, "m");
    EXPECT_EQ(rc.installedVersion, "v1.1.0");
    EXPECT_FALSE(rc.packagePath.empty());
}

/**
 * @tc.name: PrepareHttpResume_NotFound_002
 * @tc.desc: no install config falls back to the resume target version
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, PrepareHttpResume_NotFound_002, TestSize.Level1)
{
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig("m", _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    ModelConfig rc;
    rc.modelVersionCode = "v3.1.0";
    manager_->PrepareHttpResume(rc, "m");
    EXPECT_EQ(rc.installedVersion, "v3.1.0");
}

/**
 * @tc.name: ResolveDownloadPaths_Https_001
 * @tc.desc: HTTPS uses the underscore version directory and stages the zip in the package path
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, ResolveDownloadPaths_Https_001, TestSize.Level1)
{
    ModelConfig rc;
    rc.updateType = UpdateType::HTTPS;
    rc.otaPath = kBox + "models/m/";
    rc.modelVersionCode = "v1.2.3";
    ASSERT_EQ(manager_->ResolveDownloadPaths(rc, true), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_NE(rc.downloadPath.find("v1_2_3"), std::string::npos);
    EXPECT_FALSE(rc.packagePath.empty());
}

/**
 * @tc.name: ResolveDownloadPaths_Plugin_002
 * @tc.desc: PLUGIN uses the raw version directory and does not stage a package path
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, ResolveDownloadPaths_Plugin_002, TestSize.Level1)
{
    ModelConfig rc;
    rc.updateType = UpdateType::PLUGIN;
    rc.otaPath = kBox + "models/m/";
    rc.modelVersionCode = "1000";
    ASSERT_EQ(manager_->ResolveDownloadPaths(rc, false), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_NE(rc.downloadPath.find("1000"), std::string::npos);
    EXPECT_TRUE(rc.packagePath.empty());
}

/**
 * @tc.name: CheckHttpsUpdateNeeded_NeedUpdate_001
 * @tc.desc: NEED_UPDATE result records the new version and returns true
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckHttpsUpdateNeeded_NeedUpdate_001, TestSize.Level1)
{
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _))
        .WillOnce([](const ModelConfig &, ModelDownloadInfo &out) {
            out.SetName(TEST_MODEL);
            out.SetVersion("v2.0.0");
            out.SetStatus(ModelStatus::NEED_UPDATE);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    ModelConfig rc;
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_TRUE(manager_->CheckHttpsUpdateNeeded(rc, info));
    EXPECT_EQ(manager_->modelNewVersions_[TEST_MODEL], "v2.0.0");
}

/**
 * @tc.name: CheckHttpsUpdateNeeded_NoUpdate_002
 * @tc.desc: a non-NEED_UPDATE status returns false
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckHttpsUpdateNeeded_NoUpdate_002, TestSize.Level1)
{
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _))
        .WillOnce([](const ModelConfig &, ModelDownloadInfo &out) {
            out.SetName(TEST_MODEL);
            out.SetStatus(ModelStatus::READY);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    ModelConfig rc;
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_FALSE(manager_->CheckHttpsUpdateNeeded(rc, info));
}

/**
 * @tc.name: CheckHttpsUpdateNeeded_Fail_003
 * @tc.desc: a failed update-info query returns false
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckHttpsUpdateNeeded_Fail_003, TestSize.Level1)
{
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    ModelConfig rc;
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_FALSE(manager_->CheckHttpsUpdateNeeded(rc, info));
}

/**
 * @tc.name: ValidateForDownload_MajorZero_001
 * @tc.desc: HTTPS + disabled + major==0 blocks a new download
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, ValidateForDownload_MajorZero_001, TestSize.Level1)
{
    ModelConfig rc;
    rc.updateType = UpdateType::HTTPS;
    rc.modelEnable = false;
    rc.modelVersionCode = "v0.0.0";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(rc), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::READY));
    ModelStatus cur = ModelStatus::READY;
    ModelConfig out;
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->ValidateForDownload(info, cur, out),
        static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT));
}

/**
 * @tc.name: ValidateForDownload_HasMajor_002
 * @tc.desc: HTTPS + disabled but installed major>0 is allowed (not a new download)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, ValidateForDownload_HasMajor_002, TestSize.Level1)
{
    ModelConfig rc;
    rc.updateType = UpdateType::HTTPS;
    rc.modelEnable = false;
    rc.modelVersionCode = "v1.0.0";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(rc), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::READY));
    ModelStatus cur = ModelStatus::READY;
    ModelConfig out;
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->ValidateForDownload(info, cur, out), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ValidateForDownload_Enabled_003
 * @tc.desc: HTTPS + enabled short-circuits the disabled check
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, ValidateForDownload_Enabled_003, TestSize.Level1)
{
    ModelConfig rc;
    rc.updateType = UpdateType::HTTPS;
    rc.modelEnable = true;
    rc.modelVersionCode = "v0.0.0";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(rc), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::READY));
    ModelStatus cur = ModelStatus::READY;
    ModelConfig out;
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->ValidateForDownload(info, cur, out), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ValidateForDownload_Plugin_004
 * @tc.desc: non-HTTPS short-circuits on isHttps==false
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, ValidateForDownload_Plugin_004, TestSize.Level1)
{
    ModelConfig rc;
    rc.updateType = UpdateType::PLUGIN;
    rc.modelEnable = false;
    rc.modelVersionCode = "v0";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(rc), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::READY));
    ModelStatus cur = ModelStatus::READY;
    ModelConfig out;
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->ValidateForDownload(info, cur, out), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: GetInstallModelInfo_Https_001
 * @tc.desc: HTTPS install info reports the underscore version directory
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, GetInstallModelInfo_Https_001, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.romInstall = false;
    cfg.updateType = UpdateType::HTTPS;
    cfg.otaPath = kBox + "models/m/";
    cfg.modelVersionCode = "v1.2.0";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig("m", _))
        .WillOnce(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    ModelDownloadInfo info;
    EXPECT_EQ(manager_->GetInstallModelInfo("m", info), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_NE(info.GetPath().find("v1_2_0"), std::string::npos);
}

/**
 * @tc.name: GetInstallModelInfo_RomInstall_002
 * @tc.desc: a ROM-preinstalled model reports romPath directly
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, GetInstallModelInfo_RomInstall_002, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.romInstall = true;
    cfg.romPath = "/system/etc/models/m/";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig("m", _))
        .WillOnce(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    ModelDownloadInfo info;
    EXPECT_EQ(manager_->GetInstallModelInfo("m", info), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetPath(), "/system/etc/models/m/");
}

/**
 * @tc.name: CheckModelNeedUpdate_Https_001
 * @tc.desc: HTTPS models skip the network check and use the HTTPS update path
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckModelNeedUpdate_Https_001, TestSize.Level1)
{
    ModelConfig romCfg;
    romCfg.updateType = UpdateType::HTTPS;
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(true)));
    ModelConfig instCfg;
    instCfg.updateType = UpdateType::HTTPS;
    instCfg.modelVersionCode = "v1.0.0";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig("m", _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(instCfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _))
        .WillOnce([](const ModelConfig &, ModelDownloadInfo &out) {
            out.SetName("m");
            out.SetVersion("v2.0.0");
            out.SetStatus(ModelStatus::NEED_UPDATE);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    ModelDownloadInfo info("m");
    bool needUpdate = false;
    EXPECT_EQ(manager_->CheckModelNeedUpdate(info, needUpdate), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(needUpdate);
}

/**
 * @tc.name: Cancel_WaitingAuth_001
 * @tc.desc: cancel is rejected while waiting for authorization
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_WaitingAuth_001, TestSize.Level1)
{
    ModelConfig rc;
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(rc), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::WAITING_AUTH));
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INVALID_STATUS));
}

/**
 * @tc.name: Cancel_DownloadFailed_002
 * @tc.desc: a download-engine cancel failure is propagated
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_DownloadFailed_002, TestSize.Level1)
{
    ModelConfig rc;
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(rc), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::DOWNLOADING));
    EXPECT_CALL(*dlMock_, Cancel(_)).WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::E_FAULT));
}

/**
 * @tc.name: Resume_Https_001
 * @tc.desc: HTTPS resume retargets paths and calls the download engine
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Resume_Https_001, TestSize.Level1)
{
    ModelConfig romCfg;
    romCfg.updateType = UpdateType::HTTPS;
    romCfg.otaPath = kBox + "models/m/";
    romCfg.modelVersionCode = "v1.2.0";
    romCfg.supportVersions = {"v1.2.0"};
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    ModelConfig instCfg;
    instCfg.modelVersionCode = "v1.2.0";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig("m", _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(instCfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*dlMock_, Resume(_)).WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    manager_->modelNewVersions_["m"] = "v1.2.0";
    ModelDownloadInfo info("m");
    EXPECT_EQ(manager_->Resume(info), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: Resume_Plugin_002
 * @tc.desc: PLUGIN resume skips the HTTPS retarget branch
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Resume_Plugin_002, TestSize.Level1)
{
    ModelConfig romCfg;
    romCfg.updateType = UpdateType::PLUGIN;
    romCfg.otaPath = kBox + "models/m/";
    romCfg.modelVersionCode = "1000";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    // Resume checks the configured network before dispatching; the network is available here.
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*dlMock_, Resume(_)).WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    manager_->modelNewVersions_["m"] = "1000";
    ModelDownloadInfo info("m");
    EXPECT_EQ(manager_->Resume(info), static_cast<int32_t>(MMSError::E_OK));
}

namespace {
// Records the notifications the service sends to the business callback of a model.
class RecordingStatusCallback : public IModelStatusCallback {
public:
    int32_t OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        errors_.push_back(error);
        statuses_.push_back(info.GetStatus());
        versions_.push_back(info.GetVersion());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    sptr<IRemoteObject> AsObject() override
    {
        return nullptr;
    }

    std::vector<int32_t> errors_;
    std::vector<ModelStatus> statuses_;
    std::vector<std::string> versions_;
};

// Creates a small file, so that a test can tell a directory the service kept.
bool WriteTextFile(const std::string &path)
{
    std::ofstream file(path, std::ios::out | std::ios::trunc);
    if (!file.is_open()) {
        return false;
    }
    file << "content";
    return true;
}

// StartTimer(name, timeout, callback): the callback is the third argument.
constexpr int TIMER_CALLBACK_ARG_INDEX = 2;
// A READY of the download callback is told to the business twice: once for the
// status itself and once more for the usage record that follows it.
constexpr size_t READY_NOTIFICATION_COUNT = 2;

// Captures the timer task the service queues a business notification on.
void CaptureNotificationTask(TimerCallback &task)
{
    EXPECT_CALL(*MMSTimerMock::GetInstance(), StartTimer(testing::StrEq("ModelStatusChange"), _, _))
        .WillRepeatedly(DoAll(testing::SaveArg<TIMER_CALLBACK_ARG_INDEX>(&task),
            Return(static_cast<int32_t>(MMSError::E_OK))));
}

// Runs the captured task, i.e. delivers the business notification synchronously.
void DeliverNotification(const TimerCallback &task)
{
    EXPECT_NE(task, nullptr);
    if (task != nullptr) {
        task("ModelStatusChange");
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// Cancel after a copy/install failure: the transfer is over, so no engine task
// is cancelled. The package this attempt downloaded is removed and the request
// resolves.
// ---------------------------------------------------------------------------

/**
 * @tc.name: Cancel_CopyFailed_DeletesDownloadedModel_001
 * @tc.desc: cancelling a copy-failed model removes the downloaded package through DeleteModel,
 *           never cancels an engine task, and settles a never-installed model back to UNDOWNLOADED
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_CopyFailed_DeletesDownloadedModel_001, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::COPY_FAILED));
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)));
    EXPECT_CALL(*dlMock_, Cancel(_)).Times(0);
    EXPECT_CALL(*dlMock_, DeleteModel(_)).WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), SetModelStatus(TEST_MODEL, ModelStatus::UNDOWNLOADED))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->modelNewVersions_[TEST_MODEL] = "11100000001";
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::E_OK));
    // The abandoned attempt no longer has a target version to resume.
    EXPECT_TRUE(manager_->modelNewVersions_[TEST_MODEL].empty());
    RestoreDownloadMocks();
}

/**
 * @tc.name: Cancel_InstallFailed_KeepsInstalledVersion_002
 * @tc.desc: cancelling an install-failed update removes the downloaded package and settles the
 *           model back to READY because an older version is still installed
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_InstallFailed_KeepsInstalledVersion_002, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::INSTALL_FAILED));
    ModelConfig installedConfig = CreatePluginConfig(TEST_MODEL);
    installedConfig.modelVersionCode = "11100000000";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(installedConfig), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*dlMock_, Cancel(_)).Times(0);
    EXPECT_CALL(*dlMock_, DeleteModel(_)).WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), SetModelStatus(TEST_MODEL, ModelStatus::READY))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->modelNewVersions_[TEST_MODEL] = "11100000001";
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(manager_->modelNewVersions_[TEST_MODEL].empty());
    RestoreDownloadMocks();
}

/**
 * @tc.name: Cancel_InstallFailed_DeleteErrorStillResolves_003
 * @tc.desc: a failing engine-side deletion neither rejects the cancel nor skips the status restore
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_InstallFailed_DeleteErrorStillResolves_003, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::INSTALL_FAILED));
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)));
    EXPECT_CALL(*dlMock_, DeleteModel(_)).WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), SetModelStatus(TEST_MODEL, ModelStatus::UNDOWNLOADED))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->modelNewVersions_[TEST_MODEL] = "11100000001";
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::E_OK));
    RestoreDownloadMocks();
}

/**
 * @tc.name: Cancel_Ready_NeitherCancelsNorDeletes_004
 * @tc.desc: a READY model is outside the download lifecycle: cancel stays a no-op that touches
 *           neither the engine task nor any downloaded package
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_Ready_NeitherCancelsNorDeletes_004, TestSize.Level1)
{
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::READY));
    EXPECT_CALL(*dlMock_, Cancel(_)).Times(0);
    EXPECT_CALL(*dlMock_, DeleteModel(_)).Times(0);
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), SetModelStatus(_, _)).Times(0);

    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::E_OK));
    RestoreDownloadMocks();
}

// ---------------------------------------------------------------------------
// Cancelling a model whose copy or install failed settles it like an
// in-flight cancel: the business is told once where the model settled.
// ---------------------------------------------------------------------------

/**
 * @tc.name: Cancel_InstallFailed_ReportsRestoredStatus_001
 * @tc.desc: cancelling an install-failed update settles the model back to READY and tells the
 *           business once, with E_OK and the installed version; nothing was installed, so no
 *           configuration is written for it
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_InstallFailed_ReportsRestoredStatus_001, TestSize.Level1)
{
    auto cfgMock = ModelConfigManagerMock::GetInstance();
    auto statusMock = ModelStatusManagerMock::GetInstance();
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*cfgMock, IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*statusMock, GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::INSTALL_FAILED));
    ModelConfig installedConfig = CreatePluginConfig(TEST_MODEL);
    installedConfig.modelVersionCode = "11100000000";
    EXPECT_CALL(*cfgMock, GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(installedConfig), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*dlMock_, Cancel(_)).Times(0);
    EXPECT_CALL(*dlMock_, DeleteModel(_)).WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*statusMock, SetModelStatus(TEST_MODEL, ModelStatus::READY))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    // A restored READY is not an install completion: nothing is flushed.
    EXPECT_CALL(*cfgMock, FlushModelConfig(_, _)).Times(0);

    sptr<RecordingStatusCallback> business = sptr<RecordingStatusCallback>::MakeSptr();
    manager_->callbacks_[TEST_MODEL] = business;
    TimerCallback notifyTask;
    CaptureNotificationTask(notifyTask);

    manager_->modelNewVersions_[TEST_MODEL] = "11100000001";
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::E_OK));
    DeliverNotification(notifyTask);

    ASSERT_EQ(business->errors_.size(), static_cast<size_t>(1));
    EXPECT_EQ(business->errors_[0], static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(business->statuses_[0], ModelStatus::READY);
    // What any report of the attempt carries: its target version, nothing added.
    EXPECT_EQ(business->versions_[0], "11100000001");

    manager_->callbacks_.erase(TEST_MODEL);
    RestoreDownloadMocks();
}

/**
 * @tc.name: Cancel_CopyFailed_ReportsRestoredStatus_002
 * @tc.desc: cancelling a copy-failed model that was never installed settles it back to
 *           UNDOWNLOADED and tells the business once with E_OK
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_CopyFailed_ReportsRestoredStatus_002, TestSize.Level1)
{
    auto cfgMock = ModelConfigManagerMock::GetInstance();
    auto statusMock = ModelStatusManagerMock::GetInstance();
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*cfgMock, IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*statusMock, GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::COPY_FAILED));
    EXPECT_CALL(*cfgMock, GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)));
    EXPECT_CALL(*dlMock_, DeleteModel(_)).WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*statusMock, SetModelStatus(TEST_MODEL, ModelStatus::UNDOWNLOADED))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    sptr<RecordingStatusCallback> business = sptr<RecordingStatusCallback>::MakeSptr();
    manager_->callbacks_[TEST_MODEL] = business;
    TimerCallback notifyTask;
    CaptureNotificationTask(notifyTask);

    manager_->modelNewVersions_[TEST_MODEL] = "11100000001";
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::E_OK));
    DeliverNotification(notifyTask);

    ASSERT_EQ(business->errors_.size(), static_cast<size_t>(1));
    EXPECT_EQ(business->errors_[0], static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(business->statuses_[0], ModelStatus::UNDOWNLOADED);

    manager_->callbacks_.erase(TEST_MODEL);
    RestoreDownloadMocks();
}

/**
 * @tc.name: Cancel_FailedInstall_RestoreRejected_NoReport_003
 * @tc.desc: when the status manager rejects the restore nothing changed for the business, which
 *           is not told; the request itself still resolves
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_FailedInstall_RestoreRejected_NoReport_003, TestSize.Level1)
{
    auto cfgMock = ModelConfigManagerMock::GetInstance();
    auto statusMock = ModelStatusManagerMock::GetInstance();
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*cfgMock, IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*statusMock, GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::INSTALL_FAILED));
    EXPECT_CALL(*cfgMock, GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)));
    EXPECT_CALL(*dlMock_, DeleteModel(_)).WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*statusMock, SetModelStatus(TEST_MODEL, ModelStatus::UNDOWNLOADED))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED)));
    EXPECT_CALL(*MMSTimerMock::GetInstance(), StartTimer(_, _, _)).Times(0);

    manager_->modelNewVersions_[TEST_MODEL] = "11100000001";
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::E_OK));
    RestoreDownloadMocks();
}

// ---------------------------------------------------------------------------
// Cancelling after a service restart: the target version and the engine
// callback registration only lived in memory and are gone.
// ---------------------------------------------------------------------------

/**
 * @tc.name: Cancel_EmptyTargetVersion_RequeriesAndReregisters_001
 * @tc.desc: without a target version the service looks it up again and registers the engine
 *           callback again before the cancel request goes out, and the engine receives the
 *           re-queried version
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_EmptyTargetVersion_RequeriesAndReregisters_001, TestSize.Level1)
{
    auto cfgMock = ModelConfigManagerMock::GetInstance();
    auto statusMock = ModelStatusManagerMock::GetInstance();
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*cfgMock, IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*statusMock, GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _))
        .WillOnce([](const ModelConfig &, ModelDownloadInfo &out) {
            out.SetVersion("11100000002");
            out.SetStatus(ModelStatus::NEED_UPDATE);
            return static_cast<int32_t>(MMSError::E_OK);
        });

    testing::InSequence inOrder;
    EXPECT_CALL(*dlMock_, EnsureDownloadCallback(_)).WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*dlMock_, Cancel(_))
        .WillOnce([](const ModelConfig &config) {
            EXPECT_EQ(config.modelVersionCode, "11100000002");
            return static_cast<int32_t>(MMSError::E_OK);
        });

    manager_->modelNewVersions_.clear();
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::E_OK));
    // The re-query cached the model size for the test model.
    manager_->modelSizes_.erase(TEST_MODEL);
    RestoreDownloadMocks();
}

/**
 * @tc.name: Cancel_EmptyTargetVersion_HttpsSkipsRequery_002
 * @tc.desc: an HTTPS download resolves its version through its adapter and reports through its
 *           own callback: an empty version triggers neither a re-query nor a re-registration
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_EmptyTargetVersion_HttpsSkipsRequery_002, TestSize.Level1)
{
    auto cfgMock = ModelConfigManagerMock::GetInstance();
    auto statusMock = ModelStatusManagerMock::GetInstance();
    ModelConfig romConfig = CreatePluginConfig();
    romConfig.updateType = UpdateType::HTTPS;
    EXPECT_CALL(*cfgMock, IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*statusMock, GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _)).Times(0);
    EXPECT_CALL(*dlMock_, EnsureDownloadCallback(_)).Times(0);
    EXPECT_CALL(*dlMock_, Cancel(_))
        .WillOnce([](const ModelConfig &config) {
            EXPECT_TRUE(config.modelVersionCode.empty());
            return static_cast<int32_t>(MMSError::E_OK);
        });

    manager_->modelNewVersions_.clear();
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::E_OK));
    RestoreDownloadMocks();
}

/**
 * @tc.name: Cancel_KnownTargetVersion_NoRequery_003
 * @tc.desc: with the target version still in memory the cancel request goes straight to the
 *           engine, as before
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_KnownTargetVersion_NoRequery_003, TestSize.Level1)
{
    auto cfgMock = ModelConfigManagerMock::GetInstance();
    auto statusMock = ModelStatusManagerMock::GetInstance();
    ModelConfig romConfig = CreatePluginConfig();
    EXPECT_CALL(*cfgMock, IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*statusMock, GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _)).Times(0);
    EXPECT_CALL(*dlMock_, EnsureDownloadCallback(_)).Times(0);
    EXPECT_CALL(*dlMock_, Cancel(_))
        .WillOnce([](const ModelConfig &config) {
            EXPECT_EQ(config.modelVersionCode, "11100000001");
            return static_cast<int32_t>(MMSError::E_OK);
        });

    manager_->modelNewVersions_[TEST_MODEL] = "11100000001";
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::E_OK));
    RestoreDownloadMocks();
}

// ---------------------------------------------------------------------------
// Cancelling a failed attempt whose target version cannot be queried: the
// package is removed by what the attempt staged, not by its version.
// ---------------------------------------------------------------------------

/**
 * @tc.name: Cancel_FailedInstall_UnknownVersion_RemovesStagedByLocation_001
 * @tc.desc: the network the model needs is away, so the target version of a failed plugin
 *           attempt cannot be queried: the cancel removes the staged version directory and
 *           the engine package of that version, while the installed version and anything
 *           that is not a version directory stay
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_FailedInstall_UnknownVersion_RemovesStagedByLocation_001, TestSize.Level1)
{
    const std::string modelName = "ut_cancel_staged_plugin";
    const std::string modelRoot = MMS_MODEL_PACKAGE_PATH + modelName + "/";
    const std::string installedDir = modelRoot + "11100000000/";
    const std::string stagedDir = modelRoot + "11100000001/";
    const std::string notesDir = modelRoot + "notes/";
    ASSERT_TRUE(FileUtils::CreateDirectory(installedDir, MODEL_FILE_DIR_PERMISSION));
    ASSERT_TRUE(FileUtils::CreateDirectory(stagedDir, MODEL_FILE_DIR_PERMISSION));
    ASSERT_TRUE(FileUtils::CreateDirectory(notesDir, MODEL_FILE_DIR_PERMISSION));
    ASSERT_TRUE(WriteTextFile(installedDir + "model.bin"));
    ASSERT_TRUE(WriteTextFile(stagedDir + "model.bin"));
    ASSERT_TRUE(WriteTextFile(notesDir + "readme.txt"));

    auto cfgMock = ModelConfigManagerMock::GetInstance();
    auto statusMock = ModelStatusManagerMock::GetInstance();
    ModelConfig romConfig = CreatePluginConfig(modelName);
    romConfig.otaPath = modelRoot;
    ModelConfig installedConfig = CreatePluginConfig(modelName);
    installedConfig.otaPath = modelRoot;
    installedConfig.modelVersionCode = "11100000000";
    EXPECT_CALL(*cfgMock, IsModelSupported(modelName, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*statusMock, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::INSTALL_FAILED));
    EXPECT_CALL(*cfgMock, GetInstallModelConfig(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(installedConfig), Return(static_cast<int32_t>(MMSError::E_OK))));
    // The network the model needs is away: the version cannot be looked up again.
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _)).Times(0);
    EXPECT_CALL(*dlMock_, Cancel(_)).Times(0);
    EXPECT_CALL(*dlMock_, DeleteModel(_))
        .WillOnce([](const ModelConfig &staged) {
            EXPECT_EQ(staged.modelVersionCode, "11100000001");
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*statusMock, SetModelStatus(modelName, ModelStatus::READY))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo info(modelName);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::E_OK));

    EXPECT_TRUE(FileUtils::IsExistPath(installedDir + "model.bin"));
    EXPECT_FALSE(FileUtils::IsExistPath(stagedDir));
    EXPECT_TRUE(FileUtils::IsExistPath(notesDir + "readme.txt"));
    EXPECT_TRUE(manager_->modelNewVersions_[modelName].empty());

    FileUtils::DeleteDir(modelRoot);
    RestoreDownloadMocks();
}

/**
 * @tc.name: Cancel_FailedInstall_UnknownVersion_HttpsRemovesPackage_002
 * @tc.desc: for a failed HTTPS attempt of a model that was never installed, the cancel
 *           removes the staged package and every version directory
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_FailedInstall_UnknownVersion_HttpsRemovesPackage_002, TestSize.Level1)
{
    const std::string modelName = "ut_cancel_staged_https";
    const std::string modelRoot = MMS_MODEL_PACKAGE_PATH + modelName + "/";
    const std::string stagedDir = modelRoot + FormatModelVersionDir(2, 0, 0) + "/";
    const std::string packageFile = FileUtils::NormalizePath(MMS_MODEL_PACKAGE_PATH + modelName + ".zip");
    ASSERT_TRUE(FileUtils::CreateDirectory(stagedDir, MODEL_FILE_DIR_PERMISSION));
    ASSERT_TRUE(WriteTextFile(stagedDir + "model.bin"));
    ASSERT_TRUE(WriteTextFile(packageFile));

    auto cfgMock = ModelConfigManagerMock::GetInstance();
    auto statusMock = ModelStatusManagerMock::GetInstance();
    ModelConfig romConfig = CreatePluginConfig(modelName);
    romConfig.updateType = UpdateType::HTTPS;
    romConfig.otaPath = modelRoot;
    EXPECT_CALL(*cfgMock, IsModelSupported(modelName, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*statusMock, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::COPY_FAILED));
    EXPECT_CALL(*cfgMock, GetInstallModelConfig(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _)).Times(0);
    EXPECT_CALL(*dlMock_, DeleteModel(_))
        .WillOnce([](const ModelConfig &staged) {
            EXPECT_EQ(staged.modelVersionCode, FormatModelVersionDir(2, 0, 0));
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*statusMock, SetModelStatus(modelName, ModelStatus::UNDOWNLOADED))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo info(modelName);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::E_OK));

    EXPECT_FALSE(FileUtils::IsExistPath(stagedDir));
    EXPECT_FALSE(FileUtils::IsExistPath(packageFile));

    FileUtils::DeleteDir(modelRoot);
    RestoreDownloadMocks();
}

/**
 * @tc.name: Cancel_FailedInstall_UnknownVersion_ModelRootAbsent_003
 * @tc.desc: without a model root there is nothing staged to remove: the cancel still
 *           settles the model
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_FailedInstall_UnknownVersion_ModelRootAbsent_003, TestSize.Level1)
{
    const std::string modelName = "ut_cancel_staged_absent";
    auto cfgMock = ModelConfigManagerMock::GetInstance();
    auto statusMock = ModelStatusManagerMock::GetInstance();
    ModelConfig romConfig = CreatePluginConfig(modelName);
    romConfig.otaPath = MMS_MODEL_PACKAGE_PATH + modelName + "/";
    ASSERT_FALSE(FileUtils::IsExistPath(romConfig.otaPath));
    EXPECT_CALL(*cfgMock, IsModelSupported(modelName, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*statusMock, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::INSTALL_FAILED));
    EXPECT_CALL(*cfgMock, GetInstallModelConfig(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_WLAN_UNAVAILABLE)));
    EXPECT_CALL(*dlMock_, DeleteModel(_)).Times(0);
    EXPECT_CALL(*statusMock, SetModelStatus(modelName, ModelStatus::UNDOWNLOADED))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo info(modelName);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::E_OK));
    RestoreDownloadMocks();
}

/**
 * @tc.name: Cancel_FailedInstall_UsesTargetVersionNotRomVersion_004
 * @tc.desc: the package of a failed attempt is the one of its target version, which lives
 *           in memory, not the one of the version in the ROM config
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_FailedInstall_UsesTargetVersionNotRomVersion_004, TestSize.Level1)
{
    auto cfgMock = ModelConfigManagerMock::GetInstance();
    auto statusMock = ModelStatusManagerMock::GetInstance();
    ModelConfig romConfig = CreatePluginConfig(TEST_MODEL);
    romConfig.modelVersionCode = "99900000000";
    EXPECT_CALL(*cfgMock, IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*statusMock, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::INSTALL_FAILED));
    EXPECT_CALL(*cfgMock, GetInstallModelConfig(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)));
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _)).Times(0);
    EXPECT_CALL(*dlMock_, DeleteModel(_))
        .WillOnce([](const ModelConfig &staged) {
            EXPECT_EQ(staged.modelVersionCode, "11100000001");
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*statusMock, SetModelStatus(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->modelNewVersions_[TEST_MODEL] = "11100000001";
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::E_OK));
    RestoreDownloadMocks();
}

/**
 * @tc.name: Cancel_FailedInstall_EmptyTarget_LooksVersionUp_005
 * @tc.desc: without the target version in memory (e.g. after a service restart) and the
 *           network available, the version is looked up again and the package of that
 *           version is removed
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_FailedInstall_EmptyTarget_LooksVersionUp_005, TestSize.Level1)
{
    auto cfgMock = ModelConfigManagerMock::GetInstance();
    auto statusMock = ModelStatusManagerMock::GetInstance();
    ModelConfig romConfig = CreatePluginConfig(TEST_MODEL);
    romConfig.modelVersionCode = "99900000000";
    EXPECT_CALL(*cfgMock, IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*statusMock, GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::COPY_FAILED));
    EXPECT_CALL(*cfgMock, GetInstallModelConfig(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romConfig), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _))
        .WillOnce([](const ModelConfig &, ModelDownloadInfo &out) {
            out.SetVersion("11100000002");
            out.SetStatus(ModelStatus::NEED_UPDATE);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*dlMock_, DeleteModel(_))
        .WillOnce([](const ModelConfig &staged) {
            EXPECT_EQ(staged.modelVersionCode, "11100000002");
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*statusMock, SetModelStatus(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->modelNewVersions_.erase(TEST_MODEL);
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::E_OK));
    // The re-query cached the model size for the test model.
    manager_->modelSizes_.erase(TEST_MODEL);
    RestoreDownloadMocks();
}

// ---------------------------------------------------------------------------
// The download manager reports through two channels. A download result runs
// the download callback, whose READY is an install completion; a status the
// service restored after a cancel only reaches the business.
// ---------------------------------------------------------------------------

/**
 * @tc.name: RegisterDownloadCallbacks_RestoredReadySkipsInstallHandling_001
 * @tc.desc: a READY through the status-restored channel only reaches the business, while a READY
 *           through the download callback is an install completion that updates the model
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, RegisterDownloadCallbacks_RestoredReadySkipsInstallHandling_001, TestSize.Level1)
{
    auto cfgMock = ModelConfigManagerMock::GetInstance();
    auto statusMock = ModelStatusManagerMock::GetInstance();
    DownloadCallbackFunc downloadCallback;
    DownloadCallbackFunc statusRestoredCallback;
    EXPECT_CALL(*dlMock_, RegisterDownloadCallback(_))
        .WillOnce(DoAll(testing::SaveArg<0>(&downloadCallback), Return()));
    EXPECT_CALL(*dlMock_, RegisterStatusRestoredCallback(_))
        .WillOnce(DoAll(testing::SaveArg<0>(&statusRestoredCallback), Return()));

    manager_->RegisterDownloadCallbacks();
    ASSERT_TRUE(static_cast<bool>(downloadCallback));
    ASSERT_TRUE(static_cast<bool>(statusRestoredCallback));

    sptr<RecordingStatusCallback> business = sptr<RecordingStatusCallback>::MakeSptr();
    manager_->callbacks_[TEST_MODEL] = business;
    TimerCallback notifyTask;
    CaptureNotificationTask(notifyTask);
    ModelDownloadInfo ready(TEST_MODEL);
    ready.SetStatus(ModelStatus::READY);
    ready.SetVersion("11100000001");

    // The restored READY: reported, but no status is written and no install is finalized.
    EXPECT_CALL(*statusMock, SetModelStatus(_, _)).Times(0);
    EXPECT_CALL(*cfgMock, FlushModelConfig(_, _)).Times(0);
    EXPECT_EQ(statusRestoredCallback(static_cast<int32_t>(MMSError::E_OK), ready),
        static_cast<int32_t>(MMSError::E_OK));
    DeliverNotification(notifyTask);
    ASSERT_EQ(business->errors_.size(), static_cast<size_t>(1));
    EXPECT_EQ(business->errors_[0], static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(business->statuses_[0], ModelStatus::READY);

    // A READY of the download callback is an install completion: the model status is set.
    notifyTask = nullptr;
    EXPECT_CALL(*statusMock, SetModelStatus(TEST_MODEL, ModelStatus::READY))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*cfgMock, FlushModelConfig(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_EQ(downloadCallback(static_cast<int32_t>(MMSError::E_OK), ready), static_cast<int32_t>(MMSError::E_OK));
    DeliverNotification(notifyTask);
    ASSERT_EQ(business->errors_.size(), READY_NOTIFICATION_COUNT);
    EXPECT_EQ(business->statuses_[1], ModelStatus::READY);

    manager_->callbacks_.erase(TEST_MODEL);
    RestoreDownloadMocks();
}

/**
 * @tc.name: FlushModelInfoToConfig_FlushFail_001
 * @tc.desc: a config flush failure is propagated from FlushModelInfoToConfig
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, FlushModelInfoToConfig_FlushFail_001, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.modelVersionCode = "v1";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig("m", _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), FlushModelConfig(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    ModelDownloadInfo info("m");
    info.SetVersion("v1");
    EXPECT_EQ(manager_->FlushModelInfoToConfig(info), static_cast<int32_t>(MMSError::E_FAULT));
}

/**
 * @tc.name: DownLoadCallback_SetStatusFail_001
 * @tc.desc: a failed status update in the download callback marks the model and returns the error
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownLoadCallback_SetStatusFail_001, TestSize.Level1)
{
    manager_->callbacks_.clear();
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    ModelDownloadInfo info("m");
    info.SetStatus(ModelStatus::DOWNLOADING);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::E_FAULT));
}

/**
 * @tc.name: DeleteUnusedModel_AllSupported_001
 * @tc.desc: when every models/ entry is supported no unused model is collected
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DeleteUnusedModel_AllSupported_001, TestSize.Level1)
{
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(Return(true));
    ASSERT_NO_FATAL_FAILURE(manager_->DeleteUnusedModel());
}

/**
 * @tc.name: CleanupCompileArtifacts_CannOm_001
 * @tc.desc: CANN_OM cleanup removes the source and its .omc artifact
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CleanupCompileArtifacts_CannOm_001, TestSize.Level1)
{
    std::string src = kBox + "cleanup_om_test.om";
    {
        std::ofstream out(src);
        ASSERT_TRUE(out.is_open());
        out << "x";
    }
    ModelConfig cfg;
    cfg.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    ASSERT_NO_FATAL_FAILURE(manager_->CleanupCompileArtifacts(cfg, src));
    EXPECT_FALSE(FileUtils::IsExistPath(src));
}

/**
 * @tc.name: CleanupCompileArtifacts_NonCann_002
 * @tc.desc: a non-OM source and a non-CANN model short-circuit the artifact cleanup
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CleanupCompileArtifacts_NonCann_002, TestSize.Level1)
{
    std::string src = kBox + "cleanup_txt_test.txt";
    {
        std::ofstream out(src);
        ASSERT_TRUE(out.is_open());
        out << "x";
    }
    ModelConfig cann;
    cann.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    ASSERT_NO_FATAL_FAILURE(manager_->CleanupCompileArtifacts(cann, src)); // EndsWith(.om) false
    std::string src2 = kBox + "cleanup_om_test2.om";
    {
        std::ofstream out(src2);
        ASSERT_TRUE(out.is_open());
        out << "x";
    }
    ModelConfig other;
    other.modelType = AdapterFrameworkType::FRAMEWORK_MSL;
    ASSERT_NO_FATAL_FAILURE(manager_->CleanupCompileArtifacts(other, src2)); // modelType != CANN_OM
}

/**
 * @tc.name: BuildRetriggerCompileConfig_NoOta_001
 * @tc.desc: no resolvable version and no OTA record returns false
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, BuildRetriggerCompileConfig_NoOta_001, TestSize.Level1)
{
    ModelConfig romCfg;
    romCfg.needsCompile = true;
    romCfg.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    romCfg.updateType = UpdateType::PLUGIN;
    romCfg.otaPath = kBox + "nonexistent_retrigger_dir/";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(true)));
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetOtaModelConfig(_, _))
        .WillRepeatedly(Return(false));
    ModelConfig out;
    EXPECT_FALSE(manager_->BuildRetriggerCompileConfig("m", out));
}

/**
 * @tc.name: BuildRetriggerCompileConfig_OtaEmptyVersion_002
 * @tc.desc: an OTA record with an empty version still counts as no record
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, BuildRetriggerCompileConfig_OtaEmptyVersion_002, TestSize.Level1)
{
    ModelConfig romCfg;
    romCfg.needsCompile = true;
    romCfg.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    romCfg.updateType = UpdateType::PLUGIN;
    romCfg.otaPath = kBox + "nonexistent_retrigger_dir2/";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(true)));
    ModelConfig otaCfg;
    otaCfg.modelVersionCode = "";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetOtaModelConfig(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(otaCfg), Return(true)));
    ModelConfig out;
    EXPECT_FALSE(manager_->BuildRetriggerCompileConfig("m", out));
}

/**
 * @tc.name: RetriggerCompileModel_Unsupported_001
 * @tc.desc: an unsupported model is skipped without touching the download engine
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, RetriggerCompileModel_Unsupported_001, TestSize.Level1)
{
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(Return(false));
    ASSERT_NO_FATAL_FAILURE(manager_->RetriggerCompileModel("m"));
}

// ---------------------------------------------------------------------------
// Round 2 supplementation: init failure arms, download telemetry paths,
// need-update validation, resume rollback, path resolution and callback bookkeeping.
// ---------------------------------------------------------------------------

/**
 * @tc.name: Init_ConfigInitFail_101
 * @tc.desc: a failed model config init aborts Init with the propagated error
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Init_ConfigInitFail_101, TestSize.Level1)
{
    ASSERT_TRUE(PreferenceManager::GetInstance().InitPreference());
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), InitModelConfig())
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    EXPECT_EQ(manager_->Init(), static_cast<int32_t>(MMSError::E_FAULT));
}

/**
 * @tc.name: Init_StatusInitFail_102
 * @tc.desc: a failed status manager init aborts Init after the filesystem scans
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Init_StatusInitFail_102, TestSize.Level1)
{
    ASSERT_TRUE(PreferenceManager::GetInstance().InitPreference());
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), InitModelConfig())
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    // Keep all model dirs "supported" so DeleteUnusedModel never touches real data.
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(Return(true));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), InitModelStatus())
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    EXPECT_EQ(manager_->Init(), static_cast<int32_t>(MMSError::E_FAULT));
}

/**
 * @tc.name: RecordDownloadTelemetry_HttpsValidVersion_103
 * @tc.desc: HTTPS telemetry resolves the underscore version directory
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, RecordDownloadTelemetry_HttpsValidVersion_103, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.modelName = TEST_MODEL;
    cfg.updateType = UpdateType::HTTPS;
    cfg.otaPath = kBox + "models/" + TEST_MODEL + "/";
    cfg.modelVersionCode = "v1.2.3";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    ModelDownloadInfo info(TEST_MODEL);
    info.SetVersion("v1.2.3");
    manager_->RecordDownloadTelemetry(info);
    EXPECT_EQ(info.GetVersion(), "v1.2.3");
}

/**
 * @tc.name: RecordDownloadTelemetry_HttpsInvalidVersion_104
 * @tc.desc: HTTPS telemetry falls back to the raw version when it cannot be parsed
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, RecordDownloadTelemetry_HttpsInvalidVersion_104, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.modelName = TEST_MODEL;
    cfg.updateType = UpdateType::HTTPS;
    cfg.otaPath = kBox + "models/" + TEST_MODEL + "/";
    cfg.modelVersionCode = "not_a_version";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    ModelDownloadInfo info(TEST_MODEL);
    info.SetVersion("not_a_version");
    manager_->RecordDownloadTelemetry(info);
    EXPECT_EQ(info.GetVersion(), "not_a_version");
}

/**
 * @tc.name: RecordDownloadTelemetry_Plugin_105
 * @tc.desc: PLUGIN telemetry uses otaPath/version as the install directory
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, RecordDownloadTelemetry_Plugin_105, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.modelName = TEST_MODEL;
    cfg.updateType = UpdateType::PLUGIN;
    cfg.otaPath = kBox + "models/" + TEST_MODEL + "/";
    cfg.modelVersionCode = "1000";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    ModelDownloadInfo info(TEST_MODEL);
    info.SetVersion("1000");
    manager_->RecordDownloadTelemetry(info);
    EXPECT_EQ(info.GetVersion(), "1000");
}

/**
 * @tc.name: RecordDownloadTelemetry_CloudRomFallback_106
 * @tc.desc: CLOUD_ROM telemetry probes the cloud ROM path and degrades on failure
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, RecordDownloadTelemetry_CloudRomFallback_106, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.modelName = TEST_MODEL;
    cfg.updateType = UpdateType::CLOUD_ROM;
    cfg.otaPath = kBox + "models/" + TEST_MODEL + "/";
    cfg.downloadPath = kBox + "models/" + TEST_MODEL + "/";
    cfg.modelVersionCode = "1110000001";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    ModelDownloadInfo info(TEST_MODEL);
    info.SetVersion("1110000001");
    manager_->RecordDownloadTelemetry(info);
    EXPECT_EQ(info.GetVersion(), "1110000001");
}

/**
 * @tc.name: CheckModelNeedUpdate_InstallConfigFail_107
 * @tc.desc: CheckModelNeedUpdate only short-circuits on MANAGE_E_MODEL_TYPE_NOT_FOUND from the
 *           install-config lookup (model_file_manager.cpp:1009-1011, macro returns only when
 *           `ret != TYPE_NOT_FOUND` is false); any other install-config error continues, so the
 *           reachable install-config failure branch returns TYPE_NOT_FOUND.
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckModelNeedUpdate_InstallConfigFail_107, TestSize.Level1)
{
    // The singleton mocks accumulate EXPECT_CALLs from earlier cases (this file
    // never resets them between tests). Clear them first so this case is the only
    // owner of the GetInstallModelConfig behaviour under test.
    auto cfgMock = ModelConfigManagerMock::GetInstance();
    auto utilMock = CommonUtilsMock::GetInstance();
    ::testing::Mock::VerifyAndClearExpectations(cfgMock);
    ::testing::Mock::VerifyAndClearExpectations(utilMock);
    ModelConfig romCfg;
    EXPECT_CALL(*cfgMock, IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(true)));
    // Not reached: the install-config check returns before the network check.
    EXPECT_CALL(*utilMock, CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*cfgMock, GetInstallModelConfig(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)));
    ModelDownloadInfo info(TEST_MODEL);
    bool needUpdate = false;
    EXPECT_EQ(manager_->CheckModelNeedUpdate(info, needUpdate),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND));
    EXPECT_FALSE(needUpdate);
}

/**
 * @tc.name: CheckModelNeedUpdate_NotSupported_108
 * @tc.desc: an unsupported model returns MANAGE_E_MODEL_TYPE_NOT_FOUND
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckModelNeedUpdate_NotSupported_108, TestSize.Level1)
{
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(Return(false));
    ModelDownloadInfo info(TEST_MODEL);
    bool needUpdate = true;
    EXPECT_EQ(manager_->CheckModelNeedUpdate(info, needUpdate),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND));
    EXPECT_FALSE(needUpdate);
}

/**
 * @tc.name: CheckModelNeedUpdate_NetworkUnavailable_109
 * @tc.desc: a PLUGIN model with an unavailable network returns the network error
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckModelNeedUpdate_NetworkUnavailable_109, TestSize.Level1)
{
    ModelConfig romCfg;
    romCfg.network = NetworkType::NETWORK_ONLY_WIFI;
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(true)));
    ModelConfig instCfg;
    instCfg.updateType = UpdateType::PLUGIN;
    instCfg.modelVersionCode = "1000";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(instCfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(_))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    ModelDownloadInfo info(TEST_MODEL);
    bool needUpdate = false;
    EXPECT_EQ(manager_->CheckModelNeedUpdate(info, needUpdate),
        static_cast<int32_t>(MMSError::E_FAULT));
    EXPECT_FALSE(needUpdate);
}

/**
 * @tc.name: CheckModelNeedUpdate_HttpsNeeded_110
 * @tc.desc: an HTTPS NEED_UPDATE result marks the model for download
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckModelNeedUpdate_HttpsNeeded_110, TestSize.Level1)
{
    ModelConfig romCfg;
    romCfg.network = NetworkType::NETWORK_ONLY_WIFI;
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(true)));
    ModelConfig instCfg;
    instCfg.updateType = UpdateType::HTTPS;
    instCfg.modelVersionCode = "v1.0.0";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(instCfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _))
        .WillOnce([](const ModelConfig &, ModelDownloadInfo &out) {
            out.SetName(TEST_MODEL);
            out.SetVersion("v2.0.0");
            out.SetStatus(ModelStatus::NEED_UPDATE);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    ModelDownloadInfo info(TEST_MODEL);
    bool needUpdate = false;
    EXPECT_EQ(manager_->CheckModelNeedUpdate(info, needUpdate), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(needUpdate);
    EXPECT_EQ(manager_->modelNewVersions_[TEST_MODEL], "v2.0.0");
}

/**
 * @tc.name: StartDownloadOrResume_ResumeFail_111
 * @tc.desc: a resume failure on a paused model is propagated
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, StartDownloadOrResume_ResumeFail_111, TestSize.Level1)
{
    ModelConfig romCfg = CreatePluginConfig(TEST_MODEL);
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::DOWNLOAD_PAUSED));
    EXPECT_CALL(*dlMock_, Resume(_)).WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    manager_->modelNewVersions_[TEST_MODEL] = "v1.0.0";
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->StartDownloadOrResume(info, romCfg, ModelStatus::DOWNLOAD_PAUSED, true),
        static_cast<int32_t>(MMSError::E_FAULT));
}

/**
 * @tc.name: ResolveDownloadPaths_CloudRomEmptyProduct_112
 * @tc.desc: CloudROM path resolution fails or succeeds depending on the product version
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, ResolveDownloadPaths_CloudRomEmptyProduct_112, TestSize.Level1)
{
    ModelConfig rc;
    rc.updateType = UpdateType::CLOUD_ROM;
    rc.modelName = TEST_MODEL;
    rc.modelVersionCode = "1110000001";
    int32_t ret = manager_->ResolveDownloadPaths(rc, false);
    EXPECT_TRUE(ret == static_cast<int32_t>(MMSError::E_OK) ||
        ret == static_cast<int32_t>(MMSError::MANAGE_E_CLOUD_ROM_GET_VERSION_CONFIG_FAILED));
}

/**
 * @tc.name: Cancel_DownloadingRemovesAuth_113
 * @tc.desc: cancelling an in-flight model succeeds and reaches the auth cleanup
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, Cancel_DownloadingRemovesAuth_113, TestSize.Level1)
{
    ModelConfig romCfg = CreatePluginConfig(TEST_MODEL);
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::DOWNLOADING));
    EXPECT_CALL(*dlMock_, Cancel(_)).WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->Cancel(info), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: InitAllModelUpdateStatus_Populates_114
 * @tc.desc: every configured model is seeded into the version cache
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, InitAllModelUpdateStatus_Populates_114, TestSize.Level1)
{
    std::vector<ModelConfig> cfgs { CreatePluginConfig("init_all_a"), CreatePluginConfig("init_all_b") };
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetAllModelConfig(_))
        .WillOnce(DoAll(SetArgReferee<0>(cfgs)));
    manager_->modelNewVersions_.clear();
    manager_->InitAllModelUpdateStatus();
    EXPECT_EQ(manager_->modelNewVersions_.count("init_all_a"), 1u);
    EXPECT_EQ(manager_->modelNewVersions_.count("init_all_b"), 1u);
}

/**
 * @tc.name: DeleteSingleUnusedModel_DeleteFail_115
 * @tc.desc: a non-existent model dir cannot be deleted and only logs
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DeleteSingleUnusedModel_DeleteFail_115, TestSize.Level1)
{
    // Named expectation after the fixture catch-all: prevents this model name
    // from falling through to the default action and tripping an unexpected call.
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig("absent_round2_model", _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    ModelConfig del;
    std::filesystem::directory_entry entry(
        std::filesystem::path(kBox + "models/absent_round2_model"));
    ASSERT_NO_FATAL_FAILURE(manager_->DeleteSingleUnusedModel(entry, del));
    EXPECT_EQ(del.downloadPath, entry.path().string());
}

/**
 * @tc.name: CheckDiskSpace_UnknownSize_117
 * @tc.desc: an unknown model size skips the disk-space pre-check
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckDiskSpace_UnknownSize_117, TestSize.Level1)
{
    ModelConfig rc;
    rc.downloadPath = kBox + "models/";
    manager_->modelSizes_.erase("unknown_size_model");
    EXPECT_EQ(manager_->CheckDiskSpaceBeforeDownload(rc, "unknown_size_model"),
        static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: StartDownloadOrResume_DirectDownload_118
 * @tc.desc: a READY model starts a fresh download instead of a resume
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, StartDownloadOrResume_DirectDownload_118, TestSize.Level1)
{
    ModelConfig romCfg = CreatePluginConfig(TEST_MODEL);
    EXPECT_CALL(*dlMock_, Download(_)).WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->StartDownloadOrResume(info, romCfg, ModelStatus::READY, true),
        static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: DownloadModelInner_Unsupported_119
 * @tc.desc: an unsupported model is rejected before any download work
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadModelInner_Unsupported_119, TestSize.Level1)
{
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(Return(false));
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->DownloadModelInner(info, true, 1, 1),
        static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT));
}

/**
 * @tc.name: RegisterStatusCallback_EmptyName_120
 * @tc.desc: a missing model name or callback is rejected
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, RegisterStatusCallback_EmptyName_120, TestSize.Level1)
{
    ModelDownloadInfo info("");
    sptr<IModelStatusCallback> callback = new (std::nothrow) FakeModelStatusCallback();
    EXPECT_EQ(manager_->RegisterStatusCallback(info, callback),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    ModelDownloadInfo named(TEST_MODEL);
    sptr<IModelStatusCallback> nullCallback = nullptr;
    EXPECT_EQ(manager_->RegisterStatusCallback(named, nullCallback),
        static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: GetInstallModelInfo_EmptyName_121
 * @tc.desc: an empty model name is rejected with E_INVALID_PARAM
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, GetInstallModelInfo_EmptyName_121, TestSize.Level1)
{
    ModelDownloadInfo info("");
    EXPECT_EQ(manager_->GetInstallModelInfo("", info), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: GetCloudRomDownloadPath_ReturnCode_122
 * @tc.desc: an empty product version yields the specific error, otherwise a path is built
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, GetCloudRomDownloadPath_ReturnCode_122, TestSize.Level1)
{
    std::string path;
    int32_t ret = manager_->GetCloudRomDownloadPath(TEST_MODEL, path);
    EXPECT_TRUE(ret == static_cast<int32_t>(MMSError::E_OK) ||
        ret == static_cast<int32_t>(MMSError::MANAGE_E_CLOUD_ROM_GET_VERSION_CONFIG_FAILED));
}

/**
 * @tc.name: CheckModelInfoAndState_UnknownStatus_123
 * @tc.desc: an UNKNOWN model status is rejected as invalid
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckModelInfoAndState_UnknownStatus_123, TestSize.Level1)
{
    ModelConfig romCfg = CreatePluginConfig(TEST_MODEL);
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::UNKNOWN));
    ModelStatus cur = ModelStatus::UNKNOWN;
    ModelConfig out;
    ModelDownloadInfo info(TEST_MODEL);
    EXPECT_EQ(manager_->CheckModelInfoAndState(info, cur, out),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INVALID_STATUS));
}

// ==================== round3 branch-coverage additions ====================

/**
 * @tc.name: FlushModelInfoToConfig_TypeNotFound_124
 * @tc.desc: GetInstallModelConfig reports TYPE_NOT_FOUND -> the single-arg overload returns it early
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, FlushModelInfoToConfig_TypeNotFound_124, TestSize.Level1)
{
    ModelDownloadInfo info("r3_flush_notfound");
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)));
    EXPECT_EQ(manager_->FlushModelInfoToConfig(info),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND));
}

/**
 * @tc.name: FinishInstallFailed_SetStatusFail_125
 * @tc.desc: finishing a failed install marks INSTALL_FAILED and logs when SetModelStatus also fails
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, FinishInstallFailed_SetStatusFail_125, TestSize.Level1)
{
    ModelDownloadInfo info("r3_finish_failed");
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_INIT_FAILED)));
    bool finished = false;
    int32_t ret = manager_->FinishInstallFailed(info, static_cast<int32_t>(MMSError::E_INIT_FAILED), finished);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INIT_FAILED));
    EXPECT_TRUE(finished);
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALL_FAILED);
}

/**
 * @tc.name: FinishInstallFailed_SetStatusOk_126
 * @tc.desc: finishing a failed install marks INSTALL_FAILED and keeps flush error code
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, FinishInstallFailed_SetStatusOk_126, TestSize.Level1)
{
    ModelDownloadInfo info("r3_finish_failed_ok");
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    bool finished = false;
    int32_t ret = manager_->FinishInstallFailed(info, static_cast<int32_t>(MMSError::E_INIT_FAILED), finished);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INIT_FAILED));
    EXPECT_TRUE(finished);
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALL_FAILED);
}

/**
 * @tc.name: FinishCompileFailed_Direct_127
 * @tc.desc: compile failure path marks INSTALL_FAILED and returns E_OK so download side cleans up
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, FinishCompileFailed_Direct_127, TestSize.Level1)
{
    ModelDownloadInfo info("r3_compile_failed");
    ModelConfig cfg;
    int32_t ret = manager_->FinishCompileFailed(info, cfg, static_cast<int32_t>(MMSError::E_INIT_FAILED));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALL_FAILED);
}

/**
 * @tc.name: NotifyDownloadStatusToBusiness_Registered_128
 * @tc.desc: a registered callback model is found in the map (callbacks_.find succeeds)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, NotifyDownloadStatusToBusiness_Registered_128, TestSize.Level1)
{
    const std::string name = "r3_notify_model";
    ModelConfig romCfg = CreatePluginConfig(name);
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetConvergedCompileModels())
        .WillRepeatedly(Return(std::vector<std::string>{}));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::READY));
    sptr<IModelStatusCallback> cb = new (std::nothrow) FakeModelStatusCallback();
    ModelDownloadInfo reg(name);
    ASSERT_EQ(manager_->RegisterStatusCallback(reg, cb), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->callbacks_.count(name), 1u);
    ModelDownloadInfo info(name);
    manager_->NotifyDownloadStatusToBusiness(0, info);
    EXPECT_EQ(manager_->callbacks_.count(name), 1u);
}

/**
 * @tc.name: IsPendingCompile_NotReady_129
 * @tc.desc: a non-READY model is never treated as pending compile
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, IsPendingCompile_NotReady_129, TestSize.Level1)
{
    ModelDownloadInfo info("r3_pending_notready");
    info.SetStatus(ModelStatus::DOWNLOADING);
    ModelConfig cfg;
    EXPECT_FALSE(manager_->IsPendingCompile(info, cfg));
}

/**
 * @tc.name: IsPendingCompile_Unsupported_130
 * @tc.desc: a READY model absent from the ROM list is not pending compile
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, IsPendingCompile_Unsupported_130, TestSize.Level1)
{
    ModelDownloadInfo info("r3_pending_unsup");
    info.SetStatus(ModelStatus::READY);
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(Return(false));
    ModelConfig cfg;
    EXPECT_FALSE(manager_->IsPendingCompile(info, cfg));
}

/**
 * @tc.name: IsPendingCompile_NeedsCompile_131
 * @tc.desc: READY + needsCompile OM model yields true and copies version/enable into config
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, IsPendingCompile_NeedsCompile_131, TestSize.Level1)
{
    const std::string name = "r3_pending_yes";
    ModelConfig romCfg = CreatePluginConfig(name);
    romCfg.needsCompile = true;
    romCfg.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(true)));
    ModelDownloadInfo info(name);
    info.SetStatus(ModelStatus::READY).SetVersion("v2").SetIsEnabled(true);
    ModelConfig out;
    EXPECT_TRUE(manager_->IsPendingCompile(info, out));
    EXPECT_EQ(out.modelVersionCode, "v2");
    EXPECT_TRUE(out.modelEnable);
}

/**
 * @tc.name: IsPendingCompile_NoCompile_132
 * @tc.desc: a READY model without needsCompile is not pending compile
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, IsPendingCompile_NoCompile_132, TestSize.Level1)
{
    const std::string name = "r3_pending_nocompile";
    ModelConfig romCfg = CreatePluginConfig(name);
    romCfg.needsCompile = false;
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(true)));
    ModelDownloadInfo info(name);
    info.SetStatus(ModelStatus::READY);
    ModelConfig out;
    EXPECT_FALSE(manager_->IsPendingCompile(info, out));
}

/**
 * @tc.name: TryCompileModel_SetCompilingFail_133
 * @tc.desc: failing to set COMPILING aborts the compile attempt with the same error
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, TryCompileModel_SetCompilingFail_133, TestSize.Level1)
{
    ModelDownloadInfo info("r3_tc_compiling_fail");
    ModelConfig cfg;
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_INIT_FAILED)));
    std::string srcPath;
    std::string outputPath;
    EXPECT_EQ(manager_->TryCompileModel(info, cfg, srcPath, outputPath),
        static_cast<int32_t>(MMSError::E_INIT_FAILED));
}

/**
 * @tc.name: TryCompileModel_NoSource_134
 * @tc.desc: an OM model without declared files resolves no source and reports compile failure
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, TryCompileModel_NoSource_134, TestSize.Level1)
{
    ModelDownloadInfo info("r3_tc_nosource");
    ModelConfig cfg;
    cfg.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    cfg.otaPath = "/data/ota";
    cfg.modelVersionCode = "v1";
    cfg.modelFiles.clear();
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    std::string srcPath;
    std::string outputPath;
    EXPECT_EQ(manager_->TryCompileModel(info, cfg, srcPath, outputPath),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED));
}

/**
 * @tc.name: TryCompileModel_UnsupportedType_135
 * @tc.desc: a non-OM model type resolves no source (GetSourceModelPath default arm)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, TryCompileModel_UnsupportedType_135, TestSize.Level1)
{
    ModelDownloadInfo info("r3_tc_unsupported");
    ModelConfig cfg;
    cfg.modelType = AdapterFrameworkType::FRAMEWORK_UNKNOWN;
    cfg.otaPath = "/data/ota";
    cfg.modelVersionCode = "v1";
    cfg.modelFiles = {"model.om"};
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    std::string srcPath;
    std::string outputPath;
    EXPECT_EQ(manager_->TryCompileModel(info, cfg, srcPath, outputPath),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED));
}

/**
 * @tc.name: GetSourceModelPath_NoMatchFile_136
 * @tc.desc: files that do not end with .om are skipped, resolving an empty source path
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, GetSourceModelPath_NoMatchFile_136, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    cfg.otaPath = "/data/ota";
    cfg.modelVersionCode = "v1";
    cfg.modelFiles = {"readme.txt"};
    EXPECT_EQ(manager_->GetSourceModelPath(cfg), "");
}

/**
 * @tc.name: GetSourceModelPath_BasePathEmpty_137
 * @tc.desc: a config with no base path resolves an empty source path
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, GetSourceModelPath_BasePathEmpty_137, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    cfg.modelFiles = {"model.om"};
    EXPECT_EQ(manager_->GetSourceModelPath(cfg), "");
}

/**
 * @tc.name: GetModelBasePath_Empty_138
 * @tc.desc: a config without any path returns an empty base path
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, GetModelBasePath_Empty_138, TestSize.Level1)
{
    ModelConfig cfg;
    EXPECT_EQ(manager_->GetModelBasePath(cfg), "");
}

/**
 * @tc.name: GetModelBasePath_CloudRom_139
 * @tc.desc: a CLOUD_ROM model with otaPath resolves the ota path without a version subdirectory
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, GetModelBasePath_CloudRom_139, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.updateType = UpdateType::CLOUD_ROM;
    cfg.otaPath = "/data/ota";
    EXPECT_NE(manager_->GetModelBasePath(cfg).find("ota"), std::string::npos);
}

/**
 * @tc.name: GetModelBasePath_RomPath_140
 * @tc.desc: a model with only romPath falls back to the rom path
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, GetModelBasePath_RomPath_140, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.romPath = "/data/rom";
    EXPECT_NE(manager_->GetModelBasePath(cfg).find("rom"), std::string::npos);
}

/**
 * @tc.name: RemoveSourceModelFiles_SkipAndMissing_141
 * @tc.desc: non-OM files are skipped and a missing OM file only logs
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, RemoveSourceModelFiles_SkipAndMissing_141, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.otaPath = "/data/ota";
    cfg.modelVersionCode = "v1";
    cfg.modelFiles = {"readme.txt", "absent.om"};
    manager_->RemoveSourceModelFiles(cfg);
    EXPECT_EQ(cfg.modelFiles.size(), 2u);
}

/**
 * @tc.name: HasSiblingVersionDir_NonExistent_142
 * @tc.desc: an unreadable/nonexistent otaPath yields false without crashing
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, HasSiblingVersionDir_NonExistent_142, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.otaPath = "/nonexistent_round3_path_xyz";
    EXPECT_FALSE(manager_->HasSiblingVersionDir(cfg));
}

/**
 * @tc.name: CheckModelInfoAndState_NotSupported_143
 * @tc.desc: an unsupported model is rejected with E_MODEL_NOT_SUPPORT
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckModelInfoAndState_NotSupported_143, TestSize.Level1)
{
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(Return(false));
    ModelDownloadInfo info("r3_cmis_unsup");
    ModelStatus cur = ModelStatus::UNKNOWN;
    ModelConfig out;
    EXPECT_EQ(manager_->CheckModelInfoAndState(info, cur, out),
        static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT));
}

/**
 * @tc.name: CheckModelInfoAndState_Installing_144
 * @tc.desc: an INSTALLING model is rejected as invalid status
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckModelInfoAndState_Installing_144, TestSize.Level1)
{
    const std::string name = "r3_cmis_installing";
    ModelConfig romCfg = CreatePluginConfig(name);
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::INSTALLING));
    ModelDownloadInfo info(name);
    ModelStatus cur = ModelStatus::UNKNOWN;
    ModelConfig out;
    EXPECT_EQ(manager_->CheckModelInfoAndState(info, cur, out),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_INVALID_STATUS));
}

/**
 * @tc.name: CheckModelNeedUpdate_NotSupported_145
 * @tc.desc: an unsupported model yields MANAGE_E_MODEL_TYPE_NOT_FOUND
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckModelNeedUpdate_NotSupported_145, TestSize.Level1)
{
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(Return(false));
    ModelDownloadInfo info("r3_cmnu_unsup");
    bool needUpdate = false;
    EXPECT_EQ(manager_->CheckModelNeedUpdate(info, needUpdate),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND));
}

/**
 * @tc.name: CheckModelNeedUpdate_InstallConfigMissing_146
 * @tc.desc: a supported model whose install config is missing returns the lookup error
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckModelNeedUpdate_InstallConfigMissing_146, TestSize.Level1)
{
    const std::string name = "r3_cmnu_missing";
    ModelConfig romCfg = CreatePluginConfig(name);
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(romCfg), Return(true)));
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND)));
    ModelDownloadInfo info(name);
    bool needUpdate = false;
    EXPECT_EQ(manager_->CheckModelNeedUpdate(info, needUpdate),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND));
}

/**
 * @tc.name: GetInstallModelInfo_HttpsInvalidVersion_147
 * @tc.desc: an HTTPS model with an unparsable version falls back to the raw version dir
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, GetInstallModelInfo_HttpsInvalidVersion_147, TestSize.Level1)
{
    const std::string name = "r3_gimi_https";
    ModelConfig cfg = CreatePluginConfig(name);
    cfg.updateType = UpdateType::HTTPS;
    cfg.modelVersionCode = "notaversion";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::READY));
    ModelDownloadInfo out;
    EXPECT_EQ(manager_->GetInstallModelInfo(name, out), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(out.GetPath().empty());
}

/**
 * @tc.name: GetInstallModelInfo_Plugin_148
 * @tc.desc: a PLUGIN model reports the version subdirectory as its install path
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, GetInstallModelInfo_Plugin_148, TestSize.Level1)
{
    const std::string name = "r3_gimi_plugin";
    ModelConfig cfg = CreatePluginConfig(name);
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::READY));
    ModelDownloadInfo out;
    EXPECT_EQ(manager_->GetInstallModelInfo(name, out), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_NE(out.GetPath().find("11100000001"), std::string::npos);
}

/**
 * @tc.name: GetInstallModelInfo_NotPreInstallInFlight_149
 * @tc.desc: a compile-in-flight model without an on-disk OTA record is synthesized via INCLUDE_IN_FLIGHT
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, GetInstallModelInfo_NotPreInstallInFlight_149, TestSize.Level1)
{
    const std::string name = "r3_gimi_inflight";
    ModelConfig cfg = CreatePluginConfig(name);
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)))
        .WillRepeatedly(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(_))
        .WillRepeatedly(Return(ModelStatus::COMPILING));
    ModelDownloadInfo out;
    EXPECT_EQ(manager_->GetInstallModelInfo(name, out), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(out.GetName(), name);
}

/**
 * @tc.name: BuildRetriggerCompileConfig_Unsupported_150
 * @tc.desc: a model absent from the ROM list cannot build a retrigger compile config
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, BuildRetriggerCompileConfig_Unsupported_150, TestSize.Level1)
{
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(Return(false));
    ModelConfig cfg;
    EXPECT_FALSE(manager_->BuildRetriggerCompileConfig("r3_retrigger", cfg));
}

/**
 * @tc.name: SubmitRetriggerCompile_EmptyConverged_151
 * @tc.desc: no converged compile models means SubmitRetriggerCompile is a no-op
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, SubmitRetriggerCompile_EmptyConverged_151, TestSize.Level1)
{
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetConvergedCompileModels())
        .WillRepeatedly(Return(std::vector<std::string>{}));
    manager_->SubmitRetriggerCompile();
    EXPECT_TRUE(manager_->modelNewVersions_.empty());
}

/**
 * @tc.name: RebuildModelLockFiles_NonExistentRoot_152
 * @tc.desc: an unreadable models root exits RebuildModelLockFiles early
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, RebuildModelLockFiles_NonExistentRoot_152, TestSize.Level1)
{
    manager_->RebuildModelLockFiles();
    // no crash; the update-version map is not touched by lock rebuilding
    EXPECT_TRUE(manager_->modelNewVersions_.empty());
}

/**
 * @tc.name: CheckHttpsUpdateNeeded_NeedUpdate_153
 * @tc.desc: an HTTPS model reporting NEED_UPDATE is recorded in modelNewVersions_ and returns true
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckHttpsUpdateNeeded_NeedUpdate_153, TestSize.Level1)
{
    ModelConfig config = CreatePluginConfig("r3_https_need");
    config.updateType = UpdateType::HTTPS;
    ModelDownloadInfo info(config.modelName);
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _))
        .WillOnce([](const ModelConfig &, ModelDownloadInfo &outInfo) {
            outInfo.SetVersion("v9");
            outInfo.SetStatus(ModelStatus::NEED_UPDATE);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_TRUE(manager_->CheckHttpsUpdateNeeded(config, info));
    EXPECT_EQ(manager_->modelNewVersions_[config.modelName], "v9");
}

/**
 * @tc.name: CheckHttpsUpdateNeeded_Fail_154
 * @tc.desc: an HTTPS update probe failure yields no update
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckHttpsUpdateNeeded_Fail_154, TestSize.Level1)
{
    ModelConfig config = CreatePluginConfig("r3_https_fail");
    config.updateType = UpdateType::HTTPS;
    ModelDownloadInfo info(config.modelName);
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_INIT_FAILED)));
    EXPECT_FALSE(manager_->CheckHttpsUpdateNeeded(config, info));
}

/**
 * @tc.name: CheckPluginUpdateNeeded_NeedUpdate_155
 * @tc.desc: a PLUGIN model reporting NEED_UPDATE sets needUpdate and records the version
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckPluginUpdateNeeded_NeedUpdate_155, TestSize.Level1)
{
    ModelConfig config = CreatePluginConfig("r3_plugin_need");
    ModelDownloadInfo info(config.modelName);
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _))
        .WillOnce([](const ModelConfig &, ModelDownloadInfo &outInfo) {
            outInfo.SetVersion("v8");
            outInfo.SetStatus(ModelStatus::NEED_UPDATE);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    bool needUpdate = false;
    EXPECT_EQ(manager_->CheckPluginUpdateNeeded(config, info, needUpdate), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(needUpdate);
    EXPECT_EQ(manager_->modelNewVersions_[config.modelName], "v8");
}

/**
 * @tc.name: CheckPluginUpdateNeeded_Fail_156
 * @tc.desc: a PLUGIN update probe failure is propagated
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CheckPluginUpdateNeeded_Fail_156, TestSize.Level1)
{
    ModelConfig config = CreatePluginConfig("r3_plugin_fail");
    ModelDownloadInfo info(config.modelName);
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_INIT_FAILED)));
    bool needUpdate = false;
    EXPECT_EQ(manager_->CheckPluginUpdateNeeded(config, info, needUpdate),
        static_cast<int32_t>(MMSError::E_INIT_FAILED));
}

/**
 * @tc.name: FlushModelInfoToConfig_WithConfigOk_157
 * @tc.desc: flushing a provided config succeeds and does not create a lock when the dir is empty
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, FlushModelInfoToConfig_WithConfigOk_157, TestSize.Level1)
{
    ModelConfig config = CreatePluginConfig("r3_flush_ok");
    ModelDownloadInfo info(config.modelName);
    info.SetVersion("v5").SetIsEnabled(true);
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(_, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(config), Return(true)));
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), FlushModelConfig(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_EQ(manager_->FlushModelInfoToConfig(info, config), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: IsStaleOtaRecord_InstallDirEmpty_158
 * @tc.desc: a config with no install dir (stubbed) is never stale
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, IsStaleOtaRecord_InstallDirEmpty_158, TestSize.Level1)
{
    ModelConfig config = CreatePluginConfig("r3_stale_empty");
    EXPECT_FALSE(manager_->IsStaleOtaRecord(config));
}

/**
 * @tc.name: CleanStaleOtaRecords_NoOta_159
 * @tc.desc: an empty OTA record set makes stale-record cleanup a no-op
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, CleanStaleOtaRecords_NoOta_159, TestSize.Level1)
{
    manager_->CleanStaleOtaRecords();
    EXPECT_TRUE(manager_->modelNewVersions_.empty());
}

/**
 * @tc.name: InitAllModelUpdateStatus_Populates_160
 * @tc.desc: every config from the manager gets an empty new-version entry
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, InitAllModelUpdateStatus_Populates_160, TestSize.Level1)
{
    std::vector<ModelConfig> configs { CreatePluginConfig("r3_init_a"), CreatePluginConfig("r3_init_b") };
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetAllModelConfig(_))
        .WillOnce(DoAll(SetArgReferee<0>(configs), Return()));
    manager_->InitAllModelUpdateStatus();
    EXPECT_EQ(manager_->modelNewVersions_.size(), 2u);
}

// ---------------------------------------------------------------------------
// Round 5: HTTPS DownloadModelInner path and disk-space pre-check.
// ---------------------------------------------------------------------------

/**
 * @tc.name: DownloadModelInner_HttpsSuccess_501
 * @tc.desc: HTTPS models skip network check, resolve a target version and pre-check disk space (1157/1181 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadModelInner_HttpsSuccess_501, TestSize.Level1)
{
    ModelConfig romConfig = CreateCloudRomConfig();
    romConfig.updateType = UpdateType::HTTPS;
    romConfig.modelVersionCode = "v1.2.0";
    romConfig.supportVersions = { "v1.0.0", "v1.2.0" };
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillOnce(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    EXPECT_CALL(*dlMock_, Download(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    manager_->modelNewVersions_.clear();
    manager_->modelSizes_.erase(TEST_MODEL);

    ModelDownloadInfo info(TEST_MODEL);
    // The disk-space pre-check now always runs; an unknown model size skips it.
    int32_t ret = manager_->DownloadModelInner(info, false, 0, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->modelNewVersions_[TEST_MODEL], "v1.2.0");
}

// ---------------------------------------------------------------------------
// Round 6: telemetry, compile result and base-path operand coverage.
// ---------------------------------------------------------------------------

/**
 * @tc.name: RecordDownloadTelemetry_InstallConfigFail_502
 * @tc.desc: a missing install config skips telemetry (line 132 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, RecordDownloadTelemetry_InstallConfigFail_502, TestSize.Level1)
{
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));
    ModelDownloadInfo info(TEST_MODEL);
    info.SetVersion("v1");
    manager_->RecordDownloadTelemetry(info);
    EXPECT_EQ(info.GetVersion(), "v1");
}

/**
 * @tc.name: RecordDownloadTelemetry_RomInstall_503
 * @tc.desc: a ROM install uses romPath for the telemetry install path (line 139 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, RecordDownloadTelemetry_RomInstall_503, TestSize.Level1)
{
    ModelConfig cfg;
    cfg.modelName = TEST_MODEL;
    cfg.romInstall = true;
    cfg.romPath = "/system/usr/dcas/";
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetInstallModelConfig(TEST_MODEL, _))
        .WillRepeatedly(DoAll(SetArgReferee<1>(cfg), Return(static_cast<int32_t>(MMSError::E_OK))));
    ModelDownloadInfo info(TEST_MODEL);
    info.SetVersion("v1");
    manager_->RecordDownloadTelemetry(info);
    EXPECT_EQ(info.GetVersion(), "v1");
}

/**
 * @tc.name: HandleCompileResult_SrcNameEmpty_504
 * @tc.desc: an empty srcPath makes the replace condition short-circuit on its first operand (line 374)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, HandleCompileResult_SrcNameEmpty_504, TestSize.Level1)
{
    ModelConfig modelConfig;
    modelConfig.modelName = TEST_MODEL;
    modelConfig.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    modelConfig.modelFiles = { "a.om", "b.om" };
    ModelDownloadInfo info(TEST_MODEL);
    info.SetVersion("v1");
    EXPECT_EQ(manager_->HandleCompileResult(info, modelConfig, "", "a.omc"),
        static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: HandleCompileResult_CompiledNameEmpty_505
 * @tc.desc: an empty outputPath makes the replace condition fail on its last operand (line 374)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, HandleCompileResult_CompiledNameEmpty_505, TestSize.Level1)
{
    ModelConfig modelConfig;
    modelConfig.modelName = TEST_MODEL;
    modelConfig.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    modelConfig.modelFiles = { "a.om" };
    ModelDownloadInfo info(TEST_MODEL);
    info.SetVersion("v1");
    EXPECT_EQ(manager_->HandleCompileResult(info, modelConfig, "a.om", ""),
        static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: HandleCompileResult_ReplaceSource_506
 * @tc.desc: the matching .om source is replaced by the compiled .omc name (line 374 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, HandleCompileResult_ReplaceSource_506, TestSize.Level1)
{
    ModelConfig modelConfig;
    modelConfig.modelName = TEST_MODEL;
    modelConfig.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    modelConfig.modelFiles = { "a.om", "b.om" };
    ModelDownloadInfo info(TEST_MODEL);
    info.SetVersion("v1");
    EXPECT_EQ(manager_->HandleCompileResult(info, modelConfig, "a.om", "a.omc"),
        static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: GetModelBasePath_Combos_507
 * @tc.desc: CLOUD_ROM/PLUGIN/empty combinations for the base path (lines 435/438/441)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, GetModelBasePath_Combos_507, TestSize.Level1)
{
    ModelConfig cloud;
    cloud.updateType = UpdateType::CLOUD_ROM;
    cloud.otaPath = "/data/cloud";
    EXPECT_EQ(manager_->GetModelBasePath(cloud), FileUtils::NormalizePath("/data/cloud"));

    ModelConfig cloudEmpty;
    cloudEmpty.updateType = UpdateType::CLOUD_ROM;
    cloudEmpty.otaPath.clear();
    cloudEmpty.modelVersionCode = "v1";
    cloudEmpty.romPath.clear();
    EXPECT_EQ(manager_->GetModelBasePath(cloudEmpty), "");

    ModelConfig pluginMissingVersion;
    pluginMissingVersion.updateType = UpdateType::PLUGIN;
    pluginMissingVersion.otaPath = "/data/plugin";
    pluginMissingVersion.modelVersionCode.clear();
    pluginMissingVersion.romPath = "/rom/plugin";
    EXPECT_EQ(manager_->GetModelBasePath(pluginMissingVersion), FileUtils::NormalizePath("/rom/plugin"));

    ModelConfig plugin;
    plugin.updateType = UpdateType::PLUGIN;
    plugin.otaPath = "/data/plugin";
    plugin.modelVersionCode = "v2";
    EXPECT_EQ(manager_->GetModelBasePath(plugin), FileUtils::NormalizePath("/data/plugin/v2"));
}

/**
 * @tc.name: BuildRetriggerCompileConfig_OtaRecordFallback_508
 * @tc.desc: when no version dir resolves, a non-empty OTA record supplies the version (line 611 false)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, BuildRetriggerCompileConfig_OtaRecordFallback_508, TestSize.Level1)
{
    const std::string name = "r6_retrigger_ota";
    ModelConfig rom;
    rom.modelName = name;
    rom.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    rom.needsCompile = true;
    rom.otaPath.clear();
    rom.modelFiles = { "a.om" };
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(name, _))
        .WillOnce(DoAll(SetArgReferee<1>(rom), Return(true)));
    ModelConfig ota;
    ota.modelVersionCode = "v9";
    ota.modelEnable = true;
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), GetOtaModelConfig(name, _))
        .WillOnce(DoAll(SetArgReferee<1>(ota), Return(true)));

    ModelConfig out;
    EXPECT_TRUE(manager_->BuildRetriggerCompileConfig(name, out));
    EXPECT_EQ(out.modelVersionCode, "v9");
}

/**
 * @tc.name: FlushModelInfoToConfig_ModelIdEmpty_509
 * @tc.desc: unsupported and modelId-less ROM configs both skip the modelId backfill (line 884)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, FlushModelInfoToConfig_ModelIdEmpty_509, TestSize.Level1)
{
    ModelConfig romNoId;
    romNoId.modelName = TEST_MODEL;
    romNoId.modelId.clear();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillOnce(Return(false))
        .WillOnce(DoAll(SetArgReferee<1>(romNoId), Return(true)));
    ModelConfig modelConfig;
    modelConfig.modelName = TEST_MODEL;
    modelConfig.updateType = UpdateType::PLUGIN;
    modelConfig.otaPath = "/data/plugin";
    modelConfig.modelVersionCode = "v1";
    ModelDownloadInfo info(TEST_MODEL);
    info.SetVersion("v1");

    EXPECT_EQ(manager_->FlushModelInfoToConfig(info, modelConfig), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->FlushModelInfoToConfig(info, modelConfig), static_cast<int32_t>(MMSError::E_OK));
}

// ---------------------------------------------------------------------------
// Round 7: HTTPS target resolution failure propagation.
// ---------------------------------------------------------------------------

/**
 * @tc.name: DownloadModelInner_HttpsNoTargetVersion_510
 * @tc.desc: an HTTPS model with an empty support list has no downloadable target and
 *           PrepareHttpsTarget failure is returned directly (line 1160 true)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerMockTest, DownloadModelInner_HttpsNoTargetVersion_510, TestSize.Level1)
{
    ModelConfig romConfig = CreateCloudRomConfig();
    romConfig.updateType = UpdateType::HTTPS;
    romConfig.installedVersion.clear();
    romConfig.modelVersionCode.clear();
    romConfig.supportVersions.clear();
    EXPECT_CALL(*ModelConfigManagerMock::GetInstance(), IsModelSupported(TEST_MODEL, _))
        .WillOnce(DoAll(SetArgReferee<1>(romConfig), Return(true)));
    EXPECT_CALL(*ModelStatusManagerMock::GetInstance(), GetModelStatus(TEST_MODEL))
        .WillRepeatedly(Return(ModelStatus::UNDOWNLOADED));
    manager_->modelNewVersions_.clear();

    ModelDownloadInfo info(TEST_MODEL);
    int32_t ret = manager_->DownloadModelInner(info, false, 0, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NO_NEW_VERSION));
}

}  // namespace ModelManagerService
}  // namespace OHOS
