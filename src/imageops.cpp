// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#include "imageops.h"

#include "base/file.h"
#include "ui/bitmap.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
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

// ---------------------------------------------------------------------------
// The demo camera
//
// The background (sky, sun, mountains, lake) is built once for each size and
// kept; each frame copies it and animates only the clouds and the glitter on
// the water. That keeps a frame a few milliseconds even without a GPU.

namespace {

constexpr double kDemoFps = 15.0;

struct Rgb
{
    double r = 0, g = 0, b = 0;
};

inline double mixd(double a, double b, double t)
{
    return a + (b - a) * t;
}

inline Rgb mixRgb(const Rgb& a, const Rgb& b, double t)
{
    return {mixd(a.r, b.r, t), mixd(a.g, b.g, t), mixd(a.b, b.b, t)};
}

inline Rgb addRgb(const Rgb& a, const Rgb& b, double scale)
{
    return {a.r + b.r * scale, a.g + b.g * scale, a.b + b.b * scale};
}

Rgb skyColour(double v)
{
    struct Stop
    {
        double at;
        Rgb colour;
    };
    static constexpr Stop stops[] = {
        {0.00, {13, 19, 54}},   {0.30, {42, 32, 86}},  {0.52, {106, 49, 108}},
        {0.70, {184, 72, 98}},  {0.84, {238, 118, 84}}, {0.93, {255, 172, 108}},
        {1.00, {255, 216, 158}},
    };
    v = std::clamp(v, 0.0, 1.0);
    for (size_t i = 1; i < std::size(stops); ++i) {
        if (v <= stops[i].at) {
            const Stop& a = stops[i - 1];
            const Stop& b = stops[i];
            return mixRgb(a.colour, b.colour, (v - a.at) / (b.at - a.at));
        }
    }
    return stops[std::size(stops) - 1].colour;
}

struct Cloud
{
    double x, y, rx, ry, speed, alpha;
};

const Cloud kClouds[] = {
    {0.10, 0.155, 0.115, 0.034, 0.0060, 0.36}, {0.21, 0.200, 0.072, 0.026, 0.0060, 0.26},
    {0.53, 0.105, 0.140, 0.038, 0.0045, 0.32}, {0.64, 0.150, 0.085, 0.028, 0.0045, 0.25},
    {0.86, 0.260, 0.100, 0.027, 0.0080, 0.30},
};

struct DemoCache
{
    int width = 0;
    int height = 0;
    int horizon = 0;
    double sunX = 0;
    double sunY = 0;
    std::vector<uint32_t> background;
};

std::shared_ptr<const DemoCache> buildDemoCache(int width, int height)
{
    auto cache = std::make_shared<DemoCache>();
    cache->width = width;
    cache->height = height;
    cache->horizon = int(std::lround(height * 0.575));
    cache->sunX = width * 0.665;
    cache->sunY = height * 0.405;
    cache->background.resize(size_t(width) * size_t(height));

    const int horizon = cache->horizon;
    const double w = width;
    const double h = height;
    const double sunRadius = h * 0.060;

    std::vector<Rgb> sky(size_t(horizon) + 1);
    for (int y = 0; y <= horizon; ++y)
        sky[size_t(y)] = skyColour(double(y) / double(horizon));

    std::vector<int> farRidge(size_t(width), 0);
    std::vector<int> nearRidge(size_t(width), 0);
    for (int x = 0; x < width; ++x) {
        const double fx = double(x);
        const double far = h * (0.090 + 0.052 * std::sin(fx * 0.0041 + 0.8) + 0.038 * std::sin(fx * 0.0107 + 2.1) +
                                0.018 * std::sin(fx * 0.0263 + 0.3));
        const double near = h * (0.040 + 0.036 * std::sin(fx * 0.0058 + 3.4) + 0.025 * std::sin(fx * 0.0141 + 1.2));
        farRidge[size_t(x)] = horizon - int(std::lround(std::max(2.0, far)));
        nearRidge[size_t(x)] = horizon - int(std::lround(std::max(1.0, near)));
    }
    const Rgb farColour{72, 58, 108};
    const Rgb nearColour{30, 27, 62};
    const Rgb sunCore{255, 243, 210};
    const Rgb sunHalo{255, 158, 96};
    const Rgb waterDeep{18, 26, 62};

    for (int y = 0; y < height; ++y) {
        uint32_t* row = cache->background.data() + size_t(y) * size_t(width);
        const double ny = (double(y) - h * 0.5) / (h * 0.5);
        for (int x = 0; x < width; ++x) {
            const double nx = (double(x) - w * 0.5) / (w * 0.5);
            Rgb c;
            if (y < horizon) {
                c = sky[size_t(y)];
                const double dx = double(x) - cache->sunX;
                const double dy = double(y) - cache->sunY;
                const double dist = std::sqrt(dx * dx + dy * dy);
                if (dist < h * 0.7) {
                    const double glow = std::exp(-(dist * dist) / (2.0 * (h * 0.155) * (h * 0.155)));
                    c = addRgb(c, sunHalo, glow * 0.34);
                }
                if (dist < sunRadius + 3) {
                    const double edge = std::clamp((sunRadius + 1.5 - dist) / 3.0, 0.0, 1.0);
                    c = mixRgb(c, sunCore, edge);
                }
                if (y >= farRidge[size_t(x)])
                    c = farColour;
                if (y >= nearRidge[size_t(x)])
                    c = nearColour;
            } else {
                const double depth = double(y - horizon) / double(std::max(1, height - horizon));
                const double yRef = double(horizon) - depth * (double(horizon) * 0.72);
                const int xi = std::clamp(int(std::lround(double(x) + std::sin(depth * 25.0) * (2.0 + depth * 12.0))), 0,
                                          width - 1);
                const int yi = std::clamp(int(std::lround(yRef)), 0, horizon);
                Rgb reflected = sky[size_t(yi)];
                if (yi >= farRidge[size_t(xi)])
                    reflected = farColour;
                if (yi >= nearRidge[size_t(xi)])
                    reflected = nearColour;
                c = mixRgb(waterDeep, reflected, 0.60 - depth * 0.24);
                const double ripple = 1.0 + 0.035 * std::sin(depth * 210.0 + x * 0.014) * std::sin(depth * 27.0);
                c.r *= ripple;
                c.g *= ripple;
                c.b *= ripple;
            }
            const double vignette = 0.80 + 0.20 * (1.0 - std::clamp(0.78 * nx * nx + 0.78 * ny * ny, 0.0, 1.0));
            row[x] = argb(clampByte(int(c.r * vignette + 0.5)), clampByte(int(c.g * vignette + 0.5)),
                          clampByte(int(c.b * vignette + 0.5)));
        }
    }
    return cache;
}

std::shared_ptr<const DemoCache> demoCache(int width, int height)
{
    static std::mutex mutex;
    static std::map<std::pair<int, int>, std::shared_ptr<const DemoCache>> caches;
    const std::pair<int, int> key{width, height};
    std::lock_guard lock(mutex);
    auto found = caches.find(key);
    if (found != caches.end())
        return found->second;
    auto cache = buildDemoCache(width, height);
    caches.emplace(key, cache);
    return cache;
}

} // namespace

Bitmap makeDemoFrame(uint64_t frameIndex, int width, int height)
{
    if (width <= 0 || height <= 0)
        return {};
    const std::shared_ptr<const DemoCache> cache = demoCache(width, height);
    Bitmap bitmap(width, height, Bitmap::Format::Argb32Premultiplied);
    if (bitmap.isNull())
        return {};
    for (int y = 0; y < height; ++y) {
        std::memcpy(bitmap.scanLine(y), cache->background.data() + size_t(y) * size_t(width),
                    size_t(width) * sizeof(uint32_t));
    }

    const double t = double(frameIndex) / kDemoFps;
    const double w = width;
    const double h = height;
    const Rgb cloudColour{255, 204, 184};

    // Soft clouds drifting across the sky.
    for (const Cloud& cl : kClouds) {
        const double rx = cl.rx * w;
        const double ry = cl.ry * h;
        const double baseX = cl.x * w;
        const double speed = cl.speed * w;
        // Keep each cloud's drift continuous while it re-enters from the left.
        const double travel = w + 2.0 * rx;
        double cx = std::fmod(baseX + t * speed + rx, travel) - rx;
        if (cx < -rx)
            cx += travel;
        const int x0 = std::max(0, int(std::floor(cx - rx)));
        const int x1 = std::min(width - 1, int(std::ceil(cx + rx)));
        const int y0 = std::max(0, int(std::floor(cl.y * h - ry)));
        const int y1 = std::min(cache->horizon - 1, int(std::ceil(cl.y * h + ry)));
        if (x0 > x1 || y0 > y1)
            continue;
        for (int y = y0; y <= y1; ++y) {
            const double rowNy = (double(y) - h * 0.5) / (h * 0.5);
            const double ey = (double(y) - cl.y * h) / ry;
            const double shade = 0.72 + 0.28 * std::clamp((cl.y * h - double(y)) / ry + 0.5, 0.0, 1.0);
            const double cr = cloudColour.r * shade;
            const double cg = cloudColour.g * shade;
            const double cb = cloudColour.b * shade;
            uint32_t* row = reinterpret_cast<uint32_t*>(bitmap.scanLine(y));
            for (int x = x0; x <= x1; ++x) {
                const double ex = (double(x) - cx) / rx;
                const double d = ex * ex + ey * ey;
                if (d >= 1.0)
                    continue;
                const double u = 1.0 - d;
                const double soft = u * u * (3.0 - 2.0 * u);
                const double a = soft * cl.alpha;
                const double nx = (double(x) - w * 0.5) / (w * 0.5);
                const double vignette =
                    0.80 + 0.20 * (1.0 - std::clamp(0.78 * nx * nx + 0.78 * rowNy * rowNy, 0.0, 1.0));
                const uint32_t p = row[x];
                const double r = mixd(double((p >> 16) & 0xFF), cr * vignette, a);
                const double g = mixd(double((p >> 8) & 0xFF), cg * vignette, a);
                const double b = mixd(double(p & 0xFF), cb * vignette, a);
                row[x] = argb(clampByte(int(r + 0.5)), clampByte(int(g + 0.5)), clampByte(int(b + 0.5)));
            }
        }
    }

    // Sun glitter on the water.
    const int horizon = cache->horizon;
    for (int y = horizon + 1; y < height; ++y) {
        const double depth = double(y - horizon) / double(std::max(1, height - horizon));
        const double wave = std::sin(depth * 38.0 + t * 2.4);
        const double shift = wave * (5.0 + depth * 38.0);
        const double reach = 14.0 + depth * 105.0;
        const int x0 = std::max(0, int(std::ceil(cache->sunX + shift - reach)));
        const int x1 = std::min(width - 1, int(std::floor(cache->sunX + shift + reach)));
        if (x0 > x1)
            continue;
        const double strength = 0.94 - depth * 0.48;
        const double invReach = 1.0 / reach;
        uint32_t* row = reinterpret_cast<uint32_t*>(bitmap.scanLine(y));
        for (int x = x0; x <= x1; ++x) {
            const double pos = (double(x) - cache->sunX - shift) * invReach;
            const double edge = 1.0 - pos * pos;
            if (edge <= 0.0)
                continue;
            const double column = edge * edge;
            const double u = 0.5 + 0.5 * std::sin(depth * 150.0 - t * 4.4 + x * 0.021);
            const double sparkle = 0.42 + 0.58 * u * u * u;
            const double add = column * sparkle * strength;
            const uint32_t p = row[x];
            const int r = int((p >> 16) & 0xFF) + int(255.0 * add * 0.86);
            const int g = int((p >> 8) & 0xFF) + int(168.0 * add * 0.86);
            const int b = int(p & 0xFF) + int(96.0 * add * 0.86);
            row[x] = argb(clampByte(r), clampByte(g), clampByte(b));
        }
    }
    return bitmap;
}

std::string fourccName(uint32_t fourcc)
{
    std::string name(4, ' ');
    for (int i = 0; i < 4; ++i)
        name[size_t(i)] = char((fourcc >> (8 * i)) & 0xFF);
    return name;
}

} // namespace cameraapp
