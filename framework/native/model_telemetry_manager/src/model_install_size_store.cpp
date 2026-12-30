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

#include "model_install_size_store.h"

#include "mms_error_code.h"
#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {

namespace {
const std::string MODEL_INSTALL_SIZE_FILE_NAME = "dcasModelInstallSize";
}

ModelInstallSizeStore::ModelInstallSizeStore()
    : store_(std::make_unique<PreferenceStore>(MODEL_INSTALL_SIZE_FILE_NAME))
{
}

ModelInstallSizeStore::~ModelInstallSizeStore()
{
    Deinit();
}

ModelInstallSizeStore &ModelInstallSizeStore::GetInstance()
{
    static ModelInstallSizeStore instance;
    return instance;
}

int32_t ModelInstallSizeStore::Init()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    int32_t ret = store_->Init();
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Model install size store init failed");
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelInstallSizeStore::Deinit()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    cache_.clear();
    int32_t ret = store_->Deinit();
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Model install size store deinit failed");
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelInstallSizeStore::GetInstallSize(const std::string &modelName, uint64_t &size, bool &hasRecord)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    size = 0;
    hasRecord = false;
    if (modelName.empty()) {
        MMS_LOGE("GetInstallSize failed: modelName is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    auto it = cache_.find(modelName);
    if (it != cache_.end()) {
        size = it->second;
        hasRecord = true;
        return static_cast<int32_t>(MMSError::E_OK);
    }
    bool exists = false;
    int32_t ret = store_->HasKey(modelName, exists);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    if (!exists) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    int64_t storedSize = 0;
    ret = store_->GetInt64(modelName, storedSize, 0);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    size = storedSize > 0 ? static_cast<uint64_t>(storedSize) : 0;
    cache_[modelName] = size;
    hasRecord = true;
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelInstallSizeStore::SetInstallSize(const std::string &modelName, uint64_t size)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (modelName.empty()) {
        MMS_LOGE("SetInstallSize failed: modelName is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    int32_t ret = store_->PutInt64(modelName, static_cast<int64_t>(size));
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    ret = store_->FlushSync();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    cache_[modelName] = size;
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelInstallSizeStore::RemoveInstallSize(const std::string &modelName)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (modelName.empty()) {
        MMS_LOGE("RemoveInstallSize failed: modelName is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    // 先持久化删除并 FlushSync，两者都成功后才清除内存缓存：删除失败时缓存与存储保持一致，
    // 避免“存储已删但缓存残留旧值”导致查询路径继续返回已失效的大小
    int32_t ret = store_->Delete(modelName);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    ret = store_->FlushSync();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    cache_.erase(modelName);
    return static_cast<int32_t>(MMSError::E_OK);
}

}  // namespace ModelManagerService
}  // namespace OHOS
