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

#ifndef MMS_I_MODEL_XML_PARSER_H
#define MMS_I_MODEL_XML_PARSER_H

#include <string>
#include <vector>

namespace OHOS {
namespace ModelManagerService {

struct XmlModelFileInfo {
    std::string fileName;
    std::string sha256;
};

struct ModelXmlConfig {
    std::string serviceName;
    std::string modelName;
    std::string modelVersionCode;
    std::string sdkVersion;
    std::string systemVersion;
    std::vector<std::string> deviceTypes;
    std::string cloudVersion;
    std::string minCompatibleVersion;
    bool modelEnable;
    std::vector<XmlModelFileInfo> files;
};

class IModelXmlParser {
public:
    virtual ~IModelXmlParser() = default;
    virtual int32_t Parse(const std::string &xmlPath, ModelXmlConfig &config) = 0;
};

} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_I_MODEL_XML_PARSER_H
