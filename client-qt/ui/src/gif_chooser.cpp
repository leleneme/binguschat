// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "gif_chooser.hpp"

#include "saved_gifs.hpp"

#include <algorithm>
#include <chrono>
#include <utility>

namespace binguschat::ui {

namespace {

    using namespace std::chrono_literals;

    constexpr int COLUMN_WIDTH = 214;
    constexpr int GAP = 8;
    constexpr int MIN_HEIGHT = 60;
    constexpr int MAX_HEIGHT = 400;

    constexpr auto TYPING_PAUSE = 400ms;
    constexpr auto TRENDING_KEPT = 10min;
    constexpr int MAX_QUERY = 100;

} // namespace

GifTiles::GifTiles(QObject* parent)
    : QAbstractListModel { parent }
{
    connect(&SavedGifs::instance(), &SavedGifs::changed, this, [this] {
        if (!gifs_.isEmpty()) {
            emit dataChanged(index(0), index(rowCount() - 1), { SAVED });
        }
    });
}

void GifTiles::set_gifs(const QList<GifInfo>& gifs)
{
    beginResetModel();
    gifs_.clear();
    places_.clear();
    ends_.fill(0);
    place(gifs);
    endResetModel();
    emit height_changed();
}

void GifTiles::append(const QList<GifInfo>& gifs)
{
    if (gifs.isEmpty()) {
        return;
    }

    beginInsertRows({ }, rowCount(), rowCount() + static_cast<int>(gifs.size()) - 1);
    place(gifs);
    endInsertRows();
    emit height_changed();
}

void GifTiles::place(const QList<GifInfo>& gifs)
{
    for (const GifInfo& gif : gifs) {
        int height = gif.size.isEmpty() ? COLUMN_WIDTH : COLUMN_WIDTH * gif.size.height() / gif.size.width();
        height = std::clamp(height, MIN_HEIGHT, MAX_HEIGHT);

        auto column = std::ranges::min_element(ends_);
        int left = static_cast<int>(column - ends_.begin()) * (COLUMN_WIDTH + GAP);

        gifs_.push_back(gif);
        places_.push_back({ left, *column, COLUMN_WIDTH, height });
        *column += height + GAP;
    }
}

const GifInfo* GifTiles::at(int index) const
{
    return index >= 0 && index < gifs_.size() ? &gifs_[index] : nullptr;
}

int GifTiles::width() noexcept
{
    return COLUMNS * COLUMN_WIDTH + (COLUMNS - 1) * GAP;
}

int GifTiles::height() const noexcept
{
    return std::max(0, *std::ranges::max_element(ends_) - GAP);
}

int GifTiles::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(gifs_.size());
}

QVariant GifTiles::data(const QModelIndex& index, int role) const
{
    const GifInfo* gif = at(index.row());

    if (gif == nullptr) {
        return { };
    }

    switch (role) {
    case PLACE:
        return places_[index.row()];
    case PICTURE:
        return gif->preview;
    case TITLE:
        return gif->title;
    case SAVED:
        return SavedGifs::instance().contains(gif->url);
    default:
        return { };
    }
}

QHash<int, QByteArray> GifTiles::roleNames() const
{
    return { { PLACE, "place" }, { PICTURE, "picture" }, { TITLE, "title" }, { SAVED, "saved" } };
}

GifChooser::GifChooser(Bridge& bridge, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
    , tiles_ { new GifTiles { this } }
    , library_ { new GifLibrary { bridge, this } }
    , can_search_ { bridge.gif_search_supported() }
{
    typing_.setSingleShot(true);
    typing_.setInterval(TYPING_PAUSE);
    connect(&typing_, &QTimer::timeout, this, &GifChooser::restart);

    connect(&bridge_, &Bridge::gifs_found, this, &GifChooser::found);
    connect(&bridge_, &Bridge::gif_search_failed, this, &GifChooser::search_failed);

    // A search says so itself when Klipy is away; the saved GIFs have only their pictures to tell.
    connect(library_, &GifLibrary::failed, this, [this](const QString&, core::GifProblem problem) {
        if (saved_ && problem_.isEmpty()) {
            set_problem(problem);
            emit changed();
        }
    });
}

bool GifChooser::loading() const noexcept
{
    return !saved_ && (request_ != 0 || typing_.isActive());
}

QString GifChooser::empty_text() const
{
    if (saved_) {
        return tr("GIFs you save with the star show up here.");
    }

    return tr("No GIFs found.");
}

void GifChooser::set_query(const QString& query)
{
    QString text = query.left(MAX_QUERY);

    if (text == query_) {
        return;
    }

    query_ = text;
    saved_ = false;
    typing_.start();
    emit changed();
}

void GifChooser::set_saved(bool saved)
{
    if (saved != saved_ && (saved || can_search_)) {
        saved_ = saved;
        restart();
    }
}

void GifChooser::show()
{
    query_.clear();
    saved_ = !can_search_;
    restart();
}

void GifChooser::search_now()
{
    if (typing_.isActive()) {
        restart();
    }
}

void GifChooser::restart()
{
    typing_.stop();
    problem_.clear();
    request_ = 0;
    searched_ = query_.trimmed();

    if (saved_) {
        tiles_->set_gifs(SavedGifs::instance().gifs());
    } else {
        bool kept = searched_.isEmpty() && trending_age_.isValid() && !trending_age_.hasExpired(std::chrono::milliseconds { TRENDING_KEPT }.count());
        results_ = kept ? trending_ : Results { };
        tiles_->set_gifs(results_.gifs);

        if (!kept) {
            request_page();
        }
    }

    emit changed();
    emit restarted();
}

void GifChooser::request_page()
{
    problem_.clear();
    request_ = bridge_.search_gifs(searched_, results_.page + 1);

    if (request_ == 0) {
        set_problem(core::GifProblem::FAILED);
    }
}

void GifChooser::load_more()
{
    if (!saved_ && request_ == 0 && problem_.isEmpty() && results_.more) {
        request_page();
        emit changed();
    }
}

void GifChooser::retry()
{
    if (saved_ || results_.page == 0) {
        restart();
    } else {
        request_page();
        emit changed();
    }
}

void GifChooser::found(quint64 request, const QList<GifInfo>& gifs, bool more)
{
    if (request != request_) {
        return;
    }

    request_ = 0;
    results_.gifs += gifs;
    results_.more = more;
    ++results_.page;
    tiles_->append(gifs);

    if (searched_.isEmpty()) {
        trending_ = results_;

        if (results_.page == 1) {
            trending_age_.start();
        }
    }

    emit changed();
}

void GifChooser::search_failed(quint64 request, core::GifProblem problem)
{
    if (request != request_) {
        return;
    }

    request_ = 0;

    if (problem == core::GifProblem::INVALID_KEY) {
        can_search_ = false;
        query_.clear();
        saved_ = true;
        restart();
        return;
    }

    set_problem(problem);
    emit changed();
}

void GifChooser::set_problem(core::GifProblem problem)
{
    switch (problem) {
    case core::GifProblem::RATE_LIMITED:
        problem_ = tr("You are rate limited from Klipy");
        break;
    case core::GifProblem::UNREACHABLE:
        problem_ = tr("Could not reach Klipy");
        break;
    case core::GifProblem::INVALID_KEY:
    case core::GifProblem::FAILED:
        problem_ = tr("Failed to retrieve GIFs from Klipy");
        break;
    }
}

void GifChooser::pick(int index)
{
    if (const GifInfo* gif = tiles_->at(index)) {
        emit chosen(gif->url);
    }
}

void GifChooser::toggle_saved(int index)
{
    if (const GifInfo* gif = tiles_->at(index)) {
        // A copy: the list it is in may be the one that changes.
        SavedGifs::instance().toggle(GifInfo { *gif });
    }
}

} // namespace binguschat::ui
