// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <memory>
#include <string>

namespace cutefish::ui {
class DialogWindow;
class FileChooser;
class Window;
} // namespace cutefish::ui

namespace cameraapp {

class PageContext;
class SettingsContent;

// A small dialog over the camera window: which camera to use, where
// captures are saved, and how large new photos are. The quick controls
// (mirror, grid, timer) stay in the window itself.
class SettingsDialog
{
public:
    SettingsDialog(cutefish::ui::Window* parent, PageContext& context);
    ~SettingsDialog();

    SettingsDialog(const SettingsDialog&) = delete;
    SettingsDialog& operator=(const SettingsDialog&) = delete;

    void show();
    void close();
    void refreshFolder();

    // Called once the dialog has closed; the owner releases it from the loop.
    std::function<void()> onClosed;

private:
    void chooseFolder();
    void openFolder();

    PageContext& m_context;
    std::unique_ptr<cutefish::ui::DialogWindow> m_dialog;
    SettingsContent* m_content = nullptr;
    std::unique_ptr<cutefish::ui::FileChooser> m_chooser;
};

} // namespace cameraapp
