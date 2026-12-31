// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "video_thumbnails.hpp"

#include "video_file.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QMediaMetaData>
#include <QMediaPlayer>
#include <QSaveFile>
#include <QUrl>
#include <QVideoFrame>
#include <QVideoSink>

#include <algorithm>
#include <chrono>
#include <utility>

namespace binguschat::ui {

using namespace std::chrono_literals;

namespace {

    // As large as guilds keep them.
    constexpr QSize THUMBNAIL_SIZE { 800, 600 };

    constexpr int QUALITY = 85;
    constexpr auto TIME_LIMIT = 10s;

    // Many videos start with a black picture.
    constexpr qint64 LATEST_START = 1000;

    bool is_video(const QString& path)
    {
        QFile file { path };
        return file.open(QIODevice::ReadOnly) && starts_like_video(file.read(VIDEO_START_BYTES));
    }

} // namespace

struct VideoThumbnails::Job {
    QString key;
    QString path;
    QVideoSink sink;
    QMediaPlayer media;
    bool placed = false;
    bool saving = false;
};

VideoThumbnails::VideoThumbnails(QString directory, QObject* parent)
    : QObject { parent }
    , directory_ { std::move(directory) }
{
    writer_.setMaxThreadCount(1);
    deadline_.setSingleShot(true);
    deadline_.setInterval(TIME_LIMIT);
    connect(&deadline_, &QTimer::timeout, this, [this] { finish(false); });
}

VideoThumbnails::~VideoThumbnails()
{
    writer_.waitForDone();
}

QString VideoThumbnails::path(const QString& video)
{
    QFileInfo info { video };

    if (directory_.isEmpty() || !info.isFile()) {
        return { };
    }

    QString key = QStringLiteral("%1\n%2\n%3").arg(video).arg(info.size()).arg(info.lastModified().toMSecsSinceEpoch());

    if (auto found = entries_.constFind(key); found != entries_.constEnd()) {
        return found->path;
    }

    Entry entry;

    if (is_video(video)) {
        QByteArray name = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex();
        entry.path = QStringLiteral("%1/%2.jpg").arg(directory_, QString::fromLatin1(name));
        entry.ready = QFile::exists(entry.path);
    }

    entries_.insert(key, entry);

    if (!entry.path.isEmpty() && !entry.ready) {
        queue_.push_back({ key, video });
        next();
    }

    return entry.path;
}

QString VideoThumbnails::file(const QString& video)
{
    QString made = path(video);
    return !made.isEmpty() && QFile::exists(made) ? made : QString { };
}

void VideoThumbnails::next()
{
    if (job_ || queue_.isEmpty()) {
        return;
    }

    auto [key, video] = queue_.takeFirst();
    job_ = std::make_unique<Job>();
    job_->key = key;
    job_->path = entries_.value(key).path;
    QMediaPlayer* media = &job_->media;

    connect(
        &job_->sink, &QVideoSink::videoFrameChanged, this,
        [this](const QVideoFrame& frame) {
            if (job_ && job_->placed && !job_->saving && frame.isValid()) {
                job_->saving = true;
                save(frame.toImage());
            }
        },
        Qt::QueuedConnection);

    connect(
        media, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString& text) {
            qWarning("Cannot make a thumbnail: %s", qUtf8Printable(text));
            finish(false);
        },
        Qt::QueuedConnection);

    connect(
        media, &QMediaPlayer::mediaStatusChanged, this,
        [this](QMediaPlayer::MediaStatus status) {
            if (!job_ || job_->placed || (status != QMediaPlayer::LoadedMedia && status != QMediaPlayer::BufferedMedia)) {
                return;
            }

            if (!job_->media.hasVideo()) {
                finish(false);
                return;
            }

            job_->placed = true;
            job_->media.setPosition(std::min(LATEST_START, job_->media.duration() / 10));
            job_->media.pause();
        },
        Qt::QueuedConnection);

    deadline_.start();
    media->setVideoSink(&job_->sink);
    media->setSource(QUrl::fromLocalFile(video));
}

void VideoThumbnails::save(const QImage& image)
{
    writer_.start([this, image, key = job_->key, path = job_->path] {
        QSize size = image.size();
        QImage small = size.width() > THUMBNAIL_SIZE.width() || size.height() > THUMBNAIL_SIZE.height()
            ? image.scaled(THUMBNAIL_SIZE, Qt::KeepAspectRatio, Qt::SmoothTransformation)
            : image;

        QDir { }.mkpath(QFileInfo { path }.absolutePath());
        QSaveFile file { path };
        bool saved = !small.isNull() && file.open(QIODevice::WriteOnly) && small.convertToFormat(QImage::Format_RGB32).save(&file, "JPEG", QUALITY)
            && file.commit();

        QMetaObject::invokeMethod(this, [this, key, saved] {
            if (job_ && job_->key == key) {
                finish(saved);
            }
        }, Qt::QueuedConnection);
    });
}

void VideoThumbnails::finish(bool made)
{
    if (!job_) {
        return;
    }

    deadline_.stop();
    Entry& entry = entries_[job_->key];
    entry.ready = made;

    if (!made) {
        entry.path.clear();
    }

    job_.reset();

    if (made) {
        emit changed();
    }

    next();
}

} // namespace binguschat::ui
