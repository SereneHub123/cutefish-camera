// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#include "camera_page.h"

#include "library.h"
#include "style.h"
#include "widgets.h"

#include "base/i18n.h"
#include "ui/animation.h"
#include "ui/button.h"
#include "ui/color_mixer.h"
#include "ui/color_provider.h"
#include "ui/icon.h"
#include "ui/image_view.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/path.h"
#include "ui/theme.h"
#include "ui/window.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

using namespace cutefish::ui;
using cutefish::i18n::tr;

namespace cameraapp {

namespace {

Color mixColor(Color a, Color b, double t)
{
    const auto channel = [t](uint8_t x, uint8_t y) { return uint8_t(std::lround(x + (y - x) * t)); };
    return {channel(a.r, b.r), channel(a.g, b.g), channel(a.b, b.b), channel(a.a, b.a)};
}

std::string baseName(const std::string& path)
{
    return std::filesystem::path(path).filename().string();
}

std::string recordingClock(int seconds)
{
    char buffer[32];
    const int minutes = std::max(0, seconds) / 60;
    const int secs = std::max(0, seconds) % 60;
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d", minutes, secs);
    return buffer;
}

// A small dark translucent pill over the preview, for Live, format info and
// the recording clock.
class PillBadge : public View
{
public:
    PillBadge(std::string text, bool dot, Color dotColor)
        : m_dot(dot)
        , m_dotColor(dotColor)
    {
        m_label = addChild<Label>(std::move(text));
        m_label->setFontSize(12);
        m_label->setWeight(600);
        m_label->setElide(Label::Elide::None);
        m_label->setFadesWhenDisabled(false);
        m_label->setColor(ColorRecipe([](const ColorProvider&) { return Color{255, 255, 255, 255}; }));
    }

    void setText(const std::string& text)
    {
        if (text == m_label->text())
            return;
        m_label->setText(text);
        requestLayout();
    }

    void setDotColor(Color color)
    {
        m_dotColor = color;
        requestPaint();
    }

    SizeF sizeHint() const override
    {
        const SizeF text = m_label->sizeHint();
        return {(m_dot ? 24.0 : 22.0) + std::ceil(text.width), 26};
    }

    bool acceptsPointer() const override { return false; }

protected:
    void layout() override
    {
        const SizeF text = m_label->sizeHint();
        m_label->setGeometry({m_dot ? 24.0 : 11.0, (geometry().height - text.height) / 2, text.width, text.height});
    }

    void paint(Painter& painter) override
    {
        const RectF rect = localRect();
        painter.fillRoundedRect(rect, rect.height / 2, Color{0, 0, 0, 168});
        painter.strokeRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), rect.height / 2, Color{255, 255, 255, 26},
                                  1 * painter.scale());
        if (m_dot) {
            const double y = rect.height / 2;
            painter.fillEllipse({14 - 4, y - 4, 8, 8}, m_dotColor);
        }
    }

private:
    Label* m_label;
    bool m_dot;
    Color m_dotColor;
};

class GridOverlay : public View
{
public:
    GridOverlay() { setName("camera:grid-overlay"); }
    bool acceptsPointer() const override { return false; }

protected:
    void paint(Painter& painter) override
    {
        const double w = geometry().width;
        const double h = geometry().height;
        const Color line{255, 255, 255, 58};
        const double width = 1.0 * painter.scale();
        painter.drawLine({w / 3, 0}, {w / 3, h}, line, width);
        painter.drawLine({w * 2 / 3, 0}, {w * 2 / 3, h}, line, width);
        painter.drawLine({0, h / 3}, {w, h / 3}, line, width);
        painter.drawLine({0, h * 2 / 3}, {w, h * 2 / 3}, line, width);
    }
};

class Scrim : public View
{
public:
    Scrim(Color color, double radius)
        : m_color(color)
        , m_radius(radius)
    {
        setVisible(false);
    }

    void setColor(Color color)
    {
        m_color = color;
        requestPaint();
    }

    bool acceptsPointer() const override { return false; }

protected:
    void paint(Painter& painter) override
    {
        if (m_radius > 0.0)
            painter.fillRoundedRect(localRect(), m_radius, m_color);
        else
            painter.fillRect(localRect(), m_color);
    }

private:
    Color m_color;
    double m_radius;
};

// The friendly page shown in the viewfinder when there is no camera, or
// when the camera cannot be opened.
class EmptyState : public View
{
public:
    EmptyState()
    {
        m_icon = addChild<ThemeIcon>("camera-photo", 84);
        m_title = addChild<Label>();
        m_title->setFontSize(style::points(15));
        m_title->setWeight(600);
        m_title->setTextAlignment(Label::TextAlignment::Center);
        m_title->setColor(style::textRecipe());
        m_body = addChild<Label>();
        m_body->setFontSize(style::points(10.5));
        m_body->setWrap(true);
        m_body->setTextAlignment(Label::TextAlignment::Center);
        m_body->setFixedLineHeight(20);
        m_body->setColor(style::secondaryRecipe());
        m_retry = addChild<Button>(tr("Try Again"));
        m_retry->setName("camera:retry");
        m_retry->onClicked = [this] {
            if (onRetry)
                onRetry();
        };
        m_demo = addChild<Button>(tr("Open Demo Camera"));
        m_demo->setName("camera:demo");
        m_demo->onClicked = [this] {
            if (onDemo)
                onDemo();
        };
    }

    void setMessage(const std::string& title, const std::string& body, bool demoAllowed)
    {
        m_title->setText(title);
        m_body->setText(body);
        m_demo->setVisible(demoAllowed);
        requestLayout();
    }

    std::function<void()> onRetry;
    std::function<void()> onDemo;

protected:
    void layout() override
    {
        const double w = geometry().width;
        const double h = geometry().height;
        const double bodyWidth = std::max(160.0, std::min(w - 72, 430.0));
        const double iconSide = 84;
        const double titleHeight = m_title->sizeHint().height;
        const double bodyHeight = m_body->heightForWidth(bodyWidth);
        const SizeF retrySize = m_retry->sizeHint();
        const SizeF demoSize = m_demo->isVisible() ? m_demo->sizeHint() : SizeF{};
        const double gap = m_demo->isVisible() ? 10.0 : 0.0;
        const double total = iconSide + 14 + titleHeight + 8 + bodyHeight + 20 + 32;
        double y = std::max(16.0, (h - total) / 2 - 2);

        m_icon->setGeometry({style::centred(w, iconSide), y, iconSide, iconSide});
        y += iconSide + 14;
        m_title->setGeometry({24, y, w - 48, titleHeight});
        y += titleHeight + 8;
        m_body->setGeometry({(w - bodyWidth) / 2, y, bodyWidth, bodyHeight});
        y += bodyHeight + 20;

        const double buttonsWidth = retrySize.width + gap + demoSize.width;
        double x = (w - buttonsWidth) / 2;
        m_retry->setGeometry({x, y, retrySize.width, std::max(32.0, retrySize.height)});
        x += retrySize.width + gap;
        if (m_demo->isVisible())
            m_demo->setGeometry({x, y, demoSize.width, std::max(32.0, demoSize.height)});
    }

    void paint(Painter& painter) override
    {
        const RectF rect = localRect();
        painter.save();
        painter.clipRoundedRect(rect, style::previewRadius);
        painter.fillRoundedRect(rect, style::previewRadius,
                                LinearGradient::vertical(rect, style::card(), mixColor(style::card(), style::page(), 0.65)));
        painter.restore();
    }

private:
    ThemeIcon* m_icon;
    Label* m_title;
    Label* m_body;
    Button* m_retry;
    Button* m_demo;
};

} // namespace

// The viewfinder card: the picture, grid, badges, countdown and flash, or
// the empty state.
class PreviewCard : public View
{
public:
    explicit PreviewCard(PageContext& context)
        : m_flashAnimation(&context.window())
    {
        setName("camera:preview");
        m_image = addChild<ImageView>();
        m_image->setFillMode(ImageView::FillMode::PreserveAspectCrop);
        m_image->setCornerRadius(style::previewRadius);
        m_image->setSmooth(true);
        m_image->setVisible(false);

        m_grid = addChild<GridOverlay>();
        m_grid->setVisible(false);

        m_empty = addChild<EmptyState>();
        m_empty->setVisible(false);
        m_empty->onRetry = [this] {
            if (onRetry)
                onRetry();
        };
        m_empty->onDemo = [this] {
            if (onDemo)
                onDemo();
        };

        m_recBadge = addChild<PillBadge>("REC 00:00", true, style::red());
        m_recBadge->setVisible(false);

        m_dim = addChild<Scrim>(Color{0, 0, 0, 112}, style::previewRadius);
        m_countdownLabel = addChild<Label>();
        m_countdownLabel->setFontSize(92);
        m_countdownLabel->setWeight(600);
        m_countdownLabel->setTextAlignment(Label::TextAlignment::Center);
        m_countdownLabel->setVerticallyCentered(true);
        m_countdownLabel->setColor(ColorRecipe([](const ColorProvider&) { return Color{255, 255, 255, 255}; }));
        m_countdownLabel->setVisible(false);
        m_countdownHint = addChild<Label>(tr("Tap the shutter to cancel"));
        m_countdownHint->setFontSize(style::points(10.5));
        m_countdownHint->setTextAlignment(Label::TextAlignment::Center);
        m_countdownHint->setColor(ColorRecipe([](const ColorProvider&) { return Color{255, 255, 255, 210}; }));
        m_countdownHint->setVisible(false);

        m_flash = addChild<Scrim>(Color{255, 255, 255, 0}, style::previewRadius);

        m_flashAnimation.setDuration(std::chrono::milliseconds(340));
        m_flashAnimation.setEasing(Animation::Easing::OutQuad);
        m_flashAnimation.onUpdate = [this](double value) {
            m_flash->setVisible(true);
            m_flash->setColor(Color{255, 255, 255, uint8_t(std::lround(185.0 * (1.0 - value)))});
        };
        m_flashAnimation.onFinished = [this] { m_flash->setVisible(false); };
    }

    void setFrame(const std::shared_ptr<const PreviewFrame>& frame)
    {
        if (!frame || frame->pixels.empty())
            return;
        m_image->setPixels(frame->width, frame->height, frame->pixels.data(), size_t(frame->width) * 4, true, 1.0);
        requestPaint();
    }

    void showConnected()
    {
        m_connected = true;
        m_empty->setVisible(false);
        m_image->setVisible(true);
        m_grid->setVisible(m_gridWanted);
        m_recBadge->setVisible(false);
        m_dim->setVisible(false);
        m_countdownLabel->setVisible(false);
        m_countdownHint->setVisible(false);
        m_flash->setVisible(false);
        requestLayout();
        requestPaint();
    }

    void showEmpty(const std::string& title, const std::string& body, bool demoAllowed)
    {
        m_connected = false;
        m_image->setVisible(false);
        m_grid->setVisible(false);
        m_recBadge->setVisible(false);
        m_dim->setVisible(false);
        m_countdownLabel->setVisible(false);
        m_countdownHint->setVisible(false);
        m_flash->setVisible(false);
        m_empty->setMessage(title, body, demoAllowed);
        m_empty->setVisible(true);
        requestLayout();
        requestPaint();
    }

    void setGridEnabled(bool enabled)
    {
        m_gridWanted = enabled;
        m_grid->setVisible(m_connected && enabled);
    }

    void setCountdown(int remaining)
    {
        if (remaining > 0) {
            m_countdownLabel->setText(std::to_string(remaining));
            m_dim->setVisible(true);
            m_countdownLabel->setVisible(true);
            m_countdownHint->setVisible(true);
        } else {
            m_dim->setVisible(false);
            m_countdownLabel->setVisible(false);
            m_countdownHint->setVisible(false);
        }
        requestLayout();
    }

    void setRecording(bool recording, int seconds)
    {
        if (recording) {
            m_recBadge->setText("REC " + recordingClock(seconds));
            m_recBadge->setVisible(true);
        } else {
            m_recBadge->setVisible(false);
        }
    }

    void updateRecording(int seconds)
    {
        if (m_recBadge->isVisible())
            m_recBadge->setText("REC " + recordingClock(seconds));
    }

    void flash()
    {
        m_flashAnimation.stop();
        m_flash->setColor(Color{255, 255, 255, 185});
        m_flash->setVisible(true);
        m_flashAnimation.start();
    }

    std::function<void()> onRetry;
    std::function<void()> onDemo;

protected:
    void layout() override
    {
        const RectF rect = localRect();
        m_image->setGeometry(rect);
        m_grid->setGeometry(rect);
        m_empty->setGeometry(rect);
        m_dim->setGeometry(rect);
        m_flash->setGeometry(rect);

        const SizeF rec = m_recBadge->sizeHint();
        m_recBadge->setGeometry({style::centred(rect.width, rec.width), 14, rec.width, 26});

        const double countdownHeight = std::max(96.0, m_countdownLabel->sizeHint().height + 16);
        const double countdownY = style::centred(rect.height, countdownHeight) - 18;
        m_countdownLabel->setGeometry({0, countdownY, rect.width, countdownHeight});
        m_countdownHint->setGeometry({16, countdownY + countdownHeight + 2, rect.width - 32, 24});
    }

    void paint(Painter& painter) override
    {
        // The empty state paints its own theme-following surface; the dark
        // viewfinder backdrop only sits behind the live picture.
        if (m_empty && m_empty->isVisible())
            return;
        painter.fillRoundedRect(localRect(), style::previewRadius, Color::rgb(0x111319));
    }

private:
    ImageView* m_image = nullptr;
    GridOverlay* m_grid = nullptr;
    EmptyState* m_empty = nullptr;
    PillBadge* m_recBadge = nullptr;
    Scrim* m_dim = nullptr;
    Label* m_countdownLabel = nullptr;
    Label* m_countdownHint = nullptr;
    Scrim* m_flash = nullptr;
    Animation m_flashAnimation;
    bool m_connected = false;
    bool m_gridWanted = false;
};

// The card under the viewfinder: latest capture on the left, the shutter in
// the middle, mirror, grid and timer on the right.
class ControlDock : public View
{
public:
    explicit ControlDock(Window* window)
    {
        setName("camera:dock");
        recent = addChild<ThumbnailButton>("image");
        shutter = addChild<ShutterButton>(window, 58);
        shutter->setName("camera:shutter");
        mirror = addChild<ToolButton>("flip", tr("Mirror preview"), "camera:mirror");
        grid = addChild<ToolButton>("grid", tr("Grid lines"), "camera:grid");
        timer = addChild<ToolButton>("timer", tr("Timer: Off"), "camera:timer");
    }

    SizeF sizeHint() const override { return {0, style::dockHeight}; }

    ThumbnailButton* recent = nullptr;
    ShutterButton* shutter = nullptr;
    ToolButton* mirror = nullptr;
    ToolButton* grid = nullptr;
    ToolButton* timer = nullptr;

protected:
    void layout() override
    {
        const double w = geometry().width;
        const double h = geometry().height;
        const double recentSide = 54;
        recent->setGeometry({18, style::centred(h, recentSide), recentSide, recentSide});
        shutter->setGeometry({style::centred(w, 58), style::centred(h, 58), 58, 58});

        const double tool = 42;
        const double gap = 6;
        const double toolsWidth = tool * 3 + gap * 2;
        const double x = w - 18 - toolsWidth;
        const double y = style::centred(h, tool);
        mirror->setGeometry({x, y, tool, tool});
        grid->setGeometry({x + tool + gap, y, tool, tool});
        timer->setGeometry({x + (tool + gap) * 2, y, tool, tool});
    }

    void paint(Painter& painter) override
    {
        painter.fillRoundedRect(localRect(), style::dockRadius, style::card());
    }
};

CameraPage::CameraPage(PageContext& context)
    : m_context(context)
    , m_session(std::make_unique<CaptureSession>())
{
    setName("page:camera");
    m_preview = addChild<PreviewCard>(m_context);
    m_preview->onRetry = [this] { retryCamera(); };
    m_preview->onDemo = [this] { openDemoCamera(); };

    m_dock = addChild<ControlDock>(&m_context.window());
    m_dock->recent->onClicked = [this] { openRecent(); };
    m_dock->shutter->onClicked = [this] { triggerShutter(); };
    m_dock->mirror->onClicked = [this] { toggleMirror(); };
    m_dock->grid->onClicked = [this] { toggleGrid(); };
    m_dock->timer->onClicked = [this] { cycleTimer(); };

    m_countdownTimer.setSingleShot(false);
    m_countdownTimer.setInterval(std::chrono::seconds(1));
    m_countdownTimer.onTimeout = [this] { tickCountdown(); };
    m_recordTimer.setSingleShot(false);
    m_recordTimer.setInterval(std::chrono::milliseconds(200));
    m_recordTimer.onTimeout = [this] { tickRecording(); };

    m_settingsSub = m_context.settingsChanged.connect([this] {
        updateToolbarFromSettings();
        if (!isVisible())
            return;
        const CameraInfo wanted = m_context.cameraToOpen();
        const bool deviceChanged = wanted.path != m_current.path;
        if (m_session) {
            m_session->setMirrorPreview(m_context.mirrorPreview());
            m_session->setPhotoQuality(m_context.photoQuality());
        }
        if (deviceChanged && !isBusy())
            openCamera(wanted);
    });
    m_camerasSub = m_context.camerasChanged.connect([this] { m_context.actionsChanged(*this); });
    m_librarySub = m_context.libraryChanged.connect([this] { refreshRecent(); });

    updateToolbarFromSettings();
    refreshRecent();
    m_preview->showEmpty(tr("No camera found"),
                         tr("Connect a camera to take photos and videos. If one is already connected, it may be in use by another app."),
                         true);
    updateControls();
}

CameraPage::~CameraPage()
{
    m_alive->store(false);
    m_countdownTimer.stop();
    m_recordTimer.stop();
    if (m_session)
        m_session->close();
}

void CameraPage::paint(Painter& painter)
{
    painter.fillRect(localRect(), style::page());
}

void CameraPage::layout()
{
    const RectF rect = localRect();
    const double pad = style::pagePadding;
    const double top = headerHeight() + 12;
    const double dockHeight = style::dockHeight;
    const double dockY = rect.height - 16 - dockHeight;
    const double previewHeight = std::max(140.0, dockY - 12 - top);
    m_preview->setGeometry({pad, top, std::max(120.0, rect.width - 2 * pad), previewHeight});
    m_dock->setGeometry({pad, dockY, std::max(120.0, rect.width - 2 * pad), dockHeight});
}

std::vector<HeaderAction> CameraPage::headerActions()
{
    std::vector<HeaderAction> actions;
    const std::vector<CameraInfo> choices = cameraChoices();
    if (choices.size() > 1) {
        actions.push_back({"camera-switch", "camera-switch", tr("Switch Camera"), !isBusy(), false,
                           [this] { switchCamera(); }});
    }
    const bool settingsEnabled = !(m_recording || m_countdownRemaining > 0 || m_videoStopping);
    actions.push_back({"camera-settings", "settings", tr("Camera Settings"), settingsEnabled, false, [this] {
                           if (m_context.openSettings)
                               m_context.openSettings();
                       }});
    return actions;
}

std::vector<CameraInfo> CameraPage::cameraChoices() const
{
    std::vector<CameraInfo> choices = m_context.cameras();
    choices.push_back({"demo", "Demo camera", "synthetic", true});
    return choices;
}

void CameraPage::activated()
{
    refreshRecent();
    updateToolbarFromSettings();
    // Already running, or busy saving: the focus returning to the window
    // must not restart the camera under an active capture. When the demo is
    // showing or nothing was found, look for a camera plugged in meanwhile.
    if (m_connected || m_recording || m_countdownRemaining > 0 || m_photoPending || m_videoStopping) {
        if (m_connected && m_current.demo && !isBusy())
            m_context.refreshCameras();
        return;
    }
    m_context.refreshCameras();
    openCurrentCamera();
}

void CameraPage::deactivated()
{
    closeCamera();
}

void CameraPage::ensureFolders()
{
    std::error_code ec;
    std::filesystem::create_directories(m_context.cameraFolder(), ec);
    ec.clear();
    if (!m_context.thumbnailDir().empty())
        std::filesystem::create_directories(m_context.thumbnailDir(), ec);
}

void CameraPage::refreshRecent()
{
    if (!m_dock)
        return;
    const std::vector<MediaItem> items = MediaLibrary::scan(m_context.cameraFolder(), m_context.thumbnailDir());
    if (items.empty() || items.front().thumbPath.empty())
        m_dock->recent->setSource({});
    else
        m_dock->recent->setSource(items.front().thumbPath);
}

void CameraPage::openCurrentCamera()
{
    openCamera(m_context.cameraToOpen());
}

void CameraPage::openDemoCamera()
{
    if (isBusy())
        return;
    m_context.setSelectedCamera("demo");
    openCamera({"demo", "Demo camera", "synthetic", true});
}

void CameraPage::openCamera(const CameraInfo& camera)
{
    closeCamera();
    m_photoPending = false;
    m_videoStopping = false;
    m_current = camera;
    m_sessionInfo = {};

    if (camera.path.empty()) {
        m_connected = false;
        m_preview->showEmpty(
            tr("No camera found"),
            tr("Connect a camera to take photos and videos. If one is already connected, it may be in use by another app."), true);
        updateControls();
        return;
    }

    ensureFolders();
    const uint64_t generation = ++m_generation;
    auto alive = m_alive;
    m_session->onFrame = [this, alive, generation](const std::shared_ptr<const PreviewFrame>& frame) {
        if (alive->load() && generation == m_generation)
            onFrame(frame);
    };
    m_session->onError = [this, alive, generation](const std::string& message) {
        if (alive->load() && generation == m_generation)
            onError(message);
    };
    m_session->onPhotoSaved = [this, alive](const std::string& path) {
        if (alive->load())
            onPhotoSaved(path);
    };
    m_session->onCaptureError = [this, alive](const std::string& path, const std::string& error) {
        if (alive->load())
            onCaptureError(path, error);
    };
    m_session->onVideoSaved = [this, alive](const std::string& path) {
        if (alive->load())
            onVideoSaved(path);
    };
    m_session->onVideoError = [this, alive](const std::string& path, const std::string& error) {
        if (alive->load())
            onVideoError(path, error);
    };
    m_session->setMirrorPreview(m_context.mirrorPreview());

    SessionOptions options;
    options.thumbnailDir = m_context.thumbnailDir();
    options.photoQuality = m_context.photoQuality();
    options.videoQuality = 85;

    std::string error;
    if (!m_session->open(camera, options, &error)) {
        m_connected = false;
        m_preview->setGridEnabled(false);
        const std::string title = camera.demo ? tr("Demo camera unavailable") : tr("Can't open camera");
        std::string body = error.empty() ? std::string(tr("The camera could not be started.")) : error;
        body += "\n";
        body += tr("Check the connection and try again.");
        showErrorState(title, body, !camera.demo);
        return;
    }

    m_connected = true;
    m_hasFrame = false;
    m_sessionInfo = m_session->info();
    m_context.setSelectedCamera(camera.path);
    m_preview->showConnected();
    m_preview->setGridEnabled(m_context.gridEnabled());
    m_preview->setCountdown(0);
    updateControls();
}

void CameraPage::closeCamera()
{
    ++m_generation;
    m_countdownTimer.stop();
    m_countdownRemaining = 0;
    m_countdownTotal = 0;
    const bool wasRecording = m_recording || (m_session && m_session->isRecording());
    m_recordTimer.stop();
    m_recording = false;
    m_photoPending = false;
    m_videoStopping = false;
    m_lastRecordSecond = -1;
    if (m_session)
        m_session->close();
    m_connected = false;
    m_hasFrame = false;
    m_current = {};
    if (m_preview) {
        m_preview->setRecording(false, 0);
        m_preview->setCountdown(0);
    }
    if (m_dock)
        m_dock->shutter->setRecording(false);
    if (wasRecording)
        m_context.libraryChanged.emit();
    updateControls();
}

void CameraPage::showErrorState(const std::string& title, const std::string& body, bool demoAllowed)
{
    m_photoPending = false;
    m_videoStopping = false;
    m_preview->showEmpty(title, body, demoAllowed);
    updateControls();
}

void CameraPage::retryCamera()
{
    if (isBusy())
        return;
    m_context.refreshCameras();
    openCurrentCamera();
}

void CameraPage::switchCamera()
{
    if (isBusy())
        return;
    const std::vector<CameraInfo> choices = cameraChoices();
    if (choices.size() <= 1)
        return;
    int current = -1;
    for (size_t i = 0; i < choices.size(); ++i) {
        if (choices[i].path == m_current.path) {
            current = int(i);
            break;
        }
    }
    if (current < 0) {
        // Nothing open yet: pick the saved camera, or the first.
        const std::string saved = m_context.selectedCamera();
        for (size_t i = 0; i < choices.size(); ++i) {
            if (choices[i].path == saved) {
                current = int(i);
                break;
            }
        }
    }
    const int next = (current + 1) % int(choices.size());
    m_context.setSelectedCamera(choices[size_t(next)].path);
    openCamera(choices[size_t(next)]);
}

void CameraPage::setVideoMode(bool video)
{
    if (video == (m_mode == Mode::Video))
        return;
    if (m_recording || m_countdownRemaining > 0 || m_videoStopping) {
        m_context.actionsChanged(*this);
        return;
    }
    m_mode = video ? Mode::Video : Mode::Photo;
    m_dock->shutter->setVideoMode(video);
    updateControls();
}

void CameraPage::toggleMirror()
{
    if (!m_connected || isBusy())
        return;
    m_context.setMirrorPreview(!m_context.mirrorPreview());
}

void CameraPage::toggleGrid()
{
    if (!m_connected || isBusy())
        return;
    m_context.setGridEnabled(!m_context.gridEnabled());
}

void CameraPage::cycleTimer()
{
    if (!m_connected || isBusy())
        return;
    const int current = m_context.timerSeconds();
    const int next = current == 0 ? 3 : (current == 3 ? 10 : 0);
    m_context.setTimerSeconds(next);
}

void CameraPage::openRecent()
{
    if (m_recording || m_countdownRemaining > 0 || m_videoStopping || m_photoPending)
        return;
    const std::vector<MediaItem> items = MediaLibrary::scan(m_context.cameraFolder(), m_context.thumbnailDir());
    const std::string target = items.empty() ? m_context.cameraFolder() : items.front().path;
    if (m_context.openPath)
        m_context.openPath(target);
}

void CameraPage::updateToolbarFromSettings()
{
    if (!m_dock)
        return;
    m_dock->mirror->setChecked(m_context.mirrorPreview());
    m_dock->grid->setChecked(m_context.gridEnabled());
    const int seconds = m_context.timerSeconds();
    m_dock->timer->setChecked(seconds > 0);
    m_dock->timer->setBadge(seconds > 0 ? std::to_string(seconds) + "s" : std::string());
    if (seconds == 0)
        m_dock->timer->setToolTip(tr("Timer: Off"));
    else
        m_dock->timer->setToolTip(std::string(tr("Timer: ")) + std::to_string(seconds) + tr(" seconds"));
    if (m_preview)
        m_preview->setGridEnabled(m_context.gridEnabled());
    if (m_session)
        m_session->setMirrorPreview(m_context.mirrorPreview());
}

void CameraPage::updateControls()
{
    if (!m_dock)
        return;
    const bool counting = m_countdownRemaining > 0;
    m_dock->shutter->setEnabled(m_recording || counting || (m_connected && !m_photoPending && !m_videoStopping));
    m_dock->recent->setEnabled(!(m_recording || counting || m_photoPending || m_videoStopping));
    const bool tools = m_connected && !m_recording && !counting && !m_photoPending && !m_videoStopping;
    m_dock->mirror->setEnabled(tools);
    m_dock->grid->setEnabled(tools);
    m_dock->timer->setEnabled(tools);
    m_context.actionsChanged(*this);
}

void CameraPage::triggerShutter()
{
    if (m_countdownRemaining > 0) {
        cancelCountdown();
        return;
    }
    if (m_recording) {
        stopRecordingNow();
        return;
    }
    if (!m_connected || m_photoPending || m_videoStopping)
        return;
    if (m_context.timerSeconds() > 0) {
        startCountdown();
        return;
    }
    captureNow();
}

void CameraPage::cancelOrStop()
{
    if (m_countdownRemaining > 0)
        cancelCountdown();
    else if (m_recording)
        stopRecordingNow();
}

void CameraPage::startCountdown()
{
    m_countdownTotal = m_countdownRemaining = m_context.timerSeconds();
    if (m_countdownTotal <= 0) {
        captureNow();
        return;
    }
    m_preview->setCountdown(m_countdownRemaining);
    m_countdownTimer.start();
    updateControls();
}

void CameraPage::cancelCountdown()
{
    if (m_countdownRemaining == 0)
        return;
    m_countdownTimer.stop();
    m_countdownRemaining = 0;
    m_countdownTotal = 0;
    m_preview->setCountdown(0);
    updateControls();
}

void CameraPage::tickCountdown()
{
    if (m_countdownRemaining <= 0) {
        m_countdownTimer.stop();
        return;
    }
    --m_countdownRemaining;
    if (m_countdownRemaining > 0) {
        m_preview->setCountdown(m_countdownRemaining);
        return;
    }
    m_countdownTimer.stop();
    m_preview->setCountdown(0);
    captureNow();
}

void CameraPage::captureNow()
{
    if (!m_connected)
        return;
    if (m_mode == Mode::Video)
        startRecordingNow();
    else
        takePhotoNow();
}

void CameraPage::takePhotoNow()
{
    ensureFolders();
    const std::string path = MediaLibrary::uniquePath(m_context.cameraFolder(), "IMG", ".jpg", std::time(nullptr));
    m_photoPending = true;
    updateControls();
    m_session->requestPhoto(path);
}

void CameraPage::startRecordingNow()
{
    ensureFolders();
    const std::string path = MediaLibrary::uniquePath(m_context.cameraFolder(), "VID", ".avi", std::time(nullptr));
    m_recording = true;
    m_lastRecordSecond = -1;
    m_recordStart = std::chrono::steady_clock::now();
    m_session->startRecording(path);
    m_preview->setRecording(true, 0);
    m_dock->shutter->setRecording(true);
    m_recordTimer.start();
    updateControls();
}

void CameraPage::stopRecordingNow()
{
    if (!m_recording)
        return;
    m_recording = false;
    m_videoStopping = true;
    m_recordTimer.stop();
    m_session->stopRecording();
    m_preview->setRecording(false, 0);
    m_dock->shutter->setRecording(false);
    updateControls();
}

void CameraPage::tickRecording()
{
    if (!m_recording)
        return;
    const auto elapsed = std::chrono::steady_clock::now() - m_recordStart;
    const int seconds = int(std::chrono::duration_cast<std::chrono::seconds>(elapsed).count());
    if (seconds == m_lastRecordSecond)
        return;
    m_lastRecordSecond = seconds;
    m_preview->updateRecording(seconds);
}

void CameraPage::onFrame(const std::shared_ptr<const PreviewFrame>& frame)
{
    if (!m_connected)
        return;
    m_hasFrame = true;
    m_preview->setFrame(frame);
}

void CameraPage::onError(const std::string& message)
{
    const bool wasRecording = m_recording || m_session->isRecording();
    m_recordTimer.stop();
    m_countdownTimer.stop();
    m_countdownRemaining = 0;
    m_countdownTotal = 0;
    m_recording = false;
    m_photoPending = false;
    m_videoStopping = false;
    m_session->close();
    m_connected = false;
    m_preview->setRecording(false, 0);
    m_preview->setCountdown(0);
    m_dock->shutter->setRecording(false);
    if (wasRecording)
        m_context.libraryChanged.emit();
    showErrorState(tr("Camera disconnected"), message + "\n" + tr("Reconnect the camera and try again."), !m_current.demo);
}

void CameraPage::onPhotoSaved(const std::string& path)
{
    m_photoPending = false;
    m_preview->flash();
    refreshRecent();
    m_context.libraryChanged.emit();
    if (m_context.showToast) {
        auto open = m_context.openPath;
        m_context.showToast(std::string(tr("Photo saved")) + " · " + baseName(path), tr("Open"),
                            [open, path] {
                                if (open)
                                    open(path);
                            });
    }
    updateControls();
}

void CameraPage::onCaptureError(const std::string& path, const std::string& error)
{
    (void)path;
    m_photoPending = false;
    if (m_context.showToast)
        m_context.showToast(error, {}, {});
    updateControls();
}

void CameraPage::onVideoSaved(const std::string& path)
{
    m_videoStopping = false;
    refreshRecent();
    m_context.libraryChanged.emit();
    if (m_context.showToast) {
        auto open = m_context.openPath;
        m_context.showToast(std::string(tr("Video saved")) + " · " + baseName(path), tr("Open"), [open, path] {
            if (open)
                open(path);
        });
    }
    updateControls();
}

void CameraPage::onVideoError(const std::string& path, const std::string& error)
{
    (void)path;
    if (m_recording) {
        m_recording = false;
        m_recordTimer.stop();
        m_preview->setRecording(false, 0);
        m_dock->shutter->setRecording(false);
    }
    m_videoStopping = false;
    refreshRecent();
    m_context.libraryChanged.emit();
    if (m_context.showToast)
        m_context.showToast(error, {}, {});
    updateControls();
}

} // namespace cameraapp
