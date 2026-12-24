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
    - **配置管理**：管理模型支持的配置信息，可选择不同配置模式（本地配置或云端配置）。
    - **权限管理**：校验调用方 token 是否持有模型管理接口访问权限。
    - **版本清理**：更新完成后删除同一主版本内低于已安装版本的版本目录；服务启动时删除所属模型不在模型清单中的模型目录。
    - **状态管理**：维护各模型的状态。
  - **下载管理**
    - **任务调度**：对模型下载任务调度。
    - **进度上报**：通过回调向调用方上报下载进度、安装等模型状态。
    - **解压安装**：对下载完成的包执行校验、解压与安装。
  - **下载接口抽象层**：定义统一的模型下载能力接口，屏蔽不同下载实现差异。
  - **下载适配层**：下载适配的具体实现（HTTPS 下载、断点续传）源码位于本仓 `framework/native/model_download_adapter/`，随本仓的 `mms_utils` 目标一起编译进 `libmms_utils.z.so`，运行时不加载独立的适配器 SO。
  - **DFX**：日志、异常与可维护性相关能力。

该 SA 运行在名为 `dcas_service` 的独立进程中：系统开机完成后按需拉起，连续 60 秒没有请求时自动退出（下载、安装或授权请求进行中时不退出），有新的请求到达时再次按需拉起。

## 场景说明（使用场景）

模型管理服务的典型使用场景：

- **按需下载模型**：系统镜像不预置 AI 模型，业务按需通过模型管理触发模型的云端下载，以减小系统镜像体积。
- **模型更新**：已安装的模型，无需进行系统版本升级，实时从云端更新最新版本。
- **版本清理**：服务启动时删除所属模型不在模型清单中的模型目录；更新完成后删除同一主版本内低于已安装版本的版本目录。没有基于使用情况的老化删除，也没有供客户端删除已安装模型的接口。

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
│   └── native
│       ├── model_manager          # 下载、文件、配置与状态管理
│       ├── model_auth_manager     # 下载授权
│       ├── model_download_adapter # 内置 HTTPS 下载适配器
│       └── model_utils            # 版本工具、偏好设置、XML 解析
├── interfaces                 # 对外接口
│   ├── adapter                # 下载适配接口
│   └── innerkits              # 原生客户端接口（MMSClient）
├── client                     # 模型管理客户端实现
├── services                   # 模型管理 SA 服务实现与 IPC 接口
├── lite_adapter               # 小系统（liteos_a）构建与适配层
├── test                       # 单元测试、模糊测试与下载示例
│   ├── demo                   # 下载调用示例
│   ├── unittest               # 单元测试
│   └── fuzztest               # 模糊测试
├── utils                      # 工具模块：解压、文件、定时器、加密等
├── patches                    # 本组件依赖的其它仓库的补丁（patches.json）
├── model_manager_service.gni  # 组件路径与编译开关
├── bundle.json                # 部件声明（子组件与测试清单）
└── BUILD.gn                   # 部件编译入口
```

## Inner Kit接口说明

模型管理通过 `MMSClient`（单例）向系统服务提供主要能力。所有方法返回 `int32_t` 错误码：`E_OK` 表示本次调用被接受，其它值表示失败（错误码定义见 `mms_error_code.h`）。

| 接口名 | 必填字段 | 返回值 / 出参语义 |
|---|---|---|
| `CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable)` | `modelInfo.name` | 入参只需 `name`。有更新时，服务端根据支持清单和已安装版本回填 `modelInfo` 的候选版本 `version`、路径 `path`，并把状态 `status` 置为 `NEED_UPDATE`；无更新时，`version` 为已安装版本，服务端不改写 `path` 与 `status`。HTTPS 模型不回填 `modelSize`。`isUpdateAvailable` 为出参：`true` 表示同主版本内有更新的版本；从未下载过的模型按最新版本报告为有更新。 |
| `Download(const ModelDownloadInfo &info)` | `info.name` | **异步**：返回 `E_OK` 仅代表下载任务已入队，不代表下载完成；下载进度与最终结果通过 `RegisterStatusCallback` 注册的回调上报。 |
| `DownloadByCaller(const ModelDownloadInfo &info, int32_t callerPid, uint32_t callerTokenId)` | `info.name`、`callerPid`、`callerTokenId` | 与 `Download` 走同一套下载流程。两个 ID 只在需要用户授权时使用（模型同时允许蜂窝网络且尚未获得授权）：授权弹窗针对 `callerPid`、`callerTokenId` 所标识的应用弹出，即替其请求下载的那个应用。`Download` 此时使用 IPC 调用方，`DownloadByCaller` 则使用传入的参数。 |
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
| `WAITING_AUTH` | 等待用户授权下载。仅声明该值：下载服务从不设置此状态。授权弹窗显示期间，下载请求返回 `MANAGE_E_WAITING_AUTH`（28193023），用户的授权结果通过回调的错误码上报（`MANAGE_USER_AGREE` 或 `MANAGE_E_USER_DENIED`）。 |
| `COMPILING` | 模型编译中。仅声明该值；本仓没有代码设置此状态。 |
| `COMPILE_FAILED` | 模型编译失败。仅声明该值；本仓没有代码设置此状态。 |

> 上述枚举定义见 `model_download_info.h`。经 IPC 接收 `ModelDownloadInfo` 时不接受 `WAITING_AUTH` 及其之后的取值（`ReadFromParcel` 会拒绝）。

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
| 28180496 | `E_MODEL_NOT_FOUND` | 模型文件或目录未找到（文件操作返回）。 |
| 28180498 | `E_WLAN_UNAVAILABLE` | WLAN 不可用。 |
| 28180501 | `E_NO_PERMISSION` | 无调用权限。 |
| 28180507 | `E_HASH_MISMATCH` | SHA-256 校验不匹配。 |
| 28180508 | `E_NO_MORE_TASKS` | 在途任务已满（下载中 3 个加等待 2 个），本次请求未入队，可稍后重试。 |
| 28192768 | `MANAGE_E_INVALID_MODEL_TYPE` | 模型类型无效。 |
| 28192770 | `MANAGE_E_MODEL_CONFIG_EMPTY` | 模型配置为空。 |
| 28192771 | `MANAGE_E_MODEL_TYPE_NOT_FOUND` | 模型不在配置清单中（`GetInstallInfo` 返回）。 |
| 28192773 | `MANAGE_E_MODEL_NOT_PRE_INSTALL` | 模型在清单中但尚未安装（安装版本为 `v0.0.0`）；`GetInstallInfo` 对这类模型返回此码。启用云端配置后，清单中尚未下载的模型属于这种情况。 |
| 28192801 | `MANAGE_E_MODEL_INSTALL_FAILED` | 模型安装失败。 |

> 完整列表见 `common/include/mms_error_code.h`。此外，调用 IPC 传输失败时还可能返回底层 IPC 错误码，例如 `5`（`ERR_INVALID_DATA`，数据/序列化异常）。

## 应用开发指南

模型管理能力面向：**系统应用开发者**（通过接口消费能力）。

### API 入口

系统应用通过 ArkTS 系统接口 `@ohos.data.modelManager` 接入模型管理能力：

```ts
import { modelManager } from '@kit.ModelManagerSystemKit';
```

> 本模块为系统接口（起始版本 26.1.0），仅系统应用可调用；调用前建议使用 `canIUse` 判断设备是否声明系统能力 `SystemCapability.DistributedDataManager.ModelManager`。
> ArkTS接口详情见文档仓库 [openharmony/docs](https://gitcode.com/openharmony/docs/zh-cn/application-dev/reference/apis-model-manager-system-kit)。
> 当前已支持的模型可在默认模型仓库 [openharmony-models/MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository) 中查看，也可在该仓库中新增模型。

### 接口与权限

相关接口受系统权限保护，服务端在执行前校验调用方 token 是否持有对应接口要求的权限（`AccessTokenKit::VerifyAccessToken`，见 `services/src/model_manager_service.cpp`）：

| 权限 | ArkTS 接口（`@ohos.data.modelManager`） | `MMSClient` 方法 |
|---|---|---|
| `ohos.permission.DCAS_OTA_PERMISSION` | `checkModelUpdate`、`getInstallModelInfo`、`downloadModel`、`pauseDownload`、`resumeDownload`、`cancelDownload`、`onModelStatusChange`、`offModelStatusChange` | `CheckUpdate`、`GetInstallInfo`、`Download`、`Pause`、`Resume`、`Cancel`、`RegisterStatusCallback`、`UnregisterStatusCallback` |
| `ohos.permission.AUTH_MODEL_DOWNLOAD` | `downloadWithAuthorization` | `DownloadByCaller`、`DownloadByAuth` |
| `ohos.permission.DCAS_RUN_MODEL` | （无） | （无；服务接口 `LoadModel`、`RunModel`、`UnloadModel` 校验该权限，但 `MMSClient` 未对外暴露这些方法） |

> ArkTS 一列列出公开接口文档中标注了该权限的接口；`MMSClient` 一列列出本仓服务端实现中校验该权限的方法。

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
```

> 原生 C++ 客户端的完整调用示例见 `test/demo/mms_download_demo.cpp`。

## 系统开发指南

### 构建

本组件属于 OpenHarmony 构建系统，作为 `distributeddatamgr` 子系统进行构建。在仓库根目录（即 `repo` 拉取后的代码根目录，如 `repo sync` 之后）执行以下命令。

编译部件（服务 + 客户端库 + 配置）：

```bash
./build.sh --product-name wukong100 -ccache --build-target model_manager_service
```

编译测试与示例程序（`bundle.json` 的 `test` 清单：模型管理、下载适配器与客户端的单元测试，模糊测试和示例程序）：

```bash
./build.sh --product-name wukong100 -ccache --build-target model_manager_service_test
```

> `wukong100` 是本文示例使用的 OpenHarmony 标准系统产品名，并非强制只能在该产品上编译。在别的标准系统产品（如 `rk3568`）上编译时，把 `--product-name` 替换为对应产品名即可。

下载适配层随本仓一起编译：源码在 `framework/native/model_download_adapter/`，编入 `mms_utils` 目标（产物 `libmms_utils.z.so`），不需要单独构建下载适配器。只构建该库时：

```bash
./build.sh --product-name wukong100 -ccache --build-target mms_utils
```

### 云端模型仓与部署配置

设备通过随镜像预装的只读描述文件 `/system/etc/cloud_config/mms_cloud_server.json` 定义云端服务器：

```json
{
  "serverBaseUrl": "https://gitcode.com/api/v5/repos/openharmony-models/MMS_Model_Repository/raw/"
}
```

服务端从该唯一 `serverBaseUrl` 拉取支持清单并解析模型包（单服务器限制见“约束与限制”）。服务端目录格式契约（描述文件、目录结构、`support_models.json`、`version.json`、模型包与版本规则）统一由模型仓库维护：

- **模型仓库（配置与对接说明）**：[openharmony-models/MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository)

### 自定义扩展：模型配置与下载方式

可裁剪 / 可替换的改动范围：

- **下载适配目录**：默认实现位于本仓 `framework/native/model_download_adapter/`，编译进 `libmms_utils.z.so`（`mms_utils` 目标的产物），运行时不加载独立的 `libmms_download_adapter.z.so`。服务经 `MmsExtendLoader` 直接调用工厂符号 `CreateModelDownloadAdapter` / `DestroyModelDownloadAdapter` 获取适配器实例，适配器实现 `interfaces/adapter/i_model_download_adapter.h` 定义的统一下载接口（跨边界数据类型见 `interfaces/adapter/model_download_types.h`）。如需使用私有协议/私有通道，替换该目录下的实现并保持工厂符号名与接口契约不变，服务其余部分无需改动。
- **能力裁剪**：下载适配器没有单独的编译开关，适配器及其工厂一并编入 `mms_utils`，服务通过直接调用工厂获取适配器。替换后的工厂返回空指针时，服务仍可启动并打印告警，但没有可用的下载后端，下载类操作返回错误。
- **扩展模型配置**：可在 `interfaces/adapter/` 的统一接口面新增配置来源；`modelType` 等枚举可按需扩展，但须同步保持接口契约（工厂符号串、目录结构、`mms_adapter_interface` target）不变。

> 注意：模型管理服务的联网下载能力由上述适配层提供，适配层随 `libmms_utils.z.so` 一起部署。服务启动时若没有可用的下载适配器，服务仍可启动，已安装的模型仍可查询，但下载类操作返回错误。

## 约束与限制

以下约束适用于当前版本，各条目均与实际代码行为一致：

| 领域 | 约束 |
|---|---|
| 失败重试 | 传输失败即终止于 `DOWNLOAD_FAILED`，无带退避的自动重试；恢复需客户端显式 `Resume`/`Download`，或由系统事件（Wi-Fi 重连）重新触发挂起任务。传输过程中网络接口被关闭（如关闭 Wi-Fi 开关）时按传输失败处理：任务以 `DOWNLOAD_FAILED`（28192803）结束，已下载的部分文件保留，业务再次请求（HTTPS 模型需 Wi-Fi 已连接）时从断点继续。 |
| 模型包完整性 | 仅做模型包 ZIP SHA-256 校验，无包签名/证书验证；校验值与模型包来自同一云端仓，只能防传输损坏，不能防源被篡改。没有校验值时不安装模型包：云端模型的校验值取自其版本描述（`version.json`）的 `checksum` 字段。取不到版本描述时不请求模型包，按下载失败上报 `DOWNLOAD_FAILED`（28192803）；取到版本描述但其中没有 `checksum` 时同样不请求模型包，按安装失败上报 `INSTALL_FAILED`（28192801）。非 HTTPS 类型（由服务侧校验）的模型在适配层提供不了校验值时同样拒绝安装（`INSTALL_FAILED`）。 |
| 并发 | 同时在下载的任务数上限与等待队列容量均为编译期常量：在下载 3 个（`MAX_CONCURRENT_DOWNLOADS`）、等待 2 个（`MAX_WAITING_DOWNLOADS`），合计在途 5 个，不支持运行时配置。在途已满（3 + 2）时再提交新的不同模型，`Download` 同步返回 `E_NO_MORE_TASKS`（28180508），该请求不入队、不发起网络连接，既有任务计数不变。对已在下载或已在等待队列中的模型重复调用 `Download` 返回 `E_OK`（幂等受理）：不新增等待占位，不重启或打断既有任务。因网络中断而挂起（`DOWNLOAD_PAUSED`）的任务同样如此受理：重复请求到达时网络条件已满足（HTTPS 模型需 Wi-Fi 已连接）则重新排入下载队列，有空闲下载位时按受理顺序从断点续传（有空位时立即开始）；未满足则保持挂起，请求返回 `E_OK`。等待任务按受理顺序补位：一路下载结束后，最早受理的等待任务自动开始下载。以上幂等受理与过载同步拒绝由编译开关 `mms_use_concurrent_download_queue` 控制（默认开启）；关闭时仍为 3 路并发下载，但不做过载同步拒绝，等待任务数量不设上限。该开关仅作用于标准系统，小型系统（lite）始终开启。在途已满时，对处于暂停或失败状态的模型调用 `Resume` 同样返回 `E_NO_MORE_TASKS`（28180508）；SDK 自动重新提交的触发下载同样受在途上限约束，被拒绝的模型需要应用重新调用 `Download`。 |
| 云端配置管理 | 云端支持清单（`support_models.json`）仅在 Wi-Fi 连接时拉取。服务自身不做周期性定时刷新，只在两类场景触发：服务启动（本地配置缺失时立即拉取，否则受 24 小时最小间隔约束）、业务调用 `CheckUpdate`（同样受 24 小时最小间隔约束，期间不重复拉取）。这类调用的一个来源是客户端 SDK：业务进程存活期间，`MMSClient` 每 12 小时对每个已注册状态回调的模型调用一次 `CheckUpdate`，发现有更新时通过该回调告知业务。非 Wi-Fi 时跳过本次刷新且不发起网络请求。配置源只有一个 `serverBaseUrl`（`mms_cloud_server.json`），不支持多配置源。清单整体非法（非 JSON、缺少 `modellist` 数组）时拒绝本次结果并保留既有配置；单个条目非法（缺少必需字段或类型不支持）时只忽略该条目。第一次拉取成功之前，以本地内置配置提供查询基线。拉取或解析失败不自动重试，等待下一次刷新触发。沙箱内的 `install_models.json` 按"备份—写入—恢复—清理"原子化更新，写入中断后下次初始化自动恢复为上一份完整内容。 |
| 断点续传 | 恢复分两档：传输中断后保留已下载的部分文件（`<模型>.zip.part`），服务存活期间网络恢复（Wi-Fi 重连）时自动续传，挂起的下载也可由业务再次请求（`Download`/`Resume`，HTTPS 模型需 Wi-Fi 已连接）后继续；服务重启后服务自身不自动续传，业务再次触发（`Download`/`Resume`）时从断点继续。客户端 SDK 另有一层补充行为：业务进程存活且该下载未被业务暂停或取消时，服务异常退出后 SDK 会在约 10 秒后自动重新提交该下载（同一模型最多 3 次），服务被按需拉起后从断点继续。服务器不接受断点偏移（忽略 Range 请求或返回 416）时，丢弃部分文件并在同一次下载内自动从 0 完整重新下载。HTTPS 下载仅在 Wi-Fi 连接时进行，无 Wi-Fi 时不建立网络连接：对仅限 Wi-Fi 的模型，请求被受理（返回 `E_OK`）并挂起，Wi-Fi 恢复后自动开始；对允许蜂窝网络的模型，`Download` 同步返回 `E_WLAN_UNAVAILABLE`（28180498）。整包 SHA-256 校验是下载完成的唯一校验：续传拼接后的包校验失配时，在本次下载内从 0 完整重下一次；完整包仍失配则上报 `INSTALL_FAILED`（不置 `READY`）并删除包文件。模型配置与校验值的内容合法性由厂商保证，服务不做签名校验。`IModelDownloadAdapter` 的 `CheckModelInfo`、`RegisterAutoUpgrade` 两个接口在 HTTPS 适配层中不支持（保留接口，无对应能力）。 |
| 网络条件 | 没有“WLAN 自动下载”开关，服务也不读取任何相关设置：Wi-Fi 连接后，下载请求直接执行（见“断点续传”）。错误码 `E_WLAN_SWITCH_CLOSE`（28180499）作为保留值存在，不会再返回。 |
| 云端服务器 | `mms_cloud_server.json` 仅含单一 `serverBaseUrl`：支持清单、版本描述与模型包均从该单一地址获取。 |
| 可观察性 | `GetInstallInfo` 仅对已安装模型返回信息；中间态（`DOWNLOADING`、`DOWNLOAD_PAUSED`）只能通过状态回调观察；取消成功与无更新的 `Download` 不推送回调事件。 |

## 日志

服务进程名为 `dcas_service`，业务 hilog tag 为 `model_manager_service`：

```bash
hilog | grep model_manager_service
```

## 相关仓

**分布式数据管理子系统**

- [model_download_adapter](https://gitcode.com/openharmony-sig/distributeddatamgr_model_download_adapter)（下载适配器仓库，仅供参考；本组件使用的下载适配器已内置在本仓 `framework/native/model_download_adapter/` 下）

**模型仓库**

- [MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository)
