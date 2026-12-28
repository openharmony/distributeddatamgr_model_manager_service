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

// Lite (liteos_a) model manager service process. Registers a samgr_lite
// DefaultFeatureApi and dispatches IPC to the unchanged C++ business core.

#include <csignal>
#include <cstdint>
#include <cstdio>
#include <unistd.h>

#include <ohos_init.h>
#include <samgr_lite.h>
#include <iunknown.h>
#include <iproxy_server.h>
#include <ipc_skeleton.h>
#include <serializer.h>

#include "mms_ipc_code.h"
#include "mms_lite_server_handler.h"

using namespace OHOS::ModelManagerService;

namespace {
constexpr uint16_t MMS_STACK_SIZE = 0x8000;
constexpr uint16_t MMS_QUEUE_SIZE = 64;
constexpr unsigned int MMS_SAMGR_WARMUP_SEC = 2;

struct MmsFeatureApi {
    INHERIT_SERVER_IPROXY;
};

struct MmsService {
    INHERIT_SERVICE;
    INHERIT_IUNKNOWNENTRY(MmsFeatureApi);
    Identity identity;
};

const char *GetName(Service *service)
{
    (void)service;
    return MMS_LITE_SERVICE_NAME;
}

BOOL Initialize(Service *service, Identity identity)
{
    if (service == nullptr) {
        return FALSE;
    }
    auto *self = reinterpret_cast<MmsService *>(service);
    self->identity = identity;
    return TRUE;
}

BOOL MessageHandle(Service *service, Request *msg)
{
    (void)service;
    (void)msg;
    return FALSE;
}

TaskConfig GetTaskConfig(Service *service)
{
    (void)service;
    TaskConfig config = { LEVEL_HIGH, PRI_BELOW_NORMAL, MMS_STACK_SIZE, MMS_QUEUE_SIZE, SHARED_TASK };
    return config;
}

int32_t Invoke(IServerProxy *iProxy, int funcId, void *origin, IpcIo *req, IpcIo *reply)
{
    (void)iProxy;
    return MmsLiteDispatch(origin, funcId, req, reply);
}

MmsService g_mmsService = {
    .GetName = GetName,
    .Initialize = Initialize,
    .MessageHandle = MessageHandle,
    .GetTaskConfig = GetTaskConfig,
    SERVER_IPROXY_IMPL_BEGIN,
    .Invoke = Invoke,
    IPROXY_END,
};

void InitService()
{
    // Give samgr a moment, mirroring the ipc small example.
    sleep(MMS_SAMGR_WARMUP_SEC);
    SAMGR_GetInstance()->RegisterService(reinterpret_cast<Service *>(&g_mmsService));
    SAMGR_GetInstance()->RegisterDefaultFeatureApi(MMS_LITE_SERVICE_NAME, GET_IUNKNOWN(g_mmsService));
    // The model manager core is not initialized here on purpose: this
    // function runs from .init_array, before the global objects of the core
    // (its std::string paths and path white lists) are constructed. See main().
}
SYSEX_SERVICE_INIT(InitService);
} // namespace

void __attribute__((weak)) HOS_SystemInit()
{
    SAMGR_Bootstrap();
}

// Cleared by SIGINT/SIGTERM so the main loop below exits on request.
static volatile sig_atomic_t g_keepRunning = 1;

void HandleExitSignal(int sig)
{
    (void)sig;
    g_keepRunning = 0;
}

// Registers the SIGINT/SIGTERM exit handlers. On failure the process keeps
// serving until killed; only the graceful exit path is lost.
void InstallExitSignalHandlers()
{
    if (signal(SIGINT, HandleExitSignal) == SIG_ERR) {
        printf("[mms-lite] register SIGINT handler failed\n");
    }
    if (signal(SIGTERM, HandleExitSignal) == SIG_ERR) {
        printf("[mms-lite] register SIGTERM handler failed\n");
    }
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    InstallExitSignalHandlers();
    // Initialize the core once every static initializer of the process has
    // run, and before samgr starts dispatching requests, so that no request
    // can reach a core that is not initialized.
    MmsLiteInitCore();
    HOS_SystemInit();
    // Keep the service process alive; requests are handled by the samgr task.
    while (g_keepRunning) {
        pause();
    }
    return 0;
}
