# Model Manager Service

## Introduction

Model Manager Service (MMS) is a functional component of the OpenHarmony distributed data management subsystem. It runs as a System Ability (SA ID: 66524) and provides full life-cycle management of on-device AI models, including HTTPS download, installation, update and pause/resume.

**Figure 1** Model Manager Service architecture

![Model Manager Service architecture](figures/model_manager_service_architecture.png)

The modules are described below.

- **Framework layer**
  - **Download / Update / Pause / Cancel / Resume / Version query**: client capabilities exposed as a C++ innerkit. They talk to the MMS SA over IPC and carry no business logic themselves.
- **System service layer (Model Manager Service)**
  - **File management**: maintains model configs, install directories and installed files, and performs aging cleanup.
    - **Config management**: selects and manages the config backend (local list or built-in HTTPS cloud list).
    - **Permission management**: verifies that the caller holds the model-download permission.
    - **Aging cleanup**: removes stale version directories and temporary files.
  - **Download management**: executes the actual model download.
    - **Task scheduling**: queues and serializes download tasks and handles pause/resume/cancel.
    - **Progress reporting**: reports download progress and install state to the caller through callbacks.
    - **Extract & install**: verifies integrity and extracts the package into the version install directory.
  - **Download interface abstraction layer**: a unified download interface that hides differences between download implementations.
  - **Download adapter layer**: the concrete download implementation; the service default is HTTPS download.
  - **DFX**: cross-cutting support for logging, exceptions and maintainability.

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
│   ├── adapter                # Download adapter interfaces
│   └── innerkits              # C++ interfaces for system services
├── client                     # Model manager client implementation
├── services                   # MMS SA implementation and IPC interfaces
├── test                       # Unit tests, fuzz tests and download samples
│   ├── demo                   # Download call samples
│   ├── unittest               # Unit tests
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

### Model Server Specification

This section is the **server-side directory-format contract**: any model server that provides files in this structure can be consumed by the service.

#### Device-side server descriptor

The server base URL is kept in a read-only file shipped with the image:

- Device path: `/system/etc/cloud_config/mms_cloud_server.json`
- In-repo source file: `etc/cloud_config/mms_cloud_server.json`

```json
{
  "serverBaseUrl": "https://example.com/model_server/"
}
```

| Field | Type | Required | Description |
| --- | --- | --- | --- |
| `serverBaseUrl` | string | Yes | Base URL used to join every resource address. A trailing `/` is optional; the device normalizes it. |

All other addresses are joined onto it as paths:

```
<serverBaseUrl>support_models.json
<serverBaseUrl>models/<modelName>/v<major>/version.json
<serverBaseUrl>models/<modelName>/v<major>/<modelName>.zip
```

For example, with the base URL `https://example.com/model_server/` and major version 1 of the model `ml_face_isface`, the requested URLs are:

```
https://example.com/model_server/support_models.json
https://example.com/model_server/models/ml_face_isface/v1/version.json
https://example.com/model_server/models/ml_face_isface/v1/ml_face_isface.zip
```

#### Server directory format

```
support_models.json                          # Support list (a single file at the root)
models/
└── <modelName>/
    └── v<major>/                            # One directory per major version
        ├── <modelName>.zip                  # Model package
        └── version.json                     # Descriptor of this release
```

Corresponding to the example above, the on-server layout is:

```
model_server/
├── support_models.json
└── models/
    └── ml_face_isface/
        ├── v1/
        │   ├── version.json                 # versionCode is v1.2.0
        │   └── ml_face_isface.zip
        └── v2/
            ├── version.json                 # versionCode is v2.0.0
            └── ml_face_isface.zip
```

- `<modelName>` must be identical everywhere: the directory name, the ZIP file name, the single member name inside the ZIP, and the `modelName` field in the JSON files.
- **One directory per major version** (`v1`, `v2`, ...). Each major directory publishes only the **latest version** of that major. No minor/patch directories and no history retention are required.
- The canonical version has three segments, `v<major>.<minor>.<patch>`; the two-segment spelling `v<major>.<minor>` is also accepted, with the patch treated as `0`.

#### `support_models.json`

Served at `<serverBaseUrl>support_models.json`.

```json
{
  "modellist": [
    {
      "modelName": "ml_face_isface",
      "enable": true,
      "supportVersions": ["v1.2.0", "v2.0.0"],
      "updateType": "HTTPS"
    }
  ]
}
```

Top-level field:

| Field | Type | Required | Description |
| --- | --- | --- | --- |
| `modellist` | array | Yes | List of supported model entries. |

Only the following fields of each entry are consumed:

| Field | Type | Required | Description |
| --- | --- | --- | --- |
| `modelName` | string | Yes | Unique non-empty model identifier used in every path. Entries with a missing/invalid name are skipped. |
| `enable` | bool | Yes | `true` means the model is available and downloadable; `false` means the model is unavailable and cannot be downloaded. |
| `supportVersions` | string[] | Yes | All publishable versions in the `v<major>.<minor>.<patch>` format. Only one latest version is listed per major; malformed version strings are ignored. |
| `updateType` | string | Yes | Must be `"HTTPS"`; entries with any other value are ignored. |

#### `version.json`

Served at `<serverBaseUrl>models/<modelName>/v<major>/version.json`, describing the exact build published in that directory.

```json
{
  "modelType": "MSL",
  "versionCode": "v1.2.0",
  "checksum": "173acbe4d2923beb485adda152ea097df7e863b60ff75360e60e0973941128d6",
  "packageSize": 152
}
```

| Field | Type | Required | Description |
| --- | --- | --- | --- |
| `modelType` | string | Yes | Model format. Currently only `"MSL"` is supported; the version is unavailable when the field is missing or has another value. |
| `versionCode` | string | Yes | Exact version of the package, in the canonical `v<major>.<minor>.<patch>` form (lowercase `v`, dot-separated decimal numbers). |
| `checksum` | string | Recommended | SHA-256 of the whole ZIP as a lowercase hexadecimal string; the device verifies downloaded bytes against it, and verification is skipped when it is missing/empty. |
| `packageSize` | number | Recommended | ZIP size in bytes (non-negative integer). |

#### Model package

- The ZIP contains **a single file whose name is exactly `<modelName>` with no extension** (for example `ml_face_isface`).
- In the install path, the dots of the version are replaced with underscores, i.e. the package is extracted to `models/<modelName>/v<major>_<minor>_<patch>/`.

#### Version and update rules

The version is `major.minor.patch` (`v<major>.<minor>.<patch>`); the fields mean:

- **Major**: the model architecture changed in a significant, incompatible way; **not forward compatible**.
- **Minor**: the model gained features, was fine-tuned, or added hyperparameters; **forward compatible**.
- **Patch**: a small bug fix to the model; **forward compatible**.

**Models with the same major version are compatible with each other**; compatibility across different majors is not guaranteed.

- The canonical version format is `v<major>.<minor>.<patch>` (for example `v1.2.0`); a model that has never been installed is represented as `v0.0.0`.
- The target version is chosen from `supportVersions`:
  - **Not installed**: the global latest version (compare major, then minor, then patch); downloading a higher major is allowed.
  - **Installed at major N**: an update check selects the latest version only within major N. A larger minor or a larger patch counts as an update; there is no automatic cross-major upgrade.
- The support list is pulled synchronously whenever an update check is triggered, **at most once per 24h**; when the fetch fails or is not due yet, the current local list is used for this check. It is also pulled on first init and after Wi-Fi reconnect.
- The installed version and the last-fetch timestamp are kept in device preferences and preserved across refreshes.
- A model removed from the support list is retained locally and simply no longer receives updates.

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
