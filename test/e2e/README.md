# MMS SDK end-to-end tool

`mms_sdk_e2e` is a native executable that links the real `mms_client` SDK and
verifies the full chain against the running service on a device:

1. `CheckUpdate` — local update comparison (no network is issued by the check).
2. `RegisterStatusCallback` — subscribe to status push.
3. `GetInstallInfo` — query the pre-download baseline.
4. `Download` — trigger the download and wait for the terminal status.
5. `GetInstallInfo` — verify the installed version and install path.

The tool prints `[PASS]` (exit code `0`) when the model reaches `READY`, or
`[FAIL]` (non-zero) on any error or timeout.

## Build

```bash
./build.sh --product-name <product> --build-target mms_sdk_e2e \
  --gn-args use_cloud_config=true
```

The executable is installed when `install_enable = true`. Push it to the device
along with the service and the cloud server descriptor
(`/system/etc/cloud_config/mms_cloud_server.json`).

## Run

```bash
# default model ml_face_isface, 120s timeout
./mms_sdk_e2e

# custom model and timeout (seconds)
./mms_sdk_e2e ml_face_isface 180
```

Make sure the device is connected to Wi-Fi: all network actions
(support-list refresh, version descriptor, package download) require Wi-Fi.

## Expected sequence (not installed -> installed)

- `CheckUpdate`: the support list is present; an uninstalled model resolves the
  overall latest version.
- `Download`: status transitions through `DOWNLOADING`/`INSTALLING` to `READY`.
- Final `GetInstallInfo`: `status=READY`, `version=v<major>_<minor>`, and
  `path=models/<modelName>/<version>/`.

A disabled model (`enable=false`) that is not installed is expected to be
rejected at the download step, which is the designed behavior.
