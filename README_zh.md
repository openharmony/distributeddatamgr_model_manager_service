# 模型管理服务

## 简介

模型管理服务（Model Manager Service，MMS）是 OpenHarmony 分布式数据管理子系统的功能组件，以系统能力（System Ability，SA ID：66524）形式运行，为设备端 AI 业务提供模型的下载、安装、更新、暂停/恢复等全生命周期管理能力。

**图 1** 模型管理服务架构图

![模型管理服务架构图](figures/model_manager_service_architecture.png)

各模块职责如下。

- **框架层（SystemAPI）**
  - **客户端接口**：以系统 API（SystemAPI）形式提供的客户端入口，封装“检查更新 / 下载 / 暂停 / 恢复 / 取消 / 查询安装信息 / 注册状态回调”等能力，经 IPC 与模型管理 SA 通信，本身不做具体业务。系统应用通过 ArkTS `@ohos.data.modelManager`（随 ArkData Kit 导出）接入；底层另有 C++ innerkit 供服务侧复用。
- **系统服务层（模型管理服务）**
  - **文件管理**
    - **配置管理**：管理模型支持清单与已安装版本，可选择不同配置模式（本地清单或云端清单）。
    - **权限管理**：校验调用方 token 是否持有模型下载相关权限。
    - **老化清理**：清理过期/冗余的版本目录与临时文件。
    - **状态管理**：维护各模型的部署状态与状态流转。
  - **下载管理**
    - **任务调度**：排队、串行执行下载任务。
    - **进度上报**：通过回调向调用方上报下载进度与安装状态。
    - **解压安装**：对下载完成的包执行校验、解压与安装。
    - **授权管理**：处理蜂窝网络下载的用户授权弹窗与授权结果。
  - **下载接口抽象层**：定义统一的模型下载能力接口，屏蔽不同下载实现差异。
  - **下载适配层**：下载能力的具体实现。服务默认使用内置 HTTPS 下载适配，也支持扩展的下载适配实现。
  - **DFX**：日志、异常与可维护性相关能力的横向支撑。

该 SA 运行在名为 `dcas_service` 的独立进程中：随系统开机启动，若连续 60s 无业务交互则自动退出，待有请求时再按需拉起。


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
│   └── innerkits              # 对系统服务提供的 C++ 接口
├── client                     # 模型管理客户端实现
├── services                   # 模型管理 SA 服务实现与 IPC 接口
├── test                       # 单元测试、模糊测试与下载示例
│   ├── demo                   # 下载调用示例
│   ├── unittest               # 单元测试
│   └── fuzztest               # 模糊测试
└── utils                      # 工具模块：解压、文件、定时器、加密等
```


## 构建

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
| `WAITING_AUTH` | 等待用户授权下载。 |
| `COMPILING` | 编译中。 |
| `COMPILE_FAILED` | 编译失败。 |

> 上述枚举定义见 `interfaces/innerkits/model_download_info.h`。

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

### 权限与授权

模型下载相关接口受系统权限保护，服务端在执行前会校验调用方 token 是否持有对应权限：

| 权限 | 关联接口 |
|---|---|
| `ohos.permission.DCAS_OTA_PERMISSION` | `Download`、`CheckUpdate`、`Pause`、`Resume`、`Cancel`、`GetInstallInfo`、`RegisterStatusCallback`、`UnregisterStatusCallback` |
| `ohos.permission.AUTH_MODEL_DOWNLOAD` | `DownloadByAuth` |


## 使用说明

模型管理能力面向两类使用者：**系统应用开发者**（消费能力）与**系统开发者**（裁决并裁剪能力）。

### 一、系统应用开发者：基于 SystemAPI 接入

系统应用通过 ArkTS SystemAPI `@ohos.data.modelManager`（随 ArkData Kit 导出）接入。该模块仅对系统应用、Stage 模型可见，运行在声明了 `SystemCapability.DistributedDataManager.ModelManager.Core` 的设备上。

> 完整可运行的下载示例工程位于 `test/demo/`（入口为 `test/demo/mms_download_demo.cpp`）：先经 MMS 完成检查更新与 HTTPS 下载安装，再用 MindSpore Lite 加载模型并执行一次推理。

```typescript
import { modelManager } from '@kit.ArkData';
import { BusinessError } from '@kit.BasicServicesKit';

const MODEL_NAME = 'ml_face_isface';

// 1. 订阅状态变化（进度 / 安装结果均通过回调送达）
let callback = (info: modelManager.ModelStatusInfo): void => {
  console.info(`status=${info.status}, progress=${info.progress}`);
  if (info.status === modelManager.ModelStatus.READY) {
    console.info('模型已安装就绪');
  }
};
modelManager.on('modelStatusChange', MODEL_NAME, callback);

// 2. 检查更新（同步语义，Promise 返回是否有更新）
modelManager.checkModelUpdate({ modelName: MODEL_NAME })
  .then((hasUpdate: boolean) => {
    if (hasUpdate) {
      // 3. 触发下载：Promise 仅代表任务已被接受，不代表下载完成
      return modelManager.downloadModel({ modelName: MODEL_NAME });
    }
  })
  .catch((err: BusinessError) => {
    console.error(`failed, code=${err.code}, message=${err.message}`);
  });

// 4. 按需暂停 / 恢复 / 取消
// modelManager.pauseDownload({ modelName: MODEL_NAME });
// modelManager.resumeDownload({ modelName: MODEL_NAME });
// modelManager.cancelDownload({ modelName: MODEL_NAME });

// 5. 查询安装信息
modelManager.getInstallModelInfo(MODEL_NAME)
  .then((info: modelManager.ModelStatusInfo) => {
    console.info(`version=${info.modelVersion}, path=${info.modelPath}`);
  });

// 6. 不再需要时反订阅（如页面销毁）
// modelManager.off('modelStatusChange', MODEL_NAME, callback);
```

> 蜂窝网络模型在未获用户授权时调用 `downloadModel` 会触发系统授权弹窗；授权处理方根据用户选择调用 `downloadWithAuthorization` 继续或取消下载，业务应用通过 `on` 回调观察结果即可。

### 二、系统开发者：能力裁决与可裁剪范围

系统开发者决定本部件在具体产品上的能力形态。以下两类均为**可裁剪/可替换点**，须与产品交付对齐。

#### 1. 接入自定义模型服务器（云端配置）

设备通过随镜像预装的只读描述文件选择云端服务器；服务端目录格式契约（描述文件、目录结构、`support_models.json`、`version.json`、模型包与版本规则）统一由模型仓库维护，本组件不再重复：

- **模型仓库（配置与对接说明）**：[openharmony-models/MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository)

裁决要点：

- 设备描述文件路径为 `/system/etc/cloud_config/mms_cloud_server.json`（组件内源文件 `etc/cloud_config/mms_cloud_server.json`），其中 `serverBaseUrl` 指向模型服务器根地址；接入自定义服务器时仅需替换该地址并保证 HTTPS 匿名 GET 可达。
- 是否预装该描述文件由组件特性 `model_manager_service_enable_cloud_config` 控制：预装且文件有效时使用云端清单，缺失时回退本地 ROM/OTA 清单。

#### 2. 自定义扩展：模型配置与下载方式

当前默认实现：

- **配置**：默认内置 HTTPS 云端配置（`CloudConfigManager`）与本地配置（`LocalModelConfigManager`）二选一，云端按周期拉取支持清单。
- **下载**：默认使用内置 HTTPS 下载适配（`HttpDownloadAdapter`，基于 libcurl，直连模型真实地址，支持断点续传）。
- **模型格式**：当前支持 `MSL`（MindSpore Lite）。

可裁剪 / 可替换的改动范围：

- **编译期总闸 `use_cloud_config`**：为 `true`（默认）时编入内置 HTTPS 下载与云端配置并链接 libcurl；为 `false` 时两者不参与编译，产物只剩本地配置 + 厂商扩展下载路径。
- **替换下载通道**：可提供可选的扩展适配 SO（固定名 `libmms_extend.z.so`，置于系统库目录），经工厂符号 `CreateModelDownloadAdapter` / `DestroyModelDownloadAdapter` 导出，实现 `interfaces/adapter/i_model_download_adapter.h` 定义的统一下载接口，即可用私有协议/私有通道接管下载。是否启用完全由该 SO 是否存在决定（存在即加载、缺失即回退内置 HTTPS），无额外 JSON 开关。
- **扩展模型配置 / 运行时**：可在 `interfaces/adapter/` 的统一接口面新增配置来源或运行时适配；`modelType` 等枚举可按需扩展，但须同步保持 ABI 契约（工厂符号串、目录结构、`mms_adapter_interface` target）不变。

> 注意：当 `use_cloud_config=false` 且厂商又未提供扩展 SO 时，设备无任何联网下载能力，只能使用预装模型；产品配置与厂商交付必须对齐。


## 日志

服务进程名为 `dcas_service`，业务 hilog tag 为 `model_manager_service`：

```bash
hilog | grep model_manager_service
```


## 相关仓

**分布式数据管理子系统**

- [distributeddatamgr_model_manager_service](https://gitcode.com/openharmony-sig/distributeddatamgr_model_manager_service)

**模型仓库**

- [MMS_Model_Repository](https://gitcode.com/openharmony-models/MMS_Model_Repository)
