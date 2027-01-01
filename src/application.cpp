// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#include "application.h"

#include "base/dbus.h"

namespace cameraapp {

App::App() = default;

App::~App() = default;

void App::publish(cutefish::base::dbus::Connection* bus)
{
    if (!bus)
        return;
    m_object = std::make_unique<cutefish::base::dbus::Object>(bus, kPath, kService);
    m_object->addMethod(
        "open",
        [this](const std::vector<std::string>&, const std::string& activationToken) {
            activateRequested.emit(activationToken);
        },
        cutefish::base::dbus::ArgumentNames{{"paths", "activationToken"}, {}});
    m_object->publish();
}

void App::publishInstance(cutefish::base::dbus::Connection* bus)
{
    if (!bus)
        return;
    // The dock's view of a running application: the dock's Quit (and
    // Command+Q) ends it here rather than closing its window.
    m_instance = std::make_unique<cutefish::base::dbus::Object>(bus, "/org/cutefish/Application",
                                                                "org.cutefish.Application");
    m_instance->addProperty("AppId", [] { return std::string("cutefish-camera"); });
    m_instance->addProperty("ShowsInDock", [] { return true; });
    m_instance->addMethod(
        "Launch",
        [this](const std::vector<std::string>&, const std::string& activationToken) {
            activateRequested.emit(activationToken);
        },
        cutefish::base::dbus::ArgumentNames{{"paths", "activationToken"}, {}});
    m_instance->addMethod("Quit", [this] { quitRequested.emit(); });
    m_instance->publish();
    bus->requestName("org.cutefish.Application.cutefish_camera");
}

} // namespace cameraapp
