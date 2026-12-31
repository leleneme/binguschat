// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"
#include "gif_library.hpp"

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QRect>
#include <QTimer>
#include <QtQmlIntegration>

#include <array>

namespace binguschat::ui {

// GIFs in columns, each placed in the one that ends highest, so they keep their order.
class GifTiles : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by GifChooser")

    // The room the tiles take.
    Q_PROPERTY(int width READ width CONSTANT)
    Q_PROPERTY(int height READ height NOTIFY height_changed)

public:
    enum Role {
        PLACE = Qt::UserRole + 1,
        PICTURE,
        TITLE,
        SAVED,
    };

    explicit GifTiles(QObject* parent = nullptr);

    void set_gifs(const QList<GifInfo>& gifs);
    void append(const QList<GifInfo>& gifs);
    [[nodiscard]] const GifInfo* at(int index) const;
    [[nodiscard]] static int width() noexcept;
    [[nodiscard]] int height() const noexcept;

    [[nodiscard]] int rowCount(const QModelIndex& parent = { }) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

signals:
    void height_changed();

private:
    void place(const QList<GifInfo>& gifs);

    static constexpr int COLUMNS = 2;

    QList<GifInfo> gifs_;
    QList<QRect> places_;
    std::array<int, COLUMNS> ends_ { };
};

// What the GIF part of the emoji panel shows and does, for its QML: what is trending, what a search
// finds, or the GIFs saved.
class GifChooser : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by EmojiPicker")

    Q_PROPERTY(binguschat::ui::GifTiles* tiles READ tiles CONSTANT)
    Q_PROPERTY(binguschat::ui::GifLibrary* library READ library CONSTANT)
    Q_PROPERTY(QString query READ query WRITE set_query NOTIFY changed)

    // Without a working API key only the saved GIFs are left.
    Q_PROPERTY(bool can_search READ can_search NOTIFY changed)
    Q_PROPERTY(bool saved READ saved WRITE set_saved NOTIFY changed)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)

    // What went wrong, or empty.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)

    // What to say when there are no tiles and nothing is loading.
    Q_PROPERTY(QString empty_text READ empty_text NOTIFY changed)

public:
    explicit GifChooser(Bridge& bridge, QObject* parent = nullptr);

    [[nodiscard]] GifTiles* tiles() const noexcept { return tiles_; }
    [[nodiscard]] GifLibrary* library() const noexcept { return library_; }
    [[nodiscard]] QString query() const { return query_; }
    void set_query(const QString& query);
    [[nodiscard]] bool can_search() const noexcept { return can_search_; }
    [[nodiscard]] bool saved() const noexcept { return saved_; }
    void set_saved(bool saved);
    [[nodiscard]] bool loading() const noexcept;
    [[nodiscard]] QString problem() const { return problem_; }
    [[nodiscard]] QString empty_text() const;

    // The GIFs come into view, starting over.
    Q_INVOKABLE void show();

    // Searches for the query now instead of once typing pauses.
    Q_INVOKABLE void search_now();
    Q_INVOKABLE void load_more();
    Q_INVOKABLE void retry();

    Q_INVOKABLE void pick(int index);
    Q_INVOKABLE void toggle_saved(int index);

signals:
    void changed();
    void restarted();
    void chosen(const QString& url);

private:
    struct Results {
        QList<GifInfo> gifs;
        int page = 0;
        bool more = true;
    };

    void restart();
    void request_page();
    void found(quint64 request, const QList<GifInfo>& gifs, bool more);
    void search_failed(quint64 request, core::GifProblem problem);
    void set_problem(core::GifProblem problem);

    Bridge& bridge_;
    GifTiles* tiles_;
    GifLibrary* library_;

    QString query_;
    bool can_search_;
    bool saved_ = false;
    QString problem_;

    // The search under way, or 0; and the one whose results show, with its text.
    quint64 request_ = 0;
    Results results_;
    QString searched_;

    // Kept a while, as requests are limited.
    Results trending_;
    QElapsedTimer trending_age_;

    QTimer typing_;
};

} // namespace binguschat::ui
