// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "base/settings.h"
#include "base/signal.h"
#include "capture.h"

#include <functional>
#include <string>
#include <vector>

namespace cutefish::ui {
class Window;
}

namespace cameraapp {

class Page;

// What the camera window and its page share: preferences, the folders, the
// camera list, and the window services they ask for.
class PageContext
{
public:
    struct Paths
    {
        // camera.conf: the window's and page's preferences.
        std::string config;
        // The default folder captures are saved in.
        std::string pictures;
        // Video first-frame thumbnails for the recent-capture button.
        std::string thumbnails;
    };

    // The camera scan may be replaced, as tests do to run without hardware.
    using CameraEnumerator = std::function<std::vector<CameraInfo>()>;
    explicit PageContext(cutefish::ui::Window& window, Paths paths = defaultPaths(),
                         CameraEnumerator enumerator = {});
    ~PageContext();

    PageContext(const PageContext&) = delete;
    PageContext& operator=(const PageContext&) = delete;

    // ~/.config/cutefish/camera.conf, ~/Pictures/Camera and
    // ~/.cache/cutefish/camera/thumbs.
    static Paths defaultPaths();

    cutefish::ui::Window& window() const { return m_window; }
    const Paths& paths() const { return m_paths; }
    cutefish::base::Settings& settings() { return m_settings; }
    void saveSettings();

    // The folder captures are written to now: Storage/Folder, or the default.
    std::string cameraFolder() const;
    void setCameraFolder(const std::string& folder);
    std::string thumbnailDir() const { return m_paths.thumbnails; }

    // A /dev/videoN path, or empty for the first.
    std::string selectedCamera() const;
    void setSelectedCamera(const std::string& path);

    bool mirrorPreview() const;
    void setMirrorPreview(bool enabled);
    bool gridEnabled() const;
    void setGridEnabled(bool enabled);
    // 0 (off), 3 or 10 seconds.
    int timerSeconds() const;
    void setTimerSeconds(int seconds);
    int photoQuality() const;
    void setPhotoQuality(int quality);

    // The cameras found at the last scan.
    const std::vector<CameraInfo>& cameras() const { return m_cameras; }
    void refreshCameras();
    // The camera the app should open: the saved one when it is still
    // present, otherwise the first camera. Empty when there is none.
    CameraInfo cameraToOpen() const;

    // The header buttons or their enabled state need to be read again.
    void actionsChanged(Page& page);
    std::function<void(Page&)> onActionsChanged;

    // A setting was changed, so the page and header update.
    cutefish::base::Signal<> settingsChanged;
    // The cameras were scanned again.
    cutefish::base::Signal<> camerasChanged;
    // A capture was saved, so the recent-capture button updates.
    cutefish::base::Signal<> libraryChanged;

    // Window services the page uses.
    using ToastFn = std::function<void(const std::string&, const std::string&, std::function<void()>)>;
    ToastFn showToast;
    // Open a captured file or its folder with the desktop's handler.
    std::function<void(const std::string& path)> openPath;
    std::function<void()> openSettings;
    std::function<void()> openAbout;

private:
    cutefish::ui::Window& m_window;
    Paths m_paths;
    cutefish::base::Settings m_settings;
    CameraEnumerator m_cameraEnumerator;
    std::vector<CameraInfo> m_cameras;
};

} // namespace cameraapp
