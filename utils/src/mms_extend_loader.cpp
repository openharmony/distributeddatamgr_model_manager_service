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

static const std::string ADAPTER_SO_PATH = "libmms_extend.z.so";

// Factory function types (used in UnloadAdapters)
using DestroyDownloadAdapterFunc = void (*)(IModelDownloadAdapter*);
using DestroyRuntimeAdapterFunc = void (*)(IModelRuntimeAdapter*);

MmsExtendLoader& MmsExtendLoader::GetInstance()
{
    static MmsExtendLoader instance;
    return instance;
}

MmsExtendLoader::~MmsExtendLoader()
{
    UnloadAdapters();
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
    // Do not dlclose: adapter singletons outlive the SO unload,
    // and dlclose would unmap their vtable code, causing SIGSEGV on any
    // delayed callback. Let the OS reclaim mappings when the process exits.
    if (handle != nullptr) {
        handle = nullptr;
    }
}

template<typename T>
T* MmsExtendLoader::CreateAdapter(void* handle, const char* symbolName, const char* adapterName)
{
    using CreateFunc = T* (*)();
    auto createFunc = reinterpret_cast<CreateFunc>(dlsym(handle, symbolName));
    if (createFunc == nullptr) {
        MMS_LOGW("%{public}s symbol not found, %{public}s unavailable", symbolName, adapterName);
        return nullptr;
    }
    T* adapter = createFunc();
    if (adapter == nullptr) {
        MMS_LOGW("%{public}s returned null, %{public}s unavailable", symbolName, adapterName);
    }
    return adapter;
}

// Explicit instantiations
template IModelDownloadAdapter* MmsExtendLoader::CreateAdapter<IModelDownloadAdapter>(
    void* handle, const char* symbolName, const char* adapterName);
template IModelRuntimeAdapter* MmsExtendLoader::CreateAdapter<IModelRuntimeAdapter>(
    void* handle, const char* symbolName, const char* adapterName);

int32_t MmsExtendLoader::LoadAdapters()
{
    if (adaptersLoaded_) {
        MMS_LOGI("Adapters already loaded");
        return static_cast<int32_t>(MMSError::E_OK);
    }

    // Load merged adapter SO. It is optional: if the adapter is absent, the
    // service can still start and serve models configured with a real cloud
    // downloadUrl via the built-in HTTP downloader.
    adapterHandle_ = LoadSo(ADAPTER_SO_PATH);
    if (adapterHandle_ == nullptr) {
        MMS_LOGW("Adapter SO not found, built-in HTTP download only");
        adaptersLoaded_ = true;
        return static_cast<int32_t>(MMSError::E_OK);
    }

    // Create download adapter (optional — absence only warns)
    downloadAdapter_ = CreateAdapter<IModelDownloadAdapter>(
        adapterHandle_, "CreateModelDownloadAdapter", "download adapter");
    if (downloadAdapter_ == nullptr) {
        MMS_LOGW("Download adapter unavailable, built-in HTTP download only");
    }

    // Create runtime adapter (optional — failure only warns, does not block init)
    runtimeAdapter_ = CreateAdapter<IModelRuntimeAdapter>(
        adapterHandle_, "CreateModelRuntimeAdapter", "runtime adapter");

    adaptersLoaded_ = true;
    MMS_LOGI("All adapters loaded successfully");
    return static_cast<int32_t>(MMSError::E_OK);
}

void MmsExtendLoader::UnloadAdapters()
{
    if (!adaptersLoaded_) {
        return;
    }

    // Destroy download adapter
    if (adapterHandle_ != nullptr) {
        auto destroyDownloadAdapter = reinterpret_cast<DestroyDownloadAdapterFunc>(
            dlsym(adapterHandle_, "DestroyModelDownloadAdapter"));
        if (destroyDownloadAdapter != nullptr) {
            destroyDownloadAdapter(downloadAdapter_);
        }
        downloadAdapter_ = nullptr;

        // Destroy runtime adapter (from the same SO handle)
        auto destroyRuntimeAdapter = reinterpret_cast<DestroyRuntimeAdapterFunc>(
            dlsym(adapterHandle_, "DestroyModelRuntimeAdapter"));
        if (destroyRuntimeAdapter != nullptr) {
            destroyRuntimeAdapter(runtimeAdapter_);
        }
        runtimeAdapter_ = nullptr;

        UnloadSo(adapterHandle_);
    }

    adaptersLoaded_ = false;
    MMS_LOGI("All adapters unloaded");
}

IModelDownloadAdapter* MmsExtendLoader::GetDownloadAdapter() const
{
    return downloadAdapter_;
}

IModelRuntimeAdapter* MmsExtendLoader::GetRuntimeAdapter() const
{
    return runtimeAdapter_;
}

} // namespace ModelManagerService
} // namespace OHOS
