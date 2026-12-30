---
sys: fedora
sys_ver: "44"
sys_var: null

category: ai
last_update: 2026-12-13

model: Premier P550
profile: BF16 GEMM 测试向量

---

# RuyiSDK 人工智能示例

- **安装依赖包**

  在开发板 Fedora 终端执行：

  ```bash
  sudo dnf install -y git python3 file glibc-devel
  ```

- **安装 RuyiSDK**

  根据 [RuyiSDK 官方安装指南](https://ruyisdk.org/docs/Package-Manager/installation)，在开发板上完成 Ruyi 包管理器本身的安装部署。

- **安装工具链**

  ```bash
  ruyi update
  ruyi install gnu-ruyisdk
  ```

## HiFive Premier P550 BF16 GEMM 测试向量验证

- #### 示例描述和硬件环境准备

1. 示例功能：用 RuyiGCC 编译 Linux 用户态标量程序，读取BF16 矩阵，以 FP32 累加，再用厂商原仓库的 `check.py` 校验结果。
2. 硬件环境：HiFive Premier P550 开发板、供电设备、USB A-C 调试串口数据线及 Ubuntu 主机。
3. 软件环境：Fedora 44 Server，内核 `7.1.5-201.0.riscv64.omni.fc44.riscv64`，开发板已联网，可访问 Fedora 软件源、GitHub 和 Ruyi 软件源。
4. 测试使用的工具链环境：Ruyi `0.52.0`，`gnu-ruyisdk-0.20260625.0`，RuyiGCC `16.1.1 20260624`。

- #### 连接到开发板

  使用 USB A-C 数据线连接 Ubuntu 主机与开发板调试串口，并使用配套供电设备给开发板上电。

  在 **Ubuntu 主机**执行：

  ```bash
  sudo picocom -b 115200 /dev/ttyUSB2
  ```

  若主机未安装 picocom，先执行 `sudo apt install -y picocom`。串口设备名以实际识别结果为准。

  按回车，用自己的 Fedora **账号登录**。如果仍使用镜像默认密码，先运行 `passwd` 修改密码，再联网。

- #### 创建并激活 ruyi 虚拟环境

  ```bash
  mkdir -p ~/p550-eswin-bf16/logs
  cd ~/p550-eswin-bf16
  set -o pipefail
  
  ruyi venv -t toolchain/gnu-ruyisdk manual ~/ruyi-eswin-bf16-env
  . ~/ruyi-eswin-bf16-env/bin/ruyi-activate
  ```

- #### 使用 Ruyi 工具链编译 BF16 GEMM

  1. **获取厂商源码**

     ```bash
     git clone https://github.com/eswincomputing/riscv-matrix-gemm-vectors.git vectors &&
       git -C vectors checkout --detach 17d449faddaedb6e7391e17d99806a1c53b82b42 &&
       git -C vectors rev-parse HEAD | tee logs/vectors-commit.log
     ```

     固定源码版本，以保持本教程使用的文件路径和接口一致。

  2. **创建标量验证程序**

     将一条 BF16 位模式左移 16 位后按 FP32 解释，可保留其数值。程序读取固定的 ESWIN 输入，用 `float` 完成乘法和累加，写出原始 FP32 二进制。

     ```bash
     cat > bf16_gemm.c <<'C_SOURCE'
     // SPDX-License-Identifier: Apache-2.0
     #include <errno.h>
     #include <float.h>
     #include <stdint.h>
     #include <stdio.h>
     #include <stdlib.h>
     #include <string.h>
     
     #if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
     #error This program expects a little-endian target.
     #endif
     
     _Static_assert(sizeof(float) == 4 && FLT_RADIX == 2 &&
                    FLT_MANT_DIG == 24 && FLT_MAX_EXP == 128,
                    "IEEE binary32 float is required");
     
     static size_t parse_size(const char *text)
     {
         char *end;
         errno = 0;
         unsigned long long value = strtoull(text, &end, 10);
         if (text[0] < '0' || text[0] > '9' || *end ||
             errno || value == 0 || value > SIZE_MAX) {
             fprintf(stderr, "Invalid positive size: %s\n", text);
             exit(EXIT_FAILURE);
         }
         return (size_t)value;
     }
     
     static uint16_t *read_matrix(const char *path, size_t rows, size_t stride_bytes)
     {
         if (rows > SIZE_MAX / stride_bytes) {
             fprintf(stderr, "%s: matrix size overflow\n", path);
             exit(EXIT_FAILURE);
         }
     
         size_t bytes = rows * stride_bytes;
         uint16_t *data = malloc(bytes);
         if (!data) {
             fputs("Cannot allocate input matrix\n", stderr);
             exit(EXIT_FAILURE);
         }
     
         FILE *file = fopen(path, "rb");
         if (!file) {
             perror(path);
             free(data);
             exit(EXIT_FAILURE);
         }
     
         int complete = fread(data, 1, bytes, file) == bytes &&
                        fgetc(file) == EOF && !ferror(file);
         if (fclose(file) != 0 || !complete) {
             fprintf(stderr, "%s: expected exactly %zu readable bytes\n", path, bytes);
             free(data);
             exit(EXIT_FAILURE);
         }
         return data;
     }
     
     static float from_bf16(uint16_t word)
     {
         uint32_t bits = (uint32_t)word << 16;
         float value;
         memcpy(&value, &bits, sizeof(value));
         return value;
     }
     
     int main(int argc, char **argv)
     {
         if (argc != 9) {
             fprintf(stderr, "Usage: %s M N K A_stride_bytes B_stride_bytes A B C\n",
                     argv[0]);
             return EXIT_FAILURE;
         }
     
         size_t m = parse_size(argv[1]);
         size_t n = parse_size(argv[2]);
         size_t k = parse_size(argv[3]);
         size_t a_bytes = parse_size(argv[4]);
         size_t b_bytes = parse_size(argv[5]);
         size_t a_stride = a_bytes / sizeof(uint16_t);
         size_t b_stride = b_bytes / sizeof(uint16_t);
     
         if (a_bytes % sizeof(uint16_t) || b_bytes % sizeof(uint16_t) ||
             a_stride < k || b_stride < k || n > SIZE_MAX / sizeof(float)) {
             fputs("Invalid row stride or output width\n", stderr);
             return EXIT_FAILURE;
         }
     
         uint16_t *a = read_matrix(argv[6], m, a_bytes);
         uint16_t *b = read_matrix(argv[7], n, b_bytes);
         float *row = malloc(n * sizeof(*row));
         FILE *out = NULL;
         int status = EXIT_FAILURE;
     
         if (!row) {
             fputs("Cannot allocate output row\n", stderr);
             goto done;
         }
         out = fopen(argv[8], "wb");
         if (!out) {
             perror(argv[8]);
             goto done;
         }
     
         for (size_t i = 0; i < m; ++i) {
             const uint16_t *arow = a + i * a_stride;
             for (size_t j = 0; j < n; ++j) {
                 const uint16_t *brow = b + j * b_stride;
                 float sum = 0.0f;
                 for (size_t l = 0; l < k; ++l)
                     sum += from_bf16(arow[l]) * from_bf16(brow[l]);
                 row[j] = sum;
             }
             if (fwrite(row, sizeof(*row), n, out) != n) {
                 perror(argv[8]);
                 goto done;
             }
         }
         status = EXIT_SUCCESS;
     
     done:
         if (out && fclose(out) != 0) {
             perror(argv[8]);
             status = EXIT_FAILURE;
         }
         free(row);
         free(b);
         free(a);
         return status;
     }
     C_SOURCE
     ```

  3. **使用 RuyiGCC 编译**

     ```bash
     riscv64-ruyisdk-linux-gnu-gcc \
       -std=c11 -O2 -Wall -Wextra -Werror \
       -march=rv64gc -mabi=lp64d \
       -fno-fast-math -ffp-contract=off \
       bf16_gemm.c -o bf16_gemm 2>&1 | tee logs/build.log
     ```

     确认编译退出码为 0，再检查 ELF。

     ```
     file ./bf16_gemm
     ```

- #### 运行示例并验证结果

  1. **创建并运行测试脚本**
     下面的 Python 脚本从厂商 `meta.json` 读取尺寸和步幅，调用板上的 C 程序，然后运行厂商 `check.py`。传入编号时只跑指定用例，省略编号时跑全部用例。

     ```bash
     cat > run_cases.py <<'PY_SOURCE'
     import json
     from pathlib import Path
     import subprocess
     import sys
     
     root = Path(__file__).resolve().parent
     vendor = root / "vectors"
     output = root / "output"
     output.mkdir(exist_ok=True)
     
     cases = {}
     for meta_path in sorted((vendor / "cases").glob("*/meta.json")):
         metadata = json.loads(meta_path.read_text(encoding="utf-8"))
         cases[metadata["id"]] = (meta_path.parent, metadata)
     
     selected = sys.argv[1:] or sorted(cases)
     if not selected or any(case_id not in cases for case_id in selected):
         sys.exit("Invalid case selection or missing ESWIN case metadata")
     
     for case_id in selected:
         case, meta = cases[case_id]
         m, n, k = (meta["shape"][key] for key in ("M", "N", "K"))
         stride = meta["stride_bytes"]
         if stride["C"] != 4 * n:
             sys.exit(f"{case.name}: expected a packed FP32 output")
         dump = output / f"{case.name}.bin"
     
         print(f"\n=== {case.name}  M={m} N={n} K={k} ===", flush=True)
         subprocess.run(
             [str(root / "bf16_gemm"), str(m), str(n), str(k),
              str(stride["A"]), str(stride["B"]),
              str(case / "a.bin"), str(case / "b.bin"), str(dump)],
             check=True,
         )
         if dump.stat().st_size != 4 * m * n:
             sys.exit(f"{case.name}: unexpected output size")
         subprocess.run([sys.executable, str(vendor / "check.py"), case_id, str(dump)], check=True)
     
     print(f"\nSelected cases passed: {len(selected)}/{len(selected)}")
     PY_SOURCE
     ```

     **运行测试**：

     ```bash
     python3 run_cases.py 2>&1 | tee logs/all-cases.log
     ```

     **输出结果**：

     ```text
     «Ruyi ruyi-eswin-bf16-env» [fedora@localhost p550-eswin-bf16]$ set -o pipefail
     python3 run_cases.py 2>&1 | tee logs/all-cases.log
     
     === 001_full_tile  M=128 N=128 K=32 ===
     case        001 full_tile  (Full tile)
     shape       M=128 N=128 K=32, 1 instruction(s)
     criterion   error-bound
                 |C_hat - C*| <= gamma(G) * sum|a*b|   G = 32, u = 2^-24, gamma = 1.907e-06
     worst       4.121e-02 of the bound   (these errors would still pass with G as small as 2; this is not the implementation's rounding count)
     for info    14239/16384 elements equal the correctly rounded exact sum; the largest distance from it is 1024 ULP
                 cancellation ratio sum|a*b| / |C*|: median 5.58, max 99548.4 - ULP counts are not a usable criterion here
     
     >>> PASS
     
     === 002_m1_gemv  M=1 N=128 K=1024 ===
     case        002 m1_gemv  (M = 1 (matrix-vector))
     shape       M=1 N=128 K=1024, 32 instruction(s)
     criterion   error-bound
                 |C_hat - C*| <= gamma(G) * sum|a*b|   G = 1024, u = 2^-24, gamma = 6.104e-05
     worst       7.277e-04 of the bound   (these errors would still pass with G as small as 1; this is not the implementation's rounding count)
     for info    15/128 elements equal the correctly rounded exact sum; the largest distance from it is 170 ULP
                 cancellation ratio sum|a*b| / |C*|: median 33.761, max 2979.8 - ULP counts are not a usable criterion here
     
     >>> PASS
     
     === 003_partial_m  M=7 N=128 K=32 ===
     case        003 partial_m  (Partial M)
     shape       M=7 N=128 K=32, 1 instruction(s)
     criterion   error-bound
                 |C_hat - C*| <= gamma(G) * sum|a*b|   G = 32, u = 2^-24, gamma = 1.907e-06
     worst       3.255e-02 of the bound   (these errors would still pass with G as small as 2; this is not the implementation's rounding count)
     for info    726/896 elements equal the correctly rounded exact sum; the largest distance from it is 32 ULP
                 cancellation ratio sum|a*b| / |C*|: median 5.242, max 1856.4 - ULP counts are not a usable criterion here
     
     >>> PASS
     
     === 004_k_multiblock  M=128 N=128 K=256 ===
     case        004 k_multiblock  (Multi-instruction accumulation)
     shape       M=128 N=128 K=256, 8 instruction(s)
     criterion   error-bound
                 |C_hat - C*| <= gamma(G) * sum|a*b|   G = 256, u = 2^-24, gamma = 1.526e-05
     worst       5.340e-03 of the bound   (these errors would still pass with G as small as 2; this is not the implementation's rounding count)
     for info    5217/16384 elements equal the correctly rounded exact sum; the largest distance from it is 33152 ULP
                 cancellation ratio sum|a*b| / |C*|: median 16.061, max 1024598.1 - ULP counts are not a usable criterion here
     
     >>> PASS
     
     === 005_partial_n  M=128 N=13 K=32 ===
     case        005 partial_n  (Partial N)
     shape       M=128 N=13 K=32, 1 instruction(s)
     criterion   error-bound
                 |C_hat - C*| <= gamma(G) * sum|a*b|   G = 32, u = 2^-24, gamma = 1.907e-06
     worst       4.044e-02 of the bound   (these errors would still pass with G as small as 2; this is not the implementation's rounding count)
     for info    1452/1664 elements equal the correctly rounded exact sum; the largest distance from it is 64 ULP
                 cancellation ratio sum|a*b| / |C*|: median 5.737, max 2088.4 - ULP counts are not a usable criterion here
     
     >>> PASS
     
     === 006_partial_k  M=128 N=128 K=17 ===
     case        006 partial_k  (Partial K)
     shape       M=128 N=128 K=17, 1 instruction(s)
     criterion   error-bound
                 |C_hat - C*| <= gamma(G) * sum|a*b|   G = 17, u = 2^-24, gamma = 1.013e-06
     worst       8.288e-02 of the bound   (these errors would still pass with G as small as 2; this is not the implementation's rounding count)
     for info    15361/16384 elements equal the correctly rounded exact sum; the largest distance from it is 256 ULP
                 cancellation ratio sum|a*b| / |C*|: median 3.863, max 87011.6 - ULP counts are not a usable criterion here
     
     >>> PASS
     
     === 007_stride_gap  M=128 N=128 K=32 ===
     case        007 stride_gap  (Row stride larger than the row)
     shape       M=128 N=128 K=32, 1 instruction(s)
     criterion   error-bound
                 |C_hat - C*| <= gamma(G) * sum|a*b|   G = 32, u = 2^-24, gamma = 1.907e-06
     worst       4.385e-02 of the bound   (these errors would still pass with G as small as 2; this is not the implementation's rounding count)
     for info    13794/16384 elements equal the correctly rounded exact sum; the largest distance from it is 1536 ULP
                 cancellation ratio sum|a*b| / |C*|: median 5.556, max 20819.4 - ULP counts are not a usable criterion here
     
     >>> PASS
     
     === 008_outlier_activations  M=128 N=128 K=1024 ===
     case        008 outlier_activations  (Outliers and cancellation)
     shape       M=128 N=128 K=1024, 32 instruction(s)
     criterion   error-bound
                 |C_hat - C*| <= gamma(G) * sum|a*b|   G = 1024, u = 2^-24, gamma = 6.104e-05
     worst       2.981e-02 of the bound   (these errors would still pass with G as small as 31; this is not the implementation's rounding count)
     for info    850/16384 elements equal the correctly rounded exact sum; the largest distance from it is 64157 ULP
                 cancellation ratio sum|a*b| / |C*|: median 7.164, max 145720.6 - ULP counts are not a usable criterion here
     
     >>> PASS
     
     === 009_exact_integer  M=128 N=128 K=1024 ===
     case        009 exact_integer  (Integer data, exact in any order)
     shape       M=128 N=128 K=1024, 32 instruction(s)
     criterion   bit-exact
     
     >>> PASS
     
     === 010_single_rounding  M=128 N=128 K=64 ===
     case        010 single_rounding  (One rounding per output)
     shape       M=128 N=128 K=64, 2 instruction(s)
     criterion   bit-exact
     
     >>> PASS
     
     Selected cases passed: 10/10
     «Ruyi ruyi-eswin-bf16-env» [fedora@localhost p550-eswin-bf16]$
     ```

     **实机验收通过。**全套测试 10/10。`001`–`008` 满足 ESWIN 的误差界，`009` 和 `010` 的 FP32 输出逐位一致。

  2. **退出 Ruyi 虚拟环境**

     ```bash
     cd
     ruyi-deactivate
     ```

  3. **关闭开发板**

     ```bash
     sudo poweroff
     ```
