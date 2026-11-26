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
// the subset of the lite IPC C API (ipc_skeleton.h of ipc_single) used by
// this component is declared below; a plain #include cannot pull the real
// header in because it resolves back to this shim, so the declarations
// mirror it instead. Targets without it (the business core) fall back to
// the stubs guarded by MMS_HAVE_NATIVE_IPC. In both cases the small C++
// IPCSkeleton/Ashmem surface used by shared data headers is provided below.

#ifndef MMS_LITE_IPC_SKELETON_H
#define MMS_LITE_IPC_SKELETON_H

#include <cstdint>
#include <new>
#include <sys/types.h>

#if defined(__has_include_next)
#if __has_include_next("ipc_skeleton.h")
#define MMS_HAVE_NATIVE_IPC 1
#endif
#endif

#ifdef MMS_HAVE_NATIVE_IPC
#include "serializer.h"
#endif

#include "refbase.h"

#ifdef MMS_HAVE_NATIVE_IPC
// Subset of the ipc_single C API (its ipc_skeleton.h), kept in sync with it.
extern "C" {
// Mirrors MessageOption of ipc_single's ipc_skeleton.h.
typedef struct {
    uint32_t flags;
    uint32_t waitTime;
    void *args;
} MessageOption;
typedef int32_t (*OnRemoteRequest)(uint32_t code, IpcIo *data, IpcIo *reply, MessageOption option);
// Mirrors IpcObjectStub of ipc_single's ipc_skeleton.h.
typedef struct {
    OnRemoteRequest func;
    void *args;
    bool isRemote;
} IpcObjectStub;

pid_t GetCallingPid(void);
pid_t GetCallingUid(void);
int32_t SendRequest(SvcIdentity target, uint32_t code, IpcIo *data, IpcIo *reply,
    MessageOption option, uintptr_t *buffer);
int32_t MessageOptionInit(MessageOption *option);
}
#endif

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
