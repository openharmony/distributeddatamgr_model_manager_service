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

#include "model_xml_parser.h"

#include <libxml/parser.h>
#include <libxml/tree.h>
#include <libxml/xpath.h>

#include <algorithm>
#include <cctype>
#include <sstream>

#include "mms_error_code.h"
#include "mms_logger.h"
#include "file_utils.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
const char *TAG_ROOT = "root";
const char *TAG_SERVICE_NAME = "serviceName";
const char *TAG_MODEL_NAME = "modelName";
const char *TAG_MODEL_VERSION_CODE = "modelVersionCode";
const char *TAG_SDK_VERSION = "sdkVersion";
const char *TAG_SYSTEM_VERSION = "systemVersion";
const char *TAG_DEVICE_TYPE = "deviceType";
const char *TAG_CLOUD_VERSION = "cloudVersion";
const char *TAG_MIN_COMPATIBLE_VERSION = "minCompatibleVersion";
const char *TAG_MODEL_ENABLE = "modelEnable";
const char *TAG_FILES = "files";
const char *TAG_FILE = "file";
const char *TAG_FILE_NAME = "fileName";
const char *TAG_SHA256 = "sha256";

std::string Trim(const std::string &str)
{
    auto start = std::find_if(str.begin(), str.end(), [](unsigned char ch) { return !std::isspace(ch); });
    auto end = std::find_if(str.rbegin(), str.rend(), [](unsigned char ch) { return !std::isspace(ch); }).base();
    return (start < end) ? std::string(start, end) : std::string();
}

std::vector<std::string> SplitString(const std::string &str, char delimiter)
{
    std::vector<std::string> result;
    std::stringstream ss(str);
    std::string item;
    while (std::getline(ss, item, delimiter)) {
        std::string trimmed = Trim(item);
        if (!trimmed.empty()) {
            result.push_back(trimmed);
        }
    }
    return result;
}

std::string GetNodeText(const xmlNodePtr &node)
{
    if (node == nullptr || node->children == nullptr) {
        return "";
    }
    xmlChar *content = xmlNodeGetContent(node->children);
    if (content == nullptr) {
        return "";
    }
    std::string result(reinterpret_cast<const char *>(content));
    xmlFree(content);
    content = nullptr;
    return result;
}

void ParseFilesNode(const xmlNodePtr &filesNode, std::vector<XmlModelFileInfo> &files)
{
    MMS_CHECK_NULL_VOID(filesNode);
    for (xmlNodePtr fileNode = filesNode->children; fileNode != nullptr; fileNode = fileNode->next) {
        if (fileNode->type != XML_ELEMENT_NODE) {
            continue;
        }
        if (xmlStrcmp(fileNode->name, reinterpret_cast<const xmlChar *>(TAG_FILE)) != 0) {
            continue;
        }

        XmlModelFileInfo fileInfo;
        xmlNodePtr child = fileNode->children;
        while (child != nullptr) {
            if (child->type != XML_ELEMENT_NODE) {
                child = child->next;
                continue;
            }
            std::string childName(reinterpret_cast<const char *>(child->name));
            if (childName == TAG_FILE_NAME) {
                fileInfo.fileName = Trim(GetNodeText(child));
            } else if (childName == TAG_SHA256) {
                fileInfo.sha256 = Trim(GetNodeText(child));
            }
            child = child->next;
        }
        if (!fileInfo.fileName.empty()) {
            files.push_back(fileInfo);
        }
    }
}
}  // namespace

ModelXmlParser &ModelXmlParser::GetInstance()
{
    static ModelXmlParser instance;
    return instance;
}

int32_t ModelXmlParser::Parse(const std::string &xmlPath, ModelXmlConfig &config)
{
    MMS_CHECK_RETURN_LOGE(!xmlPath.empty(), static_cast<int32_t>(MMSError::E_INVALID_PARAM), "Invalid xmlPath");

    xmlDocPtr doc = xmlReadFile(xmlPath.c_str(), nullptr, XML_PARSE_NOBLANKS);
    MMS_CHECK_RETURN_LOGE(doc != nullptr, static_cast<int32_t>(MMSError::MANAGE_E_MODEL_READ_XML_FAILED),
                           "Read xml file failed");

    xmlNodePtr rootNode = xmlDocGetRootElement(doc);
    if (rootNode == nullptr || xmlStrcmp(rootNode->name, reinterpret_cast<const xmlChar *>(TAG_ROOT)) != 0) {
        xmlFreeDoc(doc);
        MMS_LOGE("Invalid xml file format");
        return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_READ_XML_FAILED);
    }

    for (xmlNodePtr child = rootNode->children; child != nullptr; child = child->next) {
        if (child->type != XML_ELEMENT_NODE) {
            continue;
        }
        std::string nodeName(reinterpret_cast<const char *>(child->name));
        std::string nodeText = Trim(GetNodeText(child));
        if (nodeText.empty()) {
            xmlFreeDoc(doc);
            MMS_LOGE("Xml node: %{public}s value invalid", nodeName.c_str());
            return static_cast<int32_t>(MMSError::MANAGE_E_MODEL_READ_XML_FAILED);
        }
        if (nodeName == TAG_SERVICE_NAME) {
            config.serviceName = nodeText;
        } else if (nodeName == TAG_MODEL_NAME) {
            config.modelName = nodeText;
        } else if (nodeName == TAG_MODEL_VERSION_CODE) {
            config.modelVersionCode = nodeText;
        } else if (nodeName == TAG_SDK_VERSION) {
            config.sdkVersion = nodeText;
        } else if (nodeName == TAG_SYSTEM_VERSION) {
            config.systemVersion = nodeText;
        } else if (nodeName == TAG_DEVICE_TYPE) {
            config.deviceTypes = SplitString(nodeText, ',');
        } else if (nodeName == TAG_CLOUD_VERSION) {
            config.cloudVersion = nodeText;
        } else if (nodeName == TAG_MIN_COMPATIBLE_VERSION) {
            config.minCompatibleVersion = nodeText;
        } else if (nodeName == TAG_MODEL_ENABLE) {
            std::string lowerText = nodeText;
            std::transform(lowerText.begin(), lowerText.end(), lowerText.begin(),
                           [](unsigned char c) { return std::tolower(c); });
            config.modelEnable = (lowerText == "true");
        } else if (nodeName == TAG_FILES) {
            ParseFilesNode(child, config.files);
        }
    }

    xmlFreeDoc(doc);
    return static_cast<int32_t>(MMSError::E_OK);
}

}  // namespace ModelManagerService
}  // namespace OHOS
