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
#include "model_config_manager.h"
#include "cloud_config_manager.h"
#include "file_utils.h"
#include "mms_error_code.h"
#include "preference_manager.h"
#include "cJSON.h"
#include <fstream>
#include <sstream>
#include <vector>
#include <map>
#include <string>
#include <thread>
#include <future>

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {

class ModelConfigManagerCommonTest : public ::testing::Test {
protected:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}
    void SetUp() override
    {
        PreferenceManager::GetInstance().InitPreference();
    }
    void TearDown() override {}
};

HWTEST_F(ModelConfigManagerCommonTest, GetInstance001, TestSize.Level1)
{
    ModelConfigManager& instance1 = ModelConfigManager::GetInstance();
    ModelConfigManager& instance2 = ModelConfigManager::GetInstance();
    EXPECT_EQ(&instance1, &instance2);
}

HWTEST_F(ModelConfigManagerCommonTest, GetInstanceConcurrent001, TestSize.Level1)
{
    constexpr int threadCount = 10;
    std::vector<std::future<ModelConfigManager*>> futures;
    for (int i = 0; i < threadCount; ++i) {
        futures.emplace_back(std::async(std::launch::async, []() -> ModelConfigManager* {
            return &ModelConfigManager::GetInstance();
        }));
    }
    std::vector<ModelConfigManager*> instances;
    for (auto& future : futures) {
        instances.push_back(future.get());
    }
    ModelConfigManager* firstInstance = instances[0];
    for (int i = 1; i < threadCount; ++i) {
        EXPECT_EQ(instances[i], firstInstance);
    }
}

HWTEST_F(ModelConfigManagerCommonTest, GetModelConfigUnknown001, TestSize.Level1)
{
    ModelConfig modelConfig;
    int32_t ret = ModelConfigManager::GetInstance().GetModelConfig("testModel", modelConfig);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelConfigManagerCommonTest, IsModelSupportedUnknown001, TestSize.Level1)
{
    ModelConfig config;
    bool result = ModelConfigManager::GetInstance().IsModelSupported("testModel", config);
    EXPECT_FALSE(result);
}

HWTEST_F(ModelConfigManagerCommonTest, GetInstallModelConfigUnknown001, TestSize.Level1)
{
    ModelConfig modelConfig;
    int32_t ret = ModelConfigManager::GetInstance().GetInstallModelConfig("testModel", modelConfig);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(ModelConfigManagerCommonTest, GetAllModelConfig001, TestSize.Level1)
{
    std::vector<ModelConfig> modelConfigs;
    ASSERT_NO_FATAL_FAILURE(ModelConfigManager::GetInstance().GetAllModelConfig(modelConfigs));
}

// ---------------------------------------------------------------------------
// HTTPS cloud configuration tests
// ---------------------------------------------------------------------------
#ifdef MMS_USE_CLOUD_CONFIG
class CloudConfigManagerTest : public ModelConfigManagerCommonTest {
protected:
    void SetUp() override
    {
        PreferenceManager::GetInstance().InitPreference();
    }
};

HWTEST_F(CloudConfigManagerTest, ParseModelVersionValid001, TestSize.Level1)
{
    ModelVersion v = ParseModelVersion("v1.2.3");
    EXPECT_TRUE(v.valid);
    EXPECT_EQ(v.major, 1);
    EXPECT_EQ(v.minor, 2);
    EXPECT_EQ(v.patch, 3);
    // Install-directory underscore spelling is also accepted.
    ModelVersion u = ParseModelVersion("v1_2_0");
    EXPECT_TRUE(u.valid);
    EXPECT_EQ(u.major, 1);
    EXPECT_EQ(u.minor, 2);
    EXPECT_EQ(u.patch, 0);
    // Two-segment spelling is accepted with patch defaulting to 0.
    ModelVersion w = ParseModelVersion("v1.2");
    EXPECT_TRUE(w.valid);
    EXPECT_EQ(w.major, 1);
    EXPECT_EQ(w.minor, 2);
    EXPECT_EQ(w.patch, 0);
}

HWTEST_F(CloudConfigManagerTest, ParseModelVersionInvalid001, TestSize.Level1)
{
    EXPECT_FALSE(ParseModelVersion("").valid);
    EXPECT_FALSE(ParseModelVersion("1.2.0").valid);
    EXPECT_FALSE(ParseModelVersion("v1").valid);
    // Mixed separators within one string are rejected.
    EXPECT_FALSE(ParseModelVersion("v1.2_0").valid);
    EXPECT_FALSE(ParseModelVersion("v1..0").valid);
    EXPECT_FALSE(ParseModelVersion("v.a.0").valid);
    EXPECT_FALSE(ParseModelVersion("v1.2.x").valid);
}

HWTEST_F(CloudConfigManagerTest, FormatModelVersion001, TestSize.Level1)
{
    EXPECT_EQ(FormatModelVersion(0, 0, 0), "v0.0.0");
    EXPECT_EQ(FormatModelVersion(3, 11, 7), "v3.11.7");
    EXPECT_EQ(FormatModelVersionDir(1, 2, 0), "v1_2_0");
}

HWTEST_F(CloudConfigManagerTest, GetLatestVersion001, TestSize.Level1)
{
    std::vector<std::string> versions = {"v1.0.0", "v1.3.0", "v2.1.0", "v2.0.5"};
    ModelVersion latest = GetLatestVersion(versions);
    EXPECT_TRUE(latest.valid);
    EXPECT_EQ(latest.major, 2);
    EXPECT_EQ(latest.minor, 1);
    EXPECT_EQ(latest.patch, 0);
}

HWTEST_F(CloudConfigManagerTest, GetLatestVersionForMajor001, TestSize.Level1)
{
    std::vector<std::string> versions = {"v1.0.0", "v1.5.2", "v2.1.0"};
    ModelVersion v = GetLatestVersionForMajor(versions, 1);
    EXPECT_TRUE(v.valid);
    EXPECT_EQ(v.major, 1);
    EXPECT_EQ(v.minor, 5);
    EXPECT_EQ(v.patch, 2);
    EXPECT_FALSE(GetLatestVersionForMajor(versions, 9).valid);
}

HWTEST_F(CloudConfigManagerTest, IsSameMajorUpdate001, TestSize.Level1)
{
    std::vector<std::string> versions = {"v1.0.0", "v1.5.0", "v2.1.0"};
    EXPECT_TRUE(IsSameMajorUpdate(ParseModelVersion("v1.2.0"), versions));
    // A newer patch within the same minor also counts.
    EXPECT_TRUE(IsSameMajorUpdate(ParseModelVersion("v1.5.0"), {"v1.5.3"}));
    EXPECT_FALSE(IsSameMajorUpdate(ParseModelVersion("v1.5.3"), versions));
    // A newer major alone is not an automatic same-major update.
    EXPECT_FALSE(IsSameMajorUpdate(ParseModelVersion("v2.1.0"), versions));
    EXPECT_FALSE(IsSameMajorUpdate(ParseModelVersion("v0.0.0"), versions));
}

HWTEST_F(CloudConfigManagerTest, MergeSupportList001, TestSize.Level1)
{
    const std::string body = R"({"modellist":[
        {"modelName": "cloud_model_a", "enable": true, "supportVersions": ["v1.0.0", "v1.1.0"], "updateType": "HTTPS"},
        {"modelName": "cloud_model_b", "enable": false, "supportVersions": ["v2.0.0"], "updateType": "HTTPS"}
    ]})";
    std::vector<std::string> newModels;
    int32_t ret = CloudConfigManager::GetInstance().MergeSupportList(body, newModels);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    ModelConfig configA;
    ASSERT_EQ(CloudConfigManager::GetInstance().GetModelConfig("cloud_model_a", configA),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(configA.supportVersions.size(), 2u);
    EXPECT_TRUE(configA.modelEnable);
    EXPECT_EQ(configA.updateType, UpdateType::HTTPS);
}

HWTEST_F(CloudConfigManagerTest, MergeSupportListInvalid001, TestSize.Level1)
{
    std::vector<std::string> newModels;
    EXPECT_NE(CloudConfigManager::GetInstance().MergeSupportList("not json", newModels),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_NE(CloudConfigManager::GetInstance().MergeSupportList(R"({"foo":1})", newModels),
        static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(CloudConfigManagerTest, MergePreservesInstallVersion001, TestSize.Level1)
{
    const std::string first = R"({"modellist":[
        {"modelName": "keep_ver_model", "enable": true, "supportVersions": ["v1.0.0"], "updateType": "HTTPS"}
    ]})";
    std::vector<std::string> newModels;
    ASSERT_EQ(CloudConfigManager::GetInstance().MergeSupportList(first, newModels),
        static_cast<int32_t>(MMSError::E_OK));

    // Simulate an installed baseline through the flush/add path.
    ModelConfig installed;
    ASSERT_EQ(CloudConfigManager::GetInstance().GetModelConfig("keep_ver_model", installed),
        static_cast<int32_t>(MMSError::E_OK));
    installed.modelVersionCode = "v1.0.0";
    EXPECT_EQ(CloudConfigManager::GetInstance().FlushModelConfig({installed}, true),
        static_cast<int32_t>(MMSError::E_OK));

    // Re-merge with newer supportVersions; installed baseline must survive.
    const std::string second = R"({"modellist":[
        {"modelName": "keep_ver_model", "enable": true, "supportVersions": ["v1.0.0", "v1.2.0"], "updateType": "HTTPS"}
    ]})";
    ASSERT_EQ(CloudConfigManager::GetInstance().MergeSupportList(second, newModels),
        static_cast<int32_t>(MMSError::E_OK));
    ModelConfig after;
    ASSERT_EQ(CloudConfigManager::GetInstance().GetModelConfig("keep_ver_model", after),
        static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(after.modelVersionCode, "v1.0.0");
    EXPECT_EQ(after.supportVersions.size(), 2u);
}

HWTEST_F(CloudConfigManagerTest, FlushModelConfigEmpty001, TestSize.Level1)
{
    std::vector<ModelConfig> modelConfigs;
    EXPECT_EQ(ModelConfigManager::GetInstance().FlushModelConfig(modelConfigs, true),
        static_cast<int32_t>(MMSError::E_OK));
}
#endif // MMS_USE_CLOUD_CONFIG


}  // namespace ModelManagerService
}  // namespace OHOS
