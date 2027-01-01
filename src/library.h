// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

namespace cameraapp {

struct MediaItem
{
    std::string path;
    std::string name;
    // The picture the gallery shows: the photo itself, or a video's
    // first-frame thumbnail in the cache. Empty when there is none.
    std::string thumbPath;
    bool video = false;
    std::time_t modified = 0;
    int64_t bytes = 0;
    double durationSeconds = 0;
};

// The captures folder: scanning it, naming new files, and the small
// formatting helpers its cards use.
class MediaLibrary
{
public:
    static std::vector<MediaItem> scan(const std::string& folder, const std::string& thumbFolder);
    static bool remove(const MediaItem& item, const std::string& thumbFolder);
    static std::string videoThumbPath(const std::string& thumbFolder, const std::string& videoPath);

    // IMG_20270101_143205.jpg, VID_20270101_143205.avi, with a suffix when
    // that name is taken. `now` is local time.
    static std::string uniquePath(const std::string& folder, const std::string& prefix, const std::string& extension,
                                  std::time_t now);

    static double aviDuration(const std::string& path);
    static std::string formatWhen(std::time_t modified, std::time_t now);
    static std::string formatSize(int64_t bytes);
    static std::string formatDuration(double seconds);
};

} // namespace cameraapp
