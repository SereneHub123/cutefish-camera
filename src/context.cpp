// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#include "context.h"

#include "base/paths.h"

#include <algorithm>
#include <filesystem>

namespace cameraapp {

PageContext::Paths PageContext::defaultPaths()
{
    PageContext::Paths paths;
    paths.config = cutefish::base::paths::cutefishConfig("camera");
    paths.pictures = cutefish::base::paths::userDirectory(cutefish::base::paths::UserDirectory::Pictures) + "/Camera";
    paths.thumbnails = cutefish::base::paths::cacheHome() + "/cutefish/camera/thumbs";
    return paths;
}

PageContext::PageContext(cutefish::ui::Window& window, Paths paths, CameraEnumerator enumerator)
    : m_window(window)
    , m_paths(std::move(paths))
    , m_settings(m_paths.config)
    , m_cameraEnumerator(std::move(enumerator))
{
    std::error_code ec;
    if (!m_paths.config.empty())
        std::filesystem::create_directories(std::filesystem::path(m_paths.config).parent_path(), ec);
    ec.clear();
    std::filesystem::create_directories(cameraFolder(), ec);
    ec.clear();
    if (!m_paths.thumbnails.empty())
        std::filesystem::create_directories(m_paths.thumbnails, ec);
    refreshCameras();
}

PageContext::~PageContext() = default;

void PageContext::saveSettings()
{
    m_settings.sync();
}

std::string PageContext::cameraFolder() const
{
    const std::string stored = m_settings.stringValue("Storage/Folder");
    return stored.empty() ? m_paths.pictures : stored;
}

void PageContext::setCameraFolder(const std::string& folder)
{
    if (folder.empty() || folder == cameraFolder())
        return;
    m_settings.setValue("Storage/Folder", folder);
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    saveSettings();
}

std::string PageContext::selectedCamera() const
{
    return m_settings.stringValue("Camera/Device");
}

void PageContext::setSelectedCamera(const std::string& path)
{
    m_settings.setValue("Camera/Device", path);
    saveSettings();
}

bool PageContext::mirrorPreview() const
{
    return m_settings.boolValue("Camera/Mirror", false);
}

void PageContext::setMirrorPreview(bool enabled)
{
    if (enabled == mirrorPreview())
        return;
    m_settings.setValue("Camera/Mirror", enabled);
    saveSettings();
    settingsChanged.emit();
}

bool PageContext::gridEnabled() const
{
    return m_settings.boolValue("Camera/Grid", false);
}

void PageContext::setGridEnabled(bool enabled)
{
    if (enabled == gridEnabled())
        return;
    m_settings.setValue("Camera/Grid", enabled);
    saveSettings();
    settingsChanged.emit();
}

int PageContext::timerSeconds() const
{
    const int value = int(m_settings.intValue("Camera/Timer", 0));
    return value == 3 || value == 10 ? value : 0;
}

void PageContext::setTimerSeconds(int seconds)
{
    if (seconds != 0 && seconds != 3 && seconds != 10)
        seconds = 0;
    if (seconds == timerSeconds())
        return;
    m_settings.setValue("Camera/Timer", seconds);
    saveSettings();
    settingsChanged.emit();
}

int PageContext::photoQuality() const
{
    return std::clamp(int(m_settings.intValue("Storage/PhotoQuality", 92)), 60, 100);
}

void PageContext::setPhotoQuality(int quality)
{
    quality = std::clamp(quality, 60, 100);
    if (quality == photoQuality())
        return;
    m_settings.setValue("Storage/PhotoQuality", quality);
    saveSettings();
    settingsChanged.emit();
}

void PageContext::refreshCameras()
{
    m_cameras = m_cameraEnumerator ? m_cameraEnumerator() : enumerateCameras();
    camerasChanged.emit();
}

CameraInfo PageContext::cameraToOpen() const
{
    const std::string selected = selectedCamera();
    if (!selected.empty()) {
        for (const CameraInfo& camera : m_cameras) {
            if (camera.path == selected)
                return camera;
        }
    }
    if (!m_cameras.empty())
        return m_cameras.front();
    return {};
}

void PageContext::actionsChanged(Page& page)
{
    if (onActionsChanged)
        onActionsChanged(page);
}

} // namespace cameraapp
