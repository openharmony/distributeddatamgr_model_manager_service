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

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include <gtest/gtest.h>
#include "mms_error_code.h"
#include "file_utils.h"
#include "model_lock_guard.h"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {

// FileUtils validates paths against the MMS sandbox whitelist, so the test dir must
// live under /data/service/el1/public/dcas_service/ (/data/local/tmp is rejected on device)
constexpr const char* LOCK_TEST_DIR = "/data/service/el1/public/dcas_service/mms_lock_guard_test/";
constexpr const char* LOCK_TEST_FILE = "/data/service/el1/public/dcas_service/mms_lock_guard_test/.lock";

class ModelLockGuardTest : public ::testing::Test {
protected:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}
    void SetUp() override
    {
        FileUtils::DeleteDir(LOCK_TEST_DIR);
        FileUtils::CreateDirectory(LOCK_TEST_DIR, 0700);
    }
    void TearDown() override
    {
        FileUtils::DeleteDir(LOCK_TEST_DIR);
    }
};

/**
 * @tc.name: TryLockMissingFileCreated001
 * @tc.desc: TryLock creates the .lock file inside the model dir when absent
 * @tc.type: FUNC
 * @tc.require: Lock file lives inside the model directory (AC-4.3)
 */
HWTEST_F(ModelLockGuardTest, TryLockMissingFileCreated001, TestSize.Level1)
{
    ASSERT_FALSE(FileUtils::IsExistPath(LOCK_TEST_FILE));
    ModelLockGuard *guard = nullptr;
    int32_t ret = ModelLockGuard::TryLock(LOCK_TEST_DIR, guard);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ASSERT_NE(guard, nullptr);
    EXPECT_TRUE(FileUtils::IsExistPath(LOCK_TEST_FILE));
    delete guard;
}

/**
 * @tc.name: TryLockBusy001
 * @tc.desc: Second TryLock on a held lock fails with MANAGE_E_BUSY
 * @tc.type: FUNC
 * @tc.require: Non-blocking exclusive lock (AC-4.3)
 */
HWTEST_F(ModelLockGuardTest, TryLockBusy001, TestSize.Level1)
{
    ModelLockGuard *guard = nullptr;
    int32_t ret = ModelLockGuard::TryLock(LOCK_TEST_DIR, guard);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ASSERT_NE(guard, nullptr);

    ModelLockGuard *guard2 = nullptr;
    ret = ModelLockGuard::TryLock(LOCK_TEST_DIR, guard2);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_BUSY));
    EXPECT_EQ(guard2, nullptr);
    delete guard;
}

/**
 * @tc.name: TryLockAfterRelease001
 * @tc.desc: Lock can be re-acquired after the previous guard is destroyed
 * @tc.type: FUNC
 * @tc.require: RAII release lets the next scan retry the lock
 */
HWTEST_F(ModelLockGuardTest, TryLockAfterRelease001, TestSize.Level1)
{
    ModelLockGuard *guard = nullptr;
    int32_t ret = ModelLockGuard::TryLock(LOCK_TEST_DIR, guard);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ASSERT_NE(guard, nullptr);
    delete guard;

    ModelLockGuard *guard2 = nullptr;
    ret = ModelLockGuard::TryLock(LOCK_TEST_DIR, guard2);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ASSERT_NE(guard2, nullptr);
    delete guard2;
}

/**
 * @tc.name: TryLockExternalHolder001
 * @tc.desc: Lock held via raw flock on the same file is honored
 * @tc.type: FUNC
 * @tc.require: Cross-process mutual exclusion semantics of flock
 */
HWTEST_F(ModelLockGuardTest, TryLockExternalHolder001, TestSize.Level1)
{
    int fd = open(LOCK_TEST_FILE, O_CREAT | O_RDWR, 0644);
    ASSERT_GE(fd, 0);
    ASSERT_EQ(flock(fd, LOCK_EX | LOCK_NB), 0);

    ModelLockGuard *guard = nullptr;
    int32_t ret = ModelLockGuard::TryLock(LOCK_TEST_DIR, guard);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_BUSY));
    EXPECT_EQ(guard, nullptr);

    flock(fd, LOCK_UN);
    close(fd);

    ret = ModelLockGuard::TryLock(LOCK_TEST_DIR, guard);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ASSERT_NE(guard, nullptr);
    delete guard;
}

/**
 * @tc.name: TryLockInvalidParam001
 * @tc.desc: Empty model dir is rejected with E_INVALID_PARAM
 * @tc.type: FUNC
 */
HWTEST_F(ModelLockGuardTest, TryLockInvalidParam001, TestSize.Level1)
{
    ModelLockGuard *guard = nullptr;
    int32_t ret = ModelLockGuard::TryLock("", guard);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(guard, nullptr);
}

/**
 * @tc.name: CreateLockFileMissing001
 * @tc.desc: CreateLockFile creates <modelDir>/.lock when the dir has none
 * @tc.type: FUNC
 * @tc.require: Lock file exists alongside the installed model files (BR-9)
 */
HWTEST_F(ModelLockGuardTest, CreateLockFileMissing001, TestSize.Level1)
{
    ASSERT_FALSE(FileUtils::IsExistPath(LOCK_TEST_FILE));
    int32_t ret = ModelLockGuard::CreateLockFile(LOCK_TEST_DIR);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(FileUtils::IsExistPath(LOCK_TEST_FILE));
}

/**
 * @tc.name: CreateLockFileIdempotent001
 * @tc.desc: CreateLockFile keeps an existing .lock file intact (never truncates)
 * @tc.type: FUNC
 * @tc.require: A lock file another process may hold must not be replaced (BR-9)
 */
HWTEST_F(ModelLockGuardTest, CreateLockFileIdempotent001, TestSize.Level1)
{
    int fd = open(LOCK_TEST_FILE, O_CREAT | O_RDWR, 0644);
    ASSERT_GE(fd, 0);
    ASSERT_EQ(write(fd, "x", 1), 1);
    close(fd);

    int32_t ret = ModelLockGuard::CreateLockFile(LOCK_TEST_DIR);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    fd = open(LOCK_TEST_FILE, O_RDONLY);
    ASSERT_GE(fd, 0);
    char buf[8] = {0};
    EXPECT_EQ(read(fd, buf, sizeof(buf)), 1);
    EXPECT_EQ(buf[0], 'x');
    close(fd);
}

/**
 * @tc.name: CreateLockFileInvalidParam001
 * @tc.desc: Empty model dir is rejected with E_INVALID_PARAM
 * @tc.type: FUNC
 */
HWTEST_F(ModelLockGuardTest, CreateLockFileInvalidParam001, TestSize.Level1)
{
    int32_t ret = ModelLockGuard::CreateLockFile("");
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: PathWithoutTrailingSlash001
 * @tc.desc: TryLock/CreateLockFile accept a model dir without trailing slash (path is normalized internally)
 * @tc.type: FUNC
 */
HWTEST_F(ModelLockGuardTest, PathWithoutTrailingSlash001, TestSize.Level1)
{
    // same dir, no trailing '/': both CreateLockFile and TryLock must still find <dir>/.lock
    std::string dirNoSlash(LOCK_TEST_DIR);
    while (!dirNoSlash.empty() && dirNoSlash.back() == '/') {
        dirNoSlash.pop_back();
    }
    int32_t ret = ModelLockGuard::CreateLockFile(dirNoSlash);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_TRUE(FileUtils::IsExistPath(LOCK_TEST_FILE));

    ModelLockGuard *guard = nullptr;
    ret = ModelLockGuard::TryLock(dirNoSlash, guard);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ASSERT_NE(guard, nullptr);
    delete guard;
}

/**
 * @tc.name: TryLockNonexistentDir001
 * @tc.desc: TryLock on a nonexistent model dir fails to open the lock file and reports MANAGE_E_FILE_OPEN_FAILED
 * @tc.type: FUNC
 */
HWTEST_F(ModelLockGuardTest, TryLockNonexistentDir001, TestSize.Level1)
{
    std::string missingDir = "/data/service/el1/public/dcas_service/mms_lock_guard_missing_dir";
    FileUtils::DeleteDir(missingDir);
    ModelLockGuard *guard = nullptr;
    int32_t ret = ModelLockGuard::TryLock(missingDir, guard);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED));
    EXPECT_EQ(guard, nullptr);
}

/**
 * @tc.name: DestructorWithoutFd001
 * @tc.desc: A guard constructed without a lock fd releases nothing and does not crash
 * @tc.type: FUNC
 */
HWTEST_F(ModelLockGuardTest, DestructorWithoutFd001, TestSize.Level1)
{
    // private constructor is exposed via -Dprivate=public; fd = -1 means "hold no lock"
    ModelLockGuard *guard = new ModelLockGuard(std::string(LOCK_TEST_FILE), -1);
    ASSERT_NE(guard, nullptr);
    delete guard;  // destructor with lockFd_ < 0 must be a no-op
    SUCCEED();
}

/**
 * @tc.name: CreateLockFileNonexistentDir001
 * @tc.desc: CreateLockFile on a nonexistent model dir fails to open the lock file with a
 *           non-EEXIST errno and reports MANAGE_E_FILE_OPEN_FAILED (line 53 false).
 * @tc.type: FUNC
 */
HWTEST_F(ModelLockGuardTest, CreateLockFileNonexistentDir001, TestSize.Level1)
{
    std::string missingDir = "/data/service/el1/public/dcas_service/mms_lock_guard_missing_dir_clf";
    FileUtils::DeleteDir(missingDir);
    // open(O_CREAT) fails with ENOENT (not EEXIST) because the parent dir is missing
    int32_t ret = ModelLockGuard::CreateLockFile(missingDir);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED));
}

/**
 * @tc.name: TryLockSharedBlocksExclusive001
 * @tc.desc: A held shared lock allows another shared lock but rejects an exclusive lock,
 *           so a loaded/running model cannot be cleaned.
 * @tc.type: FUNC
 */
HWTEST_F(ModelLockGuardTest, TryLockSharedBlocksExclusive001, TestSize.Level1)
{
    ModelLockGuard *shared = nullptr;
    EXPECT_EQ(ModelLockGuard::TryLockShared(LOCK_TEST_DIR, shared), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_NE(shared, nullptr);

    ModelLockGuard *shared2 = nullptr;
    EXPECT_EQ(ModelLockGuard::TryLockShared(LOCK_TEST_DIR, shared2), static_cast<int32_t>(MMSError::E_OK));
    ASSERT_NE(shared2, nullptr);

    ModelLockGuard *exclusive = nullptr;
    EXPECT_EQ(ModelLockGuard::TryLock(LOCK_TEST_DIR, exclusive), static_cast<int32_t>(MMSError::MANAGE_E_BUSY));
    EXPECT_EQ(exclusive, nullptr);

    delete shared2;
    delete shared;

    EXPECT_EQ(ModelLockGuard::TryLock(LOCK_TEST_DIR, exclusive), static_cast<int32_t>(MMSError::E_OK));
    delete exclusive;
}

/**
 * @tc.name: TryLockSharedEmptyDir001
 * @tc.desc: TryLockShared rejects an empty model dir with E_INVALID_PARAM.
 * @tc.type: FUNC
 */
HWTEST_F(ModelLockGuardTest, TryLockSharedEmptyDir001, TestSize.Level1)
{
    ModelLockGuard *guard = nullptr;
    EXPECT_EQ(ModelLockGuard::TryLockShared("", guard), static_cast<int32_t>(MMSError::E_INVALID_PARAM));
    EXPECT_EQ(guard, nullptr);
}

}  // namespace ModelManagerService
}  // namespace OHOS
