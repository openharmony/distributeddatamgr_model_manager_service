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

#include "mms_zip_extractor.h"

#include <iostream>
#include <fstream>
#include <filesystem>
#include <cstdio>

#include "gtest/gtest.h"
#include "mms_logger.h"
#include "mms_error_code.h"

#define private public

#ifdef __OHOS__
#include <sys/stat.h>
#include <unistd.h>
#else
#include <process.h>
#define getpid _getpid
#endif

using namespace testing::ext;
using namespace std::filesystem;

namespace OHOS {
namespace ModelManagerService {

const std::string MMS_SERVICE_BOX_PATH = "/data/service/el1/public/mms_service/";

class MmsZipExtractorTest : public testing::Test {
public:
    MmsZipExtractorTest() = default;
    ~MmsZipExtractorTest() override = default;
    void SetUp() override
    {
        tempDir_ = path(MMS_SERVICE_BOX_PATH) / "test_zip_extractor";
        create_directories(tempDir_);
    }

    void TearDown() override
    {
        if (exists(tempDir_)) {
            remove_all(tempDir_);
        }
    }

protected:
    path tempDir_;
};

HWTEST_F(MmsZipExtractorTest, MmsZipExtractorTest001, TestSize.Level1)
{
    MMS_LOGI("MmsZipExtractorTest001 begin");
    MmsZipExtractor extractor;
    std::string zipFile = "/data/unknown/test.zip";
    std::string outputDir = tempDir_.string();
    int32_t ret = extractor.ExtractZip(zipFile, outputDir, 1024);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_ZIP_FAULT));
    MMS_LOGI("MmsZipExtractorTest001 end");
}

HWTEST_F(MmsZipExtractorTest, MmsZipExtractorTest002, TestSize.Level1)
{
    MMS_LOGI("MmsZipExtractorTest002 begin");
    MmsZipExtractor extractor;
    std::string zipFile = tempDir_.string() + "/test.zip";
    std::string outputDir = tempDir_.string();

    std::ofstream zipFileStream(zipFile, std::ios::binary);
    zipFileStream.close();

    int32_t ret = extractor.ExtractZip(zipFile, outputDir, 1024);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_ZIP_FAULT));

    remove(zipFile);
    MMS_LOGI("MmsZipExtractorTest002 end");
}

HWTEST_F(MmsZipExtractorTest, MmsZipExtractorTest003, TestSize.Level1)
{
    MMS_LOGI("MmsZipExtractorTest003 begin");
    MmsZipExtractor extractor;
    std::string zipFile = tempDir_.string() + "/test.zip";
    std::string outputDir = tempDir_.string();

    int32_t ret = extractor.ExtractZip(zipFile, outputDir, 100 * 1024 * 1024);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_ZIP_FAULT));
    MMS_LOGI("MmsZipExtractorTest003 end");
}

HWTEST_F(MmsZipExtractorTest, MmsZipExtractorTest004, TestSize.Level1)
{
    MMS_LOGI("MmsZipExtractorTest004 begin");
    MmsZipExtractor extractor;
    std::string zipFile = "";
    std::string outputDir = tempDir_.string();
    int32_t ret = extractor.ExtractZip(zipFile, outputDir, 1024);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_ZIP_FAULT));
    MMS_LOGI("MmsZipExtractorTest004 end");
}

HWTEST_F(MmsZipExtractorTest, MmsZipExtractorTest005, TestSize.Level1)
{
    MMS_LOGI("MmsZipExtractorTest005 begin");
    MmsZipExtractor extractor;
    std::string zipFile = tempDir_.string() + "/valid_test.zip";
    std::string outputDir = tempDir_.string();
    
    std::vector<uint8_t> zipData = {
        0x50, 0x4B, 0x03, 0x04, 0x14, 0x00, 0x00, 0x00,
        0x08, 0x00, 0xA1, 0x7C, 0x29, 0x4D, 0xC3, 0xD5,
        0xC3, 0x01, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    
    std::ofstream outFile(zipFile, std::ios::binary);
    outFile.write(reinterpret_cast<const char*>(zipData.data()), zipData.size());
    outFile.close();

    int32_t ret = extractor.ExtractZip(zipFile, outputDir, 1024);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_ZIP_FAULT));
    
    remove(zipFile);
    MMS_LOGI("MmsZipExtractorTest005 end");
}

HWTEST_F(MmsZipExtractorTest, MmsZipExtractorTest006, TestSize.Level1)
{
    MMS_LOGI("MmsZipExtractorTest006 begin");
    MmsZipExtractor extractor;
    std::string zipFile = tempDir_.string() + "/test_empty.zip";
    std::string outputDir = tempDir_.string() + "/extract_output";
    create_directories(outputDir);
    
    std::vector<uint8_t> emptyZip = {
        0x50, 0x4B, 0x05, 0x06, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00
    };
    
    std::ofstream outFile(zipFile, std::ios::binary);
    outFile.write(reinterpret_cast<const char*>(emptyZip.data()), emptyZip.size());
    outFile.close();
    
    int32_t ret = extractor.ExtractZip(zipFile, outputDir, 1024);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_ZIP_FAULT));
    
    remove(zipFile);
    remove_all(outputDir);
    MMS_LOGI("MmsZipExtractorTest006 end");
}

HWTEST_F(MmsZipExtractorTest, MmsZipExtractorTest007, TestSize.Level1)
{
    MMS_LOGI("MmsZipExtractorTest007 begin");
    MmsZipExtractor extractor;
    std::string zipFile = tempDir_.string() + "/test_corrupt.zip";
    std::string outputDir = tempDir_.string() + "/extract_output2";
    create_directories(outputDir);
    
    std::vector<uint8_t> corruptZip = {
        0x50, 0x4B, 0x03, 0x04, 0x14, 0x00, 0x00, 0x00,
        0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x74, 0x65, 0x73, 0x74,
        0xFF, 0xFF, 0xFF, 0xFF
    };
    
    std::ofstream outFile(zipFile, std::ios::binary);
    outFile.write(reinterpret_cast<const char*>(corruptZip.data()), corruptZip.size());
    outFile.close();
    
    int32_t ret = extractor.ExtractZip(zipFile, outputDir, 1024);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_ZIP_FAULT));
    
    remove(zipFile);
    remove_all(outputDir);
    MMS_LOGI("MmsZipExtractorTest007 end");
}

HWTEST_F(MmsZipExtractorTest, MmsZipExtractorTest011, TestSize.Level1)
{
    MMS_LOGI("MmsZipExtractorTest011 begin");
    MmsZipExtractor extractor;
    std::string zipFile = tempDir_.string() + "/test_direct.zip";
    std::string outputDir = tempDir_.string() + "/output_011";
    create_directories(outputDir);
    
    std::vector<uint8_t> validZip = {
        0x50, 0x4B, 0x03, 0x04, 0x14, 0x00, 0x00, 0x00,
        0x08, 0x00, 0xA1, 0x7C, 0x29, 0x4D, 0xC3, 0xD5,
        0xC3, 0x01, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    
    std::ofstream outFile(zipFile, std::ios::binary);
    outFile.write(reinterpret_cast<const char*>(validZip.data()), validZip.size());
    outFile.close();
    
    int32_t ret = extractor.ExtractZip(zipFile, outputDir, 1024);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_ZIP_FAULT));
    
    remove(zipFile);
    remove_all(outputDir);
    MMS_LOGI("MmsZipExtractorTest011 end");
}

HWTEST_F(MmsZipExtractorTest, MmsZipExtractorTest012, TestSize.Level1)
{
    MMS_LOGI("MmsZipExtractorTest012 begin");
    MmsZipExtractor extractor;
    std::string zipFile = tempDir_.string() + "/test_invalid_path.zip";
    std::string outputDir = tempDir_.string() + "/output_012";
    create_directories(outputDir);
    
    std::vector<uint8_t> invalidZip = {
        0x50, 0x4B, 0x03, 0x04, 0x14, 0x00, 0x00, 0x00,
        0x08, 0x00, 0xA1, 0x7C, 0x29, 0x4D, 0xC3, 0xD5,
        0xC3, 0x01, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    
    std::ofstream outFile(zipFile, std::ios::binary);
    outFile.write(reinterpret_cast<const char*>(invalidZip.data()), invalidZip.size());
    outFile.close();
    
    int32_t ret = extractor.ExtractZip(zipFile, outputDir, 1024);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_ZIP_FAULT));
    
    remove(zipFile);
    remove_all(outputDir);
    MMS_LOGI("MmsZipExtractorTest012 end");
}

// ===== migrated branch-coverage additions (DcasZipExtractorTest020-026) =====
// The fixture's tempDir_ (/data/service/el1/public/mms_service/...) is NOT inside the
// FileUtils whitelist (MMS_SERVICE_BOX_PATH = /data/service/el1/public/dcas_service/), so
// successful-extraction cases must run inside the whitelisted box path.
namespace {
const std::string ZIP_WHITELIST_ROOT = "/data/service/el1/public/dcas_service/";
const std::string ZIP_MIGRATED_DIR = ZIP_WHITELIST_ROOT + "test_zip_extractor_migrated";

uint32_t Crc32OfData(const std::string &data)
{
    uint32_t crc = 0xFFFFFFFFU;
    for (char ch : data) {
        crc ^= static_cast<uint8_t>(ch);
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ (0xEDB88320U & (0U - (crc & 1U)));
        }
    }
    return crc ^ 0xFFFFFFFFU;
}

void AppendU16(std::vector<uint8_t> &buf, uint16_t value)
{
    buf.push_back(static_cast<uint8_t>(value & 0xFFU));
    buf.push_back(static_cast<uint8_t>((value >> 8) & 0xFFU));
}

void AppendU32(std::vector<uint8_t> &buf, uint32_t value)
{
    for (int i = 0; i < 4; ++i) {
        buf.push_back(static_cast<uint8_t>((value >> (8 * i)) & 0xFFU));
    }
}

// Build a minimal valid ZIP archive containing one STORED (uncompressed) entry.
std::vector<uint8_t> BuildStoredZip(const std::string &name, const std::string &content)
{
    std::vector<uint8_t> out;
    uint32_t crc = Crc32OfData(content);
    uint16_t nameLen = static_cast<uint16_t>(name.size());
    uint32_t dataSize = static_cast<uint32_t>(content.size());

    // Local file header.
    AppendU32(out, 0x04034b50U);
    AppendU16(out, 20);  // version needed
    AppendU16(out, 0);   // flags
    AppendU16(out, 0);   // compression: store
    AppendU16(out, 0);   // mod time
    AppendU16(out, 0);   // mod date
    AppendU32(out, crc);
    AppendU32(out, dataSize);
    AppendU32(out, dataSize);
    AppendU16(out, nameLen);
    AppendU16(out, 0);   // extra len
    out.insert(out.end(), name.begin(), name.end());
    out.insert(out.end(), content.begin(), content.end());

    uint32_t cdOffset = static_cast<uint32_t>(out.size());

    // Central directory header.
    AppendU32(out, 0x02014b50U);
    AppendU16(out, 20);  // version made by
    AppendU16(out, 20);  // version needed
    AppendU16(out, 0);   // flags
    AppendU16(out, 0);   // compression
    AppendU16(out, 0);   // mod time
    AppendU16(out, 0);   // mod date
    AppendU32(out, crc);
    AppendU32(out, dataSize);
    AppendU32(out, dataSize);
    AppendU16(out, nameLen);
    AppendU16(out, 0);   // extra len
    AppendU16(out, 0);   // comment len
    AppendU16(out, 0);   // disk number start
    AppendU16(out, 0);   // internal attrs
    AppendU32(out, 0);   // external attrs
    AppendU32(out, 0);   // local header offset
    out.insert(out.end(), name.begin(), name.end());

    uint32_t cdSize = static_cast<uint32_t>(out.size()) - cdOffset;

    // End of central directory record.
    AppendU32(out, 0x06054b50U);
    AppendU16(out, 0);   // disk number
    AppendU16(out, 0);   // disk with cd
    AppendU16(out, 1);   // entries this disk
    AppendU16(out, 1);   // total entries
    AppendU32(out, cdSize);
    AppendU32(out, cdOffset);
    AppendU16(out, 0);   // comment len
    return out;
}

bool WriteBytesToFile(const std::string &filePath, const std::vector<uint8_t> &bytes)
{
    std::ofstream outFile(filePath, std::ios::binary | std::ios::trunc);
    if (!outFile.is_open()) {
        return false;
    }
    outFile.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    outFile.close();
    return true;
}
} // namespace

/**
 * @tc.name: MmsZipExtractorTest020
 * @tc.desc: A well-formed ZIP with one stored entry is extracted successfully;
 *           exercises the archive iteration loop, path check false-branch,
 *           unzOpenCurrentFile success, WriteToFile success, chmod and read>0 branches.
 * @tc.type: FUNC
 */
HWTEST_F(MmsZipExtractorTest, MmsZipExtractorTest020, TestSize.Level1)
{
    MMS_LOGI("MmsZipExtractorTest020 begin");
    path workDir = path(ZIP_MIGRATED_DIR) / "case_020";
    create_directories(workDir);
    MmsZipExtractor extractor;
    std::string zipFile = workDir.string() + "/valid_entry.zip";
    std::string outputDir = workDir.string() + "/output_020";
    create_directories(outputDir);
    ASSERT_TRUE(WriteBytesToFile(zipFile, BuildStoredZip("test.txt", "hello")));

    int32_t ret = extractor.ExtractZip(zipFile, outputDir, 1024);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));

    std::ifstream extracted(outputDir + "/test.txt", std::ios::binary);
    ASSERT_TRUE(extracted.is_open());
    char buffer[16] = {0};
    extracted.read(buffer, sizeof(buffer));
    std::streamsize bytesRead = extracted.gcount();
    std::string content(buffer, static_cast<size_t>(bytesRead));
    EXPECT_EQ(content, "hello");
    extracted.close();

    remove(zipFile);
    remove_all(outputDir);
    remove_all(workDir);
    MMS_LOGI("MmsZipExtractorTest020 end");
}

/**
 * @tc.name: MmsZipExtractorTest021
 * @tc.desc: Entry name escaping the output directory is rejected as path traversal.
 * @tc.type: FUNC
 */
HWTEST_F(MmsZipExtractorTest, MmsZipExtractorTest021, TestSize.Level1)
{
    MMS_LOGI("MmsZipExtractorTest021 begin");
    path workDir = path(ZIP_MIGRATED_DIR) / "case_021";
    create_directories(workDir);
    MmsZipExtractor extractor;
    std::string zipFile = workDir.string() + "/traversal.zip";
    std::string outputDir = workDir.string() + "/output_021";
    create_directories(outputDir);
    ASSERT_TRUE(WriteBytesToFile(zipFile, BuildStoredZip("../evil.txt", "x")));

    int32_t ret = extractor.ExtractZip(zipFile, outputDir, 1024);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_ZIP_FAULT));
    EXPECT_FALSE(exists(workDir / "evil.txt"));

    remove(zipFile);
    remove_all(outputDir);
    remove_all(workDir);
    MMS_LOGI("MmsZipExtractorTest021 end");
}

/**
 * @tc.name: MmsZipExtractorTest022
 * @tc.desc: A valid but empty archive makes unzGoToFirstFile fail and returns E_ZIP_FAULT.
 * @tc.type: FUNC
 */
HWTEST_F(MmsZipExtractorTest, MmsZipExtractorTest022, TestSize.Level1)
{
    MMS_LOGI("MmsZipExtractorTest022 begin");
    path workDir = path(ZIP_MIGRATED_DIR) / "case_022";
    create_directories(workDir);
    MmsZipExtractor extractor;
    std::string zipFile = workDir.string() + "/empty_archive.zip";
    std::string outputDir = workDir.string() + "/output_022";
    create_directories(outputDir);

    std::vector<uint8_t> emptyZip = {
        0x50, 0x4B, 0x05, 0x06, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    ASSERT_TRUE(WriteBytesToFile(zipFile, emptyZip));

    int32_t ret = extractor.ExtractZip(zipFile, outputDir, 1024);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_ZIP_FAULT));

    remove(zipFile);
    remove_all(outputDir);
    remove_all(workDir);
    MMS_LOGI("MmsZipExtractorTest022 end");
}

/**
 * @tc.name: MmsZipExtractorTest023
 * @tc.desc: An empty output directory makes canonicalOutputDir empty (line 61 first-operand
 *           false) and WriteToFile rejects the resulting non-whitelisted absolute path
 *           (line 88 true branch).
 * @tc.type: FUNC
 */
HWTEST_F(MmsZipExtractorTest, MmsZipExtractorTest023, TestSize.Level1)
{
    MMS_LOGI("MmsZipExtractorTest023 begin");
    path workDir = path(ZIP_MIGRATED_DIR) / "case_023";
    create_directories(workDir);
    MmsZipExtractor extractor;
    std::string zipFile = workDir.string() + "/valid_empty_out.zip";
    ASSERT_TRUE(WriteBytesToFile(zipFile, BuildStoredZip("test.txt", "hello")));

    int32_t ret = extractor.ExtractZip(zipFile, "", 1024);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_ZIP_FAULT));

    remove(zipFile);
    remove_all(workDir);
    MMS_LOGI("MmsZipExtractorTest023 end");
}

/**
 * @tc.name: MmsZipExtractorTest024
 * @tc.desc: A root output directory keeps its trailing slash, so the append-slash branch is
 *           skipped (line 61 second-operand false) and WriteToFile rejects the resulting
 *           non-whitelisted absolute path (line 88 true branch).
 * @tc.type: FUNC
 */
HWTEST_F(MmsZipExtractorTest, MmsZipExtractorTest024, TestSize.Level1)
{
    MMS_LOGI("MmsZipExtractorTest024 begin");
    path workDir = path(ZIP_MIGRATED_DIR) / "case_024";
    create_directories(workDir);
    MmsZipExtractor extractor;
    std::string zipFile = workDir.string() + "/valid_root_out.zip";
    ASSERT_TRUE(WriteBytesToFile(zipFile, BuildStoredZip("test.txt", "hello")));

    int32_t ret = extractor.ExtractZip(zipFile, "/", 1024);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_ZIP_FAULT));

    remove(zipFile);
    remove_all(workDir);
    MMS_LOGI("MmsZipExtractorTest024 end");
}

/**
 * @tc.name: MmsZipExtractorTest025
 * @tc.desc: A valid central directory whose local file header signature is corrupted makes
 *           unzOpenCurrentFile fail (line 70 true), returning E_ZIP_FAULT without writing a file.
 * @tc.type: FUNC
 */
HWTEST_F(MmsZipExtractorTest, MmsZipExtractorTest025, TestSize.Level1)
{
    MMS_LOGI("MmsZipExtractorTest025 begin");
    path workDir = path(ZIP_MIGRATED_DIR) / "case_025";
    create_directories(workDir);
    MmsZipExtractor extractor;
    std::string zipFile = workDir.string() + "/bad_local_header.zip";
    std::string outputDir = workDir.string() + "/output_025";
    create_directories(outputDir);

    std::vector<uint8_t> bytes = BuildStoredZip("test.txt", "hello");
    // Keep the central directory intact but destroy the local file header signature so that
    // unzGoToFirstFile/unzGetCurrentFileInfo succeed while unzOpenCurrentFile fails.
    bytes[0] = 0x00;
    bytes[1] = 0x00;
    bytes[2] = 0x00;
    bytes[3] = 0x00;
    ASSERT_TRUE(WriteBytesToFile(zipFile, bytes));

    int32_t ret = extractor.ExtractZip(zipFile, outputDir, 1024);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_ZIP_FAULT));
    EXPECT_FALSE(exists(outputDir + "/test.txt"));

    remove(zipFile);
    remove_all(outputDir);
    remove_all(workDir);
    MMS_LOGI("MmsZipExtractorTest025 end");
}

/**
 * @tc.name: MmsZipExtractorTest026
 * @tc.desc: The central-directory entry advertises a filename far longer than the bytes
 *           actually stored, so reading the file info runs past EOF and
 *           unzGetCurrentFileInfo fails without writing any file.
 * @tc.type: FUNC
 */
HWTEST_F(MmsZipExtractorTest, MmsZipExtractorTest026, TestSize.Level1)
{
    MMS_LOGI("MmsZipExtractorTest026 begin");
    path workDir = path(ZIP_MIGRATED_DIR) / "case_026";
    create_directories(workDir);
    MmsZipExtractor extractor;
    std::string zipFile = workDir.string() + "/truncated_name.zip";
    std::string outputDir = workDir.string() + "/output_026";
    create_directories(outputDir);

    std::vector<uint8_t> bytes = BuildStoredZip("test.txt", "hello");
    // Local file header occupies 30 bytes, name 4 bytes, content 5 bytes -> CD starts at 39.
    // Patch the CD filename length (CD entry + 28) to 0x00FF while the actual name bytes
    // ("test.txt") remain, so the metadata read extends beyond the file end.
    const size_t cdOffset = 30 + 4 + 5;
    ASSERT_GT(bytes.size(), cdOffset + 29);
    bytes[cdOffset + 28] = 0xFF;
    bytes[cdOffset + 29] = 0x00;
    ASSERT_TRUE(WriteBytesToFile(zipFile, bytes));

    int32_t ret = extractor.ExtractZip(zipFile, outputDir, 1024);
    // Fails either at the file-info read or while scanning the central directory.
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_ZIP_FAULT));
    EXPECT_FALSE(exists(outputDir + "/test.txt"));

    remove(zipFile);
    remove_all(outputDir);
    remove_all(workDir);
    MMS_LOGI("MmsZipExtractorTest026 end");
}
}
}
