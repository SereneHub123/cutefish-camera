// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "base/signal.h"

#include <memory>
#include <string>
#include <vector>

namespace cutefish::base::dbus {
class Connection;
class Object;
} // namespace cutefish::base::dbus

namespace cameraapp {

// The running Camera on the session bus: the single instance's object and
// the running-application object the dock follows.
class App
{
public:
    static constexpr const char* kService = "org.cutefish.Camera";
    static constexpr const char* kPath = "/Camera";

    App();
    ~App();

    App(const App&) = delete;
    App& operator=(const App&) = delete;

    // The single instance's object, before its name is asked for.
    void publish(cutefish::base::dbus::Connection* bus);
    // The dock's object, once the name is ours.
    void publishInstance(cutefish::base::dbus::Connection* bus);

    // Another launch asked for the window.
    cutefish::base::Signal<const std::string&> activateRequested;
    cutefish::base::Signal<> quitRequested;

private:
    std::unique_ptr<cutefish::base::dbus::Object> m_object;
    std::unique_ptr<cutefish::base::dbus::Object> m_instance;
};

} // namespace cameraapp
