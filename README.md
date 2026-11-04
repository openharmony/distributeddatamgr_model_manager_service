# Model Manager Service

## Introduction

Model Manager Service (MMS) is a functional component of the OpenHarmony distributed data management subsystem. It runs as a System Ability (SA ID: 66524) and provides full life-cycle management of on-device AI models, including HTTPS download, installation, update and pause/resume.

**Figure 1** Model Manager Service architecture

![Model Manager Service architecture](figures/model_manager_service_architecture.png)

MMS consists of two main layers:

- **Framework layer**: a C++ innerkit that exposes interfaces to system services. It communicates with the MMS SA over IPC to initiate download, update and pause/resume requests.
- **System service layer**: an independent system service responsible for SA life-cycle management, common-event subscription and permission verification. It performs the actual work through the framework-layer download, file and config managers.

The SA runs in an independent process named `dcas_service`. It starts with the system, exits automatically after being idle for 60 seconds, and is started again on demand when a new request arrives.

## Directory Structure

```
/foundation/distributeddatamgr/model_manager_service
├── common                     # Common headers, constants and error codes
├── etc                        # System Ability (SA) profile and init configs
│   ├── cloud_config           # Cloud server descriptor (mms_cloud_server.json)
│   ├── init                   # Init boot/service configs
│   └── sa_profile             # SA profile
├── figures                    # Architecture diagrams
├── framework                  # Framework: download, file and config managers
│   ├── common                 # Common event subscription
│   └── native                 # Model manager
├── interfaces                 # Public interfaces
│   └── innerkits              # C++ interfaces for system services
├── client                     # Model manager client implementation
├── model_repository_demo      # Reference HTTPS model repository (sample configs and packages)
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

The service downloads models over built-in HTTPS and reads its server address from the cloud descriptor shipped in the image; no separate download component is required.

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

### Permission and Interface Mapping

Model download interfaces are protected by a system permission. Each interface verifies the calling token's permission before executing:

| Permission | Associated interfaces |
|---|---|
| `ohos.permission.DCAS_OTA_PERMISSION` | `Download`, `CheckUpdate`, `Pause`, `Resume`, `Cancel`, `GetInstallInfo`, `RegisterStatusCallback`, `UnregisterStatusCallback` |

### HTTPS Cloud Configuration

The service obtains all model metadata and packages from an HTTPS model server:

- **Server descriptor**: the source file
  `code/foundation/distributeddatamgr/model_manager_service/etc/cloud_config/mms_cloud_server.json`
  is built into the image and installed read-only on the device at
  `/system/etc/cloud_config/mms_cloud_server.json`. It is the only place that
  tells the service where the model server is: it contains a single
  `serverBaseUrl` field, and every other address (support list, version
  descriptors and packages) is derived by joining onto it. Edit this file to
  switch the device to a different model server.
- **Support list**: `<serverBaseUrl>support_models.json`. Each entry carries
  `modelName`, `enable`, `supportVersions` and `updateType` (`"HTTPS"`).
- **Version descriptor**: `models/<modelName>/v<major>/version.json`, with
  `versionCode`, `checksum`, `packageSize` and an optional `packageUrl` (when
  omitted, the URL is derived from `serverBaseUrl`).
- **Local authoritative list**: `/data/service/el1/public/dcas_service/install_models.json`,
  generated from and refreshed against the cloud list; the installed version
  and refresh time are kept in preferences and preserved across refreshes.

Version and network rules:

- Versions use the `v<major>_<minor>` format. A model that has never been
  installed is `v0_0`; `CheckUpdate` is a local comparison and issues no
  network request.
- Cross-major downloads are allowed, but automatic update does not cross major
  versions; an uninstalled model resolves to the latest major/minor.
- `enable=false` only blocks new downloads of a model that is not installed; an
  already installed model keeps working.
- All network actions require Wi-Fi. Download packages are staged in a unified
  `models/` directory and installed into `models/<modelName>/<version>/`.

A complete, ready-to-host reference repository (descriptor layout,
`support_models.json`, `version.json` and sample ZIP packages) is provided in
[`model_repository_demo/`](model_repository_demo/README.md). To build your own
model server, follow its layout and set `serverBaseUrl` to the directory that
serves `support_models.json`.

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

## Logs

The service process is named `dcas_service`, and the business hilog tag is
`model_manager_service`:

```bash
hilog | grep model_manager_service
```

## Related Repositories

**Distributed Data Management Subsystem**

- [distributeddatamgr_model_manager_service](https://gitcode.com/openharmony-sig/distributeddatamgr_model_manager_service)
- [security_selinux_adapter](https://gitcode.com/openharmony/security_selinux_adapter)
