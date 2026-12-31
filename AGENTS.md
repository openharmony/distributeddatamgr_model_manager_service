# AGENTS.md

本文件是 `model_manager_service` 仓库的总入口，面向在本仓库中执行任务的编码代理和新加入的开发者。它只给出仓库的全貌和必须先知道的规则，详细内容放在 [`doc/`](doc/) 下的知识库中。

## 1. 这个仓库是什么

模型管理服务（Model Manager Service，MMS）是 OpenHarmony 分布式数据管理子系统（`distributeddatamgr`）的部件 `model_manager_service`。它以系统能力 **SA 66524** 运行在独立进程 `dcas_service` 中，为设备端 AI 业务提供模型的管理能力：

| 能力 | 说明 |
|---|---|
| 下载与安装 | 业务按需从云端下载模型，支持 HTTPS、插件（PLUGIN）、云 ROM（CLOUD_ROM）三种更新通道 |
| 下载控制 | 暂停、恢复、取消；网络不满足或蜂窝网络未授权时自动暂停 |
| 授权 | 蜂窝网络下载需要用户授权；支持服务内置弹窗和业务自行弹窗两种方式 |
| 更新 | 检查同主版本内是否有新版本并更新，不需要升级系统 |
| 清理与老化 | 业务通过 `CleanModel` 主动删除模型；长期未使用的模型在服务停止时自动清理 |
| 运行时 | 加载、推理、卸载模型，以及在线编译（由仓库之外的运行时扩展实现） |
| 遥测 | 记录模型的下载、删除和最近使用时间，并通过 HiSysEvent 上报 |

系统镜像不预置 AI 模型，这是本部件存在的直接原因：减小镜像体积，并让模型可以独立于系统版本更新。

## 2. 目录结构

| 目录 | 内容 | 依赖方向 |
|---|---|---|
| `interfaces/` | 对外契约：客户端接口（`innerkits/mms_client.h`）、IPC 数据结构、下载适配器和运行时扩展的接口（`adapter/`） | 最底层，不含服务端和业务逻辑的源文件（`adapter/` 的构建目标引用 IDL 生成代码和 `utils` 中的 `mms_common`） |
| `common/` | 路径与权限常量（`common.h`）、错误码（`mms_error_code.h`） | 最底层 |
| `utils/` | 定时器、文件、ZIP、SHA-256、SO 加载、日志宏 | 依赖 `interfaces`、`common` |
| `framework/` | 业务核心：下载调度、请求编排、状态机、清单、授权、老化、遥测、Preference 封装 | 依赖 `utils` |
| `services/` | SA 入口：生命周期、权限校验、IPC 分派、回调管理 | 依赖 `framework` |
| `client/` | 原生客户端 `MMSClient`：按需拉起服务、自动恢复、周期更新检查 | 不依赖 `services/src` 和 `framework/native`；构建上依赖 IDL 生成代码和 `utils` |
| `sdk/` | ArkTS 接口 `@ohos.data.modelManager`：NAPI 与 ANI 两套桥接、错误码映射 | 依赖 `client` |
| `lite_adapter/` | 轻量系统（liteos_a）适配层：`samgr_lite` 注册、`ipc_single` 编解码、平台垫片 | 当前无法编译，见第 6 节 |
| `test/` | 单元测试、模糊测试、端到端示例、JS 用例（仓内没有 XTS 用例） | — |
| `etc/` | SA 注册文件（`sa_profile/`）、进程配置（`init/`）、遥测事件定义（`hisysevent/`） | — |
| `doc/` | 知识库：架构、接口规格、编码规范、开发指南、测试方法 | — |

**依赖只能单向**：`services → framework → utils → interfaces/common`。`client/` 和 `sdk/` 不得依赖任何服务端实现。

这是代码层面的分层，构建目标与目录并不一一对应：`framework/common/` 下的源文件和 `framework/native/model_utils/src/preference_manager.cpp` 被编入 `utils` 的构建目标（见 `utils/BUILD.gn`）；`framework/native/` 的其余源文件编入 `services` 的 `mms_service`（见 `services/BUILD.gn`）。`framework/` 下没有自己的构建文件。

仓内没有嵌套的 `AGENTS.md` 或 `CLAUDE.md`，目录级别的指引只有本文件和 `doc/`。

**改哪里，先读什么**（`01` 架构总览、`02` 接口与数据规格、`03` 编码规范与安全要求、`04` 开发指南、`05` 测试与验证，即 `doc/` 下各文件名的编号前缀）：

| 要改的位置 | 先读 |
|---|---|
| `services/`：SA 入口、权限校验、IPC 分派、回调分发 | `02` 第 2.1、2.2、2.7 节；`03` 第 5 节；`01` 第 12 节 |
| `framework/native/model_manager/`：请求编排、下载调度 | `01` 第 5、6、9.1、9.2 节；`03` 第 2、7 节；`04` 第 2.6、2.7 节 |
| 同上目录中的清单读写（`local_config_manager.cpp`、`cloud_config_manager.cpp`） | `02` 第 9 节；`03` 第 4、6 节；`04` 第 2.4 节 |
| `framework/native/model_auth_manager/`：授权 | `01` 第 8 节；`02` 第 2.5、3.5 节；`04` 第 2.9 节 |
| `framework/native/model_aging_manager/`、`model_telemetry_manager/`：老化、遥测 | `01` 第 9.3、9.4 节；`03` 第 4.3 节 |
| `framework/native/model_utils/`：版本解析、XML 解析、Preference 封装 | `04` 第 2.10 节；`03` 第 4.1 节（版本号格式）、第 6 节（文件写入） |
| `framework/common/`：网络状态、公共事件 | `01` 第 5.4 节；`04` 第 2.6 节 |
| `interfaces/`：客户端接口、IPC 数据结构、扩展接口 | `02` 第 3、4、5 节；`04` 第 2.5 节；`03` 第 12 节 |
| `client/`：`MMSClient` | `02` 第 5 节 |
| `sdk/`：NAPI、ANI、错误码映射 | `02` 第 6、7、8.2、8.3 节；`04` 第 2.1 节（新增接口的同步点）、第 2.8 节 |
| `common/include/mms_error_code.h` | `02` 第 8 节；`04` 第 2.8 节 |
| `utils/`：定时器、文件、ZIP、SO 加载 | `01` 第 5.6 节；`03` 第 3、6 节 |
| `etc/`：SA 注册、进程配置 | `01` 第 2 节 |
| `test/` | `05` |

任务描述或日志中出现槽位、更新方式、老化、授权、适配器等不熟悉的术语时，先查 [`doc/README.md`](doc/README.md) 的「术语」一节，每项都标明了详解所在的章节。

## 3. 一次请求经过哪些代码

```
ArkTS 应用      @ohos.data.modelManager                     sdk/ets（ANI）、sdk/napi
原生调用方      MMSClient                                    client/
                        │ IPC（Binder，services/interface/IModelManagerService.idl，17 个方法）
                        ▼
SA 入口         ModelManagerService                        services/src/model_manager_service.cpp
                初始化检查 → 权限校验 → 入参校验 → 业务
                        ▼
请求编排        ModelFileManager                           framework/native/model_manager/
                        ▼
下载调度        ModelDownloadManager（槽位、队列、网络门控）
                        ▼
下载后端        IModelDownloadAdapter                       仓库之外：libmms_download_adapter.z.so
运行时          IModelRuntimeExtend                         仓库之外：libmms_runtime_extend.z.so
```

新增一项能力时，这条链路上的每一层都要补齐，顺序和同步点见 [`doc/04-development-guide.md`](doc/04-development-guide.md) 第 2.1 节。

## 4. 必须先知道的代码事实

以下事实最容易写错，改动前请确认。

| 事实 | 说明 |
|---|---|
| 两个扩展不在本仓库 | 下载后端和运行时扩展都是运行时 `dlopen` 的 SO，只通过 `interfaces/adapter/` 的纯虚接口和 C 风格工厂符号耦合。接口、结构体布局、枚举取值、SO 文件名、工厂符号名共同构成 **ABI 契约** |
| 服务按需拉起、空闲卸载 | 每个 IPC 入口都会重设 30 秒的延迟卸载定时器；有待授权请求、正在下载或有模型处于部署中时不卸载。因此所有单例都必须能反复「停止 → 重新初始化」 |
| 并发下载上限是编译期常量 | `MMS_MAX_CONCURRENT_DOWNLOADS`，代码默认值是 1，不能在运行时配置 |
| 写模型状态只能走迁移表 | `ModelStatusManager::SetModelStatus` 先查 `BuildValidTransitions`。新增状态必须同时补上出口迁移和启动时的收敛规则 |
| 适配器回调可能迟到、来自任意线程 | 处理前先确认任务仍在槽位或队列中；每条退出路径都要释放槽位 |
| 客户端与服务端可能版本不一致 | `ModelDownloadInfo` 的序列化顺序、IDL 的接口顺序、`ModelStatus` 和错误码的已有取值只能追加，不能修改或插入 |
| 模型目录锁是与运行时扩展的约定 | 清理方对安装目录内的 `.lock` 加独占锁；运行中的模型靠运行时扩展持有共享锁保护，本仓库不获取共享锁 |
| 仓内代码不使用异常 | 没有 `try` / `catch`；可能抛异常的标准库调用要用带 `std::error_code` 的重载 |

## 5. 权限与安全

| 接口类别 | 服务端要求的权限 | 入口 |
|---|---|---|
| 下载、查询、状态回调、使用上报 | `ohos.permission.AUTH_MODEL_DOWNLOAD`（历史权限 `DCAS_OTA_PERMISSION` 仅 native 进程或系统应用可用） | `VerifyDownloadPermission` |
| 授权下载 `DownloadByAuth`、`DownloadByCaller` | 只接受 `AUTH_MODEL_DOWNLOAD` | `VerifyAuthPermission` |
| 清理 `CleanModel` | `ohos.permission.DELETE_MODEL_FILE` | `VerifyDeletePermission` |
| 运行时 `LoadModel`、`RunModel`、`UnloadModel` | `ohos.permission.DCAS_RUN_MODEL` | `VerifyRuntimePermission` |

- 每个 IPC 入口的处理顺序固定：初始化检查 → 权限校验 → 入参校验 → 入口日志 → 业务逻辑。
- ArkTS 接口只允许系统应用在指定设备类型上调用。
- 模型名、版本号、清单内容、云端响应都来自仓库之外，参与路径拼接或网络访问之前必须校验。
- 模型包只有哈希校验，没有独立的签名来源；插件包的签名校验由下载适配器完成。
- 日志中的用户 ID、账号名等用户数据用 `%{private}` 输出；token、密钥、下载地址中的凭证不得写入日志。规则见 `doc/03` 第 9 节。

完整的权限矩阵见 [`doc/02-interfaces-and-data-specifications.md`](doc/02-interfaces-and-data-specifications.md) 第 2.2 节，编码要求见 [`doc/03-coding-conventions-and-security-requirements.md`](doc/03-coding-conventions-and-security-requirements.md)。

## 6. 已知限制

- `lite_adapter/` 目前无法编译，改动它没有构建检查兜底。
- 仓库里没有 XTS 用例；ArkTS 接口只有 `test/js/` 下的 jsunit 用例。
- README 旧版本中的并发下载数量、`E_WLAN_UNAVAILABLE` 数值、`ModelDownloadInfo` 字段数与代码不一致，已在本仓库的当前版本中改正。
- 启动时清理残留目录的逻辑在 ROM 清单为空时会删除 `models/` 下的全部目录（`doc/03` 第 4.3 节）。
- `ModelFileManager` 头文件中声明的 `IsValidModelVersion` 没有实现。
- ZIP 解压没有总大小和条目数量上限。
- 更多限制见 [`doc/04-development-guide.md`](doc/04-development-guide.md) 第 6 节。

## 7. 构建、部署与测试

在 OpenHarmony 源码根目录执行：

```bash
# 编译部件（不包含 sdk/）
./build.sh --product-name <产品名> --build-target model_manager_service
# 改动 sdk/ 时另外编译这两个目标（上面的部件目标不包含 SDK）
./build.sh --product-name <产品名> --build-target modelmanager_napi --build-target modelManager_module
# 编译单个测试 target（名称见 doc/05 第 2 节，例如）
./build.sh --product-name <产品名> --build-target ModelDownloadManagerMockTest
```

测试产物在 `out/<产品名>/tests/unittest/model_manager_service/` 下，按 target 分子目录（见 `doc/05` 第 3 节）。在设备上执行：`hdc shell "cd /data/test && ./<测试程序名>"`，路径以实际部署位置为准。

README 中提到的 `model_manager_service_test`（一次编译全部测试）在本仓库的构建文件中没有定义，使用前先确认所在仓库。

仓库没有配置代码风格检查或静态分析工具，报告中不要写「已通过静态检查」。`services/interface/*.idl` 对应的代理和桩代码由构建时的 `idl_gen_interface`（`services/BUILD.gn`）生成，不在仓库中，不要手写或修改。`sdk/ets/modelManager` 下的 ANI 桥接源文件（`ohos.data.modelManager.ani.cpp` 等）同样由构建时的 `ohos_taihe` 生成，也不要手写或修改。

数据目录是 `/data/service/el1/public/dcas_service/`，服务以 `dcas_service` 用户运行。进程配置以随系统发布的 `etc/init/dcas_service.cfg` 为准；同目录的 `dcas_service.rc` 不参与构建，其中关于运行用户的写法与 `.cfg` 不一致，不要参照。日志过滤：`hilog | grep -E 'model_manager_service|MMS-IDL'`（前者是业务代码的标签，后者是 IDL 代理和桩代码的标签）。

测试体系、各改动类型对应的测试 target、设备操作规则见 [`doc/05-testing-and-verification.md`](doc/05-testing-and-verification.md)。

## 8. 给编码代理的规则

1. **开始修改前**，先读 [`doc/README.md`](doc/README.md) 的「代理使用说明」，按任务类型找到要读的章节，并在回复中说明：任务类型、读了哪些文档、发现了哪些适用的约束。
2. **不能自行决定的变更**（ABI 契约、已发布的枚举与错误码取值、权限与授权流程、锁协议、第三方依赖及其许可证、持久化格式）：先说明方案，得到确认后再动手。
3. **操作设备之前**（删除数据、修改文件属主或权限、结束进程、改动系统分区、修改 SELinux 设置）：先说明目标设备和完整命令，得到确认后再执行。
4. **完成一项改动**的标准：部件编译通过（改动 `sdk/` 时还包括 SDK 的两个构建目标）；按 `doc/05` 第 5 节补充并运行对应的测试；对照 `doc/03` 第 10 节的自查清单逐项核对。
5. **最后报告**：改动了哪些文件及目的、做了哪些验证及结果、哪些没有验证及原因。没有执行的验证不要写成已经通过。

## 9. 相关仓库

| 仓库 | 关系 |
|---|---|
| `openharmony-sig/distributeddatamgr_model_download_adapter` | 下载适配器的实现，产出 `libmms_download_adapter.z.so` |
| `openharmony-models/MMS_Model_Repository` | 云端模型仓，维护模型清单和模型包 |
| `openharmony/docs` | ArkTS 接口文档（Model Manager System Kit） |
