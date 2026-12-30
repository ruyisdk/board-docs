---
sys: fedora
sys_ver: "44"
sys_var: null

category: compression
last_update: 2026-12-19

model: Premier P550
profile: Zstd

---

# RuyiSDK 数据压缩示例

- **安装依赖包**

  在开发板 Fedora 终端执行：

  ```bash
  sudo dnf install -y make glibc-devel curl tar gzip file gawk diffutils
  ```

- **安装 RuyiSDK**

  根据 [RuyiSDK 官方安装指南](https://ruyisdk.org/docs/Package-Manager/installation)，在开发板上完成 Ruyi 包管理器本身的安装部署。

- **安装工具链**

  ```bash
  ruyi update
  ruyi install gnu-ruyisdk
  ```

## HiFive Premier P550 Zstd 验证

- #### 示例描述和硬件环境准备

  1. 示例功能：用 RuyiGCC 编译上游 Zstd 命令行程序，验证压缩、归档完整性及解压结果。
  2. 硬件环境：HiFive Premier P550 开发板、供电设备、USB A-C 调试串口数据线及 Ubuntu 主机。
  3. 软件环境：Fedora 44 Server，内核 `7.1.5-201.0.riscv64.omni.fc44.riscv64`，开发板已联网，可访问 Fedora 软件源、GitHub 和 Ruyi 软件源。
  4. 测试使用的工具链环境：Ruyi `0.52.0`，`gnu-ruyisdk-0.20260625.0`，RuyiGCC `16.1.1 20260624`。
  5. 源码版本：Zstd `v1.5.7`。 [上游发布页](https://github.com/meta/zstd/releases/tag/v1.5.7)

- #### 连接到开发板

  用 USB A-C 数据线连接 Ubuntu 主机与开发板调试串口，给开发板上电。在 **Ubuntu 主机**执行：

  ```bash
  sudo picocom -b 115200 /dev/ttyUSB2
  ```

  根据实际情况替换串口设备名。缺少 Picocom 时可执行 `sudo apt install -y picocom`。打开串口后，使用板上的 Fedora **账号登录**。

- #### 创建并激活 ruyi 虚拟环境

  在 **P550** 执行：

  ```bash
  mkdir -p ~/p550-zstd/logs
  cd ~/p550-zstd
  set -o pipefail
  
  ruyi venv -t toolchain/gnu-ruyisdk manual ~/ruyi-zstd-env
  . ~/ruyi-zstd-env/bin/ruyi-activate
  riscv64-ruyisdk-linux-gnu-gcc --version | tee logs/compiler.log
  ```

  同名虚拟环境已存在时，直接激活即可。

- #### 使用 Ruyi 工具链编译 Zstd

  1. **获取上游源码**

     在 P550 工作目录下载固定版本的发布包：

     ```bash
     curl -fL -O https://github.com/meta/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz
     ```

     若 P550 无法访问 GitHub，在 Ubuntu 主机运行同一条下载命令，再用 SCP 或 U 盘把归档传到开发板的 `~/p550-zstd/`。使用 SCP 时，在保存归档的主机上执行：

     ```bash
     scp zstd-1.5.7.tar.gz 'fedora@<P550_IP>:p550-zstd/'
     ```

     将 `<P550_IP>` 替换为实际地址。回到 **P550**，核对上游发布的 SHA-256 后解包：

     ```bash
     printf '%s  %s\n' \
       eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3 \
       zstd-1.5.7.tar.gz | sha256sum -c - &&
       tar -xzf zstd-1.5.7.tar.gz
     ```

  2. **准备测试输入**

     ```bash
     awk 'BEGIN { for (i = 0; i < 4096; ++i) print "RuyiSDK Zstd on HiFive Premier P550" }' > input.txt
     ```

  3. **使用 RuyiGCC 编译**

     ```bash
     make -C zstd-1.5.7/programs -j4 zstd \
       CC=riscv64-ruyisdk-linux-gnu-gcc \
       CFLAGS='-O2 -march=rv64gc -mabi=lp64d' HAVE_ZLIB=0 HAVE_LZMA=0 HAVE_LZ4=0 \
       2>&1 | tee logs/build.log
     ```

     构建成功后检查程序架构：

     ```bash
     file zstd-1.5.7/programs/zstd
     ```

     **结果输出**

     ```text
     zstd-1.5.7/programs/zstd: ELF 64-bit LSB pie executable, UCB RISC-V, RVC, double-float ABI, version 1 (SYSV), dynamically linked, interpreter /lib/ld-linux-riscv64-lp64d.so.1, BuildID[sha1]=a58114f33acc2846d23ea1dde7024e1bad4239cb, for GNU/Linux 4.15.0, with debug_info, not stripped
     ```

- #### 运行示例并验证结果

  1. **运行测试程序**

     用本次构建的 CLI 压缩输入，执行 `-t` 检查归档，再解压并用 `cmp` 逐字节比较。

     ```bash
     zstd_cli=./zstd-1.5.7/programs/zstd
     (
       "$zstd_cli" --version &&
         "$zstd_cli" -q -f -3 input.txt -o input.txt.zst &&
         "$zstd_cli" -t input.txt.zst &&
         "$zstd_cli" -q -d -f input.txt.zst -o restored.txt &&
         cmp input.txt restored.txt &&
         wc -c input.txt input.txt.zst restored.txt &&
         printf 'Zstd round-trip: PASS\n'
     ) 2>&1 | tee logs/run.log
     ```

     验收要求命令退出码为 `0`，最后一行显示 `Zstd round-trip: PASS`。构建和运行日志分别保存在 `logs/build.log` 与 `logs/run.log`。

     **结果输出**

     ```text
     *** Zstandard CLI (64-bit) v1.5.7, by Yann Collet ***
     input.txt.zst       : 147456 bytes
     147456 input.txt
         73 input.txt.zst
     147456 restored.txt
     294985 total
     Zstd round-trip: PASS
     ```

  2. **退出 Ruyi 虚拟环境**

     ```bash
     cd ~
     ruyi-deactivate
     ```

  3. **关闭开发板**

     ```bash
     sudo poweroff
     ```
