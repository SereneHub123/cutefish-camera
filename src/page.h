// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "ui/view.h"

#include <functional>
#include <string>
#include <vector>

namespace cameraapp {

// A button a page puts at the header's end, named "header:<id>": a round
// glyph button when it has a glyph, else a text button ("Retry").
struct HeaderAction
{
    std::string id;
    std::string glyph;
    std::string text;
    bool enabled = true;
    // A text button drawn in the accent colour.
    bool prominent = false;
    std::function<void()> triggered;
};

// The window's page, filling it below the header. The window asks it again
// for its header buttons whenever PageContext::actionsChanged() is called.
class Page : public cutefish::ui::View
{
public:
    ~Page() override;

    // The buttons at the header's end, in reading order.
    virtual std::vector<HeaderAction> headerActions() { return {}; }

    // The page became current, or stopped being it.
    virtual void activated() {}
    virtual void deactivated() {}

    // The space the page leaves free for the frosted header over its top.
    double headerHeight() const { return m_headerHeight; }
    void setHeaderHeight(double height);

private:
    double m_headerHeight = 0;
};

} // namespace cameraapp
