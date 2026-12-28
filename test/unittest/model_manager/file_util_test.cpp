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
#include <fstream>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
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

#ifndef OHOS_ARCH_LITE
/**
 * @tc.name: GetRequiredDiskSpace002
 * @tc.desc: Test GetRequiredDiskSpace keeps the fixed rule of the standard system
 * @tc.type: FUNC
 */
HWTEST_F(FileUtilTest, GetRequiredDiskSpace002, TestSize.Level1)
{
    MMS_LOGI("GetRequiredDiskSpace002 begin");
    // The rule of the standard system does not depend on the content of the
    // package: twice the model size limit plus a reserve of 500 MB, minus the
    // part of the package that is already on disk. (The small system derives
    // the need from the content instead, see mms_zip_extractor_test.cpp.)
    ASSERT_TRUE(FileUtils::CreateDirectory(TEST_ROOT, 0750)) << "precondition: test directory";
    const std::string testFile = TEST_ROOT + "required_disk_space_002.zip";
    const uint64_t fileSize = 100;
    CreateTestFile(testFile, std::string(fileSize, 'a'));
    const uint64_t reserve = 500ULL * 1024 * 1024;
    const uint64_t modelSize = 1024;
    EXPECT_EQ(FileUtils::GetRequiredDiskSpace(testFile, modelSize), 2 * modelSize + reserve - fileSize);
    EXPECT_EQ(FileUtils::GetRequiredDiskSpace(TEST_ROOT + "missing_002.zip", modelSize), 2 * modelSize + reserve);
    // The largest model size the rule accepts, and one above it: the need of
    // the latter cannot be computed without overflow, so it is refused.
    EXPECT_EQ(FileUtils::GetRequiredDiskSpace(TEST_ROOT + "missing_002.zip", reserve), 3 * reserve);
    EXPECT_EQ(FileUtils::GetRequiredDiskSpace(testFile, reserve + 1), 0u);
    FileUtils::DeleteFile(testFile);
    FileUtils::DeleteDir(TEST_ROOT);
    MMS_LOGI("GetRequiredDiskSpace002 end");
}
#endif  // !OHOS_ARCH_LITE

}  // namespace ModelManagerService
}  // namespace OHOS