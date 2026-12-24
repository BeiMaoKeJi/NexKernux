# 来源与借鉴声明

NexKernux 的目标是「只有剥离后的内核镜像也能干活」，这件事 KernelPatch 已经做过一遍。本仓库在算法路线上明确借鉴上游，代码按同一路线重写。

上游版权归原作者所有；本仓库代码为按同一路线自行重写、未包含上游源码，故以 **MITNC-1.0**（MIT + 排除 Anthropic）发布。

## 一、借鉴的具体位置

| 上游 | 地址 | 借鉴了什么 | 我们的实现 | 涉及文件 |
| --- | --- | --- | --- | --- |
| KernelPatch | https://github.com/bmax121/KernelPatch | kallsyms 恢复路线：`kallsyms_offsets` 相对基址解码 + `linux_banner` 定位与校验，token 表 + 索引表还原符号名 | 自写解析器，按同一路线实现；真机实测数据见下表 | `src/sym.c`、`src/image.c` |
| KernelPatch | 同上 | ARM64 内核镜像头字段语义（`text_offset` / `image_size` / magic）、`Image.gz` 解压后定位 | 自写镜像读取 | `src/image.c` |
| KernelPatch | 同上 | inline hook 跳板形态（覆盖函数头、绝对跳转回原函数） | 自写指令生成：`LDR X16,#8 ; BR X16 ; .quad target` | `src/hook.c` |
| KernelPatch | 同上 | 系统调用表定位思路（text 段内连续指针数组 + 调用号索引） | 自写扫描与替换，保留原指针用于回滚 | `src/syscall.c` |
| KernelPatch | 同上 | boot 镜像的修补与重打包格式 | 由上游 `kptools` 完成修补，本仓库只做解析与静态补丁，不重复实现容器格式 | 见 RinUx 的刷机流程 |
| APatch | https://github.com/bmax121/APatch | 「打 boot 而不是刷内核模块」的部署模型 | 同上：部署交给 `kptools`，本仓库提供符号与偏移 | — |

## 二、真机校验数据（一加 11 / 5.15.197-android13）

用上游 `kptools` 与自写解析器交叉验证，得到同一组地址，说明解析路线一致：

| 项 | 值 |
| --- | --- |
| `kallsyms_num_syms` | 0x0002732d = 160557 |
| `kallsyms_names` | 0x020bca98 |
| `kallsyms_token_table` | 0x023052b0 |
| `kallsyms_token_index` | 0x02305658 |
| `kallsyms_markers` | [0x023048e0, 0x023052b4)，count = 0x274 |
| BTF | 0x027f565c，size 0x5aba04 |
| ikconfig | gzip @0x01c84728 |

## 三、原创部分

- CLI 形态：`info` / `unpack` / `repack` / `sym` / `scan` / `patch`，以及「解包-重打包回环必须 byte-identical」的自检方法。
- 静态补丁的偏移级记录（原字节 / 补丁字节 / 差分），保证可回滚。
- 与 RinUx 的对接方式（agent 协议、状态文件），不涉及上游代码。

## 四、AI 协作

本项目由 **豆包智能体（Doubao Agent）与 DeepSeek 协同完成开发**，SIS 工作室负责需求与验收。

This project was developed by Doubao Agent in collaboration with DeepSeek.
