# Model Manager Service

## Introduction

Model Manager Service (MMS) is a functional component of the OpenHarmony distributed data management subsystem. It runs as a System Ability (SA ID: 66524) and provides full life-cycle management of on-device AI models, including download, installation, update and pause/resume.

**Figure 1** Model Manager Service architecture

![Model Manager Service architecture](figures/model_management_architecture.png)

The modules are described below.

- **Framework layer (System API)**
  - **Client interface**: the entry point exposed as a System API. It wraps "check update / download / pause / resume / cancel / query install info / register status callback" and talks to the model manager SA over IPC; it carries no business logic itself.
- **System service layer (Model Manager Service)**
  - **File management**
    - **Config management**: manages the configuration information of the supported models; different config modes can be selected (local config or cloud config).
    - **Permission management**: verifies that the calling token holds the permission to access the model manager interfaces.
    - **Version cleanup**: after an update, version directories older than the installed one within the same major version are removed; at service start, model directories whose model is not in the model list are removed.
    - **Status management**: maintains the status of each model.
  - **Download management**
    - **Task scheduling**: schedules model download tasks.
    - **Progress reporting**: reports download progress, installation and other model states to the caller through callbacks.
    - **Decompression and installation**: verifies, decompresses and installs the downloaded package.
  - **Download interface abstraction layer**: defines a unified model-download capability interface that hides differences between download implementations.
  - **Download adapter layer**: the concrete download-adapter implementation (HTTPS download, breakpoint resume) lives in this repository under `framework/native/model_download_adapter/` and is compiled into `libmms_utils.z.so` together with the `mms_utils` target; no separate adapter SO is loaded at run time.
  - **DFX**: logging, exception and maintainability capabilities.

The SA runs in an independent process named `dcas_service`. It is started on demand when the system boot is complete, exits automatically after 60 seconds without a request (not while a download, an installation or an authorization request is in progress), and is started again on demand when a new request arrives.

## Scenarios

Typical usage scenarios of the Model Manager Service:

- **On-demand model download**: the system image ships without AI models preinstalled; services trigger the model's cloud download on demand through the model manager, keeping the system image small.
- **Model update**: installed models are updated to the latest cloud version in real time, without upgrading the system version.
- **Version cleanup**: when the service starts, model directories whose model is not in the model list are removed; after an update, the version directories older than the installed one within the same major version are removed. There is no usage-based aging deletion and no client interface for deleting an installed model.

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
│   └── native
│       ├── model_manager          # Download, file, config and status management
│       ├── model_auth_manager     # Download authorization
│       ├── model_download_adapter # Built-in HTTPS download adapter
│       └── model_utils            # Version utilities, preferences, XML parser
├── interfaces                 # Public interfaces
│   ├── adapter                # Download adapter interfaces
│   └── innerkits              # Native client interface (MMSClient)
├── client                     # Model manager client implementation
├── services                   # MMS SA implementation and IPC interfaces
├── lite_adapter               # Small-system (liteos_a) build and shims
├── test                       # Unit tests, fuzz tests and download samples
│   ├── demo                   # Download call samples
│   ├── unittest               # Unit tests
│   └── fuzztest               # Fuzz tests
├── utils                      # Utilities: zip, file, timer, crypto, etc.
├── patches                    # Pull requests of other repositories that this component depends on (patches.json)
├── model_manager_service.gni  # Component paths and build switches
├── bundle.json                # Component declaration (sub-components and test list)
└── BUILD.gn                   # Component build entry
```

## Inner Kit Interfaces

MMS exposes its capabilities to system services through the `MMSClient` singleton. Every method returns an `int32_t` error code: `E_OK` means the call was accepted, any other value indicates failure (see `mms_error_code.h` for the code definitions).

| Interface | Required fields | Return value / output semantics |
|---|---|---|
| `CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable)` | `modelInfo.name` | Only `name` is required as input. When an update is available, the service fills the candidate `version` and `path` of `modelInfo` from the support list and the installed version and sets its `status` to `NEED_UPDATE`; when there is no update, `version` is the installed version and the service leaves `path` and `status` unchanged. `modelSize` is not filled for HTTPS models. `isUpdateAvailable` is an output parameter: `true` means a newer version exists within the same major; a model that has never been downloaded is reported with the latest version as an update. |
| `Download(const ModelDownloadInfo &info)` | `info.name` | **Asynchronous**: `E_OK` only means the task was enqueued, not that the download finished. Progress and the final result are delivered through the callback registered with `RegisterStatusCallback`. |
| `DownloadByCaller(const ModelDownloadInfo &info, int32_t callerPid, uint32_t callerTokenId)` | `info.name`, `callerPid`, `callerTokenId` | Same download flow as `Download`. The two IDs only matter when a user authorization is needed (a model that also allows cellular networks and has not been authorized yet): the authorization dialog is shown for the application identified by `callerPid` and `callerTokenId`, i.e. the application on whose behalf the download is requested. `Download` uses the IPC caller for this purpose; `DownloadByCaller` takes them from its parameters. |
| `DownloadByAuth(const ModelDownloadInfo &info, DownloadAuthResult authResult)` | `info.name`, `authResult` | Download based on the authorization result: called after the user chooses. `authResult` is `AUTHORIZED` (consent, continue downloading) or `DENIED`. |
| `Pause(const ModelDownloadInfo &info)` | `info.name` | Pauses the download. The target version is resolved by the service from its stored list; the caller does not need to provide `version`. |
| `Resume(const ModelDownloadInfo &info)` | `info.name` | Resumes a paused download; only `name` is needed. |
| `Cancel(const ModelDownloadInfo &info)` | `info.name` | Cancels the download and removes its staged files. |
| `GetInstallInfo(const std::string &modelName, ModelDownloadInfo &info)` | `modelName` (a separate string parameter) | `info` is an output parameter; the service fills the installed `version`, `status`, install `path`, etc. |
| `RegisterStatusCallback(const ModelDownloadInfo &info, const sptr<IModelStatusCallback> &statusCallback)` | `info.name`, `statusCallback` (non-null) | Once registered, download/install state changes for the model are delivered to `statusCallback`. |
| `UnregisterStatusCallback(const ModelDownloadInfo &info)` | `info.name` | Removes the status callback registered by this caller for the model. |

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
| `extParam` | `std::string` | Reserved extension parameter. |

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
| `COPYING` | Copying. |
| `COPY_FAILED` | Copy failed. |
| `INSTALLING` | Installing. |
| `INSTALL_FAILED` | Install failed. |
| `WAITING_AUTH` | Waiting for the user's download authorization. Declared only: the download service never sets this status. While the authorization dialog is being shown, the download request returns `MANAGE_E_WAITING_AUTH` (28193023), and the user's decision is reported to the callback through its error code (`MANAGE_USER_AGREE` or `MANAGE_E_USER_DENIED`). |
| `COMPILING` | Model compiling. Declared only; no code of this repository sets it. |
| `COMPILE_FAILED` | Model compiling failed. Declared only; no code of this repository sets it. |

> These enums are defined in `model_download_info.h`. Values from `WAITING_AUTH` on are not accepted when a `ModelDownloadInfo` is received over IPC (`ReadFromParcel` rejects them).

### Common Error Codes

Error code values are `int32_t`. Frequently used error codes:

| Code | Name | Meaning |
| --- | --- | --- |
| 0 | `E_OK` | Success. |
| 1 | `E_FAULT` | Generic failure. |
| 28180480 | `E_NULL_POINTER` | Null pointer. |
| 28180481 | `E_INVALID_PARAM` | Invalid parameter. |
| 28180483 | `E_INIT_FAILED` | Initialization failed. |
| 28180484 | `E_NOT_INIT` | Service not initialized. |
| 28180490 | `E_MODEL_NOT_SUPPORT` | Model not supported. |
| 28180496 | `E_MODEL_NOT_FOUND` | Model file or directory not found (returned by file operations). |
| 28180498 | `E_WLAN_UNAVAILABLE` | WLAN unavailable. |
| 28180501 | `E_NO_PERMISSION` | No permission. |
| 28180507 | `E_HASH_MISMATCH` | SHA-256 mismatch. |
| 28180508 | `E_NO_MORE_TASKS` | All in-flight slots are taken (3 downloading + 2 waiting); the request is not queued and can be retried later. |
| 28192768 | `MANAGE_E_INVALID_MODEL_TYPE` | Invalid model type. |
| 28192770 | `MANAGE_E_MODEL_CONFIG_EMPTY` | Model config empty. |
| 28192771 | `MANAGE_E_MODEL_TYPE_NOT_FOUND` | The model is not in the configuration list (returned by `GetInstallInfo`). |
| 28192773 | `MANAGE_E_MODEL_NOT_PRE_INSTALL` | The model is listed but not installed (installed version `v0.0.0`); `GetInstallInfo` returns this code for such models. With the cloud configuration enabled, every listed model that has not been downloaded yet is in this state. |
| 28192801 | `MANAGE_E_MODEL_INSTALL_FAILED` | Model install failed. |

> The full list is in `common/include/mms_error_code.h`. On an IPC transport failure, low-level IPC codes may also be returned, e.g. `5` (`ERR_INVALID_DATA`, data/serialization error).

## Application Development Guide

Model management capabilities target **system application developers** (who consume the capabilities through the interface).

### API Entry

System applications integrate with the model management capabilities through the ArkTS system interface `@ohos.data.modelManager`:

```ts
import { modelManager } from '@kit.ModelManagerSystemKit';
```

> This module provides system APIs (since API version 26.1.0) and can only be called by system applications. It is recommended to use `canIUse` to check whether the device declares the `SystemCapability.DistributedDataManager.ModelManager` system capability before calling.
> The ArkTS interface details are documented in [openharmony/docs](https://gitcode.com/openharmony/docs/zh-cn/application-dev/reference/apis-model-manager-system-kit).
> The supported models can be viewed in the default model repository [openharmony-models/MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository), and new models can also be added in that repository.

### Interfaces and Permissions

The interfaces are protected by system permissions. Before executing, the service checks whether the calling token holds the permission required by the interface (`AccessTokenKit::VerifyAccessToken`; see `services/src/model_manager_service.cpp`):

| Permission | ArkTS interfaces (`@ohos.data.modelManager`) | `MMSClient` methods |
|---|---|---|
| `ohos.permission.DCAS_OTA_PERMISSION` | `checkModelUpdate`, `getInstallModelInfo`, `downloadModel`, `pauseDownload`, `resumeDownload`, `cancelDownload`, `onModelStatusChange`, `offModelStatusChange` | `CheckUpdate`, `GetInstallInfo`, `Download`, `Pause`, `Resume`, `Cancel`, `RegisterStatusCallback`, `UnregisterStatusCallback` |
| `ohos.permission.AUTH_MODEL_DOWNLOAD` | `downloadWithAuthorization` | `DownloadByCaller`, `DownloadByAuth` |
| `ohos.permission.DCAS_RUN_MODEL` | (none) | (none; the service interfaces `LoadModel`, `RunModel` and `UnloadModel` check this permission, but `MMSClient` does not expose them) |

> The ArkTS column lists the interfaces named in the public API reference; the `MMSClient` column lists the methods whose service-side implementation checks the permission in this repository.

### Sample

End-to-end ArkTS flow for a system application (subscribe status → query install info → check update and download → download control):

```ts
import { modelManager } from '@kit.ModelManagerSystemKit';
import { BusinessError } from '@kit.BasicServicesKit';

const MODEL_NAME: string = 'sample_model';
const MODEL_SYS_CAP: string = 'SystemCapability.DistributedDataManager.ModelManager';

// Status-change callback: keep the same reference so offModelStatusChange
// removes exactly this callback. Download progress and authorization /
// exception notifications are delivered only through this callback, never
// as Promise rejections.
const statusCallback = (info: modelManager.ModelStatusInfo): void => {
  console.info(`status: ${info.status}, progress: ${info.progress}`);
  switch (info.errorCode) {
    case 37004001: // Waiting for user authorization (informational)
      break;
    case 37004002: // User denied the download authorization
      console.warn('User denied the download authorization.');
      break;
    case 37004003: // User authorized the download (informational; the service resumes automatically)
      console.info('User authorized the download.');
      break;
    case 37003005: // Insufficient disk space during extraction
    case 37001002: // Download, copy or install failed
      console.error(`Model processing failed: ${info.errorCode}`);
      break;
    default:
      break;
  }
};

// Scenario A: subscribe status + query install info + check update and download.
async function updateFlow(): Promise<void> {
  if (!canIUse(MODEL_SYS_CAP)) {
    console.error('The device does not support the model manager.');
    return;
  }
  try {
    // 1. Subscribe to status changes first: progress and exceptions arrive only via the callback.
    modelManager.onModelStatusChange(MODEL_NAME, statusCallback);
    // 2. Query the version, status and path of the installed model.
    const info: modelManager.ModelStatusInfo = await modelManager.getInstallModelInfo(MODEL_NAME);
    // 3. Check whether a newer version exists within the same major; download if so
    //    (downloadModel only enqueues the request).
    const modelInfo: modelManager.ModelInfo = { modelName: MODEL_NAME };
    if (await modelManager.checkModelUpdate(modelInfo)) {
      await modelManager.downloadModel(modelInfo);
    }
    // 4. Control the download task as the business requires.
    // await modelManager.pauseDownload(modelInfo);
    // await modelManager.resumeDownload(modelInfo);
    // await modelManager.cancelDownload(modelInfo);
  } catch (err) {
    const error = err as BusinessError;
    console.error(`Code: ${error.code}, message: ${error.message}`);
  } finally {
    // 5. Unsubscribe when the business exits.
    modelManager.offModelStatusChange(MODEL_NAME, statusCallback);
  }
}
```

> A complete native C++ client sample is available at `test/demo/mms_download_demo.cpp`.

## System Development Guide

### Building

This component belongs to the OpenHarmony build system and is built in the `distributeddatamgr` subsystem. Run the following commands from the repository root (the code directory checked out by `repo`, for example after `repo sync`).

Build the component (service + client library + configs):

```bash
./build.sh --product-name wukong100 -ccache --build-target model_manager_service
```

Build the tests and the demo programs (the `test` list of `bundle.json`: the unit tests of the model manager, of the download adapter and of the client, the fuzz tests and the demo programs):

```bash
./build.sh --product-name wukong100 -ccache --build-target model_manager_service_test
```

> `wukong100` is the OpenHarmony standard-system product name used in the examples of this document; it is not a hard requirement. When building for another standard-system product (such as `rk3568`), replace `--product-name` with the corresponding product name.

The download adapter is built together with this repository: its sources are under `framework/native/model_download_adapter/` and are compiled into the `mms_utils` target (output `libmms_utils.z.so`); no separate adapter has to be built. To build only that library:

```bash
./build.sh --product-name wukong100 -ccache --build-target mms_utils
```

### Cloud Repository and Deployment Config

The device defines the cloud server through a read-only descriptor preinstalled with the image, `/system/etc/cloud_config/mms_cloud_server.json`:

```json
{
  "serverBaseUrl": "https://gitcode.com/api/v5/repos/openharmony-models/MMS_Model_Repository/raw/"
}
```

The service pulls the support list and resolves packages against this single `serverBaseUrl` (see "Constraints and Limitations" for the single-server limitation). The server-side directory-format contract (descriptor, directory layout, `support_models.json`, `version.json`, model package and version rules) is maintained by the model repository:

- **Model repository (config and integration guide)**: [openharmony-models/MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository)

### Custom Extensions: Model Config and Download Method

Trimmable / replaceable scope:

- **Download adapter directory**: the default implementation lives in this repository under `framework/native/model_download_adapter/` and is compiled into `libmms_utils.z.so` (output of the `mms_utils` target); there is no separate `libmms_download_adapter.z.so` loaded at run time. The service calls the factory symbols `CreateModelDownloadAdapter` / `DestroyModelDownloadAdapter` directly through `MmsExtendLoader` to obtain the adapter instance, which implements the unified download interface defined in `interfaces/adapter/i_model_download_adapter.h` (cross-boundary data types are in `interfaces/adapter/model_download_types.h`). To use a private protocol/channel, replace the implementation under that directory and keep the factory symbol names and the interface contract unchanged; the rest of the service needs no change.
- **Capability trimming**: the download adapter has no build switch of its own; the adapter and its factory are compiled into `mms_utils`, and the service obtains the adapter by calling the factory directly. If a replaced factory returns null, the service still starts and logs a warning, but no download backend is available and download operations return an error.
- **Extend model config**: new config sources can be added through the unified interface surface under `interfaces/adapter/`. Enums such as `modelType` can be extended as needed, while the interface contract (the factory symbol strings, directory structure and the `mms_adapter_interface` target) must remain unchanged.

> Note: the online-download capability of the model manager service is provided by the adapter layer above, which is deployed together with `libmms_utils.z.so`. When no download adapter is available at service start, the service still starts and installed models can still be queried, but download operations return an error.

## Constraints and Limitations

The following constraints apply to the current version; each item reflects the actual code behavior:

| Area | Constraint |
|---|---|
| Failure retry | A failed transfer ends in `DOWNLOAD_FAILED`; there is no automatic retry with backoff. Recovery requires an explicit client `Resume`/`Download` or a system event (Wi-Fi reconnect) that re-triggers the pending task. When the network interface is switched off during a transfer (for example by turning the Wi-Fi switch off), the transfer is treated as failed: the task ends in `DOWNLOAD_FAILED` (28192803), the part file downloaded so far is kept, and the download continues from the breakpoint when the application requests it again (a HTTPS model then needs a Wi-Fi connection). |
| Model package integrity | Only model-package ZIP SHA-256 checksum verification is performed; there is no package signature/certificate verification. The checksum and the package come from the same cloud repository, so this protects against transport corruption, not against a compromised source. A model package is not installed without a checksum: the checksum of a cloud model is the `checksum` field of its version descriptor (`version.json`). When the descriptor cannot be obtained, the package is not requested and the download is reported as `DOWNLOAD_FAILED` (28192803); when the descriptor is obtained but carries no `checksum`, the package is not requested either and the result is reported as `INSTALL_FAILED` (28192801). A model of another update type (verified by the service) whose adapter provides no checksum is not installed either (`INSTALL_FAILED`). |
| Concurrency | The number of tasks downloading at the same time and the capacity of the waiting queue are compile-time constants: 3 downloading (`MAX_CONCURRENT_DOWNLOADS`) and 2 waiting (`MAX_WAITING_DOWNLOADS`), 5 in flight in total; they are not runtime-configurable. When all 5 are in flight, a `Download` request for another model returns `E_NO_MORE_TASKS` (28180508) synchronously: the request is not queued and opens no network connection, and the counts of the existing tasks do not change. Calling `Download` again for a model that is already downloading or already waiting returns `E_OK` (idempotent acceptance): no additional waiting slot is taken and the existing task is neither restarted nor interrupted. A task parked by a network loss (`DOWNLOAD_PAUSED`) is accepted the same way: when the repeated request finds its network condition met (a HTTPS model needs a Wi-Fi connection) the task is queued again and resumes from its stored offset as soon as one of the 3 download slots is free (at once when a slot is free); otherwise it stays parked and the request returns `E_OK`. Waiting tasks start in acceptance order: when one download ends, the earliest accepted waiting task starts automatically. The idempotent acceptance and the synchronous overload rejection are controlled by the build switch `mms_use_concurrent_download_queue` (enabled by default); when it is disabled, 3 downloads still run concurrently, but there is no synchronous overload rejection and the number of waiting tasks is unlimited. The switch applies to the standard system only; on small (lite) systems the feature is always enabled. When all in-flight slots are taken, `Resume` for a paused or failed model also returns `E_NO_MORE_TASKS` (28180508). Triggered downloads that the SDK re-submits on its own are subject to the same limit; a rejected model has to be requested again by the application through `Download`. |
| Cloud configuration management | The cloud support list (`support_models.json`) is fetched only while Wi-Fi is connected. The service itself runs no periodic refresh; a fetch is triggered in two situations only: service start (immediately when the local configuration is missing, otherwise subject to the 24-hour minimum interval) and a `CheckUpdate` call from a client (subject to the same 24-hour minimum interval, so it is not repeated within that period). One source of such calls is the client SDK: while the client process is alive, `MMSClient` calls `CheckUpdate` every 12 hours for every model whose status callback is registered, and reports an available update to that callback. Without Wi-Fi the refresh is skipped and no network request is made. There is a single configuration source, the `serverBaseUrl` in `mms_cloud_server.json`; multiple configuration sources are not supported. A list that is invalid as a whole (not JSON, or without the `modellist` array) is rejected and the existing configuration is kept; an invalid entry (missing a required field or with an unsupported type) is ignored on its own. Until the first successful fetch, the local built-in configuration serves as the query baseline. A failed fetch or parse is not retried automatically; it waits for the next refresh trigger. `install_models.json` in the sandbox is updated atomically (backup, write, restore, cleanup); after an interrupted write the next initialization restores the previous complete content. |
| Breakpoint resume | Recovery has two levels. After an interrupted transfer the downloaded part is kept (`<model>.zip.part`) and the download resumes automatically when the network recovers while the service is alive (Wi-Fi reconnects); a parked download also continues when the application requests it again (`Download`/`Resume`; a HTTPS model then needs a Wi-Fi connection). After a service restart the service itself resumes nothing; the download continues from the breakpoint when the client triggers it again (`Download`/`Resume`). The client SDK adds one behaviour on top: while the client process is alive and the download was not paused or cancelled by the client, the SDK submits the download again about 10 seconds after the service died (at most 3 times per model); the service is loaded on demand and continues from the breakpoint. When the server does not accept the resume offset (it ignores the Range request or answers 416), the part file is dropped and the package is downloaded again from zero within the same download. HTTPS downloads run only while Wi-Fi is connected, and no network connection is opened without Wi-Fi: for a Wi-Fi-only model the request is accepted (`E_OK`) and parked, and starts automatically once Wi-Fi is back; for a model that also allows cellular networks, `Download` returns `E_WLAN_UNAVAILABLE` (28180498) synchronously. The SHA-256 checksum of the whole package is the only check that closes a download: when the package assembled from a resumed transfer fails the checksum, it is downloaded once more from zero within the same download; when a complete package still fails, `INSTALL_FAILED` is reported (the model does not become `READY`) and the package file is removed. The validity of the model configuration and of the checksum is guaranteed by the vendor; the service performs no signature verification. `CheckModelInfo` and `RegisterAutoUpgrade` of `IModelDownloadAdapter` are not supported by the HTTPS adapter (the interfaces are kept, there is no corresponding capability). |
| Network condition | There is no WLAN auto-download switch and the service reads no setting for it: a download request is executed directly once Wi-Fi is connected (see "Breakpoint resume"). The error code `E_WLAN_SWITCH_CLOSE` (28180499) is kept as a reserved value and is never returned. |
| Cloud server | `mms_cloud_server.json` contains a single `serverBaseUrl`; the support list, version descriptors and packages are all fetched from this single address. |
| Observation | `GetInstallInfo` reports only installed models; intermediate states (`DOWNLOADING`, `DOWNLOAD_PAUSED`) are observable only through the registered status callback. A successful `Cancel` and a no-update `Download` push no callback event. |

## Logs

The service process is named `dcas_service`, and the business hilog tag is
`model_manager_service`:

```bash
hilog | grep model_manager_service
```

## Related Repositories

**Distributed Data Management Subsystem**

- [model_download_adapter](https://gitcode.com/openharmony-sig/distributeddatamgr_model_download_adapter) (download adapter repository, listed for reference; the download adapter used by this component is built into this repository under `framework/native/model_download_adapter/`)

**Model Repository**

- [MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository)
