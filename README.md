<div align="center">

# NexKernux

**Patch and hook the Android kernel with a stripped image. No source. No modules. No UI.**

[![Platform](https://img.shields.io/badge/Arch-ARM64-green.svg)](#)
[![License](https://img.shields.io/badge/License-GPL--3.0-orange.svg?logo=gnu)](LICENSE)
[![Org](https://img.shields.io/badge/SIS%E5%B7%A5%E4%BD%9C%E5%AE%A4-BeiMaoKeJi-blue.svg)](https://github.com/BeiMaoKeJi)

**[中文](#zh) | [English](#en)**

</div>

---

<a id="zh"></a>

## 中文

[↑ English](#en)

NexKernux 只吃一份剥离后的内核镜像，完成符号解析、镜像修补与代码挂钩。没有内核源码，没有 `vmlinux`，没有编译产物。

| 能力 | 说明 |
|---|---|
| 无源码符号解析 | 从 `Image` / `Image.gz` / `boot.img` 恢复函数边界、字符串引用与结构体偏移 |
| 静态镜像修补 | 直接改写镜像字节，指令替换与跳板植入 |
| 运行时代码注入 | 内核空间承载任意代码，不打断原有控制流 |
| inline hook | 函数头跳转改写，trampoline 补执行原指令 |
| syscall hook | 定位系统调用表，按调用号替换处理函数 |

NexKernux 是基座。它不含 SU 授权、权限弹窗、模块管理与用户界面——这些在 [RinUx](https://github.com/BeiMaoKeJi/RinUx) 里。

### 许可

GPL-3.0 · ARM64

---

<a id="en"></a>

## English

[↑ 中文](#zh)

NexKernux works on a stripped kernel image alone: symbol resolution, image patching, code hooking. No kernel source, no `vmlinux`, no build artifacts.

| Capability | Description |
|---|---|
| Source-less symbol resolution | Recovers function bounds, string references and struct offsets from `Image` / `Image.gz` / `boot.img` |
| Static image patching | Rewrites image bytes directly; instruction replacement and trampoline injection |
| Runtime code injection | Carries arbitrary code in kernel space without breaking existing control flow |
| Inline hook | Rewrites the function prologue; a trampoline re-executes the original instructions |
| Syscall hook | Locates the syscall table and replaces handlers by call number |

NexKernux is the base layer. It ships no SU authorization, permission prompts, module management or UI — those live in [RinUx](https://github.com/BeiMaoKeJi/RinUx).

### License

GPL-3.0 · ARM64
