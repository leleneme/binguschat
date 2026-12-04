// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "composer.hpp"

#include "emoji.hpp"
#include "emoji_image.hpp"
#include "emoji_picker.hpp"
#include "emoji_shortcode.hpp"
#include "guild_store.hpp"
#include "icons.hpp"
#include "image_preview.hpp"
#include "message_model.hpp"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QDragEnterEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextLayout>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace binguschat::ui {

namespace {

    // The counter shows once the message comes this close to the limit.
    constexpr int COUNTER_FROM = 200;

    QStringList local_files(const QMimeData* source)
    {
        QStringList paths;

        if (source == nullptr || !source->hasUrls()) {
            return paths;
        }

        for (const QUrl& url : source->urls()) {
            if (!url.isLocalFile()) {
                return { };
            }

            paths.push_back(url.toLocalFile());
        }

        return paths;
    }

    // A file waiting to be sent: its picture (playing, when animated) or a file icon over its name,
    // with buttons in the top right corner to view the picture and to take the file off.
    class AttachmentCard : public QWidget {
    public:
        static constexpr int PICTURE = 120;
        static constexpr int PADDING = 8;

        AttachmentCard(const QString& path, QWidget* parent)
            : QWidget { parent }
            , path_ { path }
            , image_ { preview_image_size(path) }
            , animations_ { new PreviewAnimations { this, this } }
        {
            setObjectName("attachment_card");
            setAttribute(Qt::WA_StyledBackground);

            QFileInfo info { path };
            name_ = info.fileName();
            setToolTip(QStringLiteral("%1 (%2)").arg(path, QLocale().formattedDataSize(info.size(), 1, QLocale::DataSizeTraditionalFormat)));

            int name_height = fontMetrics().height();
            setFixedSize(PICTURE + 2 * PADDING, PADDING + PICTURE + 6 + name_height + PADDING);

            actions_ = new QFrame { this };
            actions_->setObjectName("attachment_actions");

            view_ = new IconButton { QStringLiteral("eye"), actions_ };
            view_->setToolTip(Composer::tr("View %1").arg(name_));
            view_->setVisible(image_.isValid());

            remove_ = new IconButton { QStringLiteral("trash-2"), actions_ };
            remove_->setObjectName("remove_attachment");
            remove_->setToolTip(Composer::tr("Remove %1").arg(name_));

            auto* layout = new QHBoxLayout { actions_ };
            layout->setContentsMargins(2, 2, 2, 2);
            layout->setSpacing(0);
            layout->addWidget(view_);
            layout->addWidget(remove_);

            place_actions();
        }

        [[nodiscard]] QToolButton* view_button() const noexcept { return view_; }
        [[nodiscard]] QToolButton* remove_button() const noexcept { return remove_; }

        [[nodiscard]] QSize image_size() const noexcept { return image_; }
        [[nodiscard]] const QString& name() const noexcept { return name_; }

    protected:
        void paintEvent(QPaintEvent* event) override
        {
            QWidget::paintEvent(event);

            QPainter painter { this };
            painter.setRenderHint(QPainter::Antialiasing);

            QRect area { PADDING, PADDING, PICTURE, PICTURE };
            QPainterPath shape;
            shape.addRoundedRect(QRectF { area }, 4, 4);
            QColor backdrop = palette().color(QPalette::WindowText);
            backdrop.setAlphaF(0.06F);
            painter.fillPath(shape, backdrop);

            QPixmap picture = this->picture();

            if (!picture.isNull()) {
                QSizeF shown = QSizeF { picture.size() } / picture.devicePixelRatio();
                QPointF corner { area.left() + (area.width() - shown.width()) / 2, area.top() + (area.height() - shown.height()) / 2 };

                painter.save();
                painter.setClipPath(shape);
                painter.drawPixmap(corner, picture);
                painter.restore();
            } else {
                constexpr int ICON = 40;
                QRect icon { 0, 0, ICON, ICON };
                icon.moveCenter(area.center());
                painter.drawPixmap(icon, feather_pixmap(QStringLiteral("file"), ICON, palette().color(QPalette::PlaceholderText), devicePixelRatioF()));
            }

            QRect text { PADDING, area.bottom() + 1 + 6, PICTURE, fontMetrics().height() };
            painter.setPen(palette().color(QPalette::WindowText));
            painter.drawText(text, Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(name_, Qt::ElideMiddle, text.width()));
        }

    private:
        void place_actions()
        {
            actions_->adjustSize();
            actions_->move(width() - actions_->width() - 4, 4);
        }

        // The picture fitted in its square, never enlarged; null for other files and those that fail to decode.
        [[nodiscard]] QPixmap picture()
        {
            if (!image_.isValid()) {
                return { };
            }

            QSize fitted = image_.width() <= PICTURE && image_.height() <= PICTURE ? image_ : image_.scaled(PICTURE, PICTURE, Qt::KeepAspectRatio);
            qreal ratio = devicePixelRatioF();

            QPixmap picture = animations_->frame(path_, (QSizeF { fitted } * ratio).toSize(), ratio);

            if (picture.isNull()) {
                picture = preview_pixmap(path_, fitted, ratio);
            }

            // Opening it would fail the same way.
            if (picture.isNull() && !view_->isHidden()) {
                view_->hide();
                QMetaObject::invokeMethod(this, [this] { place_actions(); }, Qt::QueuedConnection);
            }

            return picture;
        }

        QString path_;
        QString name_;
        QSize image_;
        PreviewAnimations* animations_ = nullptr;
        QFrame* actions_ = nullptr;
        IconButton* view_ = nullptr;
        IconButton* remove_ = nullptr;
    };

    bool word_character(QChar c)
    {
        return c.isLetterOrNumber() || c == u'_';
    }

    QString seconds_text(int seconds)
    {
        if (seconds % 3600 == 0) {
            return Composer::tr("%n hour(s)", nullptr, seconds / 3600);
        }

        if (seconds % 60 == 0) {
            return Composer::tr("%n minute(s)", nullptr, seconds / 60);
        }

        return Composer::tr("%n second(s)", nullptr, seconds);
    }

    // Takes the colour out of the platform's emoji glyphs where the font allows; ComposeEdit::paintEvent draws Twemoji over them.
    class EmojiHider : public QSyntaxHighlighter {
    public:
        explicit EmojiHider(QTextDocument* document)
            : QSyntaxHighlighter { document }
        {
        }

    protected:
        void highlightBlock(const QString& text) override
        {
            QTextCharFormat hidden;
            hidden.setForeground(Qt::transparent);

            for (const emoji::Match& match : emoji::find_all(text)) {
                setFormat(static_cast<int>(match.start), static_cast<int>(match.length), hidden);
            }
        }
    };

} // namespace

ComposeEdit::ComposeEdit(QWidget* parent)
    : QPlainTextEdit { parent }
{
    setFrameShape(QFrame::NoFrame);
    setTabChangesFocus(true);
    setLineWrapMode(QPlainTextEdit::WidgetWidth);
    setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    // The box around it has the field's tone; the editor draws none of its own.
    viewport()->setAutoFillBackground(false);

    new EmojiHider { document() };

    connect(document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, this, &ComposeEdit::fit);
    fit();
}

bool ComposeEdit::canInsertFromMimeData(const QMimeData* source) const
{
    return !local_files(source).isEmpty() || source->hasImage() || QPlainTextEdit::canInsertFromMimeData(source);
}

// Files are dropped on the channel as a whole, which shows where they go; text still lands here.
void ComposeEdit::dragEnterEvent(QDragEnterEvent* event)
{
    if (!local_files(event->mimeData()).isEmpty()) {
        event->ignore();
        return;
    }

    QPlainTextEdit::dragEnterEvent(event);
}

void ComposeEdit::dragMoveEvent(QDragMoveEvent* event)
{
    if (!local_files(event->mimeData()).isEmpty()) {
        event->ignore();
        return;
    }

    QPlainTextEdit::dragMoveEvent(event);
}

void ComposeEdit::insertFromMimeData(const QMimeData* source)
{
    // Files become attachments, not their paths as text.
    if (QStringList files = local_files(source); !files.isEmpty()) {
        emit files_dropped(files);
        return;
    }

    // A screenshot or a copied picture, but not text that some program also offers as an image.
    if (source->hasImage() && !source->hasText()) {
        if (auto image = qvariant_cast<QImage>(source->imageData()); !image.isNull()) {
            emit image_pasted(image);
        }

        return;
    }

    QPlainTextEdit::insertFromMimeData(source);
}

void ComposeEdit::paintEvent(QPaintEvent* event)
{
    QPlainTextEdit::paintEvent(event);

    QPainter painter { viewport() };
    QRectF visible = event->rect();
    QTextCursor cursor = textCursor();
    QFontMetricsF text_metrics { font() };

    for (QTextBlock block = firstVisibleBlock(); block.isValid(); block = block.next()) {
        QRectF area = blockBoundingGeometry(block).translated(contentOffset());

        if (area.top() > visible.bottom()) {
            break;
        }

        if (!block.isVisible() || area.bottom() < visible.top()) {
            continue;
        }

        for (const emoji::Match& match : emoji::find_all(block.text())) {
            auto start = static_cast<int>(match.start);
            auto end = static_cast<int>(match.start + match.length);

            QTextLine line = block.layout()->lineForTextPosition(start);

            if (!line.isValid() || block.layout()->lineForTextPosition(end - 1).lineNumber() != line.lineNumber()) {
                continue;
            }

            qreal left = line.cursorToX(start);
            qreal advance = line.cursorToX(end) - left;

            // Where the text's own box sits on this line, wherever its baseline went: a line of only
            // emoji takes the emoji font's metrics, which may be smaller than the text's.
            qreal box_top = line.y() + std::max(line.ascent(), text_metrics.ascent()) - text_metrics.ascent();
            qreal box_height = text_metrics.height();
            qreal size = std::floor(std::min(advance, box_height));

            // Colour glyphs keep their colours whatever the text's, so the platform's picture is
            // painted over; the inset keeps a cursor just before it.
            int position = block.position() + start;
            bool selected = cursor.hasSelection() && position >= cursor.selectionStart() && position < cursor.selectionEnd();
            QRectF cell { area.left() + left + 1, area.top() + line.y(), advance - 1, std::max(line.height(), box_top - line.y() + box_height) };
            painter.fillRect(cell, QApplication::palette().color(selected ? QPalette::Highlight : QPalette::Base));

            QRectF target { area.left() + left + (advance - size) / 2, area.top() + box_top + (box_height - size) / 2, size, size };
            emoji::draw(painter, *match.emoji, target);
        }
    }
}

void ComposeEdit::resizeEvent(QResizeEvent* event)
{
    QPlainTextEdit::resizeEvent(event);
    fit();
}

void ComposeEdit::changeEvent(QEvent* event)
{
    QPlainTextEdit::changeEvent(event);

    // Another font (a theme change) has other metrics.
    if (event->type() == QEvent::FontChange) {
        fit();
    }
}

void ComposeEdit::fit()
{
    // Every line counts as tall as the font's own, whatever its glyphs: emoji come from fallback fonts
    // with other metrics, and the pictures drawn over them have no height of their own.
    int lines = 0;

    for (QTextBlock block = document()->firstBlock(); block.isValid(); block = block.next()) {
        lines += block.layout() != nullptr ? std::max(block.layout()->lineCount(), 1) : 1;
    }

    lines = std::max(lines, 1);

    // Past the last line shown, the box stops growing and scrolls.
    bool fits = lines <= MAX_LINES;
    setVerticalScrollBarPolicy(fits ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);

    qreal one_line = QFontMetricsF { font() }.lineSpacing();
    qreal text = one_line * std::min(lines, MAX_LINES);

    // The document's margin above and below, and the pixel the editor keeps before it scrolls.
    QMargins margins = contentsMargins();
    int chrome = static_cast<int>(std::ceil(2 * document()->documentMargin())) + 1 + 2 * frameWidth() + margins.top() + margins.bottom();
    int height = static_cast<int>(std::ceil(text)) + chrome;

    // One line's height: what the buttons beside the text match, so they line up with its first line.
    int line = static_cast<int>(std::ceil(one_line)) + chrome;

    if (line != line_height_) {
        line_height_ = line;
        emit line_height_changed(line);
    }

    if (height != this->height()) {
        setFixedHeight(height);
    }
}

int ComposeEdit::line_height() const noexcept
{
    return line_height_;
}

Composer::Composer(QWidget* parent)
    : QWidget { parent }
{
    // Editing: what the box is doing, and how to stop.
    editing_bar_ = new QWidget { this };
    editing_bar_->setObjectName("editing_bar");

    auto* editing_label = new QLabel { tr("Editing message — Enter to save, Escape to cancel"), editing_bar_ };
    editing_label->setForegroundRole(QPalette::PlaceholderText);

    auto* editing_cancel = new QToolButton { editing_bar_ };
    editing_cancel->setText(tr("Cancel"));
    editing_cancel->setAutoRaise(true);

    auto* editing_layout = new QHBoxLayout { editing_bar_ };
    editing_layout->setContentsMargins(0, 0, 0, 0);
    editing_layout->addWidget(editing_label, 1);
    editing_layout->addWidget(editing_cancel);
    editing_bar_->hide();

    // Replying: to whom, and a button to stop. It sits on the field's top edge.
    reply_bar_ = new QFrame { this };
    reply_bar_->setObjectName("reply_bar");

    reply_label_ = new QLabel { reply_bar_ };
    reply_label_->setTextFormat(Qt::RichText);
    reply_label_->setForegroundRole(QPalette::PlaceholderText);

    auto* reply_cancel = new IconButton { QStringLiteral("x"), reply_bar_ };
    reply_cancel->setObjectName("reply_cancel");
    reply_cancel->setToolTip(tr("Cancel Reply"));

    auto* reply_layout = new QHBoxLayout { reply_bar_ };
    reply_layout->setContentsMargins(12, 4, 6, 4);
    reply_layout->addWidget(reply_label_, 1);
    reply_layout->addWidget(reply_cancel);
    reply_bar_->hide();

    // Files to send, as cards in a row that scrolls sideways when they do not fit.
    files_box_ = new QScrollArea { this };
    files_box_->setObjectName("attachment_row");
    files_box_->setFrameShape(QFrame::NoFrame);
    files_box_->setFocusPolicy(Qt::NoFocus);
    files_box_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    files_box_->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    files_box_->setWidgetResizable(true);
    files_box_->viewport()->setAutoFillBackground(false);

    auto* files_row = new QWidget { files_box_ };
    files_row->setAutoFillBackground(false);
    files_box_->setWidget(files_row);

    files_layout_ = new QHBoxLayout { files_row };
    files_layout_->setContentsMargins(0, 0, 0, 0);
    files_layout_->setSpacing(8);
    files_box_->hide();

    connect(files_box_->horizontalScrollBar(), &QScrollBar::rangeChanged, this, [this] { fit_files(); });

    // The field: attach, the text, how much room is left near the limit, and emoji.
    auto* frame = new QFrame { this };
    frame->setFrameShape(QFrame::StyledPanel);
    frame->setFrameShadow(QFrame::Sunken);
    frame->setObjectName("composer_box");
    box_ = frame;

    attach_ = new IconButton { QStringLiteral("plus"), box_ };
    attach_->setObjectName("attach");
    attach_->setToolTip(tr("Attach Files"));

    drop_hint_ = new QLabel { box_ };
    drop_hint_->setObjectName("drop_hint");
    drop_hint_->setAlignment(Qt::AlignCenter);
    drop_hint_->hide();

    emoji_button_ = new IconButton { QStringLiteral("smile"), box_ };
    emoji_button_->setObjectName("emoji_button");
    emoji_button_->setToolTip(tr("Emoji"));

    edit_ = new ComposeEdit { box_ };
    edit_->setObjectName("composer");

    counter_ = new QLabel { box_ };
    counter_->setObjectName("counter");
    counter_->hide();

    // The text and the buttons share the box's top, at one line's height each, with even room
    // around them: one line sits in the middle, and the buttons stay by the first line as it grows.
    auto* box_layout = new QHBoxLayout { box_ };
    box_layout->setContentsMargins(4, 4, 4, 4);
    box_layout->setSpacing(4);
    box_layout->addWidget(attach_, 0, Qt::AlignTop);
    box_layout->addWidget(edit_, 1, Qt::AlignTop);
    box_layout->addWidget(counter_, 0, Qt::AlignBottom);
    box_layout->addWidget(emoji_button_, 0, Qt::AlignTop);

    auto match_line = [this](int line) {
        attach_->setFixedSize(line, line);
        emoji_button_->setFixedSize(line, line);
        emit field_height_changed(field_height());
    };
    connect(edit_, &ComposeEdit::line_height_changed, this, match_line);
    match_line(edit_->line_height());

    blocked_ = new QLabel { this };
    blocked_->setObjectName("composer_blocked");
    blocked_->setTextFormat(Qt::PlainText);
    blocked_->setForegroundRole(QPalette::PlaceholderText);
    blocked_->setAlignment(Qt::AlignCenter);
    blocked_->setWordWrap(true);
    blocked_->hide();

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(16, 4, 16, 12);
    layout->setSpacing(4);
    layout->addWidget(editing_bar_);
    layout->addWidget(files_box_);

    auto* field = new QVBoxLayout;
    field->setSpacing(0);
    field->addWidget(reply_bar_);
    field->addWidget(box_);
    layout->addLayout(field);
    layout->addWidget(blocked_);

    completions_ = new CompletionPanel { this };

    edit_->installEventFilter(this);
    box_->installEventFilter(this);
    files_box_->viewport()->installEventFilter(this);

    connect(completions_, &CompletionPanel::picked, this, &Composer::pick);

    // A colon typed (not pasted, not deleted back to) may close a shortcode.
    connect(edit_->document(), &QTextDocument::contentsChange, this, [this](int position, int removed, int added) {
        colon_typed_ = !loading_ && removed == 0 && added == 1 && edit_->document()->characterAt(position) == u':';
    });
    connect(editing_cancel, &QToolButton::clicked, this, &Composer::cancel_edit);
    connect(reply_cancel, &QToolButton::clicked, this, [this] {
        cancel_reply();
        edit_->setFocus();
    });
    connect(edit_, &ComposeEdit::files_dropped, this, &Composer::add_files);
    connect(edit_, &ComposeEdit::image_pasted, this, &Composer::attach_image);

    connect(attach_, &QToolButton::clicked, this, [this] {
        QStringList paths = QFileDialog::getOpenFileNames(this, tr("Attach Files"));
        add_files(paths);
        edit_->setFocus();
    });

    connect(emoji_button_, &QToolButton::clicked, this, &Composer::open_emoji_picker);
    connect(edit_, &QPlainTextEdit::cursorPositionChanged, this, &Composer::update_completion);

    connect(edit_, &QPlainTextEdit::textChanged, this, [this] {
        update_state();

        if (!loading_ && !editing()) {
            emit draft_changed();
        }
    });

    update_state();
}

ComposeEdit* Composer::editor() const noexcept
{
    return edit_;
}

void Composer::set_avatars(AvatarStore* avatars)
{
    completions_->set_avatars(avatars);
}

void Composer::set_self_avatar(const QString& file)
{
    completions_->set_self_avatar(file);
}

CompletionPanel* Composer::completions() const noexcept
{
    return completions_;
}

void Composer::set_channel(const GuildStatePtr& state, const QString& channel_id)
{
    const core::Channel* channel = find_channel(state.get(), channel_id);

    // Names picked from the list belong to the guild they were picked in.
    QString origin = state ? QString::fromStdString(state->origin) : QString { };

    if (origin != origin_) {
        picked_.clear();
        origin_ = origin;
    }

    hide_completions();
    wire_names_.reset();
    members_.clear();
    names_by_id_.clear();
    suggestions_.clear();

    if (state) {
        auto add = [&](const core::Member& member) {
            QString name = member_name(member);
            QString id = QString::fromStdString(member.id);

            names_by_id_.insert(id, name);

            if (!members_.contains(name)) {
                members_.insert(name, id);
            }

            suggestions_.push_back({ id, name, QString::fromStdString(member.username.value_or("")), QString::fromStdString(member.issuer),
                QString::fromStdString(member.avatar.value_or("")), member.id == state->self.id });
        };

        for (const auto& member : state->members) {
            add(member);
        }

        if (!names_by_id_.contains(QString::fromStdString(state->self.id))) {
            add(state->self);
        }
    }

    channel_name_ = channel ? QString::fromStdString(channel->name) : QString { };

    QString placeholder = tr("Message #%1").arg(channel_name_);

    if (channel && channel->slowmode_seconds > 0 && !channel->permissions.manage_messages) {
        placeholder += tr(" — slowmode: one message every %1").arg(seconds_text(channel->slowmode_seconds));
    }

    edit_->setPlaceholderText(placeholder);

    bool can_send = channel != nullptr && channel->permissions.send_messages;
    blocked_->setText(channel ? tr("You do not have permission to send messages in #%1.").arg(channel_name_) : QString { });
    box_->setVisible(can_send);
    blocked_->setVisible(!can_send);

    if (!can_send) {
        cancel_edit();
        cancel_reply();
    }

    update_state();
}

QString Composer::draft() const
{
    return editing() ? stashed_draft_ : to_wire(edit_->toPlainText());
}

void Composer::set_draft(const QString& content)
{
    if (editing()) {
        stashed_draft_ = content;
        return;
    }

    loading_ = true;
    edit_->setPlainText(from_wire(content));
    edit_->moveCursor(QTextCursor::End);
    loading_ = false;
}

QStringList Composer::files() const
{
    return editing() ? stashed_files_ : files_;
}

void Composer::clear_files()
{
    if (editing()) {
        stashed_files_.clear();
        return;
    }

    files_.clear();
    rebuild_files();
    update_state();
}

QStringList Composer::dropped_files(const QMimeData* data)
{
    return local_files(data);
}

void Composer::set_dropping(bool dropping)
{
    box_->setProperty("dropping", dropping);
    box_->style()->unpolish(box_);
    box_->style()->polish(box_);

    drop_hint_->setText(tr("Drop to attach to #%1").arg(channel_name_));
    drop_hint_->setGeometry(box_->rect().adjusted(2, 2, -2, -2));
    drop_hint_->setVisible(dropping);
    drop_hint_->raise();
}

void Composer::set_paste_directory(const QString& directory)
{
    paste_directory_ = directory;
}

void Composer::attach_image(const QImage& image)
{
    if (editing()) {
        emit notice(tr("Files cannot be added to a message already sent."));
        return;
    }

    QDir directory { paste_directory_.isEmpty() ? QDir::tempPath() + QStringLiteral("/binguschat-pasted") : paste_directory_ };

    if (!directory.mkpath(QStringLiteral("."))) {
        emit notice(tr("The pasted picture could not be saved."));
        return;
    }

    QFile::setPermissions(directory.absolutePath(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

    // Pictures stay until their message is sent, which may be after a restart; a week is plenty.
    QDateTime week_ago = QDateTime::currentDateTime().addDays(-7);

    for (const QFileInfo& old : directory.entryInfoList(QDir::Files)) {
        if (old.lastModified() < week_ago) {
            QFile::remove(old.absoluteFilePath());
        }
    }

    QString name = QStringLiteral("image-%1.png").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")));
    QString path = directory.filePath(name);
    QSaveFile file { path };

    if (!file.open(QIODevice::WriteOnly) || !image.save(&file, "PNG") || !file.commit()) {
        emit notice(tr("The pasted picture could not be saved."));
        return;
    }

    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    add_files({ path });
}

void Composer::add_files(const QStringList& paths)
{
    if (paths.isEmpty()) {
        return;
    }

    if (editing()) {
        emit notice(tr("Files cannot be added to a message already sent."));
        return;
    }

    for (const QString& path : paths) {
        QFileInfo info { path };

        if (!info.isFile() || !info.isReadable()) {
            emit notice(tr("%1 cannot be read.").arg(info.fileName()));
            continue;
        }

        if (info.size() == 0) {
            emit notice(tr("%1 is empty; empty files cannot be sent.").arg(info.fileName()));
            continue;
        }

        QString absolute = info.absoluteFilePath();

        if (files_.contains(absolute)) {
            continue;
        }

        if (files_.size() >= MAX_FILES) {
            emit notice(tr("At most %n file(s) go with one message.", nullptr, MAX_FILES));
            break;
        }

        files_.push_back(absolute);
    }

    rebuild_files();
    update_state();
}

void Composer::start_edit(const QString& message_id, const QString& content, int revision)
{
    if (!editing()) {
        stashed_draft_ = to_wire(edit_->toPlainText());
        stashed_files_ = files_;
        files_.clear();
    }

    editing_id_ = message_id;
    editing_revision_ = revision;
    editing_original_ = content;

    loading_ = true;
    edit_->setPlainText(from_wire(content));
    edit_->moveCursor(QTextCursor::End);
    loading_ = false;

    rebuild_files();
    update_state();
    edit_->setFocus();
}

void Composer::cancel_edit()
{
    if (!editing()) {
        return;
    }

    editing_id_.clear();
    editing_revision_ = 0;
    editing_original_.clear();
    files_ = std::exchange(stashed_files_, { });

    loading_ = true;
    edit_->setPlainText(from_wire(std::exchange(stashed_draft_, { })));
    edit_->moveCursor(QTextCursor::End);
    loading_ = false;

    rebuild_files();
    update_state();
}

bool Composer::editing() const noexcept
{
    return !editing_id_.isEmpty();
}

QString Composer::editing_id() const
{
    return editing_id_;
}

void Composer::start_reply(const QString& message_id, const QString& author, const QColor& author_color)
{
    if (editing()) {
        return;
    }

    reply_id_ = message_id;

    QString name = (QStringLiteral("@") + author).toHtmlEscaped();
    QString color = author_color.isValid() ? author_color.name() : palette().color(QPalette::Text).name();
    reply_label_->setText(tr("Replying to %1").arg(QStringLiteral("<b style=\"color: %1\">%2</b>").arg(color, name)));

    update_state();
    edit_->setFocus();
}

void Composer::cancel_reply()
{
    reply_id_.clear();
    update_state();
}

QString Composer::reply_id() const
{
    return reply_id_;
}

int Composer::field_height() const
{
    QMargins margins = box_->layout()->contentsMargins();
    return edit_->line_height() + margins.top() + margins.bottom() + 2 * static_cast<const QFrame*>(box_)->frameWidth();
}

void Composer::set_bottom_margin(int margin)
{
    QMargins margins = layout()->contentsMargins();
    margins.setBottom(margin);
    layout()->setContentsMargins(margins);
}

QString Composer::to_wire(const QString& text) const
{
    if (!text.contains(u'@')) {
        return text;
    }

    if (!wire_names_) {
        // Longest names first, so "@Lena M" wins over "@Lena"; picked names over others like them.
        QList<QPair<QString, QString>> names;

        for (auto it = picked_.begin(); it != picked_.end(); ++it) {
            names.push_back({ it.key(), it.value() });
        }

        for (auto it = members_.begin(); it != members_.end(); ++it) {
            if (!picked_.contains(it.key())) {
                names.push_back({ it.key(), it.value() });
            }
        }

        std::ranges::stable_sort(names, [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
        wire_names_ = std::move(names);
    }

    const auto& names = *wire_names_;
    QString wire;
    qsizetype i = 0;

    while (i < text.size()) {
        bool starts = text[i] == u'@' && (i == 0 || !word_character(text[i - 1]));
        bool replaced = false;

        if (starts) {
            for (const auto& [name, id] : names) {
                qsizetype end = i + 1 + name.size();

                if (QStringView { text }.mid(i + 1, name.size()) == name && (end >= text.size() || !word_character(text[end]))) {
                    wire += QStringLiteral("<@") + id + QStringLiteral(">");
                    i = end;
                    replaced = true;
                    break;
                }
            }
        }

        if (!replaced) {
            wire += text[i];
            ++i;
        }
    }

    return wire;
}

QString Composer::from_wire(const QString& content)
{
    static const QRegularExpression MENTION { QStringLiteral("<@([0-9A-Za-z-]{1,64})>") };

    QString text;
    qsizetype from = 0;

    for (const auto& match : MENTION.globalMatch(content)) {
        auto name = names_by_id_.find(match.captured(1));

        // Unknown members stay as they were, so editing keeps the mention.
        if (name == names_by_id_.end()) {
            continue;
        }

        text += content.mid(from, match.capturedStart() - from);
        text += QStringLiteral("@") + *name;
        picked_.insert(*name, match.captured(1));
        wire_names_.reset();
        from = match.capturedEnd();
    }

    text += content.mid(from);
    return text;
}

bool Composer::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == edit_ && (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut)) {
        box_->setProperty("focused", event->type() == QEvent::FocusIn);
        box_->style()->unpolish(box_);
        box_->style()->polish(box_);
    }

    if (watched == edit_ && event->type() == QEvent::FocusOut) {
        hide_completions();
    }

    // The wheel scrolls the row of files sideways.
    if (watched == files_box_->viewport() && event->type() == QEvent::Wheel) {
        auto* wheel = static_cast<QWheelEvent*>(event);
        QScrollBar* bar = files_box_->horizontalScrollBar();
        int delta = wheel->angleDelta().x() != 0 ? wheel->angleDelta().x() : wheel->angleDelta().y();
        bar->setValue(bar->value() - delta / 2);
        return true;
    }

    if (completions_->isVisible() && (watched == box_ || watched == completions_window_)
        && (event->type() == QEvent::Resize || event->type() == QEvent::Move)) {
        place_completions();
    }

    if (watched != edit_ || event->type() != QEvent::KeyPress) {
        return QWidget::eventFilter(watched, event);
    }

    auto* key = static_cast<QKeyEvent*>(event);
    bool plain = (key->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier;

    if (completions_->isVisible() && plain) {
        switch (key->key()) {
        case Qt::Key_Up:
            completions_->move_current(-1);
            return true;
        case Qt::Key_Down:
            completions_->move_current(1);
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Tab:
            if (const Completion* current = completions_->current_completion()) {
                pick(*current);
            }

            hide_completions();
            return true;
        case Qt::Key_Escape:
            hide_completions();
            return true;
        default:
            break;
        }
    }

    switch (key->key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        // Shift+Enter (or any other modifier) is a new line.
        if (plain) {
            submit();
            return true;
        }

        if (key->modifiers() & Qt::ShiftModifier) {
            edit_->textCursor().insertText(QStringLiteral("\n"));
            return true;
        }

        break;
    case Qt::Key_Escape:
        if (editing()) {
            cancel_edit();
            return true;
        }

        if (!reply_id_.isEmpty()) {
            cancel_reply();
            return true;
        }

        break;
    case Qt::Key_Up:
        if (plain && !editing() && edit_->document()->isEmpty()) {
            emit edit_last_requested();
            return true;
        }

        break;
    default:
        break;
    }

    return QWidget::eventFilter(watched, event);
}

void Composer::hideEvent(QHideEvent* event)
{
    hide_completions();
    QWidget::hideEvent(event);
}

void Composer::submit()
{
    // No permission to send here.
    if (!box_->isVisibleTo(this)) {
        return;
    }

    QString text = edit_->toPlainText();

    // Trailing blanks are dropped; leading ones may be indentation.
    while (!text.isEmpty() && text.back().isSpace()) {
        text.chop(1);
    }

    QString wire = to_wire(text);
    qsizetype length = wire.toUcs4().size();

    if (length > MAX_LENGTH) {
        emit notice(tr("The message is %n character(s) too long.", nullptr, static_cast<int>(length - MAX_LENGTH)));
        return;
    }

    if (editing()) {
        if (text.trimmed().isEmpty()) {
            emit notice(tr("A message cannot be empty. To remove it, delete it instead."));
            return;
        }

        if (wire != editing_original_) {
            emit edit_requested(editing_id_, wire, editing_revision_);
        }

        cancel_edit();
        return;
    }

    if (text.trimmed().isEmpty() && files_.isEmpty()) {
        return;
    }

    emit send_requested(text.trimmed().isEmpty() ? QString { } : wire, files_, std::exchange(reply_id_, { }));

    files_.clear();
    rebuild_files();
    edit_->clear();
    update_state();
}

void Composer::update_state()
{
    qsizetype remaining = MAX_LENGTH - to_wire(edit_->toPlainText()).toUcs4().size();

    counter_->setText(QString::number(remaining));
    counter_->setVisible(remaining < COUNTER_FROM);
    counter_->setToolTip(remaining < 0 ? tr("Too long by %n character(s)", nullptr, static_cast<int>(-remaining))
                                       : tr("%n character(s) left", nullptr, static_cast<int>(remaining)));

    QPalette palette = counter_->palette();

    if (QColor muted = this->palette().color(QPalette::PlaceholderText); palette.color(QPalette::WindowText) != muted) {
        palette.setColor(QPalette::WindowText, muted);
        counter_->setPalette(palette);
    }

    if (bool over = remaining < 0; counter_->property("over").toBool() != over) {
        counter_->setProperty("over", over);
        counter_->style()->unpolish(counter_);
        counter_->style()->polish(counter_);
    }

    editing_bar_->setVisible(editing());

    bool replying = !reply_id_.isEmpty() && !editing();
    reply_bar_->setVisible(replying);

    if (box_->property("replying").toBool() != replying) {
        box_->setProperty("replying", replying);
        box_->style()->unpolish(box_);
        box_->style()->polish(box_);
    }

    attach_->setEnabled(!editing() && files_.size() < MAX_FILES);
    files_box_->setVisible(!files_.isEmpty());
}

void Composer::update_completion()
{
    if (update_mention_completion()) {
        return;
    }

    update_shortcode_completion();
}

bool Composer::update_mention_completion()
{
    static constexpr qsizetype MAX_SUGGESTIONS = CompletionPanel::MAX_ROWS;

    QTextCursor cursor = edit_->textCursor();
    QString before = cursor.block().text().left(cursor.positionInBlock());
    qsizetype at = before.lastIndexOf(u'@');

    // "@" at the start of a word, and no space typed since.
    bool mention = at >= 0 && (at == 0 || !word_character(before[at - 1])) && std::ranges::none_of(QStringView { before }.sliced(at + 1), [](QChar c) { return c.isSpace(); });

    if (!mention) {
        return false;
    }

    if (cursor.hasSelection()) {
        hide_completions();
        return true;
    }

    QString query = before.mid(at + 1);

    // Display names first, then usernames; prefixes before the rest.
    struct Ranked {
        int rank;
        const Suggestion* member;
    };

    std::vector<Ranked> ranked;

    for (const Suggestion& member : suggestions_) {
        bool has_username = !member.username.isEmpty();
        int rank = -1;

        if (member.name.startsWith(query, Qt::CaseInsensitive)) {
            rank = 0;
        } else if (has_username && member.username.startsWith(query, Qt::CaseInsensitive)) {
            rank = 1;
        } else if (member.name.contains(query, Qt::CaseInsensitive)) {
            rank = 2;
        } else if (has_username && member.username.contains(query, Qt::CaseInsensitive)) {
            rank = 3;
        }

        if (rank >= 0) {
            ranked.push_back({ rank, &member });
        }
    }

    std::ranges::stable_sort(ranked, [](const Ranked& a, const Ranked& b) {
        if (a.rank != b.rank) {
            return a.rank < b.rank;
        }

        return QString::compare(a.member->name, b.member->name, Qt::CaseInsensitive) < 0;
    });

    std::vector<Completion> entries;

    for (const Ranked& item : ranked) {
        if (static_cast<qsizetype>(entries.size()) == MAX_SUGGESTIONS) {
            break;
        }

        const Suggestion& member = *item.member;
        Completion entry;
        entry.value = member.name;
        entry.label = member.name;
        entry.detail = member.username == member.name ? QString { } : member.username;
        entry.key = member.id;
        entry.issuer = member.issuer;
        entry.avatar = member.avatar;
        entry.self = member.self;
        entries.push_back(std::move(entry));
    }

    if (entries.empty()) {
        hide_completions();
        return true;
    }

    completing_mention_ = true;
    show_completions(tr("Members"), std::move(entries));

    return true;
}

void Composer::update_shortcode_completion()
{
    QTextCursor cursor = edit_->textCursor();
    bool typed_colon = std::exchange(colon_typed_, false);

    if (cursor.hasSelection()) {
        hide_completions();
        return;
    }

    std::optional<emoji::Typed> typed = emoji::typed_shortcode(QStringView { edit_->toPlainText() }.first(cursor.position()));

    if (!typed) {
        hide_completions();
        return;
    }

    if (typed->closed) {
        hide_completions();

        if (typed_colon) {
            convert_shortcode();
        }

        return;
    }

    // Shorter names first: they are the nearer to what was typed.
    std::vector<Completion> entries;

    for (const emoji::ShortcodeEntry& entry : emoji::shortcodes_starting_with(typed->name)) {
        Completion completion;
        completion.value = QString::fromUtf8(entry.shortcode.data(), static_cast<qsizetype>(entry.shortcode.size()));
        completion.label = QStringLiteral(":%1:").arg(completion.value);
        completion.emoji = emoji::find_shortcode(completion.value);

        if (completion.emoji != nullptr) {
            completion.detail = QString::fromUtf8(completion.emoji->name.data(), static_cast<qsizetype>(completion.emoji->name.size()));
        }

        entries.push_back(std::move(completion));
    }

    std::ranges::stable_sort(entries, [](const Completion& a, const Completion& b) { return a.value.size() < b.value.size(); });

    if (entries.size() > CompletionPanel::MAX_ROWS) {
        entries.resize(CompletionPanel::MAX_ROWS);
    }

    if (entries.empty()) {
        hide_completions();
        return;
    }

    completing_mention_ = false;
    show_completions(tr("Emoji matching :%1").arg(typed->name), std::move(entries));
}

void Composer::show_completions(const QString& caption, std::vector<Completion> entries)
{
    QWidget* top = window();

    if (completions_->parentWidget() != top) {
        completions_->setParent(top);
    }

    if (completions_window_ != top) {
        if (completions_window_) {
            completions_window_->removeEventFilter(this);
        }

        completions_window_ = top;
        top->installEventFilter(this);
    }

    completions_->set_completions(caption, std::move(entries));
    place_completions();
    completions_->show();
    completions_->raise();
}

void Composer::hide_completions()
{
    completing_mention_ = false;
    completions_->hide();
}

void Composer::place_completions()
{
    QWidget* top = completions_->parentWidget();

    if (top == nullptr || !box_->isVisible()) {
        return;
    }

    QPoint origin = box_->mapTo(top, QPoint { 0, 0 });
    int height = completions_->sizeHint().height();

    completions_->setGeometry(origin.x(), origin.y() - height - 4, box_->width(), height);
}

void Composer::pick(const Completion& completion)
{
    if (completing_mention_) {
        complete(completion.value, completion.key);
    } else {
        complete_shortcode(completion.value);
    }

    hide_completions();
    edit_->setFocus();
}

void Composer::complete(const QString& name, const QString& id)
{
    QTextCursor cursor = edit_->textCursor();
    QString before = cursor.block().text().left(cursor.positionInBlock());
    qsizetype at = before.lastIndexOf(u'@');

    if (at < 0) {
        return;
    }

    // Positions count UTF-16 units, like `at`; moving left would count whole characters.
    cursor.setPosition(cursor.block().position() + static_cast<int>(at), QTextCursor::KeepAnchor);
    cursor.insertText(QStringLiteral("@") + name + QStringLiteral(" "));
    edit_->setTextCursor(cursor);

    picked_.insert(name, id);
    wire_names_.reset();
}

void Composer::complete_shortcode(const QString& name)
{
    const emoji::Emoji* found = emoji::find_shortcode(name);
    QTextCursor cursor = edit_->textCursor();
    std::optional<emoji::Typed> typed = emoji::typed_shortcode(QStringView { edit_->toPlainText() }.first(cursor.position()));

    if (found == nullptr || !typed || typed->closed) {
        return;
    }

    cursor.setPosition(static_cast<int>(typed->start), QTextCursor::KeepAnchor);
    cursor.insertText(emoji::text(*found));
    edit_->setTextCursor(cursor);
}

void Composer::convert_shortcode()
{
    QTextCursor cursor = edit_->textCursor();
    std::optional<emoji::Typed> typed = emoji::typed_shortcode(QStringView { edit_->toPlainText() }.first(cursor.position()));

    if (!typed || !typed->closed) {
        return;
    }

    if (const emoji::Emoji* found = emoji::find_shortcode(typed->name)) {
        cursor.setPosition(static_cast<int>(typed->start), QTextCursor::KeepAnchor);
        cursor.insertText(emoji::text(*found));
        edit_->setTextCursor(cursor);
    }
}

void Composer::remove_file(const QString& path)
{
    files_.removeAll(path);
    rebuild_files();
    update_state();
    edit_->setFocus();
}

void Composer::open_emoji_picker()
{
    if (emoji_picker_ == nullptr) {
        emoji_picker_ = new EmojiPicker { this };

        connect(emoji_picker_, &EmojiPicker::chosen, this, [this](const QString& text, bool keep_open) {
            edit_->insertPlainText(text);

            if (!keep_open) {
                edit_->setFocus();
            }
        });
    }

    emoji_picker_->open_at(emoji_button_->mapToGlobal(QPoint { emoji_button_->width() - emoji_picker_->width(), -4 }));
}

void Composer::rebuild_files()
{
    while (QLayoutItem* item = files_layout_->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            widget->deleteLater();
        }

        delete item;
    }

    for (const QString& path : files_) {
        auto* card = new AttachmentCard { path, files_box_->widget() };

        connect(card->remove_button(), &QToolButton::clicked, this, [this, path] { remove_file(path); });
        connect(card->view_button(), &QToolButton::clicked, this, [this, card, path] {
            emit picture_requested({ { }, card->name(), path, card->image_size(), { } });
        });

        files_layout_->addWidget(card);
    }

    files_layout_->addStretch();
    fit_files();
}

void Composer::fit_files()
{
    QScrollBar* bar = files_box_->horizontalScrollBar();
    // A card added to a row already showing is not shown yet, and its layout item has no size until it is.
    QWidget* card = files_layout_->count() > 1 ? files_layout_->itemAt(0)->widget() : nullptr;
    int cards = card != nullptr ? card->height() : 0;
    int scrolling = bar->maximum() > bar->minimum() ? bar->sizeHint().height() : 0;
    files_box_->setFixedHeight(cards + scrolling);
}

} // namespace binguschat::ui
