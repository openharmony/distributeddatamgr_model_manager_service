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

// Pulls the real ipc_single C API (SvcIdentity/IpcIo/SendRequest) and the
// samgr_lite C headers for the lite IPC server/client. Included by lite IPC
// code only; the business core uses the minimal compat ipc_skeleton.h.

#ifndef MMS_LITE_IPC_NATIVE_H
#define MMS_LITE_IPC_NATIVE_H

// These resolve against the include roots exported by the ipc_single and
// samgr_lite targets (see lite_adapter/BUILD.gn).
#include "iunknown.h"
#include "samgr_lite.h"
#include "ipc_skeleton.h"
#include "serializer.h"

#endif // MMS_LITE_IPC_NATIVE_H
