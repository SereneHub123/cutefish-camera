// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#include "library.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <sys/stat.h>

namespace cameraapp {

namespace {

std::string lowerExtension(const std::filesystem::path& path)
{
    std::string extension = path.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return extension;
}

uint32_t readLe32(const unsigned char* p)
{
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

std::string timeString(std::time_t value, const char* format)
{
    std::tm tm{};
    localtime_r(&value, &tm);
    char buffer[64];
    if (std::strftime(buffer, sizeof(buffer), format, &tm) == 0)
        return {};
    return buffer;
}

} // namespace

std::string MediaLibrary::videoThumbPath(const std::string& thumbFolder, const std::string& videoPath)
{
    if (thumbFolder.empty())
        return {};
    return thumbFolder + "/" + std::filesystem::path(videoPath).filename().string() + ".jpg";
}

double MediaLibrary::aviDuration(const std::string& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return 0;
    char header[4096];
    file.read(header, sizeof(header));
    const std::streamsize got = file.gcount();
    if (got < 44)
        return 0;
    const auto* bytes = reinterpret_cast<const unsigned char*>(header);
    const unsigned char needle[4] = {'s', 't', 'r', 'h'};
    const auto* begin = bytes;
    const auto* end = bytes + got;
    const auto* found = std::search(begin, end, needle, needle + 4);
    if (found == end)
        return 0;
    const size_t offset = size_t(found - bytes);
    // strh tag (4), size (4), then the stream header: scale at +28, rate at
    // +32, length at +40 from the tag.
    if (offset + 44 > size_t(got))
        return 0;
    const uint32_t scale = readLe32(bytes + offset + 28);
    const uint32_t rate = readLe32(bytes + offset + 32);
    const uint32_t length = readLe32(bytes + offset + 40);
    if (scale == 0 || rate == 0 || length == 0)
        return 0;
    return double(length) * double(scale) / double(rate);
}

std::vector<MediaItem> MediaLibrary::scan(const std::string& folder, const std::string& thumbFolder)
{
    std::vector<MediaItem> items;
    std::error_code ec;
    std::filesystem::directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied, ec);
    if (ec)
        return items;
    for (const auto& entry : it) {
        ec.clear();
        if (!entry.is_regular_file(ec) || ec)
            continue;
        const std::filesystem::path& path = entry.path();
        const std::string name = path.filename().string();
        if (name.empty() || name[0] == '.')
            continue;
        const std::string extension = lowerExtension(path);
        bool video = false;
        if (extension == ".jpg" || extension == ".jpeg" || extension == ".png") {
            video = false;
        } else if (extension == ".avi") {
            video = true;
        } else {
            continue;
        }
        struct stat st{};
        if (stat(path.c_str(), &st) != 0)
            continue;
        MediaItem item;
        item.path = path.string();
        item.name = name;
        item.video = video;
        item.modified = st.st_mtime;
        item.bytes = int64_t(st.st_size);
        if (video) {
            item.thumbPath = videoThumbPath(thumbFolder, item.path);
            std::error_code existsError;
            if (!std::filesystem::exists(item.thumbPath, existsError) || existsError)
                item.thumbPath.clear();
            item.durationSeconds = aviDuration(item.path);
        } else {
            item.thumbPath = item.path;
        }
        items.push_back(std::move(item));
    }
    std::sort(items.begin(), items.end(), [](const MediaItem& a, const MediaItem& b) {
        if (a.modified != b.modified)
            return a.modified > b.modified;
        return a.name > b.name;
    });
    return items;
}

bool MediaLibrary::remove(const MediaItem& item, const std::string& thumbFolder)
{
    std::error_code ec;
    const bool removed = std::filesystem::remove(item.path, ec);
    if (ec)
        return false;
    if (item.video) {
        std::error_code thumbError;
        const std::string thumb = item.thumbPath.empty() ? videoThumbPath(thumbFolder, item.path) : item.thumbPath;
        if (!thumb.empty())
            std::filesystem::remove(thumb, thumbError);
    }
    return removed;
}

std::string MediaLibrary::uniquePath(const std::string& folder, const std::string& prefix, const std::string& extension,
                                     std::time_t now)
{
    const std::string base = folder + "/" + prefix + "_" + timeString(now, "%Y%m%d_%H%M%S");
    std::string candidate = base + extension;
    for (int suffix = 1; suffix < 10000; ++suffix) {
        std::error_code ec;
        if (!std::filesystem::exists(candidate, ec) && !ec)
            return candidate;
        candidate = base + "_" + std::to_string(suffix) + extension;
    }
    return base + "_" + std::to_string(now) + extension;
}

std::string MediaLibrary::formatWhen(std::time_t modified, std::time_t now)
{
    std::tm then{};
    std::tm today{};
    localtime_r(&modified, &then);
    localtime_r(&now, &today);
    const std::string clock = timeString(modified, "%H:%M");
    if (then.tm_year == today.tm_year && then.tm_yday == today.tm_yday)
        return "Today, " + clock;
    const std::time_t yesterday = now - 24 * 60 * 60;
    std::tm yday{};
    localtime_r(&yesterday, &yday);
    if (then.tm_year == yday.tm_year && then.tm_yday == yday.tm_yday)
        return "Yesterday, " + clock;
    if (then.tm_year == today.tm_year)
        return timeString(modified, "%b ") + std::to_string(then.tm_mday) + ", " + clock;
    return timeString(modified, "%b ") + std::to_string(then.tm_mday) + ", " + std::to_string(then.tm_year + 1900);
}

std::string MediaLibrary::formatSize(int64_t bytes)
{
    if (bytes < 0)
        bytes = 0;
    char buffer[64];
    if (bytes < 1024) {
        std::snprintf(buffer, sizeof(buffer), "%lld B", static_cast<long long>(bytes));
    } else if (bytes < 1024 * 1024) {
        std::snprintf(buffer, sizeof(buffer), "%.0f KB", double(bytes) / 1024.0);
    } else if (bytes < 1024LL * 1024 * 1024) {
        std::snprintf(buffer, sizeof(buffer), "%.1f MB", double(bytes) / (1024.0 * 1024.0));
    } else {
        std::snprintf(buffer, sizeof(buffer), "%.2f GB", double(bytes) / (1024.0 * 1024.0 * 1024.0));
    }
    return buffer;
}

std::string MediaLibrary::formatDuration(double seconds)
{
    const int total = std::max(0, int(std::lround(seconds)));
    const int hours = total / 3600;
    const int minutes = (total % 3600) / 60;
    const int secs = total % 60;
    char buffer[32];
    if (hours > 0)
        std::snprintf(buffer, sizeof(buffer), "%d:%02d:%02d", hours, minutes, secs);
    else
        std::snprintf(buffer, sizeof(buffer), "%d:%02d", minutes, secs);
    return buffer;
}

} // namespace cameraapp
