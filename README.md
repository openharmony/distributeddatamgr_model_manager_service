# Model Manager Service

## Introduction

Model Manager Service (MMS) is a functional component of the OpenHarmony distributed data management subsystem. It runs as a System Ability (SA ID: 66524) and provides full life-cycle management of on-device AI models, including download, installation, update and pause/resume.

**Figure 1** Model Manager Service architecture

![Model Manager Service architecture](figures/model_manager_service_architecture.png)

The modules are described below.

- **Framework layer (innerkit)**
  - **Client interface**: the C++ innerkit entry point. It wraps "check update / download / pause / resume / cancel / query install info / register status callback" and talks to the MMS SA over IPC; it carries no business logic itself.
- **System service layer (Model Manager Service)**
  - **Config manager**: manages the support list and installed versions, selects the config backend (local list or built-in HTTPS cloud list), and periodically fetches and merges the cloud list.
  - **File manager**: maintains model configs, install directories and installed files, validates the call state, and orchestrates the "check update -> download -> extract & install" flow.
  - **Download manager**: queues and serializes download tasks, handles pause/resume/cancel, and reports download progress and install state to the caller through callbacks.
  - **Download interface abstraction layer**: a unified `IModelDownloadAdapter` interface that hides differences between download implementations.
  - **Download adapter layer**: the concrete download implementation. The service default is the built-in HTTPS adapter; device vendors may also ship their own adapter SO through this interface.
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

> `wukong100` is the OpenHarmony standard-system product name used by default in this repo; it is not a hard requirement. When building for another standard-system product (such as `rk3568`), replace `--product-name` with the corresponding product name.

The service downloads models over built-in HTTPS and reads its server address from the cloud descriptor shipped in the image; no separate download component is required.

## Available Interfaces

MMS exposes its capabilities to system services through the `MMSClient` singleton. Every method returns an `int32_t` error code: `E_OK` means the call was accepted, any other value indicates failure (see `mms_error_code.h` for the code definitions).

| Interface | Required fields | Return value / output semantics |
|---|---|---|
| `CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable)` | `modelInfo.name` | Only `name` is required as input. During the check the service fills `modelInfo` (candidate `version`, `status`, `modelSize`, etc.). `isUpdateAvailable` is an output parameter: `true` means a newer version exists within the same major. |
| `Download(const ModelDownloadInfo &info)` | `info.name` | **Asynchronous**: `E_OK` only means the task was enqueued, not that the download finished. Progress and the final result are delivered through the callback registered with `RegisterStatusCallback`. |
| `DownloadByCaller(const ModelDownloadInfo &info, int32_t callerPid, uint32_t callerTokenId)` | `info.name`, `callerPid`, `callerTokenId` | **Authorized-download entry**, used by trusted callers such as the auth dialog: carries the final business caller's PID and tokenId; the service performs the cellular-traffic authorization check under that identity and triggers the download. Also asynchronous; progress is delivered via the status callback. Protected by `ohos.permission.AUTH_MODEL_DOWNLOAD`. |
| `DownloadByAuth(const ModelDownloadInfo &info, DownloadAuthResult authResult)` | `info.name`, `authResult` | **Reports the user's authorization result**, called by the auth dialog after the user chooses. `authResult` is `AUTHORIZED` (consent, continue downloading) or `DENIED`. Protected by `ohos.permission.AUTH_MODEL_DOWNLOAD`. |
| `Pause(const ModelDownloadInfo &info)` | `info.name` | Pauses the download. The target version is resolved by the service from its stored list; the caller does not need to provide `version`. |
| `Resume(const ModelDownloadInfo &info)` | `info.name` | Resumes a paused download; only `name` is needed. |
| `Cancel(const ModelDownloadInfo &info)` | `info.name` | Cancels the download and removes its staged files. |
| `GetInstallInfo(const std::string &modelName, ModelDownloadInfo &info)` | `modelName` (a separate string parameter) | `info` is an output parameter; the service fills the installed `version`, `status`, install `path`, etc. |
| `RegisterStatusCallback(const ModelDownloadInfo &info, const sptr<IModelStatusCallback> &statusCallback)` | `info.name`, `statusCallback` (non-null) | Once registered, download/install state changes for the model are delivered to `statusCallback`. |
| `UnregisterStatusCallback(const ModelDownloadInfo &info)` | `info.name` | Removes the status callback registered by this caller for the model; the service also drops the callback reference it holds. |

> `ModelDownloadInfo` has 8 fields: `name / path / version / status / isEnabled / progress / modelSize / extParam`. Callers only need to fill the fields listed under "Required fields"; the rest are resolved or filled by the service and need not be preset.

### `ModelDownloadInfo` Fields

| Field | Type | Description |
| --- | --- | --- |
| `name` | `std::string` | Model name; the unique identifier across the whole flow; non-empty. |
| `path` | `std::string` | Absolute path of the installed model; empty when not installed. |
| `version` | `std::string` | Version, three segments `v<major>.<minor>.<patch>`; `v0.0.0` when never installed. |
| `status` | `ModelStatus` | Deployment status; see the enum below. |
| `isEnabled` | `bool` | Whether the model entry is enabled (maps to `enable` in the list). |
| `progress` | `uint8_t` | Download progress percentage, 0–100. |
| `modelSize` | `uint64_t` | Package size in **bytes** (raw byte count, not KB/MB). |
| `extParam` | `std::string` | Vendor extension parameter, passed through as a string (may be JSON) and interpreted by the adapter. |

### `ModelStatus` Enum

Deployment status (download/install flow):

| Value | Meaning |
| --- | --- |
| `UNKNOWN` (0) | Unknown/initial. |
| `READY` | Ready. |
| `UNDOWNLOADED` | Not downloaded. |
| `DOWNLOADING` | Downloading. |
| `DOWNLOAD_FAILED` | Download failed. |
| `DOWNLOAD_PAUSED` | Download paused. |
| `NEED_UPDATE` | An update is available. |
| `COPYING` | Copying/transferring. |
| `COPY_FAILED` | Copy failed. |
| `INSTALLING` | Installing. |
| `INSTALL_FAILED` | Install failed. |
| `WAITING_AUTH` | Waiting for user authorization. |
| `COMPILING` | Compiling. |
| `COMPILE_FAILED` | Compile failed. |

> These enums are defined in `interfaces/innerkits/model_download_info.h`.

### Common Error Codes

Error codes are `int32_t` and use a segmented scheme: `MMS_ERR_OFFSET(0x01AE0000) + layer offset + sequence`. Layer offsets are divided on a 12-bit boundary:

| Layer | Offset | Segment base |
| --- | --- | --- |
| COMMON | `0x0000` | 28180480 |
| SERVICE | `0x1000` | 28184576 |
| SCHEDULE | `0x2000` | 28188672 |
| MANAGE | `0x3000` | 28192768 |
| ADAPTER | `0x4000` | 28196864 |

Frequently used error codes:

| Code | Name | Meaning |
| --- | --- | --- |
| 0 | `E_OK` | Success. |
| 1 | `E_FAULT` | Generic failure. |
| 28180480 | `E_NULL_POINTER` | Null pointer. |
| 28180481 | `E_INVALID_PARAM` | Invalid parameter. |
| 28180483 | `E_INIT_FAILED` | Initialization failed. |
| 28180484 | `E_NOT_INIT` | Service not initialized. |
| 28180490 | `E_MODEL_NOT_SUPPORT` | Model not supported. |
| 28180496 | `E_MODEL_NOT_FOUND` | Model not found (`GetInstallInfo` returns this "not installed" semantics when the model is not installed). |
| 28180499 | `E_WLAN_UNAVAILABLE` | WLAN unavailable. |
| 28180502 | `E_NO_PERMISSION` | No permission. |
| 28180508 | `E_HASH_MISMATCH` | SHA-256 mismatch. |
| 28184576 | `SERVICE_E_IPC_WRITE_FAILED` | IPC write failed (start of SERVICE segment). |
| 28184580 | `SERVICE_E_IPC_RESPOND_FAILED` | IPC respond failed. |
| 28192768 | `MANAGE_E_INVALID_MODEL_TYPE` | Invalid model type (start of MANAGE segment). |
| 28192770 | `MANAGE_E_MODEL_CONFIG_EMPTY` | Model config empty. |
| 28192883 | `MANAGE_E_MODEL_INSTALL_FAILED` | Model install failed. |

> Codes 1–12 are consecutive sequence numbers within the COMMON segment; the full list is in `common/include/mms_error_code.h`. On an IPC transport failure, low-level IPC codes may also be returned, e.g. `5` (`ERR_INVALID_DATA`, data/serialization error).

## Permission and Authorization

Model download interfaces are protected by a system permission. Each interface verifies the calling token's permission before executing:

| Permission | Associated interfaces |
|---|---|
| `ohos.permission.DCAS_OTA_PERMISSION` | `Download`, `CheckUpdate`, `Pause`, `Resume`, `Cancel`, `GetInstallInfo`, `RegisterStatusCallback`, `UnregisterStatusCallback` |
| `ohos.permission.AUTH_MODEL_DOWNLOAD` | `DownloadByCaller`, `DownloadByAuth` |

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
  - When a fetch fails, the current local list is used for this check.
- The installed version and the last-fetch timestamp are kept in device preferences and preserved across refreshes.
- A model removed from the support list is retained locally and simply no longer receives updates.

### HTTP Transport Conventions

Beyond the directory layout above, the server must meet the following transport-level requirements (matching the built-in HTTPS adapter):

- **HTTPS is required.** The certificate must be issued by a CA trusted by the device. For a self-signed certificate, provision the corresponding root CA on the device first, otherwise the TLS handshake fails.
- **Package download must support `Range` requests**: on resume the client sends `Range: bytes=<start>-`; the server returns `200` for full content and `206` for partial content. If the server ignores `Range` and returns a full `200` for a resume request, the client discards existing bytes and restarts from scratch (functional, but resume is lost).
- Redirects are allowed: the client follows up to 5 redirects (`3xx` + `Location`).
- A `4xx/5xx` status code is treated as a failed request.
- The list and version descriptor are parsed as JSON (UTF-8). The client does not strictly validate `Content-Type`, but it is recommended to serve the list as `application/json` and the package as `application/zip`.

## Vendor Download Adapter

The service uses the built-in HTTPS download channel by default. To use a private protocol/download channel, a device vendor can plug in an **optional extension adapter SO**. Enablement is determined solely by the SO's presence: it is loaded when present; when absent the service runs normally with built-in HTTPS only. **There is no extra JSON switch field.**

### 1. SO Name and Location

- Fixed file name: `libmms_extend.z.so` (the service calls `dlopen` with this exact name at startup; it cannot be customized).
- Place it in the device's dynamic-library search path (a system library directory such as `/system/lib64/`) so it can be `dlopen`ed directly.
- The built-in HTTPS adapter is compiled directly into the service and does not go through this SO. When the SO is missing, the log prints "Adapter SO not found, built-in HTTP download only", which is expected.

### 2. Factory Symbols to Export

The SO creates/destroys adapter objects through C-style factory symbols; their signatures must match the loader side (ABI contract):

| Symbol | Signature | Required |
| --- | --- | --- |
| `CreateModelDownloadAdapter` | `IModelDownloadAdapter*()` | Required when providing a download adapter |
| `DestroyModelDownloadAdapter` | `void(IModelDownloadAdapter*)` | Recommended, for release |
| `CreateModelRuntimeAdapter` | `IModelRuntimeAdapter*()` | Can be omitted for a download-only adapter |
| `DestroyModelRuntimeAdapter` | `void(IModelRuntimeAdapter*)` | Paired with the create symbol |

Factory symbols must be exported with `extern "C"` to avoid C++ name mangling. A missing symbol only produces a warning and does not affect other capabilities.

### 3. Implement the Download Adapter Interface

A download adapter must implement all pure virtual methods in `interfaces/adapter/i_model_download_adapter.h`:

- `CheckModelInfo`: queries available versions and fills `ModelVersionInfo` (including `pluginVersionCode`, `pluginChecksum`, `pluginPackageSize`, etc.).
- `Download`: performs the download and reports progress and `ModelUpgradeStatus` via `ModelDownloadCallback`.
- `Pause` / `Cancel` / `Delete`: pause, cancel, and delete the download.
- `Install`: installs the provided packages (as fds).
- `GetUpdateInfo`: fills `ModelDownloadInfo`.
- `RegisterAutoUpgrade` / `RegisterDownloadCallback`: auto-upgrade registration and callback registration.
- `GetAuthAppName`: returns the application name hosting the authorization dialog.

> To also take over model load/inference, implement `interfaces/adapter/i_model_runtime_adapter.h` (`LoadModelInstance` / `RunModelInstance` / `UnloadModelInstance`, etc.) and export `CreateModelRuntimeAdapter`.

### 4. About `libmms_adapter_interface.z.so`

`libmms_adapter_interface.z.so` is an **interface/IPC support library** produced by this repo (IDL-generated stubs/proxies, etc.). It is neither the default download implementation nor the object vendors should replace. Vendor extensions should provide a separate `libmms_extend.z.so` and link/include the interface headers above; do not modify the interface library.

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
