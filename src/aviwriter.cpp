// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#include "aviwriter.h"

#include <algorithm>
#include <cmath>

namespace cameraapp {

namespace {

constexpr uint32_t kMoviListOffset = 212;
constexpr uint32_t kMoviSizeOffset = 216;
constexpr uint32_t kMoviFourccOffset = 220;
constexpr uint32_t kFirstChunkOffset = 224;
constexpr uint32_t kAvihTotalFrames = 48;
constexpr uint32_t kAvihMaxBytesPerSec = 36;
constexpr uint32_t kAvihSuggestedBuffer = 60;
constexpr uint32_t kStrhLength = 140;
constexpr uint32_t kStrhSuggestedBuffer = 144;

void put16(std::string& out, uint16_t v)
{
    out.push_back(char(v & 0xFF));
    out.push_back(char((v >> 8) & 0xFF));
}

void put32(std::string& out, uint32_t v)
{
    out.push_back(char(v & 0xFF));
    out.push_back(char((v >> 8) & 0xFF));
    out.push_back(char((v >> 16) & 0xFF));
    out.push_back(char((v >> 24) & 0xFF));
}

void putFourcc(std::string& out, const char (&tag)[5])
{
    out.append(tag, 4);
}

} // namespace

AviWriter::AviWriter() = default;

AviWriter::~AviWriter()
{
    if (m_open)
        finish();
}

bool AviWriter::open(const std::string& path, int width, int height, int fps)
{
    if (m_open)
        finish();
    m_path = path;
    m_width = std::clamp(width, 16, 8192);
    m_height = std::clamp(height, 16, 8192);
    m_fps = std::clamp(fps, 1, 120);
    m_maxFrame = 0;
    m_index.clear();
    m_error.clear();

    m_out.open(path, std::ios::binary | std::ios::trunc);
    if (!m_out) {
        m_error = "cannot create " + path;
        return false;
    }
    m_open = writeHeader();
    if (!m_open) {
        m_out.close();
        std::remove(path.c_str());
    }
    return m_open;
}

bool AviWriter::writeHeader()
{
    std::string h;
    h.reserve(kFirstChunkOffset);

    putFourcc(h, "RIFF");
    put32(h, 0); // patched in finish()
    putFourcc(h, "AVI ");

    // hdrl: MainAVIHeader and one video stream.
    putFourcc(h, "LIST");
    put32(h, 192);
    putFourcc(h, "hdrl");

    putFourcc(h, "avih");
    put32(h, 56);
    put32(h, uint32_t(std::lround(1000000.0 / double(m_fps)))); // dwMicroSecPerFrame
    put32(h, 0);                                               // dwMaxBytesPerSec, patched later
    put32(h, 0);                                               // dwPaddingGranularity
    put32(h, 0x00000110);                                      // AVIF_HASINDEX | AVIF_ISINTERLEAVED
    put32(h, 0);                                               // dwTotalFrames, patched later
    put32(h, 0);                                               // dwInitialFrames
    put32(h, 1);                                               // dwStreams
    put32(h, 0);                                               // dwSuggestedBufferSize, patched later
    put32(h, uint32_t(m_width));
    put32(h, uint32_t(m_height));
    for (int i = 0; i < 4; ++i)
        put32(h, 0);

    putFourcc(h, "LIST");
    put32(h, 116);
    putFourcc(h, "strl");

    putFourcc(h, "strh");
    put32(h, 56);
    putFourcc(h, "vids");
    putFourcc(h, "MJPG");
    put32(h, 0);              // dwFlags
    put16(h, 0);              // wPriority
    put16(h, 0);              // wLanguage
    put32(h, 0);              // dwInitialFrames
    put32(h, 1);              // dwScale
    put32(h, uint32_t(m_fps)); // dwRate
    put32(h, 0);              // dwStart
    put32(h, 0);              // dwLength, patched later
    put32(h, 0);              // dwSuggestedBufferSize, patched later
    put32(h, 0xFFFFFFFFu);    // dwQuality: default
    put32(h, 0);              // dwSampleSize
    put16(h, 0);              // rcFrame.left
    put16(h, 0);              // rcFrame.top
    put16(h, uint16_t(m_width));
    put16(h, uint16_t(m_height));

    putFourcc(h, "strf");
    put32(h, 40);
    put32(h, 40);                       // biSize
    put32(h, uint32_t(m_width));        // biWidth
    put32(h, uint32_t(m_height));       // biHeight
    put16(h, 1);                        // biPlanes
    put16(h, 24);                       // biBitCount
    putFourcc(h, "MJPG");               // biCompression
    put32(h, uint32_t(m_width) * uint32_t(m_height) * 3); // biSizeImage
    put32(h, 0);                        // biXPelsPerMeter
    put32(h, 0);                        // biYPelsPerMeter
    put32(h, 0);                        // biClrUsed
    put32(h, 0);                        // biClrImportant

    // movi list; its size is patched in finish().
    putFourcc(h, "LIST");
    put32(h, 0);
    putFourcc(h, "movi");

    if (h.size() != kFirstChunkOffset) {
        m_error = "internal AVI header size mismatch";
        return false;
    }
    m_out.write(h.data(), std::streamsize(h.size()));
    if (!m_out) {
        m_error = "cannot write AVI header";
        return false;
    }
    return true;
}

bool AviWriter::addJpegFrame(std::string_view jpeg)
{
    if (!m_open)
        return false;
    if (jpeg.empty() || jpeg.size() > 0x7FFFFFFFu) {
        m_error = "invalid video frame";
        return false;
    }
    const std::streampos chunkPos = m_out.tellp();
    if (chunkPos < 0 || uint64_t(chunkPos) > 0xFFFFFFFFull) {
        m_error = "video file too large for AVI 1.0";
        return false;
    }
    std::string tag;
    putFourcc(tag, "00dc");
    put32(tag, uint32_t(jpeg.size()));
    m_out.write(tag.data(), std::streamsize(tag.size()));
    m_out.write(jpeg.data(), std::streamsize(jpeg.size()));
    if (jpeg.size() & 1u)
        m_out.put('\0');
    if (!m_out) {
        m_error = "cannot write video frame";
        return false;
    }

    IndexEntry entry;
    entry.offset = uint32_t(uint64_t(chunkPos) - kMoviFourccOffset);
    entry.size = uint32_t(jpeg.size());
    m_index.push_back(entry);
    m_maxFrame = std::max(m_maxFrame, entry.size);
    return true;
}

void AviWriter::patch32(uint32_t offset, uint32_t value)
{
    m_out.seekp(std::streamoff(offset));
    std::string bytes;
    put32(bytes, value);
    m_out.write(bytes.data(), 4);
}

bool AviWriter::finish()
{
    if (!m_open)
        return true;
    m_open = false;

    const std::streampos moviEnd = m_out.tellp();
    if (moviEnd < 0) {
        m_error = "cannot finalize video";
        return false;
    }

    std::string indexChunk;
    indexChunk.reserve(8 + m_index.size() * 16);
    putFourcc(indexChunk, "idx1");
    put32(indexChunk, uint32_t(m_index.size() * 16));
    for (const IndexEntry& entry : m_index) {
        putFourcc(indexChunk, "00dc");
        put32(indexChunk, 0x00000010); // AVIIF_KEYFRAME
        put32(indexChunk, entry.offset);
        put32(indexChunk, entry.size);
    }
    m_out.write(indexChunk.data(), std::streamsize(indexChunk.size()));
    if (!m_out) {
        m_error = "cannot write video index";
        return false;
    }

    const std::streampos fileEnd = m_out.tellp();
    const uint32_t moviSize = uint32_t(uint64_t(moviEnd) - (kMoviFourccOffset));
    const uint32_t riffSize = uint32_t(uint64_t(fileEnd) - 8);
    const uint32_t frames = uint32_t(m_index.size());
    const uint32_t maxFrame = m_maxFrame;
    const uint32_t maxBytesPerSec = uint32_t(double(maxFrame) * double(m_fps));

    patch32(4, riffSize);
    patch32(kAvihMaxBytesPerSec, maxBytesPerSec);
    patch32(kAvihTotalFrames, frames);
    patch32(kAvihSuggestedBuffer, maxFrame);
    patch32(kStrhLength, frames);
    patch32(kStrhSuggestedBuffer, maxFrame);
    patch32(kMoviSizeOffset, moviSize);
    m_out.seekp(fileEnd);
    m_out.flush();
    const bool ok = bool(m_out);
    if (!ok)
        m_error = "cannot finalize video header";
    m_out.close();
    return ok;
}

} // namespace cameraapp
