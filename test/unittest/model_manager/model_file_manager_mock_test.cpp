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
#include <gmock/gmock.h>

#include "model_file_manager.h"
#include "model_download_info.h"
#include "mms_error_code.h"
#undef private

#include "mock/model_download_manager_stub.h"

namespace OHOS {
namespace ModelManagerService {

using namespace testing::ext;
using ::testing::Return;
using ::testing::DoAll;
using ::testing::SetArgReferee;
using ::testing::_;

const std::string TEST_MODEL = "test_cloud_rom_model";

class ModelFileManagerMockTest : public testing::Test {
public:
    void SetUp() override
    {
        dlMock_ = ModelDownloadManagerMock::GetInstance();
        manager_ = &ModelFileManager::GetInstance();

        // Set up default mock expectations to avoid uninteresting mock calls
        EXPECT_CALL(*dlMock_, GetUpdateInfo(_, _))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*dlMock_, EnsureDownloadCallback(_))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _))
            .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
        EXPECT_CALL(*dlMock_, RegisterDownloadCallback(_))
            .WillRepeatedly(Return());
    }

    void TearDown() override
    {
        // Clean up modelNewVersions_
        manager_->modelNewVersions_.clear();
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

    bool result = manager_->CheckCloudRomUpdateNeeded(config, info);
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

    bool result = manager_->CheckCloudRomUpdateNeeded(config, info);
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

    bool result = manager_->CheckCloudRomUpdateNeeded(config, info);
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

    bool result = manager_->CheckCloudRomUpdateNeeded(config, info);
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

    bool result = manager_->CheckCloudRomUpdateNeeded(config, info);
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

    bool result = manager_->CheckCloudRomUpdateNeeded(config, info);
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

    bool result = manager_->CheckCloudRomUpdateNeeded(config, info);
    EXPECT_TRUE(result);
    EXPECT_EQ(manager_->modelNewVersions_[TEST_MODEL], "11100000099");
}

}  // namespace ModelManagerService
}  // namespace OHOS
