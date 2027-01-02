// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "context.h"
#include "page.h"

#include "base/signal.h"

#include <memory>
#include <string>

namespace cutefish::ui {
class AboutDialog;
class Menu;
class Toast;
class Window;
} // namespace cutefish::ui

namespace cameraapp {

class CameraPage;
class CameraRoot;
class HeaderBar;
class SettingsDialog;

// The Camera window: one frosted header with the Photo/Video switch and
// camera buttons, over the viewfinder page.
class CameraWindow
{
public:
    struct Options
    {
        PageContext::Paths paths = PageContext::defaultPaths();
        // Off in tests, which use their own folders.
        bool restoresSize = true;
        // Replaces the V4L2 camera scan in tests.
        PageContext::CameraEnumerator enumerateCameras;
    };

    CameraWindow();
    explicit CameraWindow(Options options);
    ~CameraWindow();

    CameraWindow(const CameraWindow&) = delete;
    CameraWindow& operator=(const CameraWindow&) = delete;

    void show();
    void activate(const std::string& token);

    cutefish::ui::Window& window() { return *m_window; }
    PageContext& context() { return *m_context; }
    CameraPage* cameraPage() const { return m_page; }

    void openSettings();
    void openAbout();

private:
    void updateHeader();
    void installShortcuts();
    void buildMainMenu();
    void openPath(const std::string& path);
    void retranslate();

    std::unique_ptr<cutefish::ui::Window> m_window;
    std::unique_ptr<PageContext> m_context;
    CameraRoot* m_root = nullptr;
    HeaderBar* m_bar = nullptr;
    CameraPage* m_page = nullptr;
    std::unique_ptr<SettingsDialog> m_settingsDialog;
    std::unique_ptr<cutefish::ui::AboutDialog> m_about;
    std::unique_ptr<cutefish::ui::Menu> m_mainMenu;
    std::unique_ptr<cutefish::ui::Toast> m_toast;
    std::string m_actionsSignature;
    cutefish::base::Subscription m_languageChanged;
};

} // namespace cameraapp
