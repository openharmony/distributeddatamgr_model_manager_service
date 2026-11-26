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

// Lite stub for the legacy libxml2-based ModelXmlParser. The small system has
// no libxml2; cloud HTTPS models use the JSON config backend instead. The only
// legacy PLUGIN/XML call path reports "not supported".

#include <string>

#include "model_xml_parser.h"
#include "mms_error_code.h"
#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {

ModelXmlParser &ModelXmlParser::GetInstance()
{
    static ModelXmlParser instance;
    return instance;
}

int32_t ModelXmlParser::Parse(const std::string &xmlPath, ModelXmlConfig &config)
{
    (void)xmlPath;
    (void)config;
    MMS_LOGW("XML model config is not supported on lite system");
    return static_cast<int32_t>(MMSError::E_MODEL_NOT_SUPPORT);
}

} // namespace ModelManagerService
} // namespace OHOS
