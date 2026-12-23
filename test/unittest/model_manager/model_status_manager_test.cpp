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

#include <gtest/gtest.h>
#include <chrono>
#include <memory>
#include <string>
#include <thread>

#include "mms_error_code.h"
#include "model_status_manager.h"
#include "preference_manager.h"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {

class ModelStatusManagerTest : public testing::Test {
public:
    static void SetUpTestCase(void);
    static void TearDownTestCase(void);
    void SetUp() override {}
    void TearDown() override {}
};

ModelStatusManager *manager_ = nullptr;
void ModelStatusManagerTest::SetUpTestCase()
{
    manager_ = &ModelStatusManager::GetInstance();
}

void ModelStatusManagerTest::TearDownTestCase()
{
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

/**
 * @tc.name: ModelStatusManager001
 * @tc.desc: Test ModelStatusManagerGetInstance to get singleton instance.
 * @tc.type: FUNC
 * @tc.require: GetInstance returns the same instance.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager001, TestSize.Level1)
{
    ModelStatusManager &instance1 = ModelStatusManager::GetInstance();
    ModelStatusManager &instance2 = ModelStatusManager::GetInstance();
    
    EXPECT_EQ(&instance1, &instance2);  // Should be the same instance
}

/**
 * @tc.name: ModelStatusManager002
 * @tc.desc: Test GetModelStatus with a non-existent model name.
 * @tc.type: FUNC
 * @tc.require: GetModelStatus returns UNKNOWN for non-existent models.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager002, TestSize.Level1)
{
    std::string modelName = "non_existent_model";
    ModelStatus status = manager_->GetModelStatus(modelName);
    
    EXPECT_EQ(status, ModelStatus::UNKNOWN);
}

/**
 * @tc.name: ModelStatusManager003
 * @tc.desc: Test SetModelStatus from UNKNOWN to READY.
 * @tc.type: FUNC
 * @tc.require: SetModelStatus transitions from UNKNOWN to READY successfully.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager003, TestSize.Level1)
{
    std::string modelName = "model1";
    ModelStatus targetStatus = ModelStatus::READY;

    int32_t ret = manager_->SetModelStatus(modelName, targetStatus);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED));

    EXPECT_TRUE(PreferenceManager::GetInstance().InitPreference());
    ret = manager_->SetModelStatus(modelName, targetStatus);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    
    ModelStatus currentStatus = manager_->GetModelStatus(modelName);
    EXPECT_EQ(currentStatus, targetStatus);
}

/**
 * @tc.name: ModelStatusManager004
 * @tc.desc: Test SetModelStatus from READY to DOWNLOADING.
 * @tc.type: FUNC
 * @tc.require: SetModelStatus transitions from READY to DOWNLOADING successfully.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager004, TestSize.Level1)
{
    std::string modelName = "model2";
    
    // First set to READY
    manager_->SetModelStatus(modelName, ModelStatus::READY);
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::READY);
    
    // Then transition to DOWNLOADING
    EXPECT_TRUE(PreferenceManager::GetInstance().InitPreference());
    int32_t ret = manager_->SetModelStatus(modelName, ModelStatus::DOWNLOADING);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::DOWNLOADING);
}

/**
 * @tc.name: ModelStatusManager005
 * @tc.desc: Test invalid transition from READY to DOWNLOAD_PAUSED.
 * @tc.type: FUNC
 * @tc.require: SetModelStatus fails for invalid transition.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager005, TestSize.Level1)
{
    std::string modelName = "model3";
    manager_->SetModelStatus(modelName, ModelStatus::READY);
    
    // Try invalid transition
    int32_t ret = manager_->SetModelStatus(modelName, ModelStatus::DOWNLOAD_PAUSED);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED));
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::READY);  // Status unchanged
}

/**
 * @tc.name: ModelStatusManager006
 * @tc.desc: Test TransitionTo with valid transitions.
 * @tc.type: FUNC
 * @tc.require: TransitionTo returns target status for valid transitions.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager006, TestSize.Level1)
{
    // Test multiple valid transitions
    ModelStatus result1 = manager_->TransitionTo(ModelStatus::UNKNOWN, ModelStatus::READY);
    EXPECT_EQ(result1, ModelStatus::READY);
    
    ModelStatus result2 = manager_->TransitionTo(ModelStatus::NEED_UPDATE, ModelStatus::DOWNLOADING);
    EXPECT_EQ(result2, ModelStatus::DOWNLOADING);
    
    ModelStatus result3 = manager_->TransitionTo(ModelStatus::DOWNLOADING, ModelStatus::READY);
    EXPECT_EQ(result3, ModelStatus::READY);
    
    ModelStatus result4 = manager_->TransitionTo(ModelStatus::DOWNLOAD_PAUSED, ModelStatus::DOWNLOADING);
    EXPECT_EQ(result4, ModelStatus::DOWNLOADING);
    
    ModelStatus result5 = manager_->TransitionTo(ModelStatus::COPY_FAILED, ModelStatus::COPYING);
    EXPECT_EQ(result5, ModelStatus::COPYING);
}

/**
 * @tc.name: ModelStatusManager007
 * @tc.desc: Test invalid transitions.
 * @tc.type: FUNC
 * @tc.require: TransitionTo returns current state for invalid transitions.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager007, TestSize.Level1)
{
    // Test invalid transitions
    ModelStatus result1 = manager_->TransitionTo(ModelStatus::READY, ModelStatus::INSTALL_FAILED);
    EXPECT_EQ(result1, ModelStatus::READY);  // Should stay the same
    
    ModelStatus result2 = manager_->TransitionTo(ModelStatus::UNDOWNLOADED, ModelStatus::COPY_FAILED);
    EXPECT_EQ(result2, ModelStatus::UNDOWNLOADED);  // Should stay the same
    
    ModelStatus result3 = manager_->TransitionTo(ModelStatus::DOWNLOAD_FAILED, ModelStatus::INSTALLING);
    EXPECT_EQ(result3, ModelStatus::DOWNLOAD_FAILED);  // Should stay the same
}

/**
 * @tc.name: ModelStatusManager_DownloadingToInstallFailed_001
 * @tc.desc: An install-chain failure reported while the model is DOWNLOADING is stored.
 * @tc.type: FUNC
 * @tc.require: The install stage of a HTTPS model is entered from DOWNLOADING, so a
 *   package that fails its SHA-256 (spec EB-5) or its extraction is reported while the
 *   stored status is DOWNLOADING. INSTALL_FAILED must be a legal target of DOWNLOADING.
 *   The retry of the copy-based types stays an install retry, so INSTALL_FAILED does
 *   not lead back to DOWNLOADING in the table.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager_DownloadingToInstallFailed_001, TestSize.Level1)
{
    const std::string modelName = "status_https_eb5";
    ASSERT_TRUE(PreferenceManager::GetInstance().InitPreference());
    ModelStatusManager &manager = ModelStatusManager::GetInstance();
    ASSERT_EQ(manager.SetModelStatus(modelName, ModelStatus::UNDOWNLOADED),
        static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(manager.SetModelStatus(modelName, ModelStatus::DOWNLOADING), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager.SetModelStatus(modelName, ModelStatus::INSTALL_FAILED), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager.GetModelStatus(modelName), ModelStatus::INSTALL_FAILED);

    EXPECT_EQ(manager.TransitionTo(ModelStatus::DOWNLOADING, ModelStatus::INSTALL_FAILED),
        ModelStatus::INSTALL_FAILED);
    EXPECT_EQ(manager.TransitionTo(ModelStatus::INSTALL_FAILED, ModelStatus::DOWNLOADING),
        ModelStatus::INSTALL_FAILED);
}

/**
 * @tc.name: ModelStatusManager008
 * @tc.desc: Test ModelStatus2Str conversion.
 * @tc.type: FUNC
 * @tc.require: ModelStatus2Str returns correct string representation.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager008, TestSize.Level1)
{
    // Test all status to string conversions
    EXPECT_EQ(manager_->ModelStatus2Str(ModelStatus::UNKNOWN), "UNKNOWN");
    EXPECT_EQ(manager_->ModelStatus2Str(ModelStatus::READY), "READY");
    EXPECT_EQ(manager_->ModelStatus2Str(ModelStatus::UNDOWNLOADED), "UNDOWNLOADED");
    EXPECT_EQ(manager_->ModelStatus2Str(ModelStatus::DOWNLOADING), "DOWNLOADING");
    EXPECT_EQ(manager_->ModelStatus2Str(ModelStatus::DOWNLOAD_FAILED), "DOWNLOAD_FAILED");
    EXPECT_EQ(manager_->ModelStatus2Str(ModelStatus::DOWNLOAD_PAUSED), "DOWNLOAD_PAUSED");
    EXPECT_EQ(manager_->ModelStatus2Str(ModelStatus::NEED_UPDATE), "NEED_UPDATE");
    EXPECT_EQ(manager_->ModelStatus2Str(ModelStatus::COPYING), "COPYING");
    EXPECT_EQ(manager_->ModelStatus2Str(ModelStatus::COPY_FAILED), "COPY_FAILED");
    EXPECT_EQ(manager_->ModelStatus2Str(ModelStatus::INSTALLING), "INSTALLING");
    EXPECT_EQ(manager_->ModelStatus2Str(ModelStatus::INSTALL_FAILED), "INSTALL_FAILED");
}

/**
 * @tc.name: ModelStatusManager009
 * @tc.desc: Test SetModelStatus with same current and target status.
 * @tc.type: FUNC
 * @tc.require: SetModelStatus returns OK when status is already target.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager009, TestSize.Level1)
{
    std::string modelName = "model4";
    manager_->SetModelStatus(modelName, ModelStatus::READY);
    
    // Try to set to same status
    int32_t ret = manager_->SetModelStatus(modelName, ModelStatus::READY);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::READY);
}

/**
 * @tc.name: ModelStatusManager010
 * @tc.desc: Test multiple concurrent state changes.
 * @tc.type: FUNC
 * @tc.require: Multiple SetModelStatus operations work correctly.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager010, TestSize.Level2)
{
    std::string modelName = "model5";
    EXPECT_TRUE(PreferenceManager::GetInstance().InitPreference());
    
    // Test a sequence of state changes
    manager_->SetModelStatus(modelName, ModelStatus::UNDOWNLOADED);
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::UNDOWNLOADED);
    
    manager_->SetModelStatus(modelName, ModelStatus::DOWNLOADING);
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::DOWNLOADING);
    
    manager_->SetModelStatus(modelName, ModelStatus::DOWNLOAD_PAUSED);
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::DOWNLOAD_PAUSED);
    
    manager_->SetModelStatus(modelName, ModelStatus::DOWNLOADING);
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::DOWNLOADING);
    
    manager_->SetModelStatus(modelName, ModelStatus::COPYING);
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::COPYING);
    
    manager_->SetModelStatus(modelName, ModelStatus::READY);
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::COPYING);
}

/**
 * @tc.name: ModelStatusManager011
 * @tc.desc: Test transition from DOWNLOADING to INSTALLING.
 * @tc.type: FUNC
 * @tc.require: Transition from DOWNLOADING to INSTALLING works.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager011, TestSize.Level1)
{
    std::string modelName = "model6";
    EXPECT_TRUE(PreferenceManager::GetInstance().InitPreference());
    int32_t ret = manager_->SetModelStatus(modelName, ModelStatus::READY);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::READY);

    ret = manager_->SetModelStatus(modelName, ModelStatus::DOWNLOADING);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::DOWNLOADING);
    
    ret = manager_->SetModelStatus(modelName, ModelStatus::INSTALLING);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::INSTALLING);
}

/**
 * @tc.name: ModelStatusManager012
 * @tc.desc: Test transition from INSTALLING to READY.
 * @tc.type: FUNC
 * @tc.require: Transition from INSTALLING to READY works.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager012, TestSize.Level1)
{
    std::string modelName = "model7";
    manager_->SetModelStatus(modelName, ModelStatus::INSTALLING);
    
    int32_t ret = manager_->SetModelStatus(modelName, ModelStatus::READY);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::READY);
}

} // namespace ModelManagerService
} // namespace OHOS