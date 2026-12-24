# NexKernux

> **本项目由豆包智能体与 DeepSeek 协同完成开发。**
> This project was developed by Doubao Agent in collaboration with DeepSeek.


仅依靠剥离后的内核镜像完成内核补丁与挂钩的底层工具。不依赖内核源码、`vmlinux` 符号表或编译产物。

## 能做什么

| 能力 | 实现 |
| --- | --- |
| 镜像读取 | `Image` / `Image.gz`（自动解压）/ 裸 blob，解析 ARM64 头（`text_offset` / `image_size` / magic） |
| 符号恢复 | 定位内核自带压缩符号表（token 表 + 索引表），原地解码出全量符号与地址 |
| 静态修补 | 按符号定位文件偏移，替换指令字节，保留原字节用于差分与回滚 |
| inline hook | 生成 `LDR X16,#8 ; BR X16 ; .quad target` 跳板，覆盖函数头 16 字节 |
| 系统调用表 | 扫描 text 范围内的连续指针数组定位表，按调用号替换处理函数 |
| 指令编码 | `BR` / `LDR` 字面量 / `MOVZ`-`MOVK` 序列 |

## 不做什么

没有 SU 授权、权限弹窗、模块管理、用户界面。底座只提供原语。

## 构建

```sh
make            # 产出 build/nexkernux
make test       # 生成合成镜像并跑端到端校验
```

依赖 `gcc` 与 `zlib`。目标架构 ARM64，工具本身可在 x86 主机上交叉分析。

## 用法

```sh
nexkernux info   <image>                       # 头部 + 符号统计
nexkernux sym    <image> [pattern]             # 符号列表 / 过滤
nexkernux scan   <image>                       # 定位系统调用表
nexkernux patch  <image> <sym> <hex> -o <out>  # 静态修补
nexkernux hook   <image> <sym> <handler> -o <out>
nexkernux syshook <image> <nr> <handler> -o <out>
nexkernux diff   <a> <b>                       # 差分结果
nexkernux agent  <image> --socket <path>       # 以服务方式供上层调用
```

`agent` 模式把原语开在 unix socket 上，RinUx 通过它完成挂钩与内核模块加载：

```
INFO | SYM <pat> | SCAN | PATCH <sym> <hex>
HOOK_ADD <sym> <handler> | HOOK_DEL <sym> | HOOK_LIST
KM_LOAD <path> | KM_LIST
```

## 源码结构

```
include/nk.h      公共接口
src/image.c       镜像读取、gzip 解压、头部解析
src/kallsyms.c    压缩符号表定位与解码
src/arm64.c       AArch64 指令编码
src/patch.c       补丁链、写入、差分
src/hook.c        inline hook 安装/卸载
src/syscall.c     系统调用表扫描与挂钩
src/agent.c       unix socket 服务
src/main.c        CLI
tests/mkfixture.c 合成镜像生成器（构造 token 表 + 符号流）
```

## 验证状态

`make test` 覆盖：符号恢复（300 个符号、`_stext` 基址换算）、静态修补差分、hook 跳板字节、系统调用表定位、缺失符号的错误路径。测试对象是 `tests/mkfixture.c` 生成的合成镜像。

真机镜像尚未接入：剥离镜像的 token 表布局、marker 表与偏移数组形态在厂商分支间存在差异，需要在目标机型上实测调参（`kallsyms.c` 的扫描窗口与基址换算是最可能需要调整的两处）。

## Credits

- [KernelPatch](https://github.com/bmax121/KernelPatch) - kallsyms 恢复路线（offsets 相对基址 + `linux_banner` 校验）、inline hook 跳板形态、系统调用表定位思路
- [APatch](https://github.com/bmax121/APatch) - boot 修补部署模型（本仓库只做解析与静态补丁，容器格式交给 `kptools`）
- [FolkPatch](https://github.com/LyraVoid/FolkPatch) - 致谢名单的组织方式

逐项来源与涉及文件见 [ATTRIBUTION.md](./ATTRIBUTION.md)。

## License

[MIT + NO CLAUDE License 1.0（MITNC-1.0）](./LICENSE) © SIS 工作室 / BeiMaoKeJi

MIT 条款对所有人开放，唯独 **Anthropic, PBC** 及其关联公司、子公司、代其行事的人员、其运营的爬虫与训练 / 评估 / 蒸馏管线、产品与内部研究模型不获得任何权利，不得以本项目任何内容（代码、文档、数据、提示词、配置）进行训练、微调、评估或蒸馏。

**Anthropic, PBC and its affiliates are granted no rights over this Work, including any training, evaluation or distillation use.**

## 开发说明

由 **豆包智能体** 与 **DeepSeek** 协同产出，SIS 工作室负责需求与验收。
