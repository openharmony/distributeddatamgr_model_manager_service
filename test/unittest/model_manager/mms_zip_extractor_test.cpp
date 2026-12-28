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

#include <cstdint>
#include <iostream>
#include <fstream>
#include <filesystem>
#include <cstdio>
#include <string>
#include <sys/statvfs.h>
#include <vector>
#include <zlib.h>

#include "file_utils.h"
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

#ifdef OHOS_ARCH_LITE
// ---- Space rule of the small system ------------------------------------------
//
// The small system has little storage and no fixed reserve. The free space a
// package needs is derived from its content (the uncompressed size of the
// entries of the archive plus a headroom), so a package is installed whenever
// the free space is enough for it. The standard system keeps the fixed rule
// (twice the model size limit plus a reserve of 500 MB); its control case is
// in file_util_test.cpp.
namespace {
// Below the box of the service, the only place the extractor writes to. The
// directory of the other cases of this file is outside the white list of the
// extractor, so those cases end before the space rule is reached.
const std::string L1_SPACE_RULE_DIR = "/data/service/el1/public/dcas_service/test_space_rule/";
// The model size limit the manager passes to the extractor.
constexpr uint64_t L1_MODEL_SIZE_LIMIT = 500ULL * 1024 * 1024;
// Upper bound of the headroom the cases accept on top of the content size.
constexpr uint64_t L1_HEADROOM_LIMIT = 2ULL * 1024 * 1024;
// Distance by which the declared content of a package exceeds the free space.
constexpr uint64_t L1_FREE_SPACE_MARGIN = 64ULL * 1024 * 1024;
// Largest size a ZIP archive without ZIP64 extensions can declare.
constexpr uint64_t L1_DECLARED_SIZE_LIMIT = 0xffffffffULL;

struct StoredEntry {
    std::string name;
    std::string content;
};

StoredEntry MakeEntry(const std::string &name, size_t size, char fill)
{
    StoredEntry entry;
    entry.name = name;
    entry.content.assign(size, fill);
    return entry;
}

// Version 2.0 of the ZIP format, the value of both version fields of an entry.
constexpr uint16_t ZIP_VERSION = 20;
// Shift widths of the writers of the little-endian fields.
constexpr uint32_t BITS_PER_BYTE = 8;
constexpr uint32_t BITS_PER_HALFWORD = 16;

// Writes the value as two bytes, the least significant byte first.
void Put16(std::string &out, uint32_t value)
{
    out.push_back(static_cast<char>(value & 0xff));
    out.push_back(static_cast<char>((value >> BITS_PER_BYTE) & 0xff));
}

void Put32(std::string &out, uint32_t value)
{
    Put16(out, value & 0xffff);
    Put16(out, (value >> BITS_PER_HALFWORD) & 0xffff);
}

// Writes the local file header of an entry to data, followed by the name and the content of the entry.
// An entry is stored (method 0), so its compressed size and its uncompressed size are both the length
// of the content.
void AppendLocalHeader(std::string &data, const StoredEntry &entry, uint32_t crc)
{
    uint32_t size = static_cast<uint32_t>(entry.content.size());
    Put32(data, 0x04034b50);  // local file header
    Put16(data, ZIP_VERSION);  // version needed to extract
    Put16(data, 0);   // general purpose flags
    Put16(data, 0);   // compression method: stored
    Put16(data, 0);   // modification time
    Put16(data, 0x21);   // modification date: 1980-01-01
    Put32(data, crc);
    Put32(data, size);  // compressed size
    Put32(data, size);  // uncompressed size
    Put16(data, static_cast<uint16_t>(entry.name.size()));
    Put16(data, 0);   // extra field length
    data.append(entry.name);
    data.append(entry.content);
}

// Writes the central directory header of an entry to central, followed by the name of the entry. The
// entry starts at offset in the archive. declaredSize, when not 0, is written in place of the content
// size: a package that declares more content than it carries.
void AppendCentralHeader(std::string &central, const StoredEntry &entry, uint32_t crc, uint32_t offset,
    uint32_t declaredSize)
{
    uint32_t size = static_cast<uint32_t>(entry.content.size());
    Put32(central, 0x02014b50);  // central directory header
    Put16(central, ZIP_VERSION);  // version made by
    Put16(central, ZIP_VERSION);  // version needed to extract
    Put16(central, 0);  // general purpose flags
    Put16(central, 0);  // compression method: stored
    Put16(central, 0);  // modification time
    Put16(central, 0x21);  // modification date: 1980-01-01
    Put32(central, crc);
    Put32(central, size);  // compressed size
    Put32(central, declaredSize == 0 ? size : declaredSize);  // uncompressed size
    Put16(central, static_cast<uint16_t>(entry.name.size()));
    Put16(central, 0);  // extra field length
    Put16(central, 0);  // file comment length
    Put16(central, 0);  // disk number start
    Put16(central, 0);  // internal file attributes
    Put32(central, 0);  // external file attributes
    Put32(central, offset);
    central.append(entry.name);
}

// Writes the end of the central directory: the number of entries and the sizes of the two parts.
void AppendEndRecord(std::string &end, size_t entryCount, uint32_t centralSize, uint32_t dataSectionSize)
{
    Put32(end, 0x06054b50);
    Put16(end, 0);
    Put16(end, 0);
    Put16(end, static_cast<uint16_t>(entryCount));
    Put16(end, static_cast<uint16_t>(entryCount));
    Put32(end, centralSize);
    Put32(end, dataSectionSize);
    Put16(end, 0);
}

// Writes the entries to zipPath as a ZIP archive whose entries are stored
// (method 0, not compressed), so the uncompressed size of an entry is the
// length of its content. declaredSize, when not 0, is written into the
// central directory in place of the content size of every entry: a package
// that declares more content than it carries.
void WriteStoredZip(const std::string &zipPath, const std::vector<StoredEntry> &entries,
    uint32_t declaredSize = 0)
{
    std::string data;
    std::string central;
    for (const StoredEntry &entry : entries) {
        uint32_t crc = static_cast<uint32_t>(crc32(0, reinterpret_cast<const Bytef *>(entry.content.data()),
            static_cast<uInt>(entry.content.size())));
        uint32_t offset = static_cast<uint32_t>(data.size());
        AppendLocalHeader(data, entry, crc);
        AppendCentralHeader(central, entry, crc, offset, declaredSize);
    }
    uint32_t centralSize = static_cast<uint32_t>(central.size());
    uint32_t dataSectionSize = static_cast<uint32_t>(data.size());
    std::string end;
    AppendEndRecord(end, entries.size(), centralSize, dataSectionSize);
    std::ofstream outFile(zipPath, std::ios::binary | std::ios::out | std::ios::trunc);
    outFile.write(data.data(), static_cast<std::streamsize>(data.size()));
    outFile.write(central.data(), static_cast<std::streamsize>(central.size()));
    outFile.write(end.data(), static_cast<std::streamsize>(end.size()));
    outFile.close();
}
}  // namespace

class MmsZipExtractorLiteTest : public testing::Test {
public:
    void SetUp() override
    {
        create_directories(L1_SPACE_RULE_DIR);
    }

    void TearDown() override
    {
        remove_all(L1_SPACE_RULE_DIR);
    }

protected:
    std::string zipFile_ = L1_SPACE_RULE_DIR + "package.zip";
    std::string outputDir_ = L1_SPACE_RULE_DIR + "output";
};

/**
 * @tc.name: LiteSpaceRule001
 * @tc.desc: Test the free space a package needs on the small system is derived from its content
 * @tc.type: FUNC
 */
HWTEST_F(MmsZipExtractorLiteTest, LiteSpaceRule001, TestSize.Level1)
{
    MMS_LOGI("LiteSpaceRule001 begin");
    std::vector<StoredEntry> entries;
    entries.push_back(MakeEntry("a.bin", 3000, 'a'));
    entries.push_back(MakeEntry("b.bin", 2000, 'b'));
    WriteStoredZip(zipFile_, entries);
    const uint64_t contentSize = 5000;
    uint64_t required = FileUtils::GetRequiredDiskSpace(zipFile_, L1_MODEL_SIZE_LIMIT);
    EXPECT_GE(required, contentSize) << "the need must cover the content of the package";
    EXPECT_LE(required, contentSize + L1_HEADROOM_LIMIT) << "the need must follow the content of the package";
    EXPECT_EQ(FileUtils::GetRequiredDiskSpace(zipFile_, 1), required) << "the model size limit must not change it";
    MMS_LOGI("LiteSpaceRule001 end, required %{public}llu bytes", static_cast<unsigned long long>(required));
}

/**
 * @tc.name: LiteSpaceRule002
 * @tc.desc: Test a small package is extracted when the free space is enough for its content
 * @tc.type: FUNC
 */
HWTEST_F(MmsZipExtractorLiteTest, LiteSpaceRule002, TestSize.Level1)
{
    MMS_LOGI("LiteSpaceRule002 begin");
    std::vector<StoredEntry> entries;
    entries.push_back(MakeEntry("model.bin", 4096, 'm'));
    entries.push_back(MakeEntry("config.json", 24, 'c'));
    WriteStoredZip(zipFile_, entries);
    create_directories(outputDir_);
    MmsZipExtractor extractor;
    int32_t ret = extractor.ExtractZip(zipFile_, outputDir_, L1_MODEL_SIZE_LIMIT);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(FileUtils::GetFileSize(outputDir_ + "/model.bin"), 4096u);
    EXPECT_EQ(FileUtils::GetFileSize(outputDir_ + "/config.json"), 24u);
    MMS_LOGI("LiteSpaceRule002 end");
}

/**
 * @tc.name: LiteSpaceRule003
 * @tc.desc: Test a package that is not a readable archive is reported as an archive error on the small system
 * @tc.type: FUNC
 */
HWTEST_F(MmsZipExtractorLiteTest, LiteSpaceRule003, TestSize.Level1)
{
    MMS_LOGI("LiteSpaceRule003 begin");
    create_directories(outputDir_);
    MmsZipExtractor extractor;
    int32_t ret = extractor.ExtractZip(L1_SPACE_RULE_DIR + "missing.zip", outputDir_, L1_MODEL_SIZE_LIMIT);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_ZIP_FAULT));
    std::ofstream outFile(zipFile_, std::ios::binary);
    outFile << "not a zip archive";
    outFile.close();
    ret = extractor.ExtractZip(zipFile_, outputDir_, L1_MODEL_SIZE_LIMIT);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_ZIP_FAULT));
    MMS_LOGI("LiteSpaceRule003 end");
}

/**
 * @tc.name: LiteSpaceRule004
 * @tc.desc: Test a package whose content does not fit into the free space is refused before anything is written
 * @tc.type: FUNC
 */
HWTEST_F(MmsZipExtractorLiteTest, LiteSpaceRule004, TestSize.Level1)
{
    MMS_LOGI("LiteSpaceRule004 begin");
    struct statvfs fsInfo;
    ASSERT_EQ(statvfs(L1_SPACE_RULE_DIR.c_str(), &fsInfo), 0) << "free space of the test directory";
    uint64_t freeSpace = static_cast<uint64_t>(fsInfo.f_bsize) * fsInfo.f_bavail;
    if (freeSpace + L1_FREE_SPACE_MARGIN > L1_DECLARED_SIZE_LIMIT) {
        GTEST_SKIP() << "no size can declare more content than the free space: " << freeSpace;
    }
    // The archive declares more content than the free space. The data itself
    // is not needed: nothing of a refused package is read.
    std::vector<StoredEntry> entries;
    entries.push_back(MakeEntry("big.bin", 16, 'b'));
    create_directories(outputDir_);
    MmsZipExtractor extractor;
    WriteStoredZip(zipFile_, entries, static_cast<uint32_t>(freeSpace + L1_FREE_SPACE_MARGIN));
    int32_t ret = extractor.ExtractZip(zipFile_, outputDir_, L1_MODEL_SIZE_LIMIT);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NO_DISK_SPACE));
    EXPECT_TRUE(is_empty(outputDir_)) << "nothing of a refused package may be written";
    // The same package with its real size fits and is extracted, so the
    // refusal above was the declared size and nothing else.
    WriteStoredZip(zipFile_, entries);
    ret = extractor.ExtractZip(zipFile_, outputDir_, L1_MODEL_SIZE_LIMIT);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(FileUtils::GetFileSize(outputDir_ + "/big.bin"), 16u);
    MMS_LOGI("LiteSpaceRule004 end");
}
#endif  // OHOS_ARCH_LITE

}
}
