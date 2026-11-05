# model_repository_demo

供 `model_manager_service` 使用的 HTTPS 模型仓库参考实现。本目录是组件仓的一部分，
可直接作为 HTTPS 服务器目录托管，对外提供模型元数据与模型包。

本文档是**服务端契约**：规定了设备侧服务器描述文件、仓库目录结构、每个配置字段的
含义，以及模型服务器必须遵守的规则。

---

## 1. 设备侧服务器描述文件

设备把服务器基础地址保存在随镜像下发的只读文件中：

- 设备路径：`/system/etc/cloud_config/mms_cloud_server.json`
- 组件内源文件：`etc/cloud_config/mms_cloud_server.json`

```json
{
  "serverBaseUrl": "https://gitcode.com/api/v5/repos/openharmony-sig/distributeddatamgr_model_manager_service/raw/model_repository_demo/"
}
```

| 字段 | 类型 | 是否必填 | 说明 |
| --- | --- | --- | --- |
| `serverBaseUrl` | string | 是 | 所有资源地址拼接的基础 URL。末尾 `/` 可省略，设备侧会归一化。 |

设备通过简单的路径拼接（恰好用一个 `/` 分隔）得到所有 URL，**基础地址中不带分支或
query 段**：

```
<serverBaseUrl>support_models.json
<serverBaseUrl>models/<modelName>/v<major>/version.json
<serverBaseUrl>models/<modelName>/v<major>/<modelName>.zip
```

本 demo 的基础地址指向仓内该目录，由 gitcode raw API 在仓库**默认分支**上提供服务
（不追加 `?ref=`）。

### 服务器要求

- 所有资源必须可通过 **HTTPS** 以**匿名 GET** 访问（设备对支持清单、描述文件和模型包
  都不携带鉴权 token）。
- 成功获取必须返回 HTTP `200` 以及文件的精确字节内容（不依赖 `Content-Type`）。允许
  重定向（最多跟随 5 跳）。
- URL 必须**稳定、长期有效**。不要在 `serverBaseUrl` 或 `version.json` 中放置带时效的
  签名 URL。
- 支持清单与描述文件必须是 UTF-8 编码的 JSON；模型包为二进制。

---

## 2. 仓库目录结构

```
support_models.json                              # 支持清单（根目录下唯一一份）
README.md
models/
└── <modelName>/
    └── v<major>/
        ├── <modelName>.zip                      # 模型包
        └── version.json                         # 本次发布构建的描述文件
```

- `<modelName>` 在各处必须完全一致：目录名、ZIP 文件名、ZIP 内唯一成员名，以及两个
  JSON 文件中的 `modelName`。
- **每个大版本一个目录**（`v1`、`v2`……）。每个大版本目录只发布该大版本的**最新小版本**。
  服务端不需要按小版本建目录，也没有历史保留要求。
- 例如：`models/ml_face_isface/v1/` 承载大版本 1 的最新小版本（`v1_2`）；
  `models/ml_face_isface/v2/` 承载 `v2_1`。

---

## 3. `support_models.json`

首次启动时拉取一次，之后每天刷新一次（见第 7 节）。服务地址为
`<serverBaseUrl>support_models.json`。

```json
{
  "modellist": [
    {
      "modelName": "ml_face_isface",
      "enable": true,
      "supportVersions": ["v1_2", "v2_1"],
      "updateType": "HTTPS"
    },
    {
      "modelName": "ml_face_gesture",
      "enable": false,
      "supportVersions": ["v1_0"],
      "updateType": "HTTPS"
    }
  ]
}
```

顶层对象：

| 字段 | 类型 | 是否必填 | 说明 |
| --- | --- | --- | --- |
| `modellist` | array | 是 | 支持的模型条目列表。 |

每个条目**只包含以下四个字段**，不要求或消费其它字段：

| 字段 | 类型 | 是否必填 | 说明 |
| --- | --- | --- | --- |
| `modelName` | string | 是 | 唯一模型标识。非空，用于所有路径。名称缺失/非法的条目会被跳过。 |
| `enable` | bool | 是 | `true` 表示可下载。`false` 仅**禁止尚未安装模型的新下载**；已安装模型仍可使用，并可在当前大版本内继续更新。 |
| `supportVersions` | string[] | 是 | 所有可发布版本，格式为 `v<major>_<minor>`。**每个大版本只列一个最新小版本**（如 `v1_2`，而不是 `v1_0`/`v1_1`）。格式错误的版本串会被忽略。 |
| `updateType` | string | 是 | 必须为 `"HTTPS"`。其它取值的条目会被忽略。 |

---

## 4. `version.json`

每个大版本目录一份描述文件，地址为
`<serverBaseUrl>models/<modelName>/v<major>/version.json`，描述该目录中发布的确切构建。

```json
{
  "versionCode": "v1_2",
  "checksum": "173acbe4d2923beb485adda152ea097df7e863b60ff75360e60e0973941128d6",
  "packageSize": 152,
  "packageUrl": "https://example.com/edge/ml_face_isface/v1_2/ml_face_isface.zip"
}
```

| 字段 | 类型 | 是否必填 | 说明 |
| --- | --- | --- | --- |
| `versionCode` | string | 是 | 模型包的确切版本，规范格式为 `v<major>_<minor>`（小写 `v`，下划线分隔的十进制数字）。这是唯一必填字段。 |
| `checksum` | string | 建议填写 | 整个 ZIP 的 SHA-256，小写十六进制串。设备据此校验下载字节；缺失/为空时跳过校验。 |
| `packageSize` | number | 建议填写 | ZIP 大小（字节，非负整数）。 |
| `packageUrl` | string | 否 | 模型包的绝对下载地址。缺失或为空时，设备下载 `<serverBaseUrl>models/<modelName>/v<major>/<modelName>.zip`。仅用于**稳定、匿名、长期有效**的 URL（绝不能是会过期的签名地址）。 |

由于每个大版本目录只承载其最新小版本，`versionCode` 就是权威的确切小版本（设备在下载
时会以它重新确定目标）。

---

## 5. 模型包（`<modelName>.zip`）

- ZIP 内只包含**一个文件，文件名恰好为 `<modelName>` 且无扩展名**（例如
  `ml_face_isface`，而不是 `ml_face_isface.ms`）。
- **不包含 `versionInfo.xml`，也不包含任何 XML**；安装流程不解析 XML。
- 不需要额外目录或附属文件。
- ZIP 先下载到沙箱暂存区 `models/<modelName>.zip`，校验 checksum 后解压到版本安装目录
  `models/<modelName>/<versionCode>/`，随后删除暂存 ZIP。
- 安装新的大版本/小版本后，只清理**同一大版本下更旧的小版本目录**，其它大版本保持不动。

---

## 6. 版本与更新规则

- 规范格式：`v<major>_<minor>`（如 `v1_2`）。
- 未安装的模型表示为 `v0_0`。
- 从 `supportVersions` 中选择目标版本：
  - **未安装（`v0_0`）**：选择全局最新版本——先取最大 major，再取其中最大 minor。允许
    下载更高大版本。
  - **已安装在大版本 N**：更新检查时只在**大版本 N 内**选择最新小版本。同大版本内严格
    更大的 minor 才算更新；设备**不会**自动跨大版本升级。
- `CheckUpdate` 为**纯本地操作**：把已安装版本与已刷新的支持清单比较，从不发起网络
  请求。网络仅用于每天一次的支持清单刷新，以及真正的描述文件/模型包下载。

---

## 7. 刷新、网络与持久化语义

- 支持清单在首次启动时拉取，之后每 24 小时至多刷新一次；定时器会安排下一次每日刷新。
- **所有网络访问都要求 Wi-Fi。** Wi-Fi 不可用时刷新会被推迟并重试（网络事件 / 下一次
  服务启动）。
- 设备根据合并后的支持清单，在沙箱中生成并维护本地 `install_models.json`。该文件由设备
  生成；服务端只提供 `support_models.json`。
- 已安装版本（`installVersion`）与上次刷新时间戳保存在设备 Preference 中，刷新时会
  **予以保留**。
- 从服务端支持清单中移除的模型会在本地**保留**（不会被删除，只是不再收到更新）。
- `enable=false` 只对未安装模型的全新下载生效（见第 3 节）。

---

## 8. 真实模型包的托管 / CDN 建议

- 优先通过对象存储/CDN 提供**稳定、匿名、不过期**的 HTTPS 链接。
- 签名 URL 通常很短效（几分钟），不能硬编码。如果模型包托管在别处，应通过 `packageUrl`
  发布一个持久 URL。
- 始终提供正确的 `checksum`（整个 ZIP 的 SHA-256），以便无论经由何种传输通道都能校验
  完整性。

> 关于本 demo：ZIP 都很小，作为**普通 Git 对象**提交，因此 gitcode raw API
> （`.../raw/<path>`，默认分支）可以匿名、稳定地提供其内容。

---

## 9. demo 清单

| 模型 | 是否启用 | 已发布版本 | 包内容 |
| --- | --- | --- | --- |
| `ml_face_isface` | `true` | `v1_2`（`models/.../v1`）、`v2_1`（`models/.../v2`） | 单文件 `ml_face_isface` |
| `ml_face_gesture` | `false` | `v1_0`（`models/.../v1`） | 单文件 `ml_face_gesture` |

该集合用于覆盖：同大版本小版本更新（`v1` → `v1_2`）、跨大版本可用性（`v2_1`），以及
"禁用新下载"门禁（`ml_face_gesture`）。
