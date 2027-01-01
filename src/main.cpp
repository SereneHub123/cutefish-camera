// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#include "application.h"
#include "camera_window.h"
#include "icons.h"

#include "base/command_line.h"
#include "base/dbus.h"
#include "base/i18n.h"
#include "ui/application.h"
#include "ui/icon.h"

#include <chrono>
#include <string>
#include <vector>

using namespace cutefish;
using namespace std::chrono_literals;

int main(int argc, char** argv)
{
    base::CommandLineParser parser;
    parser.setApplicationDescription("Cutefish Camera");
    parser.setApplicationVersion(CUTEFISH_CAMERA_VERSION);
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({"demo", "Start with the built-in demo camera"});
    parser.process(argc, argv);

    ui::Application app(argc, argv);
    app.setApplicationId("cutefish-camera");
    i18n::setDomain("cutefish-camera");
    for (const auto& [name, svg] : embeddedIcons())
        ui::Icon::registerGlyph(std::string(name), std::string(svg));

    // The object goes up before the name, so a second launch that finds the
    // name always finds someone to raise.
    cameraapp::App application;
    base::dbus::Connection* bus = app.sessionBus();
    if (bus) {
        application.publish(bus);
        if (!bus->requestName(cameraapp::App::kService)) {
            base::dbus::Proxy running(bus, cameraapp::App::kService, cameraapp::App::kPath,
                                      cameraapp::App::kService);
            running.setTimeout(3s);
            if (!running.call("open", std::vector<std::string>(), app.takeActivationToken()).isError())
                return 0;
        }
        application.publishInstance(bus);
    }

    cameraapp::CameraWindow::Options options;
    options.demo = parser.isSet("demo");
    cameraapp::CameraWindow window(std::move(options));
    auto activate = application.activateRequested.connect([&window](const std::string& token) { window.activate(token); });
    auto quit = application.quitRequested.connect([&app] { app.quit(); });
    window.show();
    return app.run();
}
