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

#include "file_utils.h"

#include <chrono>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <cstring>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>
#include <thread>
#include <gtest/gtest.h>
#include "mms_logger.h"
#include "mms_error_code.h"

constexpr mode_t FULL_ACCESS_MODE = 0777;

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {
const std::string MMS_SERVICE_BOX_PATH = "/data/service/el1/public/dcas_service/";
const std::string TEST_ROOT = MMS_SERVICE_BOX_PATH + "fileUtils/";
const uid_t MMS_SERVICE_UID = 6300;
const gid_t HI_AI_SERVER_GID = 3094;

class FileUtilTest : public testing::Test {
public:
    static void SetUpTestCase(void);
    static void TearDownTestCase(void);
    void SetUp();
    void TearDown();
};

void FileUtilTest::SetUpTestCase(void)
{}

void FileUtilTest::TearDownTestCase(void)
{}

void FileUtilTest::SetUp()
{}

void FileUtilTest::TearDown()
{}

void CreateTestFile(const std::string &path, const std::string &content = "test content")
{
    std::ofstream file(path);
    file << content;
    file.close();
    chmod(path.c_str(), FULL_ACCESS_MODE);
}

bool CheckFileMode(const std::string &path, mode_t expectedMode)
{
    struct stat statBuf;
    if (stat(path.c_str(), &statBuf) != 0) {
        return false;
    }
    return (statBuf.st_mode & FULL_ACCESS_MODE) == expectedMode;
}

/**
 * @tc.name: ForceCanonical001
 * @tc.desc: ForceCanonical test
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, ForceCanonical001, TestSize.Level1)
{
    MMS_LOGI("ForceCanonical001 begin");
    std::string result = FileUtils::ForceCanonical(MMS_SERVICE_BOX_PATH);
    EXPECT_EQ(result, "/data/service/el1/public/dcas_service");
    result = FileUtils::ForceCanonical("");
    EXPECT_EQ(result, "");
    result = FileUtils::ForceCanonical(MMS_SERVICE_BOX_PATH + "not_exist_path");
    EXPECT_EQ(result, "");
    result = FileUtils::ForceCanonical(MMS_SERVICE_BOX_PATH + "||*^~");
    EXPECT_EQ(result, "");
    MMS_LOGI("ForceCanonical001 end");
}

/**
 * @tc.name: WeaklyCanonical001
 * @tc.desc: WeaklyCanonical test
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, WeaklyCanonical001, TestSize.Level1)
{
    MMS_LOGI("WeaklyCanonical001 begin");
    std::string result = FileUtils::WeaklyCanonical(MMS_SERVICE_BOX_PATH);
    EXPECT_EQ(result, "/data/service/el1/public/dcas_service");
    result = FileUtils::WeaklyCanonical("");
    EXPECT_EQ(result, "");
    result = FileUtils::WeaklyCanonical(MMS_SERVICE_BOX_PATH + "./././././");
    EXPECT_EQ(result, "/data/service/el1/public/dcas_service");
    MMS_LOGI("WeaklyCanonical001 end");
}

/**
 * @tc.name: IsPathInWhitelist001
 * @tc.desc: IsPathInWhitelist test
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, IsPathInWhitelist001, TestSize.Level1)
{
    MMS_LOGI("IsPathInWhitelist001 begin");
    bool result = FileUtils::IsPathInWhitelist(MMS_SERVICE_BOX_PATH);
    EXPECT_TRUE(result);
    result = FileUtils::IsPathInWhitelist("./");
    EXPECT_FALSE(result);
    result = FileUtils::IsPathInWhitelist("/system/lib64");
    EXPECT_FALSE(result);
    MMS_LOGI("IsPathInWhitelist001 end");
}

/**
 * @tc.name: IsValidPath001
 * @tc.desc: IsValidPath true
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, IsValidPath001, TestSize.Level1)
{
    MMS_LOGI("IsValidPath001 begin");
    bool result = FileUtils::IsValidPath(MMS_SERVICE_BOX_PATH);
    EXPECT_TRUE(result);
    MMS_LOGI("IsValidPath001 end");
}

/**
 * @tc.name: IsValidPath002
 * @tc.desc: IsValidPath false
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, IsValidPath002, TestSize.Level1)
{
    MMS_LOGI("IsValidPath002 begin");
    bool result = FileUtils::IsValidPath("");
    EXPECT_FALSE(result);
    result = FileUtils::IsValidPath("./");
    EXPECT_FALSE(result);
    MMS_LOGI("IsValidPath002 end");
}

/**
 * @tc.name: IsExistPath001
 * @tc.desc: IsExistPath true
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, IsExistPath001, TestSize.Level1)
{
    MMS_LOGI("IsExistPath001 begin");
    bool result = FileUtils::IsExistPath(MMS_SERVICE_BOX_PATH);
    EXPECT_TRUE(result);
    MMS_LOGI("IsExistPath001 end");
}

/**
 * @tc.name: IsExistPath002
 * @tc.desc: IsExistPath false
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, IsExistPath002, TestSize.Level1)
{
    bool result;
    result = FileUtils::IsExistPath("/data/unknown/app/");
    EXPECT_FALSE(result);
    result = FileUtils::IsExistPath("/data/service/el1/public/dcas_service/*");
    EXPECT_FALSE(result);
    result = FileUtils::IsExistPath("/data/service/el1/public/dcas_service//subdir");
    EXPECT_FALSE(result);
    result = FileUtils::IsExistPath("/data/service/el1/public/dcas_service/../../missing");
    EXPECT_FALSE(result);
}

/**
 * @tc.name: GetParentPath001
 * @tc.desc: Test valid paths
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, GetParentPath001, TestSize.Level1)
{
    std::string parent = FileUtils::GetParentPath(MMS_SERVICE_BOX_PATH + "models");
    EXPECT_EQ(parent, "/data/service/el1/public/dcas_service");
    parent = FileUtils::GetParentPath(MMS_SERVICE_BOX_PATH + "models/model1");
    EXPECT_EQ(parent, "/data/service/el1/public/dcas_service/models");
}

/**
 * @tc.name: GetParentPath002
 * @tc.desc: GetParentPath invalid paths
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, GetParentPath002, TestSize.Level1)
{
    std::string parent = FileUtils::GetParentPath("");
    EXPECT_EQ(parent, "");
    parent = FileUtils::GetParentPath("./");
    EXPECT_EQ(parent, "");
    parent = FileUtils::GetParentPath("/system/lib64");
    EXPECT_EQ(parent, "");
    parent = FileUtils::GetParentPath("/data/unknown/app/");
    EXPECT_EQ(parent, "");
    parent = FileUtils::GetParentPath("/data/service/../");
    EXPECT_EQ(parent, "");
    parent = FileUtils::GetParentPath("/tmp/");
    EXPECT_EQ(parent, "");
}

/**
 * @tc.name: ChownFileOrDir001
 * @tc.desc: ChownFileOrDir invalid paths
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, ChownFileOrDir001, TestSize.Level1)
{
    bool result = FileUtils::ChownFileOrDir("", MMS_SERVICE_UID, HI_AI_SERVER_GID);
    EXPECT_FALSE(result);
    result = FileUtils::ChownFileOrDir("./", MMS_SERVICE_UID, HI_AI_SERVER_GID);
    EXPECT_FALSE(result);
    result = FileUtils::ChownFileOrDir("/data/unknown/app/", MMS_SERVICE_UID, HI_AI_SERVER_GID);
    EXPECT_FALSE(result);
}

/**
 * @tc.name: ChownFileOrDir002
 * @tc.desc: ChownFileOrDir valid paths
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, ChownFileOrDir002, TestSize.Level1)
{
    std::string testDir = MMS_SERVICE_BOX_PATH + "test_chown_dir";
    std::string testFile = MMS_SERVICE_BOX_PATH + "test_chown_file.txt";
    FileUtils::CreateDirectory(testDir, 0750);
    CreateTestFile(testFile);
    bool result = FileUtils::ChownFileOrDir(testDir, MMS_SERVICE_UID, HI_AI_SERVER_GID);
    EXPECT_TRUE(result);
    result = FileUtils::ChownFileOrDir(testFile, MMS_SERVICE_UID, HI_AI_SERVER_GID);
    EXPECT_TRUE(result);
    FileUtils::DeleteDir(testDir);
    FileUtils::DeleteFile(testFile);
}

/**
 * @tc.name: ChmodFileOrDir001
 * @tc.desc: ChmodFileOrDir invalid paths
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, ChmodFileOrDir001, TestSize.Level1)
{
    bool result = FileUtils::ChmodFileOrDir("", 0750);
    EXPECT_FALSE(result);
    result = FileUtils::ChmodFileOrDir("./", 0750);
    EXPECT_FALSE(result);
    result = FileUtils::ChmodFileOrDir("/data/unknown/app/", 0750);
    EXPECT_FALSE(result);
}

/**
 * @tc.name: CreateDirectory001
 * @tc.desc: CreateDirectory invalid paths
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, CreateDirectory001, TestSize.Level1)
{
    bool result;
    result = FileUtils::CreateDirectory("./", 0750);
    EXPECT_FALSE(result);
    result = FileUtils::CreateDirectory("/data/unknown/app/", 0750);
    EXPECT_FALSE(result);
}

HWTEST_F(FileUtilTest, CreateDirectory002, TestSize.Level1)
{
    MMS_LOGI("CreateDirectory002 begin");
    std::string testDir = MMS_SERVICE_BOX_PATH + "test_dir_002";
    FileUtils::DeleteDir(testDir);
    bool result;
    result = FileUtils::CreateDirectory(testDir + "/.", 0750);
    EXPECT_TRUE(result);
    result = FileUtils::IsDirectory(testDir);
    EXPECT_TRUE(result);
    result = FileUtils::DeleteDir(testDir);
    EXPECT_TRUE(result);
    MMS_LOGI("CreateDirectory002 end");
}

HWTEST_F(FileUtilTest, CreateDirectory003, TestSize.Level1)
{
    MMS_LOGI("CreateDirectory003 begin");
    bool result;
    result = FileUtils::CreateDirectory(MMS_SERVICE_BOX_PATH + "new_dir_003", 0750);
    EXPECT_TRUE(result);
    result = FileUtils::IsDirectory(MMS_SERVICE_BOX_PATH + "new_dir_003");
    EXPECT_TRUE(result);
    result = FileUtils::DeleteDir(MMS_SERVICE_BOX_PATH + "new_dir_003");
    EXPECT_TRUE(result);
    MMS_LOGI("CreateDirectory003 end");
}

HWTEST_F(FileUtilTest, CreateDirectory004, TestSize.Level1)
{
    MMS_LOGI("CreateDirectory004 begin");
    bool result = FileUtils::CreateDirectory(MMS_SERVICE_BOX_PATH + "models", 0750);
    EXPECT_TRUE(result);
    result = FileUtils::DeleteDir(MMS_SERVICE_BOX_PATH + "models");
    EXPECT_TRUE(result);
    MMS_LOGI("CreateDirectory004 end");
}

/**
 * @tc.name: ValidRealPath001
 * @tc.desc: Test ValidRealPath with various paths
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, ValidRealPath001, TestSize.Level1)
{
    MMS_LOGI("ValidRealPath001 begin");
    std::string result = FileUtils::ValidRealPath(MMS_SERVICE_BOX_PATH);
    EXPECT_FALSE(result.empty());
    result = FileUtils::ValidRealPath("");
    EXPECT_TRUE(result.empty());
    result = FileUtils::ValidRealPath("/data/service/el1/public/dcas_service/../../etc/passwd");
    EXPECT_TRUE(result.empty());
    MMS_LOGI("ValidRealPath001 end");
}

/**
 * @tc.name: ValidRealPath002
 * @tc.desc: Test ValidRealPath with null character
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, ValidRealPath002, TestSize.Level1)
{
    MMS_LOGI("ValidRealPath002 begin");
    std::string pathWithNull = std::string("/test/path") + '\0' + "/extra";
    std::string result = FileUtils::ValidRealPath(pathWithNull);
    EXPECT_TRUE(result.empty());
    MMS_LOGI("ValidRealPath002 end");
}

/**
 * @tc.name: IsDirectory001
 * @tc.desc: Test IsDirectory with valid and invalid paths
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, IsDirectory001, TestSize.Level1)
{
    MMS_LOGI("IsDirectory001 begin");
    bool result = FileUtils::IsDirectory(MMS_SERVICE_BOX_PATH);
    EXPECT_TRUE(result);
    result = FileUtils::IsDirectory("");
    EXPECT_FALSE(result);
    result = FileUtils::IsDirectory("/data/service/el1/public/dcas_service/model_ota_config.json");
    EXPECT_FALSE(result);
    MMS_LOGI("IsDirectory001 end");
}

/**
 * @tc.name: CopyFile001
 * @tc.desc: Test CopyFile with invalid paths
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, CopyFile001, TestSize.Level1)
{
    MMS_LOGI("CopyFile001 begin");
    bool result = FileUtils::CopyFile("", MMS_SERVICE_BOX_PATH + "test", "test.txt");
    EXPECT_FALSE(result);
    result = FileUtils::CopyFile(MMS_SERVICE_BOX_PATH + "notexist", MMS_SERVICE_BOX_PATH + "test", "test.txt");
    EXPECT_FALSE(result);
    MMS_LOGI("CopyFile001 end");
}

/**
 * @tc.name: CopyFile002
 * @tc.desc: Test CopyFile with invalid filename
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, CopyFile002, TestSize.Level1)
{
    MMS_LOGI("CopyFile002 begin");
    bool result = FileUtils::CopyFile(MMS_SERVICE_BOX_PATH, MMS_SERVICE_BOX_PATH, "../test.txt");
    EXPECT_FALSE(result);
    result = FileUtils::CopyFile(MMS_SERVICE_BOX_PATH, MMS_SERVICE_BOX_PATH, "test/../test.txt");
    EXPECT_FALSE(result);
    MMS_LOGI("CopyFile002 end");
}

/**
 * @tc.name: DeleteFile001
 * @tc.desc: Test DeleteFile with various paths
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, DeleteFile001, TestSize.Level1)
{
    MMS_LOGI("DeleteFile001 begin");
    bool result = FileUtils::DeleteFile("");
    EXPECT_FALSE(result);
    result = FileUtils::DeleteFile("/data/unknown/test.txt");
    EXPECT_FALSE(result);
    result = FileUtils::DeleteFile(MMS_SERVICE_BOX_PATH);
    EXPECT_FALSE(result);
    MMS_LOGI("DeleteFile001 end");
}

/**
 * @tc.name: DeleteDir001
 * @tc.desc: Test DeleteDir with various paths
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, DeleteDir001, TestSize.Level1)
{
    MMS_LOGI("DeleteDir001 begin");
    bool result = FileUtils::DeleteDir("");
    EXPECT_FALSE(result);
    result = FileUtils::DeleteDir("/data/unknown/test");
    EXPECT_FALSE(result);
    result = FileUtils::DeleteDir(MMS_SERVICE_BOX_PATH + "model_ota_config.json");
    EXPECT_FALSE(result);
    MMS_LOGI("DeleteDir001 end");
}

/**
 * @tc.name: IsValidFileName001
 * @tc.desc: Test IsValidFileName with various filenames
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, IsValidFileName001, TestSize.Level1)
{
    MMS_LOGI("IsValidFileName001 begin");
    bool result = FileUtils::IsValidFileName("test.txt");
    EXPECT_TRUE(result);
    result = FileUtils::IsValidFileName("");
    EXPECT_FALSE(result);
    result = FileUtils::IsValidFileName("test/file.txt");
    EXPECT_FALSE(result);
    result = FileUtils::IsValidFileName("test\\file.txt");
    EXPECT_FALSE(result);
    result = FileUtils::IsValidFileName("test..txt");
    EXPECT_FALSE(result);
    MMS_LOGI("IsValidFileName001 end");
}

/**
 * @tc.name: GetFileSize001
 * @tc.desc: Test GetFileSize with various paths
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, GetFileSize001, TestSize.Level1)
{
    MMS_LOGI("GetFileSize001 begin");
    // Use a self-owned fixture under the test sandbox instead of relying on a
    // runtime-generated file, so the case stays independent of device state.
    const std::string testFile = TEST_ROOT + "get_file_size.json";
    FileUtils::CreateDirectory(TEST_ROOT, 0750);
    CreateTestFile(testFile, "get file size fixture");

    uint64_t size = FileUtils::GetFileSize(testFile);
    EXPECT_GT(size, 0u);
    size = FileUtils::GetFileSize("");
    EXPECT_EQ(size, 0u);
    size = FileUtils::GetFileSize("/data/unknown/test.txt");
    EXPECT_EQ(size, 0u);

    FileUtils::DeleteFile(testFile);
    FileUtils::DeleteDir(TEST_ROOT);
    MMS_LOGI("GetFileSize001 end");
}

/**
 * @tc.name: CheckAvailDiskSpace001
 * @tc.desc: Test CheckAvailDiskSpace with various paths
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, CheckAvailDiskSpace001, TestSize.Level1)
{
    MMS_LOGI("CheckAvailDiskSpace001 begin");
    int32_t result = FileUtils::CheckAvailDiskSpace(MMS_SERVICE_BOX_PATH, 0);
    EXPECT_EQ(result, static_cast<int32_t>(MMSError::E_NO_DISK_SPACE));
    result = FileUtils::CheckAvailDiskSpace(MMS_SERVICE_BOX_PATH, 1024);
    EXPECT_EQ(result, static_cast<int32_t>(MMSError::E_OK));
    MMS_LOGI("CheckAvailDiskSpace001 end");
}

/**
 * @tc.name: CheckModelDownloadFile001
 * @tc.desc: Test CheckModelDownloadFile with various paths
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, CheckModelDownloadFile001, TestSize.Level1)
{
    MMS_LOGI("CheckModelDownloadFile001 begin");
    // Prepare a self-owned fixture under the test sandbox instead of depending
    // on the runtime-generated model_ota_config.json.
    const std::string testFile = TEST_ROOT + "check_download_file.zip";
    FileUtils::CreateDirectory(TEST_ROOT, 0750);
    CreateTestFile(testFile, "check model download file fixture");

    uint64_t size = 0;
    int32_t result = FileUtils::CheckModelDownloadFile(testFile, size);
    EXPECT_EQ(result, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_GT(size, 0u);
    result = FileUtils::CheckModelDownloadFile("/data/unknown/test.zip", size);
    EXPECT_EQ(result, static_cast<int32_t>(MMSError::E_MODEL_NOT_FOUND));

    FileUtils::DeleteFile(testFile);
    FileUtils::DeleteDir(TEST_ROOT);
    MMS_LOGI("CheckModelDownloadFile001 end");
}

/**
 * @tc.name: GetRequiredDiskSpace001
 * @tc.desc: Test GetRequiredDiskSpace with various paths
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, GetRequiredDiskSpace001, TestSize.Level1)
{
    MMS_LOGI("GetRequiredDiskSpace001 begin");
    uint64_t required = FileUtils::GetRequiredDiskSpace(MMS_SERVICE_BOX_PATH + "test.zip", 1024);
    EXPECT_GT(required, 0u);
    required = FileUtils::GetRequiredDiskSpace("/data/unknown/test.zip", 1024);
    EXPECT_GT(required, 0u);
    MMS_LOGI("GetRequiredDiskSpace001 end");
}

/**
 * @tc.name: NormalizePath001
 * @tc.desc: Test NormalizePath
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, NormalizePath001, TestSize.Level1)
{
    MMS_LOGI("NormalizePath001 begin");
    std::string result = FileUtils::NormalizePath(MMS_SERVICE_BOX_PATH + "./test/../models");
    EXPECT_EQ(result, "/data/service/el1/public/dcas_service/models");
    MMS_LOGI("NormalizePath001 end");
}

/**
 * @tc.name: PathToRealPath001
 * @tc.desc: Test PathToRealPath with various paths
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, PathToRealPath001, TestSize.Level1)
{
    MMS_LOGI("PathToRealPath001 begin");
    std::string realPath;
    bool result = FileUtils::PathToRealPath("", realPath);
    EXPECT_FALSE(result);
    result = FileUtils::PathToRealPath(MMS_SERVICE_BOX_PATH, realPath);
    EXPECT_TRUE(result);
    std::string longPath(2000, 'a');
    result = FileUtils::PathToRealPath(longPath, realPath);
    EXPECT_FALSE(result);
    MMS_LOGI("PathToRealPath001 end");
}

/**
 * @tc.name: VerifyPath001
 * @tc.desc: Test VerifyPath with various paths
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, VerifyPath001, TestSize.Level1)
{
    MMS_LOGI("VerifyPath001 begin");
    std::string result = FileUtils::VerifyPath("");
    EXPECT_EQ(result, "");
    result = FileUtils::VerifyPath(MMS_SERVICE_BOX_PATH);
    EXPECT_EQ(result, "/data/service/el1/public/dcas_service");
    result = FileUtils::VerifyPath("/data/unknown/path");
    EXPECT_EQ(result, "");
    MMS_LOGI("VerifyPath001 end");
}

/**
 * @tc.name: IsValidPath002
 * @tc.desc: Test IsValidPath with path traversal and special characters
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, IsValidPath003, TestSize.Level1)
{
    MMS_LOGI("IsValidPath003 begin");
    bool result = FileUtils::IsValidPath(MMS_SERVICE_BOX_PATH + "test*");
    EXPECT_FALSE(result);
    result = FileUtils::IsValidPath(MMS_SERVICE_BOX_PATH + "test" + '\0' + "file");
    EXPECT_FALSE(result);
    result = FileUtils::IsValidPath(MMS_SERVICE_BOX_PATH + "test//file");
    EXPECT_FALSE(result);
    result = FileUtils::IsValidPath(MMS_SERVICE_BOX_PATH + "test/.");
    EXPECT_FALSE(result);
    result = FileUtils::IsValidPath(MMS_SERVICE_BOX_PATH + "test/..");
    EXPECT_FALSE(result);
    MMS_LOGI("IsValidPath003 end");
}

/**
 * @tc.name: IsDirectoryRegularFile001
 * @tc.desc: IsDirectory returns false for a regular file.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, IsDirectoryRegularFile001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string file = TEST_ROOT + "isdir_regular.txt";
    CreateTestFile(file);
    EXPECT_FALSE(FileUtils::IsDirectory(file));
    FileUtils::DeleteFile(file);
}

/**
 * @tc.name: IsDirectoryNonExist001
 * @tc.desc: IsDirectory returns false when the path does not exist.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, IsDirectoryNonExist001, TestSize.Level1)
{
    EXPECT_FALSE(FileUtils::IsDirectory(TEST_ROOT + "isdir_absent"));
}

/**
 * @tc.name: CreateDirectoryWhitelistFail001
 * @tc.desc: CreateDirectory rejects a path outside the MMS sandbox whitelist.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, CreateDirectoryWhitelistFail001, TestSize.Level1)
{
    EXPECT_FALSE(FileUtils::CreateDirectory("/data/local/tmp/dcas_not_whitelisted", 0755));
}

/**
 * @tc.name: CreateDirectoryInvalidPath001
 * @tc.desc: CreateDirectory rejects a path containing an invalid character.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, CreateDirectoryInvalidPath001, TestSize.Level1)
{
    EXPECT_FALSE(FileUtils::CreateDirectory(MMS_SERVICE_BOX_PATH + "bad*name_dir", 0755));
}

/**
 * @tc.name: CreateDirectoryExistsDir001
 * @tc.desc: CreateDirectory returns true when the directory already exists.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, CreateDirectoryExistsDir001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string dir = TEST_ROOT + "already_dir";
    FileUtils::DeleteDir(dir);
    ASSERT_TRUE(FileUtils::CreateDirectory(dir, 0755));
    EXPECT_TRUE(FileUtils::CreateDirectory(dir, 0755));
    FileUtils::DeleteDir(dir);
}

/**
 * @tc.name: CreateDirectoryExistsFile001
 * @tc.desc: CreateDirectory returns false when the path exists but is a regular file.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, CreateDirectoryExistsFile001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string file = TEST_ROOT + "already_file";
    CreateTestFile(file);
    EXPECT_FALSE(FileUtils::CreateDirectory(file, 0755));
    FileUtils::DeleteFile(file);
}

/**
 * @tc.name: CopyFileInvalidSrc001
 * @tc.desc: CopyFile returns false when the source path does not exist.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, CopyFileInvalidSrc001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    EXPECT_FALSE(FileUtils::CopyFile(TEST_ROOT + "cp_absent_src", TEST_ROOT, "out.txt"));
}

/**
 * @tc.name: CopyFileInvalidName001
 * @tc.desc: CopyFile returns false when the destination file name is invalid.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, CopyFileInvalidName001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string src = TEST_ROOT + "cp_src_name.txt";
    CreateTestFile(src, "data");
    EXPECT_FALSE(FileUtils::CopyFile(src, TEST_ROOT, "../evil.txt"));
    FileUtils::DeleteFile(src);
}

/**
 * @tc.name: CopyFileDstOpenFail001
 * @tc.desc: CopyFile returns false when the destination cannot be opened (name occupied by a dir).
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, CopyFileDstOpenFail001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string src = TEST_ROOT + "cp_src_open.txt";
    std::string collide = TEST_ROOT + "cp_collide";
    CreateTestFile(src, "data");
    FileUtils::DeleteDir(collide);
    ASSERT_EQ(mkdir(collide.c_str(), 0755), 0);
    EXPECT_FALSE(FileUtils::CopyFile(src, TEST_ROOT, "cp_collide"));
    FileUtils::DeleteDir(collide);
    FileUtils::DeleteFile(src);
}

/**
 * @tc.name: DeleteFileWhitelistFail001
 * @tc.desc: DeleteFile rejects an existing file outside the whitelist.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, DeleteFileWhitelistFail001, TestSize.Level1)
{
    const std::string outside = "/data/local/tmp/dcas_outside_file.txt";
    { std::ofstream ofs(outside, std::ios::trunc); ofs << "x"; }
    ASSERT_TRUE(FileUtils::IsExistPath(outside));
    EXPECT_FALSE(FileUtils::DeleteFile(outside));
    std::remove(outside.c_str());
}

/**
 * @tc.name: DeleteFileDirectory001
 * @tc.desc: DeleteFile returns false when the path is a directory.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, DeleteFileDirectory001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string dir = TEST_ROOT + "delfile_dir";
    FileUtils::DeleteDir(dir);
    ASSERT_TRUE(FileUtils::CreateDirectory(dir, 0755));
    EXPECT_FALSE(FileUtils::DeleteFile(dir));
    FileUtils::DeleteDir(dir);
}

/**
 * @tc.name: DeleteDirRegularFile001
 * @tc.desc: DeleteDir returns false when the path is a regular file.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, DeleteDirRegularFile001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string file = TEST_ROOT + "deldir_file.txt";
    CreateTestFile(file);
    EXPECT_FALSE(FileUtils::DeleteDir(file));
    FileUtils::DeleteFile(file);
}

/**
 * @tc.name: GetParentPathInvalid001
 * @tc.desc: GetParentPath returns an empty string for an invalid path.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, GetParentPathInvalid001, TestSize.Level1)
{
    EXPECT_TRUE(FileUtils::GetParentPath(MMS_SERVICE_BOX_PATH + "bad*path").empty());
}

/**
 * @tc.name: ChmodInvalidPath001
 * @tc.desc: ChmodFileOrDir returns false when the path cannot be resolved.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, ChmodInvalidPath001, TestSize.Level1)
{
    EXPECT_FALSE(FileUtils::ChmodFileOrDir(TEST_ROOT + "chmod_absent", 0755));
}

/**
 * @tc.name: GetFileSizeInvalid001
 * @tc.desc: GetFileSize returns 0 when the path cannot be resolved.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, GetFileSizeInvalid001, TestSize.Level1)
{
    EXPECT_EQ(FileUtils::GetFileSize(TEST_ROOT + "size_absent"), static_cast<uint64_t>(0));
}

/**
 * @tc.name: GetFileSizeDirectory001
 * @tc.desc: GetFileSize returns 0 when the path is not a regular file.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, GetFileSizeDirectory001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string dir = TEST_ROOT + "size_dir";
    FileUtils::DeleteDir(dir);
    ASSERT_TRUE(FileUtils::CreateDirectory(dir, 0755));
    EXPECT_EQ(FileUtils::GetFileSize(dir), static_cast<uint64_t>(0));
    FileUtils::DeleteDir(dir);
}

/**
 * @tc.name: ChownInvalidPath001
 * @tc.desc: ChownFileOrDir returns false when the path cannot be resolved.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, ChownInvalidPath001, TestSize.Level1)
{
    EXPECT_FALSE(FileUtils::ChownFileOrDir(TEST_ROOT + "chown_absent", 0, 0));
}

/**
 * @tc.name: GetModelDirSizeInvalid001
 * @tc.desc: GetModelDirSize returns 0 when the path cannot be resolved.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, GetModelDirSizeInvalid001, TestSize.Level1)
{
    EXPECT_EQ(FileUtils::GetModelDirSize(TEST_ROOT + "dirsize_absent"), static_cast<uint64_t>(0));
}

/**
 * @tc.name: GetModelDirSizeRegularFile001
 * @tc.desc: GetModelDirSize returns 0 when the path is not a directory.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, GetModelDirSizeRegularFile001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string file = TEST_ROOT + "dirsize_file.txt";
    CreateTestFile(file);
    EXPECT_EQ(FileUtils::GetModelDirSize(file), static_cast<uint64_t>(0));
    FileUtils::DeleteFile(file);
}

/**
 * @tc.name: GetModelDirSizeMixedTree001
 * @tc.desc: GetModelDirSize counts only visible non-xml/json/tmp/zip regular files recursively.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, GetModelDirSizeMixedTree001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string root = TEST_ROOT + "dirsize_tree";
    FileUtils::DeleteDir(root);
    ASSERT_TRUE(FileUtils::CreateDirectory(root + "/sub", 0755));

    CreateTestFile(root + "/model.bin", "12345");        // counted: 5 bytes
    CreateTestFile(root + "/sub/nested.dat", "1234567"); // counted: 7 bytes
    CreateTestFile(root + "/.hidden", "abc");            // skipped: hidden file
    CreateTestFile(root + "/a.xml", "xml");              // skipped: .xml
    CreateTestFile(root + "/a.json", "json");            // skipped: .json
    CreateTestFile(root + "/a.tmp", "tmp");              // skipped: .tmp
    CreateTestFile(root + "/a.zip", "zip");              // skipped: .zip
    CreateTestFile(root + "/sub/nested.xml", "xml2");    // skipped: nested .xml
    ASSERT_EQ(symlink((root + "/model.bin").c_str(), (root + "/link.bin").c_str()), 0);
    ASSERT_EQ(symlink((root + "/sub").c_str(), (root + "/linkdir").c_str()), 0);

    // Only model.bin (5) + sub/nested.dat (7) are counted.
    EXPECT_EQ(FileUtils::GetModelDirSize(root), static_cast<uint64_t>(12));
    FileUtils::DeleteDir(root);
    EXPECT_FALSE(FileUtils::IsExistPath(root));
}

/**
 * @tc.name: GetModelDirSizeEmptyDir001
 * @tc.desc: GetModelDirSize returns 0 for an existing empty directory.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, GetModelDirSizeEmptyDir001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string dir = TEST_ROOT + "dirsize_empty";
    FileUtils::DeleteDir(dir);
    ASSERT_TRUE(FileUtils::CreateDirectory(dir, 0755));
    EXPECT_EQ(FileUtils::GetModelDirSize(dir), static_cast<uint64_t>(0));
    FileUtils::DeleteDir(dir);
}

/**
 * @tc.name: PathToRealPathTooLong001
 * @tc.desc: PathToRealPath rejects paths with length >= PATH_MAX and boundary length.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, PathToRealPathTooLong001, TestSize.Level1)
{
    std::string realPath;
    std::string tooLong(static_cast<size_t>(PATH_MAX), 'a');
    EXPECT_FALSE(FileUtils::PathToRealPath(tooLong, realPath));
    // Length PATH_MAX-1 passes the length check but realpath must fail.
    std::string boundary(static_cast<size_t>(PATH_MAX) - 1, 'a');
    EXPECT_FALSE(FileUtils::PathToRealPath(boundary, realPath));
}

/**
 * @tc.name: PathToRealPathNotExist001
 * @tc.desc: PathToRealPath fails for a non-existent path and leaves out-param untouched; succeeds for existing dir.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, PathToRealPathNotExist001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string realPath = "unchanged";
    EXPECT_FALSE(FileUtils::PathToRealPath(TEST_ROOT + "ptr_absent", realPath));
    EXPECT_EQ(realPath, "unchanged");

    EXPECT_TRUE(FileUtils::PathToRealPath(TEST_ROOT, realPath));
    EXPECT_EQ(realPath, FileUtils::ValidRealPath(TEST_ROOT));
    EXPECT_FALSE(realPath.empty());
}

/**
 * @tc.name: IsDirectorySymlink001
 * @tc.desc: IsDirectory follows a symlink pointing to a real directory and rejects broken targets.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, IsDirectorySymlink001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string dir = TEST_ROOT + "isdir_real";
    std::string link = TEST_ROOT + "isdir_link";
    FileUtils::DeleteDir(dir);
    // The link itself must be removed via unlink: DeleteFile resolves the realpath to the
    // target directory and refuses to delete it, and a leftover dangling link would make
    // the next symlink() fail with EEXIST.
    unlink(link.c_str());
    ASSERT_TRUE(FileUtils::CreateDirectory(dir, 0755));
    ASSERT_EQ(symlink(dir.c_str(), link.c_str()), 0);
    EXPECT_TRUE(FileUtils::IsDirectory(link));
    EXPECT_FALSE(FileUtils::IsDirectory(TEST_ROOT + "isdir_broken_link_target"));
    unlink(link.c_str());
    FileUtils::DeleteDir(dir);
}

/**
 * @tc.name: CopyFileSuccess001
 * @tc.desc: CopyFile copies binary content larger than one buffer and overwrites an existing destination.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, CopyFileSuccess001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string src = TEST_ROOT + "cp_ok_src.bin";
    std::string dstName = "cp_ok_dst.bin";
    std::string payload(64 * 1024, '\0');
    for (size_t i = 0; i < payload.size(); ++i) {
        payload[i] = static_cast<char>(i % 251);
    }
    {
        std::ofstream f(src, std::ios::binary);
        f << payload;
    }
    EXPECT_TRUE(FileUtils::CopyFile(src, TEST_ROOT, dstName));
    std::string dst = TEST_ROOT + dstName;
    std::ifstream in(dst, std::ios::binary);
    std::string got((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_EQ(got, payload);
    EXPECT_EQ(got.size(), payload.size());
    // Second copy hits the trunc path of the already-existing destination.
    EXPECT_TRUE(FileUtils::CopyFile(src, TEST_ROOT, dstName));
    std::ifstream in2(dst, std::ios::binary);
    std::string got2((std::istreambuf_iterator<char>(in2)), std::istreambuf_iterator<char>());
    EXPECT_EQ(got2, payload);
    FileUtils::DeleteFile(src);
    FileUtils::DeleteFile(dst);
}

/**
 * @tc.name: CopyFileInvalidDst001
 * @tc.desc: CopyFile returns false when the destination directory does not exist.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, CopyFileInvalidDst001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string src = TEST_ROOT + "cp_dst_src.txt";
    CreateTestFile(src, "data");
    EXPECT_FALSE(FileUtils::CopyFile(src, TEST_ROOT + "cp_absent_dst_dir", "out.txt"));
    FileUtils::DeleteFile(src);
}

/**
 * @tc.name: CheckAvailDiskSpaceInsufficient001
 * @tc.desc: CheckAvailDiskSpace fails when required size exceeds any real disk and returns OK for unresolvable parent.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, CheckAvailDiskSpaceInsufficient001, TestSize.Level1)
{
    const uint64_t hugeSize = 10ULL * 1024 * 1024 * 1024 * 1024; // 10TB
    int32_t result = FileUtils::CheckAvailDiskSpace(TEST_ROOT, hugeSize);
    EXPECT_EQ(result, static_cast<int32_t>(MMSError::E_NO_DISK_SPACE));
    // Non-whitelist path: GetParentPath is empty, download must not be blocked.
    result = FileUtils::CheckAvailDiskSpace("/data/unknown/x", 1024);
    EXPECT_EQ(result, static_cast<int32_t>(MMSError::E_OK));
}

/**
 * @tc.name: GetRequiredDiskSpaceTooLarge001
 * @tc.desc: GetRequiredDiskSpace rejects modelSize above the reserved limit and accepts exactly the limit.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, GetRequiredDiskSpaceTooLarge001, TestSize.Level1)
{
    const uint64_t reserved = 500ULL * 1024 * 1024; // 500M
    uint64_t required = FileUtils::GetRequiredDiskSpace(TEST_ROOT + "nonexistent.zip", reserved + 1);
    EXPECT_EQ(required, static_cast<uint64_t>(0));
    required = FileUtils::GetRequiredDiskSpace(TEST_ROOT + "nonexistent.zip", reserved);
    // Formula: modelSize * 2 + reservedSize - downloadedSize = 3 * reserved (nothing downloaded).
    EXPECT_EQ(required, reserved * 3);
}

/**
 * @tc.name: WeaklyCanonicalDotDot001
 * @tc.desc: WeaklyCanonical normalizes dot-dot components, including a non-existent tail.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, WeaklyCanonicalDotDot001, TestSize.Level1)
{
    std::string result = FileUtils::WeaklyCanonical(MMS_SERVICE_BOX_PATH + "fileUtils/../fileUtils");
    EXPECT_EQ(result, "/data/service/el1/public/dcas_service/fileUtils");
    result = FileUtils::WeaklyCanonical(MMS_SERVICE_BOX_PATH + "a/../b/../c");
    EXPECT_EQ(result, "/data/service/el1/public/dcas_service/c");
    result = FileUtils::WeaklyCanonical(MMS_SERVICE_BOX_PATH + "./sub/");
    // weakly_canonical keeps the trailing slash.
    EXPECT_EQ(result, "/data/service/el1/public/dcas_service/sub/");
}

/**
 * @tc.name: DeleteDirNonEmpty001
 * @tc.desc: DeleteDir removes a non-empty directory tree completely.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, DeleteDirNonEmpty001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string dir = TEST_ROOT + "deldir_nonempty";
    FileUtils::DeleteDir(dir);
    ASSERT_TRUE(FileUtils::CreateDirectory(dir, 0755));
    CreateTestFile(dir + "/inner.txt", "x");
    EXPECT_TRUE(FileUtils::DeleteDir(dir));
    EXPECT_FALSE(FileUtils::IsExistPath(dir));
}

/**
 * @tc.name: FileUtils_WeaklyCanonical_LongComponent_001
 * @tc.desc: WeaklyCanonical returns "" when path resolution fails with an error code
 *           (component longer than NAME_MAX produces a non-ENOENT error on status()).
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, FileUtils_WeaklyCanonical_LongComponent_001, TestSize.Level1)
{
    // A single component of 300 bytes exceeds NAME_MAX(255) but stays below PATH_MAX,
    // so fs::weakly_canonical reports ENAMETOOLONG via the error_code out-param.
    std::string result = FileUtils::WeaklyCanonical(MMS_SERVICE_BOX_PATH + std::string(300, 'a'));
    EXPECT_EQ(result, "");
}

/**
 * @tc.name: FileUtils_IsDirectory_FileVersusDir_001
 * @tc.desc: IsDirectory returns true for a real directory and false for an existing regular file.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, FileUtils_IsDirectory_FileVersusDir_001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string dir = TEST_ROOT + "isdir_pos";
    FileUtils::DeleteDir(dir);
    ASSERT_TRUE(FileUtils::CreateDirectory(dir, 0755));
    EXPECT_TRUE(FileUtils::IsDirectory(dir));

    std::string file = TEST_ROOT + "isdir_neg.txt";
    CreateTestFile(file, "x");
    EXPECT_FALSE(FileUtils::IsDirectory(file));

    FileUtils::DeleteFile(file);
    FileUtils::DeleteDir(dir);
}

/**
 * @tc.name: FileUtils_CreateDirectory_NestedNewPath_001
 * @tc.desc: CreateDirectory creates multiple missing levels at once and reports success.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, FileUtils_CreateDirectory_NestedNewPath_001, TestSize.Level1)
{
    std::string root = TEST_ROOT + "nest_root";
    std::string nested = root + "/nest_a/nest_b/nest_c";
    FileUtils::DeleteDir(root);
    ASSERT_TRUE(FileUtils::CreateDirectory(TEST_ROOT, 0755));
    EXPECT_TRUE(FileUtils::CreateDirectory(nested, 0755));
    EXPECT_TRUE(FileUtils::IsDirectory(nested));
    FileUtils::DeleteDir(root);
}

/**
 * @tc.name: FileUtils_CreateDirectory_FileBlocksPath_001
 * @tc.desc: CreateDirectory returns false when an intermediate component is a regular file
 *           (mkdir fails with ENOTDIR, errno != EEXIST).
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, FileUtils_CreateDirectory_FileBlocksPath_001, TestSize.Level1)
{
    ASSERT_TRUE(FileUtils::CreateDirectory(TEST_ROOT, 0755));
    std::string blocker = TEST_ROOT + "block_file";
    CreateTestFile(blocker, "x");
    EXPECT_FALSE(FileUtils::CreateDirectory(blocker + "/sub_dir", 0755));
    FileUtils::DeleteFile(blocker);
}

/**
 * @tc.name: FileUtils_CopyFile_DstOutsideWhitelist_001
 * @tc.desc: CopyFile returns false when the destination directory resolves but is outside
 *           the MMS sandbox whitelist.
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, FileUtils_CopyFile_DstOutsideWhitelist_001, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    std::string src = TEST_ROOT + "cp_outside_src.txt";
    CreateTestFile(src, "data");
    EXPECT_FALSE(FileUtils::CopyFile(src, "/system/etc", "cp_out_out.txt"));
    FileUtils::DeleteFile(src);
}

/**
 * @tc.name: FileUtils_DeleteFile_OutsideWhitelist_002
 * @tc.desc: DeleteFile rejects an existing path outside the whitelist (read-only location).
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, FileUtils_DeleteFile_OutsideWhitelist_002, TestSize.Level1)
{
    EXPECT_FALSE(FileUtils::DeleteFile("/system/etc"));
}

/**
 * @tc.name: FileUtils_CheckAvailDiskSpace_MaxRequired_001
 * @tc.desc: CheckAvailDiskSpace reports E_NO_DISK_SPACE when the required size can never be
 *           satisfied (the maximum uint64 value overflows any real available space).
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, FileUtils_CheckAvailDiskSpace_MaxRequired_001, TestSize.Level1)
{
    // TEST_ROOT resolves to a whitelisted parent and reaches the statvfs comparison branch;
    // UINT64_MAX is necessarily larger than the available space.
    int32_t result = FileUtils::CheckAvailDiskSpace(TEST_ROOT, UINT64_MAX);
    EXPECT_EQ(result, static_cast<int32_t>(MMSError::E_NO_DISK_SPACE));
}

/**
 * @tc.name: FileUtils_GetParentPath_InvalidCharPath_001
 * @tc.desc: GetParentPath returns "" when the normalized path fails IsValidPath (contains '*').
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, FileUtils_GetParentPath_InvalidCharPath_001, TestSize.Level1)
{
    // '*' sits in the last component with no '..' to cancel it: after weakly_canonical
    // normalization '*' survives, IsValidPath rejects it and "" is returned.
    EXPECT_TRUE(FileUtils::GetParentPath(MMS_SERVICE_BOX_PATH + "other_dir/su*b").empty());
}

/**
 * @tc.name: FileUtils_GetFileSize_InvalidCharPath_002
 * @tc.desc: GetFileSize returns 0 when the path fails IsValidPath (contains '*').
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, FileUtils_GetFileSize_InvalidCharPath_002, TestSize.Level1)
{
    EXPECT_EQ(FileUtils::GetFileSize(MMS_SERVICE_BOX_PATH + "bad*size.bin"), static_cast<uint64_t>(0));
}

/**
 * @tc.name: FileUtils_GetModelDirSize_InvalidCharPath_001
 * @tc.desc: GetModelDirSize returns 0 when the path fails IsValidPath (contains '*').
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, FileUtils_GetModelDirSize_InvalidCharPath_001, TestSize.Level1)
{
    EXPECT_EQ(FileUtils::GetModelDirSize(MMS_SERVICE_BOX_PATH + "dir*bad"), static_cast<uint64_t>(0));
}

/**
 * @tc.name: FileUtils_CheckAvailDiskSpace_StatvfsFails_001
 * @tc.desc: CheckAvailDiskSpace returns E_NO_DISK_SPACE when statvfs on the (non-existent) parent
 *           dir fails (line 371 true branch).
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, FileUtils_CheckAvailDiskSpace_StatvfsFails_001, TestSize.Level1)
{
    // Parent component does not exist, so statvfs() fails with ENOENT.
    std::string path = MMS_SERVICE_BOX_PATH + "no_such_parent_xyz/model.bin";
    int32_t result = FileUtils::CheckAvailDiskSpace(path, 1024);
    EXPECT_EQ(result, static_cast<int32_t>(MMSError::E_NO_DISK_SPACE));
}

/**
 * @tc.name: FileUtils_ChownFileOrDir_Success_001
 * @tc.desc: ChownFileOrDir returns true when chown to the file's current uid/gid succeeds
 *           (line 497 true branch).
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, FileUtils_ChownFileOrDir_Success_001, TestSize.Level1)
{
    ASSERT_TRUE(FileUtils::CreateDirectory(TEST_ROOT, 0755));
    std::string filePath = TEST_ROOT + "chown_success.bin";
    {
        std::ofstream out(filePath);
        ASSERT_TRUE(out.is_open());
        out << "x";
    }
    // chown to the current owner/group is a no-op that succeeds for the owner.
    EXPECT_TRUE(FileUtils::ChownFileOrDir(filePath, getuid(), getgid()));
    FileUtils::DeleteFile(filePath);
}

// ==================== round3 branch-coverage additions ====================

/**
 * @tc.name: VerifyPath_EmptyAndMissing_300
 * @tc.desc: an empty path and a nonexistent path both resolve to an empty string
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, VerifyPath_EmptyAndMissing_300, TestSize.Level1)
{
    EXPECT_EQ(FileUtils::VerifyPath(""), "");
    EXPECT_EQ(FileUtils::VerifyPath("/no/such/round3/path"), "");
}

/**
 * @tc.name: IsExistPath_EmptyAndExisting_301
 * @tc.desc: an empty/nonexistent path is false; an existing directory is true
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, IsExistPath_EmptyAndExisting_301, TestSize.Level1)
{
    EXPECT_FALSE(FileUtils::IsExistPath(""));
    EXPECT_FALSE(FileUtils::IsExistPath("/no/such/round3/path"));
    EXPECT_TRUE(FileUtils::IsExistPath("/tmp"));
}

/**
 * @tc.name: WeaklyCanonical_EmptyAndExisting_302
 * @tc.desc: an empty path yields empty; an existing directory yields a non-empty canonical path
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, WeaklyCanonical_EmptyAndExisting_302, TestSize.Level1)
{
    EXPECT_EQ(FileUtils::WeaklyCanonical(""), "");
    EXPECT_FALSE(FileUtils::WeaklyCanonical("/tmp").empty());
}

/**
 * @tc.name: ValidRealPath_InvalidInputs_303
 * @tc.desc: empty, null-embedded and nonexistent paths all resolve to empty
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, ValidRealPath_InvalidInputs_303, TestSize.Level1)
{
    EXPECT_EQ(FileUtils::ValidRealPath(""), "");
    std::string withNull("abc");
    withNull.push_back('\0');
    withNull += "def";
    EXPECT_EQ(FileUtils::ValidRealPath(withNull), "");
    EXPECT_EQ(FileUtils::ValidRealPath("/no/such/round3/path"), "");
}

/**
 * @tc.name: ValidRealPath_ExistingDir_304
 * @tc.desc: an existing directory resolves to a non-empty real path
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, ValidRealPath_ExistingDir_304, TestSize.Level1)
{
    EXPECT_FALSE(FileUtils::ValidRealPath("/tmp").empty());
}

/**
 * @tc.name: IsValidPath_RejectTraversalAndWildcard_305
 * @tc.desc: traversal, wildcard and double-slash inputs are all rejected
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, IsValidPath_RejectTraversalAndWildcard_305, TestSize.Level1)
{
    EXPECT_FALSE(FileUtils::IsValidPath(MMS_SERVICE_BOX_PATH + "a/../b"));
    EXPECT_FALSE(FileUtils::IsValidPath(MMS_SERVICE_BOX_PATH + "a*b"));
    EXPECT_FALSE(FileUtils::IsValidPath(MMS_SERVICE_BOX_PATH + "a//b"));
}

/**
 * @tc.name: IsValidPath_RejectTrailingDotSegments_306
 * @tc.desc: paths ending with "/." or "/.." are rejected
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, IsValidPath_RejectTrailingDotSegments_306, TestSize.Level1)
{
    EXPECT_FALSE(FileUtils::IsValidPath(MMS_SERVICE_BOX_PATH + "sub/."));
    EXPECT_FALSE(FileUtils::IsValidPath(MMS_SERVICE_BOX_PATH + "sub/.."));
}

/**
 * @tc.name: IsValidPath_OutsideWhitelist_307
 * @tc.desc: a path outside the whitelist is rejected
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, IsValidPath_OutsideWhitelist_307, TestSize.Level1)
{
    EXPECT_FALSE(FileUtils::IsValidPath("/system/lib64"));
}

/**
 * @tc.name: IsDirectory_MissingAndFileAndDir_308
 * @tc.desc: missing path -> false, regular file -> false, directory -> true
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, IsDirectory_MissingAndFileAndDir_308, TestSize.Level1)
{
    EXPECT_FALSE(FileUtils::IsDirectory("/no/such/round3/dir"));
    std::string filePath = "/tmp/round3_file_util_isdir.txt";
    {
        std::ofstream out(filePath, std::ios::trunc);
        out << "x";
    }
    EXPECT_FALSE(FileUtils::IsDirectory(filePath));
    EXPECT_TRUE(FileUtils::IsDirectory("/tmp"));
    FileUtils::DeleteFile(filePath);
}

/**
 * @tc.name: GetParentPath_InvalidPath_309
 * @tc.desc: an empty/invalid path yields an empty parent path
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, GetParentPath_InvalidPath_309, TestSize.Level1)
{
    EXPECT_EQ(FileUtils::GetParentPath(""), "");
}

/**
 * @tc.name: GetRequiredDiskSpace_DownloadedTooLarge_501
 * @tc.desc: an oversized already-downloaded file makes the required space estimation fail (line 337 true)
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, GetRequiredDiskSpace_DownloadedTooLarge_501, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    const std::string path = TEST_ROOT + "r5_oversized.zip";
    FileUtils::DeleteFile(path);
    {
        // Sparse file: logical size is 600MB without allocating the blocks.
        std::ofstream ofs(path, std::ios::out | std::ios::binary | std::ios::trunc);
        ofs.seekp(static_cast<std::streamoff>(600) * 1024 * 1024);
        ofs.put('\0');
    }
    ASSERT_TRUE(FileUtils::IsExistPath(path));
    EXPECT_EQ(FileUtils::GetRequiredDiskSpace(path, 1), static_cast<uint64_t>(0));
    FileUtils::DeleteFile(path);
}

/**
 * @tc.name: CopyFile_SourceSocketOpenFail_601
 * @tc.desc: a unix socket resolves via realpath but cannot be opened as a stream (line 239 true)
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, CopyFile_SourceSocketOpenFail_601, TestSize.Level1)
{
    FileUtils::CreateDirectory(TEST_ROOT, 0755);
    const std::string srcPath = TEST_ROOT + "r7_source.sock";
    // Recreate the socket entry from scratch.
    unlink(srcPath.c_str());
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    ASSERT_GE(fd, 0);
    sockaddr_un addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    ASSERT_LT(static_cast<int>(srcPath.size()), static_cast<int>(sizeof(addr.sun_path)));
    std::strncpy(addr.sun_path, srcPath.c_str(), sizeof(addr.sun_path) - 1);
    ASSERT_EQ(bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)), 0);
    // A bound but non-listening AF_UNIX socket cannot be opened with open(2),
    // so the std::ifstream open in CopyFile fails while realpath still succeeds.
    bool result = FileUtils::CopyFile(srcPath, TEST_ROOT, "r7_copy_dst.txt");
    EXPECT_FALSE(result);
    close(fd);
    unlink(srcPath.c_str());
    FileUtils::DeleteFile(TEST_ROOT + "r7_copy_dst.txt");
}

}  // namespace ModelManagerService
}  // namespace OHOS