// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#include "page.h"

namespace cameraapp {

Page::~Page() = default;

void Page::setHeaderHeight(double height)
{
    if (height == m_headerHeight)
        return;
    m_headerHeight = height;
    requestLayout();
}

} // namespace cameraapp
