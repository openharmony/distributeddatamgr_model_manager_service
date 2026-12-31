# 模型管理服务

## 简介

模型管理服务（Model Manager Service，MMS）是 OpenHarmony 分布式数据管理子系统的功能组件，以系统能力（System Ability，SA ID：66524）形式运行，为设备端 AI 业务提供模型的下载、安装、更新、暂停/恢复等全生命周期管理能力。

**图 1** 模型管理服务架构图

![模型管理服务架构图](figures/model_management_architecture.png)

各模块职责如下。

- **框架层（System API）**：以系统 API 形式提供的客户端接口，封装“检查更新 / 下载 / 暂停 / 恢复 / 取消 / 查询安装信息 / 注册状态回调”等能力，经 IPC 与模型管理 SA 通信。
- **系统服务层（模型管理服务）**
  - **文件管理**：管理模型支持的配置信息，可选择不同配置模式（配置管理）；校验调用方 token 是否持有模型管理接口访问权限（权限管理）；清理过期/冗余的模型版本文件（老化清理）；维护各模型的状态（状态管理）。
  - **下载管理**：对模型下载任务调度（任务调度）；通过回调向调用方上报下载进度、安装等模型状态（进度上报）；对下载完成的包执行校验、解压与安装（解压安装）。
  - **下载接口抽象层**：定义统一的模型下载能力接口，屏蔽不同下载实现差异。
  - **下载适配层**：下载适配的能力具体实现不在模型管理内，而位于独立部件 `model_download_adapter`（产物 `libmms_download_adapter.z.so`），由模型管理服务在运行时加载。
  - **DFX**：日志、异常与可维护性相关能力。

该 SA 运行在名为 `dcas_service` 的独立进程中：随系统开机启动，若连续 30s 无业务交互则自动退出，待有请求时再按需拉起。

## 场景说明

模型管理服务的典型使用场景：

- **按需下载模型**：系统镜像不预置 AI 模型，业务按需通过模型管理触发模型的云端下载，以减小系统镜像体积。
- **模型更新**：已安装的模型，无需进行系统版本升级，实时从云端更新最新版本。
- **授权下载**：业务在自有授权弹窗中获取用户授权后，通过 `downloadWithAuthorization`（原生接口为 `DownloadByAuth`）按授权结果发起下载。
- **下载控制**：业务按自身需要暂停、恢复或取消下载任务，并通过状态回调跟踪下载进度与结果。
- **老化删除**：对于已安装但长期不使用的模型，业务按需主动清理，或者定期进行自动清理。

## 目录

```text
/foundation/distributeddatamgr/model_manager_service
├── common                     # 公共头文件、常量与错误码
├── etc                        # 系统能力（SA）配置与 init 启动配置
│   ├── cloud_config           # 云端服务器描述文件（mms_cloud_server.json）
│   ├── init                   # init 启动/服务配置
│   └── sa_profile             # SA profile
├── figures                    # 架构图
├── framework                  # 框架层：下载、文件、配置等管理模块
│   ├── common                 # 公共事件订阅
│   └── native                 # 模型管理
├── interfaces                 # 对外接口
│   ├── adapter                # 下载适配接口
│   └── innerkits             # 原生客户端接口（MMSClient）
├── client                     # 模型管理客户端实现
├── services                   # 模型管理 SA 服务实现与 IPC 接口
├── lite_adapter               # 小型系统（liteos_a）构建与适配层
├── test                       # 单元测试、模糊测试与下载示例
│   ├── demo                   # 下载调用示例
│   ├── unittest               # 单元测试
│   └── fuzztest               # 模糊测试
└── utils                      # 工具模块：解压、文件、定时器、加密等
```

## Inner Kit接口说明

模型管理通过 `MMSClient`（单例）向系统服务提供主要能力。所有方法返回 `int32_t` 错误码：`E_OK` 表示本次调用被接受，其它值表示失败（错误码定义见 `mms_error_code.h`）。

| 接口名 | 必填字段 | 返回值 / 出参语义 |
|---|---|---|
| `CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable)` | `modelInfo.name` | 入参只需 `name`。检查过程中服务端会回填 `modelInfo`（候选版本 `version`、状态 `status`、包大小 `modelSize` 等）。`isUpdateAvailable` 为出参：`true` 表示同主版本内有更新的版本。 |
| `Download(const ModelDownloadInfo &info)` | `info.name` | **异步**：返回 `E_OK` 仅代表下载任务已入队，不代表下载完成；下载进度与最终结果通过 `RegisterStatusCallback` 注册的回调上报。 |
| `DownloadByAuth(const ModelDownloadInfo &info, DownloadAuthResult authResult)` | `info.name`、`authResult` | 按业务上报的授权结果下载。业务在自有授权弹窗中获取用户选择后调用，`authResult` 的取值如下。`AUTHORIZED`：同意，服务记录授权，并通过 Wi-Fi 和蜂窝网络下载。`AUTHORIZED_WLAN`：同意，仅通过 Wi-Fi 下载，且不受 WLAN 自动下载开关限制。`DENIED`：拒绝，服务删除该模型已有的授权，仅通知业务，不下载。授权仅保存在模型管理服务的内存中，服务重启后失效，SDK 的自动恢复规则见[约束与限制](#约束与限制)。同意时不会向业务回调授权结果；模型状态和网络检查同步返回错误码，下载任务异步执行。 |
| `Pause(const ModelDownloadInfo &info)` | `info.name` | 暂停指定模型的下载，目标版本由服务端按支持清单解析，调用方无需提供 `version`。 |
| `Resume(const ModelDownloadInfo &info)` | `info.name` | 恢复已暂停或失败的下载。模型状态为 `DOWNLOAD_PAUSED`、`DOWNLOAD_FAILED`、`COPY_FAILED` 或 `INSTALL_FAILED` 时可调用，同样只需 `name`。模型配置的网络不可用时，调用失败并返回网络错误码（`E_WLAN_UNAVAILABLE` / `E_NETWORK_UNAVAILABLE`），下载保持暂停。 |
| `Cancel(const ModelDownloadInfo &info)` | `info.name` | 取消下载并清理该任务的暂存文件。拷贝失败或安装失败后取消同样返回成功，并删除本次下载的模型包。取消使模型状态发生变化时，业务会收到一条携带恢复后状态、错误码为 0 的状态回调；这样恢复出的 READY 不代表安装完成。 |
| `GetInstallInfo(const std::string &modelName, ModelDownloadInfo &info)` | `modelName`（独立字符串参数） | `info` 为出参，服务端回填已安装版本 `version`、状态 `status`、安装路径 `path` 等。 |
| `GetModelList(std::vector<ModelDownloadInfo> &infos)` | — | `infos` 为出参列表，服务端按 OTA 下载交付的模型（即更新类型 `updateType` 为 `PLUGIN`，通过 OTA 插件通道下发的模型）逐个回填。不包含云 ROM、HTTPS 与 ROM 预置模型；未下载模型以状态 `UNDOWNLOADED`、`modelSize` 为 0 返回。 |
| `CleanModel(const ModelDownloadInfo &info)` | `info.name` | 删除整个 `models/<modelName>/` 目录（含残留版本目录）、移除 OTA 配置条目、清除安装大小/安装版本记录并将状态收敛为 `UNDOWNLOADED`。模型目录被已加载的运行态持锁时拒绝清理（`E_MODEL_IN_USE`）。 |
| `RegisterStatusCallback(const ModelDownloadInfo &info, const sptr<IModelStatusCallback> &statusCallback)` | `info.name`、`statusCallback`（非空） | 注册后，该模型的下载/安装状态变更会回调 `statusCallback`。 |
| `UnregisterStatusCallback(const ModelDownloadInfo &info)` | `info.name` | 移除该模型在当前调用方名下注册的状态回调。未在任何配置中登记的模型返回 `E_MODEL_NOT_FOUND`。 |

> **说明**：`ModelDownloadInfo` 含 `name / path / version / status / isEnabled / progress / modelSize / modelId / extParam` 共 9 个字段。调用上述接口时调用方只需按“必填字段”列填写，其余字段由服务端解析或回填，不必预置。

### ModelDownloadInfo 字段

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `name` | `std::string` | 模型名称，全链路唯一标识，非空。 |
| `path` | `std::string` | 已安装模型的绝对路径；未安装时为空。 |
| `version` | `std::string` | 版本号，三段 `v<major>.<minor>.<patch>`；从未安装为 `v0.0.0`。 |
| `status` | `ModelStatus` | 部署状态，枚举见下表。 |
| `isEnabled` | `bool` | 该模型条目是否启用（对应清单中的 `enable`）。 |
| `progress` | `uint8_t` | 下载进度百分比，取值 0–100。 |
| `modelSize` | `uint64_t` | 模型包大小，单位为 B（字节，原始字节数，非 KB/MB）。 |
| `modelId` | `std::string` | 清单中的模型标识，由服务端回填。 |
| `extParam` | `std::string` | 预留扩展参数。 |

### ModelStatus 状态枚举

部署状态（下载/安装链路）：

| 枚举值 | 含义 |
| --- | --- |
| `UNKNOWN`（0） | 未知/初始状态。 |
| `READY` | 就绪可用。 |
| `UNDOWNLOADED` | 尚未下载。 |
| `DOWNLOADING` | 下载中。 |
| `DOWNLOAD_FAILED` | 下载失败。 |
| `DOWNLOAD_PAUSED` | 下载已暂停。 |
| `NEED_UPDATE` | 有可用更新。 |
| `COPYING` | 拷贝中。 |
| `COPY_FAILED` | 拷贝失败。 |
| `INSTALLING` | 安装中。 |
| `INSTALL_FAILED` | 安装失败。 |

> **说明**：上述枚举定义见 `model_download_info.h`。

### 常见错误码

错误码值统一为 `int32_t`，常用错误码如下：

| 错误码 | 名称 | 含义 |
| --- | --- | --- |
| 0 | `E_OK` | 成功。 |
| 1 | `E_FAULT` | 通用失败。 |
| 28180480 | `E_NULL_POINTER` | 空指针。 |
| 28180481 | `E_INVALID_PARAM` | 入参非法。 |
| 28180483 | `E_INIT_FAILED` | 初始化失败。 |
| 28180484 | `E_NOT_INIT` | 服务尚未初始化。 |
| 28180490 | `E_MODEL_NOT_SUPPORT` | 模型不被支持。 |
| 28180496 | `E_MODEL_NOT_FOUND` | 模型未找到（未安装时 `GetInstallInfo` 返回此类“未安装”语义）。 |
| 28180498 | `E_WLAN_UNAVAILABLE` | Wi-Fi 不可用。 |
| 28180502 | `E_NO_PERMISSION` | 无调用权限。 |
| 28180508 | `E_HASH_MISMATCH` | SHA-256 校验不匹配。 |
| 28192768 | `MANAGE_E_INVALID_MODEL_TYPE` | 模型类型无效。 |
| 28192770 | `MANAGE_E_MODEL_CONFIG_EMPTY` | 模型配置为空。 |
| 28192883 | `MANAGE_E_MODEL_INSTALL_FAILED` | 模型安装失败。 |

> **说明**：完整列表见 `common/include/mms_error_code.h`。此外，调用 IPC 传输失败时还可能返回底层 IPC 错误码，例如 `5`（`ERR_INVALID_DATA`，数据/序列化异常）。

## 应用开发指南

模型管理能力面向系统应用开发者（通过接口消费能力）。

### API 入口

系统应用通过 ArkTS 系统接口 `@ohos.data.modelManager` 接入模型管理能力：

```ts
import { modelManager } from '@kit.ModelManagerSystemKit';
```

> **说明**：本模块为系统接口（起始版本 26.1.0），仅系统应用可调用。调用前建议使用 `canIUse` 判断设备是否声明系统能力 `SystemCapability.DistributedDataManager.ModelManager`。ArkTS 接口详情见文档仓库 [openharmony/docs](https://gitcode.com/openharmony/docs/zh-cn/application-dev/reference/apis-model-manager-system-kit)。当前已支持的模型可在默认模型仓库 [openharmony-models/MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository) 中查看，也可在该仓库中新增模型。

### 接口与权限

模型下载、查询、暂停、取消等相关接口受系统权限保护，服务端在执行前会校验调用方 token 是否持有对应权限，以及调用方是否为系统应用或系统服务：

| 权限 | 关联接口 |
|---|---|
| `ohos.permission.AUTH_MODEL_DOWNLOAD` | `getModelList`、`downloadModel`、`checkModelUpdate`、`pauseDownload`、`resumeDownload`、`cancelDownload`、`getInstallModelInfo`、`onModelStatusChange`、`offModelStatusChange`、`reportModelUsage`、`downloadWithAuthorization` |
| `ohos.permission.DELETE_MODEL_FILE` | `cleanModel` |

> **说明**：原生侧（`MMSClient`）的 `GetModelList` 及下载/查询类接口受 `ohos.permission.AUTH_MODEL_DOWNLOAD` 保护；`CleanModel` 仅接受 `ohos.permission.DELETE_MODEL_FILE`。


### 示例

系统应用接入模型管理全流程的 ArkTS 示例（订阅状态 → 查询安装信息 → 检查更新并下载 → 下载控制）：

```ts
import { modelManager } from '@kit.ModelManagerSystemKit';
import { BusinessError } from '@kit.BasicServicesKit';

const MODEL_NAME: string = 'sample_model';
const MODEL_SYS_CAP: string = 'SystemCapability.DistributedDataManager.ModelManager';

// 状态变化回调：保持同一引用，取消订阅时才能精确移除。
// 下载进度与授权/异常类通知只经该回调送达，不会作为 Promise 拒绝抛出。
const statusCallback = (info: modelManager.ModelStatusInfo): void => {
  console.info(`status: ${info.status}, progress: ${info.progress}`);
  switch (info.errorCode) {
    case 37004001: // 等待用户授权（信息性通知）
      break;
    case 37004002: // 用户拒绝下载授权
      console.error(`User denied the download authorization, code: ${info.errorCode}`);
      break;
    case 37004003: // 用户同意下载授权（信息性通知，送达后服务自行继续下载）
      console.info('User authorized the download.');
      break;
    case 37003004: // 网络不可用：下载等待网络，网络恢复后自动继续
    case 37003006: // WLAN 不可用：仅 Wi-Fi 模型的同一场景
      console.warn(`Download waiting for the network: ${info.errorCode}`);
      break;
    case 37003005: // 解压过程中磁盘空间不足
    case 37001002: // 下载、拷贝或安装失败
      console.error(`Model processing failed, code: ${info.errorCode}`);
      break;
    default:
      break;
  }
};

// 场景A：订阅状态 + 查询安装信息 + 检查更新并下载。
async function updateFlow(): Promise<void> {
  if (!canIUse(MODEL_SYS_CAP)) {
    console.error('The device does not support the model manager.');
    return;
  }
  try {
    // 1. 先订阅状态变化：进度与异常只经回调送达。
    modelManager.onModelStatusChange(MODEL_NAME, statusCallback);
    // 2. 查询已安装模型的版本、状态与路径。
    const info: modelManager.ModelStatusInfo = await modelManager.getInstallModelInfo(MODEL_NAME);
    // 3. 检查同主版本内是否有更新；有则下载（downloadModel 仅入队请求）。
    const modelInfo: modelManager.ModelInfo = { modelName: MODEL_NAME };
    if (await modelManager.checkModelUpdate(modelInfo)) {
      await modelManager.downloadModel(modelInfo);
    }
    // 4. 按业务时机控制下载任务。
    // await modelManager.pauseDownload(modelInfo);
    // await modelManager.resumeDownload(modelInfo);
    // await modelManager.cancelDownload(modelInfo);
  } catch (err) {
    const error = err as BusinessError;
    console.error(`Code: ${error.code}, message: ${error.message}`);
  } finally {
    // 5. 业务退出时取消订阅。
    modelManager.offModelStatusChange(MODEL_NAME, statusCallback);
  }
}

```

> **说明**：原生 C++ 客户端的完整调用示例见 `test/demo/mms_download_demo.cpp`。

## 系统开发指南

### 构建

本组件属于 OpenHarmony 构建系统，作为 `distributeddatamgr` 子系统进行构建。请在 OpenHarmony 代码根目录执行以下命令，即 `repo sync` 之后 `build.sh` 所在的目录。

编译部件（服务 + 客户端库 + 配置）：

```bash
./build.sh --product-name wukong100 -ccache --build-target model_manager_service
```

编译用例（单元测试 + 模糊测试）：

```bash
./build.sh --product-name wukong100 -ccache --build-target model_manager_service_test
```

> **说明**：`wukong100` 是本仓默认使用的 OpenHarmony 标准系统产品名，并非强制只能在该产品上编译。在另外的标准系统产品（如 `rk3568`）上编译时，将 `--product-name` 替换为对应产品名即可。

具体下载适配实现由独立部件 `model_download_adapter` 提供，产出运行时加载的 `libmms_download_adapter.z.so`：

```bash
./build.sh --product-name wukong100 -ccache --build-target model_download_adapter
```

默认产品镜像会同时包含两个部件。

### 云端模型仓与部署配置

设备通过随镜像预装的只读描述文件 `/system/etc/cloud_config/mms_cloud_server.json` 定义云端服务器：

```json
{
  "serverBaseUrl": "https://gitcode.com/api/v5/repos/openharmony-models/MMS_Model_Repository/raw/"
}
```

服务端从该唯一 `serverBaseUrl` 拉取支持清单（即云端模型仓库中描述可用模型及其版本的 `support_models.json`）并解析模型包，单服务器限制见[约束与限制](#约束与限制)。服务端目录格式契约（描述文件、目录结构、`support_models.json`、`version.json`、模型包与版本规则）统一由模型仓库 [openharmony-models/MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository) 维护，配置与对接说明也见该仓库。

### 自定义扩展：模型配置与下载方式

可裁剪 / 可替换的改动范围：

- **下载适配部件**：默认实现为 `model_download_adapter` 部件，产物 `libmms_download_adapter.z.so` 置于系统库目录（如 `/system/lib64/`），经工厂符号 `CreateModelDownloadAdapter` / `DestroyModelDownloadAdapter` 导出，实现 `interfaces/adapter/i_model_download_adapter.h` 定义的统一下载接口，跨边界数据类型见 `interfaces/adapter/model_download_types.h`。如需使用私有协议/私有通道，可由另一个部件产出 SO 名称不变、工厂 ABI 相同的 SO 接管，服务无需改动。是否启用仅取决于该 SO 是否存在，存在即加载。
- **能力裁剪**：不需要模型下载的产品可不提供适配 SO；SO 缺失时服务仍可启动，仅打印告警，但无具体下载后端可用，下载类操作返回错误。
- **扩展模型配置**：可在 `interfaces/adapter/` 的统一接口面新增配置来源；`modelType` 等枚举可按需扩展，但须同步保持 ABI 契约（工厂符号串、目录结构、`mms_adapter_interface` target）不变。

> **注意**：模型管理服务不内置下载后端。当未提供 `libmms_download_adapter.z.so` 适配部件时，无论 `use_cloud_config` 取值如何，设备均无联网下载能力，只能使用预装模型。

## 约束与限制

以下约束适用于当前版本，各条目均与实际代码行为一致。

### 下载失败与恢复

- 传输失败后，任务直接进入 `DOWNLOAD_FAILED`，没有带退避的自动重试。
- 因网络条件不满足而暂停的任务进入 `DOWNLOAD_PAUSED`，例如仅允许 Wi-Fi 下载时使用蜂窝网络，或使用蜂窝网络下载但尚未获得用户授权。网络条件满足后任务自动续传，无需业务干预。SA 退出后，仅能在 Wi-Fi 重新连接时尝试恢复，SA 启动时不会自动恢复之前未完成的任务。
- 业务需要重试失败的任务时，显式调用 `Resume`；`Resume` 仅在模型状态为 `DOWNLOAD_PAUSED`、`DOWNLOAD_FAILED`、`COPY_FAILED` 或 `INSTALL_FAILED` 时有效。
- 模型管理服务重启后，内存中的下载任务会丢失。SDK 对当前用户的未完成下载最多自动恢复 3 次，Wi-Fi 重连时也会重新触发。通过 `DownloadByAuth` 发起的下载仍通过 `DownloadByAuth` 并沿用业务传入的授权结果恢复。
- 业务通过客户端接口暂停或取消的下载，以及业务通过 `DownloadByAuth` 传入 `DENIED` 撤销授权的下载，SDK 不再自动恢复，需业务重新调用 `DownloadByAuth` 发起下载或者恢复。

### 模型包完整性

- 仅对模型包做 ZIP SHA-256 校验，没有包签名或证书验证，模型包来源的可信性由厂商保证。
- 校验值与模型包来自同一云端仓，因此只能防止传输损坏，不能防止源被篡改。

### 并发与云端配置

- 并发下载上限为编译期常量（`MMS_MAX_CONCURRENT_DOWNLOADS`，默认值为 1），不支持运行时配置。
- `mms_cloud_server.json` 仅含单一 `serverBaseUrl`：支持清单、版本描述与模型包均从该单一地址获取。

### 状态可观察性

- `GetInstallInfo` 仅对已安装模型返回信息；中间态（`DOWNLOADING`、`DOWNLOAD_PAUSED`）只能通过状态回调观察。
- 取消成功仅在模型状态发生变化时推送回调事件；无更新的 `Download` 不推送回调事件。

## 日志

服务进程名为 `dcas_service`，业务 hilog tag 为 `model_manager_service`：

```bash
hilog | grep model_manager_service
```

## 相关仓

- 分布式数据管理子系统：[model_download_adapter](https://gitcode.com/openharmony-sig/distributeddatamgr_model_download_adapter)
- 模型仓库：[MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository)
