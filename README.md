<div align="center">

# NexKernux

**仅依靠剥离后的 Linux 内核镜像，完成内核补丁与挂钩**

[![Org](https://img.shields.io/badge/SIS%E5%B7%A5%E4%BD%9C%E5%AE%A4-BeiMaoKeJi-blue.svg)](https://github.com/BeiMaoKeJi)
[![Platform](https://img.shields.io/badge/Platform-Android%20%2F%20Linux-green.svg)](#)
[![License](https://img.shields.io/badge/License-GPL--3.0-orange.svg?logo=gnu)](LICENSE)

</div>

---

## 简介

NexKernux 只拿一份**剥离（stripped）后的内核镜像**，就能完成补丁与挂钩——不需要源码，不需要 `vmlinux` 符号表，不依赖内核编译产物。

> 本项目由 **豆包智能体 + DeepSeek** 协同完成开发。

## 能力

| 能力 | 说明 |
|---|---|
| 无源码符号解析 | 从 `Image` / `Image.gz` / `boot.img` 中恢复函数边界、字符串引用与结构体偏移，重建可用符号集 |
| 静态镜像修补 | 直接改写镜像字节，延迟到启动后执行；支持指令替换与跳板植入 |
| 运行时代码注入 | 在不破坏原有控制流的前提下把代码搬进内核空间 |
| inline-hook | 函数头改写跳转，保存原指令并在 trampoline 中补执行，保留返回路径 |
| syscall-table-hook | 定位系统调用表，按调用号替换处理函数，支持按进程/条件放行 |
| 底层操作原语 | 内存读写、页表与权限位处理、符号重定位，供上层直接调用 |

## 定位

NexKernux 只做**内核层原语**：解析、修补、挂钩。它不提供 App 界面、不下发模块、不管 SU 授权。

- 需要权限管理、模块与 SU 管控 → 用 [RinUx](https://github.com/BeiMaoKeJi/RinUx)

## 使用前提

- 目标内核镜像可由你自行获取，并已确认架构（`arm64` / `arm`）
- 关闭或绕过内核完整性校验、`KNOX` / `dm-verity` 等验证链
- 需要有对应机型的分区布局与刷入手段

## 状态

早期阶段，接口与文档持续补充中。

## 许可

GPL-3.0 © SIS 工作室 · [BeiMaoKeJi](https://github.com/BeiMaoKeJi)
