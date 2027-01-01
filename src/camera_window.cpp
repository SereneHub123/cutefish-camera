// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#include "camera_window.h"

#include "camera_page.h"
#include "headerbar.h"
#include "settings_dialog.h"
#include "style.h"

#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/process.h"
#include "ui/about_dialog.h"
#include "ui/application.h"
#include "ui/keys.h"
#include "ui/menu.h"
#include "ui/painter.h"
#include "ui/segmented_control.h"
#include "ui/theme.h"
#include "ui/toast.h"
#include "ui/window.h"
#include "ui/window_header.h"

#include <algorithm>
#include <chrono>

using namespace cutefish::ui;
using cutefish::i18n::tr;

namespace cameraapp {

// The pages, each over the whole window, and the header over their tops.
class CameraRoot : public View
{
public:
    CameraRoot()
        : header(addChild<WindowHeader>(style::headerHeight))
    {
        bar = header->setContent<HeaderBar>();
        header->setContentUnderButtons(true);
    }

    void setPage(std::unique_ptr<Page> page)
    {
        page->setHeaderHeight(style::headerHeight);
        content = page.get();
        addChild(std::move(page));
        // The header stays on top.
        std::unique_ptr<View> top = takeChild(header);
        addChild(std::move(top));
    }

    WindowHeader* header;
    HeaderBar* bar;
    Page* content = nullptr;

protected:
    void layout() override
    {
        const RectF bounds = localRect();
        if (content)
            content->setGeometry(bounds);
        header->setGeometry({0, 0, bounds.width, style::headerHeight});
    }

    void paint(Painter& painter) override
    {
        painter.fillRect(localRect(), style::page());
    }
};

CameraWindow::CameraWindow()
    : CameraWindow(Options{})
{
}

CameraWindow::CameraWindow(Options options)
    : m_window(std::make_unique<Window>())
{
    m_window->setTitle(tr("Camera"));
    m_window->setMinimumSize({style::windowMinimumWidth, style::windowMinimumHeight});
    m_window->resize({style::windowWidth, style::windowHeight});
    if (options.restoresSize)
        m_window->setRestoresSize("Main");

    m_context = std::make_unique<PageContext>(*m_window, std::move(options.paths));
    if (options.demo)
        m_context->setSelectedCamera("demo");
    m_context->openPath = [this](const std::string& path) { openPath(path); };
    m_context->openSettings = [this] { openSettings(); };
    m_context->openAbout = [this] { openAbout(); };

    auto root = std::make_unique<CameraRoot>();
    m_root = root.get();
    m_bar = root->bar;
    auto page = std::make_unique<CameraPage>(*m_context);
    m_page = page.get();
    root->setPage(std::move(page));
    m_window->setContentView(std::move(root));

    m_toast = std::make_unique<Toast>(m_window.get());
    m_context->showToast = [this](const std::string& message, const std::string& action, std::function<void()> callback) {
        if (m_toast)
            m_toast->show(message, Toast::Short, action, std::move(callback));
    };
    m_context->onActionsChanged = [this](Page&) { updateHeader(); };

    m_bar->modeSwitch()->setItems({tr("Photo"), tr("Video")});
    m_bar->modeSwitch()->setCurrentIndex(0, false);
    m_bar->modeSwitch()->onCurrentChanged = [this](int index) {
        if (m_page)
            m_page->setVideoMode(index == 1);
    };

    // The camera runs only while this window has focus: switching to another
    // app or minimizing releases the device and stops all preview work.
    m_window->onActiveChanged = [this] {
        if (!m_window || !m_bar || !m_page)
            return;
        m_bar->updateActive();
        if (m_window->isActive())
            m_page->activated();
        else
            m_page->deactivated();
    };

    m_page->activated();
    updateHeader();
    installShortcuts();
    buildMainMenu();
    m_languageChanged = Application::instance()->languageChanged.connect([this] { retranslate(); });
}

CameraWindow::~CameraWindow()
{
    if (m_context)
        m_context->onActionsChanged = nullptr;
    if (m_window) {
        m_window->setMainMenu(nullptr);
        m_window->setContentView(nullptr);
    }
    m_settingsDialog.reset();
    m_about.reset();
    m_mainMenu.reset();
    m_toast.reset();
    m_root = nullptr;
    m_bar = nullptr;
    m_page = nullptr;
    m_context.reset();
}

void CameraWindow::show()
{
    m_window->show();
}

void CameraWindow::activate(const std::string& token)
{
    m_window->activate(token);
}

void CameraWindow::updateHeader()
{
    if (!m_bar || !m_page)
        return;
    m_bar->setModesEnabled(!m_page->isBusy());
    m_bar->modeSwitch()->setCurrentIndex(m_page->isVideoMode() ? 1 : 0, false);

    std::vector<HeaderAction> actions = m_page->headerActions();
    std::string signature;
    for (const HeaderAction& action : actions) {
        signature += action.id;
        signature += action.enabled ? ":1:" : ":0:";
        signature += action.text;
        signature += action.glyph;
        signature += action.prominent ? ":p|" : ":n|";
    }
    if (signature == m_actionsSignature)
        return;
    m_actionsSignature = std::move(signature);
    m_bar->setActions(std::move(actions), false);
}

void CameraWindow::openSettings()
{
    if (m_settingsDialog) {
        m_settingsDialog->show();
        return;
    }
    m_settingsDialog = std::make_unique<SettingsDialog>(m_window.get(), *m_context);
    m_settingsDialog->onClosed = [this] {
        std::shared_ptr<SettingsDialog> doomed(std::move(m_settingsDialog));
        Application::instance()->loop().post([doomed] {});
    };
    m_settingsDialog->show();
}

void CameraWindow::openAbout()
{
    if (!m_about) {
        m_about = std::make_unique<AboutDialog>(m_window.get());
        m_about->setName(tr("Camera"));
        m_about->setDescription(tr("Take photos and record videos."));
        m_about->setIconSource("cutefish-camera");
    }
    m_about->show();
}

void CameraWindow::openPath(const std::string& path)
{
    if (!path.empty())
        cutefish::base::Process::startDetached("xdg-open", {path});
}

void CameraWindow::installShortcuts()
{
    Window& window = *m_window;
    window.addShortcut(NoModifier, key::Space, [this] {
        if (m_page && m_page->isVisible())
            m_page->triggerShutter();
    });
    window.addShortcut(NoModifier, key::Escape, [this] {
        if (m_page)
            m_page->cancelOrStop();
    });
    window.addShortcut(NoModifier, key::letter('m'), [this] {
        if (m_page)
            m_page->toggleMirror();
    });
    window.addShortcut(NoModifier, key::letter('g'), [this] {
        if (m_page)
            m_page->toggleGrid();
    });
    window.addShortcut(NoModifier, key::letter('t'), [this] {
        if (m_page)
            m_page->cycleTimer();
    });
    window.addShortcut(NoModifier, key::letter('c'), [this] {
        if (m_page)
            m_page->switchCamera();
    });
    window.addShortcut(ControlModifier, uint32_t('1'), [this] {
        if (m_bar)
            m_bar->modeSwitch()->setCurrentIndex(0, true);
    });
    window.addShortcut(ControlModifier, uint32_t('2'), [this] {
        if (m_bar)
            m_bar->modeSwitch()->setCurrentIndex(1, true);
    });
    window.addShortcut(ControlModifier, uint32_t(','), [this] { openSettings(); });
    window.addShortcut(ControlModifier, key::letter('w'), [] { Application::instance()->quit(); });
    window.addShortcut(ControlModifier, key::letter('q'), [] { Application::instance()->quit(); });
}

void CameraWindow::buildMainMenu()
{
    m_window->setMainMenu(nullptr);
    m_mainMenu = std::make_unique<Menu>();
    const uint32_t ctrl = ControlModifier;

    Menu* application = m_mainMenu->addSubmenu(tr("Camera"));
    application->setRole(MenuRole::Application);
    application->addItem(tr("About Camera"), [this] { openAbout(); });
    application->addSeparator();
    application->addItem(tr("Hide Camera"), [this] { m_window->hideApplication(); });
    application->addSeparator();
    const size_t quit = application->addItem(tr("Quit Camera"), [] { Application::instance()->quit(); });
    application->setItemKeyEquivalent(quit, "q", ctrl);

    Menu* capture = m_mainMenu->addSubmenu(tr("Capture"));
    capture->onAboutToShow = [this, capture, ctrl] {
        capture->clear();
        const bool video = m_page && m_page->isVideoMode();
        const bool recording = m_page && m_page->isRecording();
        const bool busy = m_page && m_page->isBusy();
        const bool counting = m_page && m_page->isCountingDown();

        std::string shutterText = tr("Open Camera");
        if (recording)
            shutterText = tr("Stop Recording");
        else if (video)
            shutterText = tr("Start Recording");
        else if (m_page && m_page->isConnected())
            shutterText = tr("Take Photo");
        size_t row = capture->addItem(shutterText, [this] {
            if (m_page)
                m_page->triggerShutter();
        });
        capture->setItemKeyEquivalent(row, "Space", NoModifier);
        capture->addSeparator();

        row = capture->addItem(tr("Photo Mode"), [this] {
            if (m_bar)
                m_bar->modeSwitch()->setCurrentIndex(0, true);
        });
        capture->setItemKeyEquivalent(row, "1", ctrl);
        capture->setItemChecked(row, !video);
        row = capture->addItem(tr("Video Mode"), [this] {
            if (m_bar)
                m_bar->modeSwitch()->setCurrentIndex(1, true);
        });
        capture->setItemKeyEquivalent(row, "2", ctrl);
        capture->setItemChecked(row, video);
        capture->addSeparator();

        row = capture->addItem(tr("Mirror Preview"), [this] {
            if (m_page)
                m_page->toggleMirror();
        });
        capture->setItemKeyEquivalent(row, "m", NoModifier);
        capture->setItemChecked(row, m_page && m_page->isConnected() && context().mirrorPreview());
        row = capture->addItem(tr("Grid Lines"), [this] {
            if (m_page)
                m_page->toggleGrid();
        });
        capture->setItemKeyEquivalent(row, "g", NoModifier);
        capture->setItemChecked(row, m_page && m_page->isConnected() && context().gridEnabled());
        const int seconds = context().timerSeconds();
        std::string timerText = tr("Timer");
        if (seconds > 0)
            timerText += " (" + std::to_string(seconds) + tr(" s") + ")";
        row = capture->addItem(timerText, [this] {
            if (m_page)
                m_page->cycleTimer();
        });
        capture->setItemKeyEquivalent(row, "t", NoModifier);
        capture->setItemChecked(row, seconds > 0);
        capture->addSeparator();

        row = capture->addItem(tr("Switch Camera"), [this] {
            if (m_page)
                m_page->switchCamera();
        });
        capture->setItemKeyEquivalent(row, "c", NoModifier);
        capture->setItemEnabled(row, context().cameras().size() + 1 > 1 && !busy);
        row = capture->addItem(tr("Camera Settings…"), [this] { openSettings(); });
        capture->setItemKeyEquivalent(row, ",", ctrl);
        capture->setItemEnabled(row, !(recording || counting));
    };

    Menu* windowMenu = m_mainMenu->addSubmenu(tr("Window"));
    windowMenu->setRole(MenuRole::Windows);
    windowMenu->addItem(tr("Minimize"), [this] { m_window->minimize(); });
    windowMenu->addItem(tr("Zoom"), [this] { m_window->setMaximized(!m_window->states().maximized); });

    m_window->setMainMenu(m_mainMenu.get());
}

void CameraWindow::retranslate()
{
    if (!m_window || !m_bar)
        return;
    m_window->setTitle(tr("Camera"));
    m_bar->modeSwitch()->setItems({tr("Photo"), tr("Video")});
    m_bar->modeSwitch()->setCurrentIndex(m_page && m_page->isVideoMode() ? 1 : 0, false);
    m_actionsSignature.clear();
    updateHeader();
    m_about.reset();
    buildMainMenu();
}

} // namespace cameraapp
