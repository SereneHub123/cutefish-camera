// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "context.h"
#include "page.h"

#include "base/signal.h"
#include "base/timer.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace cameraapp {

class CaptureSession;
class ControlDock;
class PreviewCard;

// The camera: a large rounded viewfinder, the shutter and tools in a dock
// under it, and an empty state that helps when there is no camera. Photo
// and Video are chosen in the window's header.
class CameraPage : public Page
{
public:
    explicit CameraPage(PageContext& context);
    ~CameraPage() override;

    std::vector<HeaderAction> headerActions() override;
    void activated() override;
    void deactivated() override;

    // Photo or Video; the window's header switch calls this.
    void setVideoMode(bool video);
    bool isVideoMode() const { return m_mode == Mode::Video; }
    // Recording, counting down, or saving: the header's controls wait.
    bool isBusy() const { return m_recording || m_countdownRemaining > 0 || m_photoPending || m_videoStopping; }

    // The shutter's action, from the button or Space.
    void triggerShutter();
    // Escape: cancels the countdown, or stops a recording.
    void cancelOrStop();

    // Toolbar actions, also reachable by keys.
    void toggleMirror();
    void cycleTimer();
    void toggleGrid();
    void openRecent();

    // Header actions.
    void switchCamera();
    void retryCamera();
    void openDemoCamera();

    bool isRecording() const { return m_recording; }
    bool isCountingDown() const { return m_countdownRemaining > 0; }
    bool isConnected() const { return m_connected; }
    CameraInfo currentCamera() const { return m_current; }

protected:
    void layout() override;
    void paint(cutefish::ui::Painter& painter) override;

private:
    enum class Mode {
        Photo,
        Video,
    };

    void openCurrentCamera();
    void openCamera(const CameraInfo& camera);
    void closeCamera();
    void ensureFolders();
    std::vector<CameraInfo> cameraChoices() const;

    void updateToolbarFromSettings();
    void updateControls();
    void refreshRecent();

    void captureNow();
    void takePhotoNow();
    void startRecordingNow();
    void stopRecordingNow();
    void startCountdown();
    void cancelCountdown();
    void tickCountdown();
    void tickRecording();

    void onFrame(const std::shared_ptr<const PreviewFrame>& frame);
    void onError(const std::string& message);
    void onPhotoSaved(const std::string& path);
    void onCaptureError(const std::string& path, const std::string& error);
    void onVideoSaved(const std::string& path);
    void onVideoError(const std::string& path, const std::string& error);
    void showErrorState(const std::string& title, const std::string& body, bool demoAllowed);

    PageContext& m_context;
    std::shared_ptr<std::atomic<bool>> m_alive = std::make_shared<std::atomic<bool>>(true);
    std::unique_ptr<CaptureSession> m_session;
    PreviewCard* m_preview = nullptr;
    ControlDock* m_dock = nullptr;

    CameraInfo m_current;
    SessionInfo m_sessionInfo;
    bool m_connected = false;
    bool m_hasFrame = false;
    uint64_t m_generation = 0;
    Mode m_mode = Mode::Photo;

    bool m_photoPending = false;
    bool m_recording = false;
    bool m_videoStopping = false;
    std::chrono::steady_clock::time_point m_recordStart;
    int m_lastRecordSecond = -1;

    int m_countdownRemaining = 0;
    int m_countdownTotal = 0;
    cutefish::base::Timer m_countdownTimer;
    cutefish::base::Timer m_recordTimer;

    cutefish::base::Subscription m_settingsSub;
    cutefish::base::Subscription m_camerasSub;
    cutefish::base::Subscription m_librarySub;
};

} // namespace cameraapp
