# Model Manager Service

## Introduction

Model Manager Service (MMS) is an on-device AI model management service for OpenHarmony. It provides capabilities for downloading, installing, updating, and managing AI models on the device.

![image.png](https://raw.gitcode.com/user-images/assets/11171055/6b282b56-624a-48c8-9f45-b2e6a4bc72e1/image.png 'image.png')

## Directory Structure

```
model_manager_service/
├── common/          # Common headers and error codes
├── etc/             # System ability profile and init configurations
├── framework/       # Framework layer
├── interfaces/      # Adapter interfaces
├── sdk/             # SDK for client-side access
├── services/        # Service implementation
├── test/            # Unit tests and fuzz tests
└── utils/           # Utility modules (database, file, timer, etc.)
```

## Build

This component is part of the OpenHarmony build system. It is built as part of the `distributeddatamgr` subsystem.

## License

This component is licensed under Apache License 2.0. See the [LICENSE](LICENSE) file for details.
