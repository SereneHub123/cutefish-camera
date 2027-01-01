// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace cutefish::ui {
class Bitmap;
}

namespace cameraapp {

// Four packed YUV 4:2:2 orders webcams offer. `fourcc` is the V4L2 value.
cutefish::ui::Bitmap bitmapFromYuv(const uint8_t* data, size_t size, int stride, int width, int height, uint32_t fourcc);

// JPEG bytes from a Bitmap, through stb_image_write. Empty on failure.
std::string encodeJpeg(const cutefish::ui::Bitmap& bitmap, int quality);

// JPEG bytes decoded from a camera's MJPEG buffer with the toolkit, or empty.
std::string encodeJpegFromBitmap(const cutefish::ui::Bitmap& bitmap, int quality);

// Writes bytes atomically, creating the parent directory.
bool writeFile(const std::string& path, std::string_view bytes);

// True when the buffer starts like a JPEG; `trimJpeg` returns the bytes up
// to and including the last end-of-image marker.
bool isJpeg(std::string_view bytes);
std::string_view trimJpeg(std::string_view bytes);

// A frame of the synthetic demo camera: a dusk lake with drifting clouds
// and a shimmering sun, animated from the frame number.
cutefish::ui::Bitmap makeDemoFrame(uint64_t frameIndex, int width, int height);

// The MIME type / human format of a V4L2 fourcc, such as "MJPG" or "YUYV".
std::string fourccName(uint32_t fourcc);

} // namespace cameraapp
