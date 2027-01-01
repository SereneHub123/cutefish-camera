// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "ui/view.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace cutefish::ui {
class Animation;
class Icon;
class ImageView;
class Label;
class Window;
} // namespace cutefish::ui

namespace cameraapp {

// A round tool of the camera's control dock: a glyph on a tinted plate,
// checked when its option is on, with an optional small badge ("3s").
class ToolButton : public cutefish::ui::View
{
public:
    ToolButton(std::string glyph, std::string toolTip, std::string name = {});

    void setChecked(bool checked);
    bool isChecked() const { return m_checked; }
    // The accent badge at the lower right; empty hides it.
    void setBadge(std::string text);

    cutefish::ui::SizeF sizeHint() const override { return {42, 42}; }
    bool acceptsPointer() const override { return true; }
    bool acceptsFocus() const override { return true; }

    std::function<void()> onClicked;

protected:
    void layout() override;
    void paint(cutefish::ui::Painter& painter) override;
    void enabledChanged() override;
    void pointerEnter() override;
    void pointerLeave() override;
    void pointerPress(const cutefish::ui::PointerEvent& event) override;
    void pointerRelease(const cutefish::ui::PointerEvent& event) override;
    bool keyPress(const cutefish::ui::KeyEvent& event) override;
    void focusIn(cutefish::ui::FocusReason) override { requestPaint(); }
    void focusOut() override { requestPaint(); }

private:
    bool active() const { return m_checked || !m_badge.empty(); }

    cutefish::ui::Icon* m_icon;
    cutefish::ui::Label* m_badgeLabel;
    cutefish::ui::RectF m_badgePill;
    std::string m_badge;
    std::string m_toolTip;
    bool m_checked = false;
    bool m_hovered = false;
    bool m_pressed = false;
};

// The shutter: a ring and a filled disc in the accent colour for photos,
// red for video, turning into a rounded stop square with a soft pulse
// while recording.
class ShutterButton : public cutefish::ui::View
{
public:
    explicit ShutterButton(cutefish::ui::Window* window, double diameter = 58);
    ~ShutterButton() override;

    void setVideoMode(bool video);
    bool videoMode() const { return m_video; }
    void setRecording(bool recording);
    bool isRecording() const { return m_recording; }

    cutefish::ui::SizeF sizeHint() const override { return {m_diameter, m_diameter}; }
    bool acceptsPointer() const override { return true; }
    bool acceptsFocus() const override { return true; }

    std::function<void()> onClicked;

protected:
    void paint(cutefish::ui::Painter& painter) override;
    void enabledChanged() override { requestPaint(); }
    void pointerEnter() override;
    void pointerLeave() override;
    void pointerPress(const cutefish::ui::PointerEvent& event) override;
    void pointerRelease(const cutefish::ui::PointerEvent& event) override;
    bool keyPress(const cutefish::ui::KeyEvent& event) override;
    void focusIn(cutefish::ui::FocusReason) override { requestPaint(); }
    void focusOut() override { requestPaint(); }

private:
    double m_diameter;
    bool m_video = false;
    bool m_recording = false;
    bool m_hovered = false;
    bool m_pressed = false;
    double m_pulse = 0;
    std::unique_ptr<cutefish::ui::Animation> m_pulseAnimation;
};

// The latest capture in the control dock: a rounded thumbnail that opens
// the gallery, or a quiet placeholder when nothing has been captured yet.
class ThumbnailButton : public cutefish::ui::View
{
public:
    explicit ThumbnailButton(std::string placeholderGlyph = "image");

    void setSource(const std::string& path);
    const std::string& source() const { return m_source; }

    cutefish::ui::SizeF sizeHint() const override { return {54, 54}; }
    bool acceptsPointer() const override { return true; }
    bool acceptsFocus() const override { return true; }

    std::function<void()> onClicked;

protected:
    void layout() override;
    void paint(cutefish::ui::Painter& painter) override;
    void pointerEnter() override;
    void pointerLeave() override;
    void pointerPress(const cutefish::ui::PointerEvent& event) override;
    void pointerRelease(const cutefish::ui::PointerEvent& event) override;
    bool keyPress(const cutefish::ui::KeyEvent& event) override;
    void focusIn(cutefish::ui::FocusReason) override { requestPaint(); }
    void focusOut() override { requestPaint(); }

private:
    cutefish::ui::ImageView* m_image;
    cutefish::ui::Icon* m_placeholder;
    std::string m_source;
    bool m_hovered = false;
    bool m_pressed = false;
};

} // namespace cameraapp
