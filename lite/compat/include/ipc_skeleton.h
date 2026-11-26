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

// Lite (liteos_a) ipc_skeleton shim. For targets that depend on ipc_single,
// include_next pulls in the real lite IPC C API (SvcIdentity/SendRequest);
// targets without it (the business core) fall back to declarations guarded
// by __MMS_HAVE_NATIVE_IPC. In both cases the small C++ IPCSkeleton/Ashmem
// surface used by shared data headers is provided below.

#ifndef MMS_LITE_IPC_SKELETON_H
#define MMS_LITE_IPC_SKELETON_H

#include <cstdint>
#include <new>

#if defined(__has_include_next)
#if __has_include_next("ipc_skeleton.h")
#define MMS_HAVE_NATIVE_IPC 1
#include_next "ipc_skeleton.h"
#endif
#endif

#include "refbase.h"

namespace OHOS {

class IPCSkeleton {
public:
    static uint64_t GetCallingTokenID()
    {
        return 0;
    }
    static int32_t GetCallingPid()
    {
#ifdef MMS_HAVE_NATIVE_IPC
        return static_cast<int32_t>(::GetCallingPid());
#else
        return 0;
#endif
    }
    static int32_t GetCallingUid()
    {
#ifdef MMS_HAVE_NATIVE_IPC
        return static_cast<int32_t>(::GetCallingUid());
#else
        return 0;
#endif
    }
};

class Ashmem : public RefBase {
public:
    static sptr<Ashmem> CreateAshmem(const char *name, int32_t size)
    {
        (void)name;
        (void)size;
        return sptr<Ashmem>(new (std::nothrow) Ashmem());
    }
};

} // namespace OHOS

#endif // MMS_LITE_IPC_SKELETON_H
