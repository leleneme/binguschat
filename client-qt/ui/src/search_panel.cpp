// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "search_panel.hpp"

#include "avatar.hpp"
#include "emoji_image.hpp"
#include "guild_store.hpp"
#include "icons.hpp"
#include "message_model.hpp"
#include "style.hpp"

#include <QEvent>
#include <QFontMetricsF>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QShortcut>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace binguschat::ui {

namespace {

    constexpr int AVATAR_SIDE = 28;

    // Long messages show their start, so a page of results stays scannable.
    constexpr qsizetype MAX_SHOWN = 400;

    QString highlighted(const QString& text, const QStringList& terms)
    {
        QString shown = text.size() > MAX_SHOWN ? text.left(MAX_SHOWN) + QStringLiteral("…") : text;

        if (terms.isEmpty()) {
            return shown.toHtmlEscaped().replace(u'\n', QStringLiteral("<br>"));
        }

        QStringList escaped;

        for (const QString& term : terms) {
            escaped.push_back(QRegularExpression::escape(term));
        }

        QRegularExpression pattern { escaped.join(u'|'), QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption };
        QString html;
        qsizetype from = 0;

        for (const auto& match : pattern.globalMatch(shown)) {
            if (match.capturedLength() == 0) {
                continue;
            }

            html += shown.mid(from, match.capturedStart() - from).toHtmlEscaped();
            html += QStringLiteral("<b>%1</b>").arg(match.captured().toHtmlEscaped());
            from = match.capturedEnd();
        }

        html += shown.mid(from).toHtmlEscaped();
        return html.replace(u'\n', QStringLiteral("<br>"));
    }

    QLabel* passive(QLabel* label)
    {
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
        return label;
    }

} // namespace

// One found message: who wrote it, where and when, and its text.
class SearchResult : public QFrame {
    Q_OBJECT

public:
    SearchResult(const FoundMessage& message, const GuildStatePtr& state, const QStringList& terms, AvatarStore& avatars, QWidget* parent)
        : QFrame { parent }
        , avatars_ { avatars }
    {
        setCursor(Qt::PointingHandCursor);
        setObjectName("search_result");

        const core::Member* member = find_member(state.get(), message.author_id.toStdString());
        QString name = member ? member_name(*member) : tr("Unknown member");
        QColor color = role_color(state.get(), member);

        channel_id_ = message.channel_id;
        key_ = message.author_id;
        name_ = name;

        if (member != nullptr && member->avatar) {
            issuer_ = QString::fromStdString(member->issuer);
            avatar_url_ = QString::fromStdString(*member->avatar);
        }

        QString channel = tr("unknown channel");

        if (state) {
            auto found = std::ranges::find(state->channels, message.channel_id.toStdString(), &core::Channel::id);

            if (found != state->channels.end()) {
                channel = QString::fromStdString(found->name);
            }
        }

        avatar_ = new AvatarWidget { AVATAR_SIDE, this };
        refresh_avatar();

        auto* author = new QLabel { this };
        author->setFont(bold_font(author->font()));
        emoji::set_label_text(author, name);

        if (color.isValid()) {
            QPalette palette = author->palette();
            palette.setColor(QPalette::WindowText, color);
            author->setPalette(palette);
        }

        auto* where = new QLabel { QStringLiteral("#%1 · %2").arg(channel, QLocale().toString(message.at.toLocalTime(), QLocale::ShortFormat)), this };
        where->setTextFormat(Qt::PlainText);
        where->setForegroundRole(QPalette::PlaceholderText);

        auto* head = new QHBoxLayout;
        head->setSpacing(6);
        head->addWidget(passive(author));
        head->addWidget(passive(where), 1);

        auto* column = new QVBoxLayout;
        column->setSpacing(2);
        column->addLayout(head);

        QString text = readable_text(state.get(), message.content);

        if (!text.isEmpty()) {
            auto* body = new QLabel { this };
            body->setTextFormat(Qt::RichText);
            body->setText(emoji::with_images(highlighted(text, terms), static_cast<int>(std::lround(QFontMetricsF { body->font() }.height()))));
            body->setWordWrap(true);
            column->addWidget(passive(body));
        }

        if (!message.attachments.isEmpty()) {
            auto* files = new QLabel { message.attachments.join(QStringLiteral(", ")), this };
            files->setTextFormat(Qt::PlainText);
            files->setWordWrap(true);
            files->setForegroundRole(QPalette::PlaceholderText);
            column->addWidget(passive(files));
        }

        auto* layout = new QHBoxLayout { this };
        layout->setContentsMargins(10, 8, 10, 8);
        layout->setSpacing(8);
        layout->addWidget(avatar_, 0, Qt::AlignTop);
        layout->addLayout(column, 1);

        connect(&avatars_, &AvatarStore::changed, this, [this](const QString& url) {
            if (url == avatar_url_) {
                refresh_avatar();
            }
        });
    }

    [[nodiscard]] const QString& channel_id() const noexcept
    {
        return channel_id_;
    }

signals:
    void clicked();

protected:
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint())) {
            emit clicked();
        }

        QFrame::mouseReleaseEvent(event);
    }

    void enterEvent(QEnterEvent* event) override
    {
        hovered_ = true;
        update();
        QFrame::enterEvent(event);
    }

    void leaveEvent(QEvent* event) override
    {
        hovered_ = false;
        update();
        QFrame::leaveEvent(event);
    }

    void paintEvent(QPaintEvent* event) override
    {
        QColor ink = palette().color(QPalette::WindowText);
        QPainter painter { this };

        if (hovered_) {
            ink.setAlpha(20);
            painter.fillRect(rect(), ink);
        }

        ink.setAlpha(40);
        painter.setPen(ink);
        painter.drawLine(rect().bottomLeft(), rect().bottomRight());

        QFrame::paintEvent(event);
    }

private:
    void refresh_avatar()
    {
        avatar_->set_avatar(avatars_.file(issuer_, avatar_url_), name_, key_);
    }

    AvatarStore& avatars_;
    AvatarWidget* avatar_ = nullptr;
    QString channel_id_;
    QString key_;
    QString name_;
    QString issuer_;
    QString avatar_url_;
    bool hovered_ = false;
};

SearchPanel::SearchPanel(Bridge& bridge, GuildStore& store, AvatarStore& avatars, QWidget* parent)
    : QWidget { parent }
    , bridge_ { bridge }
    , store_ { store }
    , avatars_ { avatars }
{
    setObjectName("search_panel");
    setAttribute(Qt::WA_StyledBackground);
    setMinimumWidth(240);

    header_ = new QLabel { this };
    header_->setObjectName("search_header");
    header_->setTextFormat(Qt::PlainText);
    header_->setFont(bold_font(header_->font()));
    header_->setWordWrap(true);

    auto* close = new IconButton { QStringLiteral("x"), this };
    close->setObjectName("search_close");
    close->setToolTip(tr("Close Search (Esc)"));

    auto* head = new QHBoxLayout;
    head->setContentsMargins(10, 4, 8, 4);
    head->addWidget(header_, 1);
    head->addWidget(close, 0, Qt::AlignTop);

    auto* body = new QWidget;
    results_ = new QVBoxLayout { body };
    results_->setContentsMargins(0, 0, 0, 0);
    results_->setSpacing(0);

    more_button_ = new QPushButton { tr("Load More"), body };
    more_button_->setObjectName("search_more");
    more_button_->hide();
    results_->addWidget(more_button_);
    results_->addStretch(1);

    auto* scroll = new QScrollArea { this };
    scroll->setObjectName("search_results");
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(body);

    auto* line = new QFrame { this };
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(head);
    layout->addWidget(line);
    layout->addWidget(scroll, 1);

    connect(close, &QToolButton::clicked, this, &SearchPanel::close_requested);
    connect(more_button_, &QPushButton::clicked, this, &SearchPanel::load_more);

    auto* escape = new QShortcut { QKeySequence { Qt::Key_Escape }, this };
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, this, &SearchPanel::close_requested);

    connect(&bridge_, &Bridge::messages_found, this,
        [this](quint64 id, const QString&, const QList<FoundMessage>& messages, bool more) {
            if (id == pending_) {
                pending_ = 0;
                add_results(messages, more);
            }
        });

    connect(&bridge_, &Bridge::messages_search_failed, this, [this](quint64 id, const QString&, const QString& message) {
        if (id == pending_) {
            pending_ = 0;
            failure_ = message;
            more_button_->setText(tr("Load More"));
            more_button_->setEnabled(true);
            update_header();
        }
    });
}

void SearchPanel::search(const QString& origin, const SearchQuery& query)
{
    clear();
    origin_ = origin;
    query_ = query;
    terms_ = search_terms(query.text);
    request({ });
}

void SearchPanel::show_message(const QString& message)
{
    clear();
    failure_ = message;
    update_header();
}

void SearchPanel::clear()
{
    pending_ = 0;
    count_ = 0;
    more_ = false;
    failure_.clear();
    last_cursor_.clear();
    more_button_->hide();

    while (QLayoutItem* item = results_->takeAt(0)) {
        if (item->widget() != more_button_) {
            delete item->widget();
        }

        delete item;
    }

    results_->addWidget(more_button_);
    results_->addStretch(1);
    update_header();
}

QString SearchPanel::header_text() const
{
    return header_->text();
}

int SearchPanel::result_count() const
{
    return count_;
}

bool SearchPanel::can_load_more() const
{
    return more_ && pending_ == 0;
}

void SearchPanel::load_more()
{
    if (can_load_more()) {
        more_button_->setText(tr("Loading…"));
        more_button_->setEnabled(false);
        request(last_cursor_);
    }
}

void SearchPanel::request(const QString& before)
{
    failure_.clear();
    pending_ = bridge_.search_messages(origin_, query_.text, query_.author_ids, query_.channel_ids, query_.mentions, query_.has, before);

    if (pending_ == 0) {
        failure_ = tr("The search could not be started.");
    }

    update_header();
}

void SearchPanel::add_results(const QList<FoundMessage>& messages, bool more)
{
    const GuildEntry* guild = store_.find(origin_);
    GuildStatePtr state = guild ? guild->state : nullptr;

    // Between the results and the Load More row, which is last but for the stretch.
    int position = results_->count() - 2;

    for (const FoundMessage& message : messages) {
        auto* result = new SearchResult { message, state, terms_, avatars_, results_->parentWidget() };

        connect(result, &SearchResult::clicked, this, [this, channel = message.channel_id] { emit channel_chosen(origin_, channel); });
        results_->insertWidget(position++, result);
    }

    count_ += static_cast<int>(messages.size());
    more_ = more && !messages.isEmpty();

    if (!messages.isEmpty()) {
        last_cursor_ = messages.back().cursor;
    }

    more_button_->setText(tr("Load More"));
    more_button_->setEnabled(true);
    more_button_->setVisible(more_);
    update_header();
}

void SearchPanel::update_header()
{
    if (!failure_.isEmpty()) {
        header_->setText(failure_);
    } else if (pending_ != 0 && count_ == 0) {
        header_->setText(tr("Searching…"));
    } else if (count_ == 0) {
        header_->setText(tr("No results"));
    } else {
        header_->setText(count_ == 1 ? tr("1 result") : more_ ? tr("%1+ results").arg(count_) : tr("%1 results").arg(count_));
    }
}

} // namespace binguschat::ui

#include "search_panel.moc"
