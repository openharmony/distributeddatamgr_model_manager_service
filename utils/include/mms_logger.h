/*
 * Copyright (c) 2025-2026 Huawei Device Co., Ltd.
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

#ifndef MMS_LOGGER_H
#define MMS_LOGGER_H

#include "hilog/log.h"

namespace OHOS {
namespace ModelManagerService {

#undef LOG_DOMAIN
#define LOG_DOMAIN 0xD001660

#undef LOG_TAG
#define LOG_TAG "model_manager_service"

#define R_FILENAME (__builtin_strrchr(__FILE_NAME__, '/') ? __builtin_strrchr(__FILE_NAME__, '/') + 1: __FILE_NAME__)

#define MMS_LOGD(fmt, ...)                                                                                     \
    ((void)HILOG_IMPL(LOG_CORE, LOG_DEBUG, LOG_DOMAIN, LOG_TAG, "[%{public}s(%{public}s:%{public}d)]" fmt, \
        R_FILENAME, __FUNCTION__, __LINE__, ##__VA_ARGS__))

#define MMS_LOGI(fmt, ...)                                                                                     \
    ((void)HILOG_IMPL(LOG_CORE, LOG_INFO, LOG_DOMAIN, LOG_TAG, "[%{public}s(%{public}s:%{public}d)]" fmt, \
        R_FILENAME, __FUNCTION__, __LINE__, ##__VA_ARGS__))

#define MMS_LOGW(fmt, ...)                                                                                     \
    ((void)HILOG_IMPL(LOG_CORE, LOG_WARN, LOG_DOMAIN, LOG_TAG, "[%{public}s(%{public}s:%{public}d)]" fmt, \
        R_FILENAME, __FUNCTION__, __LINE__, ##__VA_ARGS__))

#define MMS_LOGE(fmt, ...)                                                                                     \
    ((void)HILOG_IMPL(LOG_CORE, LOG_ERROR, LOG_DOMAIN, LOG_TAG, "[%{public}s(%{public}s:%{public}d)]" fmt, \
        R_FILENAME, __FUNCTION__, __LINE__, ##__VA_ARGS__))

#define MMS_LOGF(fmt, ...)                                                                                     \
    ((void)HILOG_IMPL(LOG_CORE, LOG_FATAL, LOG_DOMAIN, LOG_TAG, "[%{public}s(%{public}s:%{public}d)]" fmt, \
        R_FILENAME, __FUNCTION__, __LINE__, ##__VA_ARGS__))

static constexpr int32_t MMS_MAX_CONTAINER_SIZE = 102400;

#define MMS_CHECK_NULL_VOID(ptr)                       \
    do {                                                \
        if ((ptr) == nullptr) {                         \
            MMS_LOGE("Address pointer is null");       \
            return;                                     \
        }                                               \
    } while (0)

#define MMS_CHECK_NULL_RETURN(ptr, ret)                \
    do {                                                \
        if ((ptr) == nullptr) {                         \
            MMS_LOGE("Address pointer is null");       \
            return (ret);                               \
        }                                               \
    } while (0)

#define MMS_CHECK_CONTAINER_SIZE_VOID(container)               \
    do {                                                        \
        if ((container).size() > MMS_MAX_CONTAINER_SIZE) {     \
            MMS_LOGE("Container size is more than max size");  \
            return;                                             \
        }                                                       \
    } while (0)

#define MMS_CHECK_CONTAINER_SIZE_RETURN(container, ret)        \
    do {                                                        \
        if ((container).size() > MMS_MAX_CONTAINER_SIZE) {     \
            MMS_LOGE("Container size is more than max size");  \
            return (ret);                                       \
        }                                                       \
    } while (0)

#define MMS_CHECK_SIZE_VOID(size, max)                         \
    do {                                                        \
        if ((size) > (max)) {                                   \
            MMS_LOGE("Size is more than max size");            \
            return;                                             \
        }                                                       \
    } while (0)

#define MMS_CHECK_SIZE_RETURN(size, max, ret)                  \
    do {                                                        \
        if ((size) > (max)) {                                   \
            MMS_LOGE("Size is more than max size");            \
            return (ret);                                       \
        }                                                       \
    } while (0)

#define MMS_CHECK_RETURN_LOGW(condition, retVal, ...)   \
    do {                                                \
        if (!(condition)) {                             \
            MMS_LOGW(__VA_ARGS__);                     \
            return retVal;                              \
        }                                               \
    } while (0)

#define MMS_CHECK_RETURN_LOGE(condition, retVal, ...)   \
    do {                                                \
        if (!(condition)) {                             \
            MMS_LOGE(__VA_ARGS__);                     \
            return retVal;                              \
        }                                               \
    } while (0)

#define MMS_CHECK_RETURN_LOGD(condition, retVal, ...)   \
    do {                                                \
        if (!(condition)) {                             \
            MMS_LOGD(__VA_ARGS__);                     \
            return retVal;                              \
        }                                               \
    } while (0)

#define MMS_CHECK_LOGE(condition, ...)   \
    do {                                                \
        if (!(condition)) {                             \
            MMS_LOGE(__VA_ARGS__);                     \
            return;                              \
        }                                               \
    } while (0)
}  // namespace ModelManagerService
}  // namespace OHOS

#endif // MMS_LOGGER_H
