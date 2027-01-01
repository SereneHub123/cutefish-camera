// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#include "camera_page.h"
#include "camera_window.h"
#include "context.h"
#include "icons.h"
#include "library.h"

#include "base/event_loop.h"
#include "base/timer.h"
#include "ui/application.h"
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
#include <fstream>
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

std::vector<std::string> filesWithExtension(const std::string& folder, const std::string& extension)
{
    std::vector<std::string> result;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
        if (entry.is_regular_file(ec) && entry.path().extension() == extension)
            result.push_back(entry.path().string());
    }
    return result;
}

bool startsWithJpeg(const std::string& path)
{
    std::ifstream file(path, std::ios::binary);
    unsigned char bytes[2] = {};
    file.read(reinterpret_cast<char*>(bytes), 2);
    return file.gcount() == 2 && bytes[0] == 0xFF && bytes[1] == 0xD8;
}

void testLiveControlsAndFocusRelease()
{
    ui::Theme::setCurrent(ui::Theme::dark());
    CameraWindow::Options options;
    options.paths = testPaths("ui-controls");
    options.demo = true;
    options.restoresSize = false;
    CameraWindow window(options);
    window.show();
    ui::TestDriver driver(window.window(), driverFailed);
    driver.setActive(true);
    driver.setKeyboardFocus(true);
    driver.layout();

    CHECK(window.cameraPage()->isConnected());
    CHECK(window.cameraPage()->currentCamera().demo);
    CHECK(driver.shows("camera:preview"));
    CHECK(driver.shows("camera:dock"));
    CHECK(driver.shows("camera:shutter"));
    CHECK(driver.shows("camera:mirror"));
    CHECK(driver.shows("camera:grid"));
    CHECK(driver.shows("camera:timer"));
    CHECK(driver.shows("camera:recent"));
    CHECK(driver.shows("header:modes"));
    CHECK(!driver.shows("camera:retry"));

    // Let a demo frame arrive, then render the window.
    pump(250);
    driver.layout();
    const ui::Image frame = window.window().grab();
    CHECK(frame.width() == 860);
    CHECK(frame.height() == 640);
    CHECK(frame.pixel(430, 300).a == 255);
    CHECK(frame.pixel(430, 620).a == 255);

    // Mirror: toolbar and setting stay in step.
    CHECK(driver.click("camera:mirror"));
    driver.layout();
    CHECK(window.context().mirrorPreview());
    CHECK(driver.click("camera:mirror"));
    driver.layout();
    CHECK(!window.context().mirrorPreview());

    // Grid: off, on, off.
    CHECK(driver.click("camera:grid"));
    driver.layout();
    CHECK(window.context().gridEnabled());
    CHECK(driver.click("camera:grid"));
    driver.layout();
    CHECK(!window.context().gridEnabled());

    // Timer cycles Off, 3 s, 10 s, Off.
    CHECK(window.context().timerSeconds() == 0);
    CHECK(driver.click("camera:timer"));
    driver.layout();
    CHECK(window.context().timerSeconds() == 3);
    CHECK(driver.click("camera:timer"));
    driver.layout();
    CHECK(window.context().timerSeconds() == 10);
    CHECK(driver.click("camera:timer"));
    driver.layout();
    CHECK(window.context().timerSeconds() == 0);

    // Losing focus releases the camera; regaining it opens the demo again.
    driver.setActive(false);
    pump(60);
    CHECK(!window.cameraPage()->isConnected());
    driver.setActive(true);
    pump(60);
    CHECK(window.cameraPage()->isConnected());
    CHECK(ui::TestDriver::waitFor([&] { return window.cameraPage()->isConnected(); }, std::chrono::milliseconds(2000)));

    window.window().setContentView(nullptr);
}

void testPhotoCapture()
{
    ui::Theme::setCurrent(ui::Theme::light());
    CameraWindow::Options options;
    options.paths = testPaths("ui-photo");
    options.demo = true;
    options.restoresSize = false;
    CameraWindow window(options);
    window.show();
    ui::TestDriver driver(window.window(), driverFailed);
    driver.setActive(true);
    driver.setKeyboardFocus(true);
    driver.layout();
    pump(150);

    const std::string folder = window.context().cameraFolder();
    CHECK(filesWithExtension(folder, ".jpg").empty());
    CHECK(driver.click("camera:shutter"));
    const bool saved = ui::TestDriver::waitFor(
        [&] {
            return !window.cameraPage()->isBusy() && !filesWithExtension(folder, ".jpg").empty();
        },
        std::chrono::milliseconds(4000));
    CHECK(saved);
    const std::vector<std::string> photos = filesWithExtension(folder, ".jpg");
    CHECK(photos.size() == 1);
    if (!photos.empty()) {
        CHECK(startsWithJpeg(photos.front()));
        std::error_code ec;
        CHECK(std::filesystem::file_size(photos.front(), ec) > 1000);
    }
    driver.layout();
    CHECK(driver.shows("camera:recent"));
    pump(120);
    driver.layout();
    const ui::Image frame = window.window().grab();
    CHECK(frame.width() == 860);

    window.window().setContentView(nullptr);
}

void testVideoRecording()
{
    ui::Theme::setCurrent(ui::Theme::dark());
    CameraWindow::Options options;
    options.paths = testPaths("ui-video");
    options.demo = true;
    options.restoresSize = false;
    CameraWindow window(options);
    window.show();
    ui::TestDriver driver(window.window(), driverFailed);
    driver.setActive(true);
    driver.setKeyboardFocus(true);
    driver.layout();
    pump(120);

    CHECK(driver.chooseSegment("header:modes", 1));
    driver.layout();
    CHECK(window.cameraPage()->isVideoMode());
    CHECK(!window.cameraPage()->isRecording());

    const std::string folder = window.context().cameraFolder();
    CHECK(driver.click("camera:shutter"));
    const bool started = ui::TestDriver::waitFor([&] { return window.cameraPage()->isRecording(); },
                                                 std::chrono::milliseconds(2000));
    CHECK(started);
    driver.layout();
    // The mode switch is locked while recording.
    window.cameraPage()->setVideoMode(false);
    CHECK(window.cameraPage()->isVideoMode());

    pump(500);
    CHECK(driver.click("camera:shutter"));
    const bool finished = ui::TestDriver::waitFor(
        [&] {
            return !window.cameraPage()->isBusy() && !filesWithExtension(folder, ".avi").empty();
        },
        std::chrono::milliseconds(5000));
    CHECK(finished);
    const std::vector<std::string> videos = filesWithExtension(folder, ".avi");
    CHECK(videos.size() == 1);
    if (!videos.empty()) {
        const std::vector<MediaItem> items = MediaLibrary::scan(folder, window.context().thumbnailDir());
        CHECK(items.size() == 1);
        if (!items.empty()) {
            CHECK(items.front().video);
            CHECK(items.front().durationSeconds > 0.1);
            CHECK(!items.front().thumbPath.empty());
        }
    }
    driver.layout();
    CHECK(driver.chooseSegment("header:modes", 0));
    driver.layout();
    CHECK(!window.cameraPage()->isVideoMode());

    window.window().setContentView(nullptr);
}

void testCountdown()
{
    ui::Theme::setCurrent(ui::Theme::dark());
    CameraWindow::Options options;
    options.paths = testPaths("ui-countdown");
    options.demo = true;
    options.restoresSize = false;
    CameraWindow window(options);
    window.show();
    ui::TestDriver driver(window.window(), driverFailed);
    driver.setActive(true);
    driver.setKeyboardFocus(true);
    driver.layout();
    pump(120);
    const std::string folder = window.context().cameraFolder();

    // Cancel a running countdown: no photo is taken.
    window.context().setTimerSeconds(3);
    window.context().settingsChanged.emit();
    driver.layout();
    CHECK(driver.click("camera:shutter"));
    CHECK(window.cameraPage()->isCountingDown());
    driver.layout();
    CHECK(!driver.shows("camera:retry"));
    pump(150);
    CHECK(driver.click("camera:shutter"));
    pump(60);
    CHECK(!window.cameraPage()->isCountingDown());
    CHECK(!window.cameraPage()->isBusy());
    CHECK(filesWithExtension(folder, ".jpg").empty());

    // Let a full 3 second countdown finish and take the photo.
    CHECK(driver.click("camera:shutter"));
    CHECK(window.cameraPage()->isCountingDown());
    const bool saved = ui::TestDriver::waitFor(
        [&] {
            return !window.cameraPage()->isCountingDown() && !window.cameraPage()->isBusy() &&
                   !filesWithExtension(folder, ".jpg").empty();
        },
        std::chrono::milliseconds(6000));
    CHECK(saved);
    CHECK(filesWithExtension(folder, ".jpg").size() == 1);
    window.context().setTimerSeconds(0);

    window.window().setContentView(nullptr);
}

void testSettingsDialog()
{
    ui::Theme::setCurrent(ui::Theme::dark());
    CameraWindow::Options options;
    options.paths = testPaths("ui-settings");
    options.demo = true;
    options.restoresSize = false;
    CameraWindow window(options);
    window.show();
    ui::TestDriver driver(window.window(), driverFailed);
    driver.setActive(true);
    driver.setKeyboardFocus(true);
    driver.layout();

    CHECK(driver.click("header:camera-settings"));
    ui::Window* dialog = nullptr;
    CHECK(ui::TestDriver::waitFor([&] {
        dialog = driver.dialog();
        return dialog != nullptr;
    }, std::chrono::milliseconds(2000)));
    if (dialog) {
        ui::TestDriver dialogDriver(*dialog, driverFailed);
        dialogDriver.layout();
        CHECK(dialogDriver.shows("settings:camera"));
        CHECK(dialogDriver.shows("settings:quality"));
        CHECK(dialogDriver.shows("settings:change-folder"));
        CHECK(dialogDriver.shows("settings:done"));
        // The camera combo lists the demo camera for this machine.
        CHECK(dialogDriver.find<ui::ComboBox>("settings:camera") != nullptr);
        // Drag photo quality from 92% down: the setting follows without reopening.
        CHECK(dialogDriver.dragSlider("settings:quality", 0.8, 0.4));
        dialogDriver.layout();
        CHECK(window.context().photoQuality() < 92);
        CHECK(window.cameraPage()->isConnected());
        CHECK(dialogDriver.click("settings:done"));
        CHECK(ui::TestDriver::waitFor([&] { return driver.dialog() == nullptr; }, std::chrono::milliseconds(2000)));
    }

    window.window().setContentView(nullptr);
}

void testEmptyStateOffersDemo()
{
    CameraWindow::Options options;
    options.paths = testPaths("ui-empty");
    options.demo = false;
    options.restoresSize = false;
    CameraWindow window(options);
    window.show();
    ui::TestDriver driver(window.window(), driverFailed);
    driver.setActive(true);
    driver.setKeyboardFocus(true);
    driver.layout();

    if (window.context().cameras().empty()) {
        CHECK(!window.cameraPage()->isConnected());
        CHECK(driver.shows("camera:retry"));
        CHECK(driver.shows("camera:demo"));
        CHECK(driver.shows("camera:shutter"));
        CHECK(driver.showsText("No camera found"));
        CHECK(driver.click("camera:demo"));
        const bool connected = ui::TestDriver::waitFor(
            [&] { return window.cameraPage()->isConnected() && window.cameraPage()->currentCamera().demo; },
            std::chrono::milliseconds(2000));
        CHECK(connected);
        driver.layout();
        CHECK(!driver.shows("camera:retry"));
    } else {
        // A machine with a real camera: the page opens it instead.
        CHECK(window.cameraPage()->isConnected());
    }

    window.window().setContentView(nullptr);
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
        {"ui/live-controls-focus", testLiveControlsAndFocusRelease},
        {"ui/photo", testPhotoCapture},
        {"ui/video", testVideoRecording},
        {"ui/countdown", testCountdown},
        {"ui/settings-dialog", testSettingsDialog},
        {"ui/empty-state", testEmptyStateOffersDemo},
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
