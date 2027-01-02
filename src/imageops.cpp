// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#include "imageops.h"

#include "base/file.h"
#include "ui/bitmap.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"

#include <algorithm>
#include <vector>

using cutefish::ui::Bitmap;

namespace cameraapp {

static inline uint8_t clampByte(int v)
{
    return uint8_t(v < 0 ? 0 : (v > 255 ? 255 : v));
}

static inline uint32_t argb(uint8_t r, uint8_t g, uint8_t b)
{
    return 0xFF000000u | (uint32_t(r) << 16) | (uint32_t(g) << 8) | uint32_t(b);
}

Bitmap bitmapFromYuv(const uint8_t* data, size_t size, int stride, int width, int height, uint32_t fourcc)
{
    if (!data || width <= 0 || height <= 0)
        return {};
    const size_t rowBytes = size_t(stride > 0 ? stride : width * 2);
    if (size < rowBytes * size_t(height))
        return {};

    Bitmap bitmap(width, height, Bitmap::Format::Argb32Premultiplied);
    if (bitmap.isNull())
        return {};

    for (int y = 0; y < height; ++y) {
        const uint8_t* row = data + size_t(y) * rowBytes;
        uint32_t* out = reinterpret_cast<uint32_t*>(bitmap.scanLine(y));
        for (int x = 0; x < width; x += 2) {
            const int i = (x / 2) * 4;
            if (size_t(i) + 3 >= rowBytes)
                break;
            int y0 = 0, y1 = 0, u = 0, v = 0;
            if (fourcc == 0x56595559u) { // 'YUYV'
                y0 = row[i];
                u = row[i + 1];
                y1 = row[i + 2];
                v = row[i + 3];
            } else if (fourcc == 0x59565955u) { // 'UYVY'
                u = row[i];
                y0 = row[i + 1];
                v = row[i + 2];
                y1 = row[i + 3];
            } else if (fourcc == 0x55595659u) { // 'YVYU'
                y0 = row[i];
                v = row[i + 1];
                y1 = row[i + 2];
                u = row[i + 3];
            } else {
                return {};
            }

            const int d = u - 128;
            const int e = v - 128;
            const auto convert = [d, e](int luma) {
                const int c = luma - 16;
                return argb(clampByte((298 * c + 409 * e + 128) >> 8), clampByte((298 * c - 100 * d - 208 * e + 128) >> 8),
                            clampByte((298 * c + 516 * d + 128) >> 8));
            };
            out[x] = convert(y0);
            if (x + 1 < width)
                out[x + 1] = convert(y1);
        }
    }
    return bitmap;
}

static void appendToVector(void* context, void* data, int size)
{
    if (size > 0)
        static_cast<std::string*>(context)->append(static_cast<const char*>(data), size_t(size));
}

std::string encodeJpeg(const Bitmap& bitmap, int quality)
{
    if (bitmap.isNull())
        return {};
    const int width = bitmap.width();
    const int height = bitmap.height();
    std::vector<uint8_t> rgb(size_t(width) * size_t(height) * 3);
    for (int y = 0; y < height; ++y) {
        const uint8_t* line = bitmap.constScanLine(y);
        uint8_t* out = rgb.data() + size_t(y) * size_t(width) * 3;
        for (int x = 0; x < width; ++x) {
            out[x * 3 + 0] = line[x * 4 + 2];
            out[x * 3 + 1] = line[x * 4 + 1];
            out[x * 3 + 2] = line[x * 4 + 0];
        }
    }
    std::string jpeg;
    quality = std::clamp(quality, 1, 100);
    if (!stbi_write_jpg_to_func(appendToVector, &jpeg, width, height, 3, rgb.data(), quality))
        return {};
    return jpeg;
}

std::string encodeJpegFromBitmap(const Bitmap& bitmap, int quality)
{
    return encodeJpeg(bitmap, quality);
}

bool writeFile(const std::string& path, std::string_view bytes)
{
    return cutefish::base::file::writeAtomically(path, bytes);
}

bool isJpeg(std::string_view bytes)
{
    return bytes.size() > 4 && uint8_t(bytes[0]) == 0xFF && uint8_t(bytes[1]) == 0xD8;
}

std::string_view trimJpeg(std::string_view bytes)
{
    if (!isJpeg(bytes))
        return {};
    for (size_t i = bytes.size(); i >= 2; --i) {
        if (uint8_t(bytes[i - 2]) == 0xFF && uint8_t(bytes[i - 1]) == 0xD9)
            return bytes.substr(0, i);
    }
    return {};
}

void mirrorHorizontally(Bitmap& bitmap)
{
    if (bitmap.isNull())
        return;
    const int width = bitmap.width();
    for (int y = 0; y < bitmap.height(); ++y) {
        uint32_t* row = reinterpret_cast<uint32_t*>(bitmap.scanLine(y));
        std::reverse(row, row + width);
    }
}

std::string fourccName(uint32_t fourcc)
{
    std::string name(4, ' ');
    for (int i = 0; i < 4; ++i)
        name[size_t(i)] = char((fourcc >> (8 * i)) & 0xFF);
    return name;
}

} // namespace cameraapp
