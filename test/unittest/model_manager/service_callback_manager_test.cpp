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

#include "service_callback_manager.h"
#include "mms_error_code.h"
#include "model_download_info.h"

constexpr int32_t TEST_PID_A = 100;
constexpr int32_t TEST_PID_B = 200;
constexpr int32_t TEST_PID_C = 300;

namespace OHOS {
namespace ModelManagerService {

using namespace testing::ext;
using ::testing::Return;
using ::testing::_;

class MockModelStatusCallback : public IModelStatusCallback {
public:
    MOCK_METHOD(ErrCode, OnModelStatusChanged, (int32_t error, const ModelDownloadInfo &info), (override));
    sptr<IRemoteObject> AsObject() override { return nullptr; }
};

class ServiceCallbackManagerTest : public testing::Test {
public:
    void SetUp() override
    {
        manager_ = ServiceCallbackManager::GetInstance();
    }

    void TearDown() override
    {
        // Clean up all callbacks
        if (manager_ != nullptr) {
            manager_->ClearCallbacksByPid(TEST_PID_A);
            manager_->ClearCallbacksByPid(TEST_PID_B);
            manager_->ClearCallbacksByPid(TEST_PID_C);
        }
    }

protected:
    sptr<ServiceCallbackManager> manager_;
};

// ========== RegisterCallback ==========

/**
 * @tc.name: RegisterCallback_EmptyModelName_001
 * @tc.desc: Test RegisterCallback with empty model name, should return E_INVALID_PARAM
 * @tc.type: FUNC
 */
HWTEST_F(ServiceCallbackManagerTest, RegisterCallback_EmptyModelName_001, TestSize.Level1)
{
    sptr<MockModelStatusCallback> callback = new MockModelStatusCallback();
    int32_t ret = manager_->RegisterCallback(100, "", callback);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: RegisterCallback_NullCallback_001
 * @tc.desc: Test RegisterCallback with nullptr callback, should return E_INVALID_PARAM
 * @tc.type: FUNC
 */
HWTEST_F(ServiceCallbackManagerTest, RegisterCallback_NullCallback_001, TestSize.Level1)
{
    int32_t ret = manager_->RegisterCallback(100, "test_model", nullptr);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: RegisterCallback_Success_001
 * @tc.desc: Test RegisterCallback success for single PID and model
 * @tc.type: FUNC
 */
HWTEST_F(ServiceCallbackManagerTest, RegisterCallback_Success_001, TestSize.Level1)
{
    sptr<MockModelStatusCallback> callback = new MockModelStatusCallback();
    int32_t ret = manager_->RegisterCallback(100, "test_model", callback);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: RegisterCallback_MultiplePidsSameModel_001
 * @tc.desc: Test registering callbacks from multiple PIDs for the same model
 * @tc.type: FUNC
 */
HWTEST_F(ServiceCallbackManagerTest, RegisterCallback_MultiplePidsSameModel_001, TestSize.Level1)
{
    sptr<MockModelStatusCallback> callback1 = new MockModelStatusCallback();
    sptr<MockModelStatusCallback> callback2 = new MockModelStatusCallback();

    int32_t ret1 = manager_->RegisterCallback(100, "test_model", callback1);
    int32_t ret2 = manager_->RegisterCallback(200, "test_model", callback2);
    EXPECT_EQ(ret1, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(ret2, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: RegisterCallback_SamePidMultipleModels_001
 * @tc.desc: Test registering callbacks from same PID for different models
 * @tc.type: FUNC
 */
HWTEST_F(ServiceCallbackManagerTest, RegisterCallback_SamePidMultipleModels_001, TestSize.Level1)
{
    sptr<MockModelStatusCallback> callback1 = new MockModelStatusCallback();
    sptr<MockModelStatusCallback> callback2 = new MockModelStatusCallback();

    int32_t ret1 = manager_->RegisterCallback(100, "model_a", callback1);
    int32_t ret2 = manager_->RegisterCallback(100, "model_b", callback2);
    EXPECT_EQ(ret1, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(ret2, static_cast<int32_t>(MMSError::E_OK));
}

// ========== UnregisterCallback ==========

/**
 * @tc.name: UnregisterCallback_NoRegisteredModel_001
 * @tc.desc: Test UnregisterCallback when model has no registered callbacks
 * @tc.type: FUNC
 */
HWTEST_F(ServiceCallbackManagerTest, UnregisterCallback_NoRegisteredModel_001, TestSize.Level1)
{
    int32_t ret = manager_->UnregisterCallback(100, "nonexistent_model");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: UnregisterCallback_PidMapBecomesEmpty_001
 * @tc.desc: Test UnregisterCallback when removing the last PID causes model entry to be cleaned up
 * @tc.type: FUNC
 */
HWTEST_F(ServiceCallbackManagerTest, UnregisterCallback_PidMapBecomesEmpty_001, TestSize.Level1)
{
    sptr<MockModelStatusCallback> callback = new MockModelStatusCallback();
    manager_->RegisterCallback(100, "test_model", callback);

    int32_t ret = manager_->UnregisterCallback(100, "test_model");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    // After unregister, OnModelStatusChanged should find no callbacks
    ModelDownloadInfo info("test_model");
    info.SetStatus(ModelStatus::DOWNLOADING);
    ret = manager_->OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));  // no callbacks, but not an error
}

/**
 * @tc.name: UnregisterCallback_PidMapNotEmptied_001
 * @tc.desc: Test UnregisterCallback when other PIDs still exist for the same model
 * @tc.type: FUNC
 */
HWTEST_F(ServiceCallbackManagerTest, UnregisterCallback_PidMapNotEmptied_001, TestSize.Level1)
{
    sptr<MockModelStatusCallback> callback1 = new MockModelStatusCallback();
    sptr<MockModelStatusCallback> callback2 = new MockModelStatusCallback();
    manager_->RegisterCallback(100, "test_model", callback1);
    manager_->RegisterCallback(200, "test_model", callback2);

    int32_t ret = manager_->UnregisterCallback(100, "test_model");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    // PID 200's callback should still be notified
    ModelDownloadInfo info("test_model");
    info.SetStatus(ModelStatus::DOWNLOADING);
    EXPECT_CALL(*callback2, OnModelStatusChanged(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    ret = manager_->OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

// ========== OnModelStatusChanged ==========

/**
 * @tc.name: OnModelStatusChanged_NoRegisteredCallbacks_001
 * @tc.desc: Test OnModelStatusChanged when no callbacks registered for the model
 * @tc.type: FUNC
 */
HWTEST_F(ServiceCallbackManagerTest, OnModelStatusChanged_NoRegisteredCallbacks_001, TestSize.Level1)
{
    ModelDownloadInfo info("nonexistent_model");
    info.SetStatus(ModelStatus::DOWNLOADING);
    int32_t ret = manager_->OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: OnModelStatusChanged_MultiplePidsNotified_001
 * @tc.desc: Test OnModelStatusChanged notifies all registered PIDs
 * @tc.type: FUNC
 */
HWTEST_F(ServiceCallbackManagerTest, OnModelStatusChanged_MultiplePidsNotified_001, TestSize.Level1)
{
    sptr<MockModelStatusCallback> callback1 = new MockModelStatusCallback();
    sptr<MockModelStatusCallback> callback2 = new MockModelStatusCallback();
    manager_->RegisterCallback(100, "test_model", callback1);
    manager_->RegisterCallback(200, "test_model", callback2);

    ModelDownloadInfo info("test_model");
    info.SetStatus(ModelStatus::DOWNLOADING);

    EXPECT_CALL(*callback1, OnModelStatusChanged(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*callback2, OnModelStatusChanged(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: OnModelStatusChanged_OnlyMatchingModelNotified_001
 * @tc.desc: Test OnModelStatusChanged only notifies callbacks registered for the matching model name
 * @tc.type: FUNC
 */
HWTEST_F(ServiceCallbackManagerTest, OnModelStatusChanged_OnlyMatchingModelNotified_001, TestSize.Level1)
{
    sptr<MockModelStatusCallback> callback1 = new MockModelStatusCallback();
    sptr<MockModelStatusCallback> callback2 = new MockModelStatusCallback();
    manager_->RegisterCallback(100, "model_a", callback1);
    manager_->RegisterCallback(200, "model_b", callback2);

    ModelDownloadInfo info("model_a");
    info.SetStatus(ModelStatus::DOWNLOADING);

    EXPECT_CALL(*callback1, OnModelStatusChanged(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    // callback2 for model_b should NOT be called

    int32_t ret = manager_->OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

// ========== ClearCallbacksByPid ==========

/**
 * @tc.name: ClearCallbacksByPid_MultipleModels_001
 * @tc.desc: Test ClearCallbacksByPid removes callbacks from all models for the given PID
 * @tc.type: FUNC
 */
HWTEST_F(ServiceCallbackManagerTest, ClearCallbacksByPid_MultipleModels_001, TestSize.Level1)
{
    sptr<MockModelStatusCallback> callback1 = new MockModelStatusCallback();
    sptr<MockModelStatusCallback> callback2 = new MockModelStatusCallback();
    sptr<MockModelStatusCallback> callback3 = new MockModelStatusCallback();
    manager_->RegisterCallback(100, "model_a", callback1);
    manager_->RegisterCallback(100, "model_b", callback2);
    manager_->RegisterCallback(200, "model_a", callback3);

    manager_->ClearCallbacksByPid(100);

    // PID 100 should no longer receive notifications for model_a or model_b
    // PID 200 should still receive notifications for model_a
    ModelDownloadInfo infoA("model_a");
    infoA.SetStatus(ModelStatus::DOWNLOADING);
    EXPECT_CALL(*callback3, OnModelStatusChanged(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    int32_t ret = manager_->OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), infoA);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: OnModelStatusChanged_NullCallbackSkipped_002
 * @tc.desc: A null callback entry in the pid map is skipped (line 73 false branch)
 *           while the valid callback for the same model is still notified.
 * @tc.type: FUNC
 */
HWTEST_F(ServiceCallbackManagerTest, OnModelStatusChanged_NullCallbackSkipped_002, TestSize.Level1)
{
    sptr<MockModelStatusCallback> callback = new MockModelStatusCallback();
    ASSERT_EQ(manager_->RegisterCallback(100, "test_model", callback), static_cast<int32_t>(MMSError::E_OK));
    // Inject a null callback directly: RegisterCallback rejects nullptr, so this is
    // the only way to exercise the "callback == nullptr" guard during notification.
    manager_->callbackMap_["test_model"][200] = nullptr;

    ModelDownloadInfo info("test_model");
    info.SetStatus(ModelStatus::DOWNLOADING);
    EXPECT_CALL(*callback, OnModelStatusChanged(_, _))
        .Times(1)
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));

    int32_t ret = manager_->OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ClearCallbacksByPid_NoMatch_001
 * @tc.desc: Test ClearCallbacksByPid when PID has no registered callbacks
 * @tc.type: FUNC
 */
HWTEST_F(ServiceCallbackManagerTest, ClearCallbacksByPid_NoMatch_001, TestSize.Level1)
{
    sptr<MockModelStatusCallback> callback = new MockModelStatusCallback();
    manager_->RegisterCallback(100, "test_model", callback);

    // Clear non-existent PID, should not affect existing callbacks
    manager_->ClearCallbacksByPid(999);

    ModelDownloadInfo info("test_model");
    info.SetStatus(ModelStatus::DOWNLOADING);
    EXPECT_CALL(*callback, OnModelStatusChanged(_, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    int32_t ret = manager_->OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

}  // namespace ModelManagerService
}  // namespace OHOS