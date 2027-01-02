// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "base/event_loop.h"
#include "ui/bitmap.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace cameraapp {

// A camera the app can open: a V4L2 capture node.
struct CameraInfo
{
    std::string path; // /dev/videoN
    std::string name; // the card's name
    std::string bus;  // the bus_info V4L2 reports
};

// Enumerates /dev/video* nodes that can capture video in a format we read.
std::vector<CameraInfo> enumerateCameras();
std::string defaultCameraName(const CameraInfo& camera);

// What opening a camera negotiated.
struct SessionInfo
{
    int width = 0;
    int height = 0;
    double fps = 30;
    std::string format; // "MJPG", "YUYV"
    std::string deviceName;
    std::string summary() const;
};

struct SessionOptions
{
    // Where a video's first-frame thumbnail is written, for the gallery.
    std::string thumbnailDir;
    int photoQuality = 92;
    int videoQuality = 85;
};

// One preview frame: 0xAARRGGBB pixels, premultiplied (opaque frames, so
// plain ARGB), already scaled down for display.
struct PreviewFrame
{
    int width = 0;
    int height = 0;
    std::vector<uint32_t> pixels;
    uint64_t sequence = 0;
};

// A running camera: opens a V4L2 device, captures frames on a thread of its
// own, publishes preview frames to the event loop, and writes stills (JPEG)
// and recordings (Motion JPEG AVI) on request.
class CaptureSession
{
public:
    CaptureSession();
    ~CaptureSession();

    CaptureSession(const CaptureSession&) = delete;
    CaptureSession& operator=(const CaptureSession&) = delete;

    // Opens `camera`; on failure fills `error` and leaves the session closed.
    // Call on the thread whose loop receives the callbacks.
    bool open(const CameraInfo& camera, SessionOptions options, std::string* error = nullptr);
    // Stops the capture thread, finishes any recording and releases the device.
    void close();

    bool isOpen() const { return m_open.load(); }
    bool isRecording() const { return m_recording.load(); }
    SessionInfo info() const { return m_info; }

    // Commands safe to call from any thread.
    void requestPhoto(const std::string& path);
    void startRecording(const std::string& path);
    void stopRecording();
    // Mirrors preview frames and saved photos left to right; recordings stay
    // as the camera saw them.
    void setMirrorPreview(bool mirrored) { m_mirrorPreview.store(mirrored); }
    bool mirrorPreview() const { return m_mirrorPreview.load(); }
    // JPEG quality for the next still, 1..100; takes effect without reopening.
    void setPhotoQuality(int quality) { m_photoQuality.store(std::clamp(quality, 1, 100)); }

    // Callbacks, called on the loop that opened the session.
    std::function<void(const std::shared_ptr<const PreviewFrame>&)> onFrame;
    // The camera failed or was unplugged; the session is no longer open.
    std::function<void(const std::string& message)> onError;
    std::function<void(const std::string& path)> onPhotoSaved;
    std::function<void(const std::string& path, const std::string& error)> onCaptureError;
    std::function<void(const std::string& path)> onVideoSaved;
    std::function<void(const std::string& path, const std::string& error)> onVideoError;

private:
    struct Buffer
    {
        void* start = nullptr;
        size_t length = 0;
    };

    bool openV4l2(const CameraInfo& camera, std::string* error);
    void releaseDevice();
    void runV4l2();
    void onV4l2Frame(const uint8_t* data, size_t size, uint32_t sequence, bool wantPreview);
    bool hasCaptureRequests();
    void accumulatePhotoFrame(const cutefish::ui::Bitmap& frame);
    cutefish::ui::Bitmap averagedPhotoFrame() const;
    void fail(const std::string& message);

    void publishPreview(const cutefish::ui::Bitmap& bitmap, uint64_t sequence);
    void deliverFrame();

    template<typename FullFn>
    void handleCaptures(FullFn fullFrame, std::string_view rawJpeg);
    void finishActiveRecording(const std::string& failure = {});

    static cutefish::ui::Bitmap previewBitmap(const cutefish::ui::Bitmap& full);

    template<typename Fn>
    void post(Fn&& fn)
    {
        auto alive = m_alive;
        m_loop.post([alive, fn = std::forward<Fn>(fn)]() mutable {
            if (alive->load())
                fn();
        });
    }

    cutefish::base::LoopHandle m_loop;
    std::shared_ptr<std::atomic<bool>> m_alive = std::make_shared<std::atomic<bool>>(true);

    CameraInfo m_camera;
    SessionOptions m_options;
    SessionInfo m_info;
    std::thread m_thread;
    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_open{false};
    std::atomic<bool> m_recording{false};
    std::atomic<bool> m_mirrorPreview{false};
    std::atomic<int> m_photoQuality{92};

    // V4L2 device state, set up before the capture thread starts and
    // released by close() after it is joined.
    int m_fd = -1;
    std::vector<Buffer> m_buffers;
    uint32_t m_pixelFormat = 0;
    int m_stride = 0;

    // Preview frames handed to the loop, newest wins. A few buffers are
    // reused so a running preview does not allocate a frame every time.
    std::mutex m_frameMutex;
    std::shared_ptr<const PreviewFrame> m_latestFrame;
    bool m_notifyPending = false;
    std::vector<std::shared_ptr<PreviewFrame>> m_recycleFrames;
    std::chrono::steady_clock::time_point m_lastPreview;
    // Previous denoised preview, kept for temporal noise reduction.
    std::vector<uint32_t> m_previewHistory;
    int m_previewHistoryWidth = 0;
    int m_previewHistoryHeight = 0;

    // Capture requests shared with the loop.
    std::mutex m_commandMutex;
    std::deque<std::string> m_photoQueue;
    std::string m_recordPath;
    bool m_recordStartRequested = false;
    bool m_recordStopRequested = false;

    // Recording state owned by the capture thread.
    std::string m_activeVideoPath;
    std::string m_activeThumbPath;
    bool m_thumbSaved = false;
    std::unique_ptr<class AviWriter> m_avi;

    // Photo burst state owned by the capture thread: successive frames are
    // summed channel by channel, then divided once the burst is done.
    std::vector<std::string> m_photoBatch;
    std::vector<uint16_t> m_photoAccum;
    int m_photoWidth = 0;
    int m_photoHeight = 0;
    int m_photoFrames = 0;
    std::chrono::steady_clock::time_point m_photoStart;
};

} // namespace cameraapp
