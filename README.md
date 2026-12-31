# Model Manager Service

## Introduction

Model Manager Service (MMS) is a functional component of the OpenHarmony distributed data management subsystem. It runs as a System Ability (SA ID: 66524) and provides full life-cycle management of on-device AI models, including download, installation, update and pause/resume.

**Figure 1** Model Manager Service architecture

![Model Manager Service architecture](figures/model_management_architecture.png)

The modules are described below.

- **Framework layer (System API)**: the client interface exposed as a System API. It wraps "check update / download / pause / resume / cancel / query install info / register status callback" and communicates with the model manager SA over IPC; it carries no business logic.
- **System service layer (Model Manager Service)**
  - **File management**: manages the configuration information of the supported models, with selectable config modes (config management); verifies that the calling token holds the permission to access the model manager interfaces (permission management); removes stale/redundant model version files (aging cleanup); maintains the status of each model (status management).
  - **Download management**: schedules model download tasks (task scheduling); reports download progress, installation and other model states to the caller through callbacks (progress reporting); verifies, decompresses and installs the downloaded package (decompression and installation).
  - **Download interface abstraction layer**: defines a unified model-download capability interface that hides differences between download implementations.
  - **Download adapter layer**: the concrete download-adapter implementation is not built into the model manager; it is located in a separate component (`model_download_adapter`, packaged as `libmms_download_adapter.z.so`) and is loaded by the model manager service at run time.
  - **DFX**: logging, exception and maintainability capabilities.

The SA runs in an independent process named `dcas_service`. It starts with the system, exits automatically after being idle for 30 seconds, and is started again on demand when a new request arrives.

## Scenarios

Typical usage scenarios of the Model Manager Service:

- **On-demand model download**: the system image ships without AI models preinstalled; services trigger the model's cloud download on demand through the model manager, keeping the system image small.
- **Model update**: installed models are updated to the latest cloud version in real time, without upgrading the system version.
- **Authorized download**: after obtaining the user's consent in its own authorization dialog, the business starts the download through `downloadWithAuthorization` (`DownloadByAuth` on the native side) with the authorization result.
- **Download control**: the business pauses, resumes or cancels download tasks as needed and tracks progress and results through the status callback.
- **Aging deletion**: for installed models that remain unused for a long time, the business can actively clean them up on demand, or they are cleaned up automatically on a periodic basis.

## Directory Structure

```text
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
│   └── innerkits             # Native client interface (MMSClient)
├── client                     # Model manager client implementation
├── services                   # MMS SA implementation and IPC interfaces
├── lite_adapter               # Small-system (liteos_a) build and shims
├── test                       # Unit tests, fuzz tests and download samples
│   ├── demo                   # Download call samples
│   ├── unittest               # Unit tests
│   └── fuzztest               # Fuzz tests
└── utils                      # Utilities: zip, file, timer, crypto, etc.
```

## Inner Kit Interfaces

MMS exposes its capabilities to system services through the `MMSClient` singleton. Every method returns an `int32_t` error code: `E_OK` means the call was accepted, any other value indicates failure (see `mms_error_code.h` for the code definitions).

| Interface | Required fields | Return value / output semantics |
|---|---|---|
| `CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable)` | `modelInfo.name` | Only `name` is required as input. During the check the service fills `modelInfo` (candidate `version`, `status`, `modelSize`, etc.). `isUpdateAvailable` is an output parameter: `true` means a newer version exists within the same major. |
| `Download(const ModelDownloadInfo &info)` | `info.name` | **Asynchronous**: `E_OK` only means the task was enqueued, not that the download finished. Progress and the final result are delivered through the callback registered with `RegisterStatusCallback`. |
| `DownloadByAuth(const ModelDownloadInfo &info, DownloadAuthResult authResult)` | `info.name`, `authResult` | Downloads according to the authorization result reported by the business. The business calls it after obtaining the user's choice in its own authorization dialog. `authResult` takes one of the following values. `AUTHORIZED`: consent; the service records the authorization and downloads over Wi-Fi and cellular. `AUTHORIZED_WLAN`: consent; downloads over Wi-Fi only, regardless of the WLAN auto-download switch. `DENIED`: refusal; the service removes the existing authorization of the model, notifies the business and downloads nothing. The authorization is held in the model manager service memory only and is lost when the service restarts; the SDK auto-resume rules are described in [Constraints and Limitations](#constraints-and-limitations). No consent is reported back to the business; model-state and network checks return their error code synchronously and the download task runs asynchronously. |
| `Pause(const ModelDownloadInfo &info)` | `info.name` | Pauses the download. The target version is resolved by the service from the support list; the caller does not need to provide `version`. |
| `Resume(const ModelDownloadInfo &info)` | `info.name` | Resumes a paused or failed download. It can be called when the model status is `DOWNLOAD_PAUSED`, `DOWNLOAD_FAILED`, `COPY_FAILED` or `INSTALL_FAILED`; only `name` is needed. When the network configured for the model is unavailable the call fails with the network error code (`E_WLAN_UNAVAILABLE` / `E_NETWORK_UNAVAILABLE`) and the download stays paused. |
| `Cancel(const ModelDownloadInfo &info)` | `info.name` | Cancels the download and removes its staged files. After a copy or install failure the request also succeeds and removes the package downloaded by that attempt. When the cancel changes the model status, the business receives one status callback event carrying the restored status and error code 0; a READY restored this way is not an install completion. |
| `GetInstallInfo(const std::string &modelName, ModelDownloadInfo &info)` | `modelName` (a separate string parameter) | `info` is an output parameter; the service fills the installed `version`, `status`, install `path`, etc. |
| `GetModelList(std::vector<ModelDownloadInfo> &infos)` | — | `infos` is an output list; the service fills one entry per model delivered through OTA download (update type `updateType` is `PLUGIN`, i.e. models delivered through the OTA plugin channel). Cloud ROM, HTTPS and ROM-preinstalled models are excluded; not-yet-downloaded models are returned with status `UNDOWNLOADED` and `modelSize` 0. |
| `CleanModel(const ModelDownloadInfo &info)` | `info.name` | Deletes the whole `models/<modelName>/` directory (including residual version directories), removes the OTA config entry, clears the install-size / install-version records and converges the status to `UNDOWNLOADED`. Refused (`E_MODEL_IN_USE`) while the model directory is held by a loaded runtime. |
| `RegisterStatusCallback(const ModelDownloadInfo &info, const sptr<IModelStatusCallback> &statusCallback)` | `info.name`, `statusCallback` (non-null) | Once registered, download/install state changes for the model are delivered to `statusCallback`. |
| `UnregisterStatusCallback(const ModelDownloadInfo &info)` | `info.name` | Removes the status callback registered by this caller for the model. A model that is not registered in any config is rejected with `E_MODEL_NOT_FOUND`. |

> **Note**: `ModelDownloadInfo` has 9 fields: `name / path / version / status / isEnabled / progress / modelSize / modelId / extParam`. Callers only need to fill the fields listed under "Required fields"; the rest are resolved or filled by the service and need not be preset.

### ModelDownloadInfo Fields

| Field | Type | Description |
| --- | --- | --- |
| `name` | `std::string` | Model name; the unique identifier across the whole flow; non-empty. |
| `path` | `std::string` | Absolute path of the installed model; empty when not installed. |
| `version` | `std::string` | Version, three segments `v<major>.<minor>.<patch>`; `v0.0.0` when never installed. |
| `status` | `ModelStatus` | Deployment status; see the enum below. |
| `isEnabled` | `bool` | Whether the model entry is enabled (maps to `enable` in the list). |
| `progress` | `uint8_t` | Download progress percentage, 0–100. |
| `modelSize` | `uint64_t` | Package size in B (bytes; raw count, not KB/MB). |
| `modelId` | `std::string` | Model identifier from the model list; filled by the service. |
| `extParam` | `std::string` | Reserved extension parameter. |

### ModelStatus Enum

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

> **Note**: these enums are defined in `model_download_info.h`.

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
| 28180496 | `E_MODEL_NOT_FOUND` | Model not found (`GetInstallInfo` returns this "not installed" semantics when the model is not installed). |
| 28180498 | `E_WLAN_UNAVAILABLE` | Wi-Fi unavailable. |
| 28180502 | `E_NO_PERMISSION` | No permission. |
| 28180508 | `E_HASH_MISMATCH` | SHA-256 mismatch. |
| 28192768 | `MANAGE_E_INVALID_MODEL_TYPE` | Invalid model type. |
| 28192770 | `MANAGE_E_MODEL_CONFIG_EMPTY` | Model config empty. |
| 28192883 | `MANAGE_E_MODEL_INSTALL_FAILED` | Model install failed. |

> **Note**: the full list is in `common/include/mms_error_code.h`. On an IPC transport failure, low-level IPC codes may also be returned, e.g. `5` (`ERR_INVALID_DATA`, data/serialization error).

## Application Development Guide

Model management capabilities target system application developers (who consume the capabilities through the interface).

### API Entry

System applications integrate with the model management capabilities through the ArkTS system interface `@ohos.data.modelManager`:

```ts
import { modelManager } from '@kit.ModelManagerSystemKit';
```

> **Note**: this module provides system APIs (since API version 26.1.0) and can only be called by system applications. Use `canIUse` to check whether the device declares the `SystemCapability.DistributedDataManager.ModelManager` system capability before calling. The ArkTS interface details are documented in [openharmony/docs](https://gitcode.com/openharmony/docs/zh-cn/application-dev/reference/apis-model-manager-system-kit). The supported models can be viewed in the default model repository [openharmony-models/MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository), and new models can also be added in that repository.

### Interfaces and Permissions

Model download interfaces are protected by system permissions. Before executing, the service verifies the calling token's permissions, and whether the caller is a system application or a system service:

| Permission | Associated interfaces |
|---|---|
| `ohos.permission.AUTH_MODEL_DOWNLOAD` | `getModelList`, `downloadModel`, `checkModelUpdate`, `pauseDownload`, `resumeDownload`, `cancelDownload`, `getInstallModelInfo`, `onModelStatusChange`, `offModelStatusChange`, `reportModelUsage`, `downloadWithAuthorization` |
| `ohos.permission.DELETE_MODEL_FILE` | `cleanModel` |

> **Note**: on the native (`MMSClient`) side, `GetModelList` and the download/query family are protected by `ohos.permission.AUTH_MODEL_DOWNLOAD`; `CleanModel` requires `ohos.permission.DELETE_MODEL_FILE` only.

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
      console.error(`User denied the download authorization, code: ${info.errorCode}`);
      break;
    case 37004003: // User authorized the download (informational; the service resumes automatically)
      console.info('User authorized the download.');
      break;
    case 37003004: // Network unavailable: the download waits for the network and continues when it is back
    case 37003006: // WLAN unavailable: same for Wi-Fi-only models
      console.warn(`Download waiting for the network: ${info.errorCode}`);
      break;
    case 37003005: // Insufficient disk space during extraction
    case 37001002: // Download, copy or install failed
      console.error(`Model processing failed, code: ${info.errorCode}`);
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

> **Note**: a complete native C++ client sample is available at `test/demo/mms_download_demo.cpp`.

## System Development Guide

### Building

This component belongs to the OpenHarmony build system and is built in the `distributeddatamgr` subsystem. Run the following commands from the OpenHarmony source root, which is the directory produced by `repo sync` and where `build.sh` is located.

Build the component (service + client library + configs):

```bash
./build.sh --product-name wukong100 -ccache --build-target model_manager_service
```

Build the test cases (unit tests + fuzz tests):

```bash
./build.sh --product-name wukong100 -ccache --build-target model_manager_service_test
```

> **Note**: `wukong100` is the OpenHarmony standard-system product name used by default in this repo; it is not a hard requirement. When building for another standard-system product (such as `rk3568`), replace `--product-name` with the corresponding product name.

The concrete download adapter implementation is provided by the separate `model_download_adapter` component, which produces the `libmms_download_adapter.z.so` loaded at run time:

```bash
./build.sh --product-name wukong100 -ccache --build-target model_download_adapter
```

Default product images include both components.

### Cloud Repository and Deployment Config

The device defines the cloud server through a read-only descriptor preinstalled with the image, `/system/etc/cloud_config/mms_cloud_server.json`:

```json
{
  "serverBaseUrl": "https://gitcode.com/api/v5/repos/openharmony-models/MMS_Model_Repository/raw/"
}
```

The service pulls the support list (the `support_models.json` file in the cloud model repository, which describes the available models and their versions) and resolves packages against this single `serverBaseUrl` (see [Constraints and Limitations](#constraints-and-limitations) for the single-server limitation). The server-side directory-format contract (descriptor, directory layout, `support_models.json`, `version.json`, model package and version rules) is maintained by the model repository [openharmony-models/MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository), which also provides the configuration and integration guide.

### Custom Extensions: Model Config and Download Method

Trimmable / replaceable scope:

- **Download adapter component**: the default implementation is the `model_download_adapter` component. It produces `libmms_download_adapter.z.so`, placed in a system library directory (for example, `/system/lib64/`), exports the factory symbols `CreateModelDownloadAdapter` / `DestroyModelDownloadAdapter` and implements the unified download interface defined in `interfaces/adapter/i_model_download_adapter.h`; cross-boundary data types are in `interfaces/adapter/model_download_types.h`. To use a private protocol/channel, provide another component that produces an SO with the same fixed SO name and factory ABI; no change to the service is required. Enablement is determined solely by the presence of the SO, which is loaded when present.
- **Capability trimming**: products that do not need model download may omit the adapter SO. When it is absent the service still starts and only logs a warning, but no concrete download backend is available and download operations return an error.
- **Extend model config**: new config sources can be added through the unified interface surface under `interfaces/adapter/`. Enums such as `modelType` can be extended as needed, while the ABI contract (the factory symbol strings, directory structure and the `mms_adapter_interface` target) must remain unchanged.

> **Note**: the model manager service has no built-in download backend. When the `libmms_download_adapter.z.so` adapter component is not provided, the device has no online-download capability regardless of the `use_cloud_config` value and can only use preinstalled models.

## Constraints and Limitations

The following constraints apply to the current version; each item reflects the actual code behavior.

### Download Failure and Recovery

- A failed transfer ends in `DOWNLOAD_FAILED`; there is no automatic retry with backoff.
- A task paused because the network condition is not met ends in `DOWNLOAD_PAUSED`, for example when a Wi-Fi-only download switches to cellular, or when a cellular download has not been authorized by the user. The task resumes automatically once the network condition is met; no business intervention is required. After the SA exits, recovery is attempted only when Wi-Fi reconnects; the SA does not automatically resume previously unfinished tasks at startup.
- To retry a failed task, the business calls `Resume` explicitly. `Resume` is valid only when the model status is `DOWNLOAD_PAUSED`, `DOWNLOAD_FAILED`, `COPY_FAILED` or `INSTALL_FAILED`.
- When the model manager service restarts, the download tasks held in memory are lost. The SDK re-triggers the interrupted downloads of the active user at most 3 times, and also re-triggers them on a Wi-Fi reconnect. A download started by `DownloadByAuth` is re-triggered through `DownloadByAuth` with the auth result reported by the business.
- A download the business paused or cancelled through the client interface, or whose consent the business withdrew through `DownloadByAuth` with `DENIED`, is not resumed by the SDK; the business must call `DownloadByAuth` again to start or resume the download.

### Model Package Integrity

- Only model-package ZIP SHA-256 checksum verification is performed; there is no package signature or certificate verification. The vendor is responsible for the trustworthiness of the model package source.
- The checksum and the package come from the same cloud repository, so this protects against transport corruption, not against a compromised source.

### Concurrency and Cloud Configuration

- The concurrent download limit is a compile-time constant (`MMS_MAX_CONCURRENT_DOWNLOADS`, default 1); it is not runtime-configurable.
- `mms_cloud_server.json` contains a single `serverBaseUrl`; the support list, version descriptors and packages are all fetched from this single address.

### Status Observability

- `GetInstallInfo` reports only installed models; intermediate states (`DOWNLOADING`, `DOWNLOAD_PAUSED`) are observable only through the registered status callback.
- A successful `Cancel` pushes a callback event only when it changed the model status; a no-update `Download` pushes no callback event.

## Logs

The service process is named `dcas_service`, and the business hilog tag is
`model_manager_service`:

```bash
hilog | grep model_manager_service
```

## Related Repositories

- Distributed Data Management Subsystem: [model_download_adapter](https://gitcode.com/openharmony-sig/distributeddatamgr_model_download_adapter)
- Model repository: [MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository)
