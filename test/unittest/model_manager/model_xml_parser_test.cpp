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
#include <memory>
#include <string>
#include <fstream>
#include <sstream>

#include "mms_error_code.h"
#include "model_xml_parser.h"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {

class ModelXmlParserTest : public testing::Test {
protected:
    static void SetUpTestCase()
    {
        parser_ = std::make_unique<ModelXmlParser>();
    }

    static void TearDownTestCase()
    {
        parser_.reset();
    }

    void SetUp() override {}
    void TearDown() override {}

    static std::unique_ptr<ModelXmlParser> parser_;
    ModelXmlConfig config_;
    
    // Helper method to create temp XML file
    std::string CreateTempXmlFile(const std::string& content)
    {
        std::string tempFile = "temp_test.xml";
        std::ofstream file(tempFile);
        if (file.is_open()) {
            file << content;
            file.close();
        }
        return tempFile;
    }
    
    // Helper method to remove temp file
    void RemoveTempFile(const std::string& filename)
    {
        std::remove(filename.c_str());
    }
};

std::unique_ptr<ModelXmlParser> ModelXmlParserTest::parser_;

/**
 * @tc.name: ModelXmlParser001
 * @tc.desc: Test Parse with empty xmlPath.
 * @tc.type: FUNC
 * @tc.require: Parse returns E_INVALID_PARAM for empty xmlPath.
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser001, TestSize.Level1)
{
    std::string emptyPath = "";
    int32_t ret = parser_->Parse(emptyPath, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_INVALID_PARAM));
}

/**
 * @tc.name: ModelXmlParser002
 * @tc.desc: Test Parse with non-existent file.
 * @tc.type: FUNC
 * @tc.require: Parse returns E_INVALID_PARAM for non-existent file.
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser002, TestSize.Level1)
{
    std::string nonExistentPath = "non_existent_file.xml";
    int32_t ret = parser_->Parse(nonExistentPath, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_READ_XML_FAILED));
}

/**
 * @tc.name: ModelXmlParser003
 * @tc.desc: Test Parse with valid XML file containing all fields.
 * @tc.type: FUNC
 * @tc.require: Parse successfully extracts all configuration fields.
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser003, TestSize.Level1)
{
    std::string xmlContent = R"(
<root>
    <serviceName>test_service</serviceName>
    <modelName>test_model</modelName>
    <modelVersionCode>1.0.0</modelVersionCode>
    <sdkVersion>2.0</sdkVersion>
    <systemVersion>12</systemVersion>
    <deviceType>phone,tablet</deviceType>
    <cloudVersion>1.2.3</cloudVersion>
    <minCompatibleVersion>1.0</minCompatibleVersion>
    <modelEnable>true</modelEnable>
    <files>
        <file>
            <fileName>model.pb</fileName>
            <sha256>abc123def456</sha256>
        </file>
        <file>
            <fileName>config.json</fileName>
            <sha256>def789abc012</sha256>
        </file>
    </files>
</root>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);
    
    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    
    EXPECT_EQ(config_.serviceName, "test_service");
    EXPECT_EQ(config_.modelName, "test_model");
    EXPECT_EQ(config_.modelVersionCode, "1.0.0");
    EXPECT_EQ(config_.sdkVersion, "2.0");
    EXPECT_EQ(config_.systemVersion, "12");
    EXPECT_EQ(config_.cloudVersion, "1.2.3");
    EXPECT_EQ(config_.minCompatibleVersion, "1.0");
    EXPECT_EQ(config_.modelEnable, true);
    
    EXPECT_EQ(config_.files.size(), 2);
    EXPECT_EQ(config_.files[0].fileName, "model.pb");
    EXPECT_EQ(config_.files[0].sha256, "abc123def456");
    EXPECT_EQ(config_.files[1].fileName, "config.json");
    EXPECT_EQ(config_.files[1].sha256, "def789abc012");
    
    EXPECT_EQ(config_.deviceTypes.size(), 2);
    EXPECT_EQ(config_.deviceTypes[0], "phone");
    EXPECT_EQ(config_.deviceTypes[1], "tablet");
    
    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser004
 * @tc.desc: Test Parse with empty node values.
 * @tc.type: FUNC
 * @tc.require: Parse returns MANAGE_E_MODEL_READ_XML_FAILED for empty node values.
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser004, TestSize.Level1)
{
    std::string xmlContent = R"(
<root>
    <serviceName></serviceName>
    < modelName >
    </modelName>
    <modelVersionCode>1.0.0</modelVersionCode>
</root>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);
    
    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_READ_XML_FAILED));
    
    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser005
 * @tc.desc: Test Parse with invalid root node.
 * @tc.type: FUNC
 * @tc.require: Parse returns MANAGE_E_MODEL_READ_XML_FAILED for invalid root node.
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser005, TestSize.Level1)
{
    std::string xmlContent = R"(
<invalidRoot>
    <serviceName>test_service</serviceName>
</invalidRoot>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);
    
    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_READ_XML_FAILED));
    
    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser006
 * @tc.desc: Test Parse with invalid XML format.
 * @tc.type: FUNC
 * @tc.require: Parse returns MANAGE_E_MODEL_READ_XML_FAILED for invalid XML format.
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser006, TestSize.Level1)
{
    std::string xmlContent = R"(
<root>
    <serviceName>test_service</serviceName>
    <modelName>test_model</modelName>
    <!-- unclosed root tag -->
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);
    
    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_READ_XML_FAILED));
    
    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser007
 * @tc.desc: Test Parse with modelEnable set to false.
 * @tc.type: FUNC
 * @tc.require: Parse correctly parses false value for modelEnable.
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser007, TestSize.Level1)
{
    std::string xmlContent = R"(
<root>
    <serviceName>test_service</serviceName>
    <modelName>test_model</modelName>
    <modelEnable>false</modelEnable>
</root>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);
    
    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(config_.modelEnable, false);
    
    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser008
 * @tc.desc: Test Parse with mixed case modelEnable value.
 * @tc.type: FUNC
 * @tc.require: Parse correctly converts mixed case to lowercase.
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser008, TestSize.Level1)
{
    std::string xmlContent = R"(
<root>
    <serviceName>test_service</serviceName>
    <modelName>test_model</modelName>
    <modelEnable>TRUE</modelEnable>
</root>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);
    
    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(config_.modelEnable, true);
    
    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser009
 * @tc.desc: Test Parse with single device type.
 * @tc.type: FUNC
 * @tc.require: Parse correctly handles single device type without comma.
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser009, TestSize.Level1)
{
    std::string xmlContent = R"(
<root>
    <serviceName>test_service</serviceName>
    <modelName>test_model</modelName>
    <deviceType>phone</deviceType>
</root>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);
    
    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(config_.deviceTypes.size(), 1);
    EXPECT_EQ(config_.deviceTypes[0], "phone");
    
    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser010
 * @tc.desc: Test Parse with files node containing files with only fileName.
 * @tc.type: FUNC
 * @tc.require: Parse correctly processes files with only fileName.
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser010, TestSize.Level1)
{
    std::string xmlContent = R"(
<root>
    <serviceName>test_service</serviceName>
    <modelName>test_model</modelName>
    <files>
        <file>
            <fileName>model.pb</fileName>
        </file>
        <file>
            <fileName>config.json</fileName>
        </file>
    </files>
</root>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);
    
    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    
    EXPECT_EQ(config_.files.size(), 2);
    EXPECT_EQ(config_.files[0].fileName, "model.pb");
    EXPECT_EQ(config_.files[0].sha256, "");
    EXPECT_EQ(config_.files[1].fileName, "config.json");
    EXPECT_EQ(config_.files[1].sha256, "");
    
    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser011
 * @tc.desc: Test Parse with files node containing files with only sha256.
 * @tc.type: FUNC
 * @tc.require: Parse correctly ignores files with only sha256.
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser011, TestSize.Level1)
{
    std::string xmlContent = R"(
<root>
    <serviceName>test_service</serviceName>
    <modelName>test_model</modelName>
    <files>
        <file>
            <sha256>abc123def456</sha256>
        </file>
    </files>
</root>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);
    
    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    
    // Files with empty fileName should be ignored
    EXPECT_EQ(config_.files.size(), 0);
    
    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser012
 * @tc.desc: Test Parse with whitespace around values.
 * @tc.type: FUNC
 * @tc.require: Parse correctly trims whitespace from values.
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser012, TestSize.Level1)
{
    std::string xmlContent = R"(
<root>
    <serviceName>  test_service  </serviceName>
    <modelName>	test_model	</modelName>
    <deviceType>  phone , tablet  </deviceType>
    <modelEnable>  true  </modelEnable>
    <files>
        <file>
            <fileName>  model.pb  </fileName>
            <sha256>  abc123def456  </sha256>
        </file>
    </files>
</root>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);
    
    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    
    EXPECT_EQ(config_.serviceName, "test_service");
    EXPECT_EQ(config_.modelName, "test_model");
    EXPECT_EQ(config_.modelEnable, true);
    
    EXPECT_EQ(config_.deviceTypes.size(), 2);
    EXPECT_EQ(config_.deviceTypes[0], "phone");
    EXPECT_EQ(config_.deviceTypes[1], "tablet");
    
    EXPECT_EQ(config_.files.size(), 1);
    EXPECT_EQ(config_.files[0].fileName, "model.pb");
    EXPECT_EQ(config_.files[0].sha256, "abc123def456");
    
    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser013
 * @tc.desc: Test Parse with empty files node.
 * @tc.type: FUNC
 * @tc.require: Parse correctly handles empty files node.
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser013, TestSize.Level1)
{
    std::string xmlContent = R"(
<root>
    <serviceName>test_service</serviceName>
    <modelName>test_model</modelName>
    <files>
    </files>
</root>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);
    
    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_READ_XML_FAILED));
    EXPECT_EQ(config_.files.size(), 0);
    
    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser014
 * @tc.desc: Test Parse with empty device types list.
 * @tc.type: FUNC
 * @tc.require: Parse correctly handles empty device types list.
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser014, TestSize.Level1)
{
    std::string xmlContent = R"(
<root>
    <serviceName>test_service</serviceName>
    <modelName>test_model</modelName>
    <deviceType></deviceType>
</root>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);
    
    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_READ_XML_FAILED));
    EXPECT_EQ(config_.deviceTypes.size(), 0);
    
    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser015
 * @tc.desc: Test Parse with XML containing non-text nodes.
 * @tc.type: FUNC
 * @tc.require: Parse correctly ignores non-element nodes.
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser015, TestSize.Level1)
{
    std::string xmlContent = R"(
<root>
    <!-- comment node -->
    <serviceName>test_service</serviceName>
    <data><![CDATA[some data]]></data>
    <modelName>test_model</modelName>
</root>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);
    
    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(config_.serviceName, "test_service");
    EXPECT_EQ(config_.modelName, "test_model");
    
    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser016
 * @tc.desc: Test Parse skips non-element and non-<file> nodes inside <files> and a
 *           non-element child inside <file> (lines 86/89/96 true), while still
 *           parsing the valid <file> entry.
 * @tc.type: FUNC
 * @tc.require: Non-element nodes are ignored without aborting the parse.
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser016, TestSize.Level1)
{
    std::string xmlContent = R"(
<root>
    <serviceName>test_service</serviceName>
    <modelName>test_model</modelName>
    <files>
        <!-- comment node inside files: skipped by the element-type guard -->
        <other>ignored element</other>
        <file>
            <!-- comment node inside file: skipped by the element-type guard -->
            <fileName>model.pb</fileName>
            <sha256>abc123def456</sha256>
        </file>
    </files>
</root>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);

    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    ASSERT_EQ(config_.files.size(), 1U);
    EXPECT_EQ(config_.files[0].fileName, "model.pb");
    EXPECT_EQ(config_.files[0].sha256, "abc123def456");

    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser017
 * @tc.desc: Consecutive commas in deviceType produce empty items that SplitString drops
 *           (line 60 false).
 * @tc.type: FUNC
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser017, TestSize.Level1)
{
    std::string xmlContent = R"(
<root>
    <serviceName>test_service</serviceName>
    <modelName>test_model</modelName>
    <deviceType>phone,,tablet</deviceType>
</root>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);

    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    // the empty middle item produced by ",," is dropped
    ASSERT_EQ(config_.deviceTypes.size(), 2U);
    EXPECT_EQ(config_.deviceTypes[0], "phone");
    EXPECT_EQ(config_.deviceTypes[1], "tablet");

    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser018
 * @tc.desc: A document with no root element (comment only) makes xmlDocGetRootElement
 *           return nullptr (line 124 true) and Parse reports a read failure.
 * @tc.type: FUNC
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser018, TestSize.Level1)
{
    std::string xmlContent = "<!-- comment only, no root element -->\n";
    std::string tempFile = CreateTempXmlFile(xmlContent);

    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_READ_XML_FAILED));

    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser019
 * @tc.desc: A self-closing <files/> element has no children, so GetNodeText returns ""
 *           (line 69, node->children == nullptr) and the empty text aborts the parse.
 * @tc.type: FUNC
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser019, TestSize.Level1)
{
    std::string xmlContent = R"(
<root>
    <serviceName>test_service</serviceName>
    <files/>
</root>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);

    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_READ_XML_FAILED));

    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser020
 * @tc.desc: An empty <fileName/> element inside <file> has no children (line 69 true in the
 *           files path); the entry gets an empty fileName and is skipped, the parse succeeds.
 * @tc.type: FUNC
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser020, TestSize.Level1)
{
    std::string xmlContent = R"(
<root>
    <serviceName>test_service</serviceName>
    <modelName>test_model</modelName>
    <files>
        <file>
            <fileName/>
            <sha256>abc123def456</sha256>
        </file>
    </files>
</root>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);

    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    // the entry with the empty <fileName/> element is dropped
    EXPECT_EQ(config_.files.size(), 0U);

    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser021
 * @tc.desc: A processing instruction without content as the only child of a value node makes
 *           xmlNodeGetContent return nullptr (line 73), the text becomes empty and the parse
 *           aborts with a read failure.
 * @tc.type: FUNC
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser021, TestSize.Level1)
{
    std::string xmlContent = R"(
<root>
    <serviceName><?pi?></serviceName>
    <modelName>test_model</modelName>
</root>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);

    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_READ_XML_FAILED));

    RemoveTempFile(tempFile);
}

/**
 * @tc.name: ModelXmlParser022
 * @tc.desc: A root element whose name differs from "root" (case mismatch) is rejected by the
 *           root name check (line 124, xmlStrcmp != 0).
 * @tc.type: FUNC
 */
HWTEST_F(ModelXmlParserTest, ModelXmlParser022, TestSize.Level1)
{
    std::string xmlContent = R"(
<ROOT>
    <serviceName>test_service</serviceName>
</ROOT>
)";
    std::string tempFile = CreateTempXmlFile(xmlContent);

    int32_t ret = parser_->Parse(tempFile, config_);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_READ_XML_FAILED));

    RemoveTempFile(tempFile);
}

} // namespace ModelManagerService
} // namespace OHOS