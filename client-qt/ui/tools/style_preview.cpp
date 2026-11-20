// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// A throwaway gallery of common widgets under the application style, for eyeballing themes.

#include "style.hpp"

#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QSpinBox>
#include <QStatusBar>
#include <QTabWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <array>
#include <utility>

namespace {

using binguschat::ui::ThemeMode;

constexpr std::array THEME_CHOICES {
    std::pair { ThemeMode::SYSTEM, "System" },
    std::pair { ThemeMode::LIGHT, "Light" },
    std::pair { ThemeMode::DARK, "Dark" },
};

QGroupBox* make_buttons()
{
    auto* group = new QGroupBox { QStringLiteral("Buttons") };
    auto* layout = new QHBoxLayout { group };

    auto* primary = new QPushButton { QStringLiteral("Send") };
    primary->setDefault(true);
    layout->addWidget(primary);

    layout->addWidget(new QPushButton { QStringLiteral("Cancel") });

    auto* toggle = new QPushButton { QStringLiteral("Toggle") };
    toggle->setCheckable(true);
    layout->addWidget(toggle);

    auto* more = new QToolButton;
    more->setText(QStringLiteral("More"));
    more->setPopupMode(QToolButton::InstantPopup);

    auto* menu = new QMenu { more };
    menu->addAction(QStringLiteral("Mark as read"));
    menu->addAction(QStringLiteral("Mute channel"));
    menu->addSeparator();
    menu->addAction(QStringLiteral("Leave guild"));
    more->setMenu(menu);
    layout->addWidget(more);

    layout->addStretch();
    return group;
}

QGroupBox* make_choices()
{
    auto* group = new QGroupBox { QStringLiteral("Choices") };
    auto* layout = new QVBoxLayout { group };

    auto* notify = new QCheckBox { QStringLiteral("Desktop notifications") };
    notify->setChecked(true);
    layout->addWidget(notify);

    auto* partial = new QCheckBox { QStringLiteral("Some channels muted") };
    partial->setTristate(true);
    partial->setCheckState(Qt::PartiallyChecked);
    layout->addWidget(partial);

    auto* online = new QRadioButton { QStringLiteral("Online") };
    online->setChecked(true);
    layout->addWidget(online);
    layout->addWidget(new QRadioButton { QStringLiteral("Do not disturb") });

    auto* compact = new QCheckBox { QStringLiteral("Compact mode") };
    compact->setEnabled(false);
    layout->addWidget(compact);

    layout->addStretch();
    return group;
}

QGroupBox* make_inputs()
{
    auto* group = new QGroupBox { QStringLiteral("Inputs") };
    auto* layout = new QFormLayout { group };

    auto* name = new QLineEdit;
    name->setPlaceholderText(QStringLiteral("Display name"));
    name->setClearButtonEnabled(true);
    layout->addRow(QStringLiteral("Name"), name);

    auto* password = new QLineEdit { QStringLiteral("hunter2") };
    password->setEchoMode(QLineEdit::Password);
    layout->addRow(QStringLiteral("Password"), password);

    auto* status = new QComboBox;
    status->addItems({ QStringLiteral("Online"), QStringLiteral("Idle"), QStringLiteral("Invisible") });
    layout->addRow(QStringLiteral("Status"), status);

    auto* limit = new QSpinBox;
    limit->setRange(0, 500);
    limit->setValue(50);
    limit->setSuffix(QStringLiteral(" messages"));
    layout->addRow(QStringLiteral("History"), limit);

    layout->addRow(QStringLiteral("Since"), new QDateEdit { QDate::currentDate() });

    auto* volume = new QSlider { Qt::Horizontal };
    volume->setRange(0, 100);
    volume->setValue(70);
    layout->addRow(QStringLiteral("Volume"), volume);

    auto* progress = new QProgressBar;
    progress->setRange(0, 100);
    progress->setValue(volume->value());
    QObject::connect(volume, &QSlider::valueChanged, progress, &QProgressBar::setValue);
    layout->addRow(QStringLiteral("Upload"), progress);

    return group;
}

QTabWidget* make_tabs()
{
    auto* tabs = new QTabWidget;

    auto* channels = new QListWidget;

    for (const auto* channel : { "general", "random", "announcements", "voice-chat", "off-topic" }) {
        channels->addItem(QStringLiteral("# %1").arg(QLatin1StringView { channel }));
    }

    channels->setCurrentRow(0);
    tabs->addTab(channels, QStringLiteral("Channels"));

    auto* members = new QTreeWidget;
    members->setHeaderLabels({ QStringLiteral("Member"), QStringLiteral("Role") });

    for (const auto& [role, people] : { std::pair { "Admins", "lem" }, std::pair { "Members", "bingus" } }) {
        auto* group = new QTreeWidgetItem { members, { QString::fromLatin1(role) } };
        new QTreeWidgetItem { group, { QString::fromLatin1(people), QString::fromLatin1(role) } };
        group->setExpanded(true);
    }

    tabs->addTab(members, QStringLiteral("Members"));

    auto* draft = new QPlainTextEdit;
    draft->setPlaceholderText(QStringLiteral("Message #general"));
    tabs->addTab(draft, QStringLiteral("Draft"));

    return tabs;
}

QComboBox* make_theme_picker()
{
    auto* picker = new QComboBox;

    for (const auto& [mode, label] : THEME_CHOICES) {
        picker->addItem(QString::fromLatin1(label), static_cast<int>(mode));
    }

    QObject::connect(picker, &QComboBox::currentIndexChanged, picker, [picker] {
        binguschat::ui::set_theme_mode(static_cast<ThemeMode>(picker->currentData().toInt()));
    });

    return picker;
}

void add_menus(QMainWindow& window, QComboBox& picker)
{
    auto* file = window.menuBar()->addMenu(QStringLiteral("&File"));
    file->addAction(QStringLiteral("&Quit"), QKeySequence::Quit, &window, &QMainWindow::close);

    // The View menu and the picker stay in sync by both going through the picker.
    auto* view = window.menuBar()->addMenu(QStringLiteral("&View"));
    auto* group = new QActionGroup { view };

    for (int index = 0; const auto& [mode, label] : THEME_CHOICES) {
        auto* action = view->addAction(QStringLiteral("%1 theme").arg(QLatin1StringView { label }));
        action->setCheckable(true);
        action->setChecked(index == 0);
        group->addAction(action);

        QObject::connect(action, &QAction::triggered, &picker, [&picker, index] { picker.setCurrentIndex(index); });
        QObject::connect(&picker, &QComboBox::currentIndexChanged, action,
            [action, index](int current) { action->setChecked(current == index); });

        ++index;
    }
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication application { argc, argv };
    QApplication::setApplicationName("Binguschat Style Preview");

    binguschat::ui::install_style(application);

    QMainWindow window;
    window.setWindowTitle(QStringLiteral("Banana"));

    auto* central = new QWidget;
    auto* layout = new QVBoxLayout { central };

    // Top bar: theme picker, and a switch to see every control's disabled state.
    auto* top = new QHBoxLayout;
    auto* picker = make_theme_picker();
    top->addWidget(new QLabel { QStringLiteral("Theme") });
    top->addWidget(picker);
    top->addStretch();

    auto* enabled = new QCheckBox { QStringLiteral("Enabled") };
    enabled->setChecked(true);
    top->addWidget(enabled);
    layout->addLayout(top);

    auto* controls = new QWidget;
    auto* grid = new QHBoxLayout { controls };
    grid->setContentsMargins(0, 0, 0, 0);

    auto* left = new QVBoxLayout;
    left->addWidget(make_buttons());
    left->addWidget(make_choices());
    grid->addLayout(left, 1);

    auto* right = new QVBoxLayout;
    right->addWidget(make_inputs());
    right->addWidget(make_tabs(), 1);
    grid->addLayout(right, 1);

    layout->addWidget(controls, 1);

    QObject::connect(enabled, &QAbstractButton::toggled, controls, &QWidget::setEnabled);

    window.setCentralWidget(central);
    add_menus(window, *picker);
    window.statusBar()->showMessage(QStringLiteral("Sample status bar"));

    window.resize(820, 560);
    window.show();

    return QApplication::exec();
}
