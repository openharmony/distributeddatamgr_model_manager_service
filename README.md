# Model Manager Service

## Introduction

Model Manager Service (MMS) is a functional component of the OpenHarmony distributed data management subsystem. It runs as a System Ability (SA ID: 66524) and provides full life-cycle management of on-device AI models, including download, installation, update and pause/resume.

**Figure 1** Model Manager Service architecture

![Model Manager Service architecture](figures/model_management_components_architecture.png)

The modules are described below.

- **Framework layer (SystemAPI)**
  - **Client interface**: the entry point exposed as a System API. It wraps "check update / download / pause / resume / cancel / query install info / register status callback" and talks to the MMS SA over IPC; it carries no business logic itself. System applications integrate through the ArkTS `@ohos.data.modelManager` module (exported by the ArkData Kit).
- **System service layer (Model Manager Service)**
  - **File management**
    - **Config management**: manages the support list and installed versions; different config modes can be selected (local list or cloud list).
    - **Permission management**: verifies that the calling token holds the model-download permission.
    - **Aging cleanup**: removes stale/redundant version directories and temporary files.
    - **Status management**: maintains the deployment status and its transitions for each model.
  - **Download management**
    - **Task scheduling**: queues and serializes download tasks.
    - **Progress reporting**: reports download progress and install state to the caller through callbacks.
    - **Decompression and installation**: verifies, decompresses and installs the downloaded package.
  - **Download interface abstraction layer**: defines a unified model-download capability interface that hides differences between download implementations.
  - **Download adapter layer**: the concrete download implementation is not built into the service; it lives in a separate component (`model_download_adapter`, packaged as `libmms_download_adapter.z.so`) and is loaded by the service at run time. The default is the libcurl-backed HTTPS adapter, and a replacement adapter with the same fixed SONAME and factory ABI is also supported.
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
│   └── adapter                # Download adapter interfaces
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

The concrete download backend is not built in this component; it is provided by the separate `model_download_adapter` component (sibling directory `foundation/distributeddatamgr/model_download_adapter`), which produces the `libmms_download_adapter.z.so` loaded at run time:

```bash
./build.sh --product-name wukong100 -ccache --build-target model_download_adapter
```

Default product images include both components so that `libmms_download_adapter.z.so` is present at run time.

## Available Interfaces

MMS exposes its capabilities to system services through the `MMSClient` singleton. Every method returns an `int32_t` error code: `E_OK` means the call was accepted, any other value indicates failure (see `mms_error_code.h` for the code definitions).

| Interface | Required fields | Return value / output semantics |
|---|---|---|
| `CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable)` | `modelInfo.name` | Only `name` is required as input. During the check the service fills `modelInfo` (candidate `version`, `status`, `modelSize`, etc.). `isUpdateAvailable` is an output parameter: `true` means a newer version exists within the same major. |
| `Download(const ModelDownloadInfo &info)` | `info.name` | **Asynchronous**: `E_OK` only means the task was enqueued, not that the download finished. Progress and the final result are delivered through the callback registered with `RegisterStatusCallback`. |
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
| `WAITING_AUTH` | Waiting for user authorization to download. |
| `COMPILING` | Compiling. |
| `COMPILE_FAILED` | Compile failed. |

> These enums are defined in `model_download_info.h`.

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
| 28180499 | `E_WLAN_UNAVAILABLE` | WLAN unavailable. |
| 28180502 | `E_NO_PERMISSION` | No permission. |
| 28180508 | `E_HASH_MISMATCH` | SHA-256 mismatch. |
| 28192768 | `MANAGE_E_INVALID_MODEL_TYPE` | Invalid model type. |
| 28192770 | `MANAGE_E_MODEL_CONFIG_EMPTY` | Model config empty. |
| 28192883 | `MANAGE_E_MODEL_INSTALL_FAILED` | Model install failed. |

> The full list is in `common/include/mms_error_code.h`. On an IPC transport failure, low-level IPC codes may also be returned, e.g. `5` (`ERR_INVALID_DATA`, data/serialization error).

### Permission and Authorization

Model download interfaces are protected by a system permission. Each interface verifies the calling token's permission before executing:

| Permission | Associated interfaces |
|---|---|
| `ohos.permission.DCAS_OTA_PERMISSION` | `Download`, `CheckUpdate`, `Pause`, `Resume`, `Cancel`, `GetInstallInfo`, `RegisterStatusCallback`, `UnregisterStatusCallback` |
| `ohos.permission.AUTH_MODEL_DOWNLOAD` | `DownloadByAuth` |

## Usage

MMS serves two kinds of users: **system application developers** (who consume the capabilities) and **system developers** (who trim the capabilities).

### 1. System Application Developers: Integrate Through SystemAPI

System applications integrate through the ArkTS SystemAPI `@ohos.data.modelManager` (exported by the ArkData Kit). The module is visible only to system applications using the Stage model on devices that declare `SystemCapability.DistributedDataManager.ModelManager.Core`.

The currently supported models can be viewed in the default model repository [openharmony-models/MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository), and new models can also be added in that repository.

```typescript
import { modelManager } from '@kit.ArkData';
import { BusinessError } from '@kit.BasicServicesKit';

const MODEL_NAME = 'ml_face_isface';

// 1. Subscribe to status changes (progress / install result are delivered via the callback).
let callback = (info: modelManager.ModelStatusInfo): void => {
  console.info(`status=${info.status}, progress=${info.progress}`);
  if (info.status === modelManager.ModelStatus.READY) {
    console.info('The model is installed and ready.');
  }
};
modelManager.on('modelStatusChange', MODEL_NAME, callback);

// 2. Check for an update (the Promise returns whether an update is available).
modelManager.checkModelUpdate({ modelName: MODEL_NAME })
  .then((hasUpdate: boolean) => {
    if (hasUpdate) {
      // 3. Trigger the download. The Promise only means the task was accepted,
      //    not that the download finished.
      return modelManager.downloadModel({ modelName: MODEL_NAME });
    }
  })
  .catch((err: BusinessError) => {
    console.error(`failed, code=${err.code}, message=${err.message}`);
  });

// 4. Pause / resume / cancel as needed.
// modelManager.pauseDownload({ modelName: MODEL_NAME });
// modelManager.resumeDownload({ modelName: MODEL_NAME });
// modelManager.cancelDownload({ modelName: MODEL_NAME });

// 5. Query the install info.
modelManager.getInstallModelInfo(MODEL_NAME)
  .then((info: modelManager.ModelStatusInfo) => {
    console.info(`version=${info.modelVersion}, path=${info.modelPath}`);
  });

// 6. Unsubscribe when no longer needed (e.g. on page destruction).
// modelManager.off('modelStatusChange', MODEL_NAME, callback);
```

### 2. System Developers: Open Capabilities and Trimming Scope

System developers define the capability profile of this component on a specific product. The following two are **trimmable/replaceable points** and must be aligned with product delivery.

#### 1. Integrate a Custom Model Server (Cloud Config)

The device selects the cloud server through a read-only descriptor preinstalled with the image. The server-side directory-format contract (descriptor, directory layout, `support_models.json`, `version.json`, model package and version rules) is maintained by the model repository and is not duplicated in this component:

- **Model repository (config and integration guide)**: [openharmony-models/MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository)

#### 2. Custom Extensions: Model Config and Download Method

Current default implementation:

- **Config**: the built-in HTTPS cloud config (`CloudConfigManager`) and the local config (`LocalModelConfigManager`) are selected as alternatives; the cloud config periodically pulls the model support list.
- **Download**: the default HTTPS download adapter (`HttpDownloadAdapter`, based on libcurl, direct connection to the real model URL, breakpoint resume) is provided by the separate `model_download_adapter` component and packaged as `libmms_download_adapter.z.so`; the service core builds in no download backend.
- **Model format**: currently `MSL` (MindSpore Lite) is supported.

Trimmable / replaceable scope:

- **Build-time master switch for cloud config `use_cloud_config`**: when `true` (default), the HTTPS cloud config (`CloudConfigManager`) is compiled and libcurl is linked for cloud config; when `false`, only the cloud config is not compiled and the local config remains. The concrete download backend is independent of this switch and lives in the separate `model_download_adapter` component.
- **Download adapter component**: the default backend is the `model_download_adapter` component (`libmms_download_adapter.z.so`, placed in a system library directory). It exports the factory symbols `CreateModelDownloadAdapter` / `DestroyModelDownloadAdapter` and implements the unified download interface defined in `interfaces/adapter/i_model_download_adapter.h` (cross-boundary data types are in `interfaces/adapter/model_download_types.h`). To use a private protocol/channel, provide another component producing an SO with the same fixed SONAME and factory ABI; no change to the service core is required. Enablement is determined solely by the SO's presence (loaded when present).
- **Capability trimming**: products that do not need model download may omit the adapter SO. When it is absent the service still starts and only logs a warning, but no concrete download backend is available and download operations return an error.
- **Extend model config**: new config sources or runtime adapters can be added through the unified interface surface under `interfaces/adapter/`. Enums such as `modelType` can be extended as needed, while the ABI contract (the factory symbol strings, directory structure and the `mms_adapter_interface` target) must remain unchanged.

> Note: the service core has no built-in download backend. When the `libmms_download_adapter.z.so` adapter component is not provided (whether or not `use_cloud_config` is set), the device has no online-download capability and can only use preinstalled models. Product configuration must be aligned.

## Logs

The service process is named `dcas_service`, and the business hilog tag is
`model_manager_service`:

```bash
hilog | grep model_manager_service
```

## Related Repositories

**Distributed Data Management Subsystem**

- [distributeddatamgr_model_manager_service](https://gitcode.com/openharmony-sig/distributeddatamgr_model_manager_service)

**Model Repository**

- [MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository)
