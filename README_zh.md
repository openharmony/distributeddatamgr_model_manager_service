# 模型管理服务

## 简介

模型管理服务（MMS）是 OpenHarmony 的设备端 AI 模型管理服务。它提供了在设备上下载、安装、更新和管理 AI 模型的能力。
![image.png](https://raw.gitcode.com/user-images/assets/11171055/882f1515-95d2-4de3-bb02-42a304fbf684/image.png 'image.png')

## 目录结构

```
model_manager_service/
├── common/          # 公共头文件和错误码
├── etc/             # 系统能力配置文件和初始化配置
├── framework/       # 模型部署框架层
├── interfaces/      # 适配器接口
├── sdk/             # 客户端访问 SDK
├── services/        # 服务实现
├── test/            # 单元测试和模糊测试
└── utils/           # 工具模块（数据库、文件、定时器等）
```

## 构建

本组件是 OpenHarmony 构建系统的一部分，作为 `distributeddatamgr` 子系统的组成部分进行构建。

## 许可证

本组件基于 Apache License 2.0 许可，详情请参阅 [LICENSE](LICENSE) 文件。
