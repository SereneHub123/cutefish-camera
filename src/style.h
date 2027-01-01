// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "ui/color_mixer.h"
#include "ui/geometry.h"
#include "ui/theme.h"

#include <cmath>

// Sizes and colours the Camera shares, in logical pixels. The values follow
// Cutefish Clock and Calendar so the three windows sit together.
namespace cameraapp::style {

inline constexpr double windowWidth = 860;
inline constexpr double windowHeight = 640;
inline constexpr double windowMinimumWidth = 660;
inline constexpr double windowMinimumHeight = 520;

// The frosted header: the window buttons' line, the tab switch and the
// page's buttons.
inline constexpr double headerHeight = 46;
inline constexpr double headerButtonSize = 32;

// A page's side margin and the cards' radius and gap.
inline constexpr double pagePadding = 20;
inline constexpr double cardRadius = 12;
inline constexpr double cardGap = 12;
inline constexpr double previewRadius = 14;
inline constexpr double dockHeight = 92;
inline constexpr double dockRadius = 22;

// Point sizes in logical pixels, four thirds of a pixel a point.
inline double points(double size)
{
    return size * 4 / 3;
}

inline cutefish::ui::Color withAlpha(cutefish::ui::Color color, double alpha)
{
    return color.withAlpha(alpha * color.a / 255.0);
}

cutefish::ui::Color text();
cutefish::ui::Color secondaryText();
cutefish::ui::Color separator();
// The page under the header and the cards on it.
cutefish::ui::Color page();
cutefish::ui::Color card();
// A softer card on the page, such as the empty state's tile.
cutefish::ui::Color cardHover();
// The track a control on the page or header gets.
cutefish::ui::Color controlTint();
cutefish::ui::Color accent();
// Start buttons, live badges and connected states.
cutefish::ui::Color green();
// Stop, cancel, recording and delete.
cutefish::ui::Color red();

// Theme-following colours for labels: resolved again when the theme changes.
cutefish::ui::ColorRecipe textRecipe();
cutefish::ui::ColorRecipe secondaryRecipe();
cutefish::ui::ColorRecipe disabledRecipe();
cutefish::ui::ColorRecipe accentRecipe();

// On the device pixel grid of the scale.
inline double snap(double value, double scale)
{
    return std::round(value * scale) / scale;
}

// Where an item of this length is centred in its parent: each half rounded
// on its own, so odd lengths lean the same way everywhere.
inline double centred(double parent, double item)
{
    return std::round(parent / 2) - std::round(item / 2);
}

} // namespace cameraapp::style
