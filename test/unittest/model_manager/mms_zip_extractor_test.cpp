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
}
}
