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
#include <filesystem>
#include <fstream>
#include <vector>
#include <string>

#include "mms_error_code.h"
#include "mms_logger.h"
#include "mms_sha256_hasher.h"
#include "file_utils.h"

using namespace testing::ext;
using namespace std::filesystem;

namespace OHOS {
namespace ModelManagerService {

class MmsSha256HasherTest : public testing::Test {
public:
    MmsSha256HasherTest() = default;
    ~MmsSha256HasherTest() override = default;

    static void SetUpTestCase()
    {
        tempDir_ = temp_directory_path();
    }

    static void TearDownTestCase()
    {}

    void SetUp() override
    {
        testFilePath_ = tempDir_ / "mms_sha256_hasher_test.txt";
    }

    void TearDown() override
    {
        if (exists(testFilePath_)) {
            remove(testFilePath_);
        }
    }

protected:
    static path tempDir_;
    static path testFilePath_;

    void WriteTestDataToTempFile(const std::string &data)
    {
        std::ofstream file(testFilePath_, std::ios::binary);
        EXPECT_TRUE(file.is_open());

        file.write(data.data(), data.size());

        EXPECT_FALSE(file.fail());

        EXPECT_EQ(file.tellp(), static_cast<std::streamoff>(data.size())) <<
            "Incomplete write: expected " << data.size() <<
            " bytes, wrote " << file.tellp();

        file.close();
    }

    std::string GetHashFromFilePath(const std::string &filePath)
    {
        std::string hashOut;
        int32_t ret = MmsSha256FileHasher::Calculate(filePath, hashOut);
        EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK)) << "SHA256 calculation failed with error code: " << ret;
        return hashOut;
    }
};

path MmsSha256HasherTest::tempDir_;
path MmsSha256HasherTest::testFilePath_;

/**
 * @tc.name: Sha256Hasher001
 * @tc.desc: Test for empty string input.
 * @tc.type: FUNC
 * @tc.require: SHA256 hash of empty string should match RFC 6234 standard.
 */
HWTEST_F(MmsSha256HasherTest, Sha256Hasher001, TestSize.Level1)
{
    WriteTestDataToTempFile("");

    std::string hashOut = GetHashFromFilePath(testFilePath_.string());
    EXPECT_EQ(hashOut, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
}

/**
 * @tc.name: Sha256Hasher002
 * @tc.desc: Test for "abc" input.
 * @tc.type: FUNC
 * @tc.require: SHA256 hash of data should match RFC 6234 test case 1.
 */
HWTEST_F(MmsSha256HasherTest, Sha256Hasher002, TestSize.Level1)
{
    const std::string data{"abc"};
    WriteTestDataToTempFile(data);

    std::string hashOut = GetHashFromFilePath(testFilePath_.string());
    EXPECT_EQ(hashOut, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

/**
 * @tc.name: Sha256Hasher003
 * @tc.desc: Test for "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq" input.
 * @tc.type: FUNC
 * @tc.require: SHA256 hash of data should match RFC 6234 test case 2.
 */
HWTEST_F(MmsSha256HasherTest, Sha256Hasher003, TestSize.Level1)
{
    const std::string data{"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"};
    WriteTestDataToTempFile(data);

    std::string hashOut = GetHashFromFilePath(testFilePath_.string());
    EXPECT_EQ(hashOut, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
}

/**
 * @tc.name: Sha256Hasher004
 * @tc.desc: Test for "The quick brown fox jumps over the lazy dog" input.
 * @tc.type: FUNC
 * @tc.require: SHA256 hash of the standard text "The quick brown fox jumps over the lazy dog"
 */
HWTEST_F(MmsSha256HasherTest, Sha256Hasher004, TestSize.Level1)
{
    const std::string data = "The quick brown fox jumps over the lazy dog";
    WriteTestDataToTempFile(data);

    std::string hashOut = GetHashFromFilePath(testFilePath_.string());
    EXPECT_EQ(hashOut, "d7a8fbb307d7809469ca9abcb0082e4f8d5651e46d3cdb762d02d0bf37c9e592");
}

/**
 * @tc.name: Sha256Hasher005
 * @tc.desc: Test for 1 million repetitions of "a".
 * @tc.type: FUNC
 * @tc.require: SHA256 hash of 1,000,000 'a' characters should match RFC 6234 test case 3.
 */
HWTEST_F(MmsSha256HasherTest, Sha256Hasher005, TestSize.Level1)
{
    const std::string data(1000000, 'a');
    WriteTestDataToTempFile(data);

    std::string hashOut = GetHashFromFilePath(testFilePath_.string());
    EXPECT_EQ(hashOut, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

/**
 * @tc.name: Sha256Hasher006
 * @tc.desc: Test for "0123456701234567012345670123456701234567012345670123456701234567" repeat 10 times input.
 * @tc.type: FUNC
 * @tc.require: SHA256 hash of data should match RFC 6234 test case 4.
 */
HWTEST_F(MmsSha256HasherTest, Sha256Hasher006, TestSize.Level1)
{
    const std::string pattern = "0123456701234567012345670123456701234567012345670123456701234567";
    std::string data;
    const int repeatCount = 10;
    data.reserve(repeatCount * pattern.size());

    for (int i = 0; i < repeatCount; ++i) {
        data.append(pattern);
    }

    WriteTestDataToTempFile(data);

    std::string hashOut = GetHashFromFilePath(testFilePath_.string());
    EXPECT_EQ(hashOut, "594847328451bdfa85056225462cc1d867d877fb388df0ce35f25ab5562bfbb5");
}

HWTEST_F(MmsSha256HasherTest, Sha256Hasher007, TestSize.Level1)
{
    std::string nonexistentPath = (tempDir_ / "nonexistent_dir_for_test" / "file.txt").string();
    if (exists(nonexistentPath)) {
        remove(nonexistentPath);
    }
    std::string hashOut;
    int32_t ret = MmsSha256FileHasher::Calculate(nonexistentPath, hashOut);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_INVALID_FILE_PATH));
}

HWTEST_F(MmsSha256HasherTest, Sha256Hasher008, TestSize.Level1)
{
    WriteTestDataToTempFile("test data for buffer test");
    std::string hashOut;
    int32_t ret = MmsSha256FileHasher::Calculate(testFilePath_.string(), hashOut);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(hashOut, "7cb3bd12b10b7ddc558d7a23e5924786479b7cfe1caec8f296669b4c333bb7f7");
}

HWTEST_F(MmsSha256HasherTest, Sha256Hasher009, TestSize.Level1)
{
    std::string data(5000, 'x');
    WriteTestDataToTempFile(data);
    std::string hashOut;
    int32_t ret = MmsSha256FileHasher::Calculate(testFilePath_.string(), hashOut);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(hashOut, "c59d3c0480cc2d71d8f646e735e92da65450311eec46e81a5db8c7e6e8a92054");
}

HWTEST_F(MmsSha256HasherTest, Sha256Hasher010, TestSize.Level1)
{
    WriteTestDataToTempFile("a");
    std::string hashOut;
    int32_t ret = MmsSha256FileHasher::Calculate(testFilePath_.string(), hashOut);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(hashOut, "ca978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb");
}
/**
 * @tc.name: Sha256Hasher011
 * @tc.desc: File size is an exact multiple of the 4096-byte read buffer, so the loop consumes
 *           all data and the trailing "remaining > 0" branch is skipped (remaining == 0).
 * @tc.type: FUNC
 */
HWTEST_F(MmsSha256HasherTest, Sha256Hasher011, TestSize.Level1)
{
    const std::string data(4096, 'a');
    WriteTestDataToTempFile(data);

    std::string hashOut;
    int32_t ret = MmsSha256FileHasher::Calculate(testFilePath_.string(), hashOut);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(hashOut, "c93eee2d0db02f10acc7460d9576e122dcf8cd53c4bf8dfcae1b3e74ebcfff5a");
}

/**
 * @tc.name: Sha256Hasher012
 * @tc.desc: A valid directory path passes ValidRealPath; std::ifstream opens the directory
 *           successfully and reads zero bytes, so Calculate hashes an empty stream and
 *           returns E_OK with a 64-char digest (read-failure badbit is not set).
 * @tc.type: FUNC
 */
HWTEST_F(MmsSha256HasherTest, Sha256Hasher012, TestSize.Level1)
{
    // The temp directory always exists in this fixture. open(2) on a directory succeeds and
    // ifstream::read fails without badbit, so the implementation reports E_OK for empty input.
    ASSERT_TRUE(is_directory(tempDir_));
    std::string hashOut = "not_cleared";
    int32_t ret = MmsSha256FileHasher::Calculate(tempDir_.string(), hashOut);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(hashOut.size(), 64u); // SHA256 of zero bytes (empty stream)
}

/**
 * @tc.name: Sha256Hasher013
 * @tc.desc: A file of exactly 2*4096 bytes consumes two full buffer reads and skips the
 *           trailing partial-update branch (remaining == 0 direction on a multi-read file).
 * @tc.type: FUNC
 */
HWTEST_F(MmsSha256HasherTest, Sha256Hasher013, TestSize.Level1)
{
    const std::string data(2 * 4096, 'b');
    WriteTestDataToTempFile(data);

    std::string hashOut;
    int32_t ret = MmsSha256FileHasher::Calculate(testFilePath_.string(), hashOut);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(hashOut.size(), 64u);
    EXPECT_EQ(hashOut, "b62fe49961def859a2ffd6c227d89267409abeab00179eecdef9711d5798bd5f");
}
}  // namespace ModelManagerService
}  // namespace OHOS
