// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QColor>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QWindow>
#include <QtQmlIntegration>

#include <functional>
#include <vector>

namespace binguschat::ui {

// A context menu a controller fills, for the window's QML to show. Its actions run only while the
// object it was made for lives; the menu deletes itself once closed.
class ContextMenu : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the controllers")

    // Each a map: "kind" ("item", "separator", "slider" or "menu"), "text", "id", "icon", "dot", "keys", "tip",
    // "checkable", "checked", "enabled", "destructive", a slider's "value" and "maximum", and a submenu's "entries".
    Q_PROPERTY(QVariantList entries READ entries CONSTANT)

    // Where it opens on the screen; above that point when `above`.
    Q_PROPERTY(QPoint position READ position CONSTANT)
    Q_PROPERTY(bool above READ above CONSTANT)

public:
    struct Options {
        // A Feather icon's name.
        QString icon { };

        // A colored dot before the text, as for a presence.
        QColor dot { };

        // The keys that run it, as the user reads them.
        QString keys { };

        QString tip { };
        bool checkable = false;
        bool checked = false;
        bool enabled = true;
        bool destructive = false;
    };

    explicit ContextMenu(QObject* receiver);

    void add(const QString& text, std::function<void()> run);
    void add(const QString& text, std::function<void()> run, const Options& options);
    void add_separator();

    // A value from 0 to `maximum` to drag; `moved` runs with each value, and the menu stays open.
    void add_slider(const QString& text, int value, int maximum, std::function<void(int)> moved);

    // What is added until end_submenu goes in a submenu titled `title`.
    void begin_submenu(const QString& title);
    void end_submenu();

    [[nodiscard]] bool empty() const;

    // Hands the menu to the window, which shows it at `global`.
    void popup(QPoint global, bool above = false);

    [[nodiscard]] QVariantList entries() const;
    [[nodiscard]] QPoint position() const noexcept { return position_; }
    [[nodiscard]] bool above() const noexcept { return above_; }

    Q_INVOKABLE void choose(int id);
    Q_INVOKABLE void slide(int id, int value);
    Q_INVOKABLE void close();

private:
    QPointer<QObject> receiver_;
    QVariantList root_;
    std::vector<QVariantMap> open_menus_;
    std::vector<std::function<void()>> actions_;
    std::vector<std::function<void(int)>> slides_;
    QPoint position_;
    bool above_ = false;
    bool chosen_ = false;
};

// A question with a yes and a no, for the window's QML to ask: the answer runs only while the object
// it was asked for lives.
class Question : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the controllers")

    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(QString text READ text CONSTANT)
    Q_PROPERTY(QString confirm_text READ confirm_text CONSTANT)
    Q_PROPERTY(bool destructive READ destructive CONSTANT)

public:
    static void ask(QObject* receiver, const QString& title, const QString& text, const QString& confirm_text, bool destructive,
        std::function<void()> yes);

    [[nodiscard]] QString title() const { return title_; }
    [[nodiscard]] QString text() const { return text_; }
    [[nodiscard]] QString confirm_text() const { return confirm_text_; }
    [[nodiscard]] bool destructive() const noexcept { return destructive_; }

    Q_INVOKABLE void answer(bool yes);

private:
    Question() = default;

    QPointer<QObject> receiver_;
    QString title_;
    QString text_;
    QString confirm_text_;
    bool destructive_ = false;
    std::function<void()> yes_;
    bool answered_ = false;
};

// A file to open or a place to save, for the window's QML to ask with the system's own dialog: the
// answer runs only while the object it was asked for lives.
class FileRequest : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the controllers")
    Q_MOC_INCLUDE(<QWindow>)

    Q_PROPERTY(QString title READ title CONSTANT)

    // "open", "open_many" or "save".
    Q_PROPERTY(QString mode READ mode CONSTANT)
    Q_PROPERTY(QStringList filters READ filters CONSTANT)
    Q_PROPERTY(QUrl folder READ folder CONSTANT)

    // The file a save suggests.
    Q_PROPERTY(QUrl file READ file CONSTANT)

    // What the dialog stays above; the main window when null.
    Q_PROPERTY(QWindow* window READ window CONSTANT)

public:
    struct Options {
        QString title;
        QString mode = QStringLiteral("open");
        QStringList filters { };
        QString folder { };
        QString file { };
        QWindow* window = nullptr;
    };

    using Chosen = std::function<void(const QStringList& paths)>;

    // Asks; `chosen` runs with the local paths picked, never with none.
    static void ask(QObject* receiver, const Options& options, Chosen chosen);

    [[nodiscard]] QString title() const { return options_.title; }
    [[nodiscard]] QString mode() const { return options_.mode; }
    [[nodiscard]] QStringList filters() const { return options_.filters; }
    [[nodiscard]] QUrl folder() const;
    [[nodiscard]] QUrl file() const;
    [[nodiscard]] QWindow* window() const { return window_; }

    Q_INVOKABLE void accept(const QList<QUrl>& urls);
    Q_INVOKABLE void reject();

private:
    FileRequest() = default;

    QPointer<QObject> receiver_;
    QPointer<QWindow> window_;
    Options options_;
    Chosen chosen_;
    bool answered_ = false;
};

// Where menus, questions and file requests go to be shown: the main window listens.
class Popups : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("One for the application")

public:
    [[nodiscard]] static Popups& instance();

    // Counts the main window's mouse presses. A popup that closes when pressed outside records the
    // count, so the button that opened it can tell that its own click just closed it.
    void pressed() noexcept { ++presses_; }
    [[nodiscard]] quint64 presses() const noexcept { return presses_; }

signals:
    void menu_requested(binguschat::ui::ContextMenu* menu);
    void question_requested(binguschat::ui::Question* question);
    void file_requested(binguschat::ui::FileRequest* request);

private:
    quint64 presses_ = 0;
};

} // namespace binguschat::ui
