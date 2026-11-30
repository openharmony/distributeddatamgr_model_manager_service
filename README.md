# Model Manager Service

## Introduction

Model Manager Service (MMS) is a functional component of the OpenHarmony distributed data management subsystem. It runs as a System Ability (SA ID: 66524) and provides full life-cycle management of on-device AI models, including download, installation, update and pause/resume.

**Figure 1** Model Manager Service architecture

![Model Manager Service architecture](figures/model_management_architecture.png)

The modules are described below.

- **Framework layer (System API)**
  - **Client interface**: the entry point exposed as a native System API. It wraps "check update / download / pause / resume / cancel / query install info / register status callback" and talks to the MMS SA over IPC; it carries no business logic itself. The community version of this repository provides the native C++ `MMSClient` interface (`interfaces/innerkits/mms_client.h`); the ArkTS `@ohos.data.modelManager` interface is not provided in this repository (see "Constraints and Limitations").
- **System service layer (Model Manager Service)**
  - **File management**
    - **Config management**: manages the support list and installed versions; different config modes can be selected (local list or cloud list).
    - **Permission management**: verifies that the calling token holds the model-download permission.
    - **Aging cleanup**: removes stale/redundant version directories and temporary files.
    - **Status management**: maintains the deployment status and its transitions for each model.
  - **Download management**
    - **Task scheduling**: queues download tasks; up to 3 tasks download/install concurrently, extra tasks wait in the queue.
    - **Progress reporting**: reports download progress and install state to the caller through callbacks.
    - **Decompression and installation**: verifies, decompresses and installs the downloaded package.
  - **Download interface abstraction layer**: defines a unified model-download capability interface that hides differences between download implementations.
  - **Download adapter layer**: the concrete download implementation is not built into the service; it lives in a separate component (`model_download_adapter`, packaged as `libmms_download_adapter.z.so`) and is loaded by the service at run time. The default is the libcurl-backed HTTPS adapter, and a replacement adapter with the same fixed SONAME and factory ABI is also supported.
  - **DFX**: cross-cutting support for logging, exceptions and maintainability.

The SA runs in an independent process named `dcas_service`. It starts with the system, exits automatically after being idle for 60 seconds, and is started again on demand when a new request arrives.

## Scenarios

Typical usage scenarios of the Model Manager Service:

- **On-demand model distribution**: the device image ships without (or with only a subset of) AI models; MindSpore Lite models are fetched from the cloud model repository on demand, keeping the image small.
- **Silent model update**: `CheckUpdate` + `Download` keeps an installed model on the latest minor/patch version within the same major; progress and the final result are reported through the registered status callback, without user interaction.
- **Multi-model concurrent download**: up to 3 models download and install at the same time (for example a face-detection model together with gesture and pose models); additional tasks are queued and start automatically as slots become free.
- **User- and network-controlled download**: models can be restricted to Wi-Fi (`NETWORK_ONLY_WIFI`), and cellular downloads require user authorization (`DownloadByAuth` after `WAITING_AUTH`); an in-flight Wi-Fi download is paused automatically when Wi-Fi disconnects and can be resumed with `Resume`.
- **Preinstalled model management**: models preinstalled with the image (local list mode) are managed with the same install/status queries; old versions within the same major are cleaned up by aging cleanup after an update.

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
│   └── innerkits             # Native client interface (MMSClient)
├── client                     # Model manager client implementation
├── services                   # MMS SA implementation and IPC interfaces
├── lite                       # Small-system (liteos_a) build and shims
├── test                       # Unit tests, fuzz tests and download samples
│   ├── demo                   # Download call samples
│   ├── unittest               # Unit tests
│   └── fuzztest               # Fuzz tests
└── utils                      # Utilities: zip, file, timer, crypto, etc.
```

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

## Application Development Guide

MMS serves two kinds of users: **system application developers** (who consume the capabilities through the client interface) and **system developers** (who build, trim and extend the component; see "System Development Guide").

### API Entry

In the community version, applications integrate through the native C++ System API `MMSClient` (singleton, declared in `interfaces/innerkits/mms_client.h`, linked from the client library):

```cpp
static MMSClient &GetInstance();
```

> The ArkTS `@ohos.data.modelManager` interface is **not provided in this repository**; the community version exposes only the native `MMSClient` interface listed above. The supported models can be viewed in the default model repository [openharmony-models/MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository), and new models can also be added in that repository.

### Permission and Authorization

Model download interfaces are protected by a system permission. Each interface verifies the calling token's permission before executing:

| Permission | Associated interfaces |
|---|---|
| `ohos.permission.DCAS_OTA_PERMISSION` | `Download`, `CheckUpdate`, `Pause`, `Resume`, `Cancel`, `GetInstallInfo`, `RegisterStatusCallback`, `UnregisterStatusCallback` |
| `ohos.permission.AUTH_MODEL_DOWNLOAD` | `DownloadByAuth` |

### Calling Flow

1. Make sure the calling process holds `ohos.permission.DCAS_OTA_PERMISSION` (system-grant; the calling token is verified on every call).
2. Register the status callback **first** (`RegisterStatusCallback`): progress and terminal events are delivered only through the callback, never through return codes.
3. Call `CheckUpdate` to learn whether a newer version exists within the same major; the service fills the candidate version and package size in `modelInfo`.
4. Call `Download` to enqueue the task. `E_OK` only means the task was accepted; watch the callback for `DOWNLOADING` → (`DOWNLOAD_PAUSED`) → `READY` / `DOWNLOAD_FAILED` / `INSTALL_FAILED`.
5. After the callback reports `READY`, call `GetInstallInfo` to obtain the installed version and path.
6. Call `Pause` / `Resume` / `Cancel` as needed at any point before the terminal event.

### Sample

Minimal native usage (a complete runnable sample is available in `test/demo/mms_download_demo.cpp`):

```cpp
#include "mms_client.h"
#include "model_download_info.h"
#include "mms_error_code.h"
#include "model_status_callback_stub.h"

using namespace OHOS::ModelManagerService;

// Receives status events pushed by the service.
class MyStatusCallback : public ModelStatusCallbackStub {
public:
    ErrCode OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        printf("model=%s status=%d progress=%u error=%d\n",
               info.GetName().c_str(), static_cast<int32_t>(info.GetStatus()),
               info.GetProgress(), error);
        return ERR_NONE;
    }
};

void DownloadModel()
{
    const std::string modelName = "ml_face_isface";
    sptr<MyStatusCallback> callback = sptr<MyStatusCallback>::MakeSptr();

    // 1. Register the status callback first.
    ModelDownloadInfo regInfo;
    regInfo.SetName(modelName);
    MMSClient::GetInstance().RegisterStatusCallback(regInfo, callback);

    // 2. Check whether a newer version exists within the same major.
    ModelDownloadInfo checkInfo;
    checkInfo.SetName(modelName);
    bool isUpdateAvailable = false;
    int32_t ret = MMSClient::GetInstance().CheckUpdate(checkInfo, isUpdateAvailable);

    // 3. Enqueue the asynchronous download; the result arrives via the callback.
    if (ret == E_OK) {
        ModelDownloadInfo downloadInfo;
        downloadInfo.SetName(modelName);
        ret = MMSClient::GetInstance().Download(downloadInfo);
    }

    // 4. Pause / resume / cancel as needed:
    // ModelDownloadInfo info;
    // info.SetName(modelName);
    // MMSClient::GetInstance().Pause(info);
    // MMSClient::GetInstance().Resume(info);
    // MMSClient::GetInstance().Cancel(info);

    // 5. After the callback reported READY, query the installed version/path.
    ModelDownloadInfo installed;
    MMSClient::GetInstance().GetInstallInfo(modelName, installed);
}
```

### Event Semantics Notes

- `Download` returning `E_OK` only means the task was enqueued (queued tasks start in model-name order as slots become free, up to 3 concurrent tasks).
- Intermediate states (`DOWNLOADING`, `DOWNLOAD_PAUSED`, ...) are observable **only** through the status callback; `GetInstallInfo` returns `E_OK` with the filled info only for installed models and returns `E_MODEL_NOT_FOUND` semantics otherwise.
- A successful `Cancel` and a `Download` on an already up-to-date model deliberately push **no** callback event; confirm the result with `GetInstallInfo` or a subsequent `CheckUpdate`.

## System Development Guide

### Building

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

### Test System

| Level | Target / suite | Content |
|---|---|---|
| Unit test | `ModelDownloadManagerTest` (124 cases) | Scheduler, install and status management, concurrent-slot assertions |
| Unit test | `ModelDownloadManagerMockTest` (64 cases) | Slot limit, queuing, same-model double-run prevention, pause/resume, rollback |
| Unit test | `HttpDownloadAdapterTest` (12 cases, in the `model_download_adapter` repo) | Adapter queue routing and transfer flags |
| Unit test | client / SDK mock suites under `test/unittest` | IPC client behavior with a mocked SA |
| Fuzz test | `test/fuzztest` | Fuzzing of the IPC entry |
| E2E demo | `mms_download_demo` (in `test/demo`) | Real HTTPS download + MindSpore inference + 3-model concurrent download |

Unit tests and the demo run on a standard-system device (they are gtest-based; the demo is registered in the `test` list of `bundle.json`).

### Lite (Small System)

The same business core is built for liteos_a (small system) through `lite/BUILD.gn`, with lite-specific platform shims under `lite/compat`:

```bash
./build.sh --product-name ipcamera_hispark_taurus --build-target mms_lite
./build.sh --product-name ipcamera_hispark_taurus --build-target mms_download_adapter_lite
```

Notes:

- The adapter SO is a separate target (`mms_download_adapter_lite`, dlopen-loaded); building `mms_lite` does **not** rebuild it — build it separately after adapter changes.
- There are no gtest facilities on the small system: unit tests and the demo are neither built nor run on lite. The lite equivalents are the `mms_client_test` CLI (`lite/client/mms_client_test.cpp`) and the host unit tests in `lite/test/host` (version-parsing logic only).

### Cloud Repository and Deployment Config

The device selects the cloud server through a read-only descriptor preinstalled with the image, `/system/etc/cloud_config/mms_cloud_server.json`:

```json
{
  "serverBaseUrl": "https://gitcode.com/api/v5/repos/openharmony-models/MMS_Model_Repository/raw/"
}
```

The service pulls the support list and resolves packages against this single `serverBaseUrl` (see "Constraints and Limitations" for the single-server limitation). The server-side directory-format contract (descriptor, directory layout, `support_models.json`, `version.json`, model package and version rules) is maintained by the model repository and is not duplicated in this component:

- **Model repository (config and integration guide)**: [openharmony-models/MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository)

### Custom Extensions: Model Config and Download Method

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

## Constraints and Limitations

The following constraints apply to the current community version; each item reflects the actual code behavior:

| Area | Constraint |
|---|---|
| API surface | Only the native C++ System API (`MMSClient` in `interfaces/innerkits`) is provided. The ArkTS `@ohos.data.modelManager` interface is not provided in this repository. |
| Uninstall | There is no client-side uninstall API. `MMSClient` exposes no uninstall/delete entry; version cleanup happens service-side only (same-major old-version cleanup after an update, aging cleanup of stale files). |
| Failure retry | A failed transfer ends in `DOWNLOAD_FAILED`; there is no automatic retry with backoff. Recovery requires an explicit client `Resume` or a system event (Wi-Fi reconnect, screen-on, user switch) that re-triggers the pending task. |
| Package integrity | Only whole-ZIP SHA-256 checksum verification is performed; there is no package signature/certificate verification. The checksum and the package come from the same cloud repository, so this protects against transport corruption, not against a compromised source. |
| Disk space | There is no disk-space pre-check before a download. The `packageSize` metadata exists in the version descriptor but is not used to verify free space. |
| Concurrency | The concurrent download limit is a compile-time constant (`MAX_CONCURRENT_DOWNLOADS = 3`); it is not runtime-configurable. |
| Scheduling | There is no download rate limiting and no task priority; queued tasks start in model-name (lexicographic) order. |
| Cloud server | `mms_cloud_server.json` contains a single `serverBaseUrl`; the support list, version descriptors and packages are all fetched from this single address, with no mirror/CDN fallback. |
| CLOUD_ROM models | The CLOUD_ROM (HOTA/ROM package) path has no local install: the service marks the model `INSTALLING` and hands over to the system OTA flow. The community cloud repository publishes HTTPS-type models only (non-HTTPS entries in the cloud list are ignored); PLUGIN/CLOUD_ROM extend updates additionally return `E_MODEL_NOT_SUPPORT` when no download adapter is loaded. |
| Observation | `GetInstallInfo` reports only installed models; intermediate states (`DOWNLOADING`, `DOWNLOAD_PAUSED`) are observable only through the registered status callback. A successful `Cancel` and a no-update `Download` push no callback event. |
| Lite (small system) | There are no gtest facilities on lite: unit tests and the demo are neither built nor run. The lite equivalents are the `mms_client_test` CLI and the host unit tests in `lite/test/host`. |

## Logs

The service process is named `dcas_service`, and the business hilog tag is
`model_manager_service`:

```bash
hilog | grep model_manager_service
```

## Related Repositories

**Distributed Data Management Subsystem**

- [distributeddatamgr_model_manager_service](https://gitcode.com/openharmony-sig/distributeddatamgr_model_manager_service)
- [model_download_adapter](https://gitcode.com/openharmony-sig/distributeddatamgr_model_download_adapter) (default HTTPS download backend, `libmms_download_adapter.z.so`)

**Model Repository**

- [MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository)
