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

#include "mms_extend_loader.h"
#include "mms_logger.h"
#include "mms_error_code.h"
#include "common.h"

namespace OHOS {
namespace ModelManagerService {

// Deployment-state SO: OTA download / verify / install. Loaded at SA start.
static const std::string EXTEND_SO_PATH = "libmms_download_adapter.z.so";
// Runtime-state SO: on-line compile + model load / run / unload. It pulls in
// MindSpore / NNRt / HiAI, so it is dlopen'ed lazily on first runtime use to
// keep the SA startup peak memory low.
static const std::string RUNTIME_EXTEND_SO_PATH = "libmms_runtime_extend.z.so";

// Factory function types (used in UnloadExtends)
using DestroyDownloadExtendFunc = void (*)(IModelDownloadAdapter*);
using DestroyRuntimeExtendFunc = void (*)(IModelRuntimeExtend*);

MmsExtendLoader& MmsExtendLoader::GetInstance()
{
    static MmsExtendLoader instance;
    return instance;
}

MmsExtendLoader::~MmsExtendLoader()
{
    UnloadExtends();
}

void* MmsExtendLoader::LoadSo(const std::string& soPath)
{
    void* handle = dlopen(soPath.c_str(), RTLD_NOW);
    if (handle == nullptr) {
        MMS_LOGE("Failed to load %{public}s: %{public}s", soPath.c_str(), dlerror());
        return nullptr;
    }
    MMS_LOGI("Loaded %{public}s successfully", soPath.c_str());
    return handle;
}

void MmsExtendLoader::UnloadSo(void*& handle)
{
    // Do not dlclose: extend singletons outlive the SO unload,
    // and dlclose would unmap their vtable code, causing SIGSEGV on any
    // delayed callback. Let the OS reclaim mappings when the process exits.
    if (handle != nullptr) {
        handle = nullptr;
    }
}

template<typename T>
T* MmsExtendLoader::CreateExtend(void* handle, const char* symbolName, const char* extendName)
{
    using CreateFunc = T* (*)();
    auto createFunc = reinterpret_cast<CreateFunc>(dlsym(handle, symbolName));
    if (createFunc == nullptr) {
        MMS_LOGW("%{public}s symbol not found, %{public}s unavailable", symbolName, extendName);
        return nullptr;
    }
    T* extend = createFunc();
    if (extend == nullptr) {
        MMS_LOGW("%{public}s returned null, %{public}s unavailable", symbolName, extendName);
    }
    return extend;
}

// Explicit instantiations
template IModelDownloadAdapter* MmsExtendLoader::CreateExtend<IModelDownloadAdapter>(
    void* handle, const char* symbolName, const char* extendName);
template IModelRuntimeExtend* MmsExtendLoader::CreateExtend<IModelRuntimeExtend>(
    void* handle, const char* symbolName, const char* extendName);

int32_t MmsExtendLoader::LoadExtends()
{
    if (extendsLoaded_) {
        MMS_LOGI("Extends already loaded");
        return static_cast<int32_t>(MMSError::E_OK);
    }

    // Only the deployment-state SO is loaded at SA start. The runtime-state SO
    // is loaded lazily by GetRuntimeExtend() on first runtime request.
    extendHandle_ = LoadSo(EXTEND_SO_PATH);
    if (extendHandle_ == nullptr) {
        MMS_LOGW("Download adapter SO not found, no download backend available");
        extendsLoaded_ = true;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    // Create download adapter (optional — absence only warns)
    downloadAdapter_ = CreateExtend<IModelDownloadAdapter>(
        extendHandle_, "CreateModelDownloadAdapter", "download adapter");
    if (downloadAdapter_ == nullptr) {
        MMS_LOGW("Download adapter unavailable, no download backend available");
    }

    extendsLoaded_ = true;
    MMS_LOGI("Deployment extend loaded successfully, runtime extend deferred");
    return static_cast<int32_t>(MMSError::E_OK);
}

void MmsExtendLoader::UnloadExtends()
{
    {
        std::lock_guard<std::mutex> lock(runtimeMutex_);
        if (!extendsLoaded_ && runtimeHandle_ == nullptr) {
            return;
        }

        // Destroy download adapter
        if (extendHandle_ != nullptr) {
            auto destroyDownload = reinterpret_cast<DestroyDownloadExtendFunc>(
                dlsym(extendHandle_, "DestroyModelDownloadAdapter"));
            if (destroyDownload != nullptr) {
                destroyDownload(downloadAdapter_);
            }
            downloadAdapter_ = nullptr;
            UnloadSo(extendHandle_);
        }

        // Destroy runtime extend only when its SO was actually loaded
        if (runtimeHandle_ != nullptr) {
            auto destroyRuntime = reinterpret_cast<DestroyRuntimeExtendFunc>(
                dlsym(runtimeHandle_, "DestroyModelRuntimeAdapter"));
            if (destroyRuntime != nullptr) {
                destroyRuntime(runtimeExtend_);
            }
            runtimeExtend_ = nullptr;
            UnloadSo(runtimeHandle_);
        }

        extendsLoaded_ = false;
        runtimeLoadAttempted_ = false;
    }
    MMS_LOGI("All extends unloaded");
}

IModelDownloadAdapter* MmsExtendLoader::GetDownloadExtend() const
{
    return downloadAdapter_;
}

IModelRuntimeExtend* MmsExtendLoader::GetRuntimeExtend()
{
    std::lock_guard<std::mutex> lock(runtimeMutex_);
    if (runtimeExtend_ != nullptr) {
        return runtimeExtend_;
    }
    if (runtimeLoadAttempted_) {
        return nullptr;
    }
    runtimeLoadAttempted_ = true;

    runtimeHandle_ = LoadSo(RUNTIME_EXTEND_SO_PATH);
    if (runtimeHandle_ == nullptr) {
        MMS_LOGW("Runtime extend SO not found, runtime features unavailable");
        return nullptr;
    }
    runtimeExtend_ = CreateExtend<IModelRuntimeExtend>(
        runtimeHandle_, "CreateModelRuntimeAdapter", "runtime extend");
    return runtimeExtend_;
}

IModelRuntimeExtend* MmsExtendLoader::GetRuntimeExtendIfLoaded() const
{
    std::lock_guard<std::mutex> lock(runtimeMutex_);
    return runtimeExtend_;
}

} // namespace ModelManagerService
} // namespace OHOS
