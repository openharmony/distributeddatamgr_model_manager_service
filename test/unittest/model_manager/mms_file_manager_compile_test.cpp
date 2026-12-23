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
#include <gmock/gmock.h>

#define private public
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <sys/stat.h>
#include <vector>

#include "file_utils.h"
#include "i_model_runtime_adapter.h"
#include "mms_error_code.h"
#include "mms_extend_loader.h"
#include "model_download_info.h"
#include "model_file_manager.h"
#undef private

#include "mock/model_download_manager_stub.h"
#include "mock/model_download_manager_mock.h"

namespace OHOS {
namespace ModelManagerService {

using namespace testing::ext;
using ::testing::Return;
using ::testing::_;

// 在线编译编排（FR03）用例。
// 契约适配：
// - 错误码枚举 → MMSError；编译执行体改为注入 MmsExtendLoader 的
//   IModelRuntimeExtend 替身（在线编译经 runtime extend 调用，契约一致：
//   E_OK + 空 outputPath = 环境不支持编译，降级加载源）。
// - ModelStatusManagerMock::SetConvergedCompileModels 脚本注入改为
//   GetConvergedCompileModels 的 gmock 期望。
// - gmock 对 const std::string& 形参的取值匹配器在 cfi/cfi_cross_dso 下会触发 CFI
//   校验失败，期望统一写成"通配匹配器 + lambda 动作"，参数断言放在动作内部。
namespace {
constexpr mode_t FR03_DIR_PERMISSION = 0755;
// FileUtils 只允许写 MMS_SERVICE_BOX_PATH 前缀（file_utils.cpp 的 PATH_WHITE_VECTOR），
// fixture 必须落在该目录下，否则 CreateDirectory 被白名单拒绝、测试数据不落盘
const std::string DCAS_SERVICE_BOX_PATH = "/data/service/el1/public/dcas_service/";
// 不带尾部 '/'：下游统一按 "<root>/<model>/<version>/<file>" 拼接，
// 否则会拼出 '//'；被测代码取径走 FileUtils::NormalizePath(lexically_normal) 折叠为单 '/'，
// 期望值里的 '//' 将永远匹配不上实际参数
const std::string FR03_TEST_ROOT = DCAS_SERVICE_BOX_PATH + "fr03_compile";
const std::string FR03_TEST_VERSION = "2000000001";
// 与 ModelFileManager::MAX_COMPILE_RETRY 保持一致（constexpr 私有常量，此处用字面量避免 ODR 使用）
constexpr int32_t FR03_MAX_COMPILE_RETRY = 3;

void CreateDummyFile(const std::string &path)
{
    std::ofstream out(path, std::ios::trunc);
    EXPECT_TRUE(out.is_open()) << "Failed to create dummy file: " << path;
    out << "dummy";
}

// 在已存在的 FR03_TEST_ROOT 下追加一个模型目录（不清根）
std::string PreparePluginModelUnderRoot(const std::string &modelName, const std::vector<std::string> &files)
{
    // 夹具失败必须显性化，否则会被误判为被测代码失败
    if (!FileUtils::CreateDirectory(FR03_TEST_ROOT, FR03_DIR_PERMISSION)) {
        ADD_FAILURE() << "Failed to create fixture root: " << FR03_TEST_ROOT;
        return "";
    }
    std::string otaPath = FR03_TEST_ROOT + "/" + modelName;
    if (!FileUtils::CreateDirectory(otaPath, FR03_DIR_PERMISSION)) {
        ADD_FAILURE() << "Failed to create fixture ota path: " << otaPath;
        return "";
    }
    std::string versionDir = otaPath + "/" + FR03_TEST_VERSION;
    if (!FileUtils::CreateDirectory(versionDir, FR03_DIR_PERMISSION)) {
        ADD_FAILURE() << "Failed to create fixture version dir: " << versionDir;
        return "";
    }
    for (const auto &file : files) {
        CreateDummyFile(versionDir + "/" + file);
    }
    return otaPath;
}

// PLUGIN 布局：otaPath/<modelVersionCode>/ 下放模型文件，与 GetModelBasePath 的取径一致
// 注意：本函数会清空整个 FR03_TEST_ROOT，只适合每个用例的第一次夹具准备；
// 同一用例需要准备多个模型时必须用 PreparePluginModelUnderRoot，否则后一次会删掉前一次的数据
std::string PreparePluginModel(const std::string &modelName, const std::vector<std::string> &files)
{
    (void)FileUtils::DeleteDir(FR03_TEST_ROOT);
    return PreparePluginModelUnderRoot(modelName, files);
}

std::string VersionDir(const std::string &otaPath)
{
    return otaPath + "/" + FR03_TEST_VERSION;
}

ModelConfig MakePluginConfig(const std::string &modelName, const std::string &otaPath,
    AdapterFrameworkType modelType, const std::vector<std::string> &files)
{
    ModelConfig config;
    config.modelName = modelName;
    config.otaPath = otaPath;
    config.modelVersionCode = FR03_TEST_VERSION;
    config.modelFiles = files;
    config.modelEnable = true;
    config.needsCompile = true;  // BR-4：触发判定由 needsCompile 决定，测试默认开启
    config.updateType = UpdateType::PLUGIN;
    config.modelType = modelType;
    return config;
}

ModelDownloadInfo MakeReadyInfo(const std::string &modelName)
{
    ModelDownloadInfo info(modelName);
    info.SetVersion(FR03_TEST_VERSION).SetStatus(ModelStatus::READY).SetIsEnabled(true);
    return info;
}

// 业务回调录制器：记录业务方实际收到的 (errCode, status) 序列
class RecordingStatusCallback : public IModelStatusCallback {
public:
    using Record = std::pair<int32_t, ModelStatus>;

    explicit RecordingStatusCallback(std::vector<Record> &records) : records_(records) {}

    ErrCode OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        records_.push_back({error, info.GetStatus()});
        return static_cast<int32_t>(MMSError::E_OK);
    }

    sptr<IRemoteObject> AsObject() override
    {
        return nullptr;
    }

private:
    std::vector<Record> &records_;
};

// IModelRuntimeExtend 编译替身：脚本化编排 CompileModel 的返回序列。
// 在线编译经 MmsExtendLoader 注入的 runtime extend 执行，替身记录每次调用
// （名称/路径/类型）并按 actions 队列依次出队执行；队列耗尽后回落 fallbackResult。
class FakeRuntimeExtend : public IModelRuntimeExtend {
public:
    struct CompileCall {
        std::string modelName;
        std::string modelPath;
        int32_t modelType = 0;
    };
    using CompileAction = std::function<int32_t(const std::string &, const std::string &, int32_t,
        std::string &)>;

    std::vector<CompileAction> actions;
    int32_t fallbackResult = static_cast<int32_t>(MMSError::E_OK);
    std::string fallbackOutputPath;
    std::vector<CompileCall> calls;

    int32_t CompileModel(const std::string &modelName, const std::string &modelPath, int32_t modelType,
        std::string &outputPath) override
    {
        calls.push_back({modelName, modelPath, modelType});
        if (!actions.empty()) {
            CompileAction action = actions.front();
            actions.erase(actions.begin());
            return action(modelName, modelPath, modelType, outputPath);
        }
        outputPath = fallbackOutputPath;
        return fallbackResult;
    }

    int32_t LoadModelInstance(const std::string &, const std::string &, int32_t, int32_t) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    int32_t RunModelInstance(const std::string &, const std::vector<std::vector<uint8_t>> &,
        std::vector<std::vector<float>> &) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    int32_t RunModelInstanceWithFd(const std::string &, int32_t, int32_t, int32_t, int32_t) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    int32_t UnloadModelInstance(const std::string &) override
    {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    void DestroyAllInstances() override {}
};

// 以下 Expect* 助手的参数断言全部写在 lambda 动作内部（通配匹配器模式，见文件头说明）
void ExpectInstallConfig(ModelConfigManagerMock *mock, const std::string &expectName, const ModelConfig &config);

void ExpectIsModelSupported(ModelConfigManagerMock *mock, const std::string &expectName, const ModelConfig &config)
{
    EXPECT_CALL(*mock, IsModelSupported(_, _))
        .WillRepeatedly([expectName, config](const std::string &modelName, ModelConfig &outConfig) {
            EXPECT_EQ(modelName, expectName);
            outConfig = config;
            return true;
        });
}

void ExpectInstallConfig(ModelConfigManagerMock *mock, const std::string &expectName, const ModelConfig &config)
{
    EXPECT_CALL(*mock, GetInstallModelConfig(_, _))
        .WillRepeatedly([expectName, config](const std::string &modelName, ModelConfig &outConfig) {
            EXPECT_EQ(modelName, expectName);
            outConfig = config;
            return static_cast<int32_t>(MMSError::E_OK);
        });
    // 编译判定源为 ROM 白名单（IsModelSupported）：同一配置同时充当 ROM 声明
    ExpectIsModelSupported(mock, expectName, config);
}

void ExpectFlushConfigOk(ModelConfigManagerMock *mock)
{
    EXPECT_CALL(*mock, FlushModelConfig(_, _))
        .WillRepeatedly([](const std::vector<ModelConfig> &, bool isAdd) {
            EXPECT_TRUE(isAdd);
            return static_cast<int32_t>(MMSError::E_OK);
        });
}

void ExpectFlushConfigRecord(ModelConfigManagerMock *mock, std::vector<ModelConfig> &flushed)
{
    EXPECT_CALL(*mock, FlushModelConfig(_, _))
        .WillRepeatedly([&flushed](const std::vector<ModelConfig> &modelConfigs, bool isAdd) {
            EXPECT_TRUE(isAdd);
            flushed.insert(flushed.end(), modelConfigs.begin(), modelConfigs.end());
            return static_cast<int32_t>(MMSError::E_OK);
        });
}

void ExpectOtaConfig(ModelConfigManagerMock *mock, const std::string &expectName, const ModelConfig &config)
{
    EXPECT_CALL(*mock, GetOtaModelConfig(_, _))
        .WillRepeatedly([expectName, config](const std::string &modelName, ModelConfig &outConfig) {
            EXPECT_EQ(modelName, expectName);
            outConfig = config;
            return true;
        });
}

void ExpectIsModelSupportedOnce(ModelConfigManagerMock *mock, const std::string &expectName,
    const ModelConfig &config)
{
    EXPECT_CALL(*mock, IsModelSupported(_, _))
        .WillOnce([expectName, config](const std::string &modelName, ModelConfig &outConfig) {
            EXPECT_EQ(modelName, expectName);
            outConfig = config;
            return true;
        });
}

void ExpectGetModelStatus(ModelStatusManagerMock *mock, const std::string &expectName, const ModelStatus &status)
{
    EXPECT_CALL(*mock, GetModelStatus(_))
        .WillRepeatedly([expectName, status](const std::string &modelName) {
            EXPECT_EQ(modelName, expectName);
            return status;
        });
}

void ExpectConvergedModels(ModelStatusManagerMock *mock, const std::vector<std::string> &models)
{
    EXPECT_CALL(*mock, GetConvergedCompileModels()).WillRepeatedly(Return(models));
}

// ---- FakeRuntimeExtend 脚本助手 ----

// 编译成功：断言调用参数并产出 outputPath（可选先创建产物文件）
void ScriptCompileSuccess(FakeRuntimeExtend &extend, const std::string &expectName, const std::string &expectPath,
    int32_t expectType, const std::string &outputPath, bool createOutput)
{
    extend.actions.push_back([=](const std::string &modelName, const std::string &modelPath, int32_t modelType,
        std::string &outPath) {
        EXPECT_EQ(modelName, expectName);
        EXPECT_EQ(modelPath, expectPath);
        EXPECT_EQ(modelType, expectType);
        if (createOutput) {
            CreateDummyFile(outputPath);
        }
        outPath = outputPath;
        return static_cast<int32_t>(MMSError::E_OK);
    });
}

// 编译成功（仅断言模型名）：用于不关心路径/类型的用例
void ScriptCompileSuccessNameOnly(FakeRuntimeExtend &extend, const std::string &expectName,
    const std::string &outputPath)
{
    extend.actions.push_back([=](const std::string &modelName, const std::string &, int32_t,
        std::string &outPath) {
        EXPECT_EQ(modelName, expectName);
        outPath = outputPath;
        return static_cast<int32_t>(MMSError::E_OK);
    });
}

// E_OK + 空 outputPath：环境不支持编译，按契约降级加载源
void ScriptCompileDegrade(FakeRuntimeExtend &extend)
{
    extend.actions.push_back([](const std::string &, const std::string &, int32_t, std::string &outPath) {
        outPath.clear();
        return static_cast<int32_t>(MMSError::E_OK);
    });
}

// 脚本耗尽后的兜底返回（配合 calls.size() 断言验证重试次数）
void SetCompileFallback(FakeRuntimeExtend &extend, int32_t result)
{
    extend.fallbackResult = result;
    extend.fallbackOutputPath.clear();
}

// 单测内同步执行定时器任务，使回调通道可断言，不依赖 ffrt 线程调度
void ExpectStartTimer(MMSTimerMock *timerMock)
{
    EXPECT_CALL(*timerMock, StartTimer(_, _, _))
        .WillRepeatedly([](const std::string &, int32_t, TimerCallback callback) {
            if (callback != nullptr) {
                callback("fr03_notify");
            }
            return static_cast<int32_t>(MMSError::E_OK);
        });
}
}  // namespace

class ModelFileManagerCompileTest : public testing::Test {
public:
    void SetUp() override
    {
        dlMock_ = ModelDownloadManagerMock::GetInstance();
        configMock_ = ModelConfigManagerMock::GetInstance();
        statusMock_ = ModelStatusManagerMock::GetInstance();
        timerMock_ = MMSTimerMock::GetInstance();
        manager_ = &ModelFileManager::GetInstance();
        // 注入编译替身：InvokeCompileModel 经 GetRuntimeExtend 调用 CompileModel
        MmsExtendLoader::GetInstance().runtimeExtend_ = &fakeExtend_;
        // FlushModelInfoToConfig 落盘前会用 IsModelSupported 回填 ROM 侧 modelId，
        // 各用例的落盘次数不同，这里统一兜底为"允许任意次"（默认 false，不回填）；
        // 用例内声明的具体期望更晚创建，按 gmock 逆序匹配规则优先生效
        EXPECT_CALL(*configMock_, IsModelSupported(_, _)).Times(::testing::AnyNumber());
        // 重触发路径读取 OTA 安装记录：统一兜底"允许任意次"（默认 false，即无安装记录则跳过）
        EXPECT_CALL(*configMock_, GetOtaModelConfig(_, _)).Times(::testing::AnyNumber());
    }

    void TearDown() override
    {
        // 单例 mock 期望会跨用例累积（旧 lambda 的 expectName/WillOnce 会污染后续用例），必须清空
        ::testing::Mock::VerifyAndClearExpectations(configMock_);
        ::testing::Mock::VerifyAndClearExpectations(statusMock_);
        ::testing::Mock::VerifyAndClearExpectations(dlMock_);
        ::testing::Mock::VerifyAndClearExpectations(timerMock_);
        ::testing::Mock::VerifyAndClearExpectations(CommonUtilsMock::GetInstance());
        manager_->modelNewVersions_.clear();
        manager_->callbacks_.clear();
        MmsExtendLoader::GetInstance().runtimeExtend_ = nullptr;
        (void)FileUtils::DeleteDir(FR03_TEST_ROOT);
    }

protected:
    ModelDownloadManagerMock *dlMock_ = nullptr;
    ModelConfigManagerMock *configMock_ = nullptr;
    ModelStatusManagerMock *statusMock_ = nullptr;
    MMSTimerMock *timerMock_ = nullptr;
    ModelFileManager *manager_ = nullptr;
    FakeRuntimeExtend fakeExtend_;
};

/**
 * @tc.name: Download_CannOm_CompilesAndRewrites_001
 * @tc.desc: CANN OM model ready callback enters COMPILING directly (no READY hop), then READY is written only
 *           after compile+config flush; .om is deleted and config is rewritten to .omc/OMC
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Download_CannOm_CompilesAndRewrites_001, TestSize.Level1)
{
    const std::string modelName = "fr03_cann_om";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string versionDir = VersionDir(otaPath);
    std::string srcPath = versionDir + "/model.om";
    std::string omcPath = versionDir + "/model.omc";
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    ExpectInstallConfig(configMock_, modelName, config);
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    std::vector<ModelConfig> flushed;
    ExpectFlushConfigRecord(configMock_, flushed);
    ScriptCompileSuccess(fakeExtend_, modelName, srcPath,
        static_cast<int32_t>(AdapterFrameworkType::FRAMEWORK_CANN_OM), omcPath, true);

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::E_OK));

    EXPECT_FALSE(FileUtils::IsExistPath(srcPath));
    EXPECT_TRUE(FileUtils::IsExistPath(omcPath));
    // 无预落盘：仅收尾一次落盘（OMC 产物条目）
    ASSERT_EQ(flushed.size(), 1U);
    EXPECT_EQ(flushed[0].modelType, AdapterFrameworkType::FRAMEWORK_CANN_OMC);
    EXPECT_EQ(flushed[0].modelFiles, std::vector<std::string>({"model.omc"}));
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.front(), ModelStatus::COMPILING);
    EXPECT_EQ(statuses.back(), ModelStatus::READY);
    EXPECT_EQ(std::count(statuses.begin(), statuses.end(), ModelStatus::READY), 1);
}

/**
 * @tc.name: Download_MslSkip_NoCompileCall_KeepsSource_001
 * @tc.desc: MSL（.ms）交付面裁剪：即使 needsCompile=true 也不触发编译，直接 READY，
 *           .ms 源文件与配置原样保留
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Download_MslSkip_NoCompileCall_KeepsSource_001, TestSize.Level1)
{
    const std::string modelName = "fr03_msl_model";
    std::string otaPath = PreparePluginModel(modelName, {"model.ms"});
    std::string versionDir = VersionDir(otaPath);
    std::string srcPath = versionDir + "/model.ms";
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_MSL, {"model.ms"});
    config.needsCompile = true;  // 即使显式声明需编译，MSL 也不进编译流程

    ExpectInstallConfig(configMock_, modelName, config);
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    std::vector<ModelConfig> flushed;
    ExpectFlushConfigRecord(configMock_, flushed);

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::E_OK));

    EXPECT_TRUE(fakeExtend_.calls.empty());
    EXPECT_TRUE(FileUtils::IsExistPath(srcPath));
    ASSERT_EQ(flushed.size(), 1U);
    EXPECT_EQ(flushed[0].modelType, AdapterFrameworkType::FRAMEWORK_MSL);
    EXPECT_EQ(flushed[0].modelFiles, std::vector<std::string>({"model.ms"}));
    EXPECT_EQ(std::count(statuses.begin(), statuses.end(), ModelStatus::COMPILING), 0);
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::READY);
}

/**
 * @tc.name: Download_OmcAndUnknownSkip_NoCompileCall_001
 * @tc.desc: OMC/UNKNOWN models never trigger compile, install keeps the original flow
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Download_OmcAndUnknownSkip_NoCompileCall_001, TestSize.Level1)
{
    const std::string omcModel = "fr03_cann_omc";
    const std::string unknownModel = "fr03_unknown_type";
    std::string omcOtaPath = PreparePluginModel(omcModel, {"model.omc"});
    std::string unknownOtaPath = PreparePluginModelUnderRoot(unknownModel, {"model.bin"});
    ModelConfig omcConfig = MakePluginConfig(omcModel, omcOtaPath, AdapterFrameworkType::FRAMEWORK_CANN_OMC,
        {"model.omc"});
    ModelConfig unknownConfig = MakePluginConfig(unknownModel, unknownOtaPath,
        AdapterFrameworkType::FRAMEWORK_UNKNOWN, {"model.bin"});

    EXPECT_CALL(*configMock_, GetInstallModelConfig(_, _))
        .WillRepeatedly([&omcModel, &omcConfig, &unknownModel, &unknownConfig](const std::string &modelName,
            ModelConfig &outConfig) {
            if (modelName == omcModel) {
                outConfig = omcConfig;
                return static_cast<int32_t>(MMSError::E_OK);
            }
            EXPECT_EQ(modelName, unknownModel);
            outConfig = unknownConfig;
            return static_cast<int32_t>(MMSError::E_OK);
        });
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    ExpectFlushConfigOk(configMock_);

    ModelDownloadInfo omcInfo = MakeReadyInfo(omcModel);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), omcInfo),
        static_cast<int32_t>(MMSError::E_OK));
    ModelDownloadInfo unknownInfo = MakeReadyInfo(unknownModel);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), unknownInfo),
        static_cast<int32_t>(MMSError::E_OK));

    EXPECT_TRUE(fakeExtend_.calls.empty());
    EXPECT_TRUE(FileUtils::IsExistPath(VersionDir(omcOtaPath) + "/model.omc"));
    EXPECT_TRUE(FileUtils::IsExistPath(VersionDir(unknownOtaPath) + "/model.bin"));
    EXPECT_EQ(std::count(statuses.begin(), statuses.end(), ModelStatus::COMPILING), 0);
}

/**
 * @tc.name: Download_NeedsCompileFalse_SkipsCompile_001
 * @tc.desc: needsCompile=false with source modelType does not compile, direct READY
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Download_NeedsCompileFalse_SkipsCompile_001, TestSize.Level1)
{
    const std::string modelName = "fr03_no_needs_compile";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});
    config.needsCompile = false;  // 唯一变量：needsCompile 关闭，modelType 仍为源类型

    ExpectInstallConfig(configMock_, modelName, config);
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    ExpectFlushConfigOk(configMock_);

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::E_OK));

    EXPECT_TRUE(fakeExtend_.calls.empty());
    EXPECT_TRUE(FileUtils::IsExistPath(VersionDir(otaPath) + "/model.om"));
    EXPECT_EQ(std::count(statuses.begin(), statuses.end(), ModelStatus::COMPILING), 0);
}

/**
 * @tc.name: Download_CloudRomNeedsCompile_NoCompileCall_001
 * @tc.desc: CLOUD_ROM 排除守卫：updateType=CLOUD_ROM 时即使 needsCompile=true 且 modelType=FRAMEWORK_CANN_OM
 *           也不触发编译（CLOUD_ROM 加载路径固定走 romModelConfigs_，编译产物无解析入口），直接走
 *           FlushModelInfoToConfig 路径落 READY；源文件与配置原样保留，业务回调不出现内部状态 12/13
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Download_CloudRomNeedsCompile_NoCompileCall_001, TestSize.Level1)
{
    const std::string modelName = "fr03_cloud_rom_model";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string srcPath = VersionDir(otaPath) + "/model.om";
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});
    // 唯一变量：updateType 置为 CLOUD_ROM，其余条件均满足编译触发
    config.updateType = UpdateType::CLOUD_ROM;

    ExpectInstallConfig(configMock_, modelName, config);
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    std::vector<ModelConfig> flushed;
    ExpectFlushConfigRecord(configMock_, flushed);
    std::vector<std::pair<int32_t, ModelStatus>> records;
    sptr<IModelStatusCallback> callback = new (std::nothrow) RecordingStatusCallback(records);
    manager_->callbacks_[modelName] = callback;
    ExpectStartTimer(timerMock_);

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::E_OK));

    EXPECT_TRUE(fakeExtend_.calls.empty());
    EXPECT_TRUE(FileUtils::IsExistPath(srcPath));
    // FlushModelInfoToConfig 路径：配置追加落盘一次且原样保留（不重写为 OMC）
    ASSERT_EQ(flushed.size(), 1U);
    EXPECT_EQ(flushed[0].modelType, AdapterFrameworkType::FRAMEWORK_CANN_OM);
    EXPECT_EQ(flushed[0].modelFiles, std::vector<std::string>({"model.om"}));
    EXPECT_EQ(flushed[0].updateType, UpdateType::CLOUD_ROM);
    // 终态 READY，全程无 COMPILING(12)/COMPILE_FAILED(13) 内部状态
    EXPECT_EQ(std::count(statuses.begin(), statuses.end(), ModelStatus::COMPILING), 0);
    EXPECT_EQ(std::count(statuses.begin(), statuses.end(), ModelStatus::COMPILE_FAILED), 0);
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::READY);
    // 业务回调无内部状态 12/13
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].first, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_NE(records[0].second, ModelStatus::COMPILING);
    EXPECT_NE(records[0].second, ModelStatus::COMPILE_FAILED);
    EXPECT_EQ(records[0].second, ModelStatus::READY);
    ::testing::Mock::VerifyAndClearExpectations(timerMock_);
}

/**
 * @tc.name: Download_CompileUnsupportedOkEmpty_KeepsSource_001
 * @tc.desc: E_OK with empty outputPath degrades to source loading, source and config kept, READY
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Download_CompileUnsupportedOkEmpty_KeepsSource_001, TestSize.Level1)
{
    const std::string modelName = "fr03_degrade_model";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string srcPath = VersionDir(otaPath) + "/model.om";
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    ExpectInstallConfig(configMock_, modelName, config);
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    std::vector<ModelConfig> flushed;
    ExpectFlushConfigRecord(configMock_, flushed);
    ScriptCompileDegrade(fakeExtend_);

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::E_OK));

    EXPECT_TRUE(FileUtils::IsExistPath(srcPath));
    // 无预落盘：仅收尾一次降级落盘（保留 .om 源）
    ASSERT_EQ(flushed.size(), 1U);
    EXPECT_EQ(flushed[0].modelType, AdapterFrameworkType::FRAMEWORK_CANN_OM);
    EXPECT_EQ(flushed[0].modelFiles, std::vector<std::string>({"model.om"}));
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::READY);
    EXPECT_EQ(std::count(statuses.begin(), statuses.end(), ModelStatus::COMPILING), 1);
}

/**
 * @tc.name: Download_CompileCalledOncePerModel_001
 * @tc.desc: One ready callback triggers exactly one compile call per model, no duplicate compile
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Download_CompileCalledOncePerModel_001, TestSize.Level1)
{
    const std::string modelName = "fr03_once_model";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string omcPath = VersionDir(otaPath) + "/model.omc";
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    ExpectInstallConfig(configMock_, modelName, config);
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    ExpectFlushConfigOk(configMock_);
    ScriptCompileSuccessNameOnly(fakeExtend_, modelName, omcPath);

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::E_OK));

    EXPECT_EQ(fakeExtend_.calls.size(), 1U);
}

/**
 * @tc.name: Download_RetryableFailKeepsSourceThenSuccess_001
 * @tc.desc: A retryable failure does not delete the source mid-flow; retry success still rewrites the config
 *           (exhausted cleanup is covered by Compile_RetryableError_ExhaustedClearsCann_001)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Download_RetryableFailKeepsSourceThenSuccess_001, TestSize.Level1)
{
    const std::string modelName = "fr03_retry_once_model";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string versionDir = VersionDir(otaPath);
    std::string srcPath = versionDir + "/model.om";
    std::string omcPath = versionDir + "/model.omc";
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    ExpectInstallConfig(configMock_, modelName, config);
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    std::vector<ModelConfig> flushed;
    ExpectFlushConfigRecord(configMock_, flushed);
    fakeExtend_.actions.push_back([&modelName, &srcPath](const std::string &name, const std::string &path,
        int32_t modelType, std::string &) {
        EXPECT_EQ(name, modelName);
        EXPECT_EQ(path, srcPath);
        EXPECT_EQ(modelType, static_cast<int32_t>(AdapterFrameworkType::FRAMEWORK_CANN_OM));
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED);
    });
    fakeExtend_.actions.push_back([&modelName, &srcPath, &omcPath](const std::string &name, const std::string &path,
        int32_t, std::string &outPath) {
        EXPECT_EQ(name, modelName);
        EXPECT_EQ(path, srcPath);
        outPath = omcPath;
        return static_cast<int32_t>(MMSError::E_OK);
    });

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::E_OK));

    EXPECT_EQ(fakeExtend_.calls.size(), 2U);
    EXPECT_FALSE(FileUtils::IsExistPath(srcPath));
    // 无预落盘：仅收尾一次落盘
    ASSERT_EQ(flushed.size(), 1U);
    EXPECT_EQ(flushed[0].modelFiles, std::vector<std::string>({"model.omc"}));
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::READY);
}

/**
 * @tc.name: Compile_RetryableError_RetriesMaxThree_001
 * @tc.desc: Retryable compile errors are attempted exactly MAX_COMPILE_RETRY(3) times, then terminal
 *           UNDOWNLOADED
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Compile_RetryableError_RetriesMaxThree_001, TestSize.Level1)
{
    const std::string modelName = "fr03_retry_exhausted";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*configMock_, FlushModelConfig(_, _)).Times(0);
    SetCompileFallback(fakeExtend_, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED));

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    std::string srcPath;
    std::string outputPath;
    EXPECT_EQ(manager_->TryCompileModel(info, config, srcPath, outputPath),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED));
    EXPECT_EQ(fakeExtend_.calls.size(), static_cast<size_t>(FR03_MAX_COMPILE_RETRY));
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::UNDOWNLOADED);
}

/**
 * @tc.name: Compile_RetrySucceedsOnThirdAttempt_001
 * @tc.desc: Two retryable failures followed by a success return E_OK with the artifact path; the caller's
 *           FinalizeCompileResult writes READY before the config flush
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Compile_RetrySucceedsOnThirdAttempt_001, TestSize.Level1)
{
    const std::string modelName = "fr03_retry_success";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string versionDir = VersionDir(otaPath);
    std::string srcPath = versionDir + "/model.om";
    std::string omcPath = versionDir + "/model.omc";
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    SetCompileFallback(fakeExtend_, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED));
    fakeExtend_.actions.push_back([](const std::string &, const std::string &, int32_t, std::string &) {
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED);
    });
    fakeExtend_.actions.push_back([](const std::string &, const std::string &, int32_t, std::string &) {
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED);
    });
    fakeExtend_.actions.push_back([&omcPath](const std::string &, const std::string &, int32_t,
        std::string &outPath) {
        outPath = omcPath;
        return static_cast<int32_t>(MMSError::E_OK);
    });

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    std::string srcPathResult;
    std::string outputPath;
    EXPECT_EQ(manager_->TryCompileModel(info, config, srcPathResult, outputPath),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(fakeExtend_.calls.size(), static_cast<size_t>(FR03_MAX_COMPILE_RETRY));
    EXPECT_EQ(srcPathResult, srcPath);
    EXPECT_EQ(outputPath, omcPath);
    // 编译编排层只写 COMPILING；READY 由调用方在配置落盘成功后写（本用例只验证返回契约）
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::COMPILING);
}

/**
 * @tc.name: Compile_RetryableError_ExhaustedClearsCann_001
 * @tc.desc: Exhausted retries delete the .om source and the partial same-name .omc, report compile failure
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Compile_RetryableError_ExhaustedClearsCann_001, TestSize.Level1)
{
    const std::string modelName = "fr03_exhausted_cann";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string versionDir = VersionDir(otaPath);
    std::string srcPath = versionDir + "/model.om";
    std::string partialOmcPath = versionDir + "/model.omc";
    CreateDummyFile(partialOmcPath);
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    SetCompileFallback(fakeExtend_, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED));

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    std::string srcPathResult;
    std::string outputPath;
    EXPECT_EQ(manager_->TryCompileModel(info, config, srcPathResult, outputPath),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED));
    EXPECT_EQ(fakeExtend_.calls.size(), static_cast<size_t>(FR03_MAX_COMPILE_RETRY));
    EXPECT_FALSE(FileUtils::IsExistPath(srcPath));
    EXPECT_FALSE(FileUtils::IsExistPath(partialOmcPath));
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::UNDOWNLOADED);
}

/**
 * @tc.name: Compile_InvalidParam_RetriedAndCleared_001
 * @tc.desc: E_INVALID_PARAM is not special-cased: same disposition as retry exhaustion - 3 attempts,
 *           source and partial .omc cleared, report compile failure, terminal UNDOWNLOADED
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Compile_InvalidParam_RetriedAndCleared_001, TestSize.Level1)
{
    const std::string modelName = "fr03_invalid_param";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string versionDir = VersionDir(otaPath);
    std::string srcPath = versionDir + "/model.om";
    std::string partialOmcPath = versionDir + "/model.omc";
    CreateDummyFile(partialOmcPath);
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    SetCompileFallback(fakeExtend_, static_cast<int32_t>(MMSError::E_INVALID_PARAM));

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    std::string srcPathResult;
    std::string outputPath;
    EXPECT_EQ(manager_->TryCompileModel(info, config, srcPathResult, outputPath),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED));
    EXPECT_EQ(fakeExtend_.calls.size(), static_cast<size_t>(FR03_MAX_COMPILE_RETRY));
    // 与重试耗尽同口径：源文件与半成品一并清理，终态 UNDOWNLOADED
    EXPECT_FALSE(FileUtils::IsExistPath(srcPath));
    EXPECT_FALSE(FileUtils::IsExistPath(partialOmcPath));
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::UNDOWNLOADED);
}

/**
 * @tc.name: Retrigger_ConvergedFromCompiling_Recompiles_001
 * @tc.desc: SA restart recompiles models converged from COMPILING in the current round
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Retrigger_ConvergedFromCompiling_Recompiles_001, TestSize.Level1)
{
    const std::string modelName = "fr03_retrigger_ok";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string versionDir = VersionDir(otaPath);
    std::string srcPath = versionDir + "/model.om";
    std::string omcPath = versionDir + "/model.omc";
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    // 判定源取 ROM 声明，安装事实（版本/使能）取 OTA 安装记录
    ExpectIsModelSupported(configMock_, modelName, config);
    ModelConfig otaConfig = config;
    otaConfig.modelEnable = true;
    ExpectOtaConfig(configMock_, modelName, otaConfig);
    ExpectConvergedModels(statusMock_, {modelName});
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    std::vector<ModelConfig> flushed;
    ExpectFlushConfigRecord(configMock_, flushed);
    ScriptCompileSuccess(fakeExtend_, modelName, srcPath,
        static_cast<int32_t>(AdapterFrameworkType::FRAMEWORK_CANN_OM), omcPath, true);

    manager_->RetriggerPendingCompile();

    EXPECT_FALSE(FileUtils::IsExistPath(srcPath));
    EXPECT_TRUE(FileUtils::IsExistPath(omcPath));
    ASSERT_EQ(flushed.size(), 1U);
    EXPECT_EQ(flushed[0].modelFiles, std::vector<std::string>({"model.omc"}));
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::READY);
}

/**
 * @tc.name: Retrigger_ConvergedSourceMissing_LogsOnly_001
 * @tc.desc: Converged model without source file converges to terminal UNDOWNLOADED with no compile call;
 *           RetriggerPendingCompile itself only logs, the redownload notify is backfilled on business
 *           re-registration (EX-3)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Retrigger_ConvergedSourceMissing_LogsOnly_001, TestSize.Level1)
{
    const std::string modelName = "fr03_retrigger_missing";
    std::string otaPath = PreparePluginModel(modelName, {});
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    ExpectIsModelSupported(configMock_, modelName, config);
    ModelConfig otaConfig = config;
    otaConfig.modelEnable = true;
    ExpectOtaConfig(configMock_, modelName, otaConfig);
    ExpectConvergedModels(statusMock_, {modelName});
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });

    manager_->RetriggerPendingCompile();

    EXPECT_TRUE(fakeExtend_.calls.empty());
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::UNDOWNLOADED);
}

/**
 * @tc.name: Retrigger_PermanentFailed_NotRetriggered_001
 * @tc.desc: Models not converged in the current round (e.g. permanent failures) are not retriggered (INV-3)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Retrigger_PermanentFailed_NotRetriggered_001, TestSize.Level1)
{
    const std::string modelName = "fr03_not_converged";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string srcPath = VersionDir(otaPath) + "/model.om";
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    EXPECT_CALL(*configMock_, IsModelSupported(_, _)).Times(0);
    // 未收敛集合为空：GetConvergedCompileModels 走 mock 默认返回（空集）
    manager_->RetriggerPendingCompile();

    EXPECT_TRUE(fakeExtend_.calls.empty());
    EXPECT_TRUE(FileUtils::IsExistPath(srcPath));
}

/**
 * @tc.name: Redownload_AfterCompileFailed_ReachesReady_001
 * @tc.desc: COMPILE_FAILED accepts re-download and the retried install reaches READY
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Redownload_AfterCompileFailed_ReachesReady_001, TestSize.Level1)
{
    const std::string modelName = "fr03_redownload";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string versionDir = VersionDir(otaPath);
    std::string srcPath = versionDir + "/model.om";
    std::string omcPath = versionDir + "/model.omc";
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    // Part 1: COMPILE_FAILED 状态允许重新触发下载（DownloadModelInner 不拒绝）
    manager_->modelNewVersions_.erase(modelName);
    EXPECT_CALL(*CommonUtilsMock::GetInstance(), CheckNetworkState(config.network))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    ExpectIsModelSupported(configMock_, modelName, config);
    ExpectGetModelStatus(statusMock_, modelName, ModelStatus::COMPILE_FAILED);
    ExpectInstallConfig(configMock_, modelName, config);
    EXPECT_CALL(*dlMock_, GetModelUpdateInfo(_, _))
        .WillRepeatedly([modelName](const ModelConfig &, ModelDownloadInfo &outInfo) {
            outInfo.SetName(modelName);
            outInfo.SetStatus(ModelStatus::NEED_UPDATE);
            outInfo.SetVersion(FR03_TEST_VERSION);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*dlMock_, Download(_))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    ModelDownloadInfo downloadInfo(modelName);
    EXPECT_EQ(manager_->DownloadModelInner(downloadInfo, true, 0, 0), static_cast<int32_t>(MMSError::E_OK));

    // Part 2: 重新下载完成后的回调再次编译成功，最终 READY
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    ExpectFlushConfigOk(configMock_);
    ScriptCompileSuccess(fakeExtend_, modelName, srcPath,
        static_cast<int32_t>(AdapterFrameworkType::FRAMEWORK_CANN_OM), omcPath, true);

    ModelDownloadInfo readyInfo = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), readyInfo),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(FileUtils::IsExistPath(omcPath));
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::READY);
}

/**
 * @tc.name: Notify_CompileFailed_ReportsInstallFailedWithErrorCode_001
 * @tc.desc: Compile failure is reported to business as INSTALL_FAILED plus MANAGE_E_MODEL_COMPILE_FAILED while
 *           the internal persisted terminal state stays UNDOWNLOADED
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Notify_CompileFailed_ReportsInstallFailedWithErrorCode_001, TestSize.Level1)
{
    const std::string modelName = "fr03_notify_compile_failed";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    std::vector<std::pair<int32_t, ModelStatus>> records;
    sptr<IModelStatusCallback> callback = new (std::nothrow) RecordingStatusCallback(records);
    manager_->callbacks_[modelName] = callback;

    ExpectInstallConfig(configMock_, modelName, config);
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    // 编译失败不再预落盘：全程零配置落盘
    EXPECT_CALL(*configMock_, FlushModelConfig(_, _)).Times(0);
    SetCompileFallback(fakeExtend_, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED));
    ExpectStartTimer(timerMock_);

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::E_OK));

    EXPECT_EQ(fakeExtend_.calls.size(), static_cast<size_t>(FR03_MAX_COMPILE_RETRY));
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].first, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED));
    EXPECT_EQ(records[0].second, ModelStatus::INSTALL_FAILED);
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::UNDOWNLOADED);
    ::testing::Mock::VerifyAndClearExpectations(timerMock_);
}

/**
 * @tc.name: Notify_DownloadSuccess_InstallingThenReady_001
 * @tc.desc: Business observes INSTALLING (install phase) then READY (compile done) and never COMPILING,
 *           without any extra notify at compile start
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Notify_DownloadSuccess_InstallingThenReady_001, TestSize.Level1)
{
    const std::string modelName = "fr03_notify_sequence";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string omcPath = VersionDir(otaPath) + "/model.omc";
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    std::vector<std::pair<int32_t, ModelStatus>> records;
    sptr<IModelStatusCallback> callback = new (std::nothrow) RecordingStatusCallback(records);
    manager_->callbacks_[modelName] = callback;

    ExpectInstallConfig(configMock_, modelName, config);
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    ExpectFlushConfigOk(configMock_);
    ScriptCompileSuccessNameOnly(fakeExtend_, modelName, omcPath);
    ExpectStartTimer(timerMock_);

    ModelDownloadInfo installingInfo = MakeReadyInfo(modelName);
    installingInfo.SetStatus(ModelStatus::INSTALLING);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), installingInfo),
        static_cast<int32_t>(MMSError::E_OK));
    ModelDownloadInfo readyInfo = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), readyInfo),
        static_cast<int32_t>(MMSError::E_OK));

    ASSERT_EQ(records.size(), 2U);
    EXPECT_EQ(records[0].first, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(records[0].second, ModelStatus::INSTALLING);
    EXPECT_EQ(records[1].first, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(records[1].second, ModelStatus::READY);
    ::testing::Mock::VerifyAndClearExpectations(timerMock_);
}

/**
 * @tc.name: RegisterCallback_CompileFailedModel_ReportsRedownload_001
 * @tc.desc: SA restart recovery: a model left on COMPILE_FAILED is reported once the business re-registers with
 *           INSTALL_FAILED plus MANAGE_E_MODEL_COMPILE_FAILED, prompting re-download
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, RegisterCallback_CompileFailedModel_ReportsRedownload_001, TestSize.Level1)
{
    const std::string modelName = "fr03_register_compile_failed";
    ModelConfig config;
    config.modelName = modelName;
    config.modelVersionCode = FR03_TEST_VERSION;
    config.modelEnable = true;

    std::vector<std::pair<int32_t, ModelStatus>> records;
    sptr<IModelStatusCallback> callback = new (std::nothrow) RecordingStatusCallback(records);

    ExpectIsModelSupportedOnce(configMock_, modelName, config);
    ExpectGetModelStatus(statusMock_, modelName, ModelStatus::COMPILE_FAILED);
    ExpectStartTimer(timerMock_);

    ModelDownloadInfo info(modelName);
    info.SetVersion(FR03_TEST_VERSION);
    EXPECT_EQ(manager_->RegisterStatusCallback(info, callback), static_cast<int32_t>(MMSError::E_OK));

    EXPECT_TRUE(fakeExtend_.calls.empty());
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].first, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED));
    EXPECT_EQ(records[0].second, ModelStatus::INSTALL_FAILED);
    ::testing::Mock::VerifyAndClearExpectations(timerMock_);
}

/**
 * @tc.name: RegisterCallback_ReadyModel_NoRedownloadNotify_001
 * @tc.desc: Registration for a model that is not compile-failed pushes no notification back to business
 *           (EX-3 negative)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, RegisterCallback_ReadyModel_NoRedownloadNotify_001, TestSize.Level1)
{
    const std::string modelName = "fr03_register_ready";
    ModelConfig config;
    config.modelName = modelName;
    config.modelVersionCode = FR03_TEST_VERSION;
    config.modelEnable = true;

    std::vector<std::pair<int32_t, ModelStatus>> records;
    sptr<IModelStatusCallback> callback = new (std::nothrow) RecordingStatusCallback(records);

    ExpectIsModelSupportedOnce(configMock_, modelName, config);
    ExpectGetModelStatus(statusMock_, modelName, ModelStatus::READY);
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _)).Times(0);

    ModelDownloadInfo info(modelName);
    info.SetVersion(FR03_TEST_VERSION);
    EXPECT_EQ(manager_->RegisterStatusCallback(info, callback), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(records.empty());
    ::testing::Mock::VerifyAndClearExpectations(timerMock_);
}

/**
 * @tc.name: RegisterCallback_UndownloadedConverged_ReportsRedownload_001
 * @tc.desc: SA restart recovery second arm: a converged model whose retriggered compile failed again rests on
 *           terminal UNDOWNLOADED and is reported with INSTALL_FAILED plus
 *           MANAGE_E_MODEL_COMPILE_FAILED on re-registration
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, RegisterCallback_UndownloadedConverged_ReportsRedownload_001, TestSize.Level1)
{
    const std::string modelName = "fr03_register_undownloaded_converged";
    ModelConfig config;
    config.modelName = modelName;
    config.modelVersionCode = FR03_TEST_VERSION;
    config.modelEnable = true;

    std::vector<std::pair<int32_t, ModelStatus>> records;
    sptr<IModelStatusCallback> callback = new (std::nothrow) RecordingStatusCallback(records);

    ExpectIsModelSupportedOnce(configMock_, modelName, config);
    ExpectConvergedModels(statusMock_, {modelName});
    ExpectGetModelStatus(statusMock_, modelName, ModelStatus::UNDOWNLOADED);
    ExpectStartTimer(timerMock_);

    ModelDownloadInfo info(modelName);
    info.SetVersion(FR03_TEST_VERSION);
    EXPECT_EQ(manager_->RegisterStatusCallback(info, callback), static_cast<int32_t>(MMSError::E_OK));

    EXPECT_TRUE(fakeExtend_.calls.empty());
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].first, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED));
    EXPECT_EQ(records[0].second, ModelStatus::INSTALL_FAILED);
    ::testing::Mock::VerifyAndClearExpectations(timerMock_);
}

/**
 * @tc.name: RegisterCallback_UndownloadedNotConverged_Silent_001
 * @tc.desc: UNDOWNLOADED alone is not enough: a historically failed model outside the converged set pushes no
 *           notification on re-registration (final UNDOWNLOADED reason unknown, EX-3 negative)
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, RegisterCallback_UndownloadedNotConverged_Silent_001, TestSize.Level1)
{
    const std::string modelName = "fr03_register_undownloaded_not_converged";
    ModelConfig config;
    config.modelName = modelName;
    config.modelVersionCode = FR03_TEST_VERSION;
    config.modelEnable = true;

    std::vector<std::pair<int32_t, ModelStatus>> records;
    sptr<IModelStatusCallback> callback = new (std::nothrow) RecordingStatusCallback(records);

    ExpectIsModelSupportedOnce(configMock_, modelName, config);
    ExpectConvergedModels(statusMock_, {});
    ExpectGetModelStatus(statusMock_, modelName, ModelStatus::UNDOWNLOADED);
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _)).Times(0);

    ModelDownloadInfo info(modelName);
    info.SetVersion(FR03_TEST_VERSION);
    EXPECT_EQ(manager_->RegisterStatusCallback(info, callback), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(records.empty());
    ::testing::Mock::VerifyAndClearExpectations(timerMock_);
}

/**
 * @tc.name: Query_CompilingAndCompileFailed_MapToInstalling_001
 * @tc.desc: 查询面业务状态映射：内部 COMPILING(12)/COMPILE_FAILED(13) 经
 *           GetInstallModelInfo 对外统一呈现为 INSTALLING；READY/UNDOWNLOADED 原样返回
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Query_CompilingAndCompileFailed_MapToInstalling_001, TestSize.Level1)
{
    const std::string modelName = "fr03_query_status_map";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});
    ExpectInstallConfig(configMock_, modelName, config);

    EXPECT_CALL(*statusMock_, GetModelStatus(_))
        .WillOnce(Return(ModelStatus::COMPILING))
        .WillOnce(Return(ModelStatus::COMPILE_FAILED))
        .WillOnce(Return(ModelStatus::READY))
        .WillOnce(Return(ModelStatus::UNDOWNLOADED));

    ModelDownloadInfo compilingInfo;
    EXPECT_EQ(manager_->GetInstallModelInfo(modelName, compilingInfo), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(compilingInfo.GetStatus(), ModelStatus::INSTALLING);

    ModelDownloadInfo compileFailedInfo;
    EXPECT_EQ(manager_->GetInstallModelInfo(modelName, compileFailedInfo), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(compileFailedInfo.GetStatus(), ModelStatus::INSTALLING);

    ModelDownloadInfo readyInfo;
    EXPECT_EQ(manager_->GetInstallModelInfo(modelName, readyInfo), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(readyInfo.GetStatus(), ModelStatus::READY);

    ModelDownloadInfo undownloadedInfo;
    EXPECT_EQ(manager_->GetInstallModelInfo(modelName, undownloadedInfo), static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(undownloadedInfo.GetStatus(), ModelStatus::UNDOWNLOADED);
}

/**
 * @tc.name: Compile_SourceMissingAtDownload_NoRetryNoDelete_001
 * @tc.desc: 下载期源文件缺失：TryCompileModel 在进入重试循环前即返回，编译入口零调用、
 *           无 Compile attempt 重试、不删目录内其他文件，内部终态落 UNDOWNLOADED
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Compile_SourceMissingAtDownload_NoRetryNoDelete_001, TestSize.Level1)
{
    const std::string modelName = "fr03_source_missing";
    // 版本目录内只有 versionInfo.xml，没有 model.om 源文件
    std::string otaPath = PreparePluginModel(modelName, {"versionInfo.xml"});
    std::string versionDir = VersionDir(otaPath);
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    ExpectInstallConfig(configMock_, modelName, config);
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    // 源缺失在重试循环前返回：编译零调用，零配置落盘
    EXPECT_CALL(*configMock_, FlushModelConfig(_, _)).Times(0);

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::E_OK));

    EXPECT_TRUE(fakeExtend_.calls.empty());
    EXPECT_TRUE(FileUtils::IsExistPath(versionDir + "/versionInfo.xml"));
    EXPECT_FALSE(FileUtils::IsExistPath(versionDir + "/model.om"));
    EXPECT_EQ(std::count(statuses.begin(), statuses.end(), ModelStatus::COMPILING), 1);
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::UNDOWNLOADED);
    EXPECT_EQ(std::count(statuses.begin(), statuses.end(), ModelStatus::COMPILE_FAILED), 0);
    EXPECT_EQ(std::count(statuses.begin(), statuses.end(), ModelStatus::INSTALL_FAILED), 0);
}

/**
 * @tc.name: Compile_RetryInProgress_NoIntermediateFailureNotify_001
 * @tc.desc: 重试期业务侧不可见中间失败：前两次编译失败、第三次成功时，内部状态只出现
 *           COMPILING（不出现 COMPILE_FAILED/INSTALL_FAILED），业务通知仅携带成功错误码 E_OK，最终返回 E_OK
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Compile_RetryInProgress_NoIntermediateFailureNotify_001, TestSize.Level1)
{
    const std::string modelName = "fr03_retry_no_notify";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string versionDir = VersionDir(otaPath);
    std::string omcPath = versionDir + "/model.omc";
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    std::vector<std::pair<int32_t, ModelStatus>> records;
    sptr<IModelStatusCallback> callback = new (std::nothrow) RecordingStatusCallback(records);
    manager_->callbacks_[modelName] = callback;

    ExpectInstallConfig(configMock_, modelName, config);
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    ExpectFlushConfigOk(configMock_);
    SetCompileFallback(fakeExtend_, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED));
    fakeExtend_.actions.push_back([](const std::string &, const std::string &, int32_t, std::string &) {
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED);
    });
    fakeExtend_.actions.push_back([](const std::string &, const std::string &, int32_t, std::string &) {
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED);
    });
    fakeExtend_.actions.push_back([&omcPath](const std::string &, const std::string &, int32_t,
        std::string &outPath) {
        CreateDummyFile(omcPath);
        outPath = omcPath;
        return static_cast<int32_t>(MMSError::E_OK);
    });
    ExpectStartTimer(timerMock_);

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::E_OK));

    EXPECT_EQ(fakeExtend_.calls.size(), static_cast<size_t>(FR03_MAX_COMPILE_RETRY));
    EXPECT_EQ(std::count(statuses.begin(), statuses.end(), ModelStatus::COMPILING), 1);
    EXPECT_EQ(std::count(statuses.begin(), statuses.end(), ModelStatus::COMPILE_FAILED), 0);
    EXPECT_EQ(std::count(statuses.begin(), statuses.end(), ModelStatus::INSTALL_FAILED), 0);
    EXPECT_EQ(std::count(statuses.begin(), statuses.end(), ModelStatus::READY), 1);
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::READY);

    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].first, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(records[0].second, ModelStatus::READY);
    ::testing::Mock::VerifyAndClearExpectations(timerMock_);
}

/**
 * @tc.name: Update_CompiledModelNewVersion_Recompiles_001
 * @tc.desc: 已编译模型的 OTA 安装条目（modelType=OMC、needsCompile=false）不阻断二次编译：新版本 READY
 *           回调按 ROM 白名单声明（CANN_OM、needsCompile=true）重新进入编译并重写产物
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Update_CompiledModelNewVersion_Recompiles_001, TestSize.Level1)
{
    const std::string modelName = "fr03_update_recompile";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string versionDir = VersionDir(otaPath);
    std::string srcPath = versionDir + "/model.om";
    std::string omcPath = versionDir + "/model.omc";
    // ROM 声明：CANN_OM 源模型、需编译（判定与编译输入只取 ROM 声明，不读 OTA 旧条目）
    ModelConfig romConfig = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM,
        {"model.om"});

    ExpectIsModelSupported(configMock_, modelName, romConfig);
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    std::vector<ModelConfig> flushed;
    ExpectFlushConfigRecord(configMock_, flushed);
    ScriptCompileSuccess(fakeExtend_, modelName, srcPath,
        static_cast<int32_t>(AdapterFrameworkType::FRAMEWORK_CANN_OM), omcPath, true);

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::E_OK));

    EXPECT_FALSE(FileUtils::IsExistPath(srcPath));
    EXPECT_TRUE(FileUtils::IsExistPath(omcPath));
    // 无预落盘：仅收尾一次落盘（OMC 产物条目）
    ASSERT_EQ(flushed.size(), 1U);
    EXPECT_EQ(flushed[0].modelFiles, std::vector<std::string>({"model.omc"}));
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.front(), ModelStatus::COMPILING);
    EXPECT_EQ(statuses.back(), ModelStatus::READY);
}

/**
 * @tc.name: Retrigger_NoOtaRecord_ResolvesFromInstallDir_001
 * @tc.desc: SA 重启触发场景：收敛模型缺少 OTA 安装记录（编译期无预落盘）时，
 *           从 otaPath 下 mtime 最新的版本目录反推版本继续编译，收尾置 READY（重启续编译核心链路）
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Retrigger_NoOtaRecord_ResolvesFromInstallDir_001, TestSize.Level1)
{
    const std::string modelName = "fr03_retrigger_no_ota";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string versionDir = VersionDir(otaPath);
    std::string srcPath = versionDir + "/model.om";
    std::string omcPath = versionDir + "/model.omc";
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    ExpectIsModelSupported(configMock_, modelName, config);
    ExpectConvergedModels(statusMock_, {modelName});
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    ExpectFlushConfigOk(configMock_);
    ScriptCompileSuccess(fakeExtend_, modelName, srcPath,
        static_cast<int32_t>(AdapterFrameworkType::FRAMEWORK_CANN_OM), omcPath, true);

    manager_->RetriggerPendingCompile();

    EXPECT_FALSE(FileUtils::IsExistPath(srcPath));
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.front(), ModelStatus::COMPILING);
    EXPECT_EQ(statuses.back(), ModelStatus::READY);
}

/**
 * @tc.name: Retrigger_Submit_DefersCompileWithCompiling_001
 * @tc.desc: Init 重触发改为异步投递：先预置 COMPILING 并交给定时器，不在提交阶段同步编译
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Retrigger_Submit_DefersCompileWithCompiling_001, TestSize.Level1)
{
    const std::string modelName = "fr03_retrigger_submit";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    ExpectIsModelSupported(configMock_, modelName, config);
    ModelConfig otaConfig = config;
    otaConfig.modelEnable = true;
    ExpectOtaConfig(configMock_, modelName, otaConfig);
    ExpectConvergedModels(statusMock_, {modelName});
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _)).WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    manager_->SubmitRetriggerCompile();

    EXPECT_TRUE(fakeExtend_.calls.empty());
    ASSERT_EQ(statuses.size(), 1U);
    EXPECT_EQ(statuses[0], ModelStatus::COMPILING);
    ::testing::Mock::VerifyAndClearExpectations(timerMock_);
}

/**
 * @tc.name: Retrigger_SubmitTimerFailed_RollsBackUndownloaded_001
 * @tc.desc: 定时器投递失败时回退 COMPILING → UNDOWNLOADED，避免 COMPILING 常驻导致 SA 无法卸载
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Retrigger_SubmitTimerFailed_RollsBackUndownloaded_001, TestSize.Level1)
{
    const std::string modelName = "fr03_retrigger_submit_fail";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    ExpectIsModelSupported(configMock_, modelName, config);
    ModelConfig otaConfig = config;
    otaConfig.modelEnable = true;
    ExpectOtaConfig(configMock_, modelName, otaConfig);
    ExpectConvergedModels(statusMock_, {modelName});
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _)).WillOnce(Return(static_cast<int32_t>(MMSError::E_FAULT)));

    manager_->SubmitRetriggerCompile();

    ASSERT_EQ(statuses.size(), 2U);
    EXPECT_EQ(statuses[0], ModelStatus::COMPILING);
    EXPECT_EQ(statuses[1], ModelStatus::UNDOWNLOADED);
    ::testing::Mock::VerifyAndClearExpectations(timerMock_);
}

/**
 * @tc.name: Retrigger_SubmitDeferredTask_CompilesToReady_001
 * @tc.desc: 定时器任务真正执行重编译并回到 READY，异步投递不改变重触发结果
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Retrigger_SubmitDeferredTask_CompilesToReady_001, TestSize.Level1)
{
    const std::string modelName = "fr03_retrigger_deferred";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string srcPath = VersionDir(otaPath) + "/model.om";
    std::string omcPath = VersionDir(otaPath) + "/model.omc";
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    ExpectIsModelSupported(configMock_, modelName, config);
    ModelConfig otaConfig = config;
    otaConfig.modelEnable = true;
    ExpectOtaConfig(configMock_, modelName, otaConfig);
    ExpectConvergedModels(statusMock_, {modelName});
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    std::vector<ModelConfig> flushed;
    ExpectFlushConfigRecord(configMock_, flushed);
    ScriptCompileSuccess(fakeExtend_, modelName, srcPath,
        static_cast<int32_t>(AdapterFrameworkType::FRAMEWORK_CANN_OM), omcPath, true);
    ExpectStartTimer(timerMock_);

    manager_->SubmitRetriggerCompile();

    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.front(), ModelStatus::COMPILING);
    EXPECT_EQ(statuses.back(), ModelStatus::READY);
    EXPECT_FALSE(FileUtils::IsExistPath(srcPath));
    EXPECT_TRUE(FileUtils::IsExistPath(omcPath));
    ::testing::Mock::VerifyAndClearExpectations(timerMock_);
}

/**
 * @tc.name: Retrigger_CompileFailed_NotifiesRegisteredCallback_001
 * @tc.desc: 异步重编译失败时，已注册回调立即补发 INSTALL_FAILED（MANAGE_E_MODEL_COMPILE_FAILED），
 *           避免失败发生在注册之后而通知丢失
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Retrigger_CompileFailed_NotifiesRegisteredCallback_001, TestSize.Level1)
{
    const std::string modelName = "fr03_retrigger_notify";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    ExpectIsModelSupported(configMock_, modelName, config);
    ModelConfig otaConfig = config;
    otaConfig.modelEnable = true;
    ExpectOtaConfig(configMock_, modelName, otaConfig);
    ExpectConvergedModels(statusMock_, {modelName});
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    SetCompileFallback(fakeExtend_, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED));
    std::vector<std::pair<int32_t, ModelStatus>> records;
    sptr<IModelStatusCallback> callback = new (std::nothrow) RecordingStatusCallback(records);
    manager_->callbacks_[modelName] = callback;
    ExpectStartTimer(timerMock_);

    manager_->SubmitRetriggerCompile();

    EXPECT_EQ(fakeExtend_.calls.size(), static_cast<size_t>(FR03_MAX_COMPILE_RETRY));
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].first, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED));
    EXPECT_EQ(records[0].second, ModelStatus::INSTALL_FAILED);
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::UNDOWNLOADED);
    ::testing::Mock::VerifyAndClearExpectations(timerMock_);
}

/**
 * @tc.name: Update_CompileFailed_NoConfigFlush_001
 * @tc.desc: 更新场景编译失败：无预落盘则全程零配置落盘，OTA 不残留任何本版本条目——
 *           重启续编译的版本载体由 otaPath 下 mtime 最新的版本目录承担
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Update_CompileFailed_NoConfigFlush_001, TestSize.Level1)
{
    const std::string modelName = "fr03_update_compile_fail";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    ModelConfig romConfig = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM,
        {"model.om"});

    ExpectIsModelSupported(configMock_, modelName, romConfig);
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    // 编译失败发生在首次落盘前：全程零 FlushModelConfig
    EXPECT_CALL(*configMock_, FlushModelConfig(_, _)).Times(0);
    SetCompileFallback(fakeExtend_, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED));

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::E_OK));

    EXPECT_EQ(fakeExtend_.calls.size(), static_cast<size_t>(FR03_MAX_COMPILE_RETRY));
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::UNDOWNLOADED);
}

/**
 * @tc.name: FirstInstall_CompileFailed_NoConfigFlush_001
 * @tc.desc: 首装场景编译失败（无旧安装条目）：同样零配置落盘，不残留"已安装"假象
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, FirstInstall_CompileFailed_NoConfigFlush_001, TestSize.Level1)
{
    const std::string modelName = "fr03_first_compile_fail";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    ExpectIsModelSupported(configMock_, modelName, config);
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*configMock_, FlushModelConfig(_, _)).Times(0);
    SetCompileFallback(fakeExtend_, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED));

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::E_OK));

    EXPECT_EQ(fakeExtend_.calls.size(), static_cast<size_t>(FR03_MAX_COMPILE_RETRY));
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::UNDOWNLOADED);
}

/**
 * @tc.name: Update_FinalizeFailed_InstallFailed_001
 * @tc.desc: 更新场景编译成功但收尾落盘失败：无预落盘无回滚，仅一次收尾落盘（失败）；
 *           通知面 INSTALL_FAILED 携带真实落盘错误码、落盘面保持 INSTALL_FAILED（重试走原地重装），
 *           返回值为落盘错误码（下载侧保现场）
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Update_FinalizeFailed_InstallFailed_001, TestSize.Level1)
{
    const std::string modelName = "fr03_update_finalize_fail";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string versionDir = VersionDir(otaPath);
    std::string srcPath = versionDir + "/model.om";
    std::string omcPath = versionDir + "/model.omc";
    ModelConfig romConfig = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM,
        {"model.om"});

    std::vector<std::pair<int32_t, ModelStatus>> records;
    sptr<IModelStatusCallback> callback = new (std::nothrow) RecordingStatusCallback(records);
    manager_->callbacks_[modelName] = callback;

    ExpectIsModelSupported(configMock_, modelName, romConfig);
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    // 仅一次收尾落盘且失败（isAdd=true），无 B2 回滚
    std::vector<bool> flushIsAddSeq;
    EXPECT_CALL(*configMock_, FlushModelConfig(_, _))
        .WillRepeatedly([&flushIsAddSeq](const std::vector<ModelConfig> &, bool isAdd) {
            flushIsAddSeq.push_back(isAdd);
            return static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED);
        });
    ScriptCompileSuccess(fakeExtend_, modelName, srcPath,
        static_cast<int32_t>(AdapterFrameworkType::FRAMEWORK_CANN_OM), omcPath, true);
    ExpectStartTimer(timerMock_);

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    // FinishInstallFailed 返回真实落盘错误码：下载侧据此提前返回，保全任务与 zip 现场供重试
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED));

    // 仅收尾落盘一次且失败，无回滚
    ASSERT_EQ(flushIsAddSeq.size(), 1U);
    EXPECT_TRUE(flushIsAddSeq[0]);
    // 通知面按 INSTALL_FAILED 上报业务方（通知错误码为真实落盘错误码）；
    // 落盘面保持 INSTALL_FAILED，业务重试经 Resume 走原地重装
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].first, static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED));
    EXPECT_EQ(records[0].second, ModelStatus::INSTALL_FAILED);
    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.back(), ModelStatus::INSTALL_FAILED);
    ::testing::Mock::VerifyAndClearExpectations(timerMock_);
}

/**
 * @tc.name: Retrigger_SubmitBuildConfigFalse_Skips_001
 * @tc.desc: 提交重触发时 BuildRetriggerCompileConfig 返回 false（ROM 声明 needsCompile=false）即跳过该模型：
 *           不置 COMPILING、不提交定时器（SubmitRetriggerCompile continue 分支）
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Retrigger_SubmitBuildConfigFalse_Skips_001, TestSize.Level1)
{
    const std::string modelName = "fr03_submit_build_false";
    ModelConfig romConfig = MakePluginConfig(modelName, "/data/service/el1/public/dcas_service/fr03_submit_build_false",
        AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});
    romConfig.needsCompile = false;  // NeedsCompile 为 false -> BuildRetriggerCompileConfig 返回 false
    ExpectIsModelSupported(configMock_, modelName, romConfig);
    ExpectConvergedModels(statusMock_, {modelName});
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _)).Times(0);
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _)).Times(0);

    manager_->SubmitRetriggerCompile();

    ::testing::Mock::VerifyAndClearExpectations(timerMock_);
}

/**
 * @tc.name: Retrigger_SubmitSetCompilingFailed_Skips_001
 * @tc.desc: 提交重触发时置 COMPILING 失败：记录一次尝试后跳过该模型，submitted 为空不提交定时器
 *           （SubmitRetriggerCompile SetModelStatus 失败告警分支）
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Retrigger_SubmitSetCompilingFailed_Skips_001, TestSize.Level1)
{
    const std::string modelName = "fr03_submit_set_fail";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});
    ExpectIsModelSupported(configMock_, modelName, config);
    ModelConfig otaConfig = config;
    otaConfig.modelEnable = true;
    ExpectOtaConfig(configMock_, modelName, otaConfig);
    ExpectConvergedModels(statusMock_, {modelName});
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED);
        });
    EXPECT_CALL(*timerMock_, StartTimer(_, _, _)).Times(0);

    manager_->SubmitRetriggerCompile();

    ASSERT_EQ(statuses.size(), 1U);
    EXPECT_EQ(statuses[0], ModelStatus::COMPILING);
    ::testing::Mock::VerifyAndClearExpectations(timerMock_);
}

/**
 * @tc.name: Retrigger_FinalizeFailed_SetsInstallFailed_001
 * @tc.desc: 重触发编译成功但收尾落盘失败：FinalizeCompileResult 返回错误后置 INSTALL_FAILED
 *           避免 COMPILING 常驻，业务重试经 Resume 走原地重装（RetriggerCompileModel 收尾失败分支）
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Retrigger_FinalizeFailed_SetsInstallFailed_001, TestSize.Level1)
{
    const std::string modelName = "fr03_retrigger_finalize_fail";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string srcPath = VersionDir(otaPath) + "/model.om";
    std::string omcPath = VersionDir(otaPath) + "/model.omc";
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});
    ExpectIsModelSupported(configMock_, modelName, config);
    ModelConfig otaConfig = config;
    otaConfig.modelEnable = true;
    ExpectOtaConfig(configMock_, modelName, otaConfig);
    ExpectConvergedModels(statusMock_, {modelName});
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    // 编译成功但仅有的收尾落盘失败 -> FinalizeCompileResult 返回错误，置 INSTALL_FAILED；无预落盘无回滚
    std::vector<bool> flushIsAddSeq;
    EXPECT_CALL(*configMock_, FlushModelConfig(_, _))
        .WillRepeatedly([&flushIsAddSeq](const std::vector<ModelConfig> &, bool isAdd) {
            flushIsAddSeq.push_back(isAdd);
            return static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED);
        });
    ScriptCompileSuccess(fakeExtend_, modelName, srcPath,
        static_cast<int32_t>(AdapterFrameworkType::FRAMEWORK_CANN_OM), omcPath, true);

    manager_->RetriggerPendingCompile();

    ASSERT_FALSE(statuses.empty());
    EXPECT_EQ(statuses.front(), ModelStatus::COMPILING);
    // 收尾失败按 INSTALL_FAILED 收敛，业务重试经 Resume 走原地重装
    EXPECT_EQ(statuses.back(), ModelStatus::INSTALL_FAILED);
    // 仅一次收尾落盘（isAdd=true，失败），无 B2 回滚
    ASSERT_EQ(flushIsAddSeq.size(), 1U);
    EXPECT_TRUE(flushIsAddSeq.back());
}

/**
 * @tc.name: GetModelBasePath_CoverBranches_001
 * @tc.desc: GetModelBasePath 取径分支：CLOUD_ROM 直接取 otaPath（无版本子目录）、
 *           PLUGIN 无版本时回落 romPath、全空返回空串
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, GetModelBasePath_CoverBranches_001, TestSize.Level1)
{
    ModelConfig cloudRom;
    cloudRom.updateType = UpdateType::CLOUD_ROM;
    cloudRom.otaPath = "/data/service/el1/public/dcas_service/fr03_cloud";
    EXPECT_EQ(manager_->GetModelBasePath(cloudRom), FileUtils::NormalizePath(cloudRom.otaPath));

    ModelConfig romFallback;
    romFallback.romPath = "/data/service/el1/public/dcas_service/fr03_rom";
    EXPECT_EQ(manager_->GetModelBasePath(romFallback), FileUtils::NormalizePath(romFallback.romPath));

    ModelConfig empty;
    EXPECT_EQ(manager_->GetModelBasePath(empty), "");
}

/**
 * @tc.name: GetSourceModelPath_CoverBranches_001
 * @tc.desc: GetSourceModelPath 取源分支：非 CANN_OM 类型不支持、basePath/modelFiles 为空返回空、
 *           跳过非 .om 文件后命中 .om 源
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, GetSourceModelPath_CoverBranches_001, TestSize.Level1)
{
    // 非 CANN_OM 类型：不支持，返回空
    ModelConfig msl = MakePluginConfig("fr03_src_msl", "/data/service/el1/public/dcas_service/fr03_src_msl",
        AdapterFrameworkType::FRAMEWORK_MSL, {"model.ms"});
    EXPECT_EQ(manager_->GetSourceModelPath(msl), "");

    // CANN_OM 但 basePath 为空（无 otaPath/version/romPath）
    ModelConfig noBase;
    noBase.modelType = AdapterFrameworkType::FRAMEWORK_CANN_OM;
    noBase.modelFiles = {"model.om"};
    EXPECT_EQ(manager_->GetSourceModelPath(noBase), "");

    // CANN_OM 但 modelFiles 为空
    ModelConfig noFiles = MakePluginConfig("fr03_src_nofiles",
        "/data/service/el1/public/dcas_service/fr03_src_nofiles",
        AdapterFrameworkType::FRAMEWORK_CANN_OM, {});
    EXPECT_EQ(manager_->GetSourceModelPath(noFiles), "");

    // 跳过非 .om 文件，命中 .om 源
    const std::string modelName = "fr03_src_skip";
    std::string otaPath = PreparePluginModel(modelName, {"note.txt", "model.om"});
    ModelConfig skipConfig = MakePluginConfig(modelName, otaPath,
        AdapterFrameworkType::FRAMEWORK_CANN_OM, {"note.txt", "model.om"});
    EXPECT_EQ(manager_->GetSourceModelPath(skipConfig),
        FileUtils::NormalizePath(VersionDir(otaPath) + "/model.om"));
}

/**
 * @tc.name: CleanupCompileArtifacts_CoverBranches_001
 * @tc.desc: CleanupCompileArtifacts 清理分支：srcPath 为空直接返回、删除源失败仅告警、
 *           非 .om 后缀不做产物清理、正常 .om 源删除成功
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, CleanupCompileArtifacts_CoverBranches_001, TestSize.Level1)
{
    const std::string modelName = "fr03_cleanup";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string versionDir = VersionDir(otaPath);
    std::string srcPath = versionDir + "/model.om";
    ModelConfig cann = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    // srcPath 为空：不删除任何文件
    manager_->CleanupCompileArtifacts(cann, "");
    EXPECT_TRUE(FileUtils::IsExistPath(srcPath));
    // 删除不存在的源失败仅告警；后缀非 .om 不进入产物清理
    manager_->CleanupCompileArtifacts(cann, versionDir + "/absent.txt");
    EXPECT_TRUE(FileUtils::IsExistPath(srcPath));
    // 正常 .om 源：删除成功
    manager_->CleanupCompileArtifacts(cann, srcPath);
    EXPECT_FALSE(FileUtils::IsExistPath(srcPath));
}

/**
 * @tc.name: HandleCompileResult_NonSourceFileAndNonCann_001
 * @tc.desc: HandleCompileResult 改写分支：非源文件原样保留、非 CANN_OM 类型不改写为 OMC
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, HandleCompileResult_NonSourceFileAndNonCann_001, TestSize.Level1)
{
    const std::string modelName = "fr03_handle";
    ModelDownloadInfo info = MakeReadyInfo(modelName);
    ModelConfig config = MakePluginConfig(modelName, "/data/service/el1/public/dcas_service/fr03_handle",
        AdapterFrameworkType::FRAMEWORK_MSL, {"note.txt"});
    std::vector<ModelConfig> flushed;
    ExpectFlushConfigRecord(configMock_, flushed);

    int32_t ret = manager_->HandleCompileResult(info, config,
        "/data/service/el1/public/dcas_service/fr03_handle/2000000001/model.om",
        "/data/service/el1/public/dcas_service/fr03_handle/2000000001/model.omc");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(flushed.size(), 1U);
    // 非源文件保留；非 CANN_OM 不改 modelType
    EXPECT_EQ(flushed[0].modelFiles, std::vector<std::string>({"note.txt"}));
    EXPECT_EQ(flushed[0].modelType, AdapterFrameworkType::FRAMEWORK_MSL);
}

/**
 * @tc.name: FinalizeCompileResult_SetReadyFail_KeepsSource_001
 * @tc.desc: 收尾置 READY 失败时返回错误且不落配置、不删除源文件（READY 先于落盘，失败即中止收尾）
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, FinalizeCompileResult_SetReadyFail_KeepsSource_001, TestSize.Level1)
{
    const std::string modelName = "fr03_finalize_ready_fail";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string srcPath = VersionDir(otaPath) + "/model.om";
    std::string omcPath = VersionDir(otaPath) + "/model.omc";
    CreateDummyFile(omcPath);
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});
    // 置 READY 失败即中止，不进入配置落盘
    EXPECT_CALL(*configMock_, FlushModelConfig(_, _)).Times(0);
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED)));

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->FinalizeCompileResult(info, config, srcPath, omcPath),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED));
    // 置 READY 失败：不删除源文件
    EXPECT_TRUE(FileUtils::IsExistPath(srcPath));
}

/**
 * @tc.name: RemoveSourceModelFiles_SkipsNonSourceAndDeleteFail_001
 * @tc.desc: RemoveSourceModelFiles 删除分支：跳过非源文件、删除存在的源成功、重复删除失败仅告警
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, RemoveSourceModelFiles_SkipsNonSourceAndDeleteFail_001, TestSize.Level1)
{
    const std::string modelName = "fr03_remove_src";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string versionDir = VersionDir(otaPath);
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM,
        {"note.txt", "model.om"});

    // note.txt 被跳过；model.om 删除成功
    manager_->RemoveSourceModelFiles(config);
    EXPECT_FALSE(FileUtils::IsExistPath(versionDir + "/model.om"));
    // 再删一次：源已不存在，删除失败仅告警
    manager_->RemoveSourceModelFiles(config);
    EXPECT_FALSE(FileUtils::IsExistPath(versionDir + "/model.om"));
}

/**
 * @tc.name: TryCompileModel_SetCompilingFail_ReturnsError_001
 * @tc.desc: TryCompileModel 置 COMPILING 失败时直接返回该错误码，不进入编译（早退分支）
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, TryCompileModel_SetCompilingFail_ReturnsError_001, TestSize.Level1)
{
    const std::string modelName = "fr03_try_set_fail";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED)));

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    std::string srcPath;
    std::string outputPath;
    EXPECT_EQ(manager_->TryCompileModel(info, config, srcPath, outputPath),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED));
    EXPECT_TRUE(fakeExtend_.calls.empty());
    EXPECT_TRUE(srcPath.empty());
    EXPECT_TRUE(outputPath.empty());
}

/**
 * @tc.name: FinishCompileFailed_NoRollback_StillOk_001
 * @tc.desc: FinishCompileFailed 无预落盘回滚，仅通知 INSTALL_FAILED，状态置 INSTALL_FAILED，返回 E_OK
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, FinishCompileFailed_NoRollback_StillOk_001, TestSize.Level1)
{
    const std::string modelName = "fr03_rollback_fail";
    ModelConfig config = MakePluginConfig(modelName, "/data/service/el1/public/dcas_service/fr03_rollback_fail",
        AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});
    // 无预落盘则无回滚：全程零配置落盘
    EXPECT_CALL(*configMock_, FlushModelConfig(_, _)).Times(0);
    ModelDownloadInfo info = MakeReadyInfo(modelName);

    EXPECT_EQ(manager_->FinishCompileFailed(info, config,
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_COMPILE_FAILED)),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALL_FAILED);
}

/**
 * @tc.name: FinishInstallFailed_ReturnsFlushError_001
 * @tc.desc: Finish InstallFailed 返回真实落盘错误码（含置 INSTALL_FAILED 失败场景），
 *           finished 置 true，通知面固定 INSTALL_FAILED
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, FinishInstallFailed_ReturnsFlushError_001, TestSize.Level1)
{
    const std::string modelName = "fr03_install_fail_status";
    // 置 INSTALL_FAILED 失败：不影响返回值，仍返回真实落盘错误码
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED)));
    ModelDownloadInfo info = MakeReadyInfo(modelName);
    bool finished = false;

    EXPECT_EQ(manager_->FinishInstallFailed(info,
        static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED), finished),
        static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED));
    EXPECT_TRUE(finished);
    EXPECT_EQ(info.GetStatus(), ModelStatus::INSTALL_FAILED);
}

/**
 * @tc.name: ResolveLatestVersionFromInstallDir_MtimeLatest_001
 * @tc.desc: 版本目录反推规则：只认实际含 .om 源文件的版本目录（无 .om 的候选被跳过），
 *           并取 last_write_time 最新的目录作为待编译版本
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, ResolveLatestVersionFromInstallDir_MtimeLatest_001, TestSize.Level1)
{
    const std::string modelName = "fr03_resolve_version";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    // 更新场景的历史版本目录：无 .om（已编译完成被清理），不得被选中
    std::string oldVersion = "1000000001";
    EXPECT_TRUE(FileUtils::CreateDirectory(otaPath + "/" + oldVersion, FR03_DIR_PERMISSION));
    std::string resolvedOld;
    ASSERT_TRUE(manager_->ResolveLatestVersionFromInstallDir(config, resolvedOld));
    // 无 .om 的 1000000001 被跳过，仍选中夹具自带含 .om 的版本目录
    EXPECT_EQ(resolvedOld, FR03_TEST_VERSION);

    // 另一个版本目录：含 .om 且 last_write_time 更新，应被选中为续编译版本
    std::string newerVersion = "3000000003";
    std::string newerDir = otaPath + "/" + newerVersion;
    EXPECT_TRUE(FileUtils::CreateDirectory(newerDir, FR03_DIR_PERMISSION));
    CreateDummyFile(newerDir + "/model.om");
    std::error_code ec;
    auto now = std::filesystem::file_time_type::clock::now();
    std::filesystem::last_write_time(newerDir, now, ec);
    ASSERT_FALSE(ec);
    std::filesystem::last_write_time(VersionDir(otaPath), now - std::chrono::hours(1), ec);
    ASSERT_FALSE(ec);

    std::string resolved;
    ASSERT_TRUE(manager_->ResolveLatestVersionFromInstallDir(config, resolved));
    EXPECT_EQ(resolved, newerVersion);
}

/**
 * @tc.name: ResolveLatestVersionFromInstallDir_NumericOverMtime_001
 * @tc.desc: 旧版本目录被补 .lock / 清理触碰后 mtime 反超新版本目录时，仍按版本数值选中新版本目录
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, ResolveLatestVersionFromInstallDir_NumericOverMtime_001, TestSize.Level1)
{
    const std::string modelName = "fr03_resolve_version_numeric";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    std::string oldVersion = "3000000001";
    std::string newVersion = "3000000002";
    EXPECT_TRUE(FileUtils::CreateDirectory(otaPath + "/" + oldVersion, FR03_DIR_PERMISSION));
    EXPECT_TRUE(FileUtils::CreateDirectory(otaPath + "/" + newVersion, FR03_DIR_PERMISSION));
    CreateDummyFile(otaPath + "/" + oldVersion + "/model.om");
    CreateDummyFile(otaPath + "/" + newVersion + "/model.om");

    // 模拟旧目录在解压新版本后被写操作触碰：旧目录 mtime 反超新目录
    std::error_code ec;
    auto now = std::filesystem::file_time_type::clock::now();
    std::filesystem::last_write_time(otaPath + "/" + oldVersion, now, ec);
    ASSERT_FALSE(ec);
    std::filesystem::last_write_time(otaPath + "/" + newVersion, now - std::chrono::hours(1), ec);
    ASSERT_FALSE(ec);

    std::string resolved;
    ASSERT_TRUE(manager_->ResolveLatestVersionFromInstallDir(config, resolved));
    EXPECT_EQ(resolved, newVersion);
}

/**
 * @tc.name: Download_SetReadyFail_SetsInstallFailed_001
 * @tc.desc: 编译成功但置 READY 失败：不落配置、直接按 INSTALL_FAILED 收尾，通知面携带状态错误码，
 *           返回该错误码由下载侧保现场；业务重试经 Resume 重下重装
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Download_SetReadyFail_SetsInstallFailed_001, TestSize.Level1)
{
    const std::string modelName = "fr03_ready_fail";
    std::string otaPath = PreparePluginModel(modelName, {"model.om"});
    std::string versionDir = VersionDir(otaPath);
    std::string srcPath = versionDir + "/model.om";
    std::string omcPath = versionDir + "/model.omc";
    ModelConfig config = MakePluginConfig(modelName, otaPath, AdapterFrameworkType::FRAMEWORK_CANN_OM, {"model.om"});

    std::vector<std::pair<int32_t, ModelStatus>> records;
    sptr<IModelStatusCallback> callback = new (std::nothrow) RecordingStatusCallback(records);
    manager_->callbacks_[modelName] = callback;

    ExpectIsModelSupported(configMock_, modelName, config);
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            // 置 COMPILING（进编译）成功；置 READY 失败；按 INSTALL_FAILED 收尾成功
            if (status == ModelStatus::READY) {
                return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED);
            }
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    // 置 READY 失败即中止，不进入配置落盘
    EXPECT_CALL(*configMock_, FlushModelConfig(_, _)).Times(0);
    ScriptCompileSuccess(fakeExtend_, modelName, srcPath,
        static_cast<int32_t>(AdapterFrameworkType::FRAMEWORK_CANN_OM), omcPath, true);
    ExpectStartTimer(timerMock_);

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED));

    // 按 INSTALL_FAILED 收尾，不再滞留 COMPILING
    ASSERT_EQ(statuses.size(), 2U);
    EXPECT_EQ(statuses[0], ModelStatus::COMPILING);
    EXPECT_EQ(statuses.back(), ModelStatus::INSTALL_FAILED);
    // 通知面单次 INSTALL_FAILED，携带状态错误码，无 READY/二次通知
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].first, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED));
    EXPECT_EQ(records[0].second, ModelStatus::INSTALL_FAILED);
    ::testing::Mock::VerifyAndClearExpectations(timerMock_);
}

/**
 * @tc.name: Download_NonCompileSetStatusFail_FallbackSucceeds_001
 * @tc.desc: 非编译路径 SetModelStatus 失败后降级重写 DOWNLOAD_FAILED 成功：模型不滞留中间态，
 *           仍以首个状态错误码单次通知 DOWNLOAD_FAILED 并提前返回（DTS2026121217482）
 * @tc.type: FUNC
 */
HWTEST_F(ModelFileManagerCompileTest, Download_NonCompileSetStatusFail_FallbackSucceeds_001, TestSize.Level1)
{
    const std::string modelName = "fr03_noncompile_set_fail_fallback";
    ModelConfig config = MakePluginConfig(modelName, FR03_TEST_ROOT, AdapterFrameworkType::FRAMEWORK_UNKNOWN, {});
    // needsCompile=false：IsPendingCompile 判 false，走非编译 SetModelStatus 路径
    config.needsCompile = false;
    ExpectIsModelSupported(configMock_, modelName, config);

    std::vector<std::pair<int32_t, ModelStatus>> records;
    sptr<IModelStatusCallback> callback = new (std::nothrow) RecordingStatusCallback(records);
    manager_->callbacks_[modelName] = callback;
    // 首次状态写入（READY）被拒；降级重写 DOWNLOAD_FAILED 成功
    std::vector<ModelStatus> statuses;
    EXPECT_CALL(*statusMock_, SetModelStatus(_, _))
        .WillOnce([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED);
        })
        .WillRepeatedly([&statuses](const std::string &, const ModelStatus &status) {
            statuses.push_back(status);
            return static_cast<int32_t>(MMSError::E_OK);
        });
    EXPECT_CALL(*configMock_, FlushModelConfig(_, _)).Times(0);

    // 通知经 MMSTimer 异步投递，须同步化采集
    ExpectStartTimer(timerMock_);

    ModelDownloadInfo info = MakeReadyInfo(modelName);
    EXPECT_EQ(manager_->DownLoadCallback(static_cast<int32_t>(MMSError::E_OK), info),
        static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED));

    // 状态面：READY 被拒后降级落 DOWNLOAD_FAILED，不滞留中间态
    ASSERT_EQ(statuses.size(), 2U);
    EXPECT_EQ(statuses[0], ModelStatus::READY);
    EXPECT_EQ(statuses[1], ModelStatus::DOWNLOAD_FAILED);
    // 通知面单次 DOWNLOAD_FAILED，携带首个状态错误码；不进入配置落盘
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].first, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED));
    EXPECT_EQ(records[0].second, ModelStatus::DOWNLOAD_FAILED);
    ::testing::Mock::VerifyAndClearExpectations(timerMock_);
}

// ---------------------------------------------------------------------------
// MmsExtendLoader branch coverage: exercise the SO load/unload helpers and the
// short-circuit/lifecycle branches that the compile-orchestration tests never
// reach (the adapter SO is typically absent in the UT environment).
// Private access is granted by the -Dprivate=public cflag on this target.
// ---------------------------------------------------------------------------
class MmsExtendLoaderBranchTest : public testing::Test {
protected:
    void SetUp() override
    {
        auto &loader = MmsExtendLoader::GetInstance();
        savedHandle_ = loader.extendHandle_;
        savedDownload_ = loader.downloadAdapter_;
        savedRuntime_ = loader.runtimeExtend_;
        savedLoaded_ = loader.extendsLoaded_;
    }

    void TearDown() override
    {
        // Restore the singleton to a clean, unloaded state so later tests are unaffected.
        auto &loader = MmsExtendLoader::GetInstance();
        loader.extendHandle_ = nullptr;
        loader.downloadAdapter_ = nullptr;
        loader.runtimeExtend_ = nullptr;
        loader.extendsLoaded_ = false;
        (void)savedHandle_;
        (void)savedDownload_;
        (void)savedRuntime_;
        (void)savedLoaded_;
    }

    void *savedHandle_ = nullptr;
    IModelDownloadAdapter *savedDownload_ = nullptr;
    IModelRuntimeExtend *savedRuntime_ = nullptr;
    bool savedLoaded_ = false;
};

/**
 * @tc.name: ExtendLoader_LoadMissingSo_001
 * @tc.desc: LoadSo returns nullptr and logs when the SO cannot be opened (handle == nullptr branch)
 * @tc.type: FUNC
 */
HWTEST_F(MmsExtendLoaderBranchTest, ExtendLoader_LoadMissingSo_001, TestSize.Level1)
{
    auto &loader = MmsExtendLoader::GetInstance();
    EXPECT_EQ(loader.LoadSo("/data/local/tmp/mms_definitely_missing_extend.so"), nullptr);
}

/**
 * @tc.name: ExtendLoader_UnloadSo_001
 * @tc.desc: UnloadSo nulls a non-null handle and tolerates an already-null handle (both branches)
 * @tc.type: FUNC
 */
HWTEST_F(MmsExtendLoaderBranchTest, ExtendLoader_UnloadSo_001, TestSize.Level1)
{
    auto &loader = MmsExtendLoader::GetInstance();
    void *handle = dlopen(nullptr, RTLD_NOW);
    ASSERT_NE(handle, nullptr);
    loader.UnloadSo(handle);
    EXPECT_EQ(handle, nullptr);

    void *nullHandle = nullptr;
    loader.UnloadSo(nullHandle);
    EXPECT_EQ(nullHandle, nullptr);
}

/**
 * @tc.name: ExtendLoader_CreateMissingSymbol_001
 * @tc.desc: CreateExtend returns nullptr when the factory symbol is absent (createFunc == nullptr)
 * @tc.type: FUNC
 */
HWTEST_F(MmsExtendLoaderBranchTest, ExtendLoader_CreateMissingSymbol_001, TestSize.Level1)
{
    auto &loader = MmsExtendLoader::GetInstance();
    void *handle = dlopen(nullptr, RTLD_NOW);
    ASSERT_NE(handle, nullptr);
    EXPECT_EQ(loader.CreateExtend<IModelDownloadAdapter>(
        handle, "mms_missing_download_symbol", "download"), nullptr);
    EXPECT_EQ(loader.CreateExtend<IModelRuntimeExtend>(
        handle, "mms_missing_runtime_symbol", "runtime"), nullptr);
}

/**
 * @tc.name: ExtendLoader_LoadExtendsAlreadyLoaded_001
 * @tc.desc: LoadExtends short-circuits when extendsLoaded_ is already true
 * @tc.type: FUNC
 */
HWTEST_F(MmsExtendLoaderBranchTest, ExtendLoader_LoadExtendsAlreadyLoaded_001, TestSize.Level1)
{
    auto &loader = MmsExtendLoader::GetInstance();
    loader.extendsLoaded_ = true;
    EXPECT_EQ(loader.LoadExtends(), static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ExtendLoader_LoadExtendsMissingSo_001
 * @tc.desc: LoadExtends tolerates an absent adapter SO, marks loaded and reports success
 * @tc.type: FUNC
 */
HWTEST_F(MmsExtendLoaderBranchTest, ExtendLoader_LoadExtendsMissingSo_001, TestSize.Level1)
{
    auto &loader = MmsExtendLoader::GetInstance();
    loader.extendsLoaded_ = false;
    loader.extendHandle_ = nullptr;
    loader.downloadAdapter_ = nullptr;
    loader.runtimeExtend_ = nullptr;

    EXPECT_EQ(loader.LoadExtends(), static_cast<int32_t>(MMSError::E_OK));
    // Either the SO is absent (null handle) or it loaded successfully; in both cases
    // the loader reports the loaded state. Clean up a possibly-loaded real SO.
    EXPECT_TRUE(loader.extendsLoaded_);
    if (loader.extendHandle_ != nullptr) {
        loader.UnloadExtends();
        EXPECT_FALSE(loader.extendsLoaded_);
    } else {
        loader.extendsLoaded_ = false;
    }
}

/**
 * @tc.name: ExtendLoader_UnloadExtendsNullHandle_001
 * @tc.desc: UnloadExtends clears the loaded flag even when no handle is held (extendHandle_ == nullptr)
 * @tc.type: FUNC
 */
HWTEST_F(MmsExtendLoaderBranchTest, ExtendLoader_UnloadExtendsNullHandle_001, TestSize.Level1)
{
    auto &loader = MmsExtendLoader::GetInstance();
    loader.extendsLoaded_ = true;
    loader.extendHandle_ = nullptr;
    loader.downloadAdapter_ = nullptr;
    loader.runtimeExtend_ = nullptr;
    loader.UnloadExtends();
    EXPECT_FALSE(loader.extendsLoaded_);
    EXPECT_EQ(loader.extendHandle_, nullptr);
}

/**
 * @tc.name: ExtendLoader_UnloadExtendsWithHandle_001
 * @tc.desc: UnloadExtends with a non-null handle whose destroy symbols are absent nulls the
 *           adapter pointers and releases the handle (extendHandle_ != nullptr / missing destroy)
 * @tc.type: FUNC
 */
HWTEST_F(MmsExtendLoaderBranchTest, ExtendLoader_UnloadExtendsWithHandle_001, TestSize.Level1)
{
    auto &loader = MmsExtendLoader::GetInstance();
    void *handle = dlopen(nullptr, RTLD_NOW);
    ASSERT_NE(handle, nullptr);
    loader.extendsLoaded_ = true;
    loader.extendHandle_ = handle;
    loader.downloadAdapter_ = nullptr;
    loader.runtimeExtend_ = nullptr;
    loader.UnloadExtends();
    EXPECT_EQ(loader.extendHandle_, nullptr);
    EXPECT_EQ(loader.downloadAdapter_, nullptr);
    EXPECT_EQ(loader.runtimeExtend_, nullptr);
    EXPECT_FALSE(loader.extendsLoaded_);
}

}  // namespace ModelManagerService
}  // namespace OHOS
