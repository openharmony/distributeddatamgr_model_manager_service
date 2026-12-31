# 05 Testing and Verification

> 依据：`openharmony/distributeddatamgr_model_manager_service` master `ca07a1c` 叠加 PR !80（`e3a2809`）的 `test/`、`bundle.json`、`README_zh.md`。

## 1. 测试体系总览

| 层级 | 目录 | 是否需要设备 | 说明 |
|---|---|---|---|
| 单元测试 | `test/unittest/` | 是（标准系统） | gtest，覆盖框架、客户端、NAPI、ANI |
| 模糊测试 | `test/fuzztest/` | 是 | 针对客户端接口与序列化 |
| 端到端示例 | `test/demo/` | 是（需网络） | 真实下载、安装、推理、下载控制流 |
| JS 用例 | `test/js/` | 是 | ArkTS 接口的 jsunit 用例（target `ModelManagerJsTest`） |
| 轻量系统 | `lite_adapter/test/host/` | 否 | 编译机上的纯逻辑测试 |
| 轻量系统 | `lite_adapter/client/mms_client_test.cpp` | 是 | 板端命令行自测程序 |

本知识库的全部内容来自阅读代码和构建配置，这些测试在本次整理中没有在设备上执行过。

## 2. 单元测试 target

### 2.1 框架层（`test/unittest/model_manager/`）

| target | 被测对象 |
|---|---|
| `MMSSha256HasherTest` | SHA-256 封装 |
| `FileUtilTest` | `FileUtils` |
| `PreferenceManagerTest` | `PreferenceManager` |
| `MMSModelStatusManagerTest` | 状态持久化与迁移表 |
| `MmsModelConfigManagerTest` | 清单门面 |
| `LocalModelConfigManagerTest` | 本地清单 |
| `MMSModelXmlParserTest` | XML 解析 |
| `MmsEventSubscriberTest` | 公共事件订阅 |
| `MmsFfrtTest` | `MMSTimer`（具名定时器、同名覆盖、延迟卸载） |
| `MmsScheduledTimerTest` | `MmsScheduledTimer`（客户端定时器） |
| `MmsZipExtractorTest` | ZIP 解压 |
| `ModelDownloadInfoTest` | `ModelDownloadInfo` 的序列化 |
| `ModelDownloadManagerTest` | 下载调度（真实依赖） |
| `ModelDownloadManagerMockTest` | 下载调度（mock 适配器） |
| `ModelFileManagerTest` / `ModelFileManagerMockTest` | 请求编排 |
| `MmsFileManagerCompileTest` | 在线编译编排 |
| `MmsFileManagerRestartTest` | 重启恢复 |
| `MmsFileManagerStaleRecordTest` | 残留 OTA 记录清理 |
| `ModelFileManagerCleanTest` | `CleanModel` 的状态判定、目录锁、删除 |
| `ServiceCallbackManagerTest` | 回调管理 |
| `ModelAuthManagerTest` / `ModelAuthManagerBranchTest` | 授权 |
| `MmsLastUsedTimeStoreTest` / `TelemetryCacheStoreTest` | 遥测存储 |
| `ModelTelemetryCaptureTest` / `ModelTelemetryFlushTest` | 遥测采集与上报 |
| `MmsModelInstallSizeStoreTest` | 安装大小缓存 |
| `MmsModelLockGuardTest` | 模型目录锁 |
| `MmsModelAgingManagerTest` | 老化 |
| `MmsBaseRdbHelperTest` | 设置项读取 |

### 2.2 客户端与 SDK

| 目录 | target |
|---|---|
| `test/unittest/client/` | `MmsSdkMockTest`、`MmsSdkReportUsageTest`、`MMSManagerTest`、`MmsModelStatusCallbackTest`（`mms_sdk_test.cpp` 为连接真实服务的手工用例，未注册为自动化 target） |
| `test/unittest/napi/` | `ModelManagerNapiTest`、`ModelManagerNapiErrorTest`（错误码映射） |
| `test/unittest/ets/` | `ModelManagerAniTest` |

### 2.3 模糊测试（`test/fuzztest/`）

`MmsClientCancelFuzzTest`、`MmsClientCheckModelUpdateFuzzTest`、`MmsClientDownloadModelFuzzTest`、
`MmsClientGetInstallModelInfoFuzzTest`、`MmsClientPauseFuzzTest`、`MmsClientResumeFuzzTest`、
`ModelInfoMarshallingFuzzTest`。

### 2.4 端到端示例（`test/demo/`）

两个程序都是 `ohos_moduletest` 目标。

| 程序 | 内容 |
|---|---|
| `mms_download_demo` | 检查更新 → 下载 → 安装 → 加载推理 → 输出校验；含多模型并发下载用例（代码默认并发上限为 1） |
| `mms_download_flow_test` | 下载控制流组合用例：检查更新到就绪、下载中暂停恢复、取消后重下、就绪态控制契约 |

## 3. 构建与执行

在 OpenHarmony 源码根目录执行：

```bash
# 部件（不包含 sdk/）
./build.sh --product-name <产品名> --build-target model_manager_service
# 改动 sdk/ 时另外编译这两个目标（部件目标不包含 SDK）
./build.sh --product-name <产品名> --build-target modelmanager_napi --build-target modelManager_module
# 单个测试 target（名称见第 2 节，例如）
./build.sh --product-name <产品名> --build-target ModelDownloadManagerMockTest
```

根目录 `BUILD.gn` 中的 `model_manager_service` 目标只包含 `interfaces/`、`utils/`、`services/`、`client/` 和 `etc/` 下的内容；`sdk/napi` 和 `sdk/ets/modelManager` 的两个目标只在 `bundle.json` 中登记，不在该目标内。

`<产品名>` 替换为实际产品（仓内验证使用 `wukong100`，另外的标准系统产品亦可）。README 中还提到 `model_manager_service_test`（一次编译全部测试）和 `model_download_adapter`（下载适配器部件），这两个 target 不在本仓库的构建文件中定义，使用前先确认所在仓库。

产物位置：

| 产物 | 路径（`out/<产品名>/` 下） |
|---|---|
| 服务库 | `distributeddatamgr/model_manager_service/libmms_service.z.so` |
| 其余服务侧库 | 同目录下的 `libmms_common.z.so`、`libmms_utils.z.so`、`libmms_client.z.so` 等 |
| 框架层与客户端单测 | `tests/unittest/model_manager_service/deployment/` |
| NAPI、ANI、端到端、模糊测试 | `tests/unittest/model_manager_service/` 下的 `napi/`、`ets/`、`demo/`、`model_manager_service/` |

设备上执行单测（路径来自验证实践，以设备上的实际部署位置为准）：

```bash
hdc shell "cd /data/test && ./<测试程序名>"
```

轻量系统 host 测试（无需设备）：

```bash
bash foundation/distributeddatamgr/model_manager_service/lite_adapter/test/host/run_host_tests.sh
```

## 4. 设备验证注意事项

以下事项来自该组件的验证实践，部署或排查前应先确认。

**操作设备前必须先确认。** 下列操作一旦执行就可能无法恢复。执行前要先说明目标设备和要执行的完整命令，得到确认后再执行。这些操作只用于测试设备，不要在非测试设备上执行：

- 删除 `/data/service/el1/public/dcas_service/` 下的任何文件或目录（包括 `models/`、`auth/`、`install_models.json`、`model_ota_config.json`、preference 相关文件）。
- 修改该目录下文件或目录的属主、权限。
- 结束或重启服务进程。
- 把 `/system` 或 `/system/lib64` 挂载为可写，替换其中的库文件。
- 修改设备的 SELinux 设置。

具体事项：

1. **以服务身份保持数据目录属主**。服务以 `dcas_service` 用户运行；若曾以 root 身份运行测试，会在
   `/data/service/el1/public/dcas_service/` 下留下 root 属主的文件，服务之后写入会因权限不足失败。
   清理方法：删除该目录下测试产生的模型与记录文件，并把目录属主改回 `dcas_service:dcas_service`。
2. **替换系统库后必须结束旧服务进程**。服务按需拉起，旧进程不退出就仍在使用旧库。
3. **shell 进程默认没有服务端要求的权限**。端到端用例需要持有相应 token 的进程发起，或由测试程序自行解决身份问题。
4. **替换 `/system/lib64` 下的库需要先临时挂载为可写**，完成后恢复只读，并用 `ls -Z` 确认 SELinux 标签与目录中其余库文件一致（验证实践中观察到的是 `u:object_r:system_lib_file:s0`）。
5. **日志会很快被覆盖**。失败后立即抓取：`hilog | grep model_manager_service`。
6. **重置环境要清理干净**。删除数据目录下的 `models/`、`install_models.json`、preference 相关文件后，结束服务进程以重置内存状态。
7. **网络相关的并发用例存在抖动**。失败先重跑再排查。
8. **服务空闲 30 秒后自行卸载**。调试时如果在两个命令之间停留过久，服务可能已经退出；下一个请求会重新拉起它，内存中的下载队列和授权缓存已清空。
9. **下载依赖仓外的适配器和网络**。`libmms_download_adapter.z.so` 未部署时，服务照常启动，但所有下载都失败。

## 5. 新增代码时的测试要求

| 改动类型 | 至少要补充的测试 |
|---|---|
| 下载调度、网络门控 | `ModelDownloadManagerMockTest`（mock 适配器，覆盖成功、失败、取消、暂停、并发上限、网络变化） |
| 请求编排 / 安装落盘 / 取消 | `ModelFileManagerMockTest` |
| 清理（`CleanModel`） | `ModelFileManagerCleanTest`（状态判定、目录锁被占用、`DELETE_FAILED` 后重试收敛。目前没有让删除步骤失败的用例，修改删除流程时要补上） |
| 状态迁移 | `MMSModelStatusManagerTest`（源文件 `test/unittest/model_manager/model_status_manager_test.cpp`） |
| 清单解析 | `LocalModelConfigManagerTest` |
| 授权 | `ModelAuthManagerTest`、`ModelAuthManagerBranchTest` |
| 老化 / 遥测 / 安装大小 | `MmsModelAgingManagerTest`、`ModelTelemetryCaptureTest`、`ModelTelemetryFlushTest`、`MmsModelInstallSizeStoreTest` |
| 目录锁 | `MmsModelLockGuardTest` |
| 服务端定时器 | `MmsFfrtTest` |
| 客户端定时器、自动恢复 | `MmsScheduledTimerTest`、`MmsSdkMockTest`、`MMSManagerTest` |
| 客户端接口 | `MmsSdkMockTest` |
| NAPI / ANI | `ModelManagerNapiTest`、`ModelManagerNapiErrorTest`、`ModelManagerAniTest` |
| ArkTS 接口 | `ModelManagerJsTest`（`test/js/`）、`ModelManagerNapiTest`、`ModelManagerAniTest`。仓内没有 XTS 用例 |
| 序列化结构变更 | `ModelDownloadInfoTest`、`ModelInfoMarshallingFuzzTest` 及对应的读写一致性用例 |
| 错误码与映射 | `ModelManagerNapiErrorTest` |

覆盖重点（与缺陷高发区对应）：

- **异常路径**：适配器启动失败、回调迟到、安装失败、落盘失败后的状态与槽位是否恢复。
- **并发**：同一模型重复下载、并发上限、暂停后恢复、取消后立即重下、清理与加载并发。
- **边界输入**：空模型名、超长模型名、非法版本串、含路径分隔符的文件名、损坏的清单与 ZIP。
- **生命周期**：服务重启后的状态收敛、客户端死亡后的回调清理、SA 空闲卸载后重新拉起。
