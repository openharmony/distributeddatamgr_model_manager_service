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

#ifndef MMS_EXTEND_LOADER_H
#define MMS_EXTEND_LOADER_H

#include <dlfcn.h>
#include <mutex>
#include <string>
#include "i_model_download_adapter.h"
#include "i_model_runtime_adapter.h"

namespace OHOS {
namespace ModelManagerService {

class MmsExtendLoader {
public:
    static MmsExtendLoader& GetInstance();
    int32_t LoadExtends();
    void UnloadExtends();
    IModelDownloadAdapter* GetDownloadExtend() const;
    // Lazily loads the runtime extend SO (libmms_runtime_extend.z.so) on the
    // first runtime request (model load / run / unload, on-line compile), so
    // that the SA startup does not map the runtime dependencies (MindSpore /
    // NNRt / HiAI) and keeps the process peak memory low.
    IModelRuntimeExtend* GetRuntimeExtend();
    // Returns the runtime extend only when the SO has already been loaded;
    // never triggers a lazy load (used on SA stop to avoid loading it just to
    // release instances).
    IModelRuntimeExtend* GetRuntimeExtendIfLoaded() const;

private:
    MmsExtendLoader() = default;
    ~MmsExtendLoader();
    MmsExtendLoader(const MmsExtendLoader&) = delete;
    MmsExtendLoader& operator=(const MmsExtendLoader&) = delete;

    void* LoadSo(const std::string& soPath);
    void UnloadSo(void*& handle);
    template<typename T>
    T* CreateExtend(void* handle, const char* symbolName, const char* extendName);

    void* extendHandle_ = nullptr;
    void* runtimeHandle_ = nullptr;

    IModelDownloadAdapter* downloadAdapter_ = nullptr;
    IModelRuntimeExtend* runtimeExtend_ = nullptr;

    bool extendsLoaded_ = false;
    bool runtimeLoadAttempted_ = false;
    mutable std::mutex runtimeMutex_;
};

} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_EXTEND_LOADER_H
