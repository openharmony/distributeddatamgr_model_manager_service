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
#include <algorithm>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "local_model_config_manager.h"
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

    // NEED_UPDATE is persisted by update detection: restored on restart and
    // cleared when the update disappears or the model is aged out.
    ModelStatus result6 = manager_->TransitionTo(ModelStatus::UNKNOWN, ModelStatus::NEED_UPDATE);
    EXPECT_EQ(result6, ModelStatus::NEED_UPDATE);
    ModelStatus result7 = manager_->TransitionTo(ModelStatus::NEED_UPDATE, ModelStatus::READY);
    EXPECT_EQ(result7, ModelStatus::READY);
    ModelStatus result8 = manager_->TransitionTo(ModelStatus::NEED_UPDATE, ModelStatus::UNDOWNLOADED);
    EXPECT_EQ(result8, ModelStatus::UNDOWNLOADED);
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
    // READY -> INSTALL_FAILED is a legal compensation path (config flush failure),
    // so the transition is accepted (same transition table as Dev).
    ModelStatus result1 = manager_->TransitionTo(ModelStatus::READY, ModelStatus::INSTALL_FAILED);
    EXPECT_EQ(result1, ModelStatus::INSTALL_FAILED);
    
    ModelStatus result2 = manager_->TransitionTo(ModelStatus::UNDOWNLOADED, ModelStatus::COPY_FAILED);
    EXPECT_EQ(result2, ModelStatus::UNDOWNLOADED);  // Should stay the same
    
    ModelStatus result3 = manager_->TransitionTo(ModelStatus::DOWNLOAD_FAILED, ModelStatus::INSTALLING);
    EXPECT_EQ(result3, ModelStatus::DOWNLOAD_FAILED);  // Should stay the same
}

/**
 * @tc.name: ModelStatusManager_DownloadPausedToReady_001
 * @tc.desc: cancelling a paused or failed download keeps the installed version usable, so
 *           DOWNLOAD_PAUSED and DOWNLOAD_FAILED may settle back to READY; a model that was
 *           never downloaded still cannot
 * @tc.type: FUNC
 * @tc.require: SetModelStatus accepts DOWNLOAD_PAUSED -> READY and DOWNLOAD_FAILED -> READY.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager_DownloadPausedToReady_001, TestSize.Level1)
{
    EXPECT_EQ(manager_->TransitionTo(ModelStatus::DOWNLOAD_PAUSED, ModelStatus::READY), ModelStatus::READY);
    EXPECT_EQ(manager_->TransitionTo(ModelStatus::DOWNLOAD_FAILED, ModelStatus::READY), ModelStatus::READY);
    // Not downloaded yet: there is no installed version that could be READY.
    EXPECT_EQ(manager_->TransitionTo(ModelStatus::UNDOWNLOADED, ModelStatus::READY), ModelStatus::UNDOWNLOADED);

    std::string pausedModel = "model_paused_cancel";
    ASSERT_EQ(manager_->SetModelStatus(pausedModel, ModelStatus::DOWNLOAD_PAUSED),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->SetModelStatus(pausedModel, ModelStatus::READY), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->GetModelStatus(pausedModel), ModelStatus::READY);

    std::string failedModel = "model_failed_cancel";
    ASSERT_EQ(manager_->SetModelStatus(failedModel, ModelStatus::DOWNLOAD_FAILED),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->SetModelStatus(failedModel, ModelStatus::READY), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->GetModelStatus(failedModel), ModelStatus::READY);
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

/**
 * @tc.name: ModelStatusManager013
 * @tc.desc: TransitionTo with a state that has no entry in the transition table
 *           (WAITING_AUTH) keeps the current state (line 62 true).
 * @tc.type: FUNC
 * @tc.require: Unknown source state is returned unchanged.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager013, TestSize.Level1)
{
    // WAITING_AUTH is intentionally absent from validStateTrans_
    ModelStatus result = manager_->TransitionTo(ModelStatus::WAITING_AUTH, ModelStatus::READY);
    EXPECT_EQ(result, ModelStatus::WAITING_AUTH);
}

/**
 * @tc.name: ModelStatusManager014
 * @tc.desc: ModelStatus2Str falls back to "UNKNOWN" for a status missing from the
 *           lookup table.
 * @tc.type: FUNC
 * @tc.require: Unmapped status converts to the UNKNOWN fallback string.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager014, TestSize.Level1)
{
    // 枚举内所有取值均已入表，用越界值触发 fallback 分支
    EXPECT_EQ(manager_->ModelStatus2Str(static_cast<ModelStatus>(0xFF)), "UNKNOWN");
}

namespace {
// 供 InitModelStatus 收敛用例使用的最小模型配置（romInstall 可调）；
// 直写 romModelConfigs_（-Dprivate=public），等价于 ROM 配置已加载
ModelConfig MakeConvergeConfig(const std::string &modelName, bool romInstall)
{
    ModelConfig config;
    config.modelName = modelName;
    config.otaPath = "/data/local/tmp/" + modelName + "/";
    config.romPath = "/data/local/tmp/";
    config.modelVersionCode = "1000260616";
    config.modelFiles = {modelName + ".om"};
    config.modelEnable = true;
    config.needsCompile = true;
    config.romInstall = romInstall;
    return config;
}

// 登记收敛用例的模型配置，返回登记名便于清理
const std::string &RegisterConvergeConfig(const std::string &modelName, bool romInstall)
{
    LocalModelConfigManager::GetInstance().romModelConfigs_[modelName] = MakeConvergeConfig(modelName, romInstall);
    return modelName;
}

void UnregisterConvergeConfig(const std::string &modelName)
{
    LocalModelConfigManager::GetInstance().romModelConfigs_.erase(modelName);
    PreferenceManager::GetInstance().RemovePreference(modelName);
}
} // namespace

/**
 * @tc.name: ModelStatusManager015
 * @tc.desc: Test compile related valid transitions.
 * @tc.type: FUNC
 * @tc.require: INSTALLING->COMPILING, COMPILING->READY, COMPILING->INSTALL_FAILED, COMPILING->UNDOWNLOADED,
 *              COMPILE_FAILED->COMPILING, UNKNOWN->COMPILE_FAILED are valid; READY->COMPILING,
 *              DOWNLOADING->COMPILING, COMPILING->INSTALLING and COMPILING->COMPILE_FAILED are invalid.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager015, TestSize.Level1)
{
    // 下载/安装交付完成（READY 回调）直接进入编译，不落 READY 中间态
    ModelStatus result1 = manager_->TransitionTo(ModelStatus::INSTALLING, ModelStatus::COMPILING);
    EXPECT_EQ(result1, ModelStatus::COMPILING);

    // 无 DOWNLOADING -> COMPILING 代码路径：下载引擎必先上报 INSTALLING（PACKAGE_TRANS_SUCCESS /
    // CLOUD_ROM DOWNLOAD_SUCCESS 均置 INSTALLING），保留该边只会掩盖非法迁移，因此必须被拒绝
    ModelStatus result1b = manager_->TransitionTo(ModelStatus::DOWNLOADING, ModelStatus::COMPILING);
    EXPECT_EQ(result1b, ModelStatus::DOWNLOADING);

    // READY 唯一表示模型可用，不允许回到编译
    ModelStatus readyToCompiling = manager_->TransitionTo(ModelStatus::READY, ModelStatus::COMPILING);
    EXPECT_EQ(readyToCompiling, ModelStatus::READY);

    ModelStatus result2 = manager_->TransitionTo(ModelStatus::COMPILING, ModelStatus::READY);
    EXPECT_EQ(result2, ModelStatus::READY);

    // 无 COMPILING -> COMPILE_FAILED 代码路径：重启收敛发生在进程首启、内存态表为空时，
    // 状态机实际迁移为 UNKNOWN -> COMPILE_FAILED（InitModelStatus），非法方向必须被拒绝
    ModelStatus result3 = manager_->TransitionTo(ModelStatus::COMPILING, ModelStatus::COMPILE_FAILED);
    EXPECT_EQ(result3, ModelStatus::COMPILING);
    ModelStatus result3b = manager_->TransitionTo(ModelStatus::UNKNOWN, ModelStatus::COMPILE_FAILED);
    EXPECT_EQ(result3b, ModelStatus::COMPILE_FAILED);

    ModelStatus result4 = manager_->TransitionTo(ModelStatus::COMPILE_FAILED, ModelStatus::COMPILING);
    EXPECT_EQ(result4, ModelStatus::COMPILING);

    // Terminal: compile failure lands on UNDOWNLOADED so the business must re-download
    ModelStatus result6 = manager_->TransitionTo(ModelStatus::COMPILING, ModelStatus::UNDOWNLOADED);
    EXPECT_EQ(result6, ModelStatus::UNDOWNLOADED);

    // 编译成功但配置落盘失败：按安装失败终局，避免停留在 COMPILING
    ModelStatus result7 = manager_->TransitionTo(ModelStatus::COMPILING, ModelStatus::INSTALL_FAILED);
    EXPECT_EQ(result7, ModelStatus::INSTALL_FAILED);

    // Invalid: COMPILING may not jump back into the download flow
    ModelStatus result5 = manager_->TransitionTo(ModelStatus::COMPILING, ModelStatus::INSTALLING);
    EXPECT_EQ(result5, ModelStatus::COMPILING);
}

/**
 * @tc.name: ModelStatusManager016
 * @tc.desc: Test the persisted compile lifecycle: download/install -> COMPILING, restart convergence to
 *           COMPILE_FAILED, retrigger to COMPILING and READY only after the compile result is committed.
 * @tc.type: FUNC
 * @tc.require: UNDOWNLOADED->DOWNLOADING->INSTALLING->COMPILING is accepted and persisted; a simulated SA restart
 *              converges the persisted COMPILING to COMPILE_FAILED; COMPILE_FAILED->COMPILING is legal afterwards and
 *              COMPILING->READY happens only after the compile finishes. COMPILING->COMPILE_FAILED is rejected
 *              because restart convergence always runs on the empty in-memory table.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager016, TestSize.Level1)
{
    std::string modelName = "model_compile_001";
    EXPECT_TRUE(PreferenceManager::GetInstance().InitPreference());
    RegisterConvergeConfig(modelName, true);

    // 新流程：下载/安装交付完成（READY 回调）直接进入编译，不落 READY 中间态
    EXPECT_EQ(manager_->SetModelStatus(modelName, ModelStatus::UNDOWNLOADED),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->SetModelStatus(modelName, ModelStatus::DOWNLOADING),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->SetModelStatus(modelName, ModelStatus::INSTALLING),
        static_cast<int32_t>(MMSError::E_OK));

    int32_t ret = manager_->SetModelStatus(modelName, ModelStatus::COMPILING);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::COMPILING);

    // 编译中进程被杀：内存态不能跨进程存活，重启收敛写入时状态机看到的当前态是 UNKNOWN，
    // 因此 COMPILING -> COMPILE_FAILED 经 SetModelStatus 必须被拒绝（避免同一进程内伪造收敛）
    ret = manager_->SetModelStatus(modelName, ModelStatus::COMPILE_FAILED);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED));
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::COMPILING);

    // 模拟新进程：内存状态表清空，preference 仍停在 COMPILING，InitModelStatus 收敛并回写 COMPILE_FAILED
    manager_->modelStatus_.clear();
    EXPECT_EQ(manager_->InitModelStatus(), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::COMPILE_FAILED);

    // 失败后重新触发编译；编译产物与配置都就绪后才允许写入 READY（READY 唯一表示模型可用）
    ret = manager_->SetModelStatus(modelName, ModelStatus::COMPILING);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::COMPILING);

    ret = manager_->SetModelStatus(modelName, ModelStatus::READY);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::READY);

    UnregisterConvergeConfig(modelName);
}

// Converge models that earlier cases of this suite (or a previous keep-alive case) may have left in an active
// deployment status, so HasActiveDeployment aggregation starts from a settled state. Illegal transitions are
// simply rejected by the manager, so calls for already settled models are harmless no-ops.
static void SettleActiveStatuses()
{
    manager_->SetModelStatus("model2", ModelStatus::DOWNLOAD_FAILED);
    manager_->SetModelStatus("model5", ModelStatus::COPY_FAILED);
    manager_->SetModelStatus("model6", ModelStatus::INSTALL_FAILED);
    manager_->SetModelStatus("model_keepalive_001", ModelStatus::COMPILE_FAILED);
    manager_->SetModelStatus("model_keepalive_002", ModelStatus::COMPILE_FAILED);
    manager_->SetModelStatus("model_keepalive_003", ModelStatus::COMPILE_FAILED);
    manager_->SetModelStatus("model_keepalive_004", ModelStatus::DOWNLOAD_FAILED);
}

/**
 * @tc.name: ModelStatusManager017
 * @tc.desc: Test HasActiveDeployment when a model is COMPILING.
 * @tc.type: FUNC
 * @tc.require: Any model in COMPILING keeps the SA alive (aggregation returns true).
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager017, TestSize.Level1)
{
    SettleActiveStatuses();
    EXPECT_TRUE(PreferenceManager::GetInstance().InitPreference());
    std::string modelName = "model_keepalive_001";
    // COMPILE_FAILED -> COMPILING：SA 重启重触发 / 重新下载修复通道
    EXPECT_EQ(manager_->SetModelStatus(modelName, ModelStatus::COMPILING), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(manager_->HasActiveDeployment());
}

/**
 * @tc.name: ModelStatusManager018
 * @tc.desc: Test HasActiveDeployment distinguishes COMPILING from COMPILE_FAILED.
 * @tc.type: FUNC
 * @tc.require: COMPILING returns true, and after the restart convergence writes COMPILE_FAILED the SA may be unloaded.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager018, TestSize.Level1)
{
    SettleActiveStatuses();
    EXPECT_TRUE(PreferenceManager::GetInstance().InitPreference());
    std::string modelName = "model_keepalive_002";
    RegisterConvergeConfig(modelName, true);
    // COMPILE_FAILED -> COMPILING（重触发）：活跃态
    EXPECT_EQ(manager_->SetModelStatus(modelName, ModelStatus::COMPILING), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(manager_->HasActiveDeployment());

    // 编译中进程退出：收敛由 InitModelStatus 在内存态表为空时执行，落定为 COMPILE_FAILED 后不再保活
    manager_->modelStatus_.clear();
    EXPECT_EQ(manager_->InitModelStatus(), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::COMPILE_FAILED);
    EXPECT_FALSE(manager_->HasActiveDeployment());

    UnregisterConvergeConfig(modelName);
}

/**
 * @tc.name: ModelStatusManager019
 * @tc.desc: Test HasActiveDeployment when all models are settled.
 * @tc.type: FUNC
 * @tc.require: No model in an active status means the SA may be unloaded.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager019, TestSize.Level1)
{
    SettleActiveStatuses();
    EXPECT_TRUE(PreferenceManager::GetInstance().InitPreference());
    std::string modelName = "model_keepalive_003";
    EXPECT_EQ(manager_->SetModelStatus(modelName, ModelStatus::READY), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(manager_->HasActiveDeployment());
}

/**
 * @tc.name: ModelStatusManager020
 * @tc.desc: Test HasActiveDeployment with a mix of settled and active models.
 * @tc.type: FUNC
 * @tc.require: A single DOWNLOADING model among READY ones keeps the SA alive.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager020, TestSize.Level1)
{
    SettleActiveStatuses();
    EXPECT_TRUE(PreferenceManager::GetInstance().InitPreference());
    EXPECT_EQ(manager_->SetModelStatus("model_keepalive_003", ModelStatus::READY),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(manager_->HasActiveDeployment());

    std::string modelName = "model_keepalive_004";
    EXPECT_EQ(manager_->SetModelStatus(modelName, ModelStatus::UNDOWNLOADED), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->SetModelStatus(modelName, ModelStatus::DOWNLOADING), static_cast<int32_t>(MMSError::E_OK));
    // READY + DOWNLOADING mixture: one active model is enough
    EXPECT_TRUE(manager_->HasActiveDeployment());
}

/**
 * @tc.name: ModelStatusManager021
 * @tc.desc: Test InitModelStatus converges a persisted COMPILING model to COMPILE_FAILED after SA restart (EX-3).
 * @tc.type: FUNC
 * @tc.require: Restart convergence writes COMPILE_FAILED into memory and preference, and records the model
 *              in the converged set for retrigger.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager021, TestSize.Level1)
{
    const std::string modelName = "model_converge_001";
    EXPECT_TRUE(PreferenceManager::GetInstance().InitPreference());
    RegisterConvergeConfig(modelName, true);

    // 重启前：下载安装完成后直接进入编译（READY 仅为可用态），编译途中进程被杀 -> preference 停在 COMPILING
    EXPECT_EQ(manager_->SetModelStatus(modelName, ModelStatus::UNDOWNLOADED),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->SetModelStatus(modelName, ModelStatus::DOWNLOADING),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->SetModelStatus(modelName, ModelStatus::INSTALLING),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->SetModelStatus(modelName, ModelStatus::COMPILING), static_cast<int32_t>(MMSError::E_OK));
    // 模拟新进程：内存状态表清空，只留下 preference 中的 COMPILING
    manager_->modelStatus_.clear();

    EXPECT_EQ(manager_->InitModelStatus(), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->GetModelStatus(modelName), ModelStatus::COMPILE_FAILED);
    const std::vector<std::string> converged = manager_->GetConvergedCompileModels();
    EXPECT_NE(std::find(converged.begin(), converged.end(), modelName), converged.end());
    // 收敛结果必须回写 preference（重启后再次崩溃仍可恢复）
    int32_t prefValue = -1;
    EXPECT_EQ(PreferenceManager::GetInstance().GetPreferenceInt(modelName, prefValue, -1),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(prefValue, static_cast<int32_t>(ModelStatus::COMPILE_FAILED));

    // 清理：收敛出的终态不保持 SA 存活，也不影响后续用例
    // COMPILE_FAILED 无直接到 UNDOWNLOADED 的迁移边（产品无该路径），经 DOWNLOADING 中转清理
    EXPECT_EQ(manager_->SetModelStatus(modelName, ModelStatus::DOWNLOADING), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->SetModelStatus(modelName, ModelStatus::UNDOWNLOADED), static_cast<int32_t>(MMSError::E_OK));
    UnregisterConvergeConfig(modelName);
}

/**
 * @tc.name: ModelStatusManager022
 * @tc.desc: Test InitModelStatus converges all in-flight statuses, restores settled ones and clears stale
 *           converged records (EX-3/INV-3).
 * @tc.type: FUNC
 * @tc.require: DOWNLOADING/INSTALLING/COPYING/COMPILING converge to their failure statuses; settled statuses
 *              are restored as-is; only persisted COMPILING joins the converged set; missing preference seeds
 *              by romInstall.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager022, TestSize.Level1)
{
    EXPECT_TRUE(PreferenceManager::GetInstance().InitPreference());

    struct ConvergeRow {
        std::string name;
        ModelStatus persisted;
        ModelStatus expected;
    };
    const std::vector<ConvergeRow> rows = {
        {"model_converge_dl", ModelStatus::DOWNLOADING, ModelStatus::DOWNLOAD_FAILED},
        {"model_converge_inst", ModelStatus::INSTALLING, ModelStatus::INSTALL_FAILED},
        {"model_converge_copy", ModelStatus::COPYING, ModelStatus::COPY_FAILED},
        {"model_converge_compile", ModelStatus::COMPILING, ModelStatus::COMPILE_FAILED},
        {"model_converge_ready", ModelStatus::READY, ModelStatus::READY},
        {"model_converge_undl", ModelStatus::UNDOWNLOADED, ModelStatus::UNDOWNLOADED},
    };
    for (const auto &row : rows) {
        RegisterConvergeConfig(row.name, true);
        // 直写 preference 模拟重启前落盘的中间态
        EXPECT_EQ(PreferenceManager::GetInstance().SetPreferenceInt(row.name,
            static_cast<int32_t>(row.persisted)), static_cast<int32_t>(MMSError::E_OK));
    }

    // 模拟新进程 + 上一轮收敛记录残留：InitModelStatus 必须先清空收敛名单
    manager_->modelStatus_.clear();
    manager_->convergedCompileModels_ = {"stale_model"};

    EXPECT_EQ(manager_->InitModelStatus(), static_cast<int32_t>(MMSError::E_OK));
    for (const auto &row : rows) {
        EXPECT_EQ(manager_->GetModelStatus(row.name), row.expected);
    }
    // 只有本轮从 preference 读到 COMPILING 的模型进入收敛名单
    const std::vector<std::string> converged = manager_->GetConvergedCompileModels();
    ASSERT_EQ(converged.size(), 1U);
    EXPECT_EQ(converged[0], "model_converge_compile");

    // 无 preference 记录时按 romInstall 落初始态；且收敛名单被清空、已收敛的 COMPILE_FAILED 不重复收敛
    RegisterConvergeConfig("model_converge_romtrue", true);
    RegisterConvergeConfig("model_converge_romfalse", false);
    EXPECT_EQ(manager_->InitModelStatus(), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->GetModelStatus("model_converge_romtrue"), ModelStatus::READY);
    EXPECT_EQ(manager_->GetModelStatus("model_converge_romfalse"), ModelStatus::UNDOWNLOADED);
    EXPECT_TRUE(manager_->GetConvergedCompileModels().empty());

    for (const auto &row : rows) {
        UnregisterConvergeConfig(row.name);
    }
    UnregisterConvergeConfig("model_converge_romtrue");
    UnregisterConvergeConfig("model_converge_romfalse");
}

/**
 * @tc.name: ModelStatusManager023
 * @tc.desc: DELETING keeps the SA alive while cleanup is in flight; UNKNOWN can
 *           converge to DELETE_FAILED after a restart; COMPILE_FAILED can enter
 *           DELETING for active cleanup (EX-3/BR-10).
 * @tc.type: FUNC
 * @tc.require: A model being deleted must keep the SA alive until the delete
 *              converges (DELETE_FAILED / UNDOWNLOADED); cleanup must be able to
 *              start from UNKNOWN and COMPILE_FAILED.
 */
HWTEST_F(ModelStatusManagerTest, ModelStatusManager023, TestSize.Level1)
{
    SettleActiveStatuses();
    EXPECT_TRUE(PreferenceManager::GetInstance().InitPreference());

    // 清理进行中：DELETING 属于活跃态，必须保活
    std::string deletingModel = "model_keepalive_delete";
    RegisterConvergeConfig(deletingModel, true);
    EXPECT_EQ(manager_->SetModelStatus(deletingModel, ModelStatus::READY), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->SetModelStatus(deletingModel, ModelStatus::DELETING), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(manager_->HasActiveDeployment());

    // 清理落定为 DELETE_FAILED：不再保活（SA 可卸载），且 UNKNOWN 首启收敛可直落 DELETE_FAILED
    EXPECT_EQ(manager_->SetModelStatus(deletingModel, ModelStatus::DELETE_FAILED),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(manager_->HasActiveDeployment());
    manager_->modelStatus_.clear();
    EXPECT_EQ(manager_->InitModelStatus(), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->GetModelStatus(deletingModel), ModelStatus::DELETE_FAILED);
    UnregisterConvergeConfig(deletingModel);

    // 主动清理允许从 COMPILE_FAILED 进入 DELETING（cleanModel 清理编译失败模型）
    std::string compileModel = "model_keepalive_delete_compile";
    RegisterConvergeConfig(compileModel, true);
    EXPECT_EQ(manager_->SetModelStatus(compileModel, ModelStatus::COMPILE_FAILED),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(manager_->SetModelStatus(compileModel, ModelStatus::DELETING), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(manager_->HasActiveDeployment());
    EXPECT_EQ(manager_->SetModelStatus(compileModel, ModelStatus::UNDOWNLOADED),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(manager_->HasActiveDeployment());
    UnregisterConvergeConfig(compileModel);
}

} // namespace ModelManagerService
} // namespace OHOS