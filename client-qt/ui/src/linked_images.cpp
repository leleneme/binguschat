// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "linked_images.hpp"

#include "bridge.hpp"
#include "image_preview.hpp"

#include <QUrl>

#include <algorithm>
#include <array>

namespace binguschat::ui {

namespace {

    const QString LOAD_SETTING = QStringLiteral("messages.linked_images");
    const QString LOAD_ON_CLICK = QStringLiteral("click");

    constexpr qsizetype MAX_IMAGES = 4;

    bool names_image(const markdown::Run& run)
    {
        if (run.url.isEmpty() || run.masked || run.spoiler >= 0) {
            return false;
        }

        QUrl url { run.url };

        if (url.scheme() != QLatin1String("https")) {
            return false;
        }

        constexpr std::array ENDINGS { QLatin1String(".png"), QLatin1String(".jpg"), QLatin1String(".jpeg"), QLatin1String(".gif"), QLatin1String(".webp") };
        QString path = url.path();
        return std::ranges::any_of(ENDINGS, [&](QLatin1String ending) { return path.endsWith(ending, Qt::CaseInsensitive); });
    }

    // The app talks to Klipy anyway, to search it.
    bool on_klipy(const QString& url)
    {
        return QUrl { url }.host().endsWith(QLatin1String(".klipy.com"));
    }

} // namespace

LinkedImagePreference& LinkedImagePreference::instance()
{
    static LinkedImagePreference preference;
    return preference;
}

void LinkedImagePreference::set_load_all(bool load_all)
{
    if (load_all != load_all_) {
        load_all_ = load_all;
        emit setting_changed(LOAD_SETTING, load_all ? QStringLiteral("always") : LOAD_ON_CLICK);
        emit changed();
    }
}

void LinkedImagePreference::restore(const QHash<QString, QString>& settings)
{
    load_all_ = settings.value(LOAD_SETTING) != LOAD_ON_CLICK;
    emit changed();
}

LinkedImages::LinkedImages(Bridge& bridge, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
{
    connect(&LinkedImagePreference::instance(), &LinkedImagePreference::changed, this, &LinkedImages::changed);

    connect(&bridge_, &Bridge::linked_image_ready, this, [this](quint64 request, const QString& path) {
        if (QString url = waiting_.take(request); !url.isEmpty()) {
            QSize size = linked_image_size(path);
            images_.insert(url, { size.isValid() ? LinkedImage::State::READY : LinkedImage::State::FAILED, path, size });
            emit changed();
        }
    });

    connect(&bridge_, &Bridge::linked_image_failed, this, [this](quint64 request) {
        if (QString url = waiting_.take(request); !url.isEmpty()) {
            images_.insert(url, { .state = LinkedImage::State::FAILED, .file = { }, .size = { } });
            emit changed();
        }
    });
}

QStringList LinkedImages::links_in(const markdown::Document& document)
{
    QStringList links;

    for (const markdown::Block& block : document) {
        for (const markdown::Run& run : block.runs) {
            if (links.size() < MAX_IMAGES && names_image(run) && !links.contains(run.url)) {
                links.push_back(run.url);
            }
        }
    }

    return links;
}

bool LinkedImages::only_link(const markdown::Document& document)
{
    return document.size() == 1 && document.front().runs.size() == 1 && names_image(document.front().runs.front());
}

LinkedImage LinkedImages::find(const QString& url) const
{
    if (auto found = images_.constFind(url); found != images_.cend()) {
        return *found;
    }

    bool allowed = LinkedImagePreference::instance().load_all() || allowed_.contains(url) || on_klipy(url);
    return { .state = allowed ? LinkedImage::State::LOADING : LinkedImage::State::BLOCKED, .file = { }, .size = { } };
}

void LinkedImages::load(const QString& url)
{
    if (images_.contains(url) || find(url).state != LinkedImage::State::LOADING) {
        return;
    }

    // A busy core is asked again when the message next comes into view.
    if (quint64 request = bridge_.fetch_linked_image(url); request != 0) {
        waiting_.insert(request, url);
        images_.insert(url, { });
    }
}

void LinkedImages::allow(const QString& url)
{
    allowed_.insert(url);
    load(url);
    emit changed();
}

} // namespace binguschat::ui
