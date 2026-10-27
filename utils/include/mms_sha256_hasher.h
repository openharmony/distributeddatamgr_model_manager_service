/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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

#ifndef MMS_SHA256_HASHER_H
#define MMS_SHA256_HASHER_H

#include <string>
#include <vector>

namespace OHOS {
namespace ModelManagerService {
class MmsSha256FileHasher {
public:
    static int32_t Calculate(const std::string& filePath, std::string& hashOut);

private:
    static std::string ToHexString(const std::vector<unsigned char>& bytes);
};
}  // namespace ModelManagerService
}  // namespace OHOS

#endif // MMS_SHA256_HASHER_H