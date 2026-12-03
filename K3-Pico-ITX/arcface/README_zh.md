---
sys: Bianbu
sys_ver: "4.0.7"
sys_var: null

category: ai
last_update: 2026-12-04

model: SpacemiT K3 Pico-ITX
profile: ArcFace
---

# RuyiSDK 人脸相似度示例

- **安装依赖包**

  在 K3 开发板终端执行。

  ```bash
  sudo apt update && sudo apt install -y \
    wget curl ca-certificates tar zstd xz-utils cmake \
    build-essential pkg-config file binutils \
    opencv-spacemit spacemit-onnxruntime \
    libyaml-cpp-dev eigen-spacemit openblas-spacemit
  ```

- **安装 RuyiSDK**

  已安装 ruyi 时可跳过。其他安装方式见 [RuyiSDK 官方安装指南](https://ruyisdk.org/docs/Package-Manager/installation/)。

  ```bash
  wget https://mirror.iscas.ac.cn/ruyisdk/ruyi/stable/latest/ruyi.riscv64
  chmod +x ./ruyi.riscv64
  sudo cp -v ./ruyi.riscv64 /usr/local/bin/ruyi
  ```

- **安装工具链**

  ```bash
  ruyi update
  ruyi install gnu-ruyisdk
  ```

## SpacemiT K3 Pico-ITX ArcFace 验证

- #### 示例描述和硬件环境准备

  1. 使用 Ruyi GCC 编译厂商 Vision 组件和 ArcFace C++ 示例，链接 Bianbu 提供的 OpenCV、ONNX Runtime、SpacemiT EP 等运行库。
  2. 对两张人脸图片提取特征并计算相似度，在终端输出相似度和身份判断。默认阈值为 `0.6`，相似度大于或等于该值时判断为同一人。
  3. 开发板为 SpacemiT K3 Pico-ITX，运行 Bianbu 4.0.7（riscv64）。使用厂商测试图片和单线程 SpaceMIT EP 配置。[厂商 ArcFace 示例](https://github.com/spacemit-com/model-zoo-vision/blob/0abf3ce27d7adb075fb45ec599cdb69eff3c1105/examples/arcface/README.md)

- #### 创建并激活 ruyi 虚拟环境

  ```bash
  mkdir -p ~/k3-arcface/logs
  cd ~/k3-arcface
  set -o pipefail

  ruyi venv -t gnu-ruyisdk manual arcface-env &&
    source arcface-env/bin/ruyi-activate &&
    riscv64-ruyisdk-linux-gnu-g++ --version
  ```

- #### 使用 Ruyi 工具链编译 ArcFace

  1. **下载厂商源码**

     在开发板下载固定提交的源码包。

     ```bash
     cd ~/k3-arcface
     vision_commit=0abf3ce27d7adb075fb45ec599cdb69eff3c1105

     curl -fL --connect-timeout 15 --max-time 300 \
       --retry 3 --retry-delay 2 \
       -o model-zoo-vision.tar.gz \
       "https://codeload.github.com/spacemit-com/model-zoo-vision/tar.gz/$vision_commit"
     ```

     如果板端下载遇到 TLS 错误，在另开的 Windows PowerShell 下载并传输。将 `K3_USER@K3_IP` 替换为开发板的 SSH 登录信息。

     ```powershell
     curl.exe --http1.1 -fL --connect-timeout 15 --max-time 300 --retry 3 --retry-delay 2 -o model-zoo-vision.tar.gz "https://codeload.github.com/spacemit-com/model-zoo-vision/tar.gz/0abf3ce27d7adb075fb45ec599cdb69eff3c1105"
     scp model-zoo-vision.tar.gz K3_USER@K3_IP:~/k3-arcface/
     ```

     回到开发板解压。

     ```bash
     cd ~/k3-arcface
     mkdir -p model-zoo-vision
     tar -xzf model-zoo-vision.tar.gz -C model-zoo-vision --strip-components=1
     cd model-zoo-vision
     ```

  2. **下载模型和测试图片**

     ```bash
     arc_model_dir="$HOME/.cache/models/vision/arcface"
     arc_image_dir="$HOME/.cache/assets/image"
     mkdir -p "$arc_model_dir" "$arc_image_dir"

     curl -fL --connect-timeout 15 --max-time 180 \
       --retry 3 --retry-delay 2 \
       -o "$arc_model_dir/arcface_mobilefacenet_cut.q.onnx.part" \
       https://archive.spacemit.com/spacemit-ai/model_zoo/vision/arcface/arcface_mobilefacenet_cut.q.onnx &&
       mv "$arc_model_dir/arcface_mobilefacenet_cut.q.onnx.part" \
         "$arc_model_dir/arcface_mobilefacenet_cut.q.onnx"

     curl -fL --connect-timeout 15 --max-time 120 \
       --retry 3 --retry-delay 2 \
       -o "$arc_image_dir/003_face0.png.part" \
       https://archive.spacemit.com/spacemit-ai/model_zoo/assets/image/003_face0.png &&
       mv "$arc_image_dir/003_face0.png.part" "$arc_image_dir/003_face0.png"

     curl -fL --connect-timeout 15 --max-time 120 \
       --retry 3 --retry-delay 2 \
       -o "$arc_image_dir/004_face1.png.part" \
       https://archive.spacemit.com/spacemit-ai/model_zoo/assets/image/004_face1.png &&
       mv "$arc_image_dir/004_face1.png.part" "$arc_image_dir/004_face1.png"
     ```

  3. **使用 Ruyi GCC 配置和编译**

     在源码根目录查询 OpenCV 配置路径。

     ```bash
     cd ~/k3-arcface/model-zoo-vision

     arc_opencv_config=$(
       dpkg -L opencv-spacemit |
         sed -n '/\/OpenCVConfig.cmake$/p' |
         head -n 1
     )

     if [ -n "$arc_opencv_config" ] && [ -r "$arc_opencv_config" ]; then
       arc_opencv_dir=$(dirname "$arc_opencv_config")
       printf 'OpenCV_DIR=%s\n' "$arc_opencv_dir"
     else
       echo "OpenCVConfig.cmake not found"
     fi
     ```

     确认打印了有效的 `OpenCV_DIR` 后配置。

     ```bash
     k3_lib_flags='-L/usr/lib/riscv64-linux-gnu -L/usr/lib'
     k3_link_dirs='/usr/lib/riscv64-linux-gnu:/usr/lib:/opt/opencv-spacemit/lib:/opt/openblas-spacemit/lib'

     cmake -S . -B build-ruyi-gcc \
       -DCMAKE_BUILD_TYPE=Release \
       -DCMAKE_CXX_COMPILER="$(command -v riscv64-ruyisdk-linux-gnu-g++)" \
       -DOpenCV_DIR="$arc_opencv_dir" \
       -Dyaml-cpp_DIR=/usr/lib/riscv64-linux-gnu/cmake/yaml-cpp \
       -DCMAKE_CXX_FLAGS='-idirafter /usr/include/riscv64-linux-gnu -idirafter /usr/include' \
       -DCMAKE_SHARED_LINKER_FLAGS="$k3_lib_flags -Wl,-rpath-link,$k3_link_dirs" \
       -DCMAKE_EXE_LINKER_FLAGS="$k3_lib_flags -Wl,-rpath-link,$k3_link_dirs" \
       -DBUILD_EXAMPLES=ON \
       -DBUILD_TESTS=OFF \
       -DBUILD_PYTHON_BINDINGS=OFF \
       -DBUILD_PYTHON_WHEEL=OFF \
       -DVISION_WITH_MPP=OFF \
       -DVISION_WITH_OPENCL=OFF \
       -DVISION_WITH_V2D=OFF \
       2>&1 | tee ../logs/configure.log
     echo "Configure exit code: $?"
     ```

     确认出现 `Configuring done`、`Generating done` 和 `Configure exit code: 0` 后编译。

     ```bash
     cmake --build build-ruyi-gcc --target arcface --parallel 4 \
       2>&1 | tee ../logs/build.log
     echo "Build exit code: $?"
     ```

     看到 `Build exit code: 0` 后检查程序架构和动态库。

     ```bash
     export LD_LIBRARY_PATH="$PWD/build-ruyi-gcc:/opt/opencv-spacemit/lib:/opt/openblas-spacemit/lib:/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

     file build-ruyi-gcc/examples/arcface
     ldd build-ruyi-gcc/examples/arcface
     ldd build-ruyi-gcc/libvision.so
     ```

     程序应为 64 位 RISC-V ELF，动态库检查应无 `not found`。

- #### 运行测试

  1. **生成单线程 SpaceMIT EP 配置**

     ```bash
     cd ~/k3-arcface/model-zoo-vision

     sed -E 's/^([[:space:]]*num_threads:).*/\1 1/' \
       examples/arcface/config/arcface.yaml \
       > build-ruyi-gcc/arcface-ep1.yaml
     ```

  2. **比较厂商默认的两张人脸图片**

     ```bash
     ./build-ruyi-gcc/examples/arcface \
       build-ruyi-gcc/arcface-ep1.yaml \
       2>&1 | tee ../logs/run-default.log
     echo "Run exit code: $?"
     ```

     **输出结果**

     ```text
     SpaceMIT EP threads: 1
     SpaceMIT EP initialized: /home/old_king/.cache/models/vision/arcface/arcface_mobilefacenet_cut.q.onnx
     相似度: 0.4319
     判断: 非同一人
     Run exit code: 0
     ```

     默认读取 `~/.cache/assets/image/003_face0.png` 和 `004_face1.png`，实测相似度低于阈值 `0.6`。

  3. **比较同一张人脸图片**

     ```bash
     ./build-ruyi-gcc/examples/arcface \
       build-ruyi-gcc/arcface-ep1.yaml \
       --image1 "$HOME/.cache/assets/image/003_face0.png" \
       --image2 "$HOME/.cache/assets/image/003_face0.png" \
       --threshold 0.6 \
       2>&1 | tee ../logs/run-same-image.log
     echo "Run exit code: $?"
     ```

     **输出结果**

     ```text
     SpaceMIT EP threads: 1
     SpaceMIT EP initialized: /home/old_king/.cache/models/vision/arcface/arcface_mobilefacenet_cut.q.onnx
     相似度: 1.0000
     判断: 同一人
     Run exit code: 0
     ```

- #### 退出环境

  ```bash
  cd ~
  ruyi-deactivate
  ```
