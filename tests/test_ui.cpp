// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#include "camera_page.h"
#include "camera_window.h"
#include "context.h"
#include "icons.h"

#include "base/event_loop.h"
#include "base/timer.h"
#include "ui/application.h"
#include "ui/button.h"
#include "ui/combo_box.h"
#include "ui/icon.h"
#include "ui/image.h"
#include "ui/test_driver.h"
#include "ui/theme.h"
#include "ui/window.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

using namespace cameraapp;
using namespace cutefish;

namespace {

int g_checks = 0;
int g_failures = 0;
std::filesystem::path g_tempRoot;
int g_argc = 0;
char** g_argv = nullptr;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        ++g_checks;                                                                                                    \
        if (!(cond)) {                                                                                                 \
            ++g_failures;                                                                                              \
            std::cerr << "    FAIL " << __FILE__ << ":" << __LINE__ << ": CHECK(" #cond ")\n";                         \
        }                                                                                                              \
    } while (0)

void driverFailed(const std::string& message)
{
    ++g_failures;
    std::cerr << "    FAIL driver: " << message << "\n";
}

void pump(int milliseconds)
{
    base::EventLoop& loop = ui::Application::instance()->loop();
    base::Timer timer(&loop);
    timer.onTimeout = [&loop] { loop.quit(); };
    timer.start(std::chrono::milliseconds(milliseconds));
    loop.run();
}

PageContext::Paths testPaths(const std::string& name)
{
    const std::filesystem::path dir = g_tempRoot / name;
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    return {dir.string() + "/camera.conf", dir.string() + "/captures", dir.string() + "/thumbs"};
}

PageContext::CameraEnumerator noCameras()
{
    return [] { return std::vector<CameraInfo>{}; };
}

PageContext::CameraEnumerator missingCamera()
{
    return [] {
        return std::vector<CameraInfo>{{"/dev/cutefish-camera-missing", "Test Camera", "usb"}};
    };
}

void testEmptyState()
{
    ui::Theme::setCurrent(ui::Theme::dark());
    CameraWindow::Options options;
    options.paths = testPaths("ui-empty");
    options.restoresSize = false;
    options.enumerateCameras = noCameras();
    CameraWindow window(options);
    window.show();
    ui::TestDriver driver(window.window(), driverFailed);
    driver.setActive(true);
    driver.setKeyboardFocus(true);
    driver.layout();
    pump(60);
    driver.layout();

    CHECK(!window.cameraPage()->isConnected());
    CHECK(!window.cameraPage()->isRecording());
    CHECK(!window.cameraPage()->isCountingDown());
    CHECK(!window.cameraPage()->isBusy());
    CHECK(!window.cameraPage()->isVideoMode());
    CHECK(window.context().cameras().empty());

    CHECK(driver.shows("camera:preview"));
    CHECK(driver.shows("camera:dock"));
    CHECK(driver.shows("camera:shutter"));
    CHECK(driver.shows("camera:mirror"));
    CHECK(driver.shows("camera:grid"));
    CHECK(driver.shows("camera:timer"));
    CHECK(driver.shows("camera:recent"));
    CHECK(driver.shows("header:modes"));
    CHECK(driver.shows("header:camera-settings"));
    CHECK(driver.shows("camera:retry"));
    CHECK(!driver.shows("camera:demo"));
    CHECK(!driver.shows("header:camera-switch"));
    CHECK(driver.showsText("No camera found"));

    ui::View* shutter = driver.find("camera:shutter");
    CHECK(shutter && !shutter->isEnabled());
    ui::View* mirror = driver.find("camera:mirror");
    CHECK(mirror && !mirror->isEnabled());
    ui::View* grid = driver.find("camera:grid");
    CHECK(grid && !grid->isEnabled());
    ui::View* timer = driver.find("camera:timer");
    CHECK(timer && !timer->isEnabled());
    ui::View* recent = driver.find("camera:recent");
    CHECK(recent && recent->isEnabled());

    // The window renders and follows the theme.
    const ui::Image frame = window.window().grab();
    CHECK(frame.width() == 860);
    CHECK(frame.height() == 640);
    CHECK(frame.pixel(430, 300).a == 255);
    CHECK(frame.pixel(430, 620).a == 255);

    // Retrying with no camera leaves the empty state in place.
    CHECK(driver.click("camera:retry"));
    driver.layout();
    pump(40);
    driver.layout();
    CHECK(!window.cameraPage()->isConnected());
    CHECK(driver.shows("camera:retry"));
    CHECK(!driver.shows("camera:demo"));

    // The mode switch still works before a camera is open.
    CHECK(driver.chooseSegment("header:modes", 1));
    driver.layout();
    CHECK(window.cameraPage()->isVideoMode());
    CHECK(driver.chooseSegment("header:modes", 0));
    driver.layout();
    CHECK(!window.cameraPage()->isVideoMode());

    // Losing and regaining focus with no camera keeps the empty state.
    driver.setActive(false);
    pump(30);
    CHECK(!window.cameraPage()->isConnected());
    driver.setActive(true);
    pump(40);
    driver.layout();
    CHECK(!window.cameraPage()->isConnected());
    CHECK(driver.shows("camera:retry"));

    window.window().setContentView(nullptr);
}

void testOpenFailure()
{
    ui::Theme::setCurrent(ui::Theme::light());
    CameraWindow::Options options;
    options.paths = testPaths("ui-failure");
    options.restoresSize = false;
    options.enumerateCameras = missingCamera();
    CameraWindow window(options);
    window.show();
    ui::TestDriver driver(window.window(), driverFailed);
    driver.setActive(true);
    driver.setKeyboardFocus(true);
    driver.layout();
    pump(60);
    driver.layout();

    CHECK(window.context().cameras().size() == 1);
    CHECK(!window.cameraPage()->isConnected());
    CHECK(window.cameraPage()->currentCamera().path == "/dev/cutefish-camera-missing");
    CHECK(driver.showsText("Can't open camera"));
    CHECK(driver.shows("camera:retry"));
    CHECK(!driver.shows("camera:demo"));
    CHECK(driver.shows("header:camera-settings"));
    // One camera is not enough for the switch button.
    CHECK(!driver.shows("header:camera-switch"));

    CHECK(driver.click("camera:retry"));
    driver.layout();
    pump(40);
    driver.layout();
    CHECK(!window.cameraPage()->isConnected());
    CHECK(driver.showsText("Can't open camera"));
    CHECK(driver.shows("camera:retry"));
    CHECK(!driver.shows("camera:demo"));

    const ui::Image frame = window.window().grab();
    CHECK(frame.width() == 860);
    CHECK(frame.height() == 640);

    window.window().setContentView(nullptr);
}

void testSettingsDialog()
{
    ui::Theme::setCurrent(ui::Theme::dark());
    CameraWindow::Options options;
    options.paths = testPaths("ui-settings");
    options.restoresSize = false;
    options.enumerateCameras = missingCamera();
    CameraWindow window(options);
    window.show();
    ui::TestDriver driver(window.window(), driverFailed);
    driver.setActive(true);
    driver.setKeyboardFocus(true);
    driver.layout();

    CHECK(driver.click("header:camera-settings"));
    ui::Window* dialog = nullptr;
    CHECK(ui::TestDriver::waitFor(
        [&] {
            dialog = driver.dialog();
            return dialog != nullptr;
        },
        std::chrono::milliseconds(2000)));
    if (dialog) {
        ui::TestDriver dialogDriver(*dialog, driverFailed);
        dialogDriver.layout();
        CHECK(dialogDriver.shows("settings:camera"));
        CHECK(dialogDriver.shows("settings:quality"));
        CHECK(dialogDriver.shows("settings:change-folder"));
        CHECK(dialogDriver.shows("settings:open-folder"));
        CHECK(dialogDriver.shows("settings:done"));
        CHECK(!dialogDriver.showsText("Demo camera"));
        ui::ComboBox* combo = dialogDriver.find<ui::ComboBox>("settings:camera");
        CHECK(combo != nullptr);
        if (combo) {
            CHECK(combo->isEnabled());
            CHECK(dialogDriver.text("settings:camera") == "Test Camera");
        }
        // Drag photo quality from 92% down: the setting follows without reopening.
        CHECK(dialogDriver.dragSlider("settings:quality", 0.8, 0.4));
        dialogDriver.layout();
        CHECK(window.context().photoQuality() < 92);
        CHECK(dialogDriver.click("settings:done"));
        CHECK(ui::TestDriver::waitFor([&] { return driver.dialog() == nullptr; }, std::chrono::milliseconds(2000)));
    }

    window.window().setContentView(nullptr);

    // Without any camera the camera picker is shown but cannot be changed.
    CameraWindow::Options emptyOptions;
    emptyOptions.paths = testPaths("ui-settings-empty");
    emptyOptions.restoresSize = false;
    emptyOptions.enumerateCameras = noCameras();
    CameraWindow emptyWindow(emptyOptions);
    emptyWindow.show();
    ui::TestDriver emptyDriver(emptyWindow.window(), driverFailed);
    emptyDriver.setActive(true);
    emptyDriver.setKeyboardFocus(true);
    emptyDriver.layout();
    CHECK(emptyDriver.click("header:camera-settings"));
    ui::Window* emptyDialog = nullptr;
    CHECK(ui::TestDriver::waitFor(
        [&] {
            emptyDialog = emptyDriver.dialog();
            return emptyDialog != nullptr;
        },
        std::chrono::milliseconds(2000)));
    if (emptyDialog) {
        ui::TestDriver dialogDriver(*emptyDialog, driverFailed);
        dialogDriver.layout();
        CHECK(dialogDriver.shows("settings:camera"));
        ui::ComboBox* combo = dialogDriver.find<ui::ComboBox>("settings:camera");
        CHECK(combo != nullptr);
        if (combo)
            CHECK(!combo->isEnabled());
        CHECK(dialogDriver.click("settings:done"));
        CHECK(ui::TestDriver::waitFor([&] { return emptyDriver.dialog() == nullptr; },
                                      std::chrono::milliseconds(2000)));
    }
    emptyWindow.window().setContentView(nullptr);
}

struct TestCase
{
    const char* name;
    void (*run)();
};

} // namespace

int main(int argc, char** argv)
{
    g_argc = argc;
    g_argv = argv;

    std::error_code ec;
    std::filesystem::path base = std::filesystem::temp_directory_path(ec);
    if (ec)
        base = "/tmp";
    if (const char* overrideDir = std::getenv("CAMERA_TESTS_TMPDIR"); overrideDir && *overrideDir)
        base = overrideDir;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    g_tempRoot = base / ("camera-ui-tests-" + std::to_string(long(::getpid())) + "-" + std::to_string(stamp));
    std::filesystem::create_directories(g_tempRoot, ec);
    if (ec) {
        std::cerr << "cannot create temporary directory " << g_tempRoot.string() << "\n";
        return 2;
    }

    const std::string home = (g_tempRoot / "home").string();
    std::filesystem::create_directories(home + "/.config", ec);
    std::filesystem::create_directories(home + "/.cache", ec);
    std::filesystem::create_directories(home + "/.local/share", ec);
    std::filesystem::create_directories(home + "/.local/state", ec);
    const std::string runtimeDir = (g_tempRoot / "runtime").string();
    std::filesystem::create_directories(runtimeDir, ec);
    ::chmod(runtimeDir.c_str(), 0700);
    ::setenv("HOME", home.c_str(), 1);
    ::setenv("XDG_CONFIG_HOME", (home + "/.config").c_str(), 1);
    ::setenv("XDG_CACHE_HOME", (home + "/.cache").c_str(), 1);
    ::setenv("XDG_DATA_HOME", (home + "/.local/share").c_str(), 1);
    ::setenv("XDG_STATE_HOME", (home + "/.local/state").c_str(), 1);
    ::setenv("XDG_RUNTIME_DIR", runtimeDir.c_str(), 1);

    ui::Application app(g_argc, g_argv, ui::Application::Platform::Headless);
    for (const auto& [name, svg] : embeddedIcons())
        ui::Icon::registerGlyph(std::string(name), std::string(svg));

    const TestCase tests[] = {
        {"ui/empty-state", testEmptyState},
        {"ui/open-failure", testOpenFailure},
        {"ui/settings-dialog", testSettingsDialog},
    };

    for (const TestCase& test : tests) {
        std::cout << "[ RUN      ] " << test.name << std::endl;
        const int failuresBefore = g_failures;
        try {
            test.run();
        } catch (const std::exception& exception) {
            ++g_failures;
            std::cerr << "    FAIL exception: " << exception.what() << "\n";
        } catch (...) {
            ++g_failures;
            std::cerr << "    FAIL unknown exception\n";
        }
        if (g_failures == failuresBefore)
            std::cout << "[       OK ] " << test.name << std::endl;
        else
            std::cout << "[  FAILED  ] " << test.name << std::endl;
    }

    std::filesystem::remove_all(g_tempRoot, ec);
    std::cout << "\n" << g_checks << " checks, " << g_failures << " failures" << std::endl;
    return g_failures == 0 ? 0 : 1;
}
