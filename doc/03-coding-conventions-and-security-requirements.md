# 03 Coding Conventions and Security Requirements

> 依据：`openharmony/distributeddatamgr_model_manager_service` master `ca07a1c` 叠加 PR !80（`e3a2809`）；标注「!80」的内容只在 PR !80 中成立。
> 本文是针对本组件的编码要求。每条要求都对应本组件代码中实际存在的一类问题或已有的做法。
> 通用风格（命名、格式、头文件顺序）遵循 OpenHarmony C++ 编码规范，本文不重复，只写本组件必须遵守的规则。

## 1. 适用前提

| 事实 | 对编码的约束 |
|---|---|
| 仓内代码不使用异常：没有 `try` / `catch`（轻量适配层的垫片头文件除外）。仓库的 GN 文件没有写 `-fno-exceptions`，它由 OpenHarmony 的全局编译配置决定 | 可能抛异常的标准库调用必须改用带 `std::error_code` 的重载（`std::filesystem`、`std::stoi` 等）；构造函数中不能依赖异常报告失败 |
| 服务进程是按需拉起的系统服务，多个 binder 线程、FFRT 工作线程、适配器回调线程并发进入 | 共享状态必须有明确的锁保护，并且全仓遵守同一套加锁顺序 |
| 服务在空闲时自行卸载，之后按需重新拉起，卸载后内存状态全部重置 | 所有单例都必须支持反复执行「停止 → 重新初始化」，停止时要把状态恢复到初始值 |
| 下载适配器和运行时扩展不在本仓 | 两者交界处要按「对方可能返回任何值、回调可能随时到来」来防御 |
| 模型名、版本号、包内容、云端响应都来自仓外 | 这些值在第一次使用前必须校验，之后才能参与路径拼接和网络访问 |
| 客户端与服务端可能版本不一致 | 序列化顺序、接口顺序、枚举和错误码的已有取值只能追加，不能修改 |

## 2. 并发

### 2.1 不在持锁时调用外部代码

锁的临界区内只能操作本类自己的数据。以下几类调用必须移到锁外：

- 应用回调（binder 对端的 `OnModelStatusChanged`、JS 回调）。
- 通过 `std::function` 注入的回调（`downloadCallback_`、`statusRestoredCallback_`、`authCheckFunc_`）。
- 跨进程调用（账号查询、网络状态查询、拉起授权弹窗）。
- 耗时不确定的操作（编译、解压、递归删除目录、带重试和睡眠的落盘）。

做法是在锁内复制需要的数据或回调，释放锁后再使用。已有的正确示例：

| 位置 | 做法 |
|---|---|
| `ModelDownloadManager::InvokeCallback` | 在 `cbMutex_` 内取出回调对象，释放锁后再调用 |
| `ProcessNetworkConnected` 等事件处理函数和 `ReportNetworkPauses` | 在 `mapMutex_` 内收集需要通知的模型，释放锁后逐个回调 |
| `ModelFileManager::CleanModel`（!80） | 只在「校验、解析目录、取目录锁」期间持有 `mutex_`，删除文件时不持有 |

已知仍未按此整改的位置，修改相关代码时不要扩大问题（均在 `model_download_manager.cpp`，除非另注）：

- `IsCellularAuthValid` 在持有 `cbMutex_` 时调用 `authCheckFunc_`（它会进入 `ModelAuthManager`），并且有时是在持有 `mapMutex_` 的情况下被调用。
- 网络事件处理（`ProcessNetworkConnected`、`ProcessNetworkDisConnected`、`ProcessUserSwitched`）和 `ApplyNetworkPolicy` 在持有 `mapMutex_` 时调用适配器的 `Pause`。
- `ApplyNetworkPolicy` 在持有 `mapMutex_` 时调用 `ExecuteNextDownload`，后者可能一路调用到适配器的 `Download`；它的调用方 `DownloadModelWithAuth` 此时还持有 `ModelFileManager::mutex_`。
- `CommonUtils::CheckNetworkState`（跨进程的网络状态查询）在多处被持锁调用。

新增代码不要在锁内调用注入函数、适配器或跨进程接口，应先复制数据再在锁外调用。

### 2.2 加锁顺序

当前代码中有三把经常使用的锁，只能由外层锁获取内层锁：

```
ModelFileManager::mutex_（recursive_mutex）
   →  ModelDownloadManager::mapMutex_（recursive_mutex）
      →  ModelDownloadManager::cbMutex_（mutex，不可重入）
```

- **禁止**在持有 `cbMutex_` 时去获取 `mapMutex_` 或 `mutex_`。业务回调会进入 `ModelFileManager`，而调用方可能已经持有 `mutex_`；在 `cbMutex_` 内调用回调会形成环。
- `mapMutex_` 是递归锁，但这只是为了让同一线程内的嵌套调用不 self-deadlock，不代表可以忽略临界区范围。适配器调用（`downloadAdapter_->Download` 等）和业务回调都要在 `mapMutex_` 之外执行。
- `ModelFileManager::mutex_` 是递归锁。`Cancel`、`Pause`、`Resume`、`DownloadModelWithAuth`、`CheckModelNeedUpdate`、`GetModelList` 等入口整体持有它；`DownLoadCallback` 只在处理 `DOWNLOAD_FAILED` 的分支中短暂持有；`CleanModel`（!80）只在校验、解析目录、取目录锁期间持有。新增的耗时操作如果不需要与上述入口互斥，应当移到锁外（参考 !80 对 `CleanModel` 的改法）。
- `ModelAuthManager`、`ModelStatusManager`、`ModelTelemetryManager` 各有自己的内部锁，不要在持有它们时回调 `ModelFileManager`。

### 2.3 适配器回调按任务归属匹配

适配器的回调可能迟到（任务已经取消、失败或释放之后才到）。处理回调前先用 `FindDownloadConfig` 确认模型仍在槽位或队列中；不在时只有 `DOWNLOAD_CANCEL` 继续处理，其余直接忽略。按模型名匹配任务时，不要假设「有回调就一定有任务」。

### 2.4 单例的停止流程

`Init` 中做的每一件事，都要在 `Deinit` 中有对应的清理：

| `Init` 中的动作 | `Deinit` 中必须做的事 |
|---|---|
| 注册下载回调、状态恢复回调、授权检查函数 | 注销，并把注入到外部模块的函数对象清空 |
| 启动定时器、投递 FFRT 任务 | 取消全部具名定时器 |
| 内存中的下载槽位、队列、暂停标记、待授权请求 | 清空 |
| 打开 preference、缓存 | 关闭并清空缓存 |
| 加载扩展 SO | 置空指针；不调用 `dlclose` |

服务停止时，入口的「已初始化」标志要最先复位，让新请求在第一步就被拒绝。

**现状**：上表中目前只有「取消全部定时器」「关闭 preference 与缓存」「扩展指针置空、不 `dlclose`」已经实现。以下几项尚未实现，属于已知待整改项，修改停止流程时要一并补上：

- `isInitialized_` 只在 `Init` 中置为真，`OnStop` 没有复位它。
- 注入到 `ModelDownloadManager` 的三个函数对象没有注销；该类没有 `Deinit`，下载槽位、两个队列和暂停标记不会清空。
- `ModelFileManager::Deinit` 只关闭偏好文件和各缓存，`callbacks_`、`modelNewVersions_` 不清空。

## 3. 内存与对象生命周期

| 规则 |
|---|
| 指向动态库创建的对象的裸指针（`downloadAdapter_`、`runtimeExtend_`），由注入方负责在动态库卸载时复位，不能只由动态库加载器自己清空。现状：`MmsExtendLoader::UnloadExtends` 销毁适配器对象后，只复位了加载器自己的指针；`ModelDownloadManager::downloadAdapter_` 和 `hasDownloadExtend_` 没有被复位，属于已知待整改项 |
| 定时器句柄、文件描述符、`cJSON` 对象、`DIR` 等资源，在所有退出路径（包括错误返回）上都要释放。fd 版 `RunModel` 在所有分支关闭传入的 fd，新增分支要保持 |
| 用 `new (std::nothrow)` 创建的对象优先交给 `std::unique_ptr` 或 `sptr` 管理，不要手写 `delete` |
| 动态库只加载不卸载（`MmsExtendLoader::UnloadSo` 的做法）。修改这一点之前要确认没有对象在动态库卸载后仍然存活 |
| binder 回调对象（`IModelStatusCallback`）按调用方 PID 保存；客户端死亡时由死亡通知清理，不要在服务端长期缓存已经失效的回调 |

## 4. 输入校验

### 4.1 必须校验的外部输入

| 输入 | 来源 | 当前做法与要求 |
|---|---|---|
| 模型名 | 云端清单、ROM 清单、IPC 入参、授权弹窗回调 | 非空；服务端 `CleanModel`、`ReportModelUsage`，客户端 `MMSClient` 的同名接口，NAPI / ANI 层和 `ModelTelemetryManager` 入口都限制不超过 256 字节；授权记录不接受含 `/` 或 `\0` 的模型名。参与路径拼接前必须校验 |
| 版本号 | 模型包内 `versionInfo.xml`、云端描述符、IPC 入参 | `v` 或 `V` 加 2 或 3 段十进制数，分隔符为 `.` 或 `_`（不可混用），补丁段可省略；禁止路径分隔符和 `..`；解析用 `model_version_utils.cpp` 中的函数 |
| 文件路径 | 清单的 `otaPath` / `romPath` / `modelFiles`、ZIP 条目名 | 规范化后必须位于预期的模型目录内 |
| IPC 入参中的调用者身份 | `DownloadByCaller` 的 `pid`、`tokenId` | 服务端当前不核对这两个参数。新增需要身份的入口时，必须与 `IPCSkeleton` 取到的真实身份核对，不要信任入参 |
| 授权结果 | `DownloadByAuth` 的 `authResult`、`NotifyAuthResult` | 服务端只接受枚举内的取值，其余返回 `E_INVALID_PARAM` |
| fd 和尺寸 | fd 版 `RunModel` | fd 非负且有效，尺寸在合理范围内 |
| 压缩包 | 下载得到的 ZIP | 每个条目名读取缓冲区为 256 字节；条目的规范化路径必须以输出目录为前缀，否则按路径穿越处理并返回 `E_ZIP_FAULT`。目前没有解压总大小和条目数量的上限，新增解压场景时要补上 |
| HTTP 响应体 | 云端服务器 | 读取前检查 `Content-Length`，读取过程中检查累计字节数，限制超时 |
| 解析后的 JSON | 本地配置文件、云端响应 | 字段类型、取值范围逐项检查；缺少必填字段按解析失败处理；可选字段缺失时取默认值 |

### 4.2 校验的位置

校验要在数据**进入本仓的入口**做一次，而不是分散在使用处：

- IPC 入参：`services/src/model_manager_service.cpp` 和 `ModelFileManager` 各入口函数的开头。
- 清单字段：`LocalModelConfigManager`、`CloudConfigManager` 的解析函数。
- 适配器回调：`ModelDownloadManager::DownloadCallback` 的入口。

头文件中声明了 `IsValidModelVersion`，但仓内没有它的定义，也没有调用方。涉及版本号校验的新代码应补上实现并使用它，不要在各处手写格式判断。

### 4.3 删除操作的保护

`FileUtils::DeleteDir` 是递归删除。调用它之前必须满足：

1. 目标路径由 `ModelConfigManager` 的安装路径解析函数得到，或者以 `models/<模型名>/` 为前缀；不要用字符串拼接得到删除目标。
2. 先对安装目录内的 `.lock` 文件加独占锁（`ModelLockGuard::TryLock`），拿不到锁就不删除。老化扫描和 `CleanModel` 都这样做。
3. 凡是根据「不在清单中」来决定删除的代码（启动时删除残留目录、清理残留 OTA 记录），要先确认清单已经完整加载；清单为空时不做任何删除。现状：`CleanStaleOtaRecords` 已有「OTA 记录为空即返回」的保护；`DeleteUnusedModel` 没有：ROM 清单文件不存在时 `InitModelConfig` 返回 `E_OK` 且 ROM 表为空，`DeleteUnusedModel` 会把 `models/` 下的全部目录当作「不在清单中」删除，并且不取目录锁。修改这段代码前先补上「清单为空不删除」的判断。
4. 删除前把状态置为 `DELETING`，失败时置为 `DELETE_FAILED`，不要让模型停在中间状态。

## 5. IPC 入口

每个 IPC 入口按以下顺序处理，顺序不能交换：

1. 检查服务是否已初始化：`MMS_CHECK_RETURN_LOGE(isInitialized_, E_NOT_INIT, ...)`。
2. 校验调用者权限：调用 `services/src/model_manager_service.cpp` 中对应的 `VerifyXxxPermission`，失败返回 `E_NO_PERMISSION`。用哪个函数见 `02` 第 2.2 节的权限矩阵。
3. 需要特定身份的入口，额外校验调用者身份。当前只有弹窗回传授权结果的 `NotifyAuthResult` 做了身份校验（`IsMmsDialogHap`，只比对 bundleName）。
4. 校验入参。
5. 打印一条入口日志（`MMS_LOGI("<接口名>")`）。
6. 进入业务逻辑。

补充规则：

- 权限校验函数只返回 `bool`，`E_NO_PERMISSION` 由调用点给出；不要在校验函数里返回错误码。
- 判断系统应用时传入的是调用方的 tokenId，不是 uid。
- 新增的入口必须归入 `02` 第 2.2 节四个校验函数之一。需要新的权限时，先按第 12 节取得确认。
- `DownloadByAuth` 按 PR !71 的设计允许业务应用调用（业务在自己的界面完成授权后上报结果），不要为了「只允许弹窗调用」收紧它；弹窗回传走的是 `IAuthResultCallback::NotifyAuthResult`。
- 例外：fd 版 `RunModel` 用 `if` 判断初始化状态而不是检查宏，为的是在返回前关闭 fd。`NotifyAuthResult` 不属于 `IModelManagerService`，没有初始化检查和权限校验，只做身份校验和入参校验。

## 6. 文件写入

| 规则 | 说明 |
|---|---|
| 配置文件写入 | 新增的持久化文件按「写临时文件 → `fsync` → 重命名覆盖目标文件」实现。现有代码不是这样写的：`model_ota_config.json` 先写备份文件 `model_ota_config_backup.json`，再把 preference 中的状态置为 `MODIFYING`、覆盖写目标文件、状态置为 `READY`，启动时发现状态不是 `READY` 就从备份拷回；`install_models.json` 是直接以 `trunc` 方式覆盖写，并且没有检查写入结果。修改这两个写入点时按左述方式整改 |
| 检查写入结果 | `ofstream` 的写入和关闭结果要检查，失败时返回错误码 |
| 写入后设置权限 | 使用 `FileUtils::ChmodFileOrDir`；模型目录用 `MODEL_FILE_DIR_PERMISSION`，授权文件 0700，`.lock` 文件 0644（见 `model_dir_lock_protocol.h`） |
| 不以 `trunc` 方式打开后长时间写入 | 进程在写入途中被终止会留下不完整的文件 |
| preference 写入后立即生效 | 状态写入后调用 `FlushSync`，避免服务被卸载后状态丢失 |
| 安装完成后补建 `.lock` 文件 | 用 `O_CREAT | O_EXCL` 打开，已存在视为成功 |

## 7. 模型状态

| 规则 | 说明 |
|---|---|
| 写状态只走 `SetModelStatus` | 先查迁移表（`01` 第 6.2 节），不允许的迁移返回 `MANAGE_E_MODEL_SET_STATUS_FAILED` 并保持原状态；不要绕过它直接改 preference |
| 检查每次迁移的返回值 | 迁移失败时要有日志和兜底处理，不能让模型停在中间状态 |
| 新状态的取值只能追加 | 12、13、30、31 由 `static_assert` 固定；14 ~ 29 保留。对外枚举只导出 0 ~ 13，`COMPILING` / `COMPILE_FAILED` 通过 `ToBusinessModelStatus` 呈现为 `INSTALLING`，新增内部状态时也要考虑它的对外呈现 |
| 新状态要补全入口和出口 | 在 `BuildValidTransitions` 中登记合法迁移；确认 `Cancel`、`Resume`、`CleanModel`、`CheckModelInfoAndState` 对新状态的处理；确认 `HasActiveDeployment` 是否把它算作活跃状态（影响 SA 空闲卸载） |
| 启动时的收敛 | 新增的中间状态要在 `InitModelStatus` 中指定服务重启后的收敛目标（`01` 第 6.3 节） |

## 8. 错误处理

| 规则 | 说明 |
|---|---|
| 用检查宏代替手写的判断加日志 | `MMS_CHECK_RETURN_LOGE(condition, retVal, fmt, ...)`：`condition` 不成立时打印错误日志并返回 `retVal`。注意条件写的是**期望成立**的条件 |
| 忽略返回值必须有理由 | `SetModelStatus`、`StartTimer`、`FlushModelConfig` 的返回值不能直接丢弃；确实不关心的要加注释 |
| 「尽力而为」的加载步骤要区分失败类型 | 「尚不存在」按空数据继续；「存在但损坏」不能按空数据继续 |
| 同步返回与回调分工 | 前置检查的失败同步返回错误码，不再回调；入队后的进度和结果只经回调通知 |
| 新错误码先复用 | `E_INVALID_STATE` 与 `MANAGE_E_MODEL_INVALID_STATUS` 都映射到 ArkTS 的 37003001，新增前先确认没有语义相同的错误码 |
| 新错误码要同步三处 | `mms_error_code.h`（在所属分层末尾追加）、`MapMmsErrorToPublic` 的映射表、README 的错误码表 |
| 网络类错误码 | 新增网络原因的错误码时，确认是否要加入 `IsNetworkError`，它决定客户端是否自动恢复 |
| 适配器返回的未知状态 | `DispatchUpgradeStatus` 的 `default` 分支按下载失败结束任务。适配器新增状态码时要同步更新分发函数 |

## 9. 日志

日志宏定义在 `utils/include/mms_logger.h`，全部基于 HiLog。

| 项 | 规定 |
|---|---|
| domain / tag | `0xD001660` / `model_manager_service`，通过 `LOG_DOMAIN`、`LOG_TAG` 宏统一定义，业务代码不要另起 tag |
| 宏 | `MMS_LOGD`、`MMS_LOGI`、`MMS_LOGW`、`MMS_LOGE`、`MMS_LOGF`，自动带上 `[文件名(函数名:行号)]` 前缀，格式串中不要重复写这些信息 |
| 级别 | 入口和关键迁移用 INFO；可恢复的异常用 WARN；导致请求失败或状态无法推进的用 ERROR |
| 隐私 | 格式说明符必须写明 `public` 或 `private`。模型名、路径、版本号、错误码、状态值用 `%{public}s` / `%{public}d`；用户 ID、账号名等用户数据用 `%{private}`。当前业务代码全部使用 `%{public}`，包括 `ModelAuthManager` 中输出的 `userId`；新增涉及用户数据的日志时要改用 `private`，改动上述日志时一并修正 |
| 禁止输出 | token、密钥、下载地址中的凭证部分 |
| 内容 | 用英文；带上足以定位的上下文：模型名、返回值、当前状态 |
| 入口日志 | 每个 IPC 入口在权限校验通过后打印一条 `MMS_LOGI("<接口名>")` |
| 高频日志 | 下载进度等高频回调不要每个进度值都打 INFO 日志。现存的反例：`MmsZipExtractor::WriteToFile` 对每个 ZIP 条目都打一条 `Extracting file`，不要照搬 |

## 10. 提交前自查清单

- [ ] 新增或改动的锁：是否会在持锁时调用回调、注入函数、跨进程调用或耗时操作？
- [ ] 新增或改动的锁：加锁顺序是否符合 2.2？
- [ ] 新增的单例状态：`Deinit` 中是否清理？
- [ ] 来自仓外的字符串：参与路径拼接或网络访问前是否校验？
- [ ] 新增的递归删除：目标路径是否限定在预期目录内，是否先取了目录独占锁？
- [ ] 新增的 IPC 入口：是否按第 5 节的顺序处理，权限函数是否选对？
- [ ] 新增的文件写入：是否原子，是否检查了结果，是否设置了权限？
- [ ] 新增的状态：迁移表、取消/恢复/清理的入口、启动收敛、`HasActiveDeployment` 是否都处理了？
- [ ] 新增的错误码：是否按规则追加，映射表和 README 是否同步？
- [ ] 新增的日志：格式说明符是否带 `public` / `private`，用户数据是否为 `private`？
- [ ] 可能抛异常的标准库调用：是否改用了带 `std::error_code` 的重载？
- [ ] 被忽略的返回值：是否有注释说明原因？
- [ ] 是否补充了 `05-testing-and-verification.md` 第 5 节中对应改动类型的用例？
- [ ] 是否属于第 12 节列出的变更？如果是，是否已经取得确认？

## 11. 轻量适配层的额外要求

轻量适配层（`lite_adapter/`）不经过标准系统的服务入口，下面的要求需要单独保证：

| 规则 |
|---|
| 分发函数必须校验调用方身份，并检查核心是否初始化成功。不能依赖垫片头文件中的 `IPCSkeleton`，它恒返回 0 |
| 业务层的公开接口（`MMSClient`、`ModelFileManager` 的函数签名）变更时，必须同步修改轻量侧实现，并保证轻量目标能够编译 |
| 通过 `ipc_single` 传输的缓冲区不能超过 `MAX_IO_SIZE`（8192 字节）。初始化 `IpcIo` 后要检查其标志位，再写入数据 |
| 客户端必须在 `Invoke` 的回调内解析服务端的应答，并检查每个读取函数的返回值 |
| 垫片头文件的语义必须与被替换的接口一致。无法一致的（例如弱引用、调用者 token）要在编译期报错，不能静默返回空或 0 |
| 日志垫片必须保留隐私标记，`%{private}` 对应的内容不能明文输出 |
| 客户端的请求缓冲区必须是线程局部的，或者由锁保护 |
| 自测程序不能随镜像安装到设备上 |
| 轻量适配不得改动 `framework/`、`utils/` 的业务源码；构建守卫写成 `if (defined(ohos_lite)) { … } else { … }` |

## 12. 修改前必须先确认的变更

以下变更影响仓库之外的组件、设备的信任边界或持久化数据。动手之前先说明要改的内容和兼容方案，得到确认后再修改；不能自行决定。

| 变更 | 原因 | 相关规则 |
|---|---|---|
| `interfaces/adapter/` 下的接口、结构体、枚举，以及扩展 SO 的文件名和工厂符号 | 属于 ABI 契约，需要与适配器仓、运行时扩展同步 | `01` 第 3 节，`02` 第 4 节，`04` 第 2.5 节 |
| `ModelStatus` 的已有取值、`ModelDownloadInfo` 的序列化顺序和类型、错误码的已有取值、IDL 中的接口顺序 | 客户端和服务端可能版本不一致，已发布的取值不能改动 | `02` 第 2、3、8 节 |
| `interfaces/innerkits/model_dir_lock_protocol.h` 中的锁文件名和权限 | 与运行时扩展之间的约定 | `01` 第 9.2 节 |
| 权限常量、IPC 入口的身份校验、授权流程、清单的信任来源 | 决定谁能下载、运行、删除模型和提交授权结果，以及哪些模型和模型包会被接受 | 本文第 5 节，`02` 第 2.2、8、10 节 |
| 新增或升级第三方依赖，修改依赖的许可证 | 引入仓外的代码和安全面，需要评审 | — |
| 持久化文件和 preference 的格式（清单、安装记录、授权记录、遥测缓存、状态） | 升级后要能读取旧版本写出的数据 | 本文第 6 节，`04` 第 2.4 节 |
| 操作设备：删除数据、修改文件属主或权限、结束进程、改动系统分区、修改 SELinux 设置 | 会影响设备上已有的数据，部分操作不可恢复 | `05` 第 4 节 |
