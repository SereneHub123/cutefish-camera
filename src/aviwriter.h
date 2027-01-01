// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <cstdint>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace cameraapp {

// Writes a Motion JPEG AVI 1.0 file: a RIFF header with one video stream,
// `00dc` chunks written as frames arrive, and an `idx1` index at the end.
// Cutefish Video Player, mpv and browsers all play this without re-encoding.
class AviWriter
{
public:
    AviWriter();
    ~AviWriter();

    AviWriter(const AviWriter&) = delete;
    AviWriter& operator=(const AviWriter&) = delete;

    // Creates or truncates `path`; frames per second is clamped to 1..120.
    bool open(const std::string& path, int width, int height, int fps);
    // Appends one complete JPEG frame. False on a write error.
    bool addJpegFrame(std::string_view jpeg);
    // Writes the index and patches the sizes. Safe to call twice.
    bool finish();

    bool isOpen() const { return m_open; }
    uint32_t frameCount() const { return uint32_t(m_index.size()); }
    const std::string& error() const { return m_error; }

private:
    bool writeHeader();
    void patch32(uint32_t offset, uint32_t value);

    struct IndexEntry
    {
        uint32_t offset = 0;
        uint32_t size = 0;
    };

    std::ofstream m_out;
    std::string m_path;
    int m_width = 0;
    int m_height = 0;
    int m_fps = 30;
    uint32_t m_maxFrame = 0;
    bool m_open = false;
    std::string m_error;
    std::vector<IndexEntry> m_index;
};

} // namespace cameraapp
