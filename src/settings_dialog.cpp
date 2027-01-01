// SPDX-FileCopyrightText: 2027 SereneHub123
// SPDX-License-Identifier: BSD-3-Clause

#include "settings_dialog.h"
#include "context.h"
#include "style.h"

#include "base/event_loop.h"
#include "base/i18n.h"
#include "ui/combo_box.h"
#include "ui/dialog_window.h"
#include "ui/file_chooser.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/slider.h"
#include "ui/window.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <vector>

using namespace cutefish::ui;
using cutefish::i18n::tr;

namespace cameraapp {

class SettingsContent : public View
{
public:
    explicit SettingsContent(PageContext& context)
        : m_context(context)
    {
        setName("settings:content");

        m_cameraLabel = section(addChild<Label>(tr("Camera")));
        m_camera = addChild<ComboBox>();
        m_camera->setName("settings:camera");
        m_choices = context.cameras();
        m_choices.push_back({"demo", "Demo camera", "synthetic", true});
        std::vector<std::string> names;
        for (const CameraInfo& camera : m_choices)
            names.push_back(camera.path == "demo" ? std::string(tr("Demo camera")) : defaultCameraName(camera));
        m_camera->setItems(names);
        const CameraInfo current = context.cameraToOpen();
        for (size_t i = 0; i < m_choices.size(); ++i) {
            if (m_choices[i].path == current.path) {
                m_camera->setCurrentIndex(int(i));
                break;
            }
        }
        m_camera->onActivated = [this](int index) {
            if (index < 0 || size_t(index) >= m_choices.size())
                return;
            m_context.setSelectedCamera(m_choices[size_t(index)].path);
            m_context.settingsChanged.emit();
        };

        m_saveLabel = section(addChild<Label>(tr("Save to")));
        m_savePath = addChild<Label>();
        m_savePath->setFontSize(style::points(10));
        m_savePath->setElide(Label::Elide::Middle);
        m_savePath->setColor(style::secondaryRecipe());
        m_change = addChild<DialogButton>(tr("Change…"));
        m_change->setName("settings:change-folder");
        m_change->onClicked = [this] {
            if (onChooseFolder)
                onChooseFolder();
        };
        m_openFolder = addChild<DialogButton>(tr("Open Folder"));
        m_openFolder->setName("settings:open-folder");
        m_openFolder->onClicked = [this] {
            if (onOpenFolder)
                onOpenFolder();
        };

        m_qualityLabel = section(addChild<Label>(tr("Photo quality")));
        m_qualityValue = addChild<Label>();
        m_qualityValue->setFontSize(style::points(10));
        m_qualityValue->setWeight(600);
        m_qualityValue->setTextAlignment(Label::TextAlignment::Right);
        m_qualityValue->setColor(style::accentRecipe());
        m_quality = addChild<Slider>();
        m_quality->setName("settings:quality");
        m_quality->setRange(60, 100);
        m_quality->setStepSize(5);
        m_quality->setStepped(false);
        m_quality->setValue(context.photoQuality());
        m_quality->setValueToolTip([](double value) { return std::to_string(int(std::lround(value))) + "%"; });
        m_quality->onMoved = [this](double value) {
            const int quality = std::clamp(int(std::lround(value / 5.0)) * 5, 60, 100);
            m_context.setPhotoQuality(quality);
        };

        m_done = addChild<DialogButton>(tr("Done"), true);
        m_done->setName("settings:done");
        m_done->onClicked = [this] {
            if (onDone)
                onDone();
        };

        refreshValues();
    }

    void refreshValues()
    {
        const std::string folder = m_context.cameraFolder();
        m_savePath->setText(folder);
        m_savePath->setToolTip(folder);
        const int quality = m_context.photoQuality();
        m_quality->setValue(quality);
        m_qualityValue->setText(std::to_string(quality) + "%");
        requestLayout();
    }

    std::function<void()> onChooseFolder;
    std::function<void()> onOpenFolder;
    std::function<void()> onDone;

    SizeF sizeHint() const override { return {400, contentHeight()}; }
    double heightForWidth(double) const override { return contentHeight(); }

protected:
    void layout() override
    {
        const double w = geometry().width;
        const double labelHeight = 18;
        double y = 0;

        m_cameraLabel->setGeometry({0, y, w, labelHeight});
        y += labelHeight + 6;
        const double comboHeight = std::max(35.0, m_camera->sizeHint().height);
        m_camera->setGeometry({0, y, w, comboHeight});
        y += comboHeight + 20;

        m_saveLabel->setGeometry({0, y, w, labelHeight});
        y += labelHeight + 5;
        const double pathHeight = std::max(18.0, m_savePath->sizeHint().height);
        m_savePath->setGeometry({0, y, w, pathHeight});
        y += pathHeight + 8;

        const SizeF changeSize = m_change->sizeHint();
        const SizeF openSize = m_openFolder->sizeHint();
        const double buttonsHeight = std::max(changeSize.height, openSize.height);
        const double buttonsWidth = changeSize.width + 6 + openSize.width;
        double x = w - buttonsWidth;
        m_change->setGeometry({x, y, changeSize.width, buttonsHeight});
        x += changeSize.width + 6;
        m_openFolder->setGeometry({x, y, openSize.width, buttonsHeight});
        y += buttonsHeight + 20;

        const double qualityRowHeight = 20;
        const SizeF valueSize = m_qualityValue->sizeHint();
        m_qualityLabel->setGeometry({0, y, std::max(0.0, w - valueSize.width - 12), qualityRowHeight});
        m_qualityValue->setGeometry({w - valueSize.width, y, valueSize.width, qualityRowHeight});
        y += qualityRowHeight + 4;
        const double sliderHeight = m_quality->sizeHint().height;
        m_quality->setGeometry({0, y, w, sliderHeight});
        y += sliderHeight + 16;

        const SizeF doneSize = m_done->sizeHint();
        m_done->setGeometry({w - doneSize.width, y, doneSize.width, std::max(32.0, doneSize.height)});
    }

private:
    double contentHeight() const
    {
        const double labelHeight = 18;
        const double comboHeight = std::max(35.0, m_camera->sizeHint().height);
        const double pathHeight = std::max(18.0, m_savePath->sizeHint().height);
        const double buttonsHeight = std::max(m_change->sizeHint().height, m_openFolder->sizeHint().height);
        const double sliderHeight = m_quality->sizeHint().height;
        const double doneHeight = std::max(32.0, m_done->sizeHint().height);
        return labelHeight + 6 + comboHeight + 20 + labelHeight + 5 + pathHeight + 8 + buttonsHeight + 20 + 20 + 4 +
               sliderHeight + 16 + doneHeight;
    }

    static Label* section(Label* label)
    {
        label->setFontSize(style::points(10));
        label->setWeight(600);
        label->setColor(style::textRecipe());
        return label;
    }

    PageContext& m_context;
    std::vector<CameraInfo> m_choices;
    Label* m_cameraLabel = nullptr;
    ComboBox* m_camera = nullptr;
    Label* m_saveLabel = nullptr;
    Label* m_savePath = nullptr;
    DialogButton* m_change = nullptr;
    DialogButton* m_openFolder = nullptr;
    Label* m_qualityLabel = nullptr;
    Label* m_qualityValue = nullptr;
    Slider* m_quality = nullptr;
    DialogButton* m_done = nullptr;
};

SettingsDialog::SettingsDialog(Window* parent, PageContext& context)
    : m_context(context)
    , m_dialog(std::make_unique<DialogWindow>(parent, tr("Camera Settings"), 420))
{
    auto content = std::make_unique<SettingsContent>(context);
    m_content = content.get();
    m_content->onChooseFolder = [this] { chooseFolder(); };
    m_content->onOpenFolder = [this] { openFolder(); };
    m_content->onDone = [this] { close(); };
    m_dialog->setContentView(std::move(content));
    m_dialog->window()->addShortcut(NoModifier, key::Escape, [this] { close(); });
    m_dialog->onClosed = [this] {
        if (onClosed)
            onClosed();
    };
}

SettingsDialog::~SettingsDialog() = default;

void SettingsDialog::show()
{
    if (m_content)
        m_content->refreshValues();
    if (m_dialog)
        m_dialog->show();
}

void SettingsDialog::close()
{
    if (m_dialog)
        m_dialog->close();
}

void SettingsDialog::refreshFolder()
{
    if (m_content)
        m_content->refreshValues();
}

void SettingsDialog::openFolder()
{
    if (m_context.openPath)
        m_context.openPath(m_context.cameraFolder());
}

void SettingsDialog::chooseFolder()
{
    if (m_chooser || !m_dialog)
        return;
    m_chooser = std::make_unique<FileChooser>(m_dialog->window());
    m_chooser->setMode(FileChooser::Mode::OpenFolder);
    m_chooser->setTitle(tr("Choose where captures are saved"));
    m_chooser->setAcceptLabel(tr("Select"));
    m_chooser->setCurrentFolder(m_context.cameraFolder());
    m_chooser->onAccepted = [this](const std::vector<std::string>& paths, const std::string&) {
        if (!paths.empty()) {
            m_context.setCameraFolder(paths.front());
            m_context.settingsChanged.emit();
            refreshFolder();
        }
        // The portal call is over; let the chooser go on the next loop turn.
        if (auto* loop = cutefish::base::EventLoop::current()) {
            std::shared_ptr<FileChooser> doomed(std::move(m_chooser));
            loop->post([doomed] {});
        }
    };
    m_chooser->onRejected = [this] {
        if (auto* loop = cutefish::base::EventLoop::current()) {
            std::shared_ptr<FileChooser> doomed(std::move(m_chooser));
            loop->post([doomed] {});
        }
    };
    m_chooser->open();
}

} // namespace cameraapp
