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

#ifndef MMS_SO_LOADER_H
#define MMS_SO_LOADER_H

#include <dlfcn.h>
#include <string>
#include "i_model_download_adapter.h"
#include "i_model_runtime_adapter.h"
#include "i_model_config_manager.h"
#include "i_model_xml_parser.h"

namespace OHOS {
namespace ModelManagerService {

class MmsSoLoader {
public:
    static MmsSoLoader& GetInstance();
    int32_t LoadAdapters();
    void UnloadAdapters();
    IModelDownloadAdapter* GetDownloadAdapter() const;
    IModelRuntimeAdapter* GetRuntimeAdapter() const;
    IModelConfigManager* GetConfigManager() const;
    IModelXmlParser* GetXmlParser() const;

private:
    MmsSoLoader() = default;
    ~MmsSoLoader();
    MmsSoLoader(const MmsSoLoader&) = delete;
    MmsSoLoader& operator=(const MmsSoLoader&) = delete;

    void* LoadSo(const std::string& soPath);
    void UnloadSo(void*& handle);
    template<typename T>
    T* CreateAdapter(void* handle, const char* symbolName, const char* adapterName);

    void* adapterHandle_ = nullptr;

    IModelDownloadAdapter* downloadAdapter_ = nullptr;
    IModelRuntimeAdapter* runtimeAdapter_ = nullptr;
    IModelConfigManager* configManager_ = nullptr;
    IModelXmlParser* xmlParser_ = nullptr;

    bool adaptersLoaded_ = false;
};

} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_SO_LOADER_H
