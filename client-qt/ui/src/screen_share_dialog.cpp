// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "screen_share_dialog.hpp"

#include "icons.hpp"
#include "screen_capture.hpp"
#include "settings_common.hpp"
#include "video_tile.hpp"
#include "voice_store.hpp"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QSpinBox>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWindowCapture>

#include <algorithm>
#include <array>
#include <utility>

namespace binguschat::ui {

namespace {

    // A height of 0 sends the screen at its own size.
    constexpr std::array<std::uint32_t, 4> HEIGHTS { 720, 1080, 1440, 0 };
    constexpr std::array<std::uint32_t, 3> RATES { 15, 30, 60 };
    constexpr int DEFAULT_HEIGHT = 1;
    constexpr int DEFAULT_RATE = 1;
    constexpr int CLEARER = 0;
    constexpr int SMOOTHER = 1;

    constexpr std::array<std::uint32_t, 5> AUDIO_RATES { 64, 96, 128, 192, 256 };
    constexpr int DEFAULT_AUDIO_RATE = 2;
    constexpr int APPS_HEIGHT = 120;

    // Which entry of the application list an item is.
    constexpr int KEY_ROLE = Qt::UserRole;
    const QString ALL_KEY = QStringLiteral("*");

    QIcon app_icon(const QString& name)
    {
        QIcon icon = name.isEmpty() ? QIcon { } : QIcon::fromTheme(name.toLower());
        return icon.isNull() ? QIcon::fromTheme(QStringLiteral("application-x-executable")) : icon;
    }

    QPointer<ScreenShareDialog> open_dialog;

} // namespace

void ScreenShareDialog::toggle(VoiceStore& voice, QWidget* parent)
{
    if (voice.screen() != core::LocalVideoState::OFF) {
        voice.stop_screen();
        return;
    }

    if (open_dialog != nullptr) {
        open_dialog->raise();
        open_dialog->activateWindow();
        return;
    }

    open_dialog = new ScreenShareDialog { voice, parent };
}

ScreenShareDialog::ScreenShareDialog(VoiceStore& voice, QWidget* parent)
    : QDialog { parent }
    , voice_ { voice }
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Share Your Screen"));

    // Without the system's picker, the screens and windows to choose from.
    if (!ScreenCapture::system_picker()) {
        source_ = new QComboBox { this };
        source_->setObjectName("screen_source");

        for (QScreen* screen : QGuiApplication::screens()) {
            source_->addItem(tr("Screen: %1 (%2×%3)").arg(screen->name()).arg(screen->size().width()).arg(screen->size().height()));
            sources_.emplace_back(QPointer<QScreen> { screen });
        }

        for (const QCapturableWindow& window : QWindowCapture::capturableWindows()) {
            source_->addItem(tr("Window: %1").arg(window.description()));
            sources_.emplace_back(window);
        }
    }

    preview_ = new VideoTile { this };
    preview_->setMinimumSize(480, 270);
    preview_->set_background(Qt::black);

    resolution_ = new QComboBox { this };
    resolution_->setObjectName("screen_resolution");
    resolution_->addItems({ tr("720p"), tr("1080p"), tr("1440p"), tr("Source") });
    resolution_->setCurrentIndex(DEFAULT_HEIGHT);

    fps_ = new QComboBox { this };
    fps_->setObjectName("screen_fps");
    fps_->addItems({ tr("15 fps"), tr("30 fps"), tr("60 fps") });
    fps_->setCurrentIndex(DEFAULT_RATE);

    auto* clearer = new QRadioButton { tr("Clearer text"), this };
    clearer->setToolTip(tr("Keeps text sharp, sending fewer frames when the connection cannot keep up."));
    auto* smoother = new QRadioButton { tr("Smoother motion"), this };
    smoother->setToolTip(tr("Keeps motion fluid, sending a softer picture when the connection cannot keep up."));

    quality_ = new QButtonGroup { this };
    quality_->addButton(clearer, CLEARER);
    quality_->addButton(smoother, SMOOTHER);
    clearer->setChecked(true);

    auto* qualities = new QHBoxLayout;
    qualities->addWidget(clearer);
    qualities->addWidget(smoother);
    qualities->addStretch();

    audio_ = new QCheckBox { tr("Share application audio"), this };
    audio_->setObjectName("screen_audio");

    apps_ = new QListWidget { this };
    apps_->setObjectName("screen_audio_apps");
    apps_->setFixedHeight(APPS_HEIGHT);
    apps_->setSelectionMode(QAbstractItemView::NoSelection);
    apps_->setToolTip(tr("Never the sound of this app, so the call is not heard twice."));

#ifdef Q_OS_LINUX
    audio_->setChecked(true);
#else
    audio_->setEnabled(false);
    audio_->setToolTip(tr("Not available on this system yet."));
    apps_->hide();
#endif

    auto* fields = new QFormLayout;

    if (source_ != nullptr) {
        fields->addRow(tr("&Share:"), source_);
    }

    fields->addRow(tr("&Resolution:"), resolution_);
    fields->addRow(tr("&Frame rate:"), fps_);
    fields->addRow(tr("Quality:"), qualities);
    fields->addRow(QString { }, audio_);
    fields->addRow(QString { }, apps_);

    // The bitrate, which follows the resolution and frame rate unless the user sets one.
    auto* advanced_toggle = new QToolButton { this };
    advanced_toggle->setText(tr("Advanced"));
    advanced_toggle->setCheckable(true);
    advanced_toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    advanced_toggle->setArrowType(Qt::RightArrow);

    auto* advanced = new QWidget { this };
    advanced->hide();

    automatic_ = new QCheckBox { tr("Automatic"), advanced };
    automatic_->setChecked(true);

    kbps_ = new QSpinBox { advanced };
    kbps_->setObjectName("screen_kbps");
    kbps_->setRange(500, 50000);
    kbps_->setSingleStep(500);
    kbps_->setSuffix(tr(" kbps"));
    kbps_->setEnabled(false);

    auto* bitrate = new QHBoxLayout;
    bitrate->addWidget(kbps_);
    bitrate->addWidget(automatic_);
    bitrate->addStretch();

    audio_kbps_ = new QComboBox { advanced };
    audio_kbps_->setObjectName("screen_audio_kbps");

    for (std::uint32_t rate : AUDIO_RATES) {
        audio_kbps_->addItem(tr("%1 kbps").arg(rate));
    }

    audio_kbps_->setCurrentIndex(DEFAULT_AUDIO_RATE);

    auto* advanced_fields = new QFormLayout { advanced };
    advanced_fields->setContentsMargins(0, 0, 0, 0);
    advanced_fields->addRow(tr("&Bitrate:"), bitrate);
    advanced_fields->addRow(tr("&Audio bitrate:"), audio_kbps_);

    buttons_ = new QDialogButtonBox { QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this };
    buttons_->button(QDialogButtonBox::Ok)->setText(tr("Go Live"));
    buttons_->button(QDialogButtonBox::Ok)->setObjectName("go_live");
    buttons_->button(QDialogButtonBox::Ok)->setEnabled(false);

    auto* layout = new QVBoxLayout { this };
    layout->addWidget(preview_, 1);
    layout->addLayout(fields);
    layout->addWidget(advanced_toggle, 0, Qt::AlignLeft);
    layout->addWidget(advanced);
    layout->addWidget(buttons_);

    connect(advanced_toggle, &QToolButton::toggled, this, [this, advanced, advanced_toggle](bool shown) {
        advanced->setVisible(shown);
        advanced_toggle->setArrowType(shown ? Qt::DownArrow : Qt::RightArrow);
        adjustSize();
    });

    connect(automatic_, &QCheckBox::toggled, this, &ScreenShareDialog::update_choices);
    connect(audio_, &QCheckBox::toggled, this, &ScreenShareDialog::update_choices);
    connect(apps_, &QListWidget::itemChanged, this, &ScreenShareDialog::app_toggled);
    connect(&voice_, &VoiceStore::shareable_apps_changed, this, &ScreenShareDialog::show_apps);
    connect(resolution_, &QComboBox::currentIndexChanged, this, &ScreenShareDialog::update_choices);
    connect(fps_, &QComboBox::currentIndexChanged, this, &ScreenShareDialog::update_choices);
    connect(buttons_, &QDialogButtonBox::accepted, this, &ScreenShareDialog::go_live);
    connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);

    if (source_ != nullptr) {
        connect(source_, &QComboBox::currentIndexChanged, this, &ScreenShareDialog::start_source);
    }

    ScreenCapture& capture = voice_.screen_capture();

    connect(&capture, &VideoCapture::frame_changed, this, [this, &capture] {
        QVideoFrame frame = capture.frame();

        if (!frame.isValid()) {
            return;
        }

        preview_->show_frame(frame);

        if (frame.size() != frame_size_) {
            frame_size_ = frame.size();
            update_choices();
        }

        buttons_->button(QDialogButtonBox::Ok)->setEnabled(true);

        // With the system's picker, the dialog waits for the first frame of what was picked.
        if (!isVisible()) {
            show();
        }
    });

    // Capture that could not start or ended closes the dialog; the voice store tells why.
    connect(&capture, &VideoCapture::failed, this, [this] { reject(); });

    connect(&voice_, &VoiceStore::call_changed, this, [this] {
        if (!voice_.in_call()) {
            reject();
        }
    });

    show_apps({ });
    update_choices();
    start_source();

#ifdef Q_OS_LINUX
    voice_.watch_shareable_apps(true);
#endif

    if (source_ != nullptr) {
        show();
    }
}

ScreenShareDialog::~ScreenShareDialog()
{
#ifdef Q_OS_LINUX
    voice_.watch_shareable_apps(false);
#endif
}

void ScreenShareDialog::done(int result)
{
    if (!live_) {
        voice_.stop_screen();
    }

    QDialog::done(result);
}

void ScreenShareDialog::start_source()
{
    ScreenCapture::Source source;

    if (source_ != nullptr && source_->currentIndex() >= 0 && std::cmp_less(source_->currentIndex(), sources_.size())) {
        source = sources_[static_cast<std::size_t>(source_->currentIndex())];
    }

    buttons_->button(QDialogButtonBox::Ok)->setEnabled(false);
    voice_.screen_capture().start(source);
}

void ScreenShareDialog::update_choices()
{
    if (frame_size_.isValid()) {
        resolution_->setItemText(static_cast<int>(HEIGHTS.size()) - 1, tr("Source (%1×%2)").arg(frame_size_.width()).arg(frame_size_.height()));
    }

    kbps_->setEnabled(!automatic_->isChecked());
    apps_->setEnabled(audio_->isChecked());
    audio_kbps_->setEnabled(audio_->isChecked());

    if (automatic_->isChecked()) {
        kbps_->setValue(static_cast<int>(automatic_kbps()));
    }
}

// Every application at the top, then those playing and those chosen, by name. With every application
// chosen, the others are greyed out.
void ScreenShareDialog::show_apps(const QList<ShareableAppInfo>& apps)
{
    playing_ = apps;

    QList<ShareableAppInfo> listed = apps;

    for (const ShareableAppInfo& app : std::as_const(chosen_info_)) {
        if (std::ranges::none_of(listed, [&](const ShareableAppInfo& other) { return other.key == app.key; })) {
            listed.push_back(app);
        }
    }

    std::ranges::sort(listed, [](const ShareableAppInfo& a, const ShareableAppInfo& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });

    QSignalBlocker blocker { apps_ };
    apps_->clear();

    QIcon speaker = feather_icon(QStringLiteral("volume-2"), style()->pixelMetric(QStyle::PM_SmallIconSize), apps_->palette().color(QPalette::Text), devicePixelRatioF());
    auto* all = new QListWidgetItem { speaker, tr("All applications"), apps_ };
    all->setData(KEY_ROLE, ALL_KEY);
    all->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
    all->setCheckState(all_apps_ ? Qt::Checked : Qt::Unchecked);

    for (const ShareableAppInfo& app : listed) {
        auto* item = new QListWidgetItem { app_icon(app.icon), app.name, apps_ };
        item->setData(KEY_ROLE, app.key);
        item->setFlags(all_apps_ ? Qt::ItemIsUserCheckable : Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        item->setCheckState(all_apps_ || chosen_.contains(app.key) ? Qt::Checked : Qt::Unchecked);

        if (std::ranges::none_of(playing_, [&](const ShareableAppInfo& other) { return other.key == app.key; })) {
            item->setToolTip(tr("Not playing anything right now."));
        }
    }

    if (listed.isEmpty()) {
        auto* hint = new QListWidgetItem { tr("No other application is playing sound."), apps_ };
        hint->setFlags(Qt::NoItemFlags);
    }
}

void ScreenShareDialog::app_toggled(QListWidgetItem* item)
{
    QString key = item->data(KEY_ROLE).toString();
    bool checked = item->checkState() == Qt::Checked;

    if (key == ALL_KEY) {
        all_apps_ = checked;
    } else if (checked) {
        chosen_.insert(key);

        auto playing = std::ranges::find(playing_, key, &ShareableAppInfo::key);

        if (playing != playing_.end()) {
            chosen_info_.insert(key, *playing);
        }
    } else {
        chosen_.remove(key);
        chosen_info_.remove(key);
    }

    // Rebuilt later: the list is in the middle of telling about this item.
    QMetaObject::invokeMethod(this, [this] { show_apps(playing_); }, Qt::QueuedConnection);
}

void ScreenShareDialog::go_live()
{
    VoiceStore::ScreenOptions options {
        .max_height = max_height(),
        .fps = fps(),
        .kbps = automatic_->isChecked() ? automatic_kbps() : static_cast<std::uint32_t>(kbps_->value()),
        .motion = quality_->checkedId() == SMOOTHER,
        .audio = audio_->isChecked() && (all_apps_ || !chosen_.isEmpty()),
        .all_apps = all_apps_,
        .apps = QStringList { chosen_.begin(), chosen_.end() },
        .audio_kbps = AUDIO_RATES.at(static_cast<std::size_t>(std::max(0, audio_kbps_->currentIndex()))),
    };

    live_ = true;
    voice_.go_live(options);
    accept();
}

std::uint32_t ScreenShareDialog::max_height() const
{
    return HEIGHTS.at(static_cast<std::size_t>(std::max(0, resolution_->currentIndex())));
}

std::uint32_t ScreenShareDialog::fps() const
{
    return RATES.at(static_cast<std::size_t>(std::max(0, fps_->currentIndex())));
}

std::uint32_t ScreenShareDialog::sent_height() const
{
    auto source = static_cast<std::uint32_t>(frame_size_.isValid() ? frame_size_.height() : 1080);
    std::uint32_t cap = max_height();

    return cap == 0 ? source : std::min(cap, source);
}

std::uint32_t ScreenShareDialog::automatic_kbps() const
{
    return core::automatic_screen_kbps(sent_height(), fps());
}

} // namespace binguschat::ui
