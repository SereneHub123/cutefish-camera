// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause
//
// Adapted from Cutefish Clock's header bar, so the Camera's header lines up
// with the other Cutefish apps to the pixel.

#pragma once

#include "page.h"

#include "ui/view.h"

#include <memory>
#include <vector>

namespace cutefish::ui {
class Animation;
class SegmentedControl;
} // namespace cutefish::ui

namespace cameraapp {

// The header's tools over the window buttons' line: the Photo/Video switch
// centred on the window, the current camera's buttons at the end. It lies
// in a ui::WindowHeader, under its buttons.
class HeaderBar : public cutefish::ui::View
{
public:
    // The gap between two plates at the end.
    static constexpr double kPlateGap = 8;
    static constexpr double kSwitchHeight = 28;

    HeaderBar();
    ~HeaderBar() override;

    cutefish::ui::SegmentedControl* modeSwitch() const { return m_tabs; }
    // Locks the Photo/Video switch while recording or counting down.
    void setModesEnabled(bool enabled);
    // The page's buttons, faded in when they change.
    void setActions(std::vector<HeaderAction> actions, bool animated);
    // Updates the header buttons for the window's active state.
    void updateActive();
    // Where the plates and the switch are centred, from the header's top.
    double controlCentre() const;
    // The end buttons' area, in local coordinates, as of the last layout.
    cutefish::ui::RectF actionsRect() const;

protected:
    void layout() override;

private:
    class Actions;

    cutefish::ui::SegmentedControl* m_tabs;
    Actions* m_actions = nullptr;
    std::unique_ptr<cutefish::ui::Animation> m_fade;
};

} // namespace cameraapp
