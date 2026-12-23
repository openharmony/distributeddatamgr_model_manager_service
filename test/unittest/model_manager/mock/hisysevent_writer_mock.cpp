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

#include "hisysevent_writer_mock.h"

#include <mutex>

#include "mms_error_code.h"

namespace OHOS {
namespace ModelManagerService {

namespace {
std::mutex g_mockMutex;
bool g_writeFailure = false;
int32_t g_writeCount = 0;
std::vector<TelemetryEventParams> g_params;
}  // namespace

void ResetMockHiSysEventWriter()
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    g_writeFailure = false;
    g_writeCount = 0;
    g_params.clear();
}

void SetMockHiSysEventWriteFailure(bool fail)
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    g_writeFailure = fail;
}

int32_t GetMockHiSysEventWriteCount()
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    return g_writeCount;
}

std::vector<TelemetryEventParams> GetMockHiSysEventParams()
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    return g_params;
}

int32_t HiSysEventWriter::Write(const std::string &domain, const std::string &eventName,
                                const TelemetryEventParams &params)
{
    std::lock_guard<std::mutex> lock(g_mockMutex);
    g_writeCount++;
    if (g_writeFailure) {
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    g_params.push_back(params);
    return static_cast<int32_t>(MMSError::E_OK);
}

}  // namespace ModelManagerService
}  // namespace OHOS
