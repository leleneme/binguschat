// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "context_menu.hpp"

#include <QVariantMap>

#include <utility>

namespace binguschat::ui {

ContextMenu::ContextMenu(QObject* receiver)
    : receiver_ { receiver }
{
    // Gone with what it was made for, if the window never takes it.
    if (receiver != nullptr) {
        connect(receiver, &QObject::destroyed, this, &QObject::deleteLater);
    }
}

void ContextMenu::add(const QString& text, std::function<void()> run)
{
    add(text, std::move(run), Options { });
}

void ContextMenu::add(const QString& text, std::function<void()> run, const Options& options)
{
    QVariantMap entry {
        { QStringLiteral("kind"), QStringLiteral("item") },
        { QStringLiteral("text"), text },
        { QStringLiteral("id"), static_cast<int>(actions_.size()) },
        { QStringLiteral("icon"), options.icon },
        { QStringLiteral("dot"), options.dot.isValid() ? options.dot : QColor { Qt::transparent } },
        { QStringLiteral("keys"), options.keys },
        { QStringLiteral("tip"), options.tip },
        { QStringLiteral("checkable"), options.checkable },
        { QStringLiteral("checked"), options.checked },
        { QStringLiteral("enabled"), options.enabled },
        { QStringLiteral("destructive"), options.destructive },
    };

    actions_.push_back(std::move(run));

    if (open_menus_.empty()) {
        root_.append(entry);
    } else {
        QVariantList entries = open_menus_.back().value(QStringLiteral("entries")).toList();
        entries.append(entry);
        open_menus_.back().insert(QStringLiteral("entries"), entries);
    }
}

void ContextMenu::add_separator()
{
    QVariantMap entry { { QStringLiteral("kind"), QStringLiteral("separator") } };

    if (open_menus_.empty()) {
        root_.append(entry);
    } else {
        QVariantList entries = open_menus_.back().value(QStringLiteral("entries")).toList();
        entries.append(entry);
        open_menus_.back().insert(QStringLiteral("entries"), entries);
    }
}

void ContextMenu::add_slider(const QString& text, int value, int maximum, std::function<void(int)> moved)
{
    QVariantMap entry {
        { QStringLiteral("kind"), QStringLiteral("slider") },
        { QStringLiteral("text"), text },
        { QStringLiteral("id"), static_cast<int>(slides_.size()) },
        { QStringLiteral("value"), value },
        { QStringLiteral("maximum"), maximum },
    };

    slides_.push_back(std::move(moved));

    if (open_menus_.empty()) {
        root_.append(entry);
    } else {
        QVariantList entries = open_menus_.back().value(QStringLiteral("entries")).toList();
        entries.append(entry);
        open_menus_.back().insert(QStringLiteral("entries"), entries);
    }
}

void ContextMenu::begin_submenu(const QString& title)
{
    open_menus_.push_back({ { QStringLiteral("kind"), QStringLiteral("menu") }, { QStringLiteral("text"), title },
        { QStringLiteral("entries"), QVariantList { } } });
}

void ContextMenu::end_submenu()
{
    if (open_menus_.empty()) {
        return;
    }

    QVariantMap menu = open_menus_.back();
    open_menus_.pop_back();

    if (open_menus_.empty()) {
        root_.append(menu);
    } else {
        QVariantList entries = open_menus_.back().value(QStringLiteral("entries")).toList();
        entries.append(menu);
        open_menus_.back().insert(QStringLiteral("entries"), entries);
    }
}

bool ContextMenu::empty() const
{
    return root_.isEmpty();
}

void ContextMenu::popup(QPoint global, bool above)
{
    while (!open_menus_.empty()) {
        end_submenu();
    }

    position_ = global;
    above_ = above;
    emit Popups::instance().menu_requested(this);
}

QVariantList ContextMenu::entries() const
{
    return root_;
}

// Runs after the menu has closed, so what it does (a dialog, a new menu) finds it gone.
void ContextMenu::choose(int id)
{
    if (chosen_ || id < 0 || std::cmp_greater_equal(id, actions_.size())) {
        return;
    }

    chosen_ = true;

    QMetaObject::invokeMethod(
        this,
        [this, id] {
            if (receiver_ != nullptr && actions_[static_cast<std::size_t>(id)]) {
                actions_[static_cast<std::size_t>(id)]();
            }

            deleteLater();
        },
        Qt::QueuedConnection);
}

void ContextMenu::slide(int id, int value)
{
    if (!chosen_ && receiver_ != nullptr && id >= 0 && std::cmp_less(id, slides_.size()) && slides_[static_cast<std::size_t>(id)]) {
        slides_[static_cast<std::size_t>(id)](value);
    }
}

void ContextMenu::close()
{
    if (!chosen_) {
        deleteLater();
    }
}

void Question::ask(QObject* receiver, const QString& title, const QString& text, const QString& confirm_text, bool destructive,
    std::function<void()> yes)
{
    auto* question = new Question;
    question->receiver_ = receiver;
    question->title_ = title;
    question->text_ = text;
    question->confirm_text_ = confirm_text;
    question->destructive_ = destructive;
    question->yes_ = std::move(yes);

    if (receiver != nullptr) {
        connect(receiver, &QObject::destroyed, question, &QObject::deleteLater);
    }

    emit Popups::instance().question_requested(question);
}

void Question::answer(bool yes)
{
    if (std::exchange(answered_, true)) {
        return;
    }

    if (yes && receiver_ != nullptr && yes_) {
        yes_();
    }

    deleteLater();
}

void FileRequest::ask(QObject* receiver, const Options& options, Chosen chosen)
{
    auto* request = new FileRequest;
    request->receiver_ = receiver;
    request->window_ = options.window;
    request->options_ = options;
    request->chosen_ = std::move(chosen);

    if (receiver != nullptr) {
        connect(receiver, &QObject::destroyed, request, &QObject::deleteLater);
    }

    emit Popups::instance().file_requested(request);
}

QUrl FileRequest::folder() const
{
    return options_.folder.isEmpty() ? QUrl { } : QUrl::fromLocalFile(options_.folder);
}

QUrl FileRequest::file() const
{
    return options_.file.isEmpty() ? QUrl { } : QUrl::fromLocalFile(options_.file);
}

void FileRequest::accept(const QList<QUrl>& urls)
{
    if (std::exchange(answered_, true)) {
        return;
    }

    QStringList paths;

    for (const QUrl& url : urls) {
        if (url.isLocalFile()) {
            paths.append(url.toLocalFile());
        }
    }

    if (!paths.isEmpty() && receiver_ != nullptr && chosen_) {
        chosen_(paths);
    }

    deleteLater();
}

void FileRequest::reject()
{
    if (!std::exchange(answered_, true)) {
        deleteLater();
    }
}

Popups& Popups::instance()
{
    static Popups popups;
    return popups;
}

} // namespace binguschat::ui
