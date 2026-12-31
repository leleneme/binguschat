// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"
#include "style.hpp"

#include <QHash>
#include <QImage>
#include <QList>
#include <QPointer>
#include <QRectF>
#include <QSize>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <expected>

class QQuickView;
class QWindow;

namespace binguschat::ui {

class NotificationCenter;
class VoiceStore;

// An image made ready for the ID server: square, at most 1024 pixels wide, as PNG, or JPEG when the
// PNG would pass 5 MiB.
struct PreparedAvatar {
    QByteArray image;
    QString content_type;
};

// A picture file, turned the right way up; animated pictures are refused.
[[nodiscard]] std::expected<QImage, QString> read_avatar(const QString& path);

// A square picture (anything else keeps its middle), made ready for the ID server.
[[nodiscard]] std::expected<PreparedAvatar, QString> encode_avatar(QImage image);

// Both, keeping the middle: for pictures nobody cropped.
[[nodiscard]] std::expected<PreparedAvatar, QString> prepare_avatar(const QString& path);

// "l••••@example.com": enough to recognize the address, not enough to read it over a shoulder.
[[nodiscard]] QString masked_email(const QString& email);

// Shows a new recovery code once, with a way to copy it, in a window of its own over `transient_for`
// so that it outlives the window that asked. `owner` takes the window down with it.
void show_recovery_code(QObject* owner, QWindow* transient_for, const QString& code, const QString& intro);

// The controller of SettingsWindow.qml.
class SettingsDialog : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by MainWindow")

    Q_PROPERTY(Page page READ page WRITE set_page NOTIFY page_changed)

    Q_PROPERTY(int max_display_name READ max_display_name CONSTANT FINAL)
    Q_PROPERTY(int max_bio READ max_bio CONSTANT FINAL)

    Q_PROPERTY(QString name READ name NOTIFY account_changed)
    Q_PROPERTY(QString username READ username NOTIFY account_changed)
    Q_PROPERTY(QString handle READ handle NOTIFY account_changed)
    Q_PROPERTY(QString display_name_text READ display_name_text NOTIFY account_changed)
    Q_PROPERTY(QString avatar READ avatar NOTIFY account_changed)
    Q_PROPERTY(bool has_email READ has_email NOTIFY account_changed)
    Q_PROPERTY(QString email_text READ email_text NOTIFY account_changed)
    Q_PROPERTY(bool email_shown READ email_shown NOTIFY account_changed)

    Q_PROPERTY(QString display_name_draft READ display_name_draft WRITE set_display_name_draft NOTIFY display_name_draft_changed)
    Q_PROPERTY(QString bio_draft READ bio_draft WRITE set_bio_draft NOTIFY bio_draft_changed)
    Q_PROPERTY(int bio_length READ bio_length NOTIFY bio_draft_changed)
    Q_PROPERTY(bool profile_dirty READ profile_dirty NOTIFY profile_changed)
    Q_PROPERTY(bool profile_busy READ profile_busy NOTIFY profile_changed)
    Q_PROPERTY(bool can_remove_avatar READ can_remove_avatar NOTIFY profile_changed)
    Q_PROPERTY(QString profile_status READ profile_status NOTIFY profile_changed)
    Q_PROPERTY(bool profile_failed READ profile_failed NOTIFY profile_changed)

    // The picture being cropped into an avatar, and its size in pixels; empty when none is.
    Q_PROPERTY(QString crop_source READ crop_source NOTIFY crop_changed)
    Q_PROPERTY(QSize crop_size READ crop_size NOTIFY crop_changed)

    Q_PROPERTY(QVariantList sessions READ sessions NOTIFY sessions_changed)
    Q_PROPERTY(int selected_session READ selected_session NOTIFY sessions_changed)
    Q_PROPERTY(bool can_end_session READ can_end_session NOTIFY sessions_changed)
    Q_PROPERTY(QString sessions_status READ sessions_status NOTIFY sessions_changed)

    Q_PROPERTY(QString form_error READ form_error NOTIFY form_changed)
    Q_PROPERTY(bool form_waiting READ form_waiting NOTIFY form_changed)

    Q_PROPERTY(QString sign_out_question READ sign_out_question CONSTANT FINAL)
    Q_PROPERTY(QString sign_out_detail READ sign_out_detail CONSTANT FINAL)

    Q_PROPERTY(QVariantList theme_choices READ theme_choices CONSTANT FINAL)
    Q_PROPERTY(int theme READ theme NOTIFY theme_changed)
    Q_PROPERTY(bool member_list READ member_list NOTIFY member_list_changed)

    Q_PROPERTY(bool has_notifications READ has_notifications CONSTANT FINAL)
    Q_PROPERTY(bool notifier_available READ notifier_available CONSTANT FINAL)
    Q_PROPERTY(QVariantList notify_choices READ notify_choices CONSTANT FINAL)
    Q_PROPERTY(bool notifications_enabled READ notifications_enabled WRITE set_notifications_enabled NOTIFY notifications_changed)
    Q_PROPERTY(int notify_level READ notify_level WRITE set_notify_level NOTIFY notifications_changed)

    Q_PROPERTY(QStringList input_devices READ input_devices NOTIFY devices_changed)
    Q_PROPERTY(int input_device_index READ input_device_index NOTIFY devices_changed)
    Q_PROPERTY(bool input_devices_ready READ input_devices_ready NOTIFY devices_changed)
    Q_PROPERTY(QStringList output_devices READ output_devices NOTIFY devices_changed)
    Q_PROPERTY(int output_device_index READ output_device_index NOTIFY devices_changed)
    Q_PROPERTY(bool output_devices_ready READ output_devices_ready NOTIFY devices_changed)
    Q_PROPERTY(bool automatic_sensitivity READ automatic_sensitivity WRITE set_automatic_sensitivity NOTIFY processing_changed)
    Q_PROPERTY(double sensitivity_db READ sensitivity_db WRITE set_sensitivity_db NOTIFY processing_changed)
    Q_PROPERTY(QVariantList noise_choices READ noise_choices CONSTANT FINAL)
    Q_PROPERTY(int noise_suppression READ noise_suppression WRITE set_noise_suppression NOTIFY processing_changed)
    // Whether images that messages link to load without a click.
    Q_PROPERTY(bool linked_images READ linked_images WRITE set_linked_images NOTIFY linked_images_changed)

    Q_PROPERTY(bool hardware_encoding_supported READ hardware_encoding_supported CONSTANT FINAL)
    Q_PROPERTY(bool hardware_encoding READ hardware_encoding WRITE set_hardware_encoding NOTIFY hardware_encoding_changed)
    Q_PROPERTY(double mic_level READ mic_level NOTIFY mic_level_changed)
    Q_PROPERTY(bool mic_open READ mic_open NOTIFY mic_level_changed)
    Q_PROPERTY(bool microphone_listening READ microphone_listening NOTIFY microphone_test_changed)
    Q_PROPERTY(bool microphone_test_available READ microphone_test_available NOTIFY microphone_test_changed)
    Q_PROPERTY(QString microphone_test_status READ microphone_test_status NOTIFY microphone_test_changed)

public:
    enum class Page {
        ACCOUNT,
        PROFILE,
        DEVICES,
        APPEARANCE,
        NOTIFICATIONS,
        VOICE,
        SYSTEM,
    };
    Q_ENUM(Page)

    // The changes that need the password.
    enum class Form {
        USERNAME,
        EMAIL,
        PASSWORD,
        RECOVERY_CODE,
        DELETE_ACCOUNT,
        SIGN_OUT_EVERYWHERE,
    };
    Q_ENUM(Form)

    // Without `notifications`, the Notifications page only says they are not available. `parent` is
    // the main window, which the settings window is modal to.
    SettingsDialog(Bridge& bridge, VoiceStore& voice, const AccountInfo& account, ThemeMode theme, bool member_list, NotificationCenter* notifications,
        QWindow* parent);
    ~SettingsDialog() override;

    SettingsDialog(const SettingsDialog&) = delete;
    SettingsDialog& operator=(const SettingsDialog&) = delete;
    SettingsDialog(SettingsDialog&&) = delete;
    SettingsDialog& operator=(SettingsDialog&&) = delete;

    void open();
    void raise();
    void activate();
    Q_INVOKABLE void close();
    [[nodiscard]] QWindow* window() const;

    void set_account(const AccountInfo& account);
    void show_page(Page page);
    [[nodiscard]] Page page() const noexcept { return page_; }
    void set_page(Page page);

    // Asks, then signs out.
    Q_INVOKABLE void confirm_sign_out();

    [[nodiscard]] static int max_display_name();
    [[nodiscard]] static int max_bio();

    [[nodiscard]] QString name() const;
    [[nodiscard]] QString username() const;
    [[nodiscard]] QString handle() const;
    [[nodiscard]] QString display_name_text() const;
    [[nodiscard]] QString avatar() const;
    [[nodiscard]] bool has_email() const;
    [[nodiscard]] QString email_text() const;
    [[nodiscard]] bool email_shown() const noexcept { return email_shown_; }
    Q_INVOKABLE void toggle_email_shown();

    [[nodiscard]] QString display_name_draft() const { return display_name_draft_; }
    void set_display_name_draft(const QString& text);
    [[nodiscard]] QString bio_draft() const { return bio_draft_; }
    void set_bio_draft(const QString& text);
    [[nodiscard]] int bio_length() const;
    [[nodiscard]] bool profile_dirty() const;
    [[nodiscard]] bool profile_busy() const noexcept { return profile_request_ != 0; }
    [[nodiscard]] bool can_remove_avatar() const;
    [[nodiscard]] QString profile_status() const { return profile_status_; }
    [[nodiscard]] bool profile_failed() const noexcept { return profile_failed_; }
    Q_INVOKABLE void choose_avatar();

    [[nodiscard]] QString crop_source() const { return crop_source_; }
    [[nodiscard]] QSize crop_size() const { return crop_image_.size(); }

    // In the picture's pixels.
    Q_INVOKABLE void apply_crop(QRectF square);
    Q_INVOKABLE void cancel_crop();
    Q_INVOKABLE void remove_avatar();
    Q_INVOKABLE void save_profile();
    Q_INVOKABLE void reset_profile();

    [[nodiscard]] QVariantList sessions() const { return session_rows_; }
    [[nodiscard]] int selected_session() const noexcept { return selected_session_; }
    [[nodiscard]] bool can_end_session() const noexcept;
    [[nodiscard]] QString sessions_status() const { return sessions_status_; }
    Q_INVOKABLE void select_session(int row);
    Q_INVOKABLE void end_session();
    Q_INVOKABLE void refresh_sessions();

    [[nodiscard]] QString form_error() const { return form_error_; }
    [[nodiscard]] bool form_waiting() const noexcept { return form_request_ != 0; }

    // `values` in the order the window shows the fields; answered by form_done or form_failed.
    Q_INVOKABLE void submit_form(binguschat::ui::SettingsDialog::Form form, const QStringList& values);
    Q_INVOKABLE void clear_form_error();

    [[nodiscard]] static QString sign_out_question();
    [[nodiscard]] static QString sign_out_detail();
    Q_INVOKABLE void sign_out();

    [[nodiscard]] QVariantList theme_choices() const;
    [[nodiscard]] int theme() const noexcept { return static_cast<int>(theme_); }
    [[nodiscard]] bool member_list() const noexcept { return member_list_; }
    Q_INVOKABLE void choose_theme(int mode);
    Q_INVOKABLE void choose_member_list(bool shown);

    [[nodiscard]] bool has_notifications() const noexcept { return notifications_ != nullptr; }
    [[nodiscard]] bool notifier_available() const;
    [[nodiscard]] QVariantList notify_choices() const;
    [[nodiscard]] bool notifications_enabled() const;
    void set_notifications_enabled(bool enabled);
    [[nodiscard]] int notify_level() const;
    void set_notify_level(int level);
    Q_INVOKABLE void show_test_notification();

    [[nodiscard]] QStringList input_devices() const;
    [[nodiscard]] int input_device_index() const;
    [[nodiscard]] bool input_devices_ready() const;
    [[nodiscard]] QStringList output_devices() const;
    [[nodiscard]] int output_device_index() const;
    [[nodiscard]] bool output_devices_ready() const;
    Q_INVOKABLE void choose_input_device(int index);
    Q_INVOKABLE void choose_output_device(int index);

    [[nodiscard]] bool automatic_sensitivity() const;
    void set_automatic_sensitivity(bool automatic);
    [[nodiscard]] double sensitivity_db() const;
    void set_sensitivity_db(double threshold);
    [[nodiscard]] QVariantList noise_choices() const;
    [[nodiscard]] int noise_suppression() const;
    void set_noise_suppression(int mode);
    [[nodiscard]] bool linked_images() const;
    void set_linked_images(bool load);

    [[nodiscard]] static bool hardware_encoding_supported();
    [[nodiscard]] bool hardware_encoding() const;
    void set_hardware_encoding(bool enabled);
    [[nodiscard]] double mic_level() const noexcept { return static_cast<double>(mic_level_); }
    [[nodiscard]] bool mic_open() const noexcept { return mic_open_; }
    [[nodiscard]] bool microphone_listening() const;
    [[nodiscard]] bool microphone_test_available() const;
    [[nodiscard]] QString microphone_test_status() const { return microphone_test_status_; }
    Q_INVOKABLE void toggle_microphone_test();

signals:
    void theme_chosen(binguschat::ui::ThemeMode mode);
    void member_list_chosen(bool shown);

    void page_changed();
    void account_changed();
    void display_name_draft_changed();
    void bio_draft_changed();
    void profile_changed();

    void crop_changed();
    void sessions_changed();
    void form_changed();
    void theme_changed();
    void member_list_changed();
    void notifications_changed();
    void devices_changed();
    void processing_changed();
    void linked_images_changed();
    void hardware_encoding_changed();
    void mic_level_changed();
    void microphone_test_changed();

    void sign_out_requested();

    void form_done();
    void form_failed();
    void email_link_sent(bool sent, const QString& address);

private:
    struct Devices {
        QStringList names;
        int current = 0;
        bool ready = false;
    };

    [[nodiscard]] Devices& devices_of(core::AudioKind kind);
    void show_devices(core::AudioKind kind, const QStringList& devices, const QString& current);
    void load_devices();
    void load_devices(core::AudioKind kind);
    void choose_device(core::AudioKind kind, int index);
    void update_meter();
    void update_microphone_test();

    void set_profile_status(const QString& text, bool failed);
    void load_sessions();
    void show_sessions(const QList<IdSessionRow>& sessions);
    void finish_form(const QString& recovery_code, bool email_sent);
    void fail_form(const QString& message);
    void set_form_error(const QString& message);

    Bridge& bridge_;
    VoiceStore& voice_;
    NotificationCenter* notifications_ = nullptr;
    QPointer<QWindow> parent_;
    AccountInfo account_;
    Page page_ = Page::ACCOUNT;
    QQuickView* view_ = nullptr;

    bool email_shown_ = false;

    QString display_name_draft_;
    QString bio_draft_;
    quint64 profile_request_ = 0;
    QString profile_status_;
    bool profile_failed_ = false;
    QImage crop_image_;
    QString crop_source_;

    QList<IdSessionRow> sessions_;
    QVariantList session_rows_;
    int selected_session_ = -1;
    QString sessions_status_;
    quint64 sessions_request_ = 0;
    quint64 end_request_ = 0;

    quint64 form_request_ = 0;
    Form form_ = Form::USERNAME;
    QString form_error_;
    QString form_email_;

    ThemeMode theme_;
    bool member_list_;

    Devices input_;
    Devices output_;
    float mic_level_ = -100;
    bool mic_open_ = false;
    QString microphone_test_status_;

    // Device requests not answered yet, for the answers that failed.
    QHash<quint64, core::AudioKind> device_lists_;
    QHash<quint64, core::AudioKind> device_selections_;
};

} // namespace binguschat::ui
