---
sys: bianbu
sys_ver: 4.0.1
sys_var: Desktop
category: security
last_update: 2026-12-12
model: Milk-V Jupiter2
profile: tiny-AES-c
---

# RuyiSDK 安全示例

可直接在开发板上进行编译和运行的示例，适合初学者快速上手。

安装依赖包

```
sudo apt update; sudo apt install -y git make build-essential
```

安装 ruyi 包管理器

```
wget https://mirror.iscas.ac.cn/ruyisdk/ruyi/tags/0.51.0/ruyi-0.51.0.riscv64
chmod +x ruyi-0.51.0.riscv64
sudo cp -v ruyi-0.51.0.riscv64 /usr/local/bin/ruyi
```

安装工具链

```
ruyi update
ruyi install gnu-ruyisdk llvm-ruyisdk
```

## tiny-AES-c

本文介绍如何使用 RuyiSDK 在 Milk-V Jupiter2 开发板上编译并运行官方原生 tiny-AES-c 项目，基于仓库自带测试程序验证 RuyiSDK 工具链对 RISC-V 架构的编译适配性，以及开发板在 AES 加解密场景下的基础功能正确性。

### 1. 准备工作

* **开发板**：Milk-V Jupiter2

* **其他**：USB Type-C 电源适配器（USB-PD 65W）或 ATX 2-pin 电源（12V 输入）、标准 HDMI 线缆、USB Type-C 拓展坞、USB Type-C 数据线、外接键盘、外接鼠标、USB 视频采集卡。

#### 操作系统安装与启动验证

确保您的开发板已准备好系统（本次测试使用出厂预装的 Bianbu 系统，未额外烧录）。

参考文档：https://milkv.io/zh/docs/jupiter2/getting-started/quick-start

### 2. 获取源码

#### 克隆源码

```bash
mkdir -p "$HOME/workspace" && cd "$HOME/workspace"
git clone https://github.com/kokke/tiny-AES-c.git
cd tiny-AES-c
```

### 3. 编译应用与验证

#### 创建虚拟环境

```bash
cd "$HOME"
ruyi venv -t gnu-ruyisdk manual venv-gnu-ruyisdk-jupiter2
. venv-gnu-ruyisdk-jupiter2/bin/ruyi-activate
```

#### 验证工具链版本

```bash
riscv64-ruyisdk-linux-gnu-gcc -v
```

#### 使用 Ruyi GCC 编译 tiny-AES-c

```bash
cd "$HOME/workspace/tiny-AES-c"

riscv64-ruyisdk-linux-gnu-gcc aes.c test.c -O2 -o aes-official-test -lm
```

#### 检查生成的二进制文件

```bash
file aes-official-test
```

### 4. 运行测试

```bash
cd "$HOME/workspace/tiny-AES-c"
./aes-official-test; echo "exit code: $?"
```

正常情况下，终端会看到如下输出：

```text
Testing AES128

CBC encrypt: SUCCESS!
CBC decrypt: SUCCESS!
CTR encrypt: SUCCESS!
CTR decrypt: SUCCESS!
ECB decrypt: SUCCESS!
ECB encrypt: SUCCESS!
ECB encrypt verbose:

plain text:
6bc1bee22e409f96e93d7e117393172a
ae2d8a571e03ac9c9eb76fac45af8e51
30c81c46a35ce411e5fbc1191a0a52ef
f69f2445df4f9b17ad2b417be66c3710

key:
2b7e151628aed2a6abf7158809cf4f3c

ciphertext:
3ad77bb40d7a3660a89ecaf32466ef97
f5d3d58503b9699de785895a96fdbaaf
43b1cd7f598ece23881b00e3ed030688
7b0c785e27e8ad3f8223207104725dd4

exit code: 0
```
