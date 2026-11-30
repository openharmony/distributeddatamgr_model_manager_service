# 模型管理服务

## 简介

模型管理服务（Model Manager Service，MMS）是 OpenHarmony 分布式数据管理子系统的功能组件，以系统能力（System Ability，SA ID：66524）形式运行，为设备端 AI 业务提供模型的下载、安装、更新、暂停/恢复等全生命周期管理能力。

**图 1** 模型管理服务架构图

![模型管理服务架构图](figures/model_management_architecture.png)

各模块职责如下。

- **框架层（System API）**
  - **客户端接口**：以系统 API 形式提供的客户端入口，封装“检查更新 / 下载 / 暂停 / 恢复 / 取消 / 查询安装信息 / 注册状态回调”等能力，经 IPC 与模型管理 SA 通信。
- **系统服务层（模型管理服务）**
  - **文件管理**
    - **配置管理**：管理模型支持清单与已安装版本，可选择不同配置模式（本地清单或云端清单）。
    - **权限管理**：校验调用方 token 是否持有模型下载相关权限。
    - **老化清理**：清理过期/冗余的版本目录与临时文件。
    - **状态管理**：维护各模型的部署状态与状态流转。
  - **下载管理**
    - **任务调度**：对下载任务调度排队。
    - **进度上报**：通过回调向调用方上报下载进度与安装状态。
    - **解压安装**：对下载完成的包执行校验、解压与安装。
  - **下载接口抽象层**：定义统一的模型下载能力接口，屏蔽不同下载实现差异。
  - **下载适配层**：下载能力的具体实现不内置在服务内，而位于独立部件 `model_download_adapter`（产物 `libmms_download_adapter.z.so`），由服务在运行时加载。默认为基于 libcurl 的 HTTPS 适配，也支持以相同固定 SO 名称与工厂 ABI 替换的适配实现。
  - **DFX**：日志、异常与可维护性相关能力的横向支撑。

该 SA 运行在名为 `dcas_service` 的独立进程中：随系统开机启动，若连续 60s 无业务交互则自动退出，待有请求时再按需拉起。

## 场景说明（使用场景）

模型管理服务的典型使用场景：

- **按需下载模型**：设备镜像不预置（或仅预置少量）AI 模型，模型按需从云端模型仓拉取，减小系统镜像体积。
- **静默模型更新**：`CheckUpdate` + `Download` 使已安装模型在同一大版本内保持在最新 minor/patch 版本；进度与结果通过已注册的状态回调上报，无需用户参与。

## 目录

```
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
├── lite                       # 小系统（liteos_a）构建与适配层
├── test                       # 单元测试、模糊测试与下载示例
│   ├── demo                   # 下载调用示例
│   ├── unittest               # 单元测试
│   └── fuzztest               # 模糊测试
└── utils                      # 工具模块：解压、文件、定时器、加密等
```

## 接口说明

模型管理通过 `MMSClient`（单例）向系统服务提供主要能力。所有方法返回 `int32_t` 错误码：`E_OK` 表示本次调用被接受，其它值表示失败（错误码定义见 `mms_error_code.h`）。

| 接口名 | 必填字段 | 返回值 / 出参语义 |
|---|---|---|
| `CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable)` | `modelInfo.name` | 入参只需 `name`。检查过程中服务端会回填 `modelInfo`（候选版本 `version`、状态 `status`、包大小 `modelSize` 等）。`isUpdateAvailable` 为出参：`true` 表示同主版本内有更新的版本。 |
| `Download(const ModelDownloadInfo &info)` | `info.name` | **异步**：返回 `E_OK` 仅代表下载任务已入队，不代表下载完成；下载进度与最终结果通过 `RegisterStatusCallback` 注册的回调上报。 |
| `DownloadByAuth(const ModelDownloadInfo &info, DownloadAuthResult authResult)` | `info.name`、`authResult` | 基于授权结果下载：在用户选择后调用，`authResult` 取 `AUTHORIZED`（同意，继续下载）或 `DENIED`（拒绝）。 |
| `Pause(const ModelDownloadInfo &info)` | `info.name` | 暂停指定模型的下载，目标版本由服务端按已存清单解析，调用方无需提供 `version`。 |
| `Resume(const ModelDownloadInfo &info)` | `info.name` | 恢复已暂停的下载，同样只需 `name`。 |
| `Cancel(const ModelDownloadInfo &info)` | `info.name` | 取消下载并清理该任务的暂存文件。 |
| `GetInstallInfo(const std::string &modelName, ModelDownloadInfo &info)` | `modelName`（独立字符串参数） | `info` 为出参，服务端回填已安装版本 `version`、状态 `status`、安装路径 `path`等。 |
| `RegisterStatusCallback(const ModelDownloadInfo &info, const sptr<IModelStatusCallback> &statusCallback)` | `info.name`、`statusCallback`（非空） | 注册后，该模型的下载/安装状态变更会回调 `statusCallback`。 |
| `UnregisterStatusCallback(const ModelDownloadInfo &info)` | `info.name` | 移除该模型在当前调用方名下注册的状态回调。 |

> `ModelDownloadInfo` 含 `name / path / version / status / isEnabled / progress / modelSize / extParam` 共 8 个字段。调用上述接口时调用方只需按“必填字段”列填写，其余字段由服务端解析或回填，不必预置。

### `ModelDownloadInfo` 字段

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `name` | `std::string` | 模型名称，全链路唯一标识，非空。 |
| `path` | `std::string` | 已安装模型的绝对路径；未安装时为空。 |
| `version` | `std::string` | 版本号，三段 `v<major>.<minor>.<patch>`；从未安装为 `v0.0.0`。 |
| `status` | `ModelStatus` | 部署状态，枚举见下表。 |
| `isEnabled` | `bool` | 该模型条目是否启用（对应清单中的 `enable`）。 |
| `progress` | `uint8_t` | 下载进度百分比，取值 0–100。 |
| `modelSize` | `uint64_t` | 模型包大小，单位为**字节**（原始字节数，非 KB/MB）。 |
| `extParam` | `std::string` | 预留扩展参数 |

### `ModelStatus` 状态枚举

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

> 上述枚举定义见 `model_download_info.h`。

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
| 28180499 | `E_WLAN_UNAVAILABLE` | WLAN 不可用。 |
| 28180502 | `E_NO_PERMISSION` | 无调用权限。 |
| 28180508 | `E_HASH_MISMATCH` | SHA-256 校验不匹配。 |
| 28192768 | `MANAGE_E_INVALID_MODEL_TYPE` | 模型类型无效。 |
| 28192770 | `MANAGE_E_MODEL_CONFIG_EMPTY` | 模型配置为空。 |
| 28192883 | `MANAGE_E_MODEL_INSTALL_FAILED` | 模型安装失败。 |

> 完整列表见 `common/include/mms_error_code.h`。此外，调用 IPC 传输失败时还可能返回底层 IPC 错误码，例如 `5`（`ERR_INVALID_DATA`，数据/序列化异常）。

## 应用开发指南

模型管理能力面向两类使用者：**系统应用开发者**（通过接口消费能力，见本节）与**系统开发者**（构建、裁剪与扩展本部件，见“系统开发指南”）。

### API 入口

系统应用通过 ArkTS 系统接口 `@ohos.data.modelManager` 接入模型管理能力：

```ts
import { modelManager } from '@kit.ModelManagerSystemKit';
```

> 本模块为系统接口（起始版本 26.1.0），仅系统应用可调用；调用前建议使用 `canIUse` 判断设备是否声明系统能力 `SystemCapability.DistributedDataManager.ModelManager`。
> 接口详情见文档仓库 [openharmony/docs](https://gitcode.com/openharmony/docs/zh-cn/application-dev/reference/apis-model-manager-system-kit)。
> 当前已支持的模型可在默认模型仓库 [openharmony-models/MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository) 中查看，也可在该仓库中新增模型。
> 本仓另提供原生 C++ 客户端接口 `MMSClient`（`interfaces/innerkits/mms_client.h`），能力清单见上文"可用接口"。

### 权限与授权

模型下载相关接口受系统权限保护，服务端在执行前会校验调用方 token 是否持有对应权限：

| 权限 | 关联接口 |
|---|---|
| `ohos.permission.DCAS_OTA_PERMISSION` | `downloadModel`、`checkModelUpdate`、`pauseDownload`、`resumeDownload`、`cancelDownload`、`getInstallModelInfo`、`onModelStatusChange`、`offModelStatusChange`、`reportModelUsage` |
| `ohos.permission.AUTH_MODEL_DOWNLOAD` | `downloadWithAuthorization` |


### 示例

系统应用接入模型管理全流程的 ArkTS 示例（订阅状态 → 查询安装信息 → 检查更新并下载 → 下载控制 → 授权结果回传 → 使用上报）：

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
      console.warn('User denied the download authorization.');
      break;
    case 37004003: // 用户同意下载授权（信息性通知，送达后服务自行继续下载）
      console.info('User authorized the download.');
      break;
    case 37003005: // 解压过程中磁盘空间不足
    case 37001002: // 下载、拷贝或安装失败
      console.error(`Model processing failed: ${info.errorCode}`);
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
    // 3. 检查同大版本内是否有更新；有则下载（downloadModel 仅入队请求）。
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

// 场景B：授权弹窗应用在用户决策后回传授权结果（需 ohos.permission.AUTH_MODEL_DOWNLOAD）。
async function reportAuthResult(): Promise<void> {
  const modelInfo: modelManager.ModelInfo = { modelName: MODEL_NAME };
  await modelManager.downloadWithAuthorization(modelInfo, modelManager.DownloadAuthResult.AUTHORIZED);
}

// 场景C：使用模型前上报使用行为，刷新最近使用时间（用于使用统计与老化治理）。
async function reportUsage(): Promise<void> {
  await modelManager.reportModelUsage(MODEL_NAME);
}
```

> 原生 C++ 客户端的完整调用示例见 `test/demo/mms_download_demo.cpp`。

### 事件语义说明

- `downloadModel` 的 Promise 正常解析仅代表任务已入队（模型已有下载任务时立即解析）。
- 中间态（`DOWNLOADING`、`DOWNLOAD_PAUSED` 等）与授权类通知（37004001/37004002/37004003）**只能**通过 `onModelStatusChange` 回调的 `status`/`errorCode` 字段送达，不会作为 Promise 拒绝抛出。
- `getInstallModelInfo` 仅对已安装模型返回信息，未安装时抛出"模型未安装"错误码。
- 取消成功与"模型已是最新"（37002004）有意**不推送**回调事件；取消后用 `getInstallModelInfo` 确认状态（存在已安装版本时为 `READY`，否则为 `UNDOWNLOADED`），已是最新则由 Promise 拒绝显式告知。

## 系统开发指南

### 构建

本组件属于 OpenHarmony 构建系统，作为 `distributeddatamgr` 子系统进行构建。在仓库根目录（即 `repo` 拉取后的代码根目录，如 `repo sync` 之后）执行以下命令。

编译部件（服务 + 客户端库 + 配置）：

```bash
./build.sh --product-name wukong100 -ccache --build-target model_manager_service
```

编译用例（单元测试 + 模糊测试）：

```bash
./build.sh --product-name wukong100 -ccache --build-target model_manager_service_test
```

> `wukong100` 是本仓默认使用的 OpenHarmony 标准系统产品名，并非强制只能在该产品上编译。在其他标准系统产品（如 `rk3568`）上编译时，把 `--product-name` 替换为对应产品名即可。

具体下载后端不在本部件内编译，而由独立部件 `model_download_adapter`（同级目录 `foundation/distributeddatamgr/model_download_adapter`）提供，产出运行时加载的 `libmms_download_adapter.z.so`：

```bash
./build.sh --product-name wukong100 -ccache --build-target model_download_adapter
```

默认产品镜像会同时包含两个部件，从而在运行时具备 `libmms_download_adapter.z.so`。

### 云端模型仓与部署配置

设备通过随镜像预装的只读描述文件 `/system/etc/cloud_config/mms_cloud_server.json` 选择云端服务器：

```json
{
  "serverBaseUrl": "https://gitcode.com/api/v5/repos/openharmony-models/MMS_Model_Repository/raw/"
}
```

服务端从该唯一 `serverBaseUrl` 拉取支持清单并解析模型包（单服务器限制见“约束与限制”）。服务端目录格式契约（描述文件、目录结构、`support_models.json`、`version.json`、模型包与版本规则）统一由模型仓库维护，本组件不再重复：

- **模型仓库（配置与对接说明）**：[openharmony-models/MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository)

### 自定义扩展：模型配置与下载方式

当前默认实现：

- **配置**：默认内置 HTTPS 云端配置（`CloudConfigManager`）与本地配置（`LocalModelConfigManager`）二选一，云端按周期拉取模型支持清单。
- **下载**：默认 HTTPS 下载适配（`HttpDownloadAdapter`，基于 libcurl，直连模型真实地址，支持断点续传）由独立部件 `model_download_adapter` 提供，产物为 `libmms_download_adapter.z.so`；服务核心不内置任何下载后端。
- **模型格式**：当前支持 `MSL`（MindSpore Lite）。

可裁剪 / 可替换的改动范围：

- **云端配置编译期总开关 `use_cloud_config`**：为 `true`（默认）时编入 HTTPS 云端配置（`CloudConfigManager`）并为云端配置链接 libcurl；为 `false` 时仅不编入云端配置，保留本地配置。具体下载后端与该开关无关，位于独立部件 `model_download_adapter`。
- **下载适配部件**：默认后端为 `model_download_adapter` 部件（`libmms_download_adapter.z.so`，置于系统库目录），经工厂符号 `CreateModelDownloadAdapter` / `DestroyModelDownloadAdapter` 导出，实现 `interfaces/adapter/i_model_download_adapter.h` 定义的统一下载接口（跨边界数据类型见 `interfaces/adapter/model_download_types.h`）。如需使用私有协议/私有通道，可由另一个部件产出同名固定 SONAME、相同工厂 ABI 的 SO 接管，服务核心无需改动。是否启用仅取决于该 SO 是否存在（存在即加载）。
- **能力裁剪**：不需要模型下载的产品可不提供适配 SO；SO 缺失时服务仍可启动，仅打印告警，但无具体下载后端可用，下载类操作返回错误。
- **扩展模型配置**：可在 `interfaces/adapter/` 的统一接口面新增配置来源；`modelType` 等枚举可按需扩展，但须同步保持 ABI 契约（工厂符号串、目录结构、`mms_adapter_interface` target）不变。

> 注意：服务核心不内置下载后端。当未提供 `libmms_download_adapter.z.so` 适配部件时（无论 `use_cloud_config` 取值如何），设备均无联网下载能力，只能使用预装模型；产品配置必须对齐。

## 约束与限制

以下约束适用于当前版本，各条目均与实际代码行为一致：

| 领域 | 约束 |
|---|---|
| 失败重试 | 传输失败即终止于 `DOWNLOAD_FAILED`，无带退避的自动重试；恢复需客户端显式 `Resume`，或等系统事件（Wi-Fi 重连）重新触发挂起任务。 |
| 包完整性 | 仅做整包 ZIP SHA-256 校验，无包签名/证书验证；校验值与模型包来自同一云端仓，只能防传输损坏，不能防源被篡改。 |
| 并发 | 并发下载上限为编译期常量（`MAX_CONCURRENT_DOWNLOADS = 3`），不支持运行时配置。 |
| 云端服务器 | `mms_cloud_server.json` 仅含单一 `serverBaseUrl`：支持清单、版本描述与模型包均从该单一地址获取。 |
| 可观察性 | `GetInstallInfo` 仅对已安装模型返回信息；中间态（`DOWNLOADING`、`DOWNLOAD_PAUSED`）只能通过状态回调观察；取消成功与无更新的 `Download` 不推送回调事件。 |

## 日志

服务进程名为 `dcas_service`，业务 hilog tag 为 `model_manager_service`：

```bash
hilog | grep model_manager_service
```

## 相关仓

**分布式数据管理子系统**

- [distributeddatamgr_model_manager_service](https://gitcode.com/openharmony-sig/distributeddatamgr_model_manager_service)
- [model_download_adapter](https://gitcode.com/openharmony-sig/distributeddatamgr_model_download_adapter)

**模型仓库**

- [MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository)
