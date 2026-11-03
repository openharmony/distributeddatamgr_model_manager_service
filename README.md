# Model Manager Service

## Introduction

Model Manager Service (MMS) is a functional component of the OpenHarmony distributed data management subsystem. It runs as a System Ability (SA ID: 66524) and provides full life-cycle management of on-device AI models, including download, installation, update and pause/resume.

**Figure 1** Model Manager Service architecture

![Model Manager Service architecture](figures/model_manager_service_architecture.png)

MMS consists of two main layers:

- **Framework layer**: a C++ innerkit that exposes interfaces to system services. It communicates with the MMS SA over IPC to initiate download, update and pause/resume requests.
- **System service layer**: an independent system service responsible for SA life-cycle management, common-event subscription and permission verification. It performs the actual work through the framework-layer download, file, config and authorization managers, and integrates with differentiated download and runtime implementations through standardized adapter interfaces.

The SA runs in an independent process named `dcas_service` and is started on demand: `run-on-create` is `false`, so the process is not created at boot. It is started when a client first accesses SA 66524, or when the `usual.event.BOOT_COMPLETED` common event is received (see `etc/sa_profile/mms_service.json`; on-demand startup is enabled with `ondemand=true` in `etc/init/mms_service.cfg`). When it becomes idle with no active deployment, pending authentication or queued task, the SA is automatically unloaded and re-created on the next request.

## Directory Structure

```
/foundation/distributeddatamgr/model_manager_service
├── common                     # Common headers, constants and error codes
├── etc                        # System Ability (SA) profile and init configs
├── figures                    # Architecture diagrams
├── framework                  # Framework: download, file, config and auth managers
│   ├── common                 # Common event subscription
│   └── native                 # Model manager and auth manager
├── interfaces                 # Public interfaces
│   ├── adapter                # Download/runtime adapter interfaces
│   └── innerkits              # C++ interfaces for system services
├── client                     # Model manager client implementation
├── services                   # MMS SA implementation and IPC interfaces
├── test                       # Unit tests and fuzz tests
│   ├── unittest               # Unit tests
│   │   ├── client
│   │   └── model_manager
│   └── fuzztest               # Fuzz tests
└── utils                      # Utilities: zip, file, timer, crypto, etc.
```

## Build

This component belongs to the OpenHarmony build system and is built in the `distributeddatamgr` subsystem. Run the following commands from the repository root (the code directory checked out by `repo`, for example after `repo sync`).

Build the component (service + client library + configs):

```bash
./build.sh --product-name wukong100 -ccache --build-target model_manager_service
```

Build the test cases (unit tests + fuzz tests):

```bash
./build.sh --product-name wukong100 -ccache --build-target model_manager_service_test
```

## Description

### Available Interfaces

MMS exposes its capabilities to system services through the `MMSClient` singleton:

| Interface | Description |
|---|---|
| `CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable)` | Checks whether an update is available for the model |
| `Download(const ModelDownloadInfo &info)` | Downloads and installs the specified model |
| `Pause(const ModelDownloadInfo &info)` | Pauses the model download |
| `Resume(const ModelDownloadInfo &info)` | Resumes a paused model download |
| `Cancel(const ModelDownloadInfo &info)` | Cancels the model download |
| `GetInstallInfo(const std::string &modelName, ModelDownloadInfo &info)` | Gets the model install info (version, status, progress, etc.) |
| `RegisterStatusCallback(const ModelDownloadInfo &info, const sptr<IModelStatusCallback> &statusCallback)` | Registers a status callback for download/install state changes |
| `UnregisterStatusCallback(const ModelDownloadInfo &info)` | Unregisters the model status callback |
| `DownloadByCaller(const ModelDownloadInfo &info, int32_t callerPid, uint32_t callerTokenId)` | Starts an authorized download on behalf of the caller from the auth dialog |
| `DownloadByAuth(const ModelDownloadInfo &info, DownloadAuthResult authResult)` | Triggers or cancels the download based on the auth result |

### Permission and Interface Mapping

Model download interfaces are protected by system permissions. Each interface verifies the calling token's permission before executing:

| Permission | Associated interfaces |
|---|---|
| `ohos.permission.DCAS_OTA_PERMISSION` | `Download`, `CheckUpdate`, `Pause`, `Resume`, `Cancel`, `GetInstallInfo`, `RegisterStatusCallback`, `UnregisterStatusCallback` |
| `ohos.permission.AUTH_MODEL_DOWNLOAD` | `DownloadByCaller`, `DownloadByAuth` |

### Usage

MMS is a C++ innerkit. System services can call it through the `MMSClient` singleton, for example:

```c++
#include "mms_client.h"
#include "mms_error_code.h"
#include "model_download_info.h"

using namespace OHOS::ModelManagerService;

// 1. Get the client singleton.
MMSClient &client = MMSClient::GetInstance();

// 2. Build the model info.
ModelDownloadInfo info;
info.SetName("demo_model");

// 3. Check for an update.
bool isUpdateAvailable = false;
int32_t ret = client.CheckUpdate(info, isUpdateAvailable);
if (ret == static_cast<int32_t>(MMSError::E_OK) && isUpdateAvailable) {
    // 4. Download the model.
    ret = client.Download(info);
}

// 5. Pause / resume / cancel as needed.
// client.Pause(info);
// client.Resume(info);
// client.Cancel(info);

// 6. Query the install info.
ModelDownloadInfo installInfo;
client.GetInstallInfo("demo_model", installInfo);
```

Register a status callback to observe download progress and install results:

```c++
#include "mms_error_code.h"
#include "mms_model_status_callback.h"

class ModelStatusCallbackImpl : public IModelStatusCallback {
public:
    int32_t OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        // Handle the state change with info.GetStatus() and info.GetProgress().
        return static_cast<int32_t>(MMSError::E_OK);
    }
};

sptr<IModelStatusCallback> callback = sptr<ModelStatusCallbackImpl>::MakeSptr();
client.RegisterStatusCallback(info, callback);

// Unregister the callback when it is no longer needed. This also notifies the
// service over IPC to remove the callback it holds.
client.UnregisterStatusCallback(info);
```

## Related Repositories

**Distributed Data Management Subsystem**

- [distributeddatamgr_model_manager_service](https://gitcode.com/openharmony-sig/distributeddatamgr_model_manager_service)
- [security_selinux_adapter](https://gitcode.com/openharmony/security_selinux_adapter)
