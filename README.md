# Model Manager Service

## Introduction

Model Manager Service (MMS) is a functional component of the OpenHarmony distributed data management subsystem. It runs as a System Ability (SA ID: 66524) and provides full life-cycle management of on-device AI models, including HTTPS download, installation, update and pause/resume.

**Figure 1** Model Manager Service architecture

![Model Manager Service architecture](figures/model_manager_service_architecture.png)

The modules are described below.

- **Client layer (innerkit)**
  - **`MMSClient`**: the C++ innerkit entry point. It wraps "check update / download / pause / resume / cancel / query install info / register status callback" and talks to the MMS SA over IPC; it carries no business logic itself.
- **System service layer (Model Manager Service)**
  - **Config manager (`cloud_config_manager` / `local_model_config_manager`)**: manages the support list and installed versions, selects the config backend (local list or built-in HTTPS cloud list), and periodically fetches and merges the cloud list.
  - **File manager (`model_file_manager`)**: maintains model configs, install directories and installed files, validates the call state, and orchestrates the "check update -> download -> extract & install" flow.
  - **Download manager (`model_download_manager`)**: queues and serializes download tasks, handles pause/resume/cancel, and reports download progress and install state to the caller through callbacks.
  - **Download interface abstraction layer**: a unified `IModelDownloadAdapter` interface that hides differences between download implementations.
  - **Download adapter layer**: the concrete download implementation. The service default is the built-in HTTPS adapter (`http_download_adapter`, based on libcurl); device vendors may also ship their own adapter SO through this interface.
  - **Permission management**: verifies that the calling token holds the model-download permission.
  - **Aging cleanup**: removes stale/redundant version directories and temporary files.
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

## Available Interfaces

MMS exposes its capabilities to system services through the `MMSClient` singleton. Every method returns an `int32_t` error code: `E_OK` means the call was accepted, any other value indicates failure (see `mms_error_code.h` for the code definitions).

| Interface | Required fields | Return value / output semantics |
|---|---|---|
| `CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable)` | `modelInfo.name` | Only `name` is required as input. During the check the service fills `modelInfo` (candidate `version`, `status`, `modelSize`, etc.). `isUpdateAvailable` is an output parameter: `true` means a newer version exists within the same major. |
| `Download(const ModelDownloadInfo &info)` | `info.name` | **Asynchronous**: `E_OK` only means the task was enqueued, not that the download finished. Progress and the final result are delivered through the callback registered with `RegisterStatusCallback`. |
| `Pause(const ModelDownloadInfo &info)` | `info.name` | Pauses the download. The target version is resolved by the service from its stored list; the caller does not need to provide `version`. |
| `Resume(const ModelDownloadInfo &info)` | `info.name` | Resumes a paused download; only `name` is needed. |
| `Cancel(const ModelDownloadInfo &info)` | `info.name` | Cancels the download and removes its staged files. |
| `GetInstallInfo(const std::string &modelName, ModelDownloadInfo &info)` | `modelName` (a separate string parameter) | `info` is an output parameter; the service fills the installed `version`, `status`, install `path`, progress, etc. |
| `RegisterStatusCallback(const ModelDownloadInfo &info, const sptr<IModelStatusCallback> &statusCallback)` | `info.name`, `statusCallback` (non-null) | Once registered, download/install state changes for the model are delivered to `statusCallback`. |
| `UnregisterStatusCallback(const ModelDownloadInfo &info)` | `info.name` | Removes the status callback registered by this caller for the model; the service also drops the callback reference it holds. |

> `ModelDownloadInfo` has 8 fields: `name / path / version / status / isEnabled / progress / modelSize / extParam`. Callers only need to fill the fields listed under "Required fields"; the rest are resolved or filled by the service and need not be preset.

## Permission and Authorization

Model download interfaces are protected by a system permission. Each interface verifies the calling token's permission before executing:

| Permission | Associated interfaces |
|---|---|
| `ohos.permission.DCAS_OTA_PERMISSION` | `Download`, `CheckUpdate`, `Pause`, `Resume`, `Cancel`, `GetInstallInfo`, `RegisterStatusCallback`, `UnregisterStatusCallback` |

## Model Server Specification

This section is the **server-side directory-format contract**: any model server that provides files in this structure can be consumed by the service.

### Device-side server descriptor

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
| `serverBaseUrl` | string | Yes | Base URL used to join every resource address. A trailing `/` is optional: when reading it the device **normalizes the URL to end with `/`** (appending one if it does not), then joins relative paths onto it, so the result is the same either way. |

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

### Server directory format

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
- The canonical version has three segments, `v<major>.<minor>.<patch>`; the two-segment spelling `v<major>.<minor>` is also accepted, with the patch treated as `0` (see "Version and update rules" below).

### `support_models.json`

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
| `supportVersions` | string[] | Yes | List of publishable versions. Each string may have three segments `v<major>.<minor>.<patch>` or two segments `v<major>.<minor>` (two segments are treated as patch=0); malformed strings are ignored. **Listing multiple versions of the same major is not an error**: the device picks the one with the largest version (compare minor, then patch). Listing only the latest version per major is recommended but not enforced. |
| `updateType` | string | Yes | Must be `"HTTPS"`; entries with any other value are ignored. |

### `version.json`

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
| `versionCode` | string | Yes | Exact version of the package; accepts three segments `v<major>.<minor>.<patch>` or two segments `v<major>.<minor>` (two segments are treated as patch=0). |
| `checksum` | string | **Required in production** | SHA-256 of the whole ZIP as a lowercase hexadecimal string; the device verifies downloaded bytes against it. When it is missing/empty, the device **skips integrity verification**, so a corrupted or tampered package cannot be detected. It must be provided in production and may be left empty only in a controlled debugging environment. |
| `packageSize` | number | Recommended | ZIP size in bytes (non-negative integer), used for display and space estimation; missing it does not affect the download. |

### Model package

- The ZIP contains **a single file whose name is exactly `<modelName>` with no extension** (for example `ml_face_isface`).
- In the install path, the dots of the version are replaced with underscores, i.e. the package is extracted to `models/<modelName>/v<major>_<minor>_<patch>/`.

### Version and update rules

The version is `major.minor.patch` (`v<major>.<minor>.<patch>`); the fields mean:

- **Major**: the model architecture changed significantly. The new and old versions are **mutually incompatible**; the same-major compatibility premise no longer holds.
- **Minor**: the model gained features, was fine-tuned, or added hyperparameters. **The new version is compatible with older versions** (within the same major).
- **Patch**: a small bug fix to the model. **The new version is compatible with older versions** (within the same major).

In other words: **within the same major, a newer minor/patch version is compatible with older ones; compatibility across different majors is not guaranteed.**

- The canonical version format is `v<major>.<minor>.<patch>` (for example `v1.2.0`); the two-segment spelling `v<major>.<minor>` is treated as patch=0; a model that has never been installed is represented as `v0.0.0`.
- The target version is chosen from `supportVersions`:
  - **Not installed**: the global latest version (compare major, then minor, then patch); downloading a higher major is allowed.
  - **Installed at major N**: an update check selects the latest version only within major N. A larger minor or a larger patch counts as an update; there is no automatic cross-major upgrade.
- Support-list fetching is subject to a **24h throttle**:
  - Periodic/triggered fetches happen at most once in any 24h window; when not due, the current local list is used for this check.
  - On **first init**, if the local list is missing, one fetch is forced immediately (not subject to the 24h limit).
  - On **Wi-Fi reconnect** a fetch is attempted, but it **does not bypass the 24h throttle**: if a list was fetched successfully before and the 24h window has not elapsed, the fetch is skipped (logged as `not due`); if no fetch has ever succeeded, the reconnect is used to retry immediately.
  - When a fetch fails, the current local list is used for this check.
- The installed version and the last-fetch timestamp are kept in device preferences and preserved across refreshes.
- A model removed from the support list is retained locally and simply no longer receives updates.

## Usage

MMS is a C++ innerkit. System services can call it through the `MMSClient` singleton, for example:

```c++
#include "mms_client.h"
#include "mms_error_code.h"
#include "model_download_info.h"

using namespace OHOS::ModelManagerService;

// 1. Get the client singleton.
MMSClient &client = MMSClient::GetInstance();

// 2. Build the model info (only name is required).
ModelDownloadInfo info;
info.SetName("demo_model");

// 3. Check for an update (CheckUpdate is synchronous).
bool isUpdateAvailable = false;
int32_t ret = client.CheckUpdate(info, isUpdateAvailable);
if (ret == static_cast<int32_t>(MMSError::E_OK) && isUpdateAvailable) {
    // 4. Trigger the download. Download is asynchronous; E_OK only means the
    //    task was enqueued. Progress and results arrive via the status
    //    callback; this call does not block until the download completes.
    ret = client.Download(info);
}

// 5. Pause / resume / cancel as needed (again, only name is required).
// client.Pause(info);
// client.Resume(info);
// client.Cancel(info);

// 6. Query the install info (installInfo is an output parameter).
ModelDownloadInfo installInfo;
client.GetInstallInfo("demo_model", installInfo);
```

Register a status callback to observe download progress and install results:

```c++
#include "refbase.h"                  // sptr / MakeSptr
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

// sptr is OpenHarmony's reference-counted smart pointer (from refbase.h).
// The callback object must stay alive: the caller should hold a long-lived
// sptr member. Do not use a function-local variable and return immediately,
// otherwise the object is reclaimed and no further states are received.
sptr<IModelStatusCallback> callback = sptr<ModelStatusCallbackImpl>::MakeSptr();
client.RegisterStatusCallback(info, callback);

// Unregister the callback when it is no longer needed.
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
