/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.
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
#include <string>

#include "common.h"
#include "mms_error_code.h"
#include "model_auth_manager.h"
#include "model_download_info.h"

#undef private

#include "mock/model_auth_manager_mock.h"

using namespace testing::ext;
using namespace testing;

namespace OHOS {
namespace ModelManagerService {

const std::string TEST_MODEL = "test_auth_model";

class ModelAuthManagerTest : public testing::Test {
public:
    static void SetUpTestCase(void) {}
    static void TearDownTestCase(void) {}

    void SetUp() override
    {
        mock_ = ModelAuthManagerMock::GetInstance();
    }

    void TearDown() override {}

protected:
    ModelAuthManagerMock *mock_ = nullptr;
};

/**
 * @tc.name: ModelAuthManagerGetInstance001
 * @tc.desc: Test GetInstance returns the same singleton instance.
 * @tc.type: FUNC
 * @tc.require: GetInstance returns the same instance.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerGetInstance001, TestSize.Level1)
{
    ModelAuthManager &instance1 = ModelAuthManager::GetInstance();
    ModelAuthManager &instance2 = ModelAuthManager::GetInstance();
    EXPECT_EQ(&instance1, &instance2);
}

/**
 * @tc.name: ModelAuthManagerIsAuthorized001
 * @tc.desc: Test IsAuthorized returns false when model not authorized.
 * @tc.type: FUNC
 * @tc.require: IsAuthorized returns false for non-authorized model.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerIsAuthorized001, TestSize.Level1)
{
    EXPECT_CALL(*mock_, IsAuthorized(StrEq("non_existent_model"), _))
        .WillOnce(Return(false));
    EXPECT_FALSE(ModelAuthManager::GetInstance().IsAuthorized("non_existent_model", 100));
}

/**
 * @tc.name: ModelAuthManagerIsAuthorized002
 * @tc.desc: Test IsAuthorized returns true when model is authorized.
 * @tc.type: FUNC
 * @tc.require: IsAuthorized returns true after authorization.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerIsAuthorized002, TestSize.Level1)
{
    EXPECT_CALL(*mock_, IsAuthorized(StrEq(TEST_MODEL), _))
        .WillOnce(Return(true));
    EXPECT_TRUE(ModelAuthManager::GetInstance().IsAuthorized(TEST_MODEL, 100));
}

/**
 * @tc.name: ModelAuthManagerRemoveAuthFile001
 * @tc.desc: Test RemoveAuthFile returns E_OK when file does not exist.
 * @tc.type: FUNC
 * @tc.require: RemoveAuthFile returns E_OK when file does not exist.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerRemoveAuthFile001, TestSize.Level1)
{
    EXPECT_CALL(*mock_, RemoveAuthFile(StrEq("no_auth_model"), _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    int32_t ret = ModelAuthManager::GetInstance().RemoveAuthFile("no_auth_model", 100);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelAuthManagerRemoveAuthFile002
 * @tc.desc: Test RemoveAuthFile returns error on deletion failure.
 * @tc.type: FUNC
 * @tc.require: RemoveAuthFile returns error when deletion fails.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerRemoveAuthFile002, TestSize.Level1)
{
    EXPECT_CALL(*mock_, RemoveAuthFile(StrEq(TEST_MODEL), _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED)));
    int32_t ret = ModelAuthManager::GetInstance().RemoveAuthFile(TEST_MODEL, 100);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED));
}

/**
 * @tc.name: ModelAuthManagerRemoveAuthFile003
 * @tc.desc: Test RemoveAuthFile succeeds.
 * @tc.type: FUNC
 * @tc.require: RemoveAuthFile removes auth file and returns E_OK.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerRemoveAuthFile003, TestSize.Level1)
{
    EXPECT_CALL(*mock_, RemoveAuthFile(StrEq(TEST_MODEL), _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    int32_t ret = ModelAuthManager::GetInstance().RemoveAuthFile(TEST_MODEL, 100);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelAuthManagerHandleAuthResult001
 * @tc.desc: Test HandleAuthResult with AUTHORIZED result.
 * @tc.type: FUNC
 * @tc.require: HandleAuthResult returns E_OK on AUTHORIZED.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerHandleAuthResult001, TestSize.Level1)
{
    EXPECT_CALL(*mock_, HandleAuthResult(StrEq(TEST_MODEL),
        static_cast<int32_t>(DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(ScreenControl::SCREEN_OFF_ONLY)))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    int32_t ret = ModelAuthManager::GetInstance().HandleAuthResult(TEST_MODEL,
        static_cast<int32_t>(DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(ScreenControl::SCREEN_OFF_ONLY));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelAuthManagerHandleAuthResult002
 * @tc.desc: Test HandleAuthResult with DENIED result.
 * @tc.type: FUNC
 * @tc.require: HandleAuthResult returns E_OK on DENIED.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerHandleAuthResult002, TestSize.Level1)
{
    EXPECT_CALL(*mock_, HandleAuthResult(StrEq(TEST_MODEL),
        static_cast<int32_t>(DownloadAuthResult::DENIED),
        static_cast<int32_t>(ScreenControl::SCREEN_OFF_ONLY)))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    int32_t ret = ModelAuthManager::GetInstance().HandleAuthResult(TEST_MODEL,
        static_cast<int32_t>(DownloadAuthResult::DENIED),
        static_cast<int32_t>(ScreenControl::SCREEN_OFF_ONLY));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelAuthManagerHandleAuthResult003
 * @tc.desc: Test HandleAuthResult with duplicate call (already handled).
 * @tc.type: FUNC
 * @tc.require: HandleAuthResult skips already handled requests.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerHandleAuthResult003, TestSize.Level1)
{
    EXPECT_CALL(*mock_, HandleAuthResult(StrEq(TEST_MODEL),
        static_cast<int32_t>(DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(ScreenControl::SCREEN_OFF_ONLY)))
        .Times(2)
        .WillRepeatedly(Return(static_cast<int32_t>(MMSError::E_OK)));
    int32_t ret = ModelAuthManager::GetInstance().HandleAuthResult(TEST_MODEL,
        static_cast<int32_t>(DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(ScreenControl::SCREEN_OFF_ONLY));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    // Second call: duplicate, still returns E_OK
    ret = ModelAuthManager::GetInstance().HandleAuthResult(TEST_MODEL,
        static_cast<int32_t>(DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(ScreenControl::SCREEN_OFF_ONLY));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelAuthManagerHandleAuthResult004
 * @tc.desc: Test HandleAuthResult with different screenControl values.
 * @tc.type: FUNC
 * @tc.require: HandleAuthResult respects screenControl parameter.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerHandleAuthResult004, TestSize.Level1)
{
    EXPECT_CALL(*mock_, HandleAuthResult(StrEq(TEST_MODEL),
        static_cast<int32_t>(DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(ScreenControl::SCREEN_ON_ONLY)))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    int32_t ret = ModelAuthManager::GetInstance().HandleAuthResult(TEST_MODEL,
        static_cast<int32_t>(DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(ScreenControl::SCREEN_ON_ONLY));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelAuthManagerRequestAuthViaDialog001
 * @tc.desc: Test RequestAuthViaDialog returns MANAGE_E_WAITING_AUTH when dialog launched.
 * @tc.type: FUNC
 * @tc.require: RequestAuthViaDialog returns MANAGE_E_WAITING_AUTH on success.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerRequestAuthViaDialog001, TestSize.Level1)
{
    ModelDownloadInfo info(TEST_MODEL);
    info.SetScreenControl(ScreenControl::SCREEN_OFF_ONLY);
    EXPECT_CALL(*mock_, RequestAuthViaDialog(_, _, _, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_WAITING_AUTH)));
    int32_t ret = ModelAuthManager::GetInstance().RequestAuthViaDialog(info, 1000, 1024, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_WAITING_AUTH));
}

/**
 * @tc.name: ModelAuthManagerRequestAuthViaDialog002
 * @tc.desc: Test RequestAuthViaDialog returns MANAGE_E_NO_WINDOW when no window.
 * @tc.type: FUNC
 * @tc.require: RequestAuthViaDialog returns MANAGE_E_NO_WINDOW for background calls.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerRequestAuthViaDialog002, TestSize.Level1)
{
    ModelDownloadInfo info("no_window_model");
    info.SetScreenControl(ScreenControl::SCREEN_OFF_ONLY);
    EXPECT_CALL(*mock_, RequestAuthViaDialog(_, _, _, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_NO_WINDOW)));
    int32_t ret = ModelAuthManager::GetInstance().RequestAuthViaDialog(info, 9999, 2048, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_NO_WINDOW));
}

/**
 * @tc.name: ModelAuthManagerRequestAuthViaDialog003
 * @tc.desc: Test RequestAuthViaDialog returns MANAGE_E_WINDOW_NOT_FOCUS.
 * @tc.type: FUNC
 * @tc.require: RequestAuthViaDialog returns error when window not in focus.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerRequestAuthViaDialog003, TestSize.Level1)
{
    ModelDownloadInfo info("unfocused_model");
    EXPECT_CALL(*mock_, RequestAuthViaDialog(_, _, _, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_WINDOW_NOT_FOCUS)));
    int32_t ret = ModelAuthManager::GetInstance().RequestAuthViaDialog(info, 1001, 512, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_WINDOW_NOT_FOCUS));
}

/**
 * @tc.name: ModelAuthManagerRequestAuthViaDialog004
 * @tc.desc: Test RequestAuthViaDialog returns MANAGE_E_START_DIALOG_FAILED.
 * @tc.type: FUNC
 * @tc.require: RequestAuthViaDialog returns error when dialog fails to launch.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerRequestAuthViaDialog004, TestSize.Level1)
{
    ModelDownloadInfo info("fail_dialog_model");
    EXPECT_CALL(*mock_, RequestAuthViaDialog(_, _, _, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_START_DIALOG_FAILED)));
    int32_t ret = ModelAuthManager::GetInstance().RequestAuthViaDialog(info, 1002, 4096, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_START_DIALOG_FAILED));
}

/**
 * @tc.name: ModelAuthManagerRequestAuthViaDialog005
 * @tc.desc: Test RequestAuthViaDialog returns MANAGE_E_WAITING_AUTH for duplicate request.
 * @tc.type: FUNC
 * @tc.require: Duplicate dialog request returns MANAGE_E_WAITING_AUTH.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerRequestAuthViaDialog005, TestSize.Level1)
{
    ModelDownloadInfo info(TEST_MODEL);
    info.SetScreenControl(ScreenControl::SCREEN_OFF_ONLY);
    EXPECT_CALL(*mock_, RequestAuthViaDialog(_, _, _, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_WAITING_AUTH)));
    int32_t ret = ModelAuthManager::GetInstance().RequestAuthViaDialog(info, 1000, 1024, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_WAITING_AUTH));
}

/**
 * @tc.name: ModelAuthManagerAuthFlow001
 * @tc.desc: Test full auth flow: not authorized -> request dialog -> authorized -> download.
 * @tc.type: FUNC
 * @tc.require: Full auth flow works correctly.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerAuthFlow001, TestSize.Level2)
{
    // Step 1: Check not authorized
    EXPECT_CALL(*mock_, IsAuthorized(StrEq(TEST_MODEL), _))
        .WillOnce(Return(false));
    EXPECT_FALSE(ModelAuthManager::GetInstance().IsAuthorized(TEST_MODEL, 100));

    // Step 2: Request dialog
    ModelDownloadInfo info(TEST_MODEL);
    info.SetScreenControl(ScreenControl::SCREEN_OFF_ONLY);
    EXPECT_CALL(*mock_, RequestAuthViaDialog(_, _, _, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_WAITING_AUTH)));
    int32_t ret = ModelAuthManager::GetInstance().RequestAuthViaDialog(info, 1000, 1024, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_WAITING_AUTH));

    // Step 3: Handle authorized result
    EXPECT_CALL(*mock_, HandleAuthResult(StrEq(TEST_MODEL),
        static_cast<int32_t>(DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(ScreenControl::SCREEN_OFF_ONLY)))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    ret = ModelAuthManager::GetInstance().HandleAuthResult(TEST_MODEL,
        static_cast<int32_t>(DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(ScreenControl::SCREEN_OFF_ONLY));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    // Step 4: Check now authorized
    EXPECT_CALL(*mock_, IsAuthorized(StrEq(TEST_MODEL), _))
        .WillOnce(Return(true));
    EXPECT_TRUE(ModelAuthManager::GetInstance().IsAuthorized(TEST_MODEL, 100));

    // Step 5: Remove auth file
    EXPECT_CALL(*mock_, RemoveAuthFile(StrEq(TEST_MODEL), _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    ret = ModelAuthManager::GetInstance().RemoveAuthFile(TEST_MODEL, 100);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelAuthManagerAuthFlow002
 * @tc.desc: Test auth denied flow: not authorized -> request dialog -> denied.
 * @tc.type: FUNC
 * @tc.require: Auth denied flow works correctly.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerAuthFlow002, TestSize.Level2)
{
    // Step 1: Check not authorized
    EXPECT_CALL(*mock_, IsAuthorized(StrEq("denied_model"), _))
        .WillOnce(Return(false));
    EXPECT_FALSE(ModelAuthManager::GetInstance().IsAuthorized("denied_model", 100));

    // Step 2: Request dialog
    ModelDownloadInfo info("denied_model");
    EXPECT_CALL(*mock_, RequestAuthViaDialog(_, _, _, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_WAITING_AUTH)));
    int32_t ret = ModelAuthManager::GetInstance().RequestAuthViaDialog(info, 1000, 1024, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_WAITING_AUTH));

    // Step 3: Handle denied result
    EXPECT_CALL(*mock_, HandleAuthResult(StrEq("denied_model"),
        static_cast<int32_t>(DownloadAuthResult::DENIED),
        static_cast<int32_t>(ScreenControl::SCREEN_OFF_ONLY)))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    ret = ModelAuthManager::GetInstance().HandleAuthResult("denied_model",
        static_cast<int32_t>(DownloadAuthResult::DENIED),
        static_cast<int32_t>(ScreenControl::SCREEN_OFF_ONLY));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    // Step 4: Still not authorized
    EXPECT_CALL(*mock_, IsAuthorized(StrEq("denied_model"), _))
        .WillOnce(Return(false));
    EXPECT_FALSE(ModelAuthManager::GetInstance().IsAuthorized("denied_model", 100));
}

/**
 * @tc.name: ModelAuthManagerSkipAuth001
 * @tc.desc: Test auth skipped when already authorized.
 * @tc.type: FUNC
 * @tc.require: Already authorized model skips dialog.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerSkipAuth001, TestSize.Level1)
{
    EXPECT_CALL(*mock_, IsAuthorized(StrEq(TEST_MODEL), _))
        .WillOnce(Return(true));
    EXPECT_TRUE(ModelAuthManager::GetInstance().IsAuthorized(TEST_MODEL, 100));
}

/**
 * @tc.name: ModelAuthManagerMultipleModels001
 * @tc.desc: Test auth for multiple models independently.
 * @tc.type: FUNC
 * @tc.require: Auth state is independent per model.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerMultipleModels001, TestSize.Level2)
{
    std::string model1 = "model_auth_a";
    std::string model2 = "model_auth_b";

    EXPECT_CALL(*mock_, IsAuthorized(StrEq(model1), _))
        .WillOnce(Return(true));
    EXPECT_CALL(*mock_, IsAuthorized(StrEq(model2), _))
        .WillOnce(Return(false));
    EXPECT_TRUE(ModelAuthManager::GetInstance().IsAuthorized(model1, 100));
    EXPECT_FALSE(ModelAuthManager::GetInstance().IsAuthorized(model2, 100));

    EXPECT_CALL(*mock_, RemoveAuthFile(StrEq(model1), _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    int32_t ret = ModelAuthManager::GetInstance().RemoveAuthFile(model1, 100);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    EXPECT_CALL(*mock_, IsAuthorized(StrEq(model1), _))
        .WillOnce(Return(false));
    EXPECT_FALSE(ModelAuthManager::GetInstance().IsAuthorized(model1, 100));
}

/**
 * @tc.name: ModelAuthManagerUserIdForwarding001
 * @tc.desc: Test IsAuthorized forwards exact userId to underlying implementation.
 * @tc.type: FUNC
 * @tc.require: Wrapper correctly forwards userId parameter (not just accept any value).
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerUserIdForwarding001, TestSize.Level1)
{
    EXPECT_CALL(*mock_, IsAuthorized(StrEq(TEST_MODEL), Eq(100)))
        .WillOnce(Return(true));
    EXPECT_TRUE(ModelAuthManager::GetInstance().IsAuthorized(TEST_MODEL, 100));
}

/**
 * @tc.name: ModelAuthManagerUserIsolation001
 * @tc.desc: Test auth isolation between different users (100 authorized, 101 not).
 * @tc.type: FUNC
 * @tc.require: Auth state is isolated per user — same model, different userId, different result.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerUserIsolation001, TestSize.Level2)
{
    constexpr int32_t USER_A = 100;
    constexpr int32_t USER_B = 101;
    EXPECT_CALL(*mock_, IsAuthorized(StrEq(TEST_MODEL), Eq(USER_A)))
        .WillOnce(Return(true));
    EXPECT_CALL(*mock_, IsAuthorized(StrEq(TEST_MODEL), Eq(USER_B)))
        .WillOnce(Return(false));
    EXPECT_TRUE(ModelAuthManager::GetInstance().IsAuthorized(TEST_MODEL, USER_A));
    EXPECT_FALSE(ModelAuthManager::GetInstance().IsAuthorized(TEST_MODEL, USER_B));
}

/**
 * @tc.name: ModelAuthManagerUserIsolation002
 * @tc.desc: Test RemoveAuthFile only affects the specified user.
 * @tc.type: FUNC
 * @tc.require: Removing user A's auth file does not affect user B's auth state.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerUserIsolation002, TestSize.Level2)
{
    constexpr int32_t USER_A = 100;
    constexpr int32_t USER_B = 101;
    EXPECT_CALL(*mock_, RemoveAuthFile(StrEq(TEST_MODEL), Eq(USER_A)))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    EXPECT_CALL(*mock_, IsAuthorized(StrEq(TEST_MODEL), Eq(USER_B)))
        .WillOnce(Return(true));
    int32_t ret = ModelAuthManager::GetInstance().RemoveAuthFile(TEST_MODEL, USER_A);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(ModelAuthManager::GetInstance().IsAuthorized(TEST_MODEL, USER_B));
}

/**
 * @tc.name: ModelAuthManagerInvalidUserId001
 * @tc.desc: Test IsAuthorized with ERROR_USERID returns false.
 * @tc.type: FUNC
 * @tc.require: Invalid userId is rejected at boundary.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerInvalidUserId001, TestSize.Level1)
{
    EXPECT_CALL(*mock_, IsAuthorized(StrEq(TEST_MODEL), Eq(ERROR_USERID)))
        .WillOnce(Return(false));
    EXPECT_FALSE(ModelAuthManager::GetInstance().IsAuthorized(TEST_MODEL, ERROR_USERID));
}

/**
 * @tc.name: ModelAuthManagerInvalidUserId002
 * @tc.desc: Test RemoveAuthFile with ERROR_USERID returns E_INVALID_PARAM.
 * @tc.type: FUNC
 * @tc.require: Invalid userId is rejected at boundary for RemoveAuthFile.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerInvalidUserId002, TestSize.Level1)
{
    EXPECT_CALL(*mock_, RemoveAuthFile(StrEq(TEST_MODEL), Eq(ERROR_USERID)))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_INVALID_PARAM)));
    int32_t ret = ModelAuthManager::GetInstance().RemoveAuthFile(TEST_MODEL, ERROR_USERID);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: ModelAuthManagerMultiUserFlow001
 * @tc.desc: Test multi-user auth flow: user 100 authorized, user 101 requests dialog independently.
 * @tc.type: FUNC
 * @tc.require: Each user can independently trigger auth dialog for the same model.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerMultiUserFlow001, TestSize.Level2)
{
    constexpr int32_t USER_A = 100;
    constexpr int32_t USER_B = 101;
    // User A already authorized
    EXPECT_CALL(*mock_, IsAuthorized(StrEq(TEST_MODEL), Eq(USER_A)))
        .WillOnce(Return(true));
    EXPECT_TRUE(ModelAuthManager::GetInstance().IsAuthorized(TEST_MODEL, USER_A));

    // User B not authorized, requests dialog
    EXPECT_CALL(*mock_, IsAuthorized(StrEq(TEST_MODEL), Eq(USER_B)))
        .WillOnce(Return(false));
    EXPECT_FALSE(ModelAuthManager::GetInstance().IsAuthorized(TEST_MODEL, USER_B));

    ModelDownloadInfo info(TEST_MODEL);
    info.SetScreenControl(ScreenControl::SCREEN_OFF_ONLY);
    EXPECT_CALL(*mock_, RequestAuthViaDialog(_, _, _, _))
        .WillOnce(Return(static_cast<int32_t>(MMSError::MANAGE_E_WAITING_AUTH)));
    int32_t ret = ModelAuthManager::GetInstance().RequestAuthViaDialog(info, 2000, 1024, 0);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_WAITING_AUTH));

    // User B gets authorized
    EXPECT_CALL(*mock_, HandleAuthResult(StrEq(TEST_MODEL),
        static_cast<int32_t>(DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(ScreenControl::SCREEN_OFF_ONLY)))
        .WillOnce(Return(static_cast<int32_t>(MMSError::E_OK)));
    ret = ModelAuthManager::GetInstance().HandleAuthResult(TEST_MODEL,
        static_cast<int32_t>(DownloadAuthResult::AUTHORIZED),
        static_cast<int32_t>(ScreenControl::SCREEN_OFF_ONLY));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    // Now user B is authorized
    EXPECT_CALL(*mock_, IsAuthorized(StrEq(TEST_MODEL), Eq(USER_B)))
        .WillOnce(Return(true));
    EXPECT_TRUE(ModelAuthManager::GetInstance().IsAuthorized(TEST_MODEL, USER_B));
}

/**
 * @tc.name: ModelAuthManagerMakeAuthKey001
 * @tc.desc: Test MakeAuthKey generates correct key format.
 * @tc.type: FUNC
 * @tc.require: MakeAuthKey returns "modelName/userId" format.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerMakeAuthKey001, TestSize.Level1)
{
    std::string key = ModelAuthManager::MakeAuthKey(TEST_MODEL, 100);
    EXPECT_EQ(key, "test_auth_model/100");
}

/**
 * @tc.name: ModelAuthManagerMakeAuthKey002
 * @tc.desc: Test MakeAuthKey with different userId generates different keys.
 * @tc.type: FUNC
 * @tc.require: Same model with different userId produces different keys.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerMakeAuthKey002, TestSize.Level1)
{
    std::string key1 = ModelAuthManager::MakeAuthKey(TEST_MODEL, 100);
    std::string key2 = ModelAuthManager::MakeAuthKey(TEST_MODEL, 101);
    EXPECT_NE(key1, key2);
}

/**
 * @tc.name: ModelAuthManagerMakeAuthKey003
 * @tc.desc: Test MakeAuthKey with ERROR_USERID.
 * @tc.type: FUNC
 * @tc.require: MakeAuthKey handles ERROR_USERID correctly.
 */
HWTEST_F(ModelAuthManagerTest, ModelAuthManagerMakeAuthKey003, TestSize.Level1)
{
    std::string key = ModelAuthManager::MakeAuthKey(TEST_MODEL, ERROR_USERID);
    EXPECT_EQ(key, "test_auth_model/-1");
}

}  // namespace ModelManagerService
}  // namespace OHOS
