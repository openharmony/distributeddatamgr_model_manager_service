# MMS SDK end-to-end tool

`mms_sdk_e2e` is a native executable that links the real `mms_client` SDK and
verifies the full chain against the running service on a device:

1. Wait until the cloud support list contains the model (the list is refreshed
   asynchronously over Wi-Fi).
2. `CheckUpdate` — local update comparison (no network is issued by the check).
3. `RegisterStatusCallback` — subscribe to status push.
4. `GetInstallInfo` — query the pre-download baseline.
5. `Download` — trigger the download and wait for the terminal status.
6. `GetInstallInfo` — verify the installed version and install path.

The tool prints `[PASS]` (exit code `0`) when the model reaches `READY`, or
`[FAIL]` (non-zero) on any error or timeout.

## Build

The target is registered in the component `test` group, so build it through the
aggregated test target (there is no standalone top-level `mms_sdk_e2e` target):

```bash
./build.sh --product-name wukong100 --build-target model_manager_service_test \
  --gn-args use_cloud_config=true
```

The executable is produced at:

```text
out/<product>/distributeddatamgr/model_manager_service/mms_sdk_e2e
```

It links `libmms_client.z.so`. The service library the SA loads is
`libmms_service.z.so` (the process is still named `dcas_service`).

## Device prerequisites

- The device is connected to Wi-Fi. All network actions (support-list refresh,
  version descriptor, package download) require a real Wi-Fi connection.
- The cloud server descriptor is installed:
  `/system/etc/cloud_config/mms_cloud_server.json` (contains `serverBaseUrl`).
- The service SA (66524, process `dcas_service`) can be started on demand.
- The staging directory is owned by the service account, otherwise opening the
  download part file fails with `errno 13 (EACCES)`:

  ```bash
  hdc shell ls -ld /data/service/el1/public/dcas_service/models
  # Fix ownership when the directory was created with the wrong account:
  hdc shell "chown -R dcas_service:dcas_service /data/service/el1/public/dcas_service"
  hdc shell "chmod 755 /data/service/el1/public/dcas_service/models"
  ```

  A normal reboot also fixes this: the init boot job runs
  `mkdir`/`chown dcas_service` for the directory.

## Deploy and run

```bash
# Push the executable
hdc file send out/<product>/distributeddatamgr/model_manager_service/mms_sdk_e2e \
  /data/local/tmp/mms_sdk_e2e
hdc shell chmod +x /data/local/tmp/mms_sdk_e2e

# default model ml_face_isface, 120s timeout
hdc shell /data/local/tmp/mms_sdk_e2e

# custom model and timeout (seconds)
hdc shell /data/local/tmp/mms_sdk_e2e ml_face_isface 180
```

## Expected sequence (not installed -> installed)

- `CheckUpdate`: the support list is present; an uninstalled model resolves the
  overall latest version (installed version is `v0_0`).
- `Download`: status transitions through `DOWNLOADING`/`INSTALLING` to `READY`.
- Final `GetInstallInfo`: `status=READY`, `version=v<major>_<minor>`, and
  `path=models/<modelName>/<version>/`.

A disabled model (`enable=false`) that is not installed is expected to be
rejected at the download step, which is the designed behavior:

```bash
hdc shell /data/local/tmp/mms_sdk_e2e ml_face_gesture 60
```

## Logs

The process is named `dcas_service`, but the business hilog tag is
`mms_service`:

```bash
hdc shell hilog | grep mms_service
```
