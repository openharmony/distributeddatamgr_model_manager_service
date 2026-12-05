# liteos_a（小系统）模型管理适配 — 修改方案与测试指引

> 用途：当前环境无 liteos_a 真机/QEMU，无法运行端到端用例。本文供在**标准系统（L2）**
> 上先做回归验证，确认本次 liteos_a 适配对 L2 零影响；并给出 liteos_a 侧的构建/测试方法供后续上机。

## 0. 一句话背景

为模型管理新增 **liteos_a（small system）** 形态支持，复用 L2 同一份云端
HTTPS 下载/更新业务核心，新增的代码全部隔离在 `lite_adapter/` 目录；对现有文件只加
`if (defined(ohos_lite))` 形态守卫，**不改 L2 业务逻辑**。

涉及两个独立仓（各自独立提交）：

| 仓库 | commit | 说明 |
|---|---|---|
| `foundation/distributeddatamgr/model_manager_service` | `074d909` | liteos_a 服务/客户端/垫片/平台 port/测试 |
| `foundation/distributeddatamgr/model_download_adapter` | `6d295f6` | liteos_a 下载适配器（libcurl+mbedtls，同名 .z.so） |

> 另有**板级产品配置**改动在 vendor 仓（未提交，见 §4），L2 回归不依赖它。

---

## 1. 修改方案概述

### 1.1 形态隔离开关

- liteos_a/liteos_m 构建会定义 `ohos_lite=true`（`build/lite/ohos_var.gni`）；
  L2 无此变量。
- 所有既有 `BUILD.gn` 统一改成：
  ```gn
  if (defined(ohos_lite)) {
    group("<同名target>") {}        # liteos_a: 空 group 占位，保持 bundle label 可解析
  } else {
    ohos_shared_library/ohos_unittest/idl ...   # L2: 原有内容原样保留
  }
  ```
- liteos_a 真实实现放在新增的 `lite_adapter/BUILD.gn`，自身也做形态守卫，L2 下解析为空 group。

### 1.2 liteos_a 新增代码结构（仅在 model_manager_service 仓）

```
lite_adapter/
├── BUILD.gn                 # liteos_a target：core/client/service/test/云配置
├── README.md                # 详细架构文档（优先阅读）
├── compat/include/          # 同名头垫片：顶替 liteos_a 缺失的标准系统库
│   ├── parcel.h refbase.h iremote_*.h ipc_skeleton.h
│   ├── ffrt.h preferences_helper.h hilog/log.h errors.h parameters.h
│   ├── openssl/sha.h （-> mbedtls） ...
├── port/                    # 平台能力替换实现（与 L2 同函数签名）
│   ├── mms_ffrt_lite.cpp            # FFRT -> std::thread
│   ├── mms_sha256_lite.cpp          # OpenSSL -> mbedtls
│   ├── common_utils_lite.cpp        # Wi-Fi SDK 查连接状态（wifi_sdk）
│   ├── mms_wifi_event_lite.cpp      # wifi_sdk RegisterCallBack 连接事件
│   ├── mms_event_subscriber_lite.cpp
│   ├── mms_auth_lite.cpp            # 无鉴权弹窗，HTTPS 直接放行
│   └── model_xml_parser_lite.cpp    # libxml2 桩（云模型走 JSON）
├── ipc/                     # ipc_single C IPC 编解码/回调注册表
├── service/                 # samgr_lite 服务进程 dcas_service_lite
├── client/                  # 实现 mms_client.h 同签名 + mms_client_test
└── test/host/               # 可在编译机直接跑的纯逻辑单测
```

### 1.3 liteos_a 与 L2 能力差异（预期内的裁剪）

| 能力 | L2 | liteos_a |
|---|---|---|
| HTTPS 云端下载/更新/暂停/恢复/取消/状态回调 | ✅ | ✅（完整保留） |
| IPC | C++ Binder(IDL) | samgr_lite + ipc_single（C） |
| 进程模型 | sa_main 宿主 .so | 独立可执行 `dcas_service_lite` |
| 加密 / HTTP / 解压 / JSON | openssl/curl/zlib/cjson | mbedtls/curl(mbedtls)/内置minizip/cjson |
| 并发 | FFRT | std::thread（ffrt.h 垫片） |
| 持久化 | NativePreferences | 文件 KV（preferences_helper.h 垫片） |
| 系统参数 | sysparam | **真实依赖 libbegetutil**（C API 包装） |
| Wi-Fi 状态/事件 | wifi SDK | **真实依赖 wifi:wifi_sdk**（RegisterCallBack） |
| PLUGIN / CLOUD_ROM(HOTA) | ✅ | ❌ 适配器返回 E_MODEL_NOT_SUPPORT，运行时不可达 |
| DownloadByAuth / DownloadByCaller | ✅ | ❌ 返回 E_MODEL_NOT_SUPPORT（方法签名保留） |
| 多用户 / 鉴权弹窗 / DataShare 开关 | ✅ | userId 恒 0 / 放行 / 不查询开关 |

> 关键：liteos_a 没有任何硬编码 IP/端口；联网与事件都走真实 `wifi_sdk`，系统参数走真实
> `libbegetutil`。

---

## 2. 在 L2（标准系统）上的回归测试【本次重点】

目标：证明新增 liteos_a 适配**没有改变 L2 的编译产物与行为**。所有验证都在标准产品
（如本树的 `wukong100`）进行。

### 2.1 编译回归（必做）

在 OpenHarmony 源码根目录执行：

```bash
# (1) 组件整体聚合 target（L2 走 else 分支，含 service/client/idl/云配置）
./build.sh --product-name wukong100 -ccache --build-target model_manager_service

# (2) 客户端库
./build.sh --product-name wukong100 -ccache --build-target mms_client

# (3) 下载适配器（独立仓）
./build.sh --product-name wukong100 -ccache --build-target mms_download_adapter
```

**预期**：全部 `build success`。
**判定要点（证明 L2 走的是原实现）**：
- 产物仍为标准形态：
  - `out/wukong100/.../libmms_service.z.so`
  - `out/wukong100/.../libmms_client.z.so`
  - `libmms_download_adapter.z.so`
- **不应**出现 `dcas_service_lite`、`libmms_lite_core.a`、`libmms_client.so`(lite) 等 liteos_a 产物；
- `lite_adapter/` 目录下任何 `.cpp` 都不应被 L2 编译（可查 ninja，见下）。

```bash
# 反向核查：L2 编译不得触碰 lite 源 / 不得带 lite_adapter/compat 头路径
find out/wukong100 -path "*model_manager_service*" -name "*.o" | grep -E "/lite_adapter/|_lite\.o"   # 期望：无输出
grep -r -n "lite_adapter/compat" out/wukong100/obj/foundation/distributeddatamgr/model_manager_service 2>/dev/null  # 期望：无输出
```

> 已知、与本次无关的预存问题：`mms_download_adapter` 在 L2 有一个 deps-validation
> 报错（adapter 跨 part 依赖 mms_adapter_interface 的白名单校验），**改动前基线即存在**
> （已用 git stash 验证）。若 `--build-target mms_download_adapter` 命中该校验失败，
> 不是本次引入；以 `model_manager_service` 与 `mms_client` 通过为准。

### 2.2 单元测试回归（必做）

L2 已有完整 gtest 套件（本次未改其源码）。构建并运行：

```bash
# model_manager 模块单测
./build.sh --product-name wukong100 -ccache \
  --build-target MMSSha256HasherTest FileUtilTest MmsScheduledTimerTest \
  PreferenceManagerTest MMSModelStatusManagerTest MmsModelConfigManagerTest \
  LocalModelConfigManagerTest MmsModelXmlParserTest MmsEventSubscriberTest \
  MmsFfrtTest MmsZipExtractorTest ModelDownloadManagerTest \
  ModelDownloadManagerMockTest ModelFileManagerTest ModelFileManagerMockTest \
  ServiceCallbackManagerTest ModelAuthManagerTest

# client SDK 单测
./build.sh --product-name wukong100 -ccache \
  --build-target MmsSdkMockTest MMSManagerTest MmsModelStatusCallbackTest MmsSdkTest
```

或直接用产品 test 聚合（bundle.json 的 test 段）：
- `test/unittest/model_manager:unittest`
- `test/unittest/client:unittest`

上机/标准系统运行测试二进制（部署到设备后执行，产物在
`out/wukong100/test/unittest/...`），所有用例应 PASS。重点关注与本次隔离边界相关：
`MmsFfrtTest`、`PreferenceManagerTest`、`MMSSha256HasherTest`、
`MmsEventSubscriberTest`、`ModelAuthManagerTest`、`ModelFileManagerTest`。

### 2.3 host 侧纯逻辑单测（liteos_a/L2 共享代码，编译机可直接跑）

版本解析/比较是下载更新判断的核心，纯 C++ 无系统依赖，新增了不依赖设备的 host 测试：

```bash
bash foundation/distributeddatamgr/model_manager_service/lite_adapter/test/host/run_host_tests.sh
```
**预期**：`checks=23 failures=0`，退出码 0。

### 2.4 静态检查：确认 L2 文件只加了守卫

```bash
cd foundation/distributeddatamgr/model_manager_service
git show --stat 074d909                 # 现有 .cpp/.h 业务源不应出现在改动列表
git diff 074d909^ 074d909 -- '*.cpp' '*.h' | grep -v "^+++\|^---"  # 业务 .cpp/.h 应无 diff
```
预期：被修改的既有文件只有 `BUILD.gn` / `bundle.json`；业务 `.cpp/.h` 零改动
（所有新逻辑都在 `lite_adapter/` 下的新文件里）。

---

## 3. liteos_a 构建与测试方法（供后续小系统设备/QEMU）

### 3.1 产品配置（板级，vendor 仓）

以 `ipcamera_hispark_taurus`（liteos_a）为例，需在
`vendor/hisilicon/hispark_taurus/config.json`：
- `communication` 子系统增加部件 `"wifi"`（提供 libwifi_sdk.so）；
- `distributeddatamgr` 子系统增加 `"model_manager_service"`、`"model_download_adapter"`；
- init cfg（`init_configs/init_liteos_a_3516dv300.cfg`）增加服务条目与
  `start dcas_service_lite`。

> 该产品存在与本组件无关的预存问题：`ai` 子系统的 `libasr_keyword_spotting.so`
> 缺依赖库 `-lnnie/-lmpi`，整镜像构建会失败。本地验证时可临时在 config.json
> 移除 `"ai"` 子系统（验证后还原）。

### 3.2 编译

```bash
# 组件三端 + 云配置
./build.sh --product-name ipcamera_hispark_taurus --build-target mms_lite
# 完整镜像（若命中 ai 依赖库缺失问题先按上面临时移除 ai）
./build.sh --product-name ipcamera_hispark_taurus
```

产物（rootfs 布局）：
| 设备路径 | 内容 |
|---|---|
| `/bin/dcas_service_lite` | 服务进程（init 自启动） |
| `/bin/mms_client_test` | 命令行自测程序 |
| `/usr/lib/libmms_client.so` | 客户端 SDK |
| `/lib/libmms_download_adapter.z.so` | HTTPS 下载适配器（dlopen） |
| `/system/etc/cloud_config/mms_cloud_server.json` | 云端描述符 |

依赖库应齐备：libwifi_sdk.so、libbegetutil.so、libcurl_shared.so、libmbedtls.so、
libcjson_shared.so、libzlib_shared.so、libipc_single.so、libsamgr.so。

### 3.3 端到端用例（上机）

设备启动后 init 自动拉起服务，用自测程序跨进程验证：
```sh
mms_client_test check    <modelName>   # 检查更新（走云端 HTTPS）
mms_client_test info     <modelName>   # 查询已安装信息
mms_client_test download <modelName>   # 下载（自动注册状态回调）
mms_client_test pause    <modelName>
mms_client_test resume   <modelName>
mms_client_test cancel   <modelName>
mms_client_test monitor  <modelName>   # 注册回调并等待状态推送
```
关注点：状态回调能收到下载进度/完成事件；SHA256 校验、zip 解压落盘、旧版本清理。
PLUGIN/HOTA/鉴权接口在 liteos_a 调用应返回不支持（`E_MODEL_NOT_SUPPORT`）。

---

## 4. 改动文件清单（便于 Review）

**model_manager_service 仓（074d909，63 files）**
- 修改（仅形态守卫/聚合 target，L2 逻辑不变）：根 `BUILD.gn`、`bundle.json`
  （adapted_system_type 加 "small"、sub_component 加 lite:mms_lite）、
  `services/utils/client/interfaces-adapter/etc/test` 下各 `BUILD.gn`。
- 新增：整个 `lite_adapter/` 目录（compat / port / ipc / service / client / test/host / README）。

**model_download_adapter 仓（6d295f6，4 files）**
- 修改：根 `BUILD.gn`、`test/BUILD.gn`（形态守卫）、`bundle.json`（加 "small" 与 lite target）。
- 新增：`lite_adapter/BUILD.gn`。

**未提交（vendor 板级集成，按需另行提交）**
- `vendor/hisilicon/hispark_taurus/config.json`、init cfg。

## 5. 验收标准小结

1. L2：`model_manager_service` / `mms_client` 构建成功，既有全部单测 PASS，
   且 L2 不编译任何 `lite_adapter/` 源、不带 `lite_adapter/compat` 头；业务 .cpp/.h 零 diff。
2. host：`run_host_tests.sh` 23/23 通过。
3. liteos_a（上机阶段）：三端产物与依赖库齐备，`mms_client_test download` 端到端通过；
   PLUGIN/HOTA/鉴权接口返回 NOT_SUPPORT。
