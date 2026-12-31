# 04 Development Guide

> 依据：`openharmony/distributeddatamgr_model_manager_service` 的当前代码，包含 PR !80 的改动；标注「!80」的内容只在 PR !80 中成立。
> 面向需要修改本组件的开发者。每项改动都列出要动的文件、容易遗漏的同步点和自测方法。
> 编码时需要遵守的规则见 `03-coding-conventions-and-security-requirements.md`，背景见 `01-architecture-overview.md`。

## 1. 准备工作

1. 获取源码，并确认版本：`git log -1`。本知识库依据的代码包含 PR !80（清理/删除检视修复）的改动。
2. 确认构建环境。编译和部署方法见 `05-testing-and-verification.md` 第 3 节。
3. 明确要改的内容属于哪一层：

| 要改的内容 | 所在层 | 主要目录 |
|---|---|---|
| 权限校验、新的 IPC 入口 | 服务入口 | `services/` |
| 下载调度、槽位、状态机 | 框架层 | `framework/native/model_manager/` |
| 清理、老化、遥测 | 框架层 | `framework/native/model_manager/`、`model_aging_manager/`、`model_telemetry_manager/` |
| 清单格式、版本规则 | 框架层 | `framework/native/model_manager/`、`model_utils/` |
| 授权弹窗、授权记录 | 框架层 | `framework/native/model_auth_manager/` |
| 文件、ZIP、定时器、SO 加载 | 工具层 | `utils/` |
| 客户端接口、自动恢复 | 客户端 | `client/` |
| ArkTS 接口、错误码映射 | SDK | `sdk/` |
| 与下载后端、运行时的接口 | 适配器接口 | `interfaces/adapter/` |

## 2. 常见改动

### 2.1 新增一个 IPC 接口

涉及文件，按修改顺序：

1. `services/interface/IModelManagerService.idl`：在**末尾**追加接口声明。生成的代码在编译时产生，不要手改。
2. `services/src/model_manager_service.cpp`：实现入口。按 `03` 第 5 节的顺序处理：初始化检查、权限校验（从 `02` 第 2.2 节的四个校验函数中选择）、入参校验、入口日志、业务逻辑。
3. `framework/native/model_manager/src/model_file_manager.cpp`：业务编排。
4. `client/src/mms_client.cpp`、`mms_manager.cpp`：客户端封装（proxy 由 IDL 生成，不要手改）。
6. `sdk/napi/include/modelmanager_public_error.h`（常量）和 `sdk/napi/src/modelmanager_public_error.cpp`（`MapMmsErrorToPublic` 与错误消息表）：如需对 ArkTS 开放，再补 SDK 层；两层的参数校验和错误码映射要保持一致。
7. 新接口返回的错误码如需对用户有明确含义，在上一步的映射表中补充。
7. `test/unittest/`、`test/fuzztest/`：补充用例。
8. `lite_adapter/`：轻量侧的 IPC 消息码和分发函数需要同步（目前该目录无法编译，见第 5 节）。

注意：接口号由 IDL 按声明顺序分配。新增接口只能追加在末尾，不要插入中间，否则客户端和服务端的接口号会错位。

### 2.2 新增或修改一个模型状态

1. 在 `interfaces/innerkits/model_download_info.h` 的 `ModelStatus` 枚举中追加取值，不要改动已有取值。`DELETING == 12`、`DELETE_FAILED == 13`、`COMPILING == 30`、`COMPILE_FAILED == 31` 由 `static_assert` 固定。
2. 在 `framework/native/model_manager/src/model_status_manager.cpp` 的 `BuildValidTransitions` 中登记合法迁移。每一条迁移都要有明确的触发场景，同时为该状态补上兜底的出口迁移。
3. 在 `InitModelStatus` 中指定该状态在服务重启后的收敛目标。
4. 确认以下入口对新状态的处理：`ModelFileManager::CheckModelInfoAndState`（是否允许操作）、`Cancel`、`Resume`、`CleanModel` 的状态判定、`HasActiveDeployment`（是否算作活跃状态，影响 SA 空闲卸载）、`ModelDownloadManager::DispatchUpgradeStatus`（适配器回调如何映射到新状态）。
5. 对外呈现：ArkTS 的 `ModelStatus` 只导出 0 ~ 13；内部状态通过 `ToBusinessModelStatus` 映射后再返回给业务。需要对外暴露时再更新 `sdk/napi`、`sdk/ets` 中的枚举。
6. 更新 `test/unittest/model_manager/model_status_manager_test.cpp`（target `MMSModelStatusManagerTest`），覆盖新增的每条迁移和至少一条非法迁移。

常见错误：只增加了状态，没有增加出口迁移，模型停在该状态后无法下载、取消或恢复，同时服务因为「有在途部署」而不再卸载。

### 2.3 新增一种更新方式（`UpdateType`）

需要同步修改的位置：

| 位置 | 内容 |
|---|---|
| `interfaces/adapter/model_download_types.h` | 枚举值。属于 ABI 契约，需要与适配器仓同步 |
| `ModelDownloadManager::ProcessDownloadSuccess` | 下载成功后的安装分支 |
| `ModelDownloadManager::VerifyAndExtractModel`、`GetTargetZipHash` | 校验与解压分支；是否由管理器校验哈希 |
| `ModelConfigManager` 的两个实现 | 清单解析、安装目录推导、安装记录读写 |
| `ModelFileManager::GetInstallModelInfo`、`RecordDownloadTelemetry` | 安装信息的路径、遥测中的安装路径 |
| `ModelAgingManager::ResolveDeleteDir` | 老化时删除整个模型根目录还是只删版本目录 |
| `ModelFileManager::CleanModel`（解析安装目录一步） | 主动清理的目录推导 |

后三项最容易遗漏。当前 HTTPS 模型安装在 `otaPath/v<主>_<次>_<补丁>/` 子目录，PLUGIN 模型安装在 `otaPath/<版本>/`；新增更新方式时要在以上各处给出同样的目录推导。

### 2.4 修改清单字段、安装路径或持久化格式

| 清单 | 文件 | 加载位置 |
|---|---|---|
| ROM 清单 | `/system/etc/dcas/dcas_model_list.json`（只读） | `LocalModelConfigManager` |
| 安装记录 | 数据目录下的 `model_ota_config.json` | `LocalModelConfigManager` |
| 云端清单 | 云端服务器的 `support_models.json` | `CloudConfigManager::MergeSupportList` |
| 云端安装列表 | 数据目录下的 `install_models.json` | `CloudConfigManager::LoadInstallModelsFile` |

规则：

- 新字段必须有默认值。旧版本的文件缺少该字段时按默认值处理，不能解析失败；可选字段只在出现时校验。
- 字段参与路径拼接或网络访问时，在解析处校验。
- 写入文件时按 `03` 第 6 节做原子写入。
- 已持久化的 preference 键名和文件格式只能追加，不能重命名（升级后要能读取旧数据）。

### 2.5 修改适配器接口（`IModelDownloadAdapter`、`IModelRuntimeExtend`）

工厂符号名（`CreateModelDownloadAdapter` 等）、SO 文件名和 `model_download_types.h` 中的结构体布局共同构成 ABI 契约。修改任何一项之前先按 `03` 第 12 节取得确认，步骤：

1. 与适配器仓约定兼容方案。新增虚函数要加在末尾，并确认双方的编译器对虚表布局的理解一致；新增结构体字段只能加在末尾并带默认值。
2. 同步修改 `utils/src/mms_extend_loader.cpp` 中的符号名（如有变动）。
3. 在服务侧为「适配器未实现该能力」的返回值准备降级路径。参考 `pauseErr` 的做法：旧适配器不填该字段时保持 0，服务按没有网络原因处理。
4. 更新单测中的 mock 适配器（`ModelDownloadManagerMockTest`、`ModelFileManagerMockTest` 等）。

### 2.6 下载调度与网络门控

涉及 `framework/native/model_manager/src/model_download_manager.cpp` 和 `utils/src/common_utils.cpp` 的 `CheckNetworkState`。

- 并发上限由编译期宏 `MMS_MAX_CONCURRENT_DOWNLOADS` 决定，代码默认值是 1，只能在编译期覆盖。调大之前确认：定时器名称能区分不同任务（`ExecuteNextDownload_<模型名>`）；回调能按任务归属匹配。
- 新增一种暂停原因时，要决定它是否属于 `IsNetworkError` 列出的网络错误：属于时客户端会在网络恢复后自动重新发起；不属于时按失败处理，需要业务显式恢复。
- 新增的网络类型要在 `CheckNetworkState` 中给出判定，并在调度阶段（`TakeNextRunnableTask`）和启动阶段（`ExecuteDownloadModel`）两处保持一致。
- 因网络主动暂停任务时，要把模型名记入 `networkPausedModels_` 并只通知业务一次。
- 释放槽位的每条路径都要调用 `ReleaseActiveDownload` 或 `ProcessDownloadOver`，并在之后调用 `ExecuteNextDownload`。

### 2.7 定时器

| 要做的事 | 服务端 | 客户端 |
|---|---|---|
| 使用的类 | `MMSTimer`（`utils/src/mms_ffrt.cpp`） | `MmsScheduledTimer`（`utils/src/mms_scheduled_timer.cpp`） |
| 延时范围 | 0 ~ 300 000 毫秒 | 1 毫秒 ~ 24 小时 |
| 同名定时器 | 先取消旧任务再创建新任务 | 先销毁旧定时器，销毁失败则不创建 |
| 注意 | 名称要唯一。按模型区分的任务把模型名放进定时器名；固定名称只用于同一时刻只需要一个的场景 | 名称即任务标识，不要复用 |

服务端常用的定时器名见 `01` 第 5.6 节。新增定时器时不要与已有的名字重复；`SA` 延迟卸载的定时器 `mms_unload_task` 由每个 IPC 入口重设，业务代码不要动它。

### 2.8 新增或修改错误码

1. `common/include/mms_error_code.h`：在所属分层的末尾追加。管理层的 `+55`、`+200`、`+250` 是固定偏移，普通项追加时不要越过。
2. `sdk/napi/src/modelmanager_public_error.cpp` 的 `MapMmsErrorToPublic`：补充映射，否则按 37001001 呈现；公共错误码常量定义在 `sdk/napi/include/modelmanager_public_error.h`。
3. `README.md`、`README_zh.md` 的错误码表同步。
4. `test/unittest/napi/` 的错误映射用例补充新值。
5. 网络类错误码要确认是否加入 `IsNetworkError`。

### 2.9 授权流程

| 要做的事 | 修改位置 |
|---|---|
| 改变弹窗的触发条件 | `ModelFileManager::CheckDownloadAuth`、`ModelAuthManager::RequestAuthViaDialog` |
| 改变弹窗定位窗口的规则 | `ModelAuthManager` 中定位调用方主窗口和判断焦点的代码 |
| 新增授权结果的取值 | `interfaces/innerkits/model_download_info.h` 的 `DownloadAuthResult`、`ModelFileManager::DownloadModelWithAuth`、NAPI 与 ANI 的参数校验、README |
| 改变授权记录的保存方式 | `ModelAuthManager` 中的内存缓存和授权文件读写 |

注意：业务调用 `DownloadByAuth(AUTHORIZED)` 的同意只记在内存；内置弹窗的同意还会写授权文件。两种来源的保存方式不同，修改时不要合并成一种。

### 2.10 版本号解析与 Preference 封装（`framework/native/model_utils/`）

这个目录有三组文件：版本号解析与比较（`model_version_utils`）、模型包内 XML 解析（`model_xml_parser`）、Preference 封装（`preference_manager`）。

| 要做的事 | 修改位置 | 需要同步检查的地方 |
|---|---|---|
| 改版本号的格式或比较规则 | `model_version_utils.cpp` 中的 `ParseModelVersion`、`GetLatestVersion`、`GetLatestVersionForMajor`、`IsSameMajorUpdate`（目前只有测试调用，没有业务调用方） | 调用方在 `model_file_manager.cpp`、`model_download_manager.cpp`、`cloud_config_manager.cpp`；`03` 第 4.1 节中的版本号规则；测试 `lite_adapter/test/host/mms_version_utils_host_test.cpp`、`MmsModelConfigManagerTest` |
| 改版本号的字符串形式或安装目录名的形式 | `FormatModelVersion`（如 `v1.2.3`）、`FormatModelVersionDir`（如 `v1_2_0`） | 已安装模型的目录名由后者生成，改动后已有目录会找不到；`02` 第 9 节的清单字段 |
| 改 Preference 中保存的键或值的类型 | `preference_manager.cpp` | 使用方为 `model_file_manager.cpp`、`model_status_manager.cpp`、`local_config_manager.cpp`、`cloud_config_manager.cpp`；持久化格式属于修改前必须确认的变更（`03` 第 12 节） |
| 改 Preference 文件所在目录 | `preference_manager.cpp` 中的路径常量 | 已有数据会读不到，需要迁移方案 |

注意：

- 版本号的格式要求见 `03` 第 4.1 节：`v` 或 `V` 加 2 或 3 段十进制数，分隔符为 `.` 或 `_`，不可混用，补丁段可省略。解析结果放在 `ModelVersion` 中，`valid` 为 false 表示输入不合法，调用方要先检查它再做比较。
- `PreferenceManager` 的写入接口在写入后会调用 `FlushSync`，写入失败会返回错误码；新增写入点时要检查返回值。
- `preference_manager.cpp` 在构建上被编入 `utils` 目录下的 `mms_common` 目标（头文件在本目录），修改后重新编译 `mms_common`。
- 遥测相关的 Preference 不走 `PreferenceManager`，而是 `framework/native/model_telemetry_manager/` 下各自的 store（`01` 第 9.4 节）。

## 3. 排查问题

抓日志：`hilog | grep model_manager_service`（domain `0xD001660`）。日志很快会被覆盖，复现后立即抓取。

| 现象 | 优先查看 |
|---|---|
| 接口返回 `28180484`（`E_NOT_INIT`） | 服务尚未初始化完成或已经停止；稍后重试 |
| 调用返回 `E_NO_PERMISSION`（28180502） | 调用方 token 是否持有 `02` 第 2.2 节要求的权限；使用历史权限 `DCAS_OTA_PERMISSION` 的调用方是否为 native 进程或系统应用 |
| 下载调用成功但一直没有进度 | 模型是否因网络不满足或蜂窝未授权被移到 `pendingDownloadQueue_`（日志中有 `Wifi is not connected for` 或 `No network available for task`）；并发槽位是否被其余模型占满 |
| 下载立即失败，日志有 `downloadAdapter_ is null` | `libmms_download_adapter.z.so` 不存在或缺少工厂符号；SA 启动日志中有加载告警 |
| 下载同步返回 `E_NO_DISK_SPACE`（28180495） | 下载路径所在分区剩余空间；预检公式见 `02` 第 8.4 节 |
| 业务收不到状态回调 | 该模型下是否登记了当前进程的回调（日志 `OnModelStatusChanged notify PID=`）；没有订阅者时服务只打告警；是否在拿到终态后才注册 |
| 网络切换后只收到一次暂停通知 | 这是设计行为（`01` 第 5.4 节），不是丢失回调 |
| 恢复下载返回网络错误码 | `Resume` 对暂停和下载失败两种状态会先检查网络，不满足时同步返回错误码，不写入队列 |
| `CleanModel` 返回 `E_MODEL_IN_USE`（28180514） | 模型目录的 `.lock` 被运行时扩展持有共享锁，卸载模型后重试 |
| `CleanModel` 返回 `E_INVALID_STATE`（28180507） | 模型是否处于 `01` 第 9.1 节列出的不可清理状态 |
| 模型停在 `DELETE_FAILED` | 查看删除步骤的错误日志，排除原因后再次调用 `CleanModel` |
| 服务重启后模型变为 `DOWNLOAD_FAILED` / `INSTALL_FAILED` / `COMPILE_FAILED` | 启动时的状态收敛（`01` 第 6.3 节）；客户端会按自动恢复规则重新发起 |
| 下载中服务退出 | 保活条件是否满足（有待授权请求、正在下载、部署中）；下载适配器是否上报了终态 |
| 模型长期未使用却没有被清理 | 老化总开关 `auto_clear_model_switch`；是否为系统基础模型；距上次扫描是否满 24 小时；目录锁是否被占用 |
| 授权弹窗没有拉起 | 调用方是否为有焦点主窗口的 HAP 应用（`MANAGE_E_NO_WINDOW`、`MANAGE_E_WINDOW_NOT_FOCUS`）；同一模型是否已有弹窗在等待 |

## 4. 环境注意事项

部署和测试时的环境问题（目录属主、旧进程未退出、权限、系统库替换）见 `05-testing-and-verification.md` 第 4 节。其中的步骤会删除数据目录下的文件、结束服务进程或改动系统分区，执行前必须先按该节开头的规则取得确认。

数据目录是 `/data/service/el1/public/dcas_service/`，服务以 `dcas_service` 用户运行。以 root 身份运行测试会在该目录下留下属主不符的文件，导致服务后续写入失败。

仓库里同时存在 `etc/init/dcas_service.rc` 和 `etc/init/dcas_service.cfg`，只有 `.cfg` 参与构建。排查进程启动问题时以 `.cfg` 为准。

## 5. 轻量系统适配层

`lite_adapter/` 当前无法编译（见第 6 节），改动它没有构建检查兜底。

- 修改 `MMSClient`、`ModelFileManager` 的公开函数签名，或新增 IPC 接口时，同步修改 `lite_adapter/client/`、`lite_adapter/service/`、`lite_adapter/ipc/mms_codec.h` 中的编解码。
- 轻量侧只支持 HTTPS 更新通道，没有授权弹窗和多用户。新增的能力在轻量侧要么实现，要么明确返回 `E_MODEL_NOT_SUPPORT`。
- 轻量适配不得改动 `framework/`、`utils/` 的业务源码；需要平台差异时用 `if (defined(ohos_lite))` 的构建守卫和 `compat/include` 的垫片头文件解决。
- `lite_adapter/test/host/run_host_tests.sh` 是编译机上的纯逻辑测试，只覆盖模型版本解析与比较逻辑（`mms_version_utils_host_test.cpp`），不涉及 `mms_codec.h` 的编解码。

## 6. 已知限制

以下不是使用方式的问题，而是当前代码的状态，修改相关功能前需要了解：

- `ModelFileManager` 头文件中声明的 `IsValidModelVersion` 没有实现，也没有调用方。
- HTTPS 模型包的哈希校验由下载适配器在下载后完成，管理器侧解压前不再重复校验；没有任何模型包的签名校验（插件包的签名校验由适配器的 `VerifyPluginPackage` 完成）。
- `ModelLockGuard::TryLockShared` 在仓内只有定义和单测。运行中的模型不被删除，依赖运行时扩展按约定持有共享锁。
- `DownloadByAuth` 和 `DownloadByCaller` 在服务端只校验权限，不校验调用方身份。
- 客户端的 `Resume` 在代码上会清除「业务已停止」标记，即业务暂停或取消之后仍可以调用 `Resume` 恢复下载；README 的描述是 SDK 不再自动恢复这类下载，需业务重新调用 `Resume` 或下载接口。
- `IsCellularAuthValid` 在持有 `cbMutex_` 时调用注入的授权检查函数（`03` 第 2.1 节）。
- ZIP 解压没有总大小和条目数量上限；`MmsZipExtractor::WriteToFile` 对每个条目打一条 INFO 日志。
- `ModelAuthManager` 和 `ModelFileManager::DownloadByAuth` 的日志以 `%{public}` 输出 `userId`。
- `DeleteUnusedModel` 在启动时按「不在 ROM 清单中」删除 `models/` 下的目录，但 ROM 清单文件不存在时清单为空，此时会删除全部目录，并且不取目录锁（`03` 第 4.3 节）。
- README 旧版本中有三处与代码不一致（并发下载数量写 3、`E_WLAN_UNAVAILABLE` 写 28180499、`ModelDownloadInfo` 写 8 个字段），已在本知识库所在的 PR 中改正；阅读旧版本时以代码为准。
- 轻量适配层 `lite_adapter/` 无法编译：客户端和服务端与业务头文件、核心源不一致；客户端请求缓冲超过 `ipc_single` 的 8 KB 上限；分发函数没有调用方校验和初始化检查。这是上一版知识库在提交 `c8e5090` 上的结论，本次没有重新验证。
