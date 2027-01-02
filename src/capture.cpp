// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#include "capture.h"

#include "aviwriter.h"
#include "imageops.h"

#include "base/event_loop.h"
#include "ui/bitmap.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <dirent.h>
#include <fcntl.h>
#include <filesystem>
#include <linux/videodev2.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

using cutefish::ui::Bitmap;

namespace cameraapp {

namespace {

constexpr int kPreviewMaxWidth = 1024;
constexpr int kPreviewMaxHeight = 576;
// The preview is published at 15 frames a second, which is smooth for a
// viewfinder and leaves the camera's frames for an active photo or
// recording untouched.
constexpr auto kPreviewInterval = std::chrono::milliseconds(66);
constexpr size_t kBufferCount = 4;
// A still is the average of a short burst of frames. Sensor noise changes
// every frame while the scene stays put, so averaging cleans up the grain
// without touching edges in the scene.
constexpr int kPhotoBurstFrames = 6;
constexpr int kPhotoBurstMinFrames = 2;
constexpr auto kPhotoBurstDuration = std::chrono::milliseconds(260);
// Preview temporal denoise: still pixels keep most of the previous smoothed
// value, while pixels that changed enough follow the new frame immediately so
// movement does not leave a trail.
constexpr int kDenoiseNewWeight = 76; // out of 256, about 0.30
constexpr int kDenoiseQuiet = 18;     // luma difference treated as noise
constexpr int kDenoiseMoving = 56;    // luma difference where the new frame wins

inline int lumaOf(uint32_t pixel)
{
    return (54 * int((pixel >> 16) & 0xFF) + 183 * int((pixel >> 8) & 0xFF) + 19 * int(pixel & 0xFF)) >> 8;
}

bool isYuvFormat(uint32_t format)
{
    return format == V4L2_PIX_FMT_YUYV || format == V4L2_PIX_FMT_UYVY || format == V4L2_PIX_FMT_YVYU;
}

bool isJpegFormat(uint32_t format)
{
    return format == V4L2_PIX_FMT_MJPEG || format == V4L2_PIX_FMT_JPEG;
}

bool isSupportedPixelFormat(uint32_t format)
{
    return isJpegFormat(format) || isYuvFormat(format);
}

std::string fromFixed(const unsigned char* data, size_t capacity)
{
    size_t length = 0;
    while (length < capacity && data[length] != 0)
        ++length;
    std::string out(reinterpret_cast<const char*>(data), length);
    while (!out.empty() && (out.back() == ' ' || out.back() == '\t' || out.back() == '\n'))
        out.pop_back();
    size_t start = 0;
    while (start < out.size() && (out[start] == ' ' || out[start] == '\t'))
        ++start;
    return out.substr(start);
}

bool hasCaptureCapability(const v4l2_capability& capability)
{
    uint32_t caps = capability.capabilities;
    if ((caps & V4L2_CAP_DEVICE_CAPS) && capability.device_caps)
        caps = capability.device_caps;
    return (caps & V4L2_CAP_VIDEO_CAPTURE) && (caps & V4L2_CAP_STREAMING);
}

bool deviceHasSupportedFormat(int fd)
{
    for (uint32_t index = 0;; ++index) {
        v4l2_fmtdesc desc{};
        desc.index = index;
        desc.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        if (ioctl(fd, VIDIOC_ENUM_FMT, &desc) < 0)
            break;
        if (isSupportedPixelFormat(desc.pixelformat))
            return true;
    }
    return false;
}

int videoNodeNumber(const std::string& name)
{
    if (!name.starts_with("video"))
        return -1;
    if (name.size() == 5)
        return -1;
    int value = 0;
    for (size_t i = 5; i < name.size(); ++i) {
        if (name[i] < '0' || name[i] > '9')
            return -1;
        value = value * 10 + (name[i] - '0');
        if (value > 100000)
            return -1;
    }
    return value;
}

std::vector<std::pair<int, int>> fallbackSizes(bool highResolution)
{
    if (highResolution)
        return {{1280, 720}, {1024, 768}, {800, 600}, {640, 480}, {1920, 1080}};
    return {{640, 480}, {800, 600}, {320, 240}, {1280, 720}};
}

// The frame sizes a format offers, best first: the preferred resolution,
// then the largest at or below it, then the smallest above it, keeping 16:9
// when there is a choice.
std::vector<std::pair<int, int>> frameSizeCandidates(int fd, uint32_t format, bool highResolution)
{
    std::vector<std::pair<int, int>> sizes;
    for (uint32_t index = 0;; ++index) {
        v4l2_frmsizeenum size{};
        size.index = index;
        size.pixel_format = format;
        if (ioctl(fd, VIDIOC_ENUM_FRAMESIZES, &size) < 0)
            break;
        if (size.type == V4L2_FRMSIZE_TYPE_DISCRETE) {
            sizes.emplace_back(int(size.discrete.width), int(size.discrete.height));
            continue;
        }
        const uint32_t minW = size.stepwise.min_width;
        const uint32_t maxW = size.stepwise.max_width;
        const uint32_t minH = size.stepwise.min_height;
        const uint32_t maxH = size.stepwise.max_height;
        for (const auto& candidate : fallbackSizes(highResolution)) {
            const int w = std::clamp(candidate.first, int(minW), int(maxW));
            const int h = std::clamp(candidate.second, int(minH), int(maxH));
            sizes.emplace_back(w, h);
        }
        const int stepW = int(std::max(1u, size.stepwise.step_width));
        const int stepH = int(std::max(1u, size.stepwise.step_height));
        const int targetW = highResolution ? 1280 : 640;
        const int targetH = highResolution ? 720 : 480;
        if (targetW >= int(minW) && targetW <= int(maxW) && targetH >= int(minH) && targetH <= int(maxH)) {
            const int w = int(minW) + ((targetW - int(minW)) / stepW) * stepW;
            const int h = int(minH) + ((targetH - int(minH)) / stepH) * stepH;
            sizes.emplace_back(w, h);
        }
        sizes.emplace_back(int(maxW), int(maxH));
        break;
    }
    if (sizes.empty())
        sizes = fallbackSizes(highResolution);

    const double targetArea = highResolution ? 1280.0 * 720.0 : 640.0 * 480.0;
    const double targetAspect = highResolution ? 16.0 / 9.0 : 4.0 / 3.0;
    const double maxArea = highResolution ? 1920.0 * 1200.0 : 1280.0 * 960.0;
    const int targetW = highResolution ? 1280 : 640;
    const int targetH = highResolution ? 720 : 480;
    const auto score = [&](const std::pair<int, int>& s) {
        const double area = double(s.first) * double(s.second);
        const double aspect = double(s.first) / double(std::max(1, s.second));
        double value = area > targetArea ? (area - targetArea) * 0.002 : (targetArea - area) * 0.0005;
        if (area > maxArea)
            value += 100000.0;
        value += std::fabs(std::log(aspect / targetAspect)) * 500.0;
        value += std::fabs(double(s.first - targetW)) * 0.01 + std::fabs(double(s.second - targetH)) * 0.01;
        return value;
    };
    std::sort(sizes.begin(), sizes.end(), [&](const auto& a, const auto& b) { return score(a) < score(b); });
    sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());
    return sizes;
}

std::string basenameOf(const std::string& path)
{
    return std::filesystem::path(path).filename().string();
}

} // namespace

std::string defaultCameraName(const CameraInfo& camera)
{
    if (!camera.name.empty())
        return camera.name;
    return "Camera";
}

std::string SessionInfo::summary() const
{
    if (width <= 0 || height <= 0)
        return {};
    char buffer[96];
    std::snprintf(buffer, sizeof(buffer), "%d × %d · %.0f fps", width, height, fps);
    return buffer;
}

std::vector<CameraInfo> enumerateCameras()
{
    std::vector<std::string> nodes;
    if (DIR* dir = opendir("/dev")) {
        while (dirent* entry = readdir(dir)) {
            const std::string name = entry->d_name;
            if (videoNodeNumber(name) >= 0)
                nodes.push_back(name);
        }
        closedir(dir);
    }
    std::sort(nodes.begin(), nodes.end(), [](const std::string& a, const std::string& b) {
        return videoNodeNumber(a) < videoNodeNumber(b);
    });

    std::vector<CameraInfo> cameras;
    std::vector<std::string> seenBuses;
    for (const std::string& node : nodes) {
        const std::string path = "/dev/" + node;
        const int fd = ::open(path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        v4l2_capability capability{};
        const bool queried = ioctl(fd, VIDIOC_QUERYCAP, &capability) == 0;
        const bool usable = queried && hasCaptureCapability(capability) && deviceHasSupportedFormat(fd);
        const std::string bus = queried ? fromFixed(capability.bus_info, sizeof(capability.bus_info)) : std::string();
        std::string name = queried ? fromFixed(capability.card, sizeof(capability.card)) : std::string();
        ::close(fd);
        if (!usable)
            continue;
        // One webcam can expose several capture nodes on the same bus; list it once.
        if (!bus.empty() && std::find(seenBuses.begin(), seenBuses.end(), bus) != seenBuses.end())
            continue;
        if (!bus.empty())
            seenBuses.push_back(bus);
        if (name.empty())
            name = "Camera " + node.substr(5);
        cameras.push_back({path, name, bus});
    }
    return cameras;
}

CaptureSession::CaptureSession() = default;

CaptureSession::~CaptureSession()
{
    m_alive->store(false);
    close();
}

void CaptureSession::releaseDevice()
{
    if (m_fd >= 0) {
        int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        ioctl(m_fd, VIDIOC_STREAMOFF, &type);
    }
    for (Buffer& buffer : m_buffers) {
        if (buffer.start && buffer.start != MAP_FAILED)
            munmap(buffer.start, buffer.length);
    }
    m_buffers.clear();
    if (m_fd >= 0)
        ::close(m_fd);
    m_fd = -1;
    m_pixelFormat = 0;
    m_stride = 0;
}

bool CaptureSession::open(const CameraInfo& camera, SessionOptions options, std::string* error)
{
    close();
    m_camera = camera;
    m_options = std::move(options);
    m_photoQuality.store(std::clamp(m_options.photoQuality, 1, 100));
    m_stop.store(false);
    m_open.store(false);
    m_recording.store(false);
    m_loop = {};
    if (auto* loop = cutefish::base::EventLoop::current())
        m_loop = loop->handle();

    {
        std::lock_guard lock(m_commandMutex);
        m_photoQueue.clear();
        m_recordPath.clear();
        m_recordStartRequested = false;
        m_recordStopRequested = false;
    }
    {
        std::lock_guard lock(m_frameMutex);
        m_latestFrame.reset();
        m_notifyPending = false;
    }
    m_activeVideoPath.clear();
    m_activeThumbPath.clear();
    m_thumbSaved = false;
    m_avi.reset();
    m_recycleFrames.clear();
    m_lastPreview = {};
    m_photoBatch.clear();
    m_photoAccum.clear();
    m_photoWidth = 0;
    m_photoHeight = 0;
    m_photoFrames = 0;
    m_photoStart = {};
    m_previewHistory.clear();
    m_previewHistoryWidth = 0;
    m_previewHistoryHeight = 0;

    std::string failure;
    if (!openV4l2(camera, &failure)) {
        releaseDevice();
        if (error)
            *error = failure;
        return false;
    }
    m_open.store(true);
    m_thread = std::thread([this] { runV4l2(); });
    return true;
}

void CaptureSession::close()
{
    m_stop.store(true);
    if (m_thread.joinable())
        m_thread.join();
    releaseDevice();
    m_open.store(false);
    m_recording.store(false);
    m_avi.reset();
    m_recycleFrames.clear();
    m_lastPreview = {};
    m_photoBatch.clear();
    m_photoAccum.clear();
    m_photoWidth = 0;
    m_photoHeight = 0;
    m_photoFrames = 0;
    m_photoStart = {};
    m_previewHistory.clear();
    m_previewHistoryWidth = 0;
    m_previewHistoryHeight = 0;
    {
        std::lock_guard lock(m_commandMutex);
        m_photoQueue.clear();
        m_recordStartRequested = false;
        m_recordStopRequested = false;
        m_recordPath.clear();
    }
    {
        std::lock_guard lock(m_frameMutex);
        m_latestFrame.reset();
        m_notifyPending = false;
    }
}

bool CaptureSession::openV4l2(const CameraInfo& camera, std::string* error)
{
    auto fail = [&](const std::string& message) {
        if (error)
            *error = message;
        return false;
    };

    const int fd = ::open(camera.path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        if (errno == EBUSY)
            return fail("The camera is in use by another application");
        if (errno == EACCES)
            return fail("Permission denied opening the camera");
        return fail("Cannot open the camera: " + std::string(std::strerror(errno)));
    }
    m_fd = fd;

    v4l2_capability capability{};
    if (ioctl(fd, VIDIOC_QUERYCAP, &capability) < 0)
        return fail("This device is not a V4L2 camera");
    if (!hasCaptureCapability(capability))
        return fail("This device cannot capture video");

    bool hasMjpeg = false;
    bool hasJpeg = false;
    bool hasYuv = false;
    for (uint32_t index = 0;; ++index) {
        v4l2_fmtdesc desc{};
        desc.index = index;
        desc.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        if (ioctl(fd, VIDIOC_ENUM_FMT, &desc) < 0)
            break;
        hasMjpeg = hasMjpeg || desc.pixelformat == V4L2_PIX_FMT_MJPEG;
        hasJpeg = hasJpeg || desc.pixelformat == V4L2_PIX_FMT_JPEG;
        hasYuv = hasYuv || isYuvFormat(desc.pixelformat);
    }

    v4l2_format chosen{};
    bool found = false;
    const auto tryFormat = [&](uint32_t format, int width, int height, bool yuvFamily) {
        v4l2_format fmt{};
        fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        fmt.fmt.pix.width = uint32_t(width);
        fmt.fmt.pix.height = uint32_t(height);
        fmt.fmt.pix.pixelformat = format;
        fmt.fmt.pix.field = V4L2_FIELD_ANY;
        if (ioctl(fd, VIDIOC_S_FMT, &fmt) < 0)
            return false;
        const uint32_t got = fmt.fmt.pix.pixelformat;
        const bool supported = yuvFamily ? isYuvFormat(got) : (got == V4L2_PIX_FMT_MJPEG || got == V4L2_PIX_FMT_JPEG);
        if (!supported || fmt.fmt.pix.width < 160 || fmt.fmt.pix.height < 120)
            return false;
        chosen = fmt;
        return true;
    };

    if (hasMjpeg) {
        for (const auto& [width, height] : frameSizeCandidates(fd, V4L2_PIX_FMT_MJPEG, true)) {
            if (tryFormat(V4L2_PIX_FMT_MJPEG, width, height, false)) {
                found = true;
                break;
            }
        }
    }
    if (!found && hasJpeg) {
        for (const auto& [width, height] : frameSizeCandidates(fd, V4L2_PIX_FMT_JPEG, true)) {
            if (tryFormat(V4L2_PIX_FMT_JPEG, width, height, false)) {
                found = true;
                break;
            }
        }
    }
    if (!found && hasYuv) {
        for (const auto& [width, height] : frameSizeCandidates(fd, V4L2_PIX_FMT_YUYV, false)) {
            if (tryFormat(V4L2_PIX_FMT_YUYV, width, height, true)) {
                found = true;
                break;
            }
        }
    }
    if (!found)
        return fail("The camera offers no supported video format (MJPEG or YUYV)");

    m_pixelFormat = chosen.fmt.pix.pixelformat;
    const int width = int(chosen.fmt.pix.width);
    const int height = int(chosen.fmt.pix.height);
    if (isYuvFormat(m_pixelFormat))
        m_stride = std::max<int>(int(chosen.fmt.pix.bytesperline), width * 2);
    else
        m_stride = int(chosen.fmt.pix.bytesperline);

    double fps = 30.0;
    v4l2_streamparm parm{};
    parm.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    parm.parm.capture.timeperframe.numerator = 1;
    parm.parm.capture.timeperframe.denominator = 30;
    if (ioctl(fd, VIDIOC_S_PARM, &parm) == 0) {
        const auto& interval = parm.parm.capture.timeperframe;
        if (interval.numerator > 0 && interval.denominator > 0)
            fps = double(interval.denominator) / double(interval.numerator);
    } else {
        v4l2_streamparm current{};
        current.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        if (ioctl(fd, VIDIOC_G_PARM, &current) == 0) {
            const auto& interval = current.parm.capture.timeperframe;
            if (interval.numerator > 0 && interval.denominator > 0)
                fps = double(interval.denominator) / double(interval.numerator);
        }
    }
    fps = std::clamp(fps, 1.0, 60.0);

    v4l2_requestbuffers request{};
    request.count = uint32_t(kBufferCount);
    request.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    request.memory = V4L2_MEMORY_MMAP;
    if (ioctl(fd, VIDIOC_REQBUFS, &request) < 0 || request.count == 0)
        return fail("The camera could not allocate capture buffers");
    m_buffers.resize(request.count);
    for (uint32_t i = 0; i < request.count; ++i) {
        v4l2_buffer buffer{};
        buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buffer.memory = V4L2_MEMORY_MMAP;
        buffer.index = i;
        if (ioctl(fd, VIDIOC_QUERYBUF, &buffer) < 0)
            return fail("The camera's capture buffers are unavailable");
        void* memory = mmap(nullptr, buffer.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, buffer.m.offset);
        if (memory == MAP_FAILED) {
            m_buffers[i].start = nullptr;
            m_buffers[i].length = 0;
            return fail("Cannot map the camera's capture buffers");
        }
        m_buffers[i].start = memory;
        m_buffers[i].length = buffer.length;
    }
    for (uint32_t i = 0; i < request.count; ++i) {
        v4l2_buffer buffer{};
        buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buffer.memory = V4L2_MEMORY_MMAP;
        buffer.index = i;
        if (ioctl(fd, VIDIOC_QBUF, &buffer) < 0)
            return fail("Cannot queue the camera's capture buffers");
    }
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (ioctl(fd, VIDIOC_STREAMON, &type) < 0)
        return fail("Cannot start the camera's video stream");

    std::string name = fromFixed(capability.card, sizeof(capability.card));
    if (name.empty())
        name = camera.name;
    m_info = {};
    m_info.width = width;
    m_info.height = height;
    m_info.fps = fps;
    m_info.format = fourccName(m_pixelFormat);
    m_info.deviceName = name;
    return true;
}

void CaptureSession::requestPhoto(const std::string& path)
{
    if (path.empty())
        return;
    std::lock_guard lock(m_commandMutex);
    m_photoQueue.push_back(path);
}

void CaptureSession::startRecording(const std::string& path)
{
    if (path.empty())
        return;
    std::lock_guard lock(m_commandMutex);
    m_recordPath = path;
    m_recordStartRequested = true;
    m_recordStopRequested = false;
}

void CaptureSession::stopRecording()
{
    std::lock_guard lock(m_commandMutex);
    m_recordStopRequested = true;
}

Bitmap CaptureSession::previewBitmap(const Bitmap& full)
{
    if (full.isNull())
        return {};
    const double scale = std::min({1.0, double(kPreviewMaxWidth) / double(full.width()),
                                   double(kPreviewMaxHeight) / double(full.height())});
    if (scale >= 0.999)
        return full;
    const int width = std::max(1, int(std::lround(full.width() * scale)));
    const int height = std::max(1, int(std::lround(full.height() * scale)));
    return full.scaled(width, height, true);
}

void CaptureSession::publishPreview(const Bitmap& bitmap, uint64_t sequence)
{
    if (bitmap.isNull())
        return;
    std::shared_ptr<PreviewFrame> frame;
    for (const auto& candidate : m_recycleFrames) {
        if (candidate.use_count() == 1) {
            frame = candidate;
            break;
        }
    }
    if (!frame) {
        frame = std::make_shared<PreviewFrame>();
        if (m_recycleFrames.size() < 3)
            m_recycleFrames.push_back(frame);
    }
    const int width = bitmap.width();
    const int height = bitmap.height();
    frame->width = width;
    frame->height = height;
    frame->sequence = sequence;
    const size_t count = size_t(width) * size_t(height);
    frame->pixels.resize(count);
    const bool historyValid = m_previewHistoryWidth == width && m_previewHistoryHeight == height &&
                              m_previewHistory.size() == count;
    if (!historyValid) {
        m_previewHistory.resize(count);
        m_previewHistoryWidth = width;
        m_previewHistoryHeight = height;
    }
    const bool mirror = m_mirrorPreview.load();
    for (int y = 0; y < height; ++y) {
        uint32_t* out = frame->pixels.data() + size_t(y) * size_t(width);
        uint32_t* history = m_previewHistory.data() + size_t(y) * size_t(width);
        const auto* source = reinterpret_cast<const uint32_t*>(bitmap.constScanLine(y));
        if (!historyValid) {
            std::memcpy(history, source, size_t(width) * sizeof(uint32_t));
            std::memcpy(out, source, size_t(width) * sizeof(uint32_t));
        } else {
            for (int x = 0; x < width; ++x) {
                const uint32_t current = source[x];
                const uint32_t previous = history[x];
                int difference = lumaOf(current) - lumaOf(previous);
                if (difference < 0)
                    difference = -difference;
                int weight = kDenoiseNewWeight;
                if (difference >= kDenoiseMoving) {
                    weight = 256;
                } else if (difference > kDenoiseQuiet) {
                    weight += (difference - kDenoiseQuiet) * (256 - kDenoiseNewWeight) /
                              (kDenoiseMoving - kDenoiseQuiet);
                }
                const int keep = 256 - weight;
                const int r = (int((previous >> 16) & 0xFF) * keep + int((current >> 16) & 0xFF) * weight + 128) >> 8;
                const int g = (int((previous >> 8) & 0xFF) * keep + int((current >> 8) & 0xFF) * weight + 128) >> 8;
                const int b = (int(previous & 0xFF) * keep + int(current & 0xFF) * weight + 128) >> 8;
                const uint32_t smoothed = 0xFF000000u | (uint32_t(r) << 16) | (uint32_t(g) << 8) | uint32_t(b);
                history[x] = smoothed;
                out[x] = smoothed;
            }
        }
        if (mirror)
            std::reverse(out, out + width);
    }
    bool notify = false;
    {
        std::lock_guard lock(m_frameMutex);
        m_latestFrame = frame;
        if (!m_notifyPending) {
            m_notifyPending = true;
            notify = true;
        }
    }
    if (notify)
        post([this] { deliverFrame(); });
}

void CaptureSession::deliverFrame()
{
    std::shared_ptr<const PreviewFrame> frame;
    {
        std::lock_guard lock(m_frameMutex);
        frame = std::move(m_latestFrame);
        m_notifyPending = false;
    }
    if (frame && onFrame)
        onFrame(frame);
}

bool CaptureSession::hasCaptureRequests()
{
    if (!m_photoBatch.empty())
        return true;
    std::lock_guard lock(m_commandMutex);
    return !m_photoQueue.empty() || m_recordStartRequested;
}

void CaptureSession::accumulatePhotoFrame(const Bitmap& frame)
{
    const int width = frame.width();
    const int height = frame.height();
    for (int y = 0; y < height; ++y) {
        const uint8_t* in = frame.constScanLine(y);
        uint16_t* out = m_photoAccum.data() + size_t(y) * size_t(width) * 3;
        for (int x = 0; x < width; ++x) {
            out[x * 3 + 0] += in[x * 4 + 2]; // R
            out[x * 3 + 1] += in[x * 4 + 1]; // G
            out[x * 3 + 2] += in[x * 4 + 0]; // B
        }
    }
}

Bitmap CaptureSession::averagedPhotoFrame() const
{
    if (m_photoFrames <= 0 || m_photoWidth <= 0 || m_photoHeight <= 0 || m_photoAccum.empty())
        return {};
    Bitmap bitmap(m_photoWidth, m_photoHeight, Bitmap::Format::Argb32Premultiplied);
    if (bitmap.isNull())
        return {};
    const uint16_t half = uint16_t(m_photoFrames / 2);
    const uint16_t count = uint16_t(m_photoFrames);
    for (int y = 0; y < m_photoHeight; ++y) {
        const uint16_t* in = m_photoAccum.data() + size_t(y) * size_t(m_photoWidth) * 3;
        uint8_t* out = bitmap.scanLine(y);
        for (int x = 0; x < m_photoWidth; ++x) {
            out[x * 4 + 2] = uint8_t((in[x * 3 + 0] + half) / count); // R
            out[x * 4 + 1] = uint8_t((in[x * 3 + 1] + half) / count); // G
            out[x * 4 + 0] = uint8_t((in[x * 3 + 2] + half) / count); // B
            out[x * 4 + 3] = 255;
        }
    }
    if (m_mirrorPreview.load())
        mirrorHorizontally(bitmap);
    return bitmap;
}

void CaptureSession::fail(const std::string& message)
{
    post([this, message] {
        if (onError)
            onError(message);
    });
}

void CaptureSession::onV4l2Frame(const uint8_t* data, size_t size, uint32_t sequence, bool wantPreview)
{
    if (!data || size == 0)
        return;

    if (isJpegFormat(m_pixelFormat)) {
        const std::string_view bytes(reinterpret_cast<const char*>(data), size);
        if (wantPreview) {
            // Decoding at full size and letting the ImageView scale the
            // picture on the GPU is several times faster than asking the
            // decoder to shrink it on the CPU.
            Bitmap preview = Bitmap::decode(bytes);
            if (!preview.isNull())
                publishPreview(preview, sequence);
        }
        const std::string_view rawJpeg = trimJpeg(bytes);
        handleCaptures([&] { return Bitmap::decode(bytes); }, rawJpeg);
        return;
    }

    if (isYuvFormat(m_pixelFormat)) {
        Bitmap full;
        const auto fullFrame = [&]() -> Bitmap {
            if (full.isNull())
                full = bitmapFromYuv(data, size, m_stride, m_info.width, m_info.height, m_pixelFormat);
            return full;
        };
        if (wantPreview) {
            Bitmap picture = fullFrame();
            if (picture.isNull())
                return;
            publishPreview(previewBitmap(picture), sequence);
        }
        handleCaptures(fullFrame, {});
        return;
    }
}

void CaptureSession::runV4l2()
{
    const int fd = m_fd;
    uint64_t fallbackSequence = 0;
    while (!m_stop.load()) {
        pollfd descriptor{};
        descriptor.fd = fd;
        descriptor.events = POLLIN;
        const int ready = poll(&descriptor, 1, 150);
        if (ready < 0) {
            if (errno == EINTR)
                continue;
            finishActiveRecording();
            fail("Lost connection to the camera");
            m_open.store(false);
            return;
        }
        if (ready == 0)
            continue;
        if (descriptor.revents & POLLNVAL) {
            finishActiveRecording();
            fail("The camera was disconnected");
            m_open.store(false);
            return;
        }
        if (descriptor.revents & (POLLERR | POLLHUP)) {
            finishActiveRecording();
            fail("The camera was disconnected");
            m_open.store(false);
            return;
        }
        if (!(descriptor.revents & POLLIN))
            continue;

        v4l2_buffer buffer{};
        buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buffer.memory = V4L2_MEMORY_MMAP;
        if (ioctl(fd, VIDIOC_DQBUF, &buffer) < 0) {
            if (errno == EAGAIN || errno == EINTR)
                continue;
            finishActiveRecording();
            fail("Lost connection to the camera");
            m_open.store(false);
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        const bool capturing = m_recording.load() || hasCaptureRequests();
        const bool previewDue = m_lastPreview.time_since_epoch().count() == 0 || now - m_lastPreview >= kPreviewInterval;
        if (capturing || previewDue) {
            if (previewDue)
                m_lastPreview = now;
            if (buffer.index < m_buffers.size()) {
                const Buffer& mapped = m_buffers[buffer.index];
                const size_t used = std::min<size_t>(buffer.bytesused, mapped.length);
                const uint32_t sequence = buffer.sequence ? buffer.sequence : uint32_t(++fallbackSequence);
                onV4l2Frame(static_cast<const uint8_t*>(mapped.start), used, sequence, previewDue);
            }
        }
        if (ioctl(fd, VIDIOC_QBUF, &buffer) < 0) {
            finishActiveRecording();
            fail("Lost connection to the camera");
            m_open.store(false);
            return;
        }
    }

    finishActiveRecording();
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    ioctl(fd, VIDIOC_STREAMOFF, &type);
}

void CaptureSession::finishActiveRecording(const std::string& failure)
{
    if (!m_recording.load())
        return;
    m_recording.store(false);
    const std::string path = m_activeVideoPath;
    m_activeVideoPath.clear();
    m_activeThumbPath.clear();
    m_thumbSaved = false;
    {
        std::lock_guard lock(m_commandMutex);
        m_recordStartRequested = false;
        m_recordStopRequested = false;
    }
    std::string error = failure;
    if (m_avi) {
        if (!m_avi->finish() && error.empty())
            error = m_avi->error();
        m_avi.reset();
    }
    if (path.empty())
        return;
    if (error.empty()) {
        post([this, path] {
            if (onVideoSaved)
                onVideoSaved(path);
        });
    } else {
        post([this, path, error] {
            if (onVideoError)
                onVideoError(path, error);
        });
    }
}

template<typename FullFn>
void CaptureSession::handleCaptures(FullFn fullFrame, std::string_view rawJpeg)
{
    std::optional<Bitmap> full;

    // Stills: average a short burst of frames so sensor noise averages out,
    // then write one JPEG per queued path.
    {
        std::lock_guard lock(m_commandMutex);
        while (!m_photoQueue.empty()) {
            m_photoBatch.push_back(std::move(m_photoQueue.front()));
            m_photoQueue.pop_front();
        }
    }
    if (!m_photoBatch.empty()) {
        if (!full)
            full = fullFrame();
        if (!full->isNull()) {
            const int width = full->width();
            const int height = full->height();
            if (m_photoFrames == 0 || width != m_photoWidth || height != m_photoHeight) {
                m_photoWidth = width;
                m_photoHeight = height;
                m_photoFrames = 0;
                m_photoStart = std::chrono::steady_clock::now();
                m_photoAccum.assign(size_t(width) * size_t(height) * 3, 0);
            }
            accumulatePhotoFrame(*full);
            ++m_photoFrames;
            const auto elapsed = std::chrono::steady_clock::now() - m_photoStart;
            const bool done = m_photoFrames >= kPhotoBurstFrames ||
                              (m_photoFrames >= kPhotoBurstMinFrames && elapsed >= kPhotoBurstDuration);
            if (done) {
                const Bitmap averaged = averagedPhotoFrame();
                const std::vector<std::string> photos = std::move(m_photoBatch);
                m_photoBatch.clear();
                m_photoFrames = 0;
                m_photoWidth = 0;
                m_photoHeight = 0;
                m_photoAccum.clear();
                std::string jpeg;
                if (!averaged.isNull())
                    jpeg = encodeJpeg(averaged, m_photoQuality.load());
                for (const std::string& path : photos) {
                    if (jpeg.empty() || !writeFile(path, jpeg)) {
                        post([this, path] {
                            if (onCaptureError)
                                onCaptureError(path, "Could not save the photo. Check that the folder is writable and has space.");
                        });
                    } else {
                        post([this, path] {
                            if (onPhotoSaved)
                                onPhotoSaved(path);
                        });
                    }
                }
            }
        }
    }

    // Recording: start on the first frame after the request, add frames
    // until stopRecording(), then write the index.
    bool startRequested = false;
    std::string startPath;
    {
        std::lock_guard lock(m_commandMutex);
        if (m_recordStartRequested && !m_recording.load()) {
            startRequested = true;
            startPath = m_recordPath;
            m_recordStartRequested = false;
        }
    }
    if (startRequested) {
        m_activeVideoPath = startPath;
        const std::string thumbName = basenameOf(startPath) + ".jpg";
        m_activeThumbPath = m_options.thumbnailDir.empty() ? std::string() : m_options.thumbnailDir + "/" + thumbName;
        m_thumbSaved = false;
        auto writer = std::make_unique<AviWriter>();
        if (!writer->open(startPath, m_info.width, m_info.height, int(std::lround(m_info.fps)))) {
            const std::string message = writer->error();
            m_activeVideoPath.clear();
            m_activeThumbPath.clear();
            {
                std::lock_guard lock(m_commandMutex);
                m_recordStopRequested = false;
            }
            post([this, startPath, message] {
                if (onVideoError)
                    onVideoError(startPath, "Could not start recording: " + message);
            });
        } else {
            m_avi = std::move(writer);
            m_recording.store(true);
        }
    }

    if (!m_recording.load() || !m_avi)
        return;

    bool stop = false;
    {
        std::lock_guard lock(m_commandMutex);
        stop = m_recordStopRequested;
    }
    if (stop) {
        finishActiveRecording();
        return;
    }

    std::string encoded;
    std::string_view jpeg = trimJpeg(rawJpeg);
    if (jpeg.empty()) {
        if (!full)
            full = fullFrame();
        if (!full->isNull()) {
            encoded = encodeJpeg(*full, m_options.videoQuality);
            jpeg = encoded;
        }
    }
    if (jpeg.empty())
        return;

    if (!m_avi->addJpegFrame(jpeg)) {
        const std::string message = m_avi->error();
        finishActiveRecording("Could not record video: " + message);
        return;
    }
    if (!m_thumbSaved && !m_activeThumbPath.empty()) {
        if (writeFile(m_activeThumbPath, jpeg))
            m_thumbSaved = true;
    }
}

} // namespace cameraapp
