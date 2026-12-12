// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "screen_share_dialog.hpp"

#include "quick.hpp"
#include "screen_capture.hpp"
#include "context_menu.hpp"
#include "style.hpp"
#include "video_item.hpp"

#include <QGuiApplication>
#include <QOperatingSystemVersion>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickView>
#include <QScreen>
#include <QUrl>
#include <QWindowCapture>
#include <QtMath>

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

    constexpr std::array<std::uint32_t, 5> AUDIO_RATES { 64, 96, 128, 192, 256 };
    constexpr int DEFAULT_AUDIO_RATE = 2;

    template <typename T, std::size_t N>
    int index_of(const std::array<T, N>& values, T value, int fallback)
    {
        auto found = std::ranges::find(values, value);

        return found == values.end() ? fallback : static_cast<int>(found - values.begin());
    }

    constexpr int MIN_KBPS = 500;
    constexpr int MAX_KBPS = 50000;

    QPointer<ScreenShareDialog> open_dialog;

} // namespace

void ScreenShareDialog::toggle(VoiceStore& voice, QWindow* parent, QObject* receiver, QPoint anchor)
{
    if (voice.screen() == core::LocalVideoState::OFF) {
        open(voice, parent, false);
        return;
    }

    auto* menu = new ContextMenu { receiver };
    QPointer<QWindow> host { parent };

    menu->add(tr("&Stop Sharing"), [&voice] { voice.stop_screen(); });
    menu->add(tr("Share Se&ttings…"), [&voice, host] { open(voice, host, true); });
    menu->popup(anchor, true);
}

void ScreenShareDialog::open(VoiceStore& voice, QWindow* parent, bool editing)
{
    if (editing && !voice.screen_options()) {
        return;
    }

    if (ScreenShareDialog* open = open_dialog.data(); open != nullptr) {
        open->view_->raise();
        open->view_->requestActivate();
        return;
    }

    open_dialog = new ScreenShareDialog { voice, parent, editing };
}

ScreenShareDialog::ScreenShareDialog(VoiceStore& voice, QWindow* parent, bool editing)
    : QObject { parent }
    , voice_ { voice }
    , view_ { new QQuickView { &quick_engine(), nullptr } }
    , resolution_ { DEFAULT_HEIGHT }
    , rate_ { DEFAULT_RATE }
    , audio_ { audio_available() }
    , audio_rate_ { DEFAULT_AUDIO_RATE }
    , editing_ { editing }
{
    // Without the system's picker, the screens and windows to choose from.
    if (!ScreenCapture::system_picker()) {
        for (QScreen* screen : QGuiApplication::screens()) {
            source_names_ << tr("Screen: %1 (%2×%3)").arg(screen->name()).arg(screen->size().width()).arg(screen->size().height());
            sources_.emplace_back(QPointer<QScreen> { screen });
        }

        for (const QCapturableWindow& window : QWindowCapture::capturableWindows()) {
            source_names_ << tr("Window: %1").arg(window.description());
            sources_.emplace_back(window);
        }
    }

    if (editing_) {
        shared_source_ = index_of_source();
        source_ = shared_source_;
        restore(*voice_.screen_options());
    } else {
        kbps_ = static_cast<int>(automatic_kbps());
    }

    view_->setTitle(editing_ ? tr("Share Settings") : tr("Share Your Screen"));
    view_->setResizeMode(QQuickView::SizeRootObjectToView);
    view_->setColor(theme_tokens().content);

    if (parent != nullptr) {
        view_->setTransientParent(parent);
    }

    view_->setInitialProperties({ { QStringLiteral("dialog"), QVariant::fromValue(this) } });
    view_->loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("ScreenShareWindow"));

    for (const QQmlError& error : view_->errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    // As large as what it shows, which grows when Advanced opens.
    if (QQuickItem* root = view_->rootObject()) {
        auto fit = [this, root] {
            QSize size { qCeil(root->implicitWidth()), qCeil(root->implicitHeight()) };
            view_->setMinimumSize(size);
            view_->setMaximumSize(size);
            view_->resize(size);
        };

        connect(root, &QQuickItem::implicitHeightChanged, this, fit, Qt::QueuedConnection);
        fit();
    }

    connect(view_, &QWindow::visibleChanged, this, [this](bool visible) {
        if (!visible) {
            close();
        }
    });

    connect(&voice_, &VoiceStore::shareable_apps_changed, this, &ScreenShareDialog::show_apps);

    ScreenCapture& capture = voice_.screen_capture();

    connect(&capture, &VideoCapture::frame_changed, this, [this, &capture] {
        QVideoFrame frame = capture.frame();

        if (!frame.isValid()) {
            return;
        }

        if (preview_ != nullptr) {
            preview_->show_frame(frame);
        }

        if (frame.size() != frame_size_) {
            frame_size_ = frame.size();

            if (automatic_) {
                kbps_ = static_cast<int>(automatic_kbps());
            }

            emit changed();
        }

        // With the system's picker, the window waits for the first frame of what was picked.
        if (!view_->isVisible() && !closed_) {
            view_->show();
        }
    });

    // Capture that could not start or ended closes the window; the voice store tells why.
    connect(&capture, &VideoCapture::failed, this, &ScreenShareDialog::close);

    connect(&voice_, &VoiceStore::call_changed, this, [this] {
        if (!voice_.in_call()) {
            close();
        }
    });

    if (!editing_) {
        start_source();
    }

    if (audio_available()) {
        voice_.watch_shareable_apps(true);
    }

    if (!sources_.empty() || editing_) {
        view_->show();
    }
}

ScreenShareDialog::~ScreenShareDialog()
{
    if (audio_available()) {
        voice_.watch_shareable_apps(false);
    }

    delete view_;
}

QString ScreenShareDialog::source_size() const
{
    return frame_size_.isValid() ? QStringLiteral("%1×%2").arg(frame_size_.width()).arg(frame_size_.height()) : QString { };
}

void ScreenShareDialog::set_source(int source)
{
    if (source != source_ && source >= 0 && std::cmp_less(source, sources_.size())) {
        source_ = source;
        emit changed();

        // The running share keeps its source until the change is applied.
        if (!editing_) {
            start_source();
        }
    }
}

bool ScreenShareDialog::picker()
{
    return ScreenCapture::system_picker();
}

void ScreenShareDialog::set_change_source(bool change)
{
    if (change != change_source_) {
        change_source_ = change;
        emit changed();
    }
}

int ScreenShareDialog::index_of_source() const
{
    const ScreenCapture::Source& shared = voice_.screen_capture().source();
    auto found = std::ranges::find(sources_, shared);

    return found == sources_.end() ? -1 : static_cast<int>(found - sources_.begin());
}

void ScreenShareDialog::restore(const VoiceStore::ScreenOptions& current)
{
    resolution_ = index_of(HEIGHTS, current.max_height, DEFAULT_HEIGHT);
    rate_ = index_of(RATES, current.fps, DEFAULT_RATE);
    motion_ = current.motion;
    audio_ = current.audio && audio_available();
    all_apps_ = current.all_apps;
    audio_rate_ = index_of(AUDIO_RATES, current.audio_kbps, DEFAULT_AUDIO_RATE);

    for (const QString& app : current.apps) {
        chosen_.insert(app);
    }

    if (QVideoFrame frame = voice_.screen_capture().frame(); frame.isValid()) {
        frame_size_ = frame.size();
    }

    kbps_ = static_cast<int>(current.kbps);
    automatic_ = current.kbps == automatic_kbps();
}

void ScreenShareDialog::set_resolution(int resolution)
{
    if (resolution != resolution_ && resolution >= 0 && std::cmp_less(resolution, HEIGHTS.size())) {
        resolution_ = resolution;

        if (automatic_) {
            kbps_ = static_cast<int>(automatic_kbps());
        }

        emit changed();
    }
}

void ScreenShareDialog::set_rate(int rate)
{
    if (rate != rate_ && rate >= 0 && std::cmp_less(rate, RATES.size())) {
        rate_ = rate;

        if (automatic_) {
            kbps_ = static_cast<int>(automatic_kbps());
        }

        emit changed();
    }
}

void ScreenShareDialog::set_motion(bool motion)
{
    if (motion != motion_) {
        motion_ = motion;
        emit changed();
    }
}

void ScreenShareDialog::set_automatic(bool automatic)
{
    if (automatic != automatic_) {
        automatic_ = automatic;

        if (automatic_) {
            kbps_ = static_cast<int>(automatic_kbps());
        }

        emit changed();
    }
}

int ScreenShareDialog::kbps() const
{
    return kbps_;
}

void ScreenShareDialog::set_kbps(int kbps)
{
    kbps = std::clamp(kbps, MIN_KBPS, MAX_KBPS);

    if (kbps != kbps_ && !automatic_) {
        kbps_ = kbps;
        emit changed();
    }
}

int ScreenShareDialog::min_kbps() noexcept
{
    return MIN_KBPS;
}

int ScreenShareDialog::max_kbps() noexcept
{
    return MAX_KBPS;
}

bool ScreenShareDialog::audio_available() noexcept
{
#if defined(Q_OS_LINUX)
    return true;
#elif defined(Q_OS_WIN)
    // Process loopback capture arrived in Windows 10 version 2004.
    return QOperatingSystemVersion::current() >= QOperatingSystemVersion::Windows10_2004;
#else
    return false;
#endif
}

void ScreenShareDialog::set_audio(bool audio)
{
    if (audio != audio_ && audio_available()) {
        audio_ = audio;
        emit changed();
    }
}

void ScreenShareDialog::set_all_apps(bool all)
{
    if (all != all_apps_) {
        all_apps_ = all;
        emit changed();
        emit apps_changed();
    }
}

// Those playing and those chosen, by name.
QVariantList ScreenShareDialog::apps() const
{
    QList<ShareableAppInfo> listed = playing_;

    for (const ShareableAppInfo& app : std::as_const(chosen_info_)) {
        if (std::ranges::none_of(listed, [&](const ShareableAppInfo& other) { return other.key == app.key; })) {
            listed.push_back(app);
        }
    }

    std::ranges::sort(listed, [](const ShareableAppInfo& a, const ShareableAppInfo& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });

    QVariantList rows;

    for (const ShareableAppInfo& app : listed) {
        bool playing = std::ranges::any_of(playing_, [&](const ShareableAppInfo& other) { return other.key == app.key; });

        rows.push_back(QVariantMap {
            { QStringLiteral("key"), app.key },
            { QStringLiteral("name"), app.name },
            { QStringLiteral("icon"), app_icon_url(app.icon) },
            { QStringLiteral("chosen"), chosen_.contains(app.key) },
            { QStringLiteral("playing"), playing },
        });
    }

    return rows;
}

QStringList ScreenShareDialog::audio_rates() const
{
    QStringList rates;

    for (std::uint32_t rate : AUDIO_RATES) {
        rates << tr("%1 kbps").arg(rate);
    }

    return rates;
}

void ScreenShareDialog::set_audio_rate(int rate)
{
    if (rate != audio_rate_ && rate >= 0 && std::cmp_less(rate, AUDIO_RATES.size())) {
        audio_rate_ = rate;
        emit changed();
    }
}

void ScreenShareDialog::choose_app(const QString& key, bool chosen)
{
    if (chosen) {
        chosen_.insert(key);

        if (auto playing = std::ranges::find(playing_, key, &ShareableAppInfo::key); playing != playing_.end()) {
            chosen_info_.insert(key, *playing);
        }
    } else {
        chosen_.remove(key);
        chosen_info_.remove(key);
    }

    emit apps_changed();
}

void ScreenShareDialog::attach_preview(VideoItem* item)
{
    preview_ = item;

    if (QVideoFrame frame = voice_.screen_capture().frame(); item != nullptr && frame.isValid()) {
        item->show_frame(frame);
    }
}

void ScreenShareDialog::show_apps(const QList<ShareableAppInfo>& apps)
{
    playing_ = apps;

    for (const ShareableAppInfo& app : std::as_const(playing_)) {
        if (chosen_.contains(app.key)) {
            chosen_info_.insert(app.key, app);
        }
    }

    emit apps_changed();
}

void ScreenShareDialog::start_source()
{
    ScreenCapture::Source source;

    if (std::cmp_less(source_, sources_.size())) {
        source = sources_[static_cast<std::size_t>(source_)];
    }

    frame_size_ = { };
    emit changed();
    voice_.screen_capture().start(source);
}

void ScreenShareDialog::go_live()
{
    if (!ready() || closed_) {
        return;
    }

    VoiceStore::ScreenOptions options {
        .max_height = max_height(),
        .fps = fps(),
        .kbps = automatic_ ? automatic_kbps() : static_cast<std::uint32_t>(kbps_),
        .motion = motion_,
        .audio = audio_ && (all_apps_ || !chosen_.isEmpty()),
        .all_apps = all_apps_,
        .apps = QStringList { chosen_.begin(), chosen_.end() },
        .audio_kbps = AUDIO_RATES.at(static_cast<std::size_t>(audio_rate_)),
    };

    bool swap = editing_ && (change_source_ || (source_ != shared_source_ && source_ >= 0));

    if (swap) {
        start_source();
    }

    live_ = true;
    voice_.go_live(options);
    close();
}

// Closing without going live stops the capture, unless it is a running share being changed.
void ScreenShareDialog::close()
{
    if (std::exchange(closed_, true)) {
        return;
    }

    if (!live_ && !editing_) {
        voice_.stop_screen();
    }

    view_->hide();
    deleteLater();
}

std::uint32_t ScreenShareDialog::max_height() const
{
    return HEIGHTS.at(static_cast<std::size_t>(resolution_));
}

std::uint32_t ScreenShareDialog::fps() const
{
    return RATES.at(static_cast<std::size_t>(rate_));
}

std::uint32_t ScreenShareDialog::automatic_kbps() const
{
    auto source = static_cast<std::uint32_t>(frame_size_.isValid() ? frame_size_.height() : 1080);
    std::uint32_t cap = max_height();

    return core::automatic_screen_kbps(cap == 0 ? source : std::min(cap, source), fps());
}

} // namespace binguschat::ui
