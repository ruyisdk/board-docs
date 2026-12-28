// ResNet50 CPU image classification on riscv64 using ncnn
// Model: https://zenodo.org/records/8073420 (ResNet50 v1.5 NCNN)
// Image decoder: stb_image.h (https://github.com/nothings/stb)
#include "net.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#include "stb_image.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

// Bilinear resize, maintaining aspect ratio in the caller.
static std::vector<unsigned char> resize_rgb(const unsigned char* src,
                                             int sw, int sh, int dw, int dh)
{
    std::vector<unsigned char> dst(static_cast<size_t>(dw) * dh * 3);
    for (int y = 0; y < dh; ++y) {
        const double sy = (y + 0.5) * static_cast<double>(sh) / dh - 0.5;
        const int y0 = std::max(0, std::min(sh - 1, static_cast<int>(std::floor(sy))));
        const int y1 = std::min(y0 + 1, sh - 1);
        const double wy = std::max(0.0, std::min(1.0, sy - std::floor(sy)));
        for (int x = 0; x < dw; ++x) {
            const double sx = (x + 0.5) * static_cast<double>(sw) / dw - 0.5;
            const int x0 = std::max(0, std::min(sw - 1, static_cast<int>(std::floor(sx))));
            const int x1 = std::min(x0 + 1, sw - 1);
            const double wx = std::max(0.0, std::min(1.0, sx - std::floor(sx)));
            for (int c = 0; c < 3; ++c) {
                const double a = src[(static_cast<size_t>(y0) * sw + x0) * 3 + c];
                const double b = src[(static_cast<size_t>(y0) * sw + x1) * 3 + c];
                const double e = src[(static_cast<size_t>(y1) * sw + x0) * 3 + c];
                const double f = src[(static_cast<size_t>(y1) * sw + x1) * 3 + c];
                const double v = (1 - wy) * ((1 - wx) * a + wx * b) +
                                 wy * ((1 - wx) * e + wx * f);
                dst[(static_cast<size_t>(y) * dw + x) * 3 + c] =
                    static_cast<unsigned char>(std::max(0.0, std::min(255.0, std::round(v))));
            }
        }
    }
    return dst;
}

int main(int argc, char** argv)
{
    if (argc != 5) {
        std::cerr << "Usage: " << argv[0]
                  << " model.param model.bin image.jpg imagenet_classes.txt\n";
        return 2;
    }

    try {
        const std::string param_path = argv[1];
        const std::string bin_path = argv[2];
        const std::string image_path = argv[3];
        const std::string label_path = argv[4];

        std::ifstream lf(label_path.c_str());
        if (!lf) throw std::runtime_error("Cannot open ImageNet labels");
        std::vector<std::string> labels;
        std::string label;
        while (std::getline(lf, label)) {
            if (!label.empty() && label.back() == '\r') label.pop_back();
            labels.push_back(label);
        }
        if (labels.size() != 1000) throw std::runtime_error("Expected 1000 ImageNet labels");

        int w = 0, h = 0, channels = 0;
        unsigned char* image = stbi_load(image_path.c_str(), &w, &h, &channels, 3);
        if (!image) throw std::runtime_error("Cannot decode image: " + image_path);
        if (w <= 0 || h <= 0) {
            stbi_image_free(image);
            throw std::runtime_error("Invalid image dimensions");
        }

        // TorchVision ResNet50 v1.5: resize shorter side to 256,
        // center crop 224x224, ImageNet RGB mean/std normalization.
        const double scale = 256.0 / std::min(w, h);
        const int rw = std::max(256, static_cast<int>(std::round(w * scale)));
        const int rh = std::max(256, static_cast<int>(std::round(h * scale)));
        std::vector<unsigned char> resized = resize_rgb(image, w, h, rw, rh);
        stbi_image_free(image);

        std::vector<unsigned char> cropped(224 * 224 * 3);
        const int left = (rw - 224) / 2;
        const int top = (rh - 224) / 2;
        for (int y = 0; y < 224; ++y) {
            std::copy_n(&resized[(static_cast<size_t>(top + y) * rw + left) * 3],
                        224 * 3, &cropped[static_cast<size_t>(y) * 224 * 3]);
        }

        ncnn::Mat input = ncnn::Mat::from_pixels(
            cropped.data(), ncnn::Mat::PIXEL_RGB, 224, 224);
        if (input.empty()) throw std::runtime_error("Failed to build input tensor");
        const float mean_vals[3] = {123.675f, 116.28f, 103.53f};
        const float norm_vals[3] = {1.f / 58.395f, 1.f / 57.12f, 1.f / 57.375f};
        input.substract_mean_normalize(mean_vals, norm_vals);

        ncnn::Net net;
        net.opt.use_vulkan_compute = false;
        net.opt.num_threads = 4;
        if (net.load_param(param_path.c_str()) != 0)
            throw std::runtime_error("Failed to load param");
        if (net.load_model(bin_path.c_str()) != 0)
            throw std::runtime_error("Failed to load weights");

        const auto& input_names = net.input_names();
        const auto& output_names = net.output_names();
        if (input_names.size() != 1 || output_names.size() != 1) {
            std::cerr << "Model input count=" << input_names.size()
                      << " output count=" << output_names.size() << '\n';
            throw std::runtime_error("This example requires one input and one output");
        }
        std::cout << "Input blob: " << input_names.front()
                  << ", output blob: " << output_names.front() << '\n';
        ncnn::Extractor ex = net.create_extractor();
        if (ex.input(input_names.front(), input) != 0)
            throw std::runtime_error("Failed to set model input");

        ncnn::Mat output;
        const auto t0 = std::chrono::steady_clock::now();
        if (ex.extract(output_names.front(), output) != 0)
            throw std::runtime_error("CPU inference failed");
        const auto t1 = std::chrono::steady_clock::now();
        if (output.empty() || output.total() != 1000)
            throw std::runtime_error("Expected 1000 model output values");

        ncnn::Mat flat = output.reshape(1000);
        if (flat.empty()) throw std::runtime_error("Failed to flatten model output");
        std::vector<double> values(1000);
        const float* pred = static_cast<const float*>(flat.data);
        double sum = 0;
        bool is_prob = true;
        for (size_t i = 0; i < values.size(); ++i) {
            values[i] = pred[i];
            if (!std::isfinite(values[i]))
                throw std::runtime_error("Non-finite model output");
            if (values[i] < 0.0 || values[i] > 1.0) is_prob = false;
            sum += values[i];
        }

        // Some model exports already include softmax; others output logits.
        // Avoid applying softmax twice.
        if (!is_prob || std::abs(sum - 1.0) > 0.01) {
            const double m = *std::max_element(values.begin(), values.end());
            double denom = 0;
            for (double& v : values) { v = std::exp(v - m); denom += v; }
            for (double& v : values) v /= denom;
        }

        std::vector<int> ids(1000);
        for (int i = 0; i < 1000; ++i) ids[i] = i;
        std::partial_sort(ids.begin(), ids.begin() + 5, ids.end(),
                          [&](int a, int b) { return values[a] > values[b]; });
        const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        std::cout << "CPU inference time: " << std::fixed << std::setprecision(3)
                  << ms << " ms\n";
        std::cout << "Top-5 ImageNet predictions:\n";
        for (int k = 0; k < 5; ++k) {
            const int id = ids[k];
            std::cout << "  " << k + 1 << ". [" << id << "] " << labels[id]
                      << "  " << std::setprecision(2) << values[id] * 100 << "%\n";
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "ERROR: " << e.what() << '\n';
        return 1;
    }
}
