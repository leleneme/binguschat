// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "debug_window.hpp"

#include "bridge.hpp"
#include "quick.hpp"
#include "style.hpp"

#include <QQmlError>
#include <QQuickView>
#include <QSortFilterProxyModel>
#include <QTimer>

#include <chrono>
#include <utility>

namespace binguschat::ui {

namespace {

    using namespace std::chrono_literals;

    constexpr auto REFRESH_INTERVAL = 250ms;

} // namespace

DebugWindow::DebugWindow(Bridge& bridge, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
{
    for (Tab* tab : { &network_, &core_ }) {
        tab->model = new DebugModel { this };
        tab->shown = new QSortFilterProxyModel { this };
        tab->shown->setSourceModel(tab->model);
        tab->shown->setFilterRole(DebugModel::TEXT);
        tab->shown->setFilterCaseSensitivity(Qt::CaseInsensitive);
    }

    timer_ = new QTimer { this };
    timer_->setInterval(REFRESH_INTERVAL);
    connect(timer_, &QTimer::timeout, this, &DebugWindow::refresh);

    view_ = new QQuickView { &quick_engine(), nullptr };
    view_->setTitle(qtTrId("debug.binguschat_debug"));
    view_->setResizeMode(QQuickView::SizeRootObjectToView);
    view_->setColor(theme_tokens().content);
    view_->resize(1100, 640);
    view_->setInitialProperties({ { QStringLiteral("log"), QVariant::fromValue(this) } });
    view_->loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("DebugConsole"));

    for (const QQmlError& error : view_->errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    connect(view_, &QWindow::visibleChanged, this, &DebugWindow::opened);
}

DebugWindow::~DebugWindow()
{
    delete view_;
}

QAbstractItemModel* DebugWindow::network() const noexcept
{
    return network_.shown;
}

QAbstractItemModel* DebugWindow::core() const noexcept
{
    return core_.shown;
}

void DebugWindow::set_tab(int tab)
{
    if (tab != tab_) {
        tab_ = tab;
        emit tab_changed();
        emit details_changed();
    }
}

void DebugWindow::set_filter(const QString& text)
{
    if (text == filter_text_) {
        return;
    }

    filter_text_ = text;
    network_.shown->setFilterFixedString(text);
    core_.shown->setFilterFixedString(text);
    emit filter_changed();
}

const DebugWindow::Tab& DebugWindow::current() const
{
    return tab_ == 0 ? network_ : core_;
}

QString DebugWindow::chosen() const
{
    const Tab& tab = current();
    return tab.model->find(tab.chosen) != nullptr ? QString::number(tab.chosen) : QString { };
}

QVariantMap DebugWindow::details() const
{
    const Tab& tab = current();
    const DebugRecord* record = tab.model->find(tab.chosen);

    if (record == nullptr) {
        return { };
    }

    QVariantList fields;

    auto add = [&fields](const QString& name, const QString& value) {
        fields.push_back(QVariantMap { { QStringLiteral("name"), name }, { QStringLiteral("value"), value } });
    };

    add(qtTrId("debug.entry"), QStringLiteral("#%1").arg(record->id));
    add(qtTrId("debug.time"), record->at.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")));
    add(qtTrId("debug.direction"), record->sent ? qtTrId("debug.sent") : qtTrId("debug.received"));
    add(qtTrId("debug.kind"), record->kind);

    for (const auto& [name, value] : record->metadata) {
        add(name, value);
    }

    if (record->answers) {
        const DebugRecord* answered = tab.model->find(*record->answers);
        add(qtTrId("debug.in_reply"), answered ? QStringLiteral("#%1 %2").arg(*record->answers).arg(answered->summary) : QStringLiteral("#%1").arg(*record->answers));
    }

    return {
        { QStringLiteral("title"), QStringLiteral("%1 %2").arg(record->sent ? QStringLiteral("→") : QStringLiteral("←"), record->summary) },
        { QStringLiteral("fields"), fields },
        { QStringLiteral("raw"), record->raw.isEmpty() ? qtTrId("debug.nothing") : record->raw },
    };
}

QWindow* DebugWindow::window() const
{
    return view_;
}

void DebugWindow::refresh()
{
    auto records = bridge_.debug_records(last_id_);

    if (records.empty()) {
        return;
    }

    last_id_ = records.back().id;

    std::vector<DebugRecord> network;
    std::vector<DebugRecord> core;

    for (auto& record : records) {
        (record.network ? network : core).push_back(std::move(record));
    }

    network_.model->append(std::move(network));
    core_.model->append(std::move(core));
}

void DebugWindow::toggle()
{
    if (view_->isVisible() && view_->visibility() != QWindow::Minimized) {
        view_->close();
        return;
    }

    view_->showNormal();
    view_->raise();
    view_->requestActivate();
}

void DebugWindow::choose(int row)
{
    Tab& tab = tab_ == 0 ? network_ : core_;
    QModelIndex index = tab.shown->mapToSource(tab.shown->index(row, 0));

    if (index.isValid()) {
        tab.chosen = tab.model->record(index.row()).id;
        emit details_changed();
    }
}

void DebugWindow::close_details()
{
    (tab_ == 0 ? network_ : core_).chosen = 0;
    emit details_changed();
}

void DebugWindow::clear()
{
    for (Tab* tab : { &network_, &core_ }) {
        tab->chosen = 0;
        tab->model->clear();
    }

    emit details_changed();
}

void DebugWindow::opened(bool open)
{
    bridge_.set_debug_recording(open);

    if (open) {
        refresh();
        timer_->start();
        return;
    }

    // Closed, the log (here and in the core) is let go.
    timer_->stop();
    clear();
}

} // namespace binguschat::ui
