# model_repository_demo

**English** | [简体中文](README_zh.md)

Reference HTTPS model repository consumed by `model_manager_service`. This
directory is part of the component repository and can be hosted as-is to serve
model metadata and packages over HTTPS.

This document is the **server-side contract**: it defines the on-device server
descriptor, the repository layout, every configuration field, and the rules a
model server must follow.

---

## 1. On-device server descriptor

The device keeps the server base URL in a read-only file shipped in the image:

- Device path: `/system/etc/cloud_config/mms_cloud_server.json`
- Source file in the component: `etc/cloud_config/mms_cloud_server.json`

```json
{
  "serverBaseUrl": "https://gitcode.com/api/v5/repos/openharmony-sig/distributeddatamgr_model_manager_service/raw/model_repository_demo/"
}
```

| Field | Type | Required | Description |
| --- | --- | --- | --- |
| `serverBaseUrl` | string | yes | Base URL all resources are joined onto. A trailing `/` is optional and is normalized on the device. |

The device derives every URL by simple path joining (exactly one separating
`/`), with **no branch/query segment in the base**:

```
<serverBaseUrl>support_models.json
<serverBaseUrl>models/<modelName>/v<major>/version.json
<serverBaseUrl>models/<modelName>/v<major>/<modelName>.zip
```

For this demo the base points at this in-repository directory served by the
gitcode raw API on the repository's **default branch** (no `?ref=` is
appended).

### Server requirements

- All resources must be reachable over **HTTPS** with **anonymous GET** (the
  device sends no auth token for the support list, descriptors, or packages).
- A successful fetch must return HTTP `200` and the exact file bytes
  (`Content-Type` is not relied upon). Redirects are followed (up to 5 hops).
- URLs must be **stable and long-lived**. Do not put time-limited signed URLs
  in `serverBaseUrl` or `version.json`.
- The support list and descriptors must be UTF-8 JSON; packages are binary.

---

## 2. Repository layout

```
support_models.json                              # support list (one file at the root)
README.md
models/
└── <modelName>/
    └── v<major>/
        ├── <modelName>.zip                      # model package
        └── version.json                         # descriptor of the published build
```

- `<modelName>` must be identical everywhere: directory name, ZIP file name,
  the single member inside the ZIP, and `modelName` in both JSON files.
- There is **one directory per major version** (`v1`, `v2`, ...). Each major
  directory publishes only the **latest minor** of that major. There is no
  per-minor directory and no history retention requirement on the server.
- Example: `models/ml_face_isface/v1/` carries the latest minor of major 1
  (`v1_2`); `models/ml_face_isface/v2/` carries `v2_1`.

---

## 3. `support_models.json`

Fetched once at first start and refreshed once per day (see §7). Served at
`<serverBaseUrl>support_models.json`.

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

Top-level object:

| Field | Type | Required | Description |
| --- | --- | --- | --- |
| `modellist` | array | yes | Supported model entries. |

Each entry contains **exactly these four fields**; no other field is required
or consumed:

| Field | Type | Required | Description |
| --- | --- | --- | --- |
| `modelName` | string | yes | Unique model identifier. Non-empty; used for all paths. Entries with an invalid/missing name are skipped. |
| `enable` | bool | yes | `true` = downloadable. `false` only **forbids new downloads of a model that is not installed yet**; an already installed model stays usable and may still update within its current major. |
| `supportVersions` | string[] | yes | Every publishable version as `v<major>_<minor>`. List **one latest minor per major** (e.g. `v1_2`, not `v1_0`/`v1_1`). Malformed version strings are ignored. |
| `updateType` | string | yes | Must be `"HTTPS"`. Entries with any other value are ignored. |

---

## 4. `version.json`

One descriptor per major directory at
`<serverBaseUrl>models/<modelName>/v<major>/version.json`. It describes the
exact build published in that directory.

```json
{
  "versionCode": "v1_2",
  "checksum": "173acbe4d2923beb485adda152ea097df7e863b60ff75360e60e0973941128d6",
  "packageSize": 152,
  "packageUrl": "https://example.com/edge/ml_face_isface/v1_2/ml_face_isface.zip"
}
```

| Field | Type | Required | Description |
| --- | --- | --- | --- |
| `versionCode` | string | yes | Exact version of the package, canonical `v<major>_<minor>` (lowercase `v`, decimal `_`-separated numbers). This is the only mandatory field. |
| `checksum` | string | recommended | Whole-ZIP SHA-256 as a lowercase hex string. The device verifies the downloaded bytes against it; when absent/empty verification is skipped. |
| `packageSize` | number | recommended | ZIP size in bytes (non-negative integer). |
| `packageUrl` | string | no | Absolute download URL of the package. When absent or empty the device downloads `<serverBaseUrl>models/<modelName>/v<major>/<modelName>.zip`. Use this only for a **stable, anonymous, long-lived** URL (never an expiring signature). |

Because each major directory holds its latest minor, `versionCode` is the
authoritative exact minor (the device re-targets to it at download time).

---

## 5. Model package (`<modelName>.zip`)

- ZIP containing a **single file whose name is exactly `<modelName>` with no
  extension** (e.g. `ml_face_isface`, not `ml_face_isface.ms`).
- **No `versionInfo.xml` and no XML of any kind**; the install path does not
  parse XML.
- No extra directories or companion files are required.
- The ZIP is downloaded to a sandbox staging area `models/<modelName>.zip`,
  checksum-verified, then extracted into the version install directory
  `models/<modelName>/<versionCode>/`. The staging ZIP is removed afterwards.
- After installing a new major/minor, only **older minor directories of the
  same major** are cleaned up. Other majors are left intact.

---

## 6. Versioning and update rules

- Canonical format: `v<major>_<minor>` (e.g. `v1_2`).
- A model that is not installed is represented as `v0_0`.
- Target selection from `supportVersions`:
  - **Not installed (`v0_0`)**: choose the overall latest version — greatest
    major, then greatest minor within it. Downloading a higher major is
    allowed.
  - **Installed at major N**: choose the latest minor **within major N** for
    update checks. A strictly greater minor in the same major is an update;
    the device does **not** auto-upgrade across majors.
- Update checking (`CheckUpdate`) is **purely local**: it compares the
  installed version against the already-refreshed support list and never makes
  a network request. The network is used only for the daily support-list
  refresh and the actual descriptor/package download.

---

## 7. Refresh, network, and persistence semantics

- The support list is pulled on first start and then at most once every 24
  hours; a timer schedules the next daily refresh.
- **All network access requires Wi-Fi.** If Wi-Fi is unavailable, the refresh
  is deferred and retried (network event / next service start).
- The device generates and maintains a local `install_models.json` in its
  sandbox from the merged support list. This file is produced on the device;
  the server only ever serves `support_models.json`.
- The installed version (`installVersion`) and the last refresh timestamp are
  kept in device preferences and are **preserved across refreshes**.
- A model removed from the server's support list is **kept locally** (it is
  not deleted and simply stops receiving updates).
- `enable=false` only gates brand-new downloads of uninstalled models (see
  §3).

---

## 8. Hosting / CDN guidance for real packages

- Prefer serving packages from object storage/CDN with **stable anonymous
  HTTPS links** that do not expire.
- Signed URLs are typically short-lived (minutes), so they must not be
  hard-coded. If packages are hosted elsewhere, publish a durable URL through
  `packageUrl` instead.
- Always publish a correct `checksum` (whole-ZIP SHA-256) so integrity can be
  verified regardless of the transport.

> Note for this demo: the ZIPs are tiny and are committed as **regular Git
> objects**, so the gitcode raw API (`.../raw/<path>`, default branch) serves
> them anonymously and stably.

---

## 9. Demo inventory

| Model | Enabled | Published versions | Package contents |
| --- | --- | --- | --- |
| `ml_face_isface` | `true` | `v1_2` (`models/.../v1`), `v2_1` (`models/.../v2`) | single file `ml_face_isface` |
| `ml_face_gesture` | `false` | `v1_0` (`models/.../v1`) | single file `ml_face_gesture` |

This set exercises same-major minor update (`v1` → `v1_2`), cross-major
availability (`v2_1`), and the disabled-new-download gate
(`ml_face_gesture`).
