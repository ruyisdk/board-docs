---
sys: fedora
sys_ver: "44"
sys_var: null

category: ai
last_update: 2026-12-01

model: Premier P550
profile: ResNet50 CPU
---

# RuyiSDK 人工智能示例

- 安装依赖包

  ```bash
  sudo dnf install -y \
    cmake make git curl file gdb tar xz
  ```

  > 如需使用代理，可在 `dnf` 后添加 `--setopt=proxy=http://<代理地址>:<端口>`，替换为开发板能够访问的代理地址和端口。

- 安装 ruyi 包管理器

  按照 [RuyiSDK 官方安装指南](https://ruyisdk.org/docs/Package-Manager/installation/) 安装 Ruyi 包管理器。

- 安装工具链

  ```bash
  ruyi update
  ruyi install gnu-ruyisdk
  ```

## HiFive Premier P550 ResNet50 CPU 验证

- #### 示例描述和硬件环境准备

  1. 示例功能：使用 RuyiGCC 编译 ncnn 和 ResNet50 C++ 程序，在 CPU 上完成静态图片分类，输出 Top-5 类别和推理耗时。
  2. 硬件环境：HiFive Premier P550、USB A-C 调试串口线、网线和 Ubuntu 主机。
  3. 软件环境：Fedora 44 Server，内核 `7.1.5-201.0.riscv64.omni.fc44.riscv64`，CMake `4.3.0`。
  4. 工具链：Ruyi 虚拟环境中的 `riscv64-ruyisdk-linux-gnu-gcc/g++`；编译参数为 `-march=rv64gc -mabi=lp64d`。

  本例使用 ncnn CPU 推理，不需要 ESWIN NPU 驱动。模型为 ResNet50 v1.5（FP32）。

- #### 连接到开发板

  使用 USB A-C 数据线连接 Ubuntu 主机与开发板调试串口，并使用配套供电设备给开发板上电。

  在 **Ubuntu 主机**执行：

  ```bash
  sudo picocom -b 115200 /dev/ttyUSB2
  ```

  若主机未安装 picocom，先执行 `sudo apt install -y picocom`。串口设备名以实际识别结果为准。

  按回车后登录：

  ```text
  login: fedora
  Password: linux
  ```

- #### 创建并激活 ruyi 虚拟环境

  ```bash
  mkdir -p ~/p550-resnet50/{app,models,images,labels,logs}
  cd ~/p550-resnet50
  export WORK="$PWD"
  set -o pipefail

  ruyi venv -t toolchain/gnu-ruyisdk manual ~/ruyi-resnet50-env
  . ~/ruyi-resnet50-env/bin/ruyi-activate
  ```

- #### 使用 Ruyi 工具链编译 ResNet50

  1. **准备源码、模型及测试图片**

     在 **Ubuntu 主机**安装下载和传输所需的工具：

     ```bash
     sudo apt install -y git wget curl openssh-client
     ```

     在 **Ubuntu 主机**获取本示例的应用源码。[`app/`](./app/) 目录包含分类程序 `resnet50_cpu.cpp` 和构建配置 `CMakeLists.txt`。将这两个文件复制到用于后续传输的工作目录：

     ```bash
     mkdir -p ~/p550-resnet50/{app,models,images,labels}
     cd ~/p550-resnet50

     git clone --depth 1 https://github.com/ruyisdk/board-docs.git
     cp board-docs/Premier_P550/resnet50-cpu/app/{resnet50_cpu.cpp,CMakeLists.txt} \
       app/
     ```

     在 **Ubuntu 主机**下载 ncnn 源码并记录版本：

     ```bash
     git clone --depth 1 https://github.com/Tencent/ncnn.git
     git -C ncnn rev-parse HEAD > ncnn-commit.txt
     tar -czf ncnn-source.tar.gz --exclude='ncnn/.git' ncnn
     ```

     下载 [Zenodo ResNet50 v1.5](https://zenodo.org/records/8073420) 模型：

     ```bash
     wget -O models/resnet50_v1.param \
       'https://zenodo.org/records/8073420/files/resnet50_v1.param?download=1'
     wget -O models/resnet50_v1.bin \
       'https://zenodo.org/records/8073420/files/resnet50_v1.bin?download=1'

     printf '%s\n' \
       'f9ba6c4d7f66348e6d24c06bfe3f4ae8  models/resnet50_v1.param' \
       '0360777ab2178a65a8f78c35a7d619e0  models/resnet50_v1.bin' \
       | md5sum -c -
     ```

     实际校验结果：

     ```text
     models/resnet50_v1.param: OK
     models/resnet50_v1.bin: OK
     ```

     下载测试图片、标签与图片解码头文件：

     ```bash
     curl -fL -o images/dog.jpg \
       https://raw.githubusercontent.com/pytorch/hub/master/images/dog.jpg
     curl -fL -o labels/imagenet_classes.txt \
       https://raw.githubusercontent.com/pytorch/hub/master/imagenet_classes.txt
     curl -fL -o stb_image.h \
       https://raw.githubusercontent.com/nothings/stb/master/stb_image.h
     ```

     将下载文件及本示例提供的 `app/` 源码复制到 P550，先将占位符替换为开发板的实际 IP：

     ```bash
     P550_IP="<P550开发板IP>"
     scp ncnn-source.tar.gz ncnn-commit.txt stb_image.h \
       "fedora@${P550_IP}:~/p550-resnet50/"
     scp models/resnet50_v1.* "fedora@${P550_IP}:~/p550-resnet50/models/"
     scp images/dog.jpg "fedora@${P550_IP}:~/p550-resnet50/images/"
     scp labels/imagenet_classes.txt "fedora@${P550_IP}:~/p550-resnet50/labels/"
     scp -r app/. "fedora@${P550_IP}:~/p550-resnet50/app/"
     ```

     在 **P550 Fedora** 解包：

     ```bash
     cd ~/p550-resnet50
     export WORK="$PWD"
     tar -xzf ncnn-source.tar.gz
     mv stb_image.h app/stb_image.h
     ```

  2. **验证 RuyiGCC**

     ```bash
     export CC="$(command -v riscv64-ruyisdk-linux-gnu-gcc)"
     export CXX="$(command -v riscv64-ruyisdk-linux-gnu-g++)"

     mkdir -p build-smoke
     printf '#include <iostream>\nint main(){std::cout << "RuyiGCC RISC-V smoke test OK\\n";}\n' > logs/hello.cpp
     "$CXX" -O2 -march=rv64gc -mabi=lp64d logs/hello.cpp -o build-smoke/hello
     ./build-smoke/hello
     ```

     实际输出：

     ```text
     RuyiGCC RISC-V smoke test OK
     ```

  3. **使用 RuyiGCC 编译并安装 ncnn**

     ```bash
     cd "$WORK"
     set -o pipefail

     cmake -S ncnn -B build-ncnn \
       -DCMAKE_BUILD_TYPE=Release \
       -DCMAKE_C_COMPILER="$CC" -DCMAKE_CXX_COMPILER="$CXX" \
       -DCMAKE_C_FLAGS='-march=rv64gc -mabi=lp64d' \
       -DCMAKE_CXX_FLAGS='-march=rv64gc -mabi=lp64d' \
       -DCMAKE_INSTALL_PREFIX="$WORK/ncnn-install" \
       -DNCNN_VULKAN=OFF -DNCNN_RVV=OFF -DNCNN_OPENMP=OFF \
       -DNCNN_SHARED_LIB=OFF -DNCNN_BUILD_TOOLS=OFF \
       -DNCNN_BUILD_BENCHMARK=OFF -DNCNN_BUILD_EXAMPLES=OFF \
       -DNCNN_BUILD_TESTS=OFF -DNCNN_STRING=ON -DNCNN_STDIO=ON \
       2>&1 | tee logs/configure-ncnn.log
     echo "Configure exit code: $?"
     ```

     配置退出码为 `0` 后编译并安装：

     ```bash
     cmake --build build-ncnn --parallel 2 2>&1 | tee logs/build-ncnn.log
     echo "Build exit code: $?"

     cmake --install build-ncnn 2>&1 | tee logs/install-ncnn.log
     echo "Install exit code: $?"
     ```

  4. **编译 ResNet50 应用**

     ```bash
     cmake -S app -B build-app \
       -DCMAKE_BUILD_TYPE=Release \
       -DCMAKE_C_COMPILER="$CC" -DCMAKE_CXX_COMPILER="$CXX" \
       -DCMAKE_CXX_FLAGS='-march=rv64gc -mabi=lp64d' \
       -DCMAKE_PREFIX_PATH="$WORK/ncnn-install" \
       2>&1 | tee logs/configure-app.log
     echo "Configure exit code: $?"

     cmake --build build-app --parallel 2 --verbose \
       2>&1 | tee logs/build-app.log
     echo "Build exit code: $?"

     file build-app/resnet50_cpu
     ldd build-app/resnet50_cpu
     ```

     实际生成 RISC-V 64 位 ELF，`ldd` 未发现缺失依赖库。

- #### 运行测试

  **GDB 调试运行**

  ```bash
  gdb -q -batch \
    -ex "set pagination off" \
    -ex "set debuginfod enabled off" \
    -ex "run" \
    -ex "thread apply all bt full" \
    --args ./build-app/resnet50_cpu \
      models/resnet50_v1.param \
      models/resnet50_v1.bin \
      images/dog.jpg \
      labels/imagenet_classes.txt \
    2>&1 | tee logs/gdb-run.log
  ```

  **实际输出：**

  ```text
  Input blob: in0, output blob: out0
  CPU inference time: 3436.269 ms
  Top-5 ImageNet predictions:
    1. [258] Samoyed  87.92%
    2. [259] Pomeranian  2.38%
    3. [104] wallaby  1.60%
    4. [270] white wolf  1.21%
    5. [261] keeshond  1.10%

  [Inferior 1 (process 5158) exited normally]
  ```

  Top-5 分类结果：

  | 排名 | ImageNet 类别 | 置信度 |
  | ---- | ------------- | -----: |
  | 1    | Samoyed       | 87.92% |
  | 2    | Pomeranian    |  2.38% |
  | 3    | wallaby       |  1.60% |
  | 4    | white wolf    |  1.21% |
  | 5    | keeshond      |  1.10% |

  Top-1 分类结果为 Samoyed（萨摩耶犬），置信度为 87.92%。

  单次 CPU 推理耗时为：

  ```text
  3436.269 ms
  ```

- #### 退出环境

  ```bash
  cd ~
  ruyi-deactivate
  ```
