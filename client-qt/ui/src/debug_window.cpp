// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "debug_window.hpp"

#include "bridge.hpp"

#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QTabWidget>
#include <QTableView>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <chrono>
#include <utility>

namespace binguschat::ui {

namespace {

    using namespace std::chrono_literals;

    // How often the open window fetches new records.
    constexpr auto REFRESH_INTERVAL = 250ms;

    QLabel* section_label(const QString& text, QWidget* parent)
    {
        auto* label = new QLabel { text, parent };
        QFont font = label->font();
        font.setBold(true);
        label->setFont(font);
        return label;
    }

} // namespace

DebugTab::DebugTab(QWidget* parent)
    : QWidget { parent }
{
    model_ = new DebugModel { this };
    filter_ = new QSortFilterProxyModel { this };
    filter_->setSourceModel(model_);
    filter_->setFilterKeyColumn(-1);
    filter_->setFilterCaseSensitivity(Qt::CaseInsensitive);

    auto* splitter = new QSplitter { Qt::Horizontal, this };
    splitter->setChildrenCollapsible(false);

    // The list: one row per message, an arrow for its direction.
    view_ = new QTableView { splitter };
    view_->setModel(filter_);
    view_->setSelectionBehavior(QAbstractItemView::SelectRows);
    view_->setSelectionMode(QAbstractItemView::SingleSelection);
    view_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view_->setShowGrid(false);
    view_->setWordWrap(false);
    view_->setAlternatingRowColors(true);
    view_->verticalHeader()->hide();
    view_->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    view_->verticalHeader()->setDefaultSectionSize(view_->fontMetrics().height() + 6);
    view_->horizontalHeader()->setHighlightSections(false);
    view_->horizontalHeader()->setSectionResizeMode(DebugModel::DIRECTION, QHeaderView::Fixed);
    view_->horizontalHeader()->setSectionResizeMode(DebugModel::TIME, QHeaderView::ResizeToContents);
    view_->horizontalHeader()->setSectionResizeMode(DebugModel::KIND, QHeaderView::ResizeToContents);
    view_->horizontalHeader()->setStretchLastSection(true);
    view_->setColumnWidth(DebugModel::DIRECTION, view_->fontMetrics().height() * 2);

    // The details of the selected message: metadata, then the raw data.
    details_ = new QWidget { splitter };

    title_ = new QLabel { details_ };
    title_->setTextFormat(Qt::PlainText);
    title_->setWordWrap(true);
    title_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont title_font = title_->font();
    title_font.setBold(true);
    title_->setFont(title_font);

    auto* close = new QToolButton { details_ };
    close->setObjectName("close_details");
    close->setText(QStringLiteral("✕"));
    close->setToolTip(tr("Close the details"));
    close->setAutoRaise(true);

    auto* title_row = new QHBoxLayout { };
    title_row->addWidget(title_, 1);
    title_row->addWidget(close, 0, Qt::AlignTop);

    metadata_ = new QTreeWidget { details_ };
    metadata_->setColumnCount(2);
    metadata_->setHeaderLabels({ tr("Name"), tr("Value") });
    metadata_->setRootIsDecorated(false);
    metadata_->setUniformRowHeights(true);
    metadata_->setSelectionMode(QAbstractItemView::NoSelection);
    metadata_->setFocusPolicy(Qt::NoFocus);
    metadata_->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);

    raw_ = new QPlainTextEdit { details_ };
    raw_->setObjectName("raw");
    raw_->setReadOnly(true);
    raw_->setLineWrapMode(QPlainTextEdit::NoWrap);
    raw_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

    // Metadata takes what it needs, up to a third; the raw data gets the rest.
    auto* details_splitter = new QSplitter { Qt::Vertical, details_ };
    details_splitter->setChildrenCollapsible(false);

    auto* metadata_box = new QWidget { details_splitter };
    auto* metadata_layout = new QVBoxLayout { metadata_box };
    metadata_layout->setContentsMargins(0, 0, 0, 0);
    metadata_layout->addWidget(section_label(tr("Metadata"), metadata_box));
    metadata_layout->addWidget(metadata_);

    auto* raw_box = new QWidget { details_splitter };
    auto* raw_layout = new QVBoxLayout { raw_box };
    raw_layout->setContentsMargins(0, 0, 0, 0);
    raw_layout->addWidget(section_label(tr("Raw data"), raw_box));
    raw_layout->addWidget(raw_);

    details_splitter->setStretchFactor(0, 1);
    details_splitter->setStretchFactor(1, 2);

    auto* details_layout = new QVBoxLayout { details_ };
    details_layout->setContentsMargins(6, 0, 0, 0);
    details_layout->addLayout(title_row);
    details_layout->addWidget(details_splitter, 1);
    details_->hide();

    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(splitter);

    connect(view_->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this](const QModelIndex& current) {
        if (current.isValid()) {
            show_details(current);
        }
    });

    connect(close, &QToolButton::clicked, this, &DebugTab::hide_details);
}

DebugModel& DebugTab::model() noexcept
{
    return *model_;
}

QTableView* DebugTab::view() const noexcept
{
    return view_;
}

void DebugTab::set_filter(const QString& text)
{
    filter_->setFilterFixedString(text);
}

void DebugTab::append(std::vector<DebugRecord> records)
{
    QScrollBar* scroll = view_->verticalScrollBar();
    bool following = scroll->value() == scroll->maximum();

    model_->append(std::move(records));

    if (following) {
        view_->scrollToBottom();
    }
}

void DebugTab::clear()
{
    hide_details();
    model_->clear();
}

bool DebugTab::details_shown() const
{
    return !details_->isHidden();
}

QString DebugTab::details_raw() const
{
    return raw_->toPlainText();
}

QStringList DebugTab::details_fields() const
{
    QStringList fields;

    for (int i = 0; i < metadata_->topLevelItemCount(); ++i) {
        fields.push_back(metadata_->topLevelItem(i)->text(0) + QStringLiteral(": ") + metadata_->topLevelItem(i)->text(1));
    }

    return fields;
}

void DebugTab::show_details(const QModelIndex& index)
{
    const DebugRecord& record = model_->record(filter_->mapToSource(index).row());

    title_->setText(QStringLiteral("%1 %2").arg(record.sent ? QStringLiteral("→") : QStringLiteral("←"), record.summary));

    metadata_->clear();

    auto add = [this](const QString& name, const QString& value) {
        auto* item = new QTreeWidgetItem { metadata_, { name, value } };
        item->setToolTip(1, value);
    };

    add(tr("Entry"), QStringLiteral("#%1").arg(record.id));
    add(tr("Time"), record.at.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")));
    add(tr("Direction"), record.sent ? tr("Sent") : tr("Received"));
    add(tr("Kind"), record.kind);

    for (const auto& [name, value] : record.metadata) {
        add(name, value);
    }

    if (record.answers) {
        const DebugRecord* answered = model_->find(*record.answers);
        add(tr("In reply to"), answered ? QStringLiteral("#%1 %2").arg(*record.answers).arg(answered->summary) : QStringLiteral("#%1").arg(*record.answers));
    }

    raw_->setPlainText(record.raw.isEmpty() ? tr("(nothing)") : record.raw);

    if (details_->isHidden()) {
        details_->show();
        auto* splitter = static_cast<QSplitter*>(details_->parentWidget());
        int width = splitter->width();
        splitter->setSizes({ width / 2, width - width / 2 });
    }
}

void DebugTab::hide_details()
{
    details_->hide();
    view_->clearSelection();
    view_->setCurrentIndex({ });
}

DebugWindow::DebugWindow(Bridge& bridge, QWidget* parent)
    : QWidget { parent, Qt::Window }
    , bridge_ { bridge }
{
    setWindowTitle(tr("Binguschat — Debug"));

    filter_ = new QLineEdit { this };
    filter_->setObjectName("filter");
    filter_->setPlaceholderText(tr("Filter"));
    filter_->setClearButtonEnabled(true);

    auto* clear_button = new QPushButton { tr("Clear"), this };
    clear_button->setObjectName("clear");

    auto* toolbar = new QHBoxLayout { };
    toolbar->addWidget(filter_, 1);
    toolbar->addWidget(clear_button);

    network_ = new DebugTab { this };
    core_ = new DebugTab { this };

    tabs_ = new QTabWidget { this };
    tabs_->setDocumentMode(true);
    tabs_->addTab(network_, tr("Network"));
    tabs_->addTab(core_, tr("Core"));

    auto* layout = new QVBoxLayout { this };
    layout->addLayout(toolbar);
    layout->addWidget(tabs_, 1);
    resize(1100, 640);

    timer_ = new QTimer { this };
    timer_->setInterval(REFRESH_INTERVAL);

    connect(timer_, &QTimer::timeout, this, &DebugWindow::refresh);
    connect(clear_button, &QPushButton::clicked, this, &DebugWindow::clear);

    connect(filter_, &QLineEdit::textChanged, this, [this](const QString& text) {
        network_->set_filter(text);
        core_->set_filter(text);
    });

    // Like a browser's console: nothing is recorded until the window opens.
    bridge_.set_debug_recording(false);
}

DebugTab* DebugWindow::network() const noexcept
{
    return network_;
}

DebugTab* DebugWindow::core() const noexcept
{
    return core_;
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

    network_->append(std::move(network));
    core_->append(std::move(core));
}

void DebugWindow::toggle()
{
    if (isVisible() && !isMinimized()) {
        hide();
        return;
    }

    showNormal();
    raise();
    activateWindow();
}

void DebugWindow::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    bridge_.set_debug_recording(true);
    refresh();
    timer_->start();
}

void DebugWindow::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);

    // Minimized is still open; closed, the log (here and in the core) is let go.
    if (isMinimized()) {
        return;
    }

    timer_->stop();
    bridge_.set_debug_recording(false);
    network_->clear();
    core_->clear();
}

void DebugWindow::clear()
{
    // Only what is shown; the core keeps its own log, and new records keep coming.
    network_->clear();
    core_->clear();
}

} // namespace binguschat::ui
