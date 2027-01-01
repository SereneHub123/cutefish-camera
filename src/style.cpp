// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#include "style.h"

using cutefish::ui::Color;
using cutefish::ui::ColorRecipe;
using cutefish::ui::Theme;

namespace cameraapp::style {

Color text()
{
    return Theme::current().text;
}

Color secondaryText()
{
    return withAlpha(Theme::current().text, 0.55);
}

Color separator()
{
    return withAlpha(Theme::current().text, 0.08);
}

Color page()
{
    return Theme::current().secondBackground;
}

Color card()
{
    return Theme::current().background;
}

Color cardHover()
{
    return Theme::current().alternateBackground;
}

Color controlTint()
{
    return Theme::current().darkMode ? Color{255, 255, 255, 18} : Color{0, 0, 0, 12};
}

Color accent()
{
    return Theme::current().highlight;
}

Color green()
{
    return cutefish::ui::accent::green;
}

Color red()
{
    return cutefish::ui::accent::red;
}

ColorRecipe textRecipe()
{
    return ColorRecipe([](const cutefish::ui::ColorProvider&) { return text(); });
}

ColorRecipe secondaryRecipe()
{
    return ColorRecipe([](const cutefish::ui::ColorProvider&) { return secondaryText(); });
}

ColorRecipe disabledRecipe()
{
    return ColorRecipe([](const cutefish::ui::ColorProvider&) { return Theme::current().disabledText; });
}

ColorRecipe accentRecipe()
{
    return ColorRecipe([](const cutefish::ui::ColorProvider&) { return accent(); });
}

} // namespace cameraapp::style
