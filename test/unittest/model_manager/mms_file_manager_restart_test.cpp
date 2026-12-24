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

#include <algorithm>
#include <fstream>
#include <functional>
#include <string>
#include <sys/stat.h>
#include <vector>

#include "file_utils.h"
#include "i_model_runtime_adapter.h"
#include "local_model_config_manager.h"
#include "mms_error_code.h"
#include "mms_extend_loader.h"
#include "model_config_manager.h"
#include "model_file_manager.h"
#include "model_status_manager.h"
#include "preference_manager.h"
#undef private

namespace OHOS {
namespace ModelManagerService {

using namespace testing::ext;

// SA 重启恢复的端到端用例：本目标同时链接真实的 ModelStatusManager 与 ModelFileManager，
// 因此收敛集来自真实 InitModelStatus（而非 mock 脚本注入），可验证「真收敛 -> 真重编译」这条链路。
// 编译执行体由注入 MmsExtendLoader 的 IModelRuntimeExtend 替身提供（在线编译经
// runtime extend 调用，契约一致）。
namespace {
constexpr mode_t RESTART_DIR_PERMISSION = 0755;
// FileUtils 只允许写 MMS_SERVICE_BOX_PATH 前缀（file_utils.cpp 的 PATH_WHITE_VECTOR），夹具必须落在该目录下
const std::string RESTART_TEST_ROOT = "/data/service/el1/public/dcas_service/fr03_restart";
const std::string RESTART_TEST_VERSION = "2000000003";

void CreateRestartFile(const std::string &path)
{
    std::ofstream out(path, std::ios::trunc);
    EXPECT_TRUE(out.is_open()) << "Failed to create fixture file: " << path;
    out << "dummy";
}

// PLUGIN 布局：otaPath/<modelVersionCode>/ 下放源模型文件，与 GetModelBasePath 的取径一致
std::string PrepareRestartModel(const std::string &modelName, const std::vector<std::string> &files)
{
    if (!FileUtils::CreateDirectory(RESTART_TEST_ROOT, RESTART_DIR_PERMISSION)) {
        ADD_FAILURE() << "Failed to create fixture root: " << RESTART_TEST_ROOT;
        return "";
    }
    std::string otaPath = RESTART_TEST_ROOT + "/" + modelName;
    if (!FileUtils::CreateDirectory(otaPath, RESTART_DIR_PERMISSION)) {
        ADD_FAILURE() << "Failed to create fixture ota path: " << otaPath;
        return "";
    }
    std::string versionDir = otaPath + "/" + RESTART_TEST_VERSION;
    if (!FileUtils::CreateDirectory(versionDir, RESTART_DIR_PERMISSION)) {
        ADD_FAILURE() << "Failed to create fixture version dir: " << versionDir;
        return "";
    }
    for (const auto &file : files) {
        CreateRestartFile(versionDir + "/" + file);
    }
    return otaPath;
}

ModelConfig MakeRestartConfig(const std::string &modelName, const std::string &otaPath,
    const std::vector<std::string> &files)
{
    ModelConfig config;
    config.modelName = modelName;
    config.otaPath = otaPath;
    config.modelVersionCode = RESTART_TEST_VERSION;
    config.modelFiles = files;
    config.modelEnable = true;
    config.needsCompile = true;  // BR-4：触发判定由 needsCompile 决定
    config.romInstall = true;
    config.updateType = UpdateType::PLUGIN;
    config.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    return config;
}

// 编译替身：可配置 CompileModel 行为并统计调用次数。仅本测试目标使用，
// 注入方式为 private=public 下直接写 MmsExtendLoader::runtimeExtend_。
class FakeRuntimeExtend : public IModelRuntimeExtend {
public:
    std::function<int32_t(const std::string &, const std::string &, int32_t, std::string &)> compileHook;
    int compileCalls = 0;

    int32_t CompileModel(const std::string &modelName, const std::string &srcPath, int32_t modelType,
        std::string &outputPath) override
    {
        ++compileCalls;
        if (compileHook) {
            return compileHook(modelName, srcPath, modelType, outputPath);
        }
        return static_cast<int32_t>(MMSError::E_OK);
    }

    int32_t LoadModelInstance(const std::string &modelName, const std::string &modelPath,
        int32_t deviceId, int32_t modelType) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    int32_t RunModelInstance(const std::string &modelName,
        const std::vector<std::vector<uint8_t>> &inputData,
        std::vector<std::vector<float>> &outputData) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    int32_t RunModelInstanceWithFd(const std::string &modelName, int inputFd, int inputSize,
        int outputFd, int outputSize) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    int32_t UnloadModelInstance(const std::string &modelName) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    void DestroyAllInstances() override {}
};
}  // namespace

class MmsFileManagerRestartTest : public testing::Test {
public:
    void SetUp() override
    {
        manager_ = &ModelFileManager::GetInstance();
        statusManager_ = &ModelStatusManager::GetInstance();
        EXPECT_TRUE(PreferenceManager::GetInstance().InitPreference());
        // 注入编译替身：本目标不链接真实 runtime extend SO
        MmsExtendLoader::GetInstance().runtimeExtend_ = &fakeExtend_;
    }

    void TearDown() override
    {
        MmsExtendLoader::GetInstance().runtimeExtend_ = nullptr;
        for (const auto &modelName : registeredModels_) {
            LocalModelConfigManager::GetInstance().romModelConfigs_.erase(modelName);
            LocalModelConfigManager::GetInstance().otaModelConfigs_.erase(modelName);
            PreferenceManager::GetInstance().RemovePreference(modelName);
        }
        registeredModels_.clear();
        (void)FileUtils::DeleteDir(RESTART_TEST_ROOT);
    }

protected:
    // 登记一个模型到 ROM 配置清单（真实 LocalModelConfigManager，InitModelStatus/RetriggerPendingCompile
    // 都从 GetAllModelConfig 取清单）
    void RegisterModel(const std::string &modelName, const ModelConfig &config)
    {
        LocalModelConfigManager::GetInstance().romModelConfigs_[modelName] = config;
        registeredModels_.push_back(modelName);
    }

    // 模拟「重启前 preference 落在 persisted，进程随即被杀」：先按合法链落到 persisted 写盘，再清空内存状态表
    // （新进程的 modelStatus_ 必为空，GetModelStatus 回 UNKNOWN）
    void SimulateRestart(const std::string &modelName, const std::vector<ModelStatus> &chain)
    {
        for (const auto &status : chain) {
            EXPECT_EQ(statusManager_->SetModelStatus(modelName, status),
                static_cast<int32_t>(MMSError::E_OK));
        }
        statusManager_->modelStatus_.clear();
    }

    ModelFileManager *manager_ = nullptr;
    ModelStatusManager *statusManager_ = nullptr;
    FakeRuntimeExtend fakeExtend_;
    std::vector<std::string> registeredModels_;
};

/**
 * @tc.name: Restart_ConvergedCompileRetriggersToReady_001
 * @tc.desc: End-to-end with the real status manager: a model persisted as COMPILING converges to
 *           COMPILE_FAILED on InitModelStatus and is retriggered exactly once by RetriggerPendingCompile,
 *           reaching READY again
 * @tc.type: FUNC
 */
HWTEST_F(MmsFileManagerRestartTest, Restart_ConvergedCompileRetriggersToReady_001, TestSize.Level1)
{
    const std::string modelName = "fr03_restart_converged";
    std::string otaPath = PrepareRestartModel(modelName, {"model.om"});
    ASSERT_FALSE(otaPath.empty());
    std::string srcPath = otaPath + "/" + RESTART_TEST_VERSION + "/model.om";
    std::string omcPath = otaPath + "/" + RESTART_TEST_VERSION + "/model.omc";
    RegisterModel(modelName, MakeRestartConfig(modelName, otaPath, {"model.om"}));
    // 编译期不再预落盘 OTA 条目：重启续编译的版本由 otaPath 下 mtime 最新的版本目录反推，
    // 此处保留 OTA 条目仅为兼容安装历史（目录反推优先生效）
    LocalModelConfigManager::GetInstance().otaModelConfigs_[modelName] =
        MakeRestartConfig(modelName, otaPath, {"model.om"});

    // 重启前：下载安装完成后直接进入编译（READY 仅表示可用），编译途中进程被杀 -> preference 停在 COMPILING
    SimulateRestart(modelName, {ModelStatus::UNDOWNLOADED, ModelStatus::DOWNLOADING,
        ModelStatus::INSTALLING, ModelStatus::COMPILING});

    // 真收敛：不调用 SetConvergedCompileModels，收敛集由 InitModelStatus 从 preference 推导
    ASSERT_EQ(statusManager_->InitModelStatus(), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(statusManager_->GetModelStatus(modelName), ModelStatus::COMPILE_FAILED);
    const std::vector<std::string> &converged = statusManager_->GetConvergedCompileModels();
    EXPECT_NE(std::find(converged.begin(), converged.end(), modelName), converged.end());

    // 只重编译收敛集内的这一个模型，且使用真实源文件路径
    fakeExtend_.compileHook = [&modelName, &srcPath, &omcPath](const std::string &name,
        const std::string &path, int32_t, std::string &outputPath) {
            EXPECT_EQ(name, modelName);
            EXPECT_EQ(path, srcPath);
            CreateRestartFile(omcPath);
            outputPath = omcPath;
            return static_cast<int32_t>(MMSError::E_OK);
        };

    manager_->RetriggerPendingCompile();

    EXPECT_EQ(fakeExtend_.compileCalls, 1);
    // 编译成功即回到 READY；配置文件改写与源文件清理由 MmsFileManagerCompileTest 的编排用例覆盖，
    // 本用例的落点是把「真收敛集」接到「真重编译」上
    EXPECT_EQ(statusManager_->GetModelStatus(modelName), ModelStatus::READY);
}

/**
 * @tc.name: Restart_NotConvergedModel_NotRetriggered_002
 * @tc.desc: Only the converged set is retriggered: a model whose preference is already settled READY survives
 *           the restart as READY and is never recompiled
 * @tc.type: FUNC
 */
HWTEST_F(MmsFileManagerRestartTest, Restart_NotConvergedModel_NotRetriggered_002, TestSize.Level1)
{
    const std::string modelName = "fr03_restart_settled";
    std::string otaPath = PrepareRestartModel(modelName, {"model.om"});
    ASSERT_FALSE(otaPath.empty());
    std::string srcPath = otaPath + "/" + RESTART_TEST_VERSION + "/model.om";
    RegisterModel(modelName, MakeRestartConfig(modelName, otaPath, {"model.om"}));

    SimulateRestart(modelName, {ModelStatus::READY});

    ASSERT_EQ(statusManager_->InitModelStatus(), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(statusManager_->GetModelStatus(modelName), ModelStatus::READY);
    const std::vector<std::string> &converged = statusManager_->GetConvergedCompileModels();
    EXPECT_EQ(std::find(converged.begin(), converged.end(), modelName), converged.end());

    manager_->RetriggerPendingCompile();
    EXPECT_EQ(fakeExtend_.compileCalls, 0);

    // 已就绪的模型既不重编译，也不动源文件
    EXPECT_TRUE(FileUtils::IsExistPath(srcPath));
    EXPECT_EQ(statusManager_->GetModelStatus(modelName), ModelStatus::READY);
}

/**
 * @tc.name: GetInstallModelInfo_InFlightWindow_001
 * @tc.desc: 首装编译窗口（OTA 记录未落盘）查询返回 E_OK + INSTALLING，版本与取径来自
 *           mtime 最新版本目录；COMPILE_FAILED 收敛态同样可查，非在途状态维持原早退
 * @tc.type: FUNC
 */
HWTEST_F(MmsFileManagerRestartTest, GetInstallModelInfo_InFlightWindow_001, TestSize.Level1)
{
    const std::string modelName = "fr03_inflight_query";
    std::string otaPath = PrepareRestartModel(modelName, {modelName + ".om"});
    ASSERT_FALSE(otaPath.empty());
    // 首装窗口：无 OTA 安装记录，安装事实只能从版本目录反推
    const std::string version = RESTART_TEST_VERSION;
    ModelConfig romConfig = MakeRestartConfig(modelName, otaPath, {modelName + ".om"});
    romConfig.romInstall = false;
    LocalModelConfigManager::GetInstance().romModelConfigs_[modelName] = romConfig;
    LocalModelConfigManager::GetInstance().otaModelConfigs_.erase(modelName);
    registeredModels_.push_back(modelName);

    ModelDownloadInfo info;
    statusManager_->modelStatus_[modelName] = ModelStatus::COMPILING;
    EXPECT_EQ(manager_->GetInstallModelInfo(modelName, info), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALLING);
    EXPECT_EQ(info.GetVersion(), version);
    EXPECT_EQ(info.GetPath(), FileUtils::NormalizePath(otaPath + "/" + version + "/"));

    // 收敛为 COMPILE_FAILED 的在途模型同样可查（编译窗口未关闭）
    statusManager_->modelStatus_[modelName] = ModelStatus::COMPILE_FAILED;
    EXPECT_EQ(manager_->GetInstallModelInfo(modelName, info), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALLING);

    // 非在途状态维持原早退：不合成安装态
    statusManager_->modelStatus_[modelName] = ModelStatus::UNDOWNLOADED;
    EXPECT_EQ(manager_->GetInstallModelInfo(modelName, info),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL));

    statusManager_->modelStatus_.erase(modelName);
}

}  // namespace ModelManagerService
}  // namespace OHOS
