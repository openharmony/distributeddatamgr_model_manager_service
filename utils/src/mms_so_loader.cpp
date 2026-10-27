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

#include "mms_so_loader.h"
#include "mms_logger.h"
#include "mms_error_code.h"
#include "common.h"

namespace OHOS {
namespace ModelManagerService {

static const std::string ADAPTER_SO_PATH = "libdcas_adapter.z.so";

// Factory function types (used in UnloadAdapters)
using DestroyDownloadAdapterFunc = void (*)(IModelDownloadAdapter*);
using DestroyRuntimeAdapterFunc = void (*)(IModelRuntimeAdapter*);
using DestroyModelConfigManagerFunc = void (*)(IModelConfigManager*);
using DestroyModelXmlParserFunc = void (*)(IModelXmlParser*);

MmsSoLoader& MmsSoLoader::GetInstance()
{
    static MmsSoLoader instance;
    return instance;
}

MmsSoLoader::~MmsSoLoader()
{
    UnloadAdapters();
}

void* MmsSoLoader::LoadSo(const std::string& soPath)
{
    void* handle = dlopen(soPath.c_str(), RTLD_NOW);
    if (handle == nullptr) {
        MMS_LOGE("Failed to load %{public}s: %{public}s", soPath.c_str(), dlerror());
        return nullptr;
    }
    MMS_LOGI("Loaded %{public}s successfully", soPath.c_str());
    return handle;
}

void MmsSoLoader::UnloadSo(void*& handle)
{
    // Do not dlclose: closed-source adapter singletons outlive the SO unload,
    // and dlclose would unmap their vtable code, causing SIGSEGV on any
    // delayed callback. Let the OS reclaim mappings when the process exits.
    if (handle != nullptr) {
        handle = nullptr;
    }
}

template<typename T>
T* MmsSoLoader::CreateAdapter(void* handle, const char* symbolName, const char* adapterName)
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
template IModelDownloadAdapter* MmsSoLoader::CreateAdapter<IModelDownloadAdapter>(
    void* handle, const char* symbolName, const char* adapterName);
template IModelRuntimeAdapter* MmsSoLoader::CreateAdapter<IModelRuntimeAdapter>(
    void* handle, const char* symbolName, const char* adapterName);
template IModelConfigManager* MmsSoLoader::CreateAdapter<IModelConfigManager>(
    void* handle, const char* symbolName, const char* adapterName);
template IModelXmlParser* MmsSoLoader::CreateAdapter<IModelXmlParser>(
    void* handle, const char* symbolName, const char* adapterName);

int32_t MmsSoLoader::LoadAdapters()
{
    if (adaptersLoaded_) {
        MMS_LOGI("Adapters already loaded");
        return 0;
    }

    // Load merged adapter SO (required — contains both update and runtime adapters)
    adapterHandle_ = LoadSo(ADAPTER_SO_PATH);
    if (adapterHandle_ == nullptr) {
        MMS_LOGE("Failed to load required adapter SO");
        return static_cast<int32_t>(MMSError::E_INIT_FAILED);
    }

    // Create download adapter (required)
    downloadAdapter_ = CreateAdapter<IModelDownloadAdapter>(
        adapterHandle_, "CreateModelDownloadAdapter", "download adapter");
    if (downloadAdapter_ == nullptr) {
        MMS_LOGE("Failed to create download adapter");
        UnloadSo(adapterHandle_);
        return static_cast<int32_t>(MMSError::E_INIT_FAILED);
    }

    // Create runtime adapter (optional — failure only warns, does not block init)
    runtimeAdapter_ = CreateAdapter<IModelRuntimeAdapter>(
        adapterHandle_, "CreateModelRuntimeAdapter", "runtime adapter");

    // Create model config manager (optional — failure only warns)
    configManager_ = CreateAdapter<IModelConfigManager>(
        adapterHandle_, "CreateModelConfigManager", "config manager");

    // Create model xml parser (optional — failure only warns)
    xmlParser_ = CreateAdapter<IModelXmlParser>(
        adapterHandle_, "CreateModelXmlParser", "xml parser");

    adaptersLoaded_ = true;
    MMS_LOGI("All adapters loaded successfully");
    return 0;
}

void MmsSoLoader::UnloadAdapters()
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

        // Destroy model config manager (from the same SO handle)
        auto destroyConfigManager = reinterpret_cast<DestroyModelConfigManagerFunc>(
            dlsym(adapterHandle_, "DestroyModelConfigManager"));
        if (destroyConfigManager != nullptr) {
            destroyConfigManager(configManager_);
        }
        configManager_ = nullptr;

        // Destroy model xml parser (from the same SO handle)
        auto destroyXmlParser = reinterpret_cast<DestroyModelXmlParserFunc>(
            dlsym(adapterHandle_, "DestroyModelXmlParser"));
        if (destroyXmlParser != nullptr) {
            destroyXmlParser(xmlParser_);
        }
        xmlParser_ = nullptr;

        UnloadSo(adapterHandle_);
    }

    adaptersLoaded_ = false;
    MMS_LOGI("All adapters unloaded");
}

IModelDownloadAdapter* MmsSoLoader::GetDownloadAdapter() const
{
    return downloadAdapter_;
}

IModelRuntimeAdapter* MmsSoLoader::GetRuntimeAdapter() const
{
    return runtimeAdapter_;
}

IModelConfigManager* MmsSoLoader::GetConfigManager() const
{
    return configManager_;
}

IModelXmlParser* MmsSoLoader::GetXmlParser() const
{
    return xmlParser_;
}

} // namespace ModelManagerService
} // namespace OHOS
