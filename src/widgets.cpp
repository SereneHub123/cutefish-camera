// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#include "widgets.h"
#include "style.h"

#include "ui/animation.h"
#include "ui/color_mixer.h"
#include "ui/color_provider.h"
#include "ui/geometry.h"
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

using namespace cutefish::ui;

namespace cameraapp {

namespace {

ColorRecipe inkWhen(bool accent)
{
    return ColorRecipe([accent](const ColorProvider&) { return accent ? style::accent() : style::text(); });
}

} // namespace

// ---------------------------------------------------------------------------
// ToolButton

ToolButton::ToolButton(std::string glyph, std::string toolTip, std::string name)
    : m_toolTip(std::move(toolTip))
{
    if (!name.empty())
        setName(std::move(name));
    setToolTip(m_toolTip);
    m_icon = addChild<Icon>(std::move(glyph), 20);
    m_icon->setColor(inkWhen(false));
    m_badgeLabel = addChild<Label>();
    m_badgeLabel->setFontSize(10);
    m_badgeLabel->setWeight(600);
    m_badgeLabel->setElide(Label::Elide::None);
    m_badgeLabel->setFadesWhenDisabled(false);
    m_badgeLabel->setColor(ColorRecipe([](const ColorProvider&) { return Theme::current().highlightedText; }));
    m_badgeLabel->setVisible(false);
}

void ToolButton::setChecked(bool checked)
{
    if (checked == m_checked)
        return;
    m_checked = checked;
    m_icon->setColor(inkWhen(checked));
    requestPaint();
}

void ToolButton::setBadge(std::string text)
{
    if (text == m_badge)
        return;
    m_badge = std::move(text);
    m_badgeLabel->setText(m_badge);
    m_badgeLabel->setVisible(!m_badge.empty());
    requestLayout();
    requestPaint();
}

void ToolButton::layout()
{
    const double w = geometry().width;
    const double h = geometry().height;
    const double iconSize = 20;
    m_icon->setGeometry({style::centred(w, iconSize), style::centred(h, iconSize), iconSize, iconSize});
    if (!m_badge.empty()) {
        const SizeF text = m_badgeLabel->sizeHint();
        const double pillWidth = std::ceil(text.width) + 10;
        const double pillHeight = 16;
        m_badgePill = {w - pillWidth - 1, h - pillHeight - 2, pillWidth, pillHeight};
        m_badgeLabel->setGeometry({m_badgePill.x + 5, m_badgePill.y + (pillHeight - text.height) / 2, text.width,
                                   text.height});
    }
}

void ToolButton::paint(Painter& painter)
{
    const RectF rect = localRect().adjusted(1, 1, -1, -1);
    if (m_checked) {
        const double alpha = m_pressed ? 0.28 : (m_hovered ? 0.23 : 0.16);
        painter.fillEllipse(rect, style::withAlpha(style::accent(), alpha));
    } else if (m_hovered || m_pressed) {
        painter.fillEllipse(rect, style::withAlpha(style::text(), m_pressed ? 0.12 : 0.07));
    }
    if (!m_badge.empty()) {
        painter.fillRoundedRect(m_badgePill, m_badgePill.height / 2, style::accent());
    }
    if (hasVisibleFocus()) {
        Path focus;
        focus.addEllipse(rect.adjusted(1.5, 1.5, -1.5, -1.5));
        painter.strokePath(focus, style::accent(), 1.8);
    }
}

void ToolButton::enabledChanged()
{
    const double opacity = isEnabled() ? 1.0 : 0.38;
    m_icon->setOpacity(opacity);
    m_badgeLabel->setOpacity(opacity);
    requestPaint();
}

void ToolButton::pointerEnter()
{
    m_hovered = true;
    requestPaint();
}

void ToolButton::pointerLeave()
{
    m_hovered = false;
    m_pressed = false;
    requestPaint();
}

void ToolButton::pointerPress(const PointerEvent& event)
{
    if (event.button != MouseButton::Left || !isEnabled())
        return;
    m_pressed = true;
    requestPaint();
}

void ToolButton::pointerRelease(const PointerEvent& event)
{
    if (!m_pressed)
        return;
    m_pressed = false;
    requestPaint();
    const RectF rect = localRect();
    const double dx = event.position.x - rect.width / 2;
    const double dy = event.position.y - rect.height / 2;
    if (dx * dx + dy * dy <= rect.width * rect.width / 4 && isEnabled() && onClicked)
        onClicked();
}

bool ToolButton::keyPress(const KeyEvent& event)
{
    if ((event.key == key::Space || event.key == key::Return) && !event.repeat) {
        if (isEnabled() && onClicked)
            onClicked();
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// ShutterButton

ShutterButton::ShutterButton(Window* window, double diameter)
    : m_diameter(diameter)
{
    m_pulseAnimation = std::make_unique<Animation>(window);
    m_pulseAnimation->setDuration(std::chrono::milliseconds(900));
    m_pulseAnimation->setEasing(Animation::Easing::InOutQuad);
    m_pulseAnimation->setLoops(Animation::Infinite);
    m_pulseAnimation->onUpdate = [this](double value) {
        m_pulse = value;
        requestPaint();
    };
    setToolTip("Take photo");
}

ShutterButton::~ShutterButton() = default;

void ShutterButton::setVideoMode(bool video)
{
    if (video == m_video)
        return;
    m_video = video;
    setToolTip(m_recording ? "Stop recording" : (m_video ? "Start recording" : "Take photo"));
    requestPaint();
}

void ShutterButton::setRecording(bool recording)
{
    if (recording == m_recording)
        return;
    m_recording = recording;
    setToolTip(m_recording ? "Stop recording" : (m_video ? "Start recording" : "Take photo"));
    if (m_recording) {
        m_pulse = 0;
        m_pulseAnimation->start();
    } else {
        m_pulseAnimation->stop();
        m_pulse = 0;
    }
    requestPaint();
}

void ShutterButton::paint(Painter& painter)
{
    const RectF rect = localRect();
    const double centre = rect.width / 2;
    const Color key = (m_video || m_recording) ? style::red() : style::accent();
    const bool enabled = isEnabled();

    if (m_hovered && enabled)
        painter.fillEllipse(rect.adjusted(1, 1, -1, -1), style::withAlpha(key, 0.09));

    if (m_recording) {
        const double grow = 2.5 + 5.5 * m_pulse;
        Path pulse;
        pulse.addEllipse(rect.adjusted(2.5 - grow, 2.5 - grow, -2.5 + grow, -2.5 + grow));
        painter.strokePath(pulse, style::withAlpha(key, 0.42 * (1.0 - m_pulse)), 2.0);
    }

    Path ring;
    ring.addEllipse(rect.adjusted(2.5, 2.5, -2.5, -2.5));
    painter.strokePath(ring, style::withAlpha(key, enabled ? (m_recording ? 0.70 : 0.48) : 0.25), 2.4);

    if (m_recording) {
        const double side = m_pressed ? 17.0 : 20.0;
        const RectF square{centre - side / 2, centre - side / 2, side, side};
        painter.fillRoundedRect(square, 5.5, enabled ? key : style::withAlpha(key, 0.5));
    } else {
        const double radius = (m_pressed ? 20.0 : 22.4);
        const RectF disc{centre - radius, centre - radius, radius * 2, radius * 2};
        painter.fillEllipse(disc, enabled ? key : style::withAlpha(key, 0.45));
        if (enabled && m_hovered) {
            Path sheen;
            sheen.addEllipse(disc);
            painter.fillPath(sheen, LinearGradient::vertical(disc, Color{255, 255, 255, 28}, Color{255, 255, 255, 0}));
        }
        if (m_pressed) {
            Path shade;
            shade.addEllipse(disc);
            painter.fillPath(shade, LinearGradient::vertical(disc, Color{0, 0, 0, 28}, Color{0, 0, 0, 10}));
        }
    }

    if (hasVisibleFocus()) {
        Path focus;
        focus.addEllipse(rect.adjusted(0.6, 0.6, -0.6, -0.6));
        painter.strokePath(focus, style::accent(), 2.0);
    }
}

void ShutterButton::pointerEnter()
{
    m_hovered = true;
    requestPaint();
}

void ShutterButton::pointerLeave()
{
    m_hovered = false;
    m_pressed = false;
    requestPaint();
}

void ShutterButton::pointerPress(const PointerEvent& event)
{
    if (event.button != MouseButton::Left || !isEnabled())
        return;
    m_pressed = true;
    requestPaint();
}

void ShutterButton::pointerRelease(const PointerEvent& event)
{
    if (!m_pressed)
        return;
    m_pressed = false;
    requestPaint();
    const RectF rect = localRect();
    const double dx = event.position.x - rect.width / 2;
    const double dy = event.position.y - rect.height / 2;
    if (dx * dx + dy * dy <= rect.width * rect.width / 4 && isEnabled() && onClicked)
        onClicked();
}

bool ShutterButton::keyPress(const KeyEvent& event)
{
    if ((event.key == key::Space || event.key == key::Return) && !event.repeat) {
        if (isEnabled() && onClicked)
            onClicked();
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// ThumbnailButton

ThumbnailButton::ThumbnailButton(std::string placeholderGlyph)
{
    m_image = addChild<ImageView>();
    m_image->setFillMode(ImageView::FillMode::PreserveAspectCrop);
    m_image->setCornerRadius(11);
    m_image->setAutoTransform(true);
    m_image->setVisible(false);
    m_placeholder = addChild<Icon>(std::move(placeholderGlyph), 22);
    m_placeholder->setColor(style::secondaryRecipe());
    setToolTip("Open gallery");
    setName("camera:recent");
}

void ThumbnailButton::setSource(const std::string& path)
{
    if (path == m_source)
        return;
    m_source = path;
    m_image->setSource(path);
    m_image->setVisible(!path.empty());
    m_placeholder->setVisible(path.empty());
    requestPaint();
}

void ThumbnailButton::layout()
{
    const double w = geometry().width;
    const double h = geometry().height;
    m_image->setGeometry(localRect().adjusted(1.5, 1.5, -1.5, -1.5));
    const double iconSize = 22;
    m_placeholder->setGeometry({style::centred(w, iconSize), style::centred(h, iconSize), iconSize, iconSize});
}

void ThumbnailButton::paint(Painter& painter)
{
    const RectF rect = localRect();
    painter.fillRoundedRect(rect, 12, style::cardHover());
    if (m_source.empty()) {
        const RectF inner = rect.adjusted(0, 0, 0, 0);
        (void)inner;
    }
    if (m_hovered) {
        painter.strokeRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), 12, style::withAlpha(style::accent(), 0.8),
                                  2 * painter.scale());
    }
    if (m_pressed) {
        painter.fillRoundedRect(rect, 12, Color{0, 0, 0, 36});
    }
    if (hasVisibleFocus()) {
        painter.strokeRoundedRect(rect.adjusted(1, 1, -1, -1), 11, style::accent(), 2 * painter.scale());
    }
}

void ThumbnailButton::pointerEnter()
{
    m_hovered = true;
    requestPaint();
}

void ThumbnailButton::pointerLeave()
{
    m_hovered = false;
    m_pressed = false;
    requestPaint();
}

void ThumbnailButton::pointerPress(const PointerEvent& event)
{
    if (event.button != MouseButton::Left)
        return;
    m_pressed = true;
    requestPaint();
}

void ThumbnailButton::pointerRelease(const PointerEvent& event)
{
    if (!m_pressed)
        return;
    m_pressed = false;
    requestPaint();
    if (localRect().contains(event.position) && onClicked)
        onClicked();
}

bool ThumbnailButton::keyPress(const KeyEvent& event)
{
    if ((event.key == key::Space || event.key == key::Return) && !event.repeat) {
        if (onClicked)
            onClicked();
        return true;
    }
    return false;
}

} // namespace cameraapp
