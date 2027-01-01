// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#include "aviwriter.h"
#include "capture.h"
#include "imageops.h"
#include "library.h"

#include "base/event_loop.h"
#include "ui/application.h"
#include "ui/bitmap.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;
std::filesystem::path g_tempRoot;
int g_argc = 0;
char** g_argv = nullptr;

void reportFailure(const char* file, int line, const std::string& message)
{
    ++g_failures;
    std::cerr << "    FAIL " << file << ":" << line << ": " << message << "\n";
}

template<typename A, typename B>
void checkEqual(const A& a, const B& b, const char* exprA, const char* exprB, const char* file, int line)
{
    ++g_checks;
    if (!(a == b)) {
        std::ostringstream out;
        out << "CHECK_EQ(" << exprA << ", " << exprB << "): got [" << a << "] and [" << b << "]";
        reportFailure(file, line, out.str());
    }
}

void checkStringEqual(std::string_view a, std::string_view b, const char* exprA, const char* exprB, const char* file,
                      int line)
{
    ++g_checks;
    if (a != b) {
        std::ostringstream out;
        out << "CHECK_STREQ(" << exprA << ", " << exprB << "): got [" << a << "] (length " << a.size()
            << ") and [" << b << "] (length " << b.size() << ")";
        reportFailure(file, line, out.str());
    }
}

void checkNear(double actual, double expected, double tolerance, const char* exprA, const char* exprB, const char* file,
               int line)
{
    ++g_checks;
    if (!(std::fabs(actual - expected) <= tolerance)) {
        std::ostringstream out;
        out << "CHECK_NEAR(" << exprA << ", " << exprB << ", " << tolerance << "): got " << actual << " and "
            << expected;
        reportFailure(file, line, out.str());
    }
}

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        ++g_checks;                                                                                                    \
        if (!(cond))                                                                                                   \
            reportFailure(__FILE__, __LINE__, "CHECK(" #cond ")");                                                     \
    } while (0)

#define CHECK_EQ(a, b) checkEqual((a), (b), #a, #b, __FILE__, __LINE__)

#define CHECK_STREQ(a, b) checkStringEqual((a), (b), #a, #b, __FILE__, __LINE__)

#define CHECK_NEAR(a, b, tolerance) checkNear((a), (b), (tolerance), #a, #b, __FILE__, __LINE__)

std::string tempFile(const std::string& relative)
{
    return (g_tempRoot / relative).string();
}

void ensureDir(const std::string& path)
{
    std::error_code ec;
    std::filesystem::create_directories(path, ec);
}

std::string readFileBytes(const std::string& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return {};
    return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

uint32_t readLe32(const std::string& bytes, size_t offset)
{
    if (offset + 4 > bytes.size())
        return 0;
    const auto* p = reinterpret_cast<const unsigned char*>(bytes.data() + offset);
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

std::string tagAt(const std::string& bytes, size_t offset)
{
    if (offset + 4 > bytes.size())
        return {};
    return bytes.substr(offset, 4);
}

constexpr uint32_t kYuyv = 0x56595559u;
constexpr uint32_t kUyvy = 0x59565955u;
constexpr uint32_t kYvyu = 0x55595659u;

void writeYuvPair(uint32_t fourcc, uint8_t y0, uint8_t y1, uint8_t u, uint8_t v, uint8_t* out)
{
    if (fourcc == kYuyv) {
        out[0] = y0;
        out[1] = u;
        out[2] = y1;
        out[3] = v;
    } else if (fourcc == kUyvy) {
        out[0] = u;
        out[1] = y0;
        out[2] = v;
        out[3] = y1;
    } else {
        out[0] = y0;
        out[1] = v;
        out[2] = y1;
        out[3] = u;
    }
}

// ---------------------------------------------------------------------------
// 1. imageops: packed YUV 4:2:2 to ARGB, in all three supported orders.

void testImageopsYuv()
{
    const uint32_t orders[3] = {kYuyv, kUyvy, kYvyu};
    const char* names[3] = {"YUYV", "UYVY", "YVYU"};
    for (int i = 0; i < 3; ++i)
        CHECK_STREQ(cameraapp::fourccName(orders[i]), names[i]);

    const int width = 4;
    const int height = 2;
    const uint8_t luma[2][4] = {{235, 16, 235, 16}, {128, 128, 128, 128}};
    std::vector<uint8_t> data(size_t(width) * 2 * size_t(height));

    for (int o = 0; o < 3; ++o) {
        for (int y = 0; y < height; ++y) {
            for (int pair = 0; pair < width / 2; ++pair) {
                writeYuvPair(orders[o], luma[y][pair * 2], luma[y][pair * 2 + 1], 128, 128,
                             data.data() + size_t(y) * size_t(width) * 2 + size_t(pair) * 4);
            }
        }
        const cutefish::ui::Bitmap bmp =
            cameraapp::bitmapFromYuv(data.data(), data.size(), 0, width, height, orders[o]);
        CHECK(!bmp.isNull());
        if (bmp.isNull())
            continue;
        CHECK_EQ(bmp.width(), width);
        CHECK_EQ(bmp.height(), height);
        CHECK(bmp.format() == cutefish::ui::Bitmap::Format::Argb32Premultiplied);

        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const uint32_t p = bmp.pixel(x, y);
                const int r = int((p >> 16) & 0xFF);
                const int g = int((p >> 8) & 0xFF);
                const int b = int(p & 0xFF);
                const int a = int((p >> 24) & 0xFF);
                CHECK_EQ(a, 255);
                CHECK_EQ(r, g);
                CHECK_EQ(g, b);
                const int expected = y == 0 ? (x % 2 == 0 ? 255 : 0) : 130;
                CHECK_NEAR(double(r), double(expected), 3.0);
            }
        }
    }

    // A coloured pair gives the same pixels in every packing order.
    int reference0[3] = {0, 0, 0};
    int reference1[3] = {0, 0, 0};
    for (int o = 0; o < 3; ++o) {
        uint8_t row[4];
        writeYuvPair(orders[o], 120, 180, 180, 70, row);
        const cutefish::ui::Bitmap bmp = cameraapp::bitmapFromYuv(row, sizeof(row), 0, 2, 1, orders[o]);
        CHECK(!bmp.isNull());
        if (bmp.isNull())
            continue;
        const uint32_t p0 = bmp.pixel(0, 0);
        const uint32_t p1 = bmp.pixel(1, 0);
        const int c0[3] = {int((p0 >> 16) & 0xFF), int((p0 >> 8) & 0xFF), int(p0 & 0xFF)};
        const int c1[3] = {int((p1 >> 16) & 0xFF), int((p1 >> 8) & 0xFF), int(p1 & 0xFF)};
        CHECK_EQ(int((p0 >> 24) & 0xFF), 255);
        CHECK_EQ(int((p1 >> 24) & 0xFF), 255);
        CHECK_NEAR(double(c0[0]), 28.0, 4.0);
        CHECK_NEAR(double(c0[1]), 148.0, 4.0);
        CHECK_NEAR(double(c0[2]), 226.0, 4.0);
        CHECK_NEAR(double(c1[0]), 98.0, 5.0);
        CHECK_NEAR(double(c1[1]), 218.0, 5.0);
        CHECK_NEAR(double(c1[2]), 255.0, 5.0);
        if (o == 0) {
            for (int i = 0; i < 3; ++i) {
                reference0[i] = c0[i];
                reference1[i] = c1[i];
            }
        } else {
            for (int i = 0; i < 3; ++i) {
                CHECK_EQ(c0[i], reference0[i]);
                CHECK_EQ(c1[i], reference1[i]);
            }
        }
    }

    // A padded stride reads each row at its own offset.
    const int stride = 16;
    std::vector<uint8_t> padded(size_t(stride) * size_t(height), 0xAB);
    for (int y = 0; y < height; ++y) {
        for (int pair = 0; pair < width / 2; ++pair) {
            writeYuvPair(kYuyv, 128, 128, 128, 128,
                         padded.data() + size_t(y) * size_t(stride) + size_t(pair) * 4);
        }
    }
    const cutefish::ui::Bitmap strided = cameraapp::bitmapFromYuv(padded.data(), padded.size(), stride, width, height, kYuyv);
    CHECK(!strided.isNull());
    if (!strided.isNull()) {
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const uint32_t p = strided.pixel(x, y);
                const int r = int((p >> 16) & 0xFF);
                const int g = int((p >> 8) & 0xFF);
                const int b = int(p & 0xFF);
                CHECK_EQ(r, g);
                CHECK_EQ(g, b);
                CHECK_NEAR(double(r), 130.0, 3.0);
            }
        }
    }

    // Wrong sizes and bad inputs return null.
    std::vector<uint8_t> valid(size_t(width) * 2 * size_t(height), 128);
    CHECK(cameraapp::bitmapFromYuv(valid.data(), valid.size() - 1, 0, width, height, kYuyv).isNull());
    CHECK(cameraapp::bitmapFromYuv(valid.data(), 0, 0, width, height, kYuyv).isNull());
    CHECK(cameraapp::bitmapFromYuv(nullptr, valid.size(), 0, width, height, kYuyv).isNull());
    CHECK(cameraapp::bitmapFromYuv(valid.data(), valid.size(), 0, 0, height, kYuyv).isNull());
    CHECK(cameraapp::bitmapFromYuv(valid.data(), valid.size(), 0, width, 0, kYuyv).isNull());
    CHECK(cameraapp::bitmapFromYuv(valid.data(), valid.size(), 0, width, height, 0x34363248u).isNull());
}

// ---------------------------------------------------------------------------
// 2. imageops: the synthetic demo camera frame.

void testImageopsDemo()
{
    using cutefish::ui::Bitmap;

    const Bitmap frame0 = cameraapp::makeDemoFrame(0, 320, 180);
    CHECK(!frame0.isNull());
    CHECK_EQ(frame0.width(), 320);
    CHECK_EQ(frame0.height(), 180);
    CHECK(frame0.format() == Bitmap::Format::Argb32Premultiplied);

    const Bitmap frame5 = cameraapp::makeDemoFrame(5, 320, 180);
    CHECK(!frame5.isNull());
    CHECK_EQ(frame5.width(), 320);
    CHECK_EQ(frame5.height(), 180);

    if (frame0.isNull() || frame5.isNull())
        return;

    bool opaque = true;
    size_t differing = 0;
    for (int y = 0; y < 180; ++y) {
        const uint32_t* row0 = reinterpret_cast<const uint32_t*>(frame0.constScanLine(y));
        const uint32_t* row5 = reinterpret_cast<const uint32_t*>(frame5.constScanLine(y));
        for (int x = 0; x < 320; ++x) {
            if ((row0[x] >> 24) != 0xFF || (row5[x] >> 24) != 0xFF)
                opaque = false;
            if (row0[x] != row5[x])
                ++differing;
        }
    }
    CHECK(opaque);
    CHECK(differing > 0);

    // Invalid sizes return null.
    CHECK(cameraapp::makeDemoFrame(0, 0, 180).isNull());
    CHECK(cameraapp::makeDemoFrame(0, 320, 0).isNull());
}

// ---------------------------------------------------------------------------
// 3. imageops: JPEG encoding, trimming, file writing and junk handling.

void testImageopsJpeg()
{
    const cutefish::ui::Bitmap demo = cameraapp::makeDemoFrame(0, 320, 180);
    CHECK(!demo.isNull());
    const std::string jpeg = cameraapp::encodeJpeg(demo, 85);
    CHECK(jpeg.size() > 1000);
    CHECK(cameraapp::isJpeg(jpeg));
    if (jpeg.size() >= 4) {
        CHECK_EQ(int(static_cast<unsigned char>(jpeg[0])), 0xFF);
        CHECK_EQ(int(static_cast<unsigned char>(jpeg[1])), 0xD8);
        CHECK_EQ(int(static_cast<unsigned char>(jpeg[jpeg.size() - 2])), 0xFF);
        CHECK_EQ(int(static_cast<unsigned char>(jpeg[jpeg.size() - 1])), 0xD9);
    }

    const std::string_view trimmed = cameraapp::trimJpeg(jpeg);
    CHECK(!trimmed.empty());
    CHECK_EQ(trimmed.size(), jpeg.size());
    if (trimmed.size() >= 2) {
        CHECK_EQ(int(static_cast<unsigned char>(trimmed[trimmed.size() - 2])), 0xFF);
        CHECK_EQ(int(static_cast<unsigned char>(trimmed[trimmed.size() - 1])), 0xD9);
    }
    CHECK(trimmed == std::string_view(jpeg));

    const std::string withTrailing = jpeg + "trailing bytes after the image";
    const std::string_view trimmed2 = cameraapp::trimJpeg(withTrailing);
    CHECK(!trimmed2.empty());
    CHECK_EQ(trimmed2.size(), jpeg.size());
    CHECK(trimmed2 == std::string_view(jpeg));

    const std::string path = tempFile("imageops/nested/out.jpg");
    CHECK(cameraapp::writeFile(path, jpeg));
    CHECK(std::filesystem::exists(path));
    CHECK_EQ(int64_t(std::filesystem::file_size(path)), int64_t(jpeg.size()));
    CHECK(readFileBytes(path) == jpeg);

    CHECK(!cameraapp::isJpeg(""));
    CHECK(!cameraapp::isJpeg("junk"));
    CHECK(!cameraapp::isJpeg("not a jpeg at all"));
    std::string tooShort = jpeg.substr(0, 2);
    CHECK(!cameraapp::isJpeg(tooShort));
    CHECK(cameraapp::trimJpeg("").empty());
    CHECK(cameraapp::trimJpeg("junk").empty());
    CHECK(cameraapp::trimJpeg("not a jpeg at all").empty());

    std::string withoutEnd = jpeg;
    withoutEnd.resize(withoutEnd.size() - 2);
    CHECK(cameraapp::trimJpeg(withoutEnd).empty());

    const cutefish::ui::Bitmap empty;
    CHECK(cameraapp::encodeJpeg(empty, 85).empty());
}

// ---------------------------------------------------------------------------
// 4. AviWriter: layout of the RIFF/AVI file and its idx1 index.

void testAviWriter()
{
    using cutefish::ui::Bitmap;

    const std::string dir = tempFile("aviwriter");
    ensureDir(dir);
    const std::string path = dir + "/clip.avi";

    std::vector<std::string> frames;
    const uint32_t colours[3] = {0xFF336699u, 0xFFCC8844u, 0xFF224466u};
    for (int i = 0; i < 3; ++i) {
        Bitmap bitmap(160, 90, Bitmap::Format::Argb32Premultiplied);
        CHECK(!bitmap.isNull());
        bitmap.fill(colours[i]);
        const std::string jpeg = cameraapp::encodeJpeg(bitmap, 60);
        CHECK(jpeg.size() > 16);
        CHECK(cameraapp::isJpeg(jpeg));
        frames.push_back(jpeg);
    }
    CHECK_EQ(frames.size(), 3u);

    cameraapp::AviWriter writer;
    CHECK(writer.open(path, 160, 90, 24));
    CHECK(writer.isOpen());
    CHECK_EQ(writer.frameCount(), 0u);
    for (const std::string& frame : frames)
        CHECK(writer.addJpegFrame(frame));
    CHECK_EQ(writer.frameCount(), 3u);
    CHECK(writer.finish());
    CHECK(!writer.isOpen());
    CHECK(writer.finish());
    CHECK_STREQ(writer.error(), "");

    const std::string bytes = readFileBytes(path);
    CHECK(bytes.size() > 224);
    if (bytes.size() < 224)
        return;

    CHECK_STREQ(tagAt(bytes, 0), "RIFF");
    CHECK_STREQ(tagAt(bytes, 8), "AVI ");
    CHECK_EQ(size_t(readLe32(bytes, 4)), bytes.size() - 8);

    const size_t moviListPos = 212;
    CHECK_STREQ(tagAt(bytes, moviListPos), "LIST");
    const uint32_t moviSize = readLe32(bytes, moviListPos + 4);
    const size_t moviTypePos = moviListPos + 8;
    CHECK_STREQ(tagAt(bytes, moviTypePos), "movi");
    const size_t moviEnd = moviTypePos + size_t(moviSize);
    CHECK(moviEnd <= bytes.size());
    CHECK(moviEnd + 8 <= bytes.size());
    CHECK_STREQ(tagAt(bytes, moviEnd), "idx1");
    const uint32_t idxSize = readLe32(bytes, moviEnd + 4);
    CHECK_EQ(size_t(idxSize), 3u * 16u);
    CHECK_EQ(size_t(idxSize), bytes.size() - (moviEnd + 8));

    // The frame chunks inside movi, in order.
    std::vector<size_t> chunkOffsets;
    size_t cursor = moviTypePos + 4;
    for (size_t i = 0; i < frames.size(); ++i) {
        const bool inBounds = cursor + 8 <= moviEnd && cursor + 8 <= bytes.size();
        CHECK(inBounds);
        if (!inBounds)
            break;
        CHECK_STREQ(tagAt(bytes, cursor), "00dc");
        const uint32_t chunkSize = readLe32(bytes, cursor + 4);
        CHECK_EQ(size_t(chunkSize), frames[i].size());
        const bool dataInBounds = cursor + 8 + size_t(chunkSize) <= moviEnd;
        CHECK(dataInBounds);
        if (dataInBounds)
            CHECK(bytes.compare(cursor + 8, chunkSize, frames[i]) == 0);
        chunkOffsets.push_back(cursor);
        cursor += 8 + size_t(chunkSize) + (size_t(chunkSize) & 1u);
    }
    CHECK_EQ(cursor, moviEnd);

    // The idx1 table: one 00dc keyframe entry per written frame.
    const size_t idxBase = moviEnd + 8;
    for (size_t i = 0; i < frames.size(); ++i) {
        const size_t entry = idxBase + i * 16;
        CHECK_STREQ(tagAt(bytes, entry), "00dc");
        CHECK_EQ(readLe32(bytes, entry + 4), 0x10u);
        const uint32_t offset = readLe32(bytes, entry + 8);
        const uint32_t size = readLe32(bytes, entry + 12);
        CHECK_EQ(size_t(size), frames[i].size());
        if (i < chunkOffsets.size())
            CHECK_EQ(size_t(offset), chunkOffsets[i] - moviTypePos);

        const size_t chunkPos = moviTypePos + size_t(offset);
        CHECK(chunkPos >= moviTypePos + 4);
        CHECK(chunkPos + 8 <= moviEnd);
        CHECK_STREQ(tagAt(bytes, chunkPos), "00dc");
        CHECK_EQ(size_t(readLe32(bytes, chunkPos + 4)), size_t(size));
        const bool dataInBounds = chunkPos + 8 + size_t(size) <= bytes.size();
        CHECK(dataInBounds);
        if (dataInBounds)
            CHECK(bytes.compare(chunkPos + 8, size, frames[i]) == 0);
    }

    CHECK_NEAR(cameraapp::MediaLibrary::aviDuration(path), 3.0 / 24.0, 0.01);
    CHECK_NEAR(cameraapp::MediaLibrary::aviDuration(dir + "/missing.avi"), 0.0, 0.0001);
}

// ---------------------------------------------------------------------------
// 5. library: formatting helpers, unique names, scanning and removal.

std::time_t makeLocalTime(int year, int month, int day, int hour, int minute, int second)
{
    std::tm tm{};
    tm.tm_year = year - 1900;
    tm.tm_mon = month - 1;
    tm.tm_mday = day;
    tm.tm_hour = hour;
    tm.tm_min = minute;
    tm.tm_sec = second;
    tm.tm_isdst = -1;
    return std::mktime(&tm);
}

std::string formatLocal(std::time_t value, const char* format)
{
    std::tm tm{};
    localtime_r(&value, &tm);
    char buffer[64];
    if (std::strftime(buffer, sizeof(buffer), format, &tm) == 0)
        return {};
    return buffer;
}

bool setMtime(const std::string& path, std::time_t seconds)
{
    struct timespec times[2];
    times[0].tv_sec = seconds;
    times[0].tv_nsec = 0;
    times[1].tv_sec = seconds;
    times[1].tv_nsec = 0;
    return ::utimensat(AT_FDCWD, path.c_str(), times, 0) == 0;
}

void testLibraryFormatting()
{
    using cameraapp::MediaLibrary;

    CHECK_STREQ(MediaLibrary::formatSize(0), "0 B");
    CHECK_STREQ(MediaLibrary::formatSize(-5), "0 B");
    CHECK_STREQ(MediaLibrary::formatSize(512), "512 B");
    CHECK_STREQ(MediaLibrary::formatSize(1023), "1023 B");
    CHECK_STREQ(MediaLibrary::formatSize(1024), "1 KB");
    CHECK_STREQ(MediaLibrary::formatSize(2048), "2 KB");
    CHECK_STREQ(MediaLibrary::formatSize(1024 * 1024), "1.0 MB");
    CHECK_STREQ(MediaLibrary::formatSize(1024 * 1024 * 5 / 2), "2.5 MB");
    CHECK_STREQ(MediaLibrary::formatSize(int64_t(1024) * 1024 * 1024), "1.00 GB");
    CHECK_STREQ(MediaLibrary::formatSize(int64_t(3) * 1024 * 1024 * 1024), "3.00 GB");

    CHECK_STREQ(MediaLibrary::formatDuration(0), "0:00");
    CHECK_STREQ(MediaLibrary::formatDuration(-5), "0:00");
    CHECK_STREQ(MediaLibrary::formatDuration(5.4), "0:05");
    CHECK_STREQ(MediaLibrary::formatDuration(65), "1:05");
    CHECK_STREQ(MediaLibrary::formatDuration(3599), "59:59");
    CHECK_STREQ(MediaLibrary::formatDuration(3600), "1:00:00");
    CHECK_STREQ(MediaLibrary::formatDuration(3661), "1:01:01");

    // Local times relative to a fixed `now`, so the expectations follow any TZ.
    const std::time_t now = makeLocalTime(2027, 1, 15, 14, 30, 0);
    const std::time_t today = makeLocalTime(2027, 1, 15, 9, 5, 0);
    const std::time_t yesterday = makeLocalTime(2027, 1, 14, 18, 45, 0);
    const std::time_t older = makeLocalTime(2027, 3, 3, 7, 8, 0);
    const std::time_t previousYear = makeLocalTime(2025, 11, 9, 21, 5, 0);

    CHECK_STREQ(MediaLibrary::formatWhen(today, now), "Today, " + formatLocal(today, "%H:%M"));
    CHECK_STREQ(MediaLibrary::formatWhen(yesterday, now), "Yesterday, " + formatLocal(yesterday, "%H:%M"));
    CHECK_STREQ(MediaLibrary::formatWhen(older, now), formatLocal(older, "%b") + " 3, " + formatLocal(older, "%H:%M"));
    CHECK_STREQ(MediaLibrary::formatWhen(previousYear, now), formatLocal(previousYear, "%b") + " 9, 2025");
}

void testLibraryFiles()
{
    using cameraapp::MediaLibrary;

    const std::string uniqueDir = tempFile("library/unique");
    ensureDir(uniqueDir);
    const std::time_t now = makeLocalTime(2027, 1, 15, 14, 32, 5);
    const std::string stamp = formatLocal(now, "%Y%m%d_%H%M%S");
    const std::string base = uniqueDir + "/IMG_" + stamp;

    const std::string first = MediaLibrary::uniquePath(uniqueDir, "IMG", ".jpg", now);
    CHECK_STREQ(first, base + ".jpg");
    CHECK(cameraapp::writeFile(first, "first"));
    const std::string second = MediaLibrary::uniquePath(uniqueDir, "IMG", ".jpg", now);
    CHECK_STREQ(second, base + "_1.jpg");
    CHECK(second != first);
    CHECK(cameraapp::writeFile(second, "second"));
    const std::string third = MediaLibrary::uniquePath(uniqueDir, "IMG", ".jpg", now);
    CHECK_STREQ(third, base + "_2.jpg");
    CHECK(third != first);
    CHECK(third != second);
    CHECK(!std::filesystem::exists(third));

    const std::string scanDir = tempFile("library/scan");
    const std::string thumbDir = tempFile("library/thumbs");
    ensureDir(scanDir);
    ensureDir(thumbDir);

    const std::string jpgName = "IMG_20270115_143000.jpg";
    const std::string aviName = "VID_20270115_143010.avi";
    const std::string jpgPath = scanDir + "/" + jpgName;
    const std::string aviPath = scanDir + "/" + aviName;
    const std::string txtPath = scanDir + "/notes.txt";
    const std::string jpeg = cameraapp::encodeJpeg(cameraapp::makeDemoFrame(0, 160, 90), 80);
    CHECK(!jpeg.empty());
    CHECK(cameraapp::writeFile(jpgPath, jpeg));
    CHECK(cameraapp::writeFile(txtPath, "ignored"));

    {
        cameraapp::AviWriter writer;
        const bool opened = writer.open(aviPath, 160, 90, 24);
        CHECK(opened);
        if (opened) {
            for (int i = 0; i < 3; ++i)
                CHECK(writer.addJpegFrame(jpeg));
            CHECK(writer.finish());
        }
    }

    const std::string thumbPath = MediaLibrary::videoThumbPath(thumbDir, aviPath);
    CHECK_STREQ(thumbPath, thumbDir + "/" + aviName + ".jpg");
    CHECK(cameraapp::writeFile(thumbPath, jpeg));

    const std::time_t jpgTime = now - 100;
    const std::time_t aviTime = now - 10;
    const bool timesSet = setMtime(jpgPath, jpgTime) && setMtime(aviPath, aviTime);

    const std::vector<cameraapp::MediaItem> items = MediaLibrary::scan(scanDir, thumbDir);
    CHECK_EQ(items.size(), 2u);
    if (timesSet && items.size() == 2) {
        CHECK_STREQ(items[0].name, aviName);
        CHECK_STREQ(items[1].name, jpgName);
    }

    const cameraapp::MediaItem* jpgItem = nullptr;
    const cameraapp::MediaItem* aviItem = nullptr;
    for (const cameraapp::MediaItem& item : items) {
        if (item.name == jpgName)
            jpgItem = &item;
        if (item.name == aviName)
            aviItem = &item;
    }
    CHECK(jpgItem != nullptr);
    CHECK(aviItem != nullptr);
    if (jpgItem) {
        CHECK(!jpgItem->video);
        CHECK_STREQ(jpgItem->path, jpgPath);
        CHECK_STREQ(jpgItem->thumbPath, jpgPath);
        CHECK_EQ(jpgItem->bytes, int64_t(jpeg.size()));
    }
    if (aviItem) {
        CHECK(aviItem->video);
        CHECK_STREQ(aviItem->path, aviPath);
        CHECK_STREQ(aviItem->thumbPath, thumbPath);
        CHECK_NEAR(aviItem->durationSeconds, 3.0 / 24.0, 0.01);
    }

    if (jpgItem) {
        const cameraapp::MediaItem photo = *jpgItem;
        CHECK(MediaLibrary::remove(photo, thumbDir));
        CHECK(!std::filesystem::exists(jpgPath));
    }
    if (aviItem) {
        const cameraapp::MediaItem video = *aviItem;
        CHECK(MediaLibrary::remove(video, thumbDir));
        CHECK(!std::filesystem::exists(aviPath));
        CHECK(!std::filesystem::exists(thumbPath));
    }

    const std::vector<cameraapp::MediaItem> remaining = MediaLibrary::scan(scanDir, thumbDir);
    CHECK(remaining.empty());
    CHECK(MediaLibrary::scan(scanDir + "/does-not-exist", thumbDir).empty());
}

// ---------------------------------------------------------------------------
// 6. CaptureSession with the demo camera on the headless application loop.

void testCaptureSessionDemo()
{
    using namespace std::chrono_literals;
    using cutefish::ui::Application;

    Application app(g_argc, g_argv, Application::Platform::Headless);
    cutefish::base::EventLoop& loop = app.loop();

    const std::string dir = tempFile("capture");
    const std::string thumbDir = dir + "/thumbnails";
    ensureDir(dir);
    ensureDir(thumbDir);
    const std::string photoPath = dir + "/photo.jpg";
    const std::string videoPath = dir + "/video.avi";
    const std::string videoThumbPath = thumbDir + "/video.avi.jpg";

    cameraapp::CaptureSession session;
    int frameCount = 0;
    std::shared_ptr<const cameraapp::PreviewFrame> firstFrame;
    bool photoSaved = false;
    bool videoSaved = false;
    std::string photoSavedPath;
    std::string videoSavedPath;
    std::string sessionError;
    std::string captureError;
    std::string videoError;

    session.onFrame = [&](const std::shared_ptr<const cameraapp::PreviewFrame>& frame) {
        if (frame) {
            ++frameCount;
            if (!firstFrame)
                firstFrame = frame;
        }
    };
    session.onError = [&](const std::string& message) { sessionError = message; };
    session.onPhotoSaved = [&](const std::string& path) {
        photoSaved = true;
        photoSavedPath = path;
    };
    session.onVideoSaved = [&](const std::string& path) {
        videoSaved = true;
        videoSavedPath = path;
    };
    session.onCaptureError = [&](const std::string& path, const std::string& message) {
        captureError = path + ": " + message;
    };
    session.onVideoError = [&](const std::string& path, const std::string& message) {
        videoError = path + ": " + message;
    };

    cameraapp::SessionOptions options;
    options.thumbnailDir = thumbDir;
    std::string openError;
    const cameraapp::CameraInfo camera{"demo", "Demo camera", "synthetic", true};
    const bool opened = session.open(camera, options, &openError);
    CHECK(opened);
    CHECK_STREQ(openError, "");
    if (!opened)
        return;
    CHECK(session.isOpen());
    CHECK(session.info().demo);
    CHECK_STREQ(session.info().format, "DEMO");

    bool finished = false;
    int phase = 0;
    std::string failureReason;
    std::chrono::steady_clock::time_point phaseStart = std::chrono::steady_clock::now();

    auto finish = [&]() {
        if (finished)
            return;
        finished = true;
        session.close();
        app.quit();
    };

    auto poll = [&]() {
        const auto now = std::chrono::steady_clock::now();
        if (!sessionError.empty() || !captureError.empty() || !videoError.empty()) {
            finish();
            return;
        }
        if (phase == 0) {
            if (frameCount > 0) {
                session.requestPhoto(photoPath);
                session.startRecording(videoPath);
                phaseStart = now;
                phase = 1;
            } else if (now - phaseStart > 2000ms) {
                failureReason = "no preview frame arrived within 2 seconds";
                finish();
            }
        } else if (phase == 1) {
            if (now - phaseStart >= 400ms) {
                session.stopRecording();
                phaseStart = now;
                phase = 2;
            }
        } else if (phase == 2) {
            if (photoSaved && videoSaved) {
                finish();
            } else if (now - phaseStart > 5000ms) {
                failureReason = "photo and video saved callbacks did not both arrive within 5 seconds";
                finish();
            }
        }
    };

    loop.startTimer(20ms, true, poll);
    loop.startTimer(10s, false, [&] {
        if (!finished)
            failureReason = "guard timer expired";
        finish();
    });
    loop.run();

    if (!finished) {
        failureReason = "event loop returned before the capture test finished";
        session.close();
    }

    CHECK_STREQ(failureReason, "");
    CHECK_STREQ(sessionError, "");
    CHECK_STREQ(captureError, "");
    CHECK_STREQ(videoError, "");
    CHECK_EQ(frameCount > 0, true);
    CHECK(firstFrame != nullptr);
    if (firstFrame) {
        CHECK(firstFrame->width > 0);
        CHECK(firstFrame->height > 0);
        CHECK(!firstFrame->pixels.empty());
        CHECK_EQ(firstFrame->pixels.size(), size_t(firstFrame->width) * size_t(firstFrame->height));
        CHECK(firstFrame->sequence > 0);
    }

    CHECK(photoSaved);
    CHECK_STREQ(photoSavedPath, photoPath);
    CHECK(videoSaved);
    CHECK_STREQ(videoSavedPath, videoPath);
    CHECK(!session.isRecording());

    CHECK(std::filesystem::exists(photoPath));
    if (std::filesystem::exists(photoPath)) {
        const std::string photoBytes = readFileBytes(photoPath);
        CHECK(photoBytes.size() > 4);
        if (photoBytes.size() > 1) {
            CHECK_EQ(int(static_cast<unsigned char>(photoBytes[0])), 0xFF);
            CHECK_EQ(int(static_cast<unsigned char>(photoBytes[1])), 0xD8);
        }
    }
    CHECK(std::filesystem::exists(videoPath));
    CHECK(std::filesystem::exists(videoThumbPath));
    if (std::filesystem::exists(videoPath))
        CHECK(cameraapp::MediaLibrary::aviDuration(videoPath) > 0.0);
}

struct TestCase
{
    const char* name;
    void (*run)();
};

} // namespace

int main(int argc, char** argv)
{
    g_argc = argc;
    g_argv = argv;

    std::error_code ec;
    std::filesystem::path base = std::filesystem::temp_directory_path(ec);
    if (ec)
        base = "/tmp";
    if (const char* overrideDir = std::getenv("CAMERA_TESTS_TMPDIR"); overrideDir && *overrideDir)
        base = overrideDir;

    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path root =
        base / ("camera-tests-" + std::to_string(static_cast<long long>(::getpid())) + "-" + std::to_string(stamp));
    std::filesystem::create_directories(root, ec);
    if (ec) {
        std::cerr << "cannot create temporary directory " << root.string() << ": " << ec.message() << "\n";
        return 2;
    }
    g_tempRoot = root;

    // Keep the toolkit, settings and any stray cache writes out of the real home.
    const std::string home = (g_tempRoot / "home").string();
    ensureDir(home);
    ensureDir(home + "/.config");
    ensureDir(home + "/.cache");
    ensureDir(home + "/.local/share");
    ensureDir(home + "/.local/state");
    const std::string runtimeDir = (g_tempRoot / "runtime").string();
    ensureDir(runtimeDir);
    ::chmod(runtimeDir.c_str(), 0700);
    ::setenv("HOME", home.c_str(), 1);
    ::setenv("XDG_CONFIG_HOME", (home + "/.config").c_str(), 1);
    ::setenv("XDG_CACHE_HOME", (home + "/.cache").c_str(), 1);
    ::setenv("XDG_DATA_HOME", (home + "/.local/share").c_str(), 1);
    ::setenv("XDG_STATE_HOME", (home + "/.local/state").c_str(), 1);
    ::setenv("XDG_RUNTIME_DIR", runtimeDir.c_str(), 1);

    const TestCase tests[] = {
        {"imageops/yuv", testImageopsYuv},
        {"imageops/demo-frame", testImageopsDemo},
        {"imageops/jpeg", testImageopsJpeg},
        {"aviwriter/layout", testAviWriter},
        {"library/formatting", testLibraryFormatting},
        {"library/files", testLibraryFiles},
        {"capture/demo-session", testCaptureSessionDemo},
    };

    for (const TestCase& test : tests) {
        std::cout << "[ RUN      ] " << test.name << std::endl;
        const int failuresBefore = g_failures;
        try {
            test.run();
        } catch (const std::exception& exception) {
            reportFailure(__FILE__, __LINE__, std::string("exception: ") + exception.what());
        } catch (...) {
            reportFailure(__FILE__, __LINE__, "unknown exception");
        }
        if (g_failures == failuresBefore)
            std::cout << "[       OK ] " << test.name << std::endl;
        else
            std::cout << "[  FAILED  ] " << test.name << std::endl;
    }

    std::filesystem::remove_all(g_tempRoot, ec);

    std::cout << "\n" << g_checks << " checks, " << g_failures << " failures" << std::endl;
    return g_failures == 0 ? 0 : 1;
}
