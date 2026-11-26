// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "settings_dialog.hpp"
#include "style.hpp"

#include "avatar.hpp"
#include "avatar_cropper.hpp"
#include "notifications.hpp"

#include <QBuffer>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QLocale>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QStyle>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <optional>

namespace binguschat::ui {

namespace {

    // The ID server's limits (ID spec §2 and §10).
    constexpr int MAX_DISPLAY_NAME = 64;
    constexpr int MAX_BIO = 300;
    constexpr qsizetype MAX_AVATAR_BYTES = 5 * 1024 * 1024;
    constexpr int AVATAR_SIDE = 1024;
    constexpr int MIN_PASSWORD = 8;

    constexpr int PAGE_ROLE = Qt::UserRole + 1;
    constexpr int SESSION_ROLE = Qt::UserRole + 2;

    // Sidebar entries that are not pages.
    constexpr int LOG_OUT = -1;

    QLabel* plain_label(const QString& text, QWidget* parent)
    {
        auto* label = new QLabel { text, parent };
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        return label;
    }

    QLabel* muted_label(const QString& text, QWidget* parent)
    {
        QLabel* label = plain_label(text, parent);
        label->setForegroundRole(QPalette::PlaceholderText);
        return label;
    }

    QLabel* heading(const QString& text, QWidget* parent, double scale = 1.0)
    {
        QLabel* label = plain_label(text, parent);
        QFont font = label->font();
        font = bold_font(font);
        font = scaled_font(font, scale);
        label->setFont(font);
        return label;
    }

    // A section's caption, small and upper-case, like the sidebar's.
    QLabel* caption(const QString& text, QWidget* parent)
    {
        QLabel* label = muted_label(text.toUpper(), parent);
        QFont font = label->font();
        font = bold_font(font);
        font = scaled_font(font, 0.85);
        label->setFont(font);
        return label;
    }

    QFrame* rule(QWidget* parent)
    {
        auto* line = new QFrame { parent };
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Sunken);
        return line;
    }

    // Each page scrolls on its own, with its title on top.
    QWidget* titled_page(const QString& title, QWidget* content, QWidget* parent)
    {
        auto* scroll = new QScrollArea { parent };
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);

        auto* inner = new QWidget { scroll };
        auto* layout = new QVBoxLayout { inner };
        layout->setContentsMargins(40, 24, 40, 32);
        layout->setSpacing(16);
        layout->addWidget(heading(title, inner, 1.4));
        layout->addWidget(content);
        layout->addStretch();

        scroll->setWidget(inner);
        return scroll;
    }

    // A row of the account's details: what it is, its value, and buttons at the right.
    QWidget* detail_row(const QString& name, QLabel* value, std::initializer_list<QPushButton*> buttons, QWidget* parent)
    {
        auto* row = new QWidget { parent };
        auto* text = new QVBoxLayout;
        text->setSpacing(2);
        text->addWidget(caption(name, row));
        text->addWidget(value);

        auto* layout = new QHBoxLayout { row };
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addLayout(text, 1);

        for (QPushButton* button : buttons) {
            button->setParent(row);
            layout->addWidget(button, 0, Qt::AlignVCenter);
        }

        return row;
    }

    QString date_text(const QDateTime& time)
    {
        return QLocale {}.toString(time.toLocalTime(), QLocale::ShortFormat);
    }

    // Sidebar rows with room at the sides, and the selection inset from the edges, like the main
    // window's channel list.
    class InsetDelegate : public QStyledItemDelegate {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;

        void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            QStyleOptionViewItem inset = option;
            inset.rect.adjust(8, 1, -8, -1);
            inset.rect.setLeft(inset.rect.left() + 4);
            QStyledItemDelegate::paint(painter, inset, index);
        }
    };

    // A modal child of the settings, which signing out destroys even while the child runs.
    template <typename Dialog>
    class Child {
    public:
        explicit Child(Dialog* dialog)
            : dialog_ { dialog }
        {
        }

        Child(const Child&) = delete;
        Child& operator=(const Child&) = delete;

        ~Child()
        {
            delete dialog_.data();
        }

        Dialog* operator->() const
        {
            return dialog_.data();
        }

        // Empty when the child was destroyed while it ran; then the settings are gone too.
        std::optional<int> exec()
        {
            int result = dialog_->exec();
            return dialog_ ? std::optional { result } : std::nullopt;
        }

    private:
        QPointer<Dialog> dialog_;
    };

} // namespace

std::expected<QImage, QString> read_avatar(const QString& path)
{
    QImageReader reader { path };
    reader.setAutoTransform(true);

    if (reader.supportsAnimation() && reader.imageCount() > 1) {
        return std::unexpected { SettingsDialog::tr("Animated pictures are not supported.") };
    }

    QImage image = reader.read();

    if (image.isNull()) {
        return std::unexpected { SettingsDialog::tr("Could not read the picture: %1").arg(reader.errorString()) };
    }

    return image;
}

std::expected<PreparedAvatar, QString> encode_avatar(QImage image)
{
    // The ID server takes square pictures only: keep the middle of anything else.
    int side = std::min(image.width(), image.height());

    if (image.width() != image.height()) {
        image = image.copy((image.width() - side) / 2, (image.height() - side) / 2, side, side);
    }

    if (side > AVATAR_SIDE) {
        image = image.scaled(AVATAR_SIDE, AVATAR_SIDE, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }

    PreparedAvatar prepared { { }, QStringLiteral("image/png") };
    QBuffer buffer { &prepared.image };
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");

    if (prepared.image.size() > MAX_AVATAR_BYTES) {
        prepared.image.clear();
        buffer.seek(0);
        image.convertToFormat(QImage::Format_RGB32).save(&buffer, "JPEG", 90);
        prepared.content_type = QStringLiteral("image/jpeg");
    }

    if (prepared.image.isEmpty() || prepared.image.size() > MAX_AVATAR_BYTES) {
        return std::unexpected { SettingsDialog::tr("The picture is too large, even made smaller.") };
    }

    return prepared;
}

std::expected<PreparedAvatar, QString> prepare_avatar(const QString& path)
{
    return read_avatar(path).and_then(encode_avatar);
}

QString masked_email(const QString& email)
{
    qsizetype at = email.indexOf(u'@');

    if (at <= 0) {
        return email;
    }

    // A fixed number of dots: the length of the name is not shown either.
    return email.left(1) + QString { 4, QChar { 0x2022 } } + email.mid(at);
}

AccountForm::AccountForm(Bridge& bridge, const QString& title, const QString& explanation, QWidget* parent)
    : QDialog { parent }
    , bridge_ { bridge }
{
    setWindowTitle(title);
    setMinimumWidth(420);

    fields_ = new QWidget { this };
    auto* form = new QFormLayout { fields_ };
    form->setContentsMargins(0, 0, 0, 0);

    error_ = plain_label({ }, this);
    error_->setObjectName("form_error");
    error_->hide();

    auto* buttons = new QDialogButtonBox { QDialogButtonBox::Cancel, this };
    submit_ = buttons->addButton(QDialogButtonBox::Ok);
    submit_->setObjectName("form_submit");

    auto* layout = new QVBoxLayout { this };
    layout->addWidget(heading(title, this, 1.2));

    if (!explanation.isEmpty()) {
        layout->addWidget(muted_label(explanation, this));
    }

    layout->addWidget(fields_);
    layout->addWidget(error_);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(submit_, &QPushButton::clicked, this, &AccountForm::send);

    connect(&bridge_, &Bridge::account_action_done, this, [this](quint64 request, const QString& code, bool email_sent) {
        if (request != 0 && request == request_) {
            request_ = 0;
            recovery_code_ = code;
            email_sent_ = email_sent;
            accept();
        }
    });

    connect(&bridge_, &Bridge::account_action_failed, this, [this](quint64 request, const QString& message) {
        if (request == 0 || request != request_) {
            return;
        }

        request_ = 0;
        error_->setText(message);
        error_->show();
        fields_->setEnabled(true);
        submit_->setEnabled(true);

        // Most refusals are the password: it is the field to fix.
        if (auto fields = fields_->findChildren<QLineEdit*>(); !fields.isEmpty()) {
            fields.back()->setFocus();
            fields.back()->selectAll();
        }
    });
}

QLineEdit* AccountForm::add_field(const QString& label, bool secret, const QString& initial)
{
    auto* field = new QLineEdit { initial, fields_ };
    field->setEchoMode(secret ? QLineEdit::Password : QLineEdit::Normal);
    static_cast<QFormLayout*>(fields_->layout())->addRow(label, field);
    return field;
}

void AccountForm::set_submit(const QString& label, std::function<QString()> validate, std::function<quint64()> submit)
{
    submit_->setText(label);
    validate_ = std::move(validate);
    send_ = std::move(submit);
}

QString AccountForm::recovery_code() const
{
    return recovery_code_;
}

bool AccountForm::email_sent() const
{
    return email_sent_;
}

QString AccountForm::error() const
{
    return error_->isHidden() ? QString { } : error_->text();
}

void AccountForm::send()
{
    if (request_ != 0) {
        return;
    }

    if (QString problem = validate_ ? validate_() : QString { }; !problem.isEmpty()) {
        error_->setText(problem);
        error_->show();
        return;
    }

    request_ = send_();

    if (request_ == 0) {
        error_->setText(tr("Binguschat is busy. Try again."));
        error_->show();
        return;
    }

    // Waiting for the ID server.
    error_->hide();
    fields_->setEnabled(false);
    submit_->setEnabled(false);
}

bool ask_to_sign_out(QWidget* parent)
{
    QMessageBox box { QMessageBox::Question, SettingsDialog::tr("Log Out"), SettingsDialog::tr("Log out of Binguschat on this device?"),
        QMessageBox::Cancel, parent };
    box.setObjectName("confirm_sign_out");
    box.setInformativeText(SettingsDialog::tr("You leave every guild on this device too. Your guilds keep your membership: sign in and "
                                              "join them again to come back. Unsent messages and drafts on this device are deleted."));

    QPushButton* confirm = box.addButton(SettingsDialog::tr("Log Out"), QMessageBox::DestructiveRole);
    confirm->setObjectName("confirm_sign_out_button");
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();

    return box.clickedButton() == confirm;
}

void show_recovery_code(QWidget* parent, const QString& code, const QString& intro)
{
    auto* dialog = new QDialog { parent };
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName("recovery_code_dialog");
    dialog->setWindowTitle(SettingsDialog::tr("Recovery Code"));
    dialog->setMinimumWidth(440);

    auto* field = new QLineEdit { code, dialog };
    field->setObjectName("recovery_code");
    field->setReadOnly(true);
    QFont mono = monospace_font();
    mono = scaled_font(mono, 1.2);
    field->setFont(mono);

    auto* copy = new QPushButton { SettingsDialog::tr("Copy"), dialog };
    QObject::connect(copy, &QPushButton::clicked, dialog, [code] { QGuiApplication::clipboard()->setText(code); });

    auto* row = new QHBoxLayout;
    row->addWidget(field, 1);
    row->addWidget(copy);

    auto* buttons = new QDialogButtonBox { QDialogButtonBox::Close, dialog };
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);

    auto* layout = new QVBoxLayout { dialog };
    layout->addWidget(heading(SettingsDialog::tr("Your new recovery code"), dialog, 1.2));
    layout->addWidget(plain_label(intro, dialog));
    layout->addLayout(row);
    layout->addWidget(muted_label(SettingsDialog::tr("Keep it somewhere safe, apart from your password: it is shown only this once. "
                                                     "With it you can get back into your account if you forget the password."),
        dialog));
    layout->addWidget(buttons);

    dialog->open();
}

SettingsDialog::SettingsDialog(Bridge& bridge, const AccountInfo& account, ThemeMode theme, bool member_list, NotificationCenter* notifications,
    QWidget* parent)
    : QDialog { parent }
    , bridge_ { bridge }
    , notifications_ { notifications }
{
    setWindowTitle(tr("Settings"));
    setObjectName("settings");
    resize(920, 640);
    setSizeGripEnabled(true);

    // Left: the account, then the sections, then Log Out. Like the main window's side columns.
    auto* side = new QWidget { this };
    side->setObjectName("settings_side");
    side->setAttribute(Qt::WA_StyledBackground);
    side->setFixedWidth(230);

    auto* who = new QWidget { side };
    side_avatar_ = new AvatarWidget { 40, who };
    side_name_ = heading({ }, who);
    side_name_->setWordWrap(false);

    auto* edit_profile = new QToolButton { who };
    edit_profile->setText(tr("Edit Profile"));
    edit_profile->setAutoRaise(true);
    edit_profile->setForegroundRole(QPalette::PlaceholderText);

    auto* who_text = new QVBoxLayout;
    who_text->setSpacing(0);
    who_text->addWidget(side_name_);
    who_text->addWidget(edit_profile, 0, Qt::AlignLeft);

    auto* who_layout = new QHBoxLayout { who };
    who_layout->setContentsMargins(12, 12, 12, 8);
    who_layout->addWidget(side_avatar_);
    who_layout->addLayout(who_text, 1);

    sections_ = new QListWidget { side };
    sections_->setObjectName("sections");
    sections_->setItemDelegate(new InsetDelegate { sections_ });
    sections_->setFrameShape(QFrame::NoFrame);
    sections_->viewport()->setBackgroundRole(QPalette::Window);

    QFont section_font = sections_->font();
    section_font = bold_font(section_font);
    section_font = scaled_font(section_font, 0.8);

    auto add_caption = [&](const QString& text) {
        auto* item = new QListWidgetItem { text.toUpper(), sections_ };
        item->setFlags(Qt::NoItemFlags);
        item->setFont(section_font);
        item->setSizeHint({ 0, 30 });
    };

    auto add_section = [&](const QString& text, int value) {
        auto* item = new QListWidgetItem { text, sections_ };
        item->setData(PAGE_ROLE, value);
        item->setSizeHint({ 0, 30 });
        return item;
    };

    add_caption(tr("User Settings"));
    add_section(tr("My Account"), static_cast<int>(Page::ACCOUNT));
    add_section(tr("Profile"), static_cast<int>(Page::PROFILE));
    add_section(tr("Devices"), static_cast<int>(Page::DEVICES));
    add_caption(tr("App Settings"));
    add_section(tr("Appearance"), static_cast<int>(Page::APPEARANCE));
    add_section(tr("Notifications"), static_cast<int>(Page::NOTIFICATIONS));

    auto* spacer = new QListWidgetItem { sections_ };
    spacer->setFlags(Qt::NoItemFlags);
    spacer->setSizeHint({ 0, 12 });

    log_out_ = add_section(tr("Log Out"), LOG_OUT);

    auto* side_layout = new QVBoxLayout { side };
    side_layout->setContentsMargins(0, 0, 0, 0);
    side_layout->setSpacing(0);
    side_layout->addWidget(who);
    side_layout->addWidget(rule(side));
    side_layout->addWidget(sections_, 1);

    // Right: the page, on the window's content tone.
    auto* content = new QWidget { this };
    content->setAutoFillBackground(true);
    content->setBackgroundRole(QPalette::Base);

    pages_ = new QStackedWidget { content };
    pages_->addWidget(build_account_page());
    pages_->addWidget(build_profile_page());
    pages_->addWidget(build_devices_page());
    pages_->addWidget(build_appearance_page());
    pages_->addWidget(build_notifications_page());

    // The window's own title bar closes it (and Escape); the page needs no button of its own.
    auto* content_layout = new QHBoxLayout { content };
    content_layout->setContentsMargins(0, 0, 0, 0);
    content_layout->addWidget(pages_);

    auto* line = new QFrame { this };
    line->setFrameShape(QFrame::VLine);
    line->setFrameShadow(QFrame::Sunken);

    auto* layout = new QHBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(side);
    layout->addWidget(line);
    layout->addWidget(content, 1);

    apply_error_colors();

    connect(edit_profile, &QToolButton::clicked, this, [this] { show_page(Page::PROFILE); });

    connect(sections_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* current, QListWidgetItem* previous) {
        if (current == nullptr) {
            return;
        }

        int value = current->data(PAGE_ROLE).toInt();

        // Log Out is an action: the selection goes back to the page that was showing.
        if (value == LOG_OUT) {
            QSignalBlocker blocker { sections_ };
            sections_->setCurrentItem(previous);
            confirm_sign_out();
            return;
        }

        pages_->setCurrentIndex(value);

        if (static_cast<Page>(value) == Page::DEVICES && sessions_request_ == 0) {
            load_sessions();
        }
    });

    connect(&bridge_, &Bridge::sessions_listed, this, [this](quint64 request, const QList<IdSessionRow>& sessions) {
        if (request == sessions_request_) {
            sessions_request_ = 0;
            show_sessions(sessions);
        }
    });

    connect(&bridge_, &Bridge::account_action_done, this, [this](quint64 request, const QString&, bool) {
        if (request != 0 && request == profile_request_) {
            profile_request_ = 0;
            profile_status_->setText(tr("Saved."));
            update_profile_buttons();
        } else if (request != 0 && request == end_request_) {
            end_request_ = 0;
            load_sessions();
        }
    });

    connect(&bridge_, &Bridge::account_action_failed, this, [this](quint64 request, const QString& message) {
        if (request != 0 && request == profile_request_) {
            profile_request_ = 0;
            profile_status_->setText(message);
            update_profile_buttons();
        } else if (request != 0 && (request == sessions_request_ || request == end_request_)) {
            sessions_request_ = 0;
            end_request_ = 0;
            sessions_status_->setText(message);
            sessions_status_->show();
        }
    });

    // Appearance follows the dialog's choices right away, like the View menu.
    QAbstractButton* selected = themes_->button(static_cast<int>(theme));

    if (selected != nullptr) {
        selected->setChecked(true);
    }

    member_list_->setChecked(member_list);

    connect(themes_, &QButtonGroup::idClicked, this, [this](int id) { emit theme_chosen(static_cast<ThemeMode>(id)); });
    connect(member_list_, &QCheckBox::toggled, this, &SettingsDialog::member_list_chosen);

    set_account(account);
    show_page(Page::ACCOUNT);
}

void SettingsDialog::set_account(const AccountInfo& account)
{
    bool profile_unchanged = display_name_->text() == account_.display_name && bio_->toPlainText() == account_.bio;
    account_ = account;

    side_avatar_->set_avatar(account.avatar_file, account.name(), account.id);
    side_name_->setText(account.name());

    card_avatar_->set_avatar(account.avatar_file, account.name(), account.id);
    card_name_->setText(account.name());
    card_handle_->setText(QStringLiteral("@") + account.username);
    display_name_value_->setText(account.display_name.isEmpty() ? tr("Not set") : account.display_name);
    username_value_->setText(account.username);

    QString email = email_shown_ ? account.email : masked_email(account.email);

    if (account.activation_pending || !account.email_verified) {
        email += tr(" (not verified)");
    }

    email_value_->setText(email);
    email_reveal_->setText(email_shown_ ? tr("Hide") : tr("Show"));

    profile_avatar_->set_avatar(account.avatar_file, account.name(), account.id);
    remove_avatar_->setEnabled(profile_avatar_->has_picture() || !account.avatar_file.isEmpty());

    // What the user is typing stays; an untouched form shows the account as it is now.
    if (profile_unchanged) {
        reset_profile();
    }

    update_profile_buttons();
}

void SettingsDialog::show_page(Page page)
{
    for (int row = 0; row < sections_->count(); ++row) {
        QListWidgetItem* item = sections_->item(row);

        if ((item->flags() & Qt::ItemIsSelectable) && item->data(PAGE_ROLE).toInt() == static_cast<int>(page)) {
            sections_->setCurrentItem(item);
        }
    }

    pages_->setCurrentIndex(static_cast<int>(page));
}

SettingsDialog::Page SettingsDialog::page() const
{
    return static_cast<Page>(pages_->currentIndex());
}

void SettingsDialog::changeEvent(QEvent* event)
{
    QDialog::changeEvent(event);

    if (event->type() == QEvent::PaletteChange) {
        apply_error_colors();
    }
}

void SettingsDialog::apply_error_colors()
{
    log_out_->setForeground(error_color());

    QPalette palette = delete_account_->palette();
    palette.setColor(QPalette::ButtonText, error_color());
    delete_account_->setPalette(palette);
}

void SettingsDialog::confirm_sign_out()
{
    if (ask_to_sign_out(this)) {
        bridge_.sign_out();
    }
}

QWidget* SettingsDialog::build_account_page()
{
    auto* content = new QWidget { this };

    // The card: who this is, and the way to change how others see it.
    auto* card = new QFrame { content };
    card->setObjectName("account_card");
    card->setFrameShape(QFrame::StyledPanel);
    card->setAutoFillBackground(true);
    card->setBackgroundRole(QPalette::AlternateBase);

    card_avatar_ = new AvatarWidget { 80, card };
    card_avatar_->setObjectName("account_avatar");
    card_name_ = heading({ }, card, 1.3);
    card_handle_ = muted_label({ }, card);

    auto* edit_profile = new QPushButton { tr("Edit Profile"), card };
    connect(edit_profile, &QPushButton::clicked, this, [this] { show_page(Page::PROFILE); });

    auto* names = new QVBoxLayout;
    names->setSpacing(2);
    names->addStretch();
    names->addWidget(card_name_);
    names->addWidget(card_handle_);
    names->addStretch();

    auto* card_top = new QHBoxLayout;
    card_top->setSpacing(16);
    card_top->addWidget(card_avatar_);
    card_top->addLayout(names, 1);
    card_top->addWidget(edit_profile, 0, Qt::AlignVCenter);

    display_name_value_ = plain_label({ }, card);
    username_value_ = plain_label({ }, card);
    email_value_ = plain_label({ }, card);
    email_value_->setObjectName("email_value");

    auto* edit_display_name = new QPushButton { tr("Edit") };
    auto* edit_username = new QPushButton { tr("Edit") };
    edit_username->setObjectName("edit_username");
    email_reveal_ = new QPushButton { tr("Show") };
    email_reveal_->setObjectName("reveal_email");
    email_reveal_->setFlat(true);
    auto* edit_email = new QPushButton { tr("Edit") };
    edit_email->setObjectName("edit_email");

    auto* details = new QFrame { card };
    details->setFrameShape(QFrame::StyledPanel);
    details->setAutoFillBackground(true);
    details->setBackgroundRole(QPalette::Base);

    auto* details_layout = new QVBoxLayout { details };
    details_layout->setContentsMargins(16, 12, 16, 12);
    details_layout->setSpacing(14);
    details_layout->addWidget(detail_row(tr("Display Name"), display_name_value_, { edit_display_name }, details));
    details_layout->addWidget(detail_row(tr("Username"), username_value_, { edit_username }, details));
    details_layout->addWidget(detail_row(tr("Email"), email_value_, { email_reveal_, edit_email }, details));

    auto* card_layout = new QVBoxLayout { card };
    card_layout->setContentsMargins(16, 16, 16, 16);
    card_layout->setSpacing(16);
    card_layout->addLayout(card_top);
    card_layout->addWidget(details);

    connect(edit_display_name, &QPushButton::clicked, this, [this] {
        show_page(Page::PROFILE);
        display_name_->setFocus();
    });

    connect(edit_username, &QPushButton::clicked, this, &SettingsDialog::edit_username);
    connect(edit_email, &QPushButton::clicked, this, &SettingsDialog::edit_email);

    connect(email_reveal_, &QPushButton::clicked, this, [this] {
        email_shown_ = !email_shown_;
        set_account(account_);
    });

    // Password and recovery.
    auto* change_password = new QPushButton { tr("Change Password…"), content };
    change_password->setObjectName("change_password");
    auto* new_code = new QPushButton { tr("Generate New Recovery Code…"), content };
    new_code->setObjectName("regenerate_recovery_code");

    connect(change_password, &QPushButton::clicked, this, &SettingsDialog::change_password);
    connect(new_code, &QPushButton::clicked, this, &SettingsDialog::regenerate_recovery_code);

    // Removal.
    auto* remove = new QPushButton { tr("Delete Account…"), content };
    delete_account_ = remove;
    remove->setObjectName("delete_account");
    connect(remove, &QPushButton::clicked, this, &SettingsDialog::delete_account);

    auto* layout = new QVBoxLayout { content };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    layout->addWidget(card);
    layout->addSpacing(8);
    layout->addWidget(rule(content));
    layout->addWidget(heading(tr("Password and Security"), content, 1.15));
    layout->addWidget(change_password, 0, Qt::AlignLeft);
    layout->addWidget(muted_label(tr("Changing your password signs you out on every device, this one included."), content));
    layout->addSpacing(8);
    layout->addWidget(caption(tr("Recovery Code"), content));
    layout->addWidget(muted_label(tr("Gets you back into your account if you forget your password. A new code replaces the old one."), content));
    layout->addWidget(new_code, 0, Qt::AlignLeft);
    layout->addSpacing(8);
    layout->addWidget(rule(content));
    layout->addWidget(heading(tr("Account Removal"), content, 1.15));
    layout->addWidget(muted_label(tr("Deleting your account cannot be undone. Your username is held for three months, then anyone may take it."), content));
    layout->addWidget(remove, 0, Qt::AlignLeft);

    return titled_page(tr("My Account"), content, this);
}

QWidget* SettingsDialog::build_profile_page()
{
    auto* content = new QWidget { this };

    profile_avatar_ = new AvatarWidget { 80, content };
    profile_avatar_->setObjectName("profile_avatar");

    auto* change_avatar = new QPushButton { tr("Change Avatar…"), content };
    change_avatar->setObjectName("change_avatar");
    remove_avatar_ = new QPushButton { tr("Remove Avatar"), content };
    remove_avatar_->setObjectName("remove_avatar");

    auto* avatar_buttons = new QVBoxLayout;
    avatar_buttons->addStretch();
    avatar_buttons->addWidget(change_avatar);
    avatar_buttons->addWidget(remove_avatar_);
    avatar_buttons->addStretch();

    auto* avatar_row = new QHBoxLayout;
    avatar_row->setSpacing(16);
    avatar_row->addWidget(profile_avatar_);
    avatar_row->addLayout(avatar_buttons);
    avatar_row->addStretch();

    display_name_ = new QLineEdit { content };
    display_name_->setObjectName("display_name");
    display_name_->setMaxLength(MAX_DISPLAY_NAME);

    bio_ = new QPlainTextEdit { content };
    bio_->setObjectName("bio");
    bio_->setTabChangesFocus(true);
    bio_->setFixedHeight(bio_->fontMetrics().lineSpacing() * 5 + 12);

    bio_count_ = muted_label({ }, content);
    bio_count_->setAlignment(Qt::AlignRight);

    profile_status_ = muted_label({ }, content);
    profile_status_->setObjectName("profile_status");

    reset_profile_ = new QPushButton { tr("Reset"), content };
    save_profile_ = new QPushButton { tr("Save Changes"), content };
    save_profile_->setObjectName("save_profile");
    save_profile_->setDefault(true);

    auto* buttons = new QHBoxLayout;
    buttons->addWidget(profile_status_, 1);
    buttons->addWidget(reset_profile_);
    buttons->addWidget(save_profile_);

    auto* layout = new QVBoxLayout { content };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->addWidget(caption(tr("Avatar"), content));
    layout->addLayout(avatar_row);
    layout->addSpacing(8);
    layout->addWidget(caption(tr("Display Name"), content));
    layout->addWidget(display_name_);
    layout->addSpacing(8);
    layout->addWidget(caption(tr("About Me"), content));
    layout->addWidget(bio_);
    layout->addWidget(bio_count_);
    layout->addSpacing(8);
    layout->addLayout(buttons);

    connect(change_avatar, &QPushButton::clicked, this, &SettingsDialog::choose_avatar);

    connect(remove_avatar_, &QPushButton::clicked, this, [this] {
        if (profile_request_ != 0) {
            return;
        }

        profile_request_ = bridge_.remove_avatar();
        profile_status_->setText(profile_request_ != 0 ? tr("Removing…") : tr("Binguschat is busy. Try again."));
        update_profile_buttons();
    });

    connect(display_name_, &QLineEdit::textChanged, this, &SettingsDialog::update_profile_buttons);
    connect(bio_, &QPlainTextEdit::textChanged, this, &SettingsDialog::update_profile_buttons);
    connect(reset_profile_, &QPushButton::clicked, this, &SettingsDialog::reset_profile);
    connect(save_profile_, &QPushButton::clicked, this, &SettingsDialog::save_profile);

    return titled_page(tr("Profile"), content, this);
}

QWidget* SettingsDialog::build_devices_page()
{
    auto* content = new QWidget { this };

    sessions_ = new QTreeWidget { content };
    sessions_->setObjectName("sessions");
    sessions_->setRootIsDecorated(false);
    sessions_->setHeaderLabels({ tr("Device"), tr("Signed In"), tr("Last Active"), tr("Expires") });
    sessions_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    sessions_->setMinimumHeight(200);

    sessions_status_ = muted_label({ }, content);
    sessions_status_->setObjectName("sessions_status");
    sessions_status_->hide();

    end_session_ = new QPushButton { tr("Log Out Device"), content };
    end_session_->setObjectName("end_session");
    end_session_->setEnabled(false);

    auto* refresh = new QPushButton { tr("Refresh"), content };
    auto* everywhere = new QPushButton { tr("Log Out Everywhere…"), content };
    everywhere->setObjectName("sign_out_everywhere");

    auto* buttons = new QHBoxLayout;
    buttons->addWidget(end_session_);
    buttons->addWidget(refresh);
    buttons->addStretch();
    buttons->addWidget(everywhere);

    auto* layout = new QVBoxLayout { content };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->addWidget(muted_label(tr("Where your account is signed in. Log out any device you do not recognize, then change your password."),
        content));
    layout->addWidget(sessions_);
    layout->addWidget(sessions_status_);
    layout->addLayout(buttons);

    connect(sessions_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* current) {
        end_session_->setEnabled(current != nullptr && end_request_ == 0);
    });

    connect(end_session_, &QPushButton::clicked, this, [this] {
        QTreeWidgetItem* item = sessions_->currentItem();

        if (item == nullptr || end_request_ != 0) {
            return;
        }

        // Ending this device's own session is the same as Log Out.
        if (item->data(0, SESSION_ROLE + 1).toBool()) {
            confirm_sign_out();
            return;
        }

        end_request_ = bridge_.revoke_session(item->data(0, SESSION_ROLE).toString());
        end_session_->setEnabled(false);
    });

    connect(refresh, &QPushButton::clicked, this, &SettingsDialog::load_sessions);
    connect(everywhere, &QPushButton::clicked, this, &SettingsDialog::sign_out_everywhere);

    return titled_page(tr("Devices"), content, this);
}

QWidget* SettingsDialog::build_appearance_page()
{
    auto* content = new QWidget { this };

    themes_ = new QButtonGroup { this };

    auto* layout = new QVBoxLayout { content };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->addWidget(caption(tr("Theme"), content));

    const std::array<std::pair<QString, ThemeMode>, 3> modes = { {
        { tr("Follow the system"), ThemeMode::SYSTEM },
        { tr("Light"), ThemeMode::LIGHT },
        { tr("Dark"), ThemeMode::DARK },
    } };

    for (const auto& [label, mode] : modes) {
        auto* button = new QRadioButton { label, content };
        themes_->addButton(button, static_cast<int>(mode));
        layout->addWidget(button);
    }

    layout->addSpacing(12);
    layout->addWidget(caption(tr("Layout"), content));

    member_list_ = new QCheckBox { tr("Show the member list beside messages"), content };
    member_list_->setObjectName("member_list");
    layout->addWidget(member_list_);

    return titled_page(tr("Appearance"), content, this);
}

QWidget* SettingsDialog::build_notifications_page()
{
    auto* content = new QWidget { this };
    auto* layout = new QVBoxLayout { content };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    if (notifications_ == nullptr || !notifications_->notifier().available()) {
        layout->addWidget(muted_label(tr("Desktop notifications are not available on this system yet."), content));
    }

    if (notifications_ == nullptr) {
        return titled_page(tr("Notifications"), content, this);
    }

    auto* enabled = new QCheckBox { tr("Show desktop notifications"), content };
    enabled->setObjectName("notifications_enabled");
    enabled->setChecked(notifications_->enabled());

    auto* levels = new QWidget { content };
    auto* levels_layout = new QVBoxLayout { levels };
    levels_layout->setContentsMargins(0, 0, 0, 0);

    auto* group = new QButtonGroup { levels };
    group->setObjectName("notification_levels");

    const std::array<std::pair<QString, NotifyLevel>, 3> choices = { {
        { tr("All messages"), NotifyLevel::ALL },
        { tr("Only mentions of me"), NotifyLevel::MENTIONS },
        { tr("Nothing"), NotifyLevel::NOTHING },
    } };

    for (const auto& [label, level] : choices) {
        auto* button = new QRadioButton { label, levels };
        button->setChecked(notifications_->default_level() == level);
        group->addButton(button, static_cast<int>(level));
        levels_layout->addWidget(button);
    }

    auto* test = new QPushButton { tr("Send a Test Notification"), content };
    test->setObjectName("test_notification");
    test->setEnabled(notifications_->notifier().available());

    layout->addWidget(enabled);
    layout->addSpacing(12);
    layout->addWidget(caption(tr("Notify me about"), content));
    layout->addWidget(levels);
    layout->addWidget(muted_label(tr("For every guild. Right-click a guild or a channel to choose differently there. Messages in the channel "
                                     "you are looking at, and your own, never notify."),
        content));
    layout->addSpacing(12);
    layout->addWidget(test, 0, Qt::AlignLeft);

    levels->setEnabled(enabled->isChecked());

    connect(enabled, &QCheckBox::toggled, this, [this, levels](bool on) {
        notifications_->set_enabled(on);
        levels->setEnabled(on);
    });

    connect(group, &QButtonGroup::idClicked, this, [this](int id) { notifications_->set_default_level(static_cast<NotifyLevel>(id)); });
    connect(test, &QPushButton::clicked, this, [this] { notifications_->show_test(); });

    return titled_page(tr("Notifications"), content, this);
}

void SettingsDialog::edit_username()
{
    Child form { new AccountForm { bridge_, tr("Change Your Username"), tr("Usernames have 2–32 characters: a–z, 0–9 and _. You can change it once every 30 days."), this } };
    QLineEdit* username = form->add_field(tr("Username"), false, account_.username);
    QLineEdit* password = form->add_field(tr("Current password"), true);

    form->set_submit(
        tr("Change Username"),
        [&] {
            static const QRegularExpression VALID { QStringLiteral("^[a-z0-9_]{2,32}$") };
            return VALID.match(username->text().toLower()).hasMatch() ? QString { } : tr("Use 2–32 characters: a–z, 0–9 and _.");
        },
        [&] { return bridge_.change_username(username->text().toLower(), password->text()); });

    form.exec();
}

void SettingsDialog::edit_email()
{
    Child form { new AccountForm { bridge_, tr("Change Your Email"), tr("We send a link to the new address. Your current address stays until you open it."), this } };
    QLineEdit* email = form->add_field(tr("New email"), false);
    QLineEdit* password = form->add_field(tr("Current password"), true);

    form->set_submit(
        tr("Send Link"),
        [&] { return email->text().contains(u'@') ? QString { } : tr("Enter an email address."); },
        [&] { return bridge_.change_email(email->text().trimmed(), password->text()); });

    if (form.exec() == QDialog::Accepted) {
        QString text = form->email_sent() ? tr("A confirmation link was sent to %1. Open it to start using the new address.").arg(email->text().trimmed())
                                         : tr("The change was saved, but the email could not be sent right now. Try again later.");
        QMessageBox::information(this, tr("Check Your Email"), text);
    }
}

void SettingsDialog::change_password()
{
    Child form { new AccountForm { bridge_, tr("Change Your Password"), tr("You are signed out on every device, this one included, and sign in again with the new password."), this } };
    QLineEdit* current = form->add_field(tr("Current password"), true);
    QLineEdit* fresh = form->add_field(tr("New password"), true);
    QLineEdit* again = form->add_field(tr("Confirm new password"), true);

    form->set_submit(
        tr("Change Password"),
        [&] {
            if (fresh->text().toUcs4().size() < MIN_PASSWORD) {
                return tr("The new password needs at least %1 characters.").arg(MIN_PASSWORD);
            }

            return fresh->text() == again->text() ? QString { } : tr("The new passwords do not match.");
        },
        [&] { return bridge_.change_password(current->text(), fresh->text()); });

    // The window shows the login page next; the code stays above it until closed.
    if (form.exec() == QDialog::Accepted && !form->recovery_code().isEmpty()) {
        show_recovery_code(parentWidget() != nullptr ? parentWidget() : this, form->recovery_code(),
            tr("Your password was changed, and with it your recovery code."));
    }
}

void SettingsDialog::regenerate_recovery_code()
{
    Child form { new AccountForm { bridge_, tr("New Recovery Code"), tr("The code you have now stops working."), this } };
    QLineEdit* password = form->add_field(tr("Current password"), true);

    form->set_submit(tr("Generate"), { }, [&] { return bridge_.regenerate_recovery_code(password->text()); });

    if (form.exec() == QDialog::Accepted && !form->recovery_code().isEmpty()) {
        show_recovery_code(this, form->recovery_code(), tr("This replaces your previous recovery code."));
    }
}

void SettingsDialog::delete_account()
{
    Child form { new AccountForm { bridge_, tr("Delete Account"),
        tr("This deletes %1 for good and cannot be undone. Guilds keep your messages under a deleted identity.").arg(QStringLiteral("@") + account_.username),
        this } };
    QLineEdit* confirm = form->add_field(tr("Type your username"), false);
    QLineEdit* password = form->add_field(tr("Current password"), true);

    form->set_submit(
        tr("Delete Account"),
        [&] { return confirm->text().trimmed().toLower() == account_.username ? QString { } : tr("Type your username to confirm."); },
        [&] { return bridge_.delete_account(password->text()); });

    form.exec();
}

void SettingsDialog::sign_out_everywhere()
{
    Child form { new AccountForm { bridge_, tr("Log Out Everywhere"), tr("Every device signed in to your account is logged out, this one included."), this } };
    QLineEdit* password = form->add_field(tr("Current password"), true);

    form->set_submit(tr("Log Out Everywhere"), { }, [&] { return bridge_.sign_out_everywhere(password->text()); });
    form.exec();
}

void SettingsDialog::choose_avatar()
{
    if (profile_request_ != 0) {
        return;
    }

    QString path = QFileDialog::getOpenFileName(this, tr("Choose Avatar"), { }, tr("Pictures (*.png *.jpg *.jpeg *.webp)"));

    if (path.isEmpty()) {
        return;
    }

    auto image = read_avatar(path);

    if (!image) {
        profile_status_->setText(image.error());
        return;
    }

    // The user picks the square; Cancel leaves the avatar as it was.
    Child cropper { new AvatarCropDialog { std::move(*image), this } };

    if (cropper.exec() != QDialog::Accepted) {
        return;
    }

    auto prepared = encode_avatar(cropper->cropped());

    if (!prepared) {
        profile_status_->setText(prepared.error());
        return;
    }

    profile_request_ = bridge_.set_avatar(prepared->image, prepared->content_type);
    profile_status_->setText(profile_request_ != 0 ? tr("Uploading…") : tr("Binguschat is busy. Try again."));
    update_profile_buttons();
}

void SettingsDialog::save_profile()
{
    if (profile_request_ != 0) {
        return;
    }

    std::optional<QString> name;
    std::optional<QString> bio;

    if (display_name_->text() != account_.display_name) {
        if (display_name_->text().trimmed().isEmpty()) {
            profile_status_->setText(tr("A display name needs some text."));
            return;
        }

        name = display_name_->text();
    }

    if (bio_->toPlainText() != account_.bio) {
        bio = bio_->toPlainText();
    }

    if (bio && bio->toUcs4().size() > MAX_BIO) {
        profile_status_->setText(tr("About Me can have at most %1 characters.").arg(MAX_BIO));
        return;
    }

    profile_request_ = bridge_.update_profile(name, bio);
    profile_status_->setText(profile_request_ != 0 ? tr("Saving…") : tr("Binguschat is busy. Try again."));
    update_profile_buttons();
}

void SettingsDialog::reset_profile()
{
    QSignalBlocker name_blocker { display_name_ };
    QSignalBlocker bio_blocker { bio_ };
    display_name_->setText(account_.display_name);
    bio_->setPlainText(account_.bio);
    update_profile_buttons();
}

void SettingsDialog::update_profile_buttons()
{
    bool changed = display_name_->text() != account_.display_name || bio_->toPlainText() != account_.bio;
    bool busy = profile_request_ != 0;

    save_profile_->setEnabled(changed && !busy);
    reset_profile_->setEnabled(changed && !busy);
    remove_avatar_->setEnabled(!busy && profile_avatar_->has_picture());

    auto length = static_cast<int>(bio_->toPlainText().toUcs4().size());
    bio_count_->setText(QStringLiteral("%1 / %2").arg(length).arg(MAX_BIO));
}

void SettingsDialog::load_sessions()
{
    sessions_status_->hide();
    sessions_request_ = bridge_.list_sessions();
}

void SettingsDialog::show_sessions(const QList<IdSessionRow>& sessions)
{
    sessions_->clear();

    for (const IdSessionRow& session : sessions) {
        QString name = session.current ? tr("This device") : tr("Device %1").arg(session.id.left(8));
        auto* item = new QTreeWidgetItem { sessions_,
            { name, date_text(session.created_at), date_text(session.last_activity_at), date_text(session.expires_at) } };
        item->setData(0, SESSION_ROLE, session.id);
        item->setData(0, SESSION_ROLE + 1, session.current);

        if (session.current) {
            QFont font = item->font(0);
            font = bold_font(font);
            item->setFont(0, font);
        }
    }

    for (int column = 1; column < sessions_->columnCount(); ++column) {
        sessions_->resizeColumnToContents(column);
    }

    end_session_->setEnabled(false);
}

} // namespace binguschat::ui
