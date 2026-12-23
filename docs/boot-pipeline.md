# boot 镜像修补与导入（真机验证记录）

样本：一加 11 / ColorOS 17.0.1.200 boot 分区 dump（201326592 字节，0xc000000）

## 1. 解析

    nexkernux boot info boot.img

实测输出关键值：

| 字段 | 值 |
|---|---|
| header | v4，header_size 1584 |
| kernel | offset 0x1000，size 54315520（0x33cca00）|
| ramdisk | offset 0x33ce000，size 0（ramdisk 在 init_boot）|
| os_version | 0x1a0001ab |
| AVB | footer 存在，orig 0x33ce000，vbmeta 0x33ce000 +2432 |
| 内核 | PE 包裹的 ARM64 Image，magic@0x38 = ARM\x64，image_size 0x3570000 |

注意：该机型把 os_version 写在 0x10，标准头里 0x10 是 ramdisk_size，
因此解析器对 ramdisk 做了范围校验，异常值按“无 ramdisk”处理。

## 2. 解包 / 重打包（无损回环）

    nexkernux boot unpack boot.img out/
    nexkernux boot repack boot.img out/kernel.img repacked.img
    cmp boot.img repacked.img && echo IDENTICAL

实测：`IDENTICAL`，201326592 字节逐字节相同，AVB footer 与分区补齐空洞均原样保留。

## 3. 偏移级修补

    nexkernux boot patch boot.img patched.img 0x231d0df <hex>

演示补丁：内核横幅 `Linux version %s (%s)` 等长替换为 `SIS-Kernux  v1.0.0.0 `（21 字节）。
校验：

    cmp -l boot.img patched.img | wc -l     # 21
    cmp -l boot.img patched.img | head -1   # 36823264 → 文件偏移 0x231e0df = 0x1000 + 0x231d0df

即差异字节数与偏移都精确落在预期的内核相对偏移上，其它字节未动。

## 4. 管理器导入

    rinux boot import boot.img
    rinux status

实测：boot.img 与 kernel.img 落到 `$RINUX_ROOT/boot/`，写 `boot.prop`，
`rinux status` 增加一行 `boot : imported (v4, kernel 54315520 bytes @ 0x1000, avb signed)`。

## 5. 现状与边界（重要）

- 已打通：解析、解包、无损重打包、按内核相对偏移改写、管理器导入登记。
- 未打通：真机内核的 kallsyms 名流起点仍未对齐（token 表与 token_index 已定位：
  tt=0x23052b0 / ti=0x2305658，256 个 token 校验通过；名流起点与 num_syms 未闭合），
  因此“按符号名打补丁”在该镜像上暂不可用，只能按偏移打。
- 无法完成：真正的 root 化需要 KernelPatch 的 kpimg 载荷（闭源二进制），
  本仓库不包含、也不伪造该载荷。APatch 的修补本质就是把 kpimg 追加到内核尾部，
  再把 Image 入口改成跳转到该载荷；缺 kpimg 时无法产出可开机且带 root 的镜像。
- AVB：任何内核改动都会让 vbmeta 校验失败。刷入前需 `fastboot --disable-verity --disable-verification flash vbmeta`，
  或在有签名密钥的前提下重签 vbmeta。
