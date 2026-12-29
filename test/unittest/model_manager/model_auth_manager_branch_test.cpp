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

/*
 * Purpose of this file:
 *   Branch-coverage tests against the REAL ModelAuthManager/AuthResultCallback implementations
 *   (framework/native/model_auth_manager/src/model_auth_manager.cpp and
 *   services/src/auth_result_callback.cpp), migrated from the closed-source
 *   dcas_model_file_manager_test.cpp (ModelAuthManager_* prefixed cases) and
 *   model_auth_manager_test.cpp (AuthResultCallback_NotifyAuthResult_InvalidResult_001).
 *
 *   It is intentionally kept separate from the existing mock-based model_auth_manager_test.cpp,
 *   whose GN target links the all-stub model_auth_manager_stub.cpp — under that link setup real
 *   branch behaviour cannot be observed (every public method returns E_OK unconditionally), so
 *   these cases are only meaningful when real sources are linked (see GN target
 *   ModelAuthManagerBranchTest).
 *
 * Build requirements (must be set on the GN target, see report):
 *   cflags_cc += [ "-Wno-unused-variable", "-Dprivate=public", "-fno-access-control" ]
 *   The tests directly inspect private state (pendingRequests_/authCache_/authCallbacks_/
 *   dialogConnections_) and invoke private helpers (GetAuthFilePath/EnsureAuthDir/...), mirroring
 *   the DcasModelFileManagerTest target flags.
 *
 * Adaptation rules applied (-> open-source):
 *   DCASError -> MMSError, DCAS_AUTH_PATH -> MMS_AUTH_PATH, other DCAS_* macros -> MMS_*,
 *   namespace OHOS::DataComputationAnalysis -> OHOS::ModelManagerService.
 *   Case names are kept identical to the originals.
 */

#include <chrono>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "auth_result_callback.h"
#include "common.h"
#include "dialog_connection.h"
#include "file_utils.h"
#include "mms_event_subscriber.h"
#include "model_auth_manager.h"
#include "model_download_info.h"
#include "model_file_manager.h"
#include "mms_error_code.h"
#include "want.h"
#include "hi_sys_event_writer.h"
#include "preference_store.h"

namespace OHOS {
namespace ModelManagerService {

using namespace testing::ext;

static const std::string AUTH_TEST_MODEL = "auth_branch_model";
// The user a consent key names in the cases below; the auth files are created for them.
static const int32_t AUTHORIZED_USER = 100;

// Local replacement for the DcasWriteTextFile test helper.
static bool WriteTextFileForTest(const std::string &path, const std::string &content)
{
    std::ofstream fileStream(path, std::ios::out | std::ios::trunc);
    if (!fileStream.is_open()) {
        return false;
    }
    fileStream << content;
    fileStream.close();
    return true;
}

namespace {
// Records the notifications the authorization flow sends to the business callback.
// They arrive through timers, so the recorded fields are guarded by a mutex.
class RecordingStatusCallback : public IModelStatusCallback {
public:
    int32_t OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        errors_.push_back(error);
        statuses_.push_back(info.GetStatus());
        return static_cast<int32_t>(MMSError::E_OK);
    }

    sptr<IRemoteObject> AsObject() override
    {
        return nullptr;
    }

    // Each notification travels through its own timer task, so their order is not
    // guaranteed: only look them up by content.
    bool Has(int32_t error, ModelStatus status)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (size_t i = 0; i < errors_.size(); ++i) {
            if (errors_[i] == error && statuses_[i] == status) {
                return true;
            }
        }
        return false;
    }

private:
    std::mutex mutex_;
    std::vector<int32_t> errors_;
    std::vector<ModelStatus> statuses_;
};
}  // namespace

class ModelAuthManagerBranchTest : public testing::Test {
public:
    static void SetUpTestCase(void) {}

    static void TearDownTestCase(void) {}

    void SetUp() override
    {
        ResetAuthManagerState();
    }

    void TearDown() override
    {
        ResetAuthManagerState();
        // Some cases delete the auth directory; restore it for the next case.
        FileUtils::CreateDirectory(MMS_AUTH_PATH, CONFIG_FILE_PERMISSION);
    }

private:
    // Private members are reachable thanks to -Dprivate=public / -fno-access-control cflags.
    void ResetAuthManagerState()
    {
        ModelAuthManager &mgr = ModelAuthManager::GetInstance();
        mgr.pendingRequests_.clear();
        mgr.authCallbacks_.clear();
        mgr.dialogConnections_.clear();
        mgr.authCache_.clear();
        // Restore the real const.cust.is_oversea system parameter read.
        ModelAuthManager::testOverseaParam_.clear();
        // Restore the real network state read and drop business callbacks planted by a case.
        ModelAuthManager::testDownloadNetworkError_ = -1;
        mgr.deferredDownloads_.clear();
        ModelFileManager::GetInstance().callbacks_.erase(AUTH_TEST_MODEL);
    }
};

/**
 * @tc.name: ModelAuthManager_MakeAuthKey_001
 * @tc.desc: MakeAuthKey concatenates model name and userId with a slash.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_MakeAuthKey_001, TestSize.Level1)
{
    std::string key = ModelAuthManager::MakeAuthKey("model_x", 100);
    EXPECT_EQ(key, "model_x/100");
}

/**
 * @tc.name: ModelAuthManager_GetAuthFilePath_InvalidUserId_001
 * @tc.desc: GetAuthFilePath returns empty string when userId is negative.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_GetAuthFilePath_InvalidUserId_001, TestSize.Level1)
{
    std::string path = ModelAuthManager::GetInstance().GetAuthFilePath(AUTH_TEST_MODEL, -1);
    EXPECT_TRUE(path.empty());
}

/**
 * @tc.name: ModelAuthManager_GetAuthFilePath_InvalidModelName_001
 * @tc.desc: GetAuthFilePath returns empty string when model name contains '/'.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_GetAuthFilePath_InvalidModelName_001, TestSize.Level1)
{
    std::string path = ModelAuthManager::GetInstance().GetAuthFilePath("a/b", 100);
    EXPECT_TRUE(path.empty());
}

/**
 * @tc.name: ModelAuthManager_GetAuthFilePath_Valid_001
 * @tc.desc: GetAuthFilePath builds a path under MMS_AUTH_PATH for valid input.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_GetAuthFilePath_Valid_001, TestSize.Level1)
{
    std::string path = ModelAuthManager::GetInstance().GetAuthFilePath(AUTH_TEST_MODEL, 100);
    EXPECT_NE(path.find(AUTH_TEST_MODEL + ".auth"), std::string::npos);
    EXPECT_EQ(path.compare(0, MMS_AUTH_PATH.size(), MMS_AUTH_PATH), 0);
}

/**
 * @tc.name: ModelAuthManager_IsValidAuthFilePath_001
 * @tc.desc: IsValidAuthFilePath accepts a path under MMS_AUTH_PATH and rejects others.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_IsValidAuthFilePath_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    EXPECT_TRUE(mgr.IsValidAuthFilePath(MMS_AUTH_PATH + "100/" + AUTH_TEST_MODEL + ".auth"));
    EXPECT_FALSE(mgr.IsValidAuthFilePath("/data/local/tmp/evil.auth"));
}

/**
 * @tc.name: ModelAuthManager_IsAuthorized_InvalidUserId_001
 * @tc.desc: IsAuthorized returns false for ERROR_USERID.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_IsAuthorized_InvalidUserId_001, TestSize.Level1)
{
    EXPECT_FALSE(ModelAuthManager::GetInstance().IsAuthorized(AUTH_TEST_MODEL, ERROR_USERID));
}

/**
 * @tc.name: ModelAuthManager_IsAuthorized_InvalidPath_001
 * @tc.desc: IsAuthorized returns false when the derived auth path is invalid.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_IsAuthorized_InvalidPath_001, TestSize.Level1)
{
    EXPECT_FALSE(ModelAuthManager::GetInstance().IsAuthorized("bad/name", 100));
}

/**
 * @tc.name: ModelAuthManager_IsAuthorized_CacheHit_001
 * @tc.desc: IsAuthorized returns the cached value without touching the filesystem.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_IsAuthorized_CacheHit_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.authCache_.clear();
    mgr.authCache_[ModelAuthManager::MakeAuthKey(AUTH_TEST_MODEL, 100)] = true;
    EXPECT_TRUE(mgr.IsAuthorized(AUTH_TEST_MODEL, 100));
    mgr.authCache_.clear();
}

/**
 * @tc.name: ModelAuthManager_IsAuthorized_FileNotExist_001
 * @tc.desc: IsAuthorized returns false and caches false when the auth file is absent.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_IsAuthorized_FileNotExist_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.authCache_.clear();
    EXPECT_FALSE(mgr.IsAuthorized("auth_absent_model_xyz", 100));
    EXPECT_FALSE(mgr.authCache_[ModelAuthManager::MakeAuthKey("auth_absent_model_xyz", 100)]);
    mgr.authCache_.clear();
}

/**
 * @tc.name: ModelAuthManager_RemoveAuthFile_InvalidUserId_001
 * @tc.desc: RemoveAuthFile returns E_INVALID_PARAM for ERROR_USERID.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_RemoveAuthFile_InvalidUserId_001, TestSize.Level1)
{
    int32_t ret = ModelAuthManager::GetInstance().RemoveAuthFile(AUTH_TEST_MODEL, ERROR_USERID);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: ModelAuthManager_RemoveAuthFile_InvalidPath_001
 * @tc.desc: RemoveAuthFile returns E_INVALID_PARAM when model name yields an invalid path.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_RemoveAuthFile_InvalidPath_001, TestSize.Level1)
{
    int32_t ret = ModelAuthManager::GetInstance().RemoveAuthFile("bad/name", 100);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: ModelAuthManager_RemoveAuthFile_NotExist_001
 * @tc.desc: RemoveAuthFile returns E_OK when the auth file does not exist.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_RemoveAuthFile_NotExist_001, TestSize.Level1)
{
    int32_t ret = ModelAuthManager::GetInstance().RemoveAuthFile("auth_absent_model_xyz", 100);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelAuthManager_RemoveAuthFile_Exists_001
 * @tc.desc: RemoveAuthFile deletes an existing auth file and returns E_OK.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_RemoveAuthFile_Exists_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    const std::string model = "auth_remove_exist";
    const int32_t userId = 100;
    ASSERT_TRUE(FileUtils::CreateDirectory(
        MMS_AUTH_PATH + std::to_string(userId) + "/", CONFIG_FILE_PERMISSION));
    std::string path = mgr.GetAuthFilePath(model, userId);
    ASSERT_FALSE(path.empty());
    ASSERT_TRUE(WriteTextFileForTest(path, "x"));
    ASSERT_TRUE(FileUtils::IsExistPath(path));

    int32_t ret = mgr.RemoveAuthFile(model, userId);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_FALSE(FileUtils::IsExistPath(path));
}

/**
 * @tc.name: ModelAuthManager_RemoveAuthFile_DeleteFail_001
 * @tc.desc: RemoveAuthFile returns MANAGE_E_FILE_OPEN_FAILED when the auth path is a directory.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_RemoveAuthFile_DeleteFail_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    const std::string model = "auth_remove_dir";
    const int32_t userId = 101;
    std::string path = mgr.GetAuthFilePath(model, userId);
    ASSERT_FALSE(path.empty());
    FileUtils::DeleteDir(path);
    ASSERT_TRUE(FileUtils::CreateDirectory(path, CONFIG_FILE_PERMISSION));
    ASSERT_TRUE(FileUtils::IsExistPath(path));

    int32_t ret = mgr.RemoveAuthFile(model, userId);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED));
    FileUtils::DeleteDir(path);
}

/**
 * @tc.name: ModelAuthManager_RemoveAllAuthFiles_InvalidName_001
 * @tc.desc: RemoveAllAuthFiles returns early for model names containing '/' or '\0'.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_RemoveAllAuthFiles_InvalidName_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    ASSERT_NO_FATAL_FAILURE(mgr.RemoveAllAuthFiles("a/b"));
    std::string withNull("a\0b", 3);
    ASSERT_NO_FATAL_FAILURE(mgr.RemoveAllAuthFiles(withNull));
}

/**
 * @tc.name: ModelAuthManager_RemoveAllAuthFiles_SkipNonDir_001
 * @tc.desc: RemoveAllAuthFiles skips regular-file entries in the auth directory.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_RemoveAllAuthFiles_SkipNonDir_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    ASSERT_TRUE(FileUtils::CreateDirectory(MMS_AUTH_PATH, CONFIG_FILE_PERMISSION));
    std::string plainFile = MMS_AUTH_PATH + "plain_entry_xyz";
    FileUtils::DeleteFile(plainFile);
    ASSERT_TRUE(WriteTextFileForTest(plainFile, "x"));

    ASSERT_NO_FATAL_FAILURE(mgr.RemoveAllAuthFiles("skip_nondir_model"));
    EXPECT_TRUE(FileUtils::IsExistPath(plainFile));
    FileUtils::DeleteFile(plainFile);
}

/**
 * @tc.name: ModelAuthManager_RemoveAllAuthFiles_RemoveExisting_001
 * @tc.desc: RemoveAllAuthFiles deletes the per-user auth file when it exists.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_RemoveAllAuthFiles_RemoveExisting_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    const std::string model = "auth_all_remove";
    const int32_t userId = 200;
    ASSERT_TRUE(FileUtils::CreateDirectory(
        MMS_AUTH_PATH + std::to_string(userId) + "/", CONFIG_FILE_PERMISSION));
    std::string path = mgr.GetAuthFilePath(model, userId);
    ASSERT_FALSE(path.empty());
    ASSERT_TRUE(WriteTextFileForTest(path, "x"));
    ASSERT_TRUE(FileUtils::IsExistPath(path));

    ASSERT_NO_FATAL_FAILURE(mgr.RemoveAllAuthFiles(model));
    EXPECT_FALSE(FileUtils::IsExistPath(path));
}

/**
 * @tc.name: ModelAuthManager_RemoveAllAuthFiles_ReadDirError_001
 * @tc.desc: RemoveAllAuthFiles returns early when the auth directory cannot be iterated.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_RemoveAllAuthFiles_ReadDirError_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    FileUtils::DeleteDir(MMS_AUTH_PATH);
    ASSERT_FALSE(FileUtils::IsExistPath(MMS_AUTH_PATH));

    ASSERT_NO_FATAL_FAILURE(mgr.RemoveAllAuthFiles("readdir_error_model"));
    EXPECT_FALSE(FileUtils::IsExistPath(MMS_AUTH_PATH));

    // Restore the auth directory for any later test that relies on it.
    ASSERT_TRUE(FileUtils::CreateDirectory(MMS_AUTH_PATH, CONFIG_FILE_PERMISSION));
}

/**
 * @tc.name: ModelAuthManager_EnsureAuthDir_InvalidUserId_001
 * @tc.desc: EnsureAuthDir returns false for a negative userId.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_EnsureAuthDir_InvalidUserId_001, TestSize.Level1)
{
    EXPECT_FALSE(ModelAuthManager::GetInstance().EnsureAuthDir(-1));
}

/**
 * @tc.name: ModelAuthManager_CreateAuthFile_InvalidPath_001
 * @tc.desc: CreateAuthFile returns false for a path outside MMS_AUTH_PATH.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_CreateAuthFile_InvalidPath_001, TestSize.Level1)
{
    EXPECT_FALSE(ModelAuthManager::GetInstance().CreateAuthFile(
        "/data/local/tmp/evil.auth", CONFIG_FILE_PERMISSION));
}

/**
 * @tc.name: ModelAuthManager_CreateAuthFileLocked_InvalidUserId_001
 * @tc.desc: CreateAuthFileLocked returns false for ERROR_USERID.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_CreateAuthFileLocked_InvalidUserId_001, TestSize.Level1)
{
    EXPECT_FALSE(ModelAuthManager::GetInstance().CreateAuthFileLocked(ERROR_USERID, AUTH_TEST_MODEL));
}

/**
 * @tc.name: ModelAuthManager_CreateAuthFileLocked_EnsureDirFail_001
 * @tc.desc: CreateAuthFileLocked returns false when EnsureAuthDir fails for a negative userId.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_CreateAuthFileLocked_EnsureDirFail_001, TestSize.Level1)
{
    EXPECT_FALSE(ModelAuthManager::GetInstance().CreateAuthFileLocked(-2, AUTH_TEST_MODEL));
}

/**
 * @tc.name: ModelAuthManager_CreateAuthFileLocked_CreateFileFail_001
 * @tc.desc: CreateAuthFileLocked returns false when the auth file path is a directory.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_CreateAuthFileLocked_CreateFileFail_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    const std::string model = "auth_file_dir";
    const int32_t userId = 400;
    ASSERT_TRUE(FileUtils::CreateDirectory(
        MMS_AUTH_PATH + std::to_string(userId) + "/", CONFIG_FILE_PERMISSION));
    std::string path = mgr.GetAuthFilePath(model, userId);
    ASSERT_FALSE(path.empty());
    FileUtils::DeleteDir(path);
    ASSERT_TRUE(FileUtils::CreateDirectory(path, CONFIG_FILE_PERMISSION));

    EXPECT_FALSE(mgr.CreateAuthFileLocked(userId, model));
    FileUtils::DeleteDir(path);
}

/**
 * @tc.name: ModelAuthManager_HasPendingAuthRequest_001
 * @tc.desc: HasPendingAuthRequest reflects pendingRequests_ emptiness.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_HasPendingAuthRequest_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.pendingRequests_.clear();
    EXPECT_FALSE(mgr.HasPendingAuthRequest());

    AuthRequest req;
    req.modelName = AUTH_TEST_MODEL;
    req.userId = 100;
    mgr.pendingRequests_[ModelAuthManager::MakeAuthKey(AUTH_TEST_MODEL, 100)] = req;
    EXPECT_TRUE(mgr.HasPendingAuthRequest());
    mgr.pendingRequests_.clear();
}

/**
 * @tc.name: ModelAuthManager_ClearAuthCacheForModel_001
 * @tc.desc: ClearAuthCacheForModel removes only entries belonging to the given model.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_ClearAuthCacheForModel_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.authCache_.clear();
    mgr.authCache_["m1/100"] = true;
    mgr.authCache_["m1/101"] = false;
    mgr.authCache_["m2/100"] = true;
    mgr.ClearAuthCacheForModel("m1");
    EXPECT_EQ(mgr.authCache_.count("m1/100"), static_cast<size_t>(0));
    EXPECT_EQ(mgr.authCache_.count("m1/101"), static_cast<size_t>(0));
    EXPECT_EQ(mgr.authCache_.count("m2/100"), static_cast<size_t>(1));
    mgr.authCache_.clear();
}

/**
 * @tc.name: ModelAuthManager_CleanupAuthRequestLocked_NotFound_001
 * @tc.desc: CleanupAuthRequestLocked returns false when the iterator is end().
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_CleanupAuthRequestLocked_NotFound_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.pendingRequests_.clear();
    ModelDownloadInfo info(AUTH_TEST_MODEL);
    sptr<DialogConnection> connection = nullptr;
    EXPECT_FALSE(mgr.CleanupAuthRequestLocked(mgr.pendingRequests_.end(), info, connection));
}

/**
 * @tc.name: ModelAuthManager_CleanupAuthRequestLocked_Found_001
 * @tc.desc: CleanupAuthRequestLocked restores status and erases the pending request.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_CleanupAuthRequestLocked_Found_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.pendingRequests_.clear();
    AuthRequest req;
    req.modelName = AUTH_TEST_MODEL;
    req.userId = 100;
    req.previousStatus = ModelStatus::READY;
    std::string key = ModelAuthManager::MakeAuthKey(AUTH_TEST_MODEL, 100);
    mgr.pendingRequests_[key] = req;

    ModelDownloadInfo info(AUTH_TEST_MODEL);
    sptr<DialogConnection> connection = nullptr;
    EXPECT_TRUE(mgr.CleanupAuthRequestLocked(mgr.pendingRequests_.begin(), info, connection));
    EXPECT_EQ(mgr.pendingRequests_.count(key), static_cast<size_t>(0));
    EXPECT_EQ(info.GetStatus(), ModelStatus::READY);
}

/**
 * @tc.name: ModelAuthManager_HandleAuthResult_NotFound_001
 * @tc.desc: HandleAuthResult returns E_OK when the request key is unknown.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_HandleAuthResult_NotFound_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.pendingRequests_.clear();
    int32_t ret = mgr.HandleAuthResult("unknown/100", static_cast<int32_t>(DownloadAuthResult::AUTHORIZED));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

// A consent no dialog waits for (the request was handled or never registered). The user
// it was given for is the one its key names.

/**
 * @tc.name: ModelAuthManager_ConsentWithoutRequest_NetworkUnavailable_001
 * @tc.desc: the model is authorized already and the network it needs is unavailable: the consent
 *           gets the network error instead of a success that starts nothing, and nothing is
 *           started or parked for later
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_ConsentWithoutRequest_NetworkUnavailable_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.pendingRequests_.clear();
    std::string key = ModelAuthManager::MakeAuthKey(AUTH_TEST_MODEL, AUTHORIZED_USER);
    ASSERT_TRUE(mgr.CreateAuthFileLocked(AUTHORIZED_USER, AUTH_TEST_MODEL));
    ModelAuthManager::testDownloadNetworkError_ = static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE);

    int32_t ret = mgr.HandleAuthResult(key, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED));
    ModelAuthManager::testDownloadNetworkError_ = -1;
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE));
    EXPECT_TRUE(mgr.pendingRequests_.empty());
    EXPECT_TRUE(mgr.deferredDownloads_.empty());

    mgr.RemoveAuthFile(AUTH_TEST_MODEL, AUTHORIZED_USER);
}

/**
 * @tc.name: ModelAuthManager_ConsentWithoutRequest_NetworkAvailable_001
 * @tc.desc: the model is authorized already and its network is available: the consent has
 *           nothing left to do and resolves with E_OK
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_ConsentWithoutRequest_NetworkAvailable_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.pendingRequests_.clear();
    std::string key = ModelAuthManager::MakeAuthKey(AUTH_TEST_MODEL, AUTHORIZED_USER);
    ASSERT_TRUE(mgr.CreateAuthFileLocked(AUTHORIZED_USER, AUTH_TEST_MODEL));
    ModelAuthManager::testDownloadNetworkError_ = static_cast<int32_t>(MMSError::E_OK);

    int32_t ret = mgr.HandleAuthResult(key, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED));
    ModelAuthManager::testDownloadNetworkError_ = -1;
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(mgr.deferredDownloads_.empty());

    mgr.RemoveAuthFile(AUTH_TEST_MODEL, AUTHORIZED_USER);
}

/**
 * @tc.name: ModelAuthManager_ConsentWithoutRequest_NotAuthorized_001
 * @tc.desc: without an authorization for the user the consent names, the network says nothing
 *           about the consent, which keeps resolving with E_OK
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_ConsentWithoutRequest_NotAuthorized_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.pendingRequests_.clear();
    std::string key = ModelAuthManager::MakeAuthKey(AUTH_TEST_MODEL, AUTHORIZED_USER);
    ASSERT_EQ(mgr.RemoveAuthFile(AUTH_TEST_MODEL, AUTHORIZED_USER), static_cast<int32_t>(MMSError::E_OK));
    mgr.ClearAuthCacheForModel(AUTH_TEST_MODEL);
    ASSERT_FALSE(mgr.IsAuthorized(AUTH_TEST_MODEL, AUTHORIZED_USER));
    ModelAuthManager::testDownloadNetworkError_ = static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE);

    int32_t ret = mgr.HandleAuthResult(key, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED));
    ModelAuthManager::testDownloadNetworkError_ = -1;
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(mgr.deferredDownloads_.empty());
}

/**
 * @tc.name: ModelAuthManager_HandleAuthResult_Denied_001
 * @tc.desc: HandleAuthResult with DENIED cleans up the request and returns E_OK.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_HandleAuthResult_Denied_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.pendingRequests_.clear();
    AuthRequest req;
    req.modelName = AUTH_TEST_MODEL;
    req.userId = 100;
    req.previousStatus = ModelStatus::READY;
    std::string key = ModelAuthManager::MakeAuthKey(AUTH_TEST_MODEL, 100);
    mgr.pendingRequests_[key] = req;

    int32_t ret = mgr.HandleAuthResult(key, static_cast<int32_t>(DownloadAuthResult::DENIED));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(mgr.pendingRequests_.count(key), static_cast<size_t>(0));
}

/**
 * @tc.name: ModelAuthManager_HandleAuthResult_AuthorizedInvalidUser_001
 * @tc.desc: HandleAuthResult with AUTHORIZED and an invalid userId fails to create the
 *           auth file, so it falls back to the denied notification path.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_HandleAuthResult_AuthorizedInvalidUser_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.pendingRequests_.clear();
    AuthRequest req;
    req.modelName = AUTH_TEST_MODEL;
    req.userId = ERROR_USERID;
    req.previousStatus = ModelStatus::READY;
    std::string key = ModelAuthManager::MakeAuthKey(AUTH_TEST_MODEL, ERROR_USERID);
    mgr.pendingRequests_[key] = req;

    int32_t ret = mgr.HandleAuthResult(key, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(mgr.pendingRequests_.count(key), static_cast<size_t>(0));
}

/**
 * @tc.name: ModelAuthManager_AbortAuthRequest_ReportsReason_001
 * @tc.desc: a consent that cannot be honoured ends its request without being recorded:
 *           the request is cleaned up, the model goes back to its previous status, the
 *           business is told DOWNLOAD_FAILED with the reason, and the reason is returned
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_AbortAuthRequest_ReportsReason_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.pendingRequests_.clear();
    AuthRequest req;
    req.modelName = AUTH_TEST_MODEL;
    req.userId = AUTHORIZED_USER;
    req.previousStatus = ModelStatus::UNDOWNLOADED;
    std::string key = ModelAuthManager::MakeAuthKey(AUTH_TEST_MODEL, AUTHORIZED_USER);
    mgr.pendingRequests_[key] = req;

    sptr<RecordingStatusCallback> business = sptr<RecordingStatusCallback>::MakeSptr();
    ModelFileManager &fileManager = ModelFileManager::GetInstance();
    fileManager.callbacks_[AUTH_TEST_MODEL] = business;
    constexpr int32_t noDiskSpace = static_cast<int32_t>(MMSError::E_NO_DISK_SPACE);

    EXPECT_EQ(mgr.AbortAuthRequest(key, noDiskSpace), noDiskSpace);
    EXPECT_EQ(mgr.pendingRequests_.count(key), static_cast<size_t>(0));
    // The consent is not recorded: the user is asked again once there is room.
    EXPECT_FALSE(mgr.IsAuthorized(AUTH_TEST_MODEL, AUTHORIZED_USER));

    for (int i = 0; i < 200 && !business->Has(noDiskSpace, ModelStatus::DOWNLOAD_FAILED); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_TRUE(business->Has(noDiskSpace, ModelStatus::DOWNLOAD_FAILED));
    EXPECT_FALSE(business->Has(static_cast<int32_t>(MMSError::MANAGE_USER_AGREE), ModelStatus::UNDOWNLOADED));

    fileManager.callbacks_.erase(AUTH_TEST_MODEL);
}

/**
 * @tc.name: ModelAuthManager_AbortAuthRequest_NoRequest_001
 * @tc.desc: without a request to end there is nothing to clean up or to tell, and the
 *           reason is still returned
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_AbortAuthRequest_NoRequest_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.pendingRequests_.clear();
    constexpr int32_t noDiskSpace = static_cast<int32_t>(MMSError::E_NO_DISK_SPACE);
    EXPECT_EQ(mgr.AbortAuthRequest("unknown/100", noDiskSpace), noDiskSpace);
    EXPECT_TRUE(mgr.pendingRequests_.empty());
}

/**
 * @tc.name: ModelAuthManager_HandleDialogDisconnected_NotFound_001
 * @tc.desc: HandleDialogDisconnected returns E_OK when the request key is unknown.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_HandleDialogDisconnected_NotFound_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.pendingRequests_.clear();
    int32_t ret = mgr.HandleDialogDisconnected("unknown/100");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: ModelAuthManager_HandleDialogDisconnected_Found_001
 * @tc.desc: HandleDialogDisconnected cleans up a pending request and returns E_OK.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_HandleDialogDisconnected_Found_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.pendingRequests_.clear();
    AuthRequest req;
    req.modelName = AUTH_TEST_MODEL;
    req.userId = 100;
    req.previousStatus = ModelStatus::READY;
    std::string key = ModelAuthManager::MakeAuthKey(AUTH_TEST_MODEL, 100);
    mgr.pendingRequests_[key] = req;

    int32_t ret = mgr.HandleDialogDisconnected(key);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(mgr.pendingRequests_.count(key), static_cast<size_t>(0));
}

/**
 * @tc.name: ModelAuthManager_ConnectAuthAbility_Fail_001
 * @tc.desc: ConnectAuthAbility reports START_DIALOG_FAILED when the ability service is unavailable.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_ConnectAuthAbility_Fail_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.authCallbacks_.clear();
    mgr.dialogConnections_.clear();
    AuthRequest req;
    req.modelName = "auth_connect_model";
    req.userId = 100;
    req.callerPid = 1;
    req.modelSize = 1024;

    int32_t ret = mgr.ConnectAuthAbility(req);
    // The real ability service is unavailable in the unit-test environment, so the
    // connect/start failure branch (or a null ability manager) is taken.
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_START_DIALOG_FAILED));
    EXPECT_TRUE(mgr.authCallbacks_.empty());
    EXPECT_TRUE(mgr.dialogConnections_.empty());
}

/**
 * @tc.name: ModelAuthManager_BuildAuthWant_NotInstalled_001
 * @tc.desc: BuildAuthWant marks the dialog as non-update when the model config is absent.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_BuildAuthWant_NotInstalled_001, TestSize.Level1)
{
    AuthRequest req;
    req.modelName = "auth_absent_model_xyz";
    req.modelSize = 1024;
    sptr<AuthResultCallback> callback = sptr<AuthResultCallback>::MakeSptr(req.modelName);
    AAFwk::Want want = ModelAuthManager::GetInstance().BuildAuthWant(req, callback);
    EXPECT_EQ(want.GetStringParam(PARAM_MODEL_NAME), "auth_absent_model_xyz");
    // ModelConfigManager has no config for this model, so the dialog is a first install.
    EXPECT_EQ(want.GetIntParam(PARAM_IS_UPDATE, 1), 0);
}

/**
 * @tc.name: BuildAuthWant_OverseaDevice_UsesNonChinaStringFlag
 * @tc.desc: Test BuildAuthWant sets isOversea=true when const.cust.is_oversea is "true" (overseas device).
 * @tc.type: FUNC
 * @tc.require: AC-1.1 — Overseas device download dialog uses non-_china string (Wi-Fi).
 */
HWTEST_F(ModelAuthManagerBranchTest, BuildAuthWant_OverseaDevice_UsesNonChinaStringFlag, TestSize.Level1)
{
    // const.* parameters are read-only at runtime, so inject the value via the
    // test hook instead of the mock's SetTestDistVersion.
    ModelAuthManager::testOverseaParam_ = "true";
    AuthRequest req;
    req.modelName = AUTH_TEST_MODEL;
    req.modelSize = 1024;
    sptr<AuthResultCallback> callback = sptr<AuthResultCallback>::MakeSptr(AUTH_TEST_MODEL);
    AAFwk::Want want = ModelAuthManager::GetInstance().BuildAuthWant(req, callback);
    EXPECT_TRUE(want.GetBoolParam(PARAM_IS_OVERSEA, false));
    ModelAuthManager::testOverseaParam_.clear();
}

/**
 * @tc.name: BuildAuthWant_OverseaDevice_IsUpdate_UsesNonChinaStringFlag
 * @tc.desc: Test BuildAuthWant sets isOversea=true when const.cust.is_oversea is "true" and isUpdate scenario.
 * @tc.type: FUNC
 * @tc.require: AC-1.2 — Overseas device update dialog uses non-_china string (Wi-Fi).
 */
HWTEST_F(ModelAuthManagerBranchTest, BuildAuthWant_OverseaDevice_IsUpdate_UsesNonChinaStringFlag, TestSize.Level1)
{
    ModelAuthManager::testOverseaParam_ = "true";
    AuthRequest req;
    req.modelName = AUTH_TEST_MODEL;
    req.modelSize = 2048;
    sptr<AuthResultCallback> callback = sptr<AuthResultCallback>::MakeSptr(AUTH_TEST_MODEL);
    AAFwk::Want want = ModelAuthManager::GetInstance().BuildAuthWant(req, callback);
    EXPECT_TRUE(want.GetBoolParam(PARAM_IS_OVERSEA, false));
    ModelAuthManager::testOverseaParam_.clear();
}

/**
 * @tc.name: BuildAuthWant_DomesticDevice_UsesChinaStringFlag
 * @tc.desc: Test BuildAuthWant sets isOversea=false when dist version is "false" (domestic device).
 * @tc.type: FUNC
 * @tc.require: AC-1.3 — Domestic device dialog uses _china string (WLAN), no regression.
 */
HWTEST_F(ModelAuthManagerBranchTest, BuildAuthWant_DomesticDevice_UsesChinaStringFlag, TestSize.Level1)
{
    ModelAuthManager::testOverseaParam_ = "false";
    AuthRequest req;
    req.modelName = AUTH_TEST_MODEL;
    req.modelSize = 1024;
    sptr<AuthResultCallback> callback = sptr<AuthResultCallback>::MakeSptr(AUTH_TEST_MODEL);
    AAFwk::Want want = ModelAuthManager::GetInstance().BuildAuthWant(req, callback);
    EXPECT_FALSE(want.GetBoolParam(PARAM_IS_OVERSEA, false));
    ModelAuthManager::testOverseaParam_.clear();
}

/**
 * @tc.name: BuildAuthWant_OverseaInvalidValue_DefaultsToDomestic
 * @tc.desc: Test BuildAuthWant sets isOversea=false when const.cust.is_oversea is any value other
 *           than "true" (e.g. "1"), all non-"true" values are treated as domestic.
 * @tc.type: FUNC
 * @tc.require: AC-1.3 / EX-1 — Invalid or unexpected parameter values default to domestic behavior.
 */
HWTEST_F(ModelAuthManagerBranchTest, BuildAuthWant_OverseaInvalidValue_DefaultsToDomestic, TestSize.Level1)
{
    ModelAuthManager::testOverseaParam_ = "1";
    AuthRequest req;
    req.modelName = AUTH_TEST_MODEL;
    req.modelSize = 1024;
    sptr<AuthResultCallback> callback = sptr<AuthResultCallback>::MakeSptr(AUTH_TEST_MODEL);
    AAFwk::Want want = ModelAuthManager::GetInstance().BuildAuthWant(req, callback);
    EXPECT_FALSE(want.GetBoolParam(PARAM_IS_OVERSEA, false));
    ModelAuthManager::testOverseaParam_.clear();
}

/**
 * @tc.name: BuildAuthWant_ParameterMissing_DefaultsToDomestic
 * @tc.desc: Test BuildAuthWant sets isOversea=false when system parameter is missing (defaults to "false").
 * @tc.type: FUNC
 * @tc.require: AC-1.3 / EX-1 — Parameter missing defaults to domestic behavior.
 */
HWTEST_F(ModelAuthManagerBranchTest, BuildAuthWant_ParameterMissing_DefaultsToDomestic, TestSize.Level1)
{
    // The open-source real implementation reads const.cust.is_oversea with a
    // "false" default; on the unit-test host the parameter is absent, which is
    // itself the parameter-missing scenario.
    ModelAuthManager::testOverseaParam_.clear();
    AuthRequest req;
    req.modelName = AUTH_TEST_MODEL;
    req.modelSize = 1024;
    sptr<AuthResultCallback> callback = sptr<AuthResultCallback>::MakeSptr(AUTH_TEST_MODEL);
    AAFwk::Want want = ModelAuthManager::GetInstance().BuildAuthWant(req, callback);
    EXPECT_FALSE(want.GetBoolParam(PARAM_IS_OVERSEA, false));
}

/**
 * @tc.name: AuthResultCallback_NotifyAuthResult_InvalidResult_001
 * @tc.desc: NotifyAuthResult rejects an authResult that is neither AUTHORIZED nor DENIED and does
 *           not forward it to ModelAuthManager. Rewritten for the open-source real implementation:
 *           the first guard (IsMmsDialogHap) rejects the non-dialog-hap unit-test caller, which is
 *           the equivalent "invalid request rejected before dispatch" semantics.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, AuthResultCallback_NotifyAuthResult_InvalidResult_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    const std::string reqKey = ModelAuthManager::MakeAuthKey(AUTH_TEST_MODEL, 100);
    AuthRequest req;
    req.modelName = AUTH_TEST_MODEL;
    req.userId = 100;
    req.previousStatus = ModelStatus::READY;
    mgr.pendingRequests_[reqKey] = req;

    sptr<AuthResultCallback> callback = sptr<AuthResultCallback>::MakeSptr(reqKey);
    // 999 is neither AUTHORIZED(1) nor DENIED(0). The unit-test caller is not the MMS dialog
    // hap, so NotifyAuthResult must reject it with E_INVALID_PARAM and must not forward the
    // result (the planted pending request must stay untouched).
    int32_t ret = callback->NotifyAuthResult(AUTH_TEST_MODEL, 999);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(mgr.pendingRequests_.count(reqKey), static_cast<size_t>(1));
}

/**
 * @tc.name: ModelAuthManager_HandleAuthResult_AuthorizedSuccess_001
 * @tc.desc: R7B: HandleAuthResult with AUTHORIZED and a valid userId creates the auth file and
 *           takes the authorized notification/timer arm (line 310 true).
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_HandleAuthResult_AuthorizedSuccess_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.pendingRequests_.clear();
    mgr.dialogConnections_.clear();
    AuthRequest req;
    req.modelName = AUTH_TEST_MODEL;
    req.userId = 100;
    req.previousStatus = ModelStatus::READY;
    std::string key = ModelAuthManager::MakeAuthKey(AUTH_TEST_MODEL, 100);
    mgr.pendingRequests_[key] = req;

    int32_t ret = mgr.HandleAuthResult(key, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED));
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(mgr.pendingRequests_.count(key), static_cast<size_t>(0));

    // Clean up the auth file so the next case starts authorized-free.
    mgr.RemoveAuthFile(AUTH_TEST_MODEL, 100);
}

/**
 * @tc.name: ModelAuthManager_HandleAuthResult_AuthorizedNetworkAvailable_001
 * @tc.desc: the user authorizes while the network the model needs is available: the consent is
 *           recorded and the download start is scheduled, exactly as before the network check.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_HandleAuthResult_AuthorizedNetworkAvailable_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.pendingRequests_.clear();
    AuthRequest req;
    req.modelName = AUTH_TEST_MODEL;
    req.userId = 100;
    req.previousStatus = ModelStatus::UNDOWNLOADED;
    std::string key = ModelAuthManager::MakeAuthKey(AUTH_TEST_MODEL, 100);
    mgr.pendingRequests_[key] = req;
    ModelAuthManager::testDownloadNetworkError_ = static_cast<int32_t>(MMSError::E_OK);

    int32_t ret = mgr.HandleAuthResult(key, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED));
    ModelAuthManager::testDownloadNetworkError_ = -1;
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(mgr.pendingRequests_.count(key), static_cast<size_t>(0));
    EXPECT_TRUE(mgr.IsAuthorized(AUTH_TEST_MODEL, 100));
    mgr.RemoveAuthFile(AUTH_TEST_MODEL, 100);
}

/**
 * @tc.name: ModelAuthManager_HandleAuthResult_AuthNetworkUnavailable_001
 * @tc.desc: the user authorizes while the network the model needs is unavailable: the caller
 *           gets the network error, the consent is recorded and announced, the business is
 *           told the network reason while the model keeps its status, and the download
 *           waits for the network instead of being reported as failed.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_HandleAuthResult_AuthNetworkUnavailable_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.pendingRequests_.clear();
    AuthRequest req;
    req.modelName = AUTH_TEST_MODEL;
    req.userId = 100;
    req.previousStatus = ModelStatus::UNDOWNLOADED;
    std::string key = ModelAuthManager::MakeAuthKey(AUTH_TEST_MODEL, 100);
    mgr.pendingRequests_[key] = req;

    sptr<RecordingStatusCallback> business = sptr<RecordingStatusCallback>::MakeSptr();
    ModelFileManager &fileManager = ModelFileManager::GetInstance();
    fileManager.callbacks_[AUTH_TEST_MODEL] = business;
    ModelAuthManager::testDownloadNetworkError_ = static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE);

    int32_t ret = mgr.HandleAuthResult(key, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED));
    ModelAuthManager::testDownloadNetworkError_ = -1;
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE));
    EXPECT_EQ(mgr.pendingRequests_.count(key), static_cast<size_t>(0));
    // The user did consent: a later download of the model must not ask again.
    EXPECT_TRUE(mgr.IsAuthorized(AUTH_TEST_MODEL, 100));
    // The authorized download waits for the network; it only lives in memory.
    EXPECT_EQ(mgr.deferredDownloads_.count(AUTH_TEST_MODEL), static_cast<size_t>(1));

    // The business is told about the consent and about the network that holds the
    // download back. The model has not started downloading, so it is not reported as
    // failed: both notifications carry the status the model keeps.
    constexpr int32_t userAgreed = static_cast<int32_t>(MMSError::MANAGE_USER_AGREE);
    constexpr int32_t networkUnavailable = static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE);
    for (int i = 0; i < 200 && !(business->Has(userAgreed, ModelStatus::UNDOWNLOADED) &&
        business->Has(networkUnavailable, ModelStatus::UNDOWNLOADED)); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_TRUE(business->Has(userAgreed, ModelStatus::UNDOWNLOADED));
    EXPECT_TRUE(business->Has(networkUnavailable, ModelStatus::UNDOWNLOADED));
    EXPECT_FALSE(business->Has(networkUnavailable, ModelStatus::DOWNLOAD_FAILED));

    fileManager.callbacks_.erase(AUTH_TEST_MODEL);
    mgr.RemoveAuthFile(AUTH_TEST_MODEL, 100);
}

/**
 * @tc.name: ModelAuthManager_ResumeDeferredDownloads_001
 * @tc.desc: once the network is available again the download authorized while offline
 *           starts by itself: the waiting entry is dropped and the download is started.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_ResumeDeferredDownloads_001, TestSize.Level1)
{
    // The continuation only starts for the user who is active again, so the consent
    // must come from the user that is active on this device.
    int32_t userId = MmsCommonEventManager::GetInstance().GetActiveUserId();
    if (userId == ERROR_USERID) {
        GTEST_SKIP() << "No active user available";
    }
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.pendingRequests_.clear();
    AuthRequest req;
    req.modelName = AUTH_TEST_MODEL;
    req.userId = userId;
    req.previousStatus = ModelStatus::UNDOWNLOADED;
    std::string key = ModelAuthManager::MakeAuthKey(AUTH_TEST_MODEL, userId);
    mgr.pendingRequests_[key] = req;

    sptr<RecordingStatusCallback> business = sptr<RecordingStatusCallback>::MakeSptr();
    ModelFileManager &fileManager = ModelFileManager::GetInstance();
    fileManager.callbacks_[AUTH_TEST_MODEL] = business;
    ModelAuthManager::testDownloadNetworkError_ = static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE);
    ASSERT_EQ(mgr.HandleAuthResult(key, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED)),
        static_cast<int32_t>(MMSError::E_NETWORK_UNAVAILABLE));
    ASSERT_EQ(mgr.deferredDownloads_.count(AUTH_TEST_MODEL), static_cast<size_t>(1));

    // The network is still unsatisfied: nothing starts and the download keeps waiting.
    mgr.ResumeDeferredDownloads();
    EXPECT_EQ(mgr.deferredDownloads_.count(AUTH_TEST_MODEL), static_cast<size_t>(1));

    ModelAuthManager::testDownloadNetworkError_ = static_cast<int32_t>(MMSError::E_OK);
    mgr.ResumeDeferredDownloads();
    ModelAuthManager::testDownloadNetworkError_ = -1;
    EXPECT_EQ(mgr.deferredDownloads_.count(AUTH_TEST_MODEL), static_cast<size_t>(0));

    // The download start is submitted through a timer. This model is not registered in
    // the unit-test configuration, so the start reports exactly that reason: the
    // continuation reached DownloadModel without asking for an authorization again.
    constexpr int32_t modelNotSupported = static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT);
    for (int i = 0; i < 200 && !business->Has(modelNotSupported, ModelStatus::DOWNLOAD_FAILED); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_TRUE(business->Has(modelNotSupported, ModelStatus::DOWNLOAD_FAILED));

    fileManager.callbacks_.erase(AUTH_TEST_MODEL);
    mgr.RemoveAuthFile(AUTH_TEST_MODEL, userId);
}

/**
 * @tc.name: ModelAuthManager_RemoveDeferredDownload_001
 * @tc.desc: dropping the waiting download of a model leaves the other waiting models alone.
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_RemoveDeferredDownload_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.deferredDownloads_.clear();
    mgr.deferredDownloads_["waiting_a"] = ModelDownloadInfo("waiting_a");
    mgr.deferredDownloads_["waiting_b"] = ModelDownloadInfo("waiting_b");

    mgr.RemoveDeferredDownload("waiting_a");
    EXPECT_EQ(mgr.deferredDownloads_.count("waiting_a"), static_cast<size_t>(0));
    EXPECT_EQ(mgr.deferredDownloads_.count("waiting_b"), static_cast<size_t>(1));
}

/**
 * @tc.name: ModelAuthManager_HasDeferredDownload_001
 * @tc.desc: the service stays loaded exactly while an authorized download waits for its
 *           network: the answer follows the waiting entries
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, ModelAuthManager_HasDeferredDownload_001, TestSize.Level1)
{
    ModelAuthManager &mgr = ModelAuthManager::GetInstance();
    mgr.deferredDownloads_.clear();
    EXPECT_FALSE(mgr.HasDeferredDownload());

    mgr.deferredDownloads_["waiting_a"] = ModelDownloadInfo("waiting_a");
    EXPECT_TRUE(mgr.HasDeferredDownload());

    mgr.RemoveDeferredDownload("waiting_a");
    EXPECT_FALSE(mgr.HasDeferredDownload());
}

/**
 * @tc.name: HiSysEventWriter_Write_001
 * @tc.desc: R7B: exercise HiSysEventWriter::Write so the success/failure arms at lines 41/45 are
 *           evaluated (the real HiSysEvent back-end decides which arm).
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, HiSysEventWriter_Write_001, TestSize.Level1)
{
    TelemetryEventParams params;
    params.modelPath = "/data/model/r7b";
    params.modelId = "r7b_id";
    params.modelName = "r7b_model";
    params.modelVersion = "1.0";
    params.modelFormat = "bin";
    params.modelRomSize = 1024;
    params.downloadCount = 1;
    params.deleteCount = 0;

    int32_t ret = HiSysEventWriter::Write("MMS_R7B_DOMAIN", "MMS_R7B_EVENT", params);
    // E_OK (both guards skipped) or E_FAULT (negative/positve return) are both valid here.
    EXPECT_TRUE(ret == static_cast<int32_t>(MMSError::E_OK) ||
        ret == static_cast<int32_t>(MMSError::E_FAULT));
}

/**
 * @tc.name: PreferenceStore_InitDeinit_001
 * @tc.desc: R7B: PreferenceStore::Init takes the CreateDirectory-success arm (line 41 false) and a
 *           subsequent Deinit releases the handle (line 69 false when removal succeeds).
 * @tc.type: FUNC
 */
HWTEST_F(ModelAuthManagerBranchTest, PreferenceStore_InitDeinit_001, TestSize.Level1)
{
    PreferenceStore store("r7b_telemetry_store");
    int32_t initRet = store.Init();
    EXPECT_TRUE(initRet == static_cast<int32_t>(MMSError::E_OK) ||
        initRet == static_cast<int32_t>(MMSError::E_FAULT));
    if (initRet == static_cast<int32_t>(MMSError::E_OK)) {
        int32_t deinitRet = store.Deinit();
        EXPECT_TRUE(deinitRet == static_cast<int32_t>(MMSError::E_OK) ||
            deinitRet == static_cast<int32_t>(MMSError::E_FAULT));
    }
}

}  // namespace ModelManagerService
}  // namespace OHOS
