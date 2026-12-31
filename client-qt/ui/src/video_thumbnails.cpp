// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "video_thumbnails.hpp"

#include "bridge.hpp"

#include <QFile>
#include <QIODevice>
#include <QImage>
#include <QMediaMetaData>
#include <QMediaPlayer>
#include <QSaveFile>
#include <QSize>
#include <QUrl>
#include <QVideoFrame>
#include <QVideoSink>
#include <QtEndian>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <utility>

namespace binguschat::ui {

namespace {

    // Enough for the first picture of nearly any video.
    constexpr qint64 START_BYTES = 1024 * 1024;

    // The index of a video that lasts for hours.
    constexpr qint64 MAX_INDEX_BYTES = 4 * 1024 * 1024;

    // Twice the size of a preview, for dense screens.
    constexpr QSize THUMBNAIL_SIZE { 800, 600 };

    // Nobody asked to open these files, so one made to take all the memory is left alone.
    constexpr qint64 MAX_PIXELS = 4096 * 4096;

    constexpr std::chrono::seconds DECODE_LIMIT { 10 };

    // Whether the bytes are of a kind the guild recognizes. The decoder guesses for itself and also
    // knows playlists, which would have it open other addresses.
    bool starts_like_a_video(const QByteArray& start)
    {
        return start.mid(4, 4) == "ftyp" || start.startsWith(QByteArrayLiteral("\x1a\x45\xdf\xa3"))
            || (start.startsWith("RIFF") && start.mid(8, 4) == "AVI ");
    }

    // Where the index of an MP4 or QuickTime file is when it comes after the pictures, as cameras
    // write it. The file is a list of boxes, each with its length and kind first.
    std::optional<qint64> index_after_pictures(const QByteArray& start, qint64 size)
    {
        if (start.mid(4, 4) != "ftyp") {
            return std::nullopt;
        }

        qint64 at = 0;

        while (at + 16 <= start.size()) {
            const char* box = start.constData() + at;
            quint64 length = qFromBigEndian<quint32>(box);

            // A length of 1 stands for a longer one after the kind.
            if (length == 1) {
                length = qFromBigEndian<quint64>(box + 8);
            }

            if (std::memcmp(box + 4, "moov", 4) == 0 || length < 8 || length >= static_cast<quint64>(size - at)) {
                return std::nullopt;
            }

            at += static_cast<qint64>(length);
        }

        return at;
    }

} // namespace

// A file of which only some parts are here. It ends wherever one is missing: the decoder reads ahead,
// and a failure there would come before the picture it already has.
class VideoThumbnails::Parts : public QIODevice {
public:
    Parts(qint64 size, QObject* parent)
        : QIODevice { parent }
        , size_ { size }
    {
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }

    ~Parts() override
    {
        // Its thread reads from here.
        media.reset();
    }

    Parts(const Parts&) = delete;
    Parts& operator=(const Parts&) = delete;
    Parts(Parts&&) = delete;
    Parts& operator=(Parts&&) = delete;

    void add(qint64 offset, QByteArray bytes) { parts_.push_back({ offset, std::move(bytes) }); }

    [[nodiscard]] qint64 size() const override { return size_; }
    [[nodiscard]] bool atEnd() const override { return part_here() == nullptr; }

    QVideoSink sink;
    std::unique_ptr<QMediaPlayer> media;

protected:
    qint64 readData(char* data, qint64 most) override
    {
        const Part* part = part_here();

        if (part == nullptr) {
            return -1;
        }

        qint64 from = pos() - part->offset;
        qint64 count = std::min(most, part->bytes.size() - from);
        std::memcpy(data, part->bytes.constData() + from, static_cast<std::size_t>(count));
        return count;
    }

    qint64 writeData(const char*, qint64) override { return -1; }

private:
    struct Part {
        qint64 offset;
        QByteArray bytes;
    };

    // The one with the next byte to read, or null.
    [[nodiscard]] const Part* part_here() const
    {
        auto part = std::ranges::find_if(parts_, [at = pos()](const Part& p) { return at >= p.offset && at < p.offset + p.bytes.size(); });
        return part != parts_.end() ? &*part : nullptr;
    }

    qint64 size_;
    QList<Part> parts_;
};

VideoThumbnails::VideoThumbnails(Bridge& bridge, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
{
    deadline_.setSingleShot(true);
    deadline_.setInterval(DECODE_LIMIT);

    connect(&deadline_, &QTimer::timeout, this, [this] { finish({ }); });

    connect(&bridge_, &Bridge::attachment_ready, this, [this](quint64 request, const QString& path) {
        if (request == request_ && current_) {
            add_part(path);
        }
    });

    connect(&bridge_, &Bridge::attachment_failed, this, [this](quint64 request) {
        if (request == request_ && current_) {
            finish({ });
        }
    });
}

VideoThumbnails::~VideoThumbnails()
{
    // Its thread reports to this object.
    delete parts_;
}

QString VideoThumbnails::file(const QString& origin, const QString& attachment_id, qint64 size)
{
    if (origin.isEmpty() || attachment_id.isEmpty() || size <= 0) {
        return { };
    }

    QString key = origin + u'\n' + attachment_id;

    if (auto found = files_.constFind(key); found != files_.constEnd()) {
        return *found;
    }

    QString file = bridge_.cached_thumbnail(origin, attachment_id);
    files_.insert(key, file);

    if (file.isEmpty()) {
        queue_.push_back({ origin, attachment_id, size });
        next();
    }

    return file;
}

void VideoThumbnails::next()
{
    if (current_ || queue_.isEmpty()) {
        return;
    }

    Video video = queue_.takeLast();
    offset_ = 0;
    request_ = bridge_.fetch_attachment_part(video.origin, video.attachment_id, 0, START_BYTES);

    if (request_ == 0) {
        // A busy core is asked again on the next paint.
        files_.remove(video.origin + u'\n' + video.attachment_id);
        return;
    }

    parts_ = new Parts { video.size, this };
    current_ = std::move(video);
}

void VideoThumbnails::add_part(const QString& path)
{
    QFile file { path };
    QByteArray bytes = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray { };
    file.remove();

    if (bytes.isEmpty() || (offset_ == 0 && !starts_like_a_video(bytes))) {
        finish({ });
        return;
    }

    parts_->add(offset_, bytes);

    if (auto index = offset_ == 0 ? index_after_pictures(bytes, current_->size) : std::nullopt) {
        offset_ = *index;
        request_ = bridge_.fetch_attachment_part(current_->origin, current_->attachment_id, offset_, MAX_INDEX_BYTES);

        if (request_ == 0) {
            finish({ });
        }

        return;
    }

    decode();
}

void VideoThumbnails::decode()
{
    parts_->media = std::make_unique<QMediaPlayer>();
    QMediaPlayer* media = parts_->media.get();

    // On the media's own thread, which is where converting and writing the picture belongs too.
    connect(
        &parts_->sink, &QVideoSink::videoFrameChanged, this,
        [this, parts = parts_, path = bridge_.thumbnail_path(current_->origin, current_->attachment_id),
            done = std::make_shared<std::atomic_flag>()](const QVideoFrame& frame) {
            if (!frame.isValid() || done->test_and_set()) {
                return;
            }

            QImage image = frame.toImage();

            if (image.width() > THUMBNAIL_SIZE.width() || image.height() > THUMBNAIL_SIZE.height()) {
                image = image.scaled(THUMBNAIL_SIZE, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            }

            QSaveFile file { path };
            bool saved = !image.isNull() && file.open(QIODevice::WriteOnly) && image.convertToFormat(QImage::Format_RGB32).save(&file, "JPEG") && file.commit();

            QMetaObject::invokeMethod(
                this,
                [this, parts, made = saved ? path : QString { }] {
                    if (parts != nullptr && parts == parts_) {
                        finish(made);
                    }
                },
                Qt::QueuedConnection);
        },
        Qt::DirectConnection);

    connect(media, &QMediaPlayer::errorOccurred, this, [this] { finish({ }); });

    connect(media, &QMediaPlayer::mediaStatusChanged, this, [this, media](QMediaPlayer::MediaStatus status) {
        if (status == QMediaPlayer::LoadedMedia) {
            QSize size = media->metaData().value(QMediaMetaData::Resolution).toSize();

            if (size.isEmpty() || qint64 { size.width() } * size.height() > MAX_PIXELS) {
                finish({ });
            } else {
                media->pause();
            }
        }
    });

    deadline_.start();
    media->setVideoSink(&parts_->sink);
    media->setSourceDevice(parts_);
}

void VideoThumbnails::finish(const QString& file)
{
    if (!current_) {
        return;
    }

    deadline_.stop();

    // Later: this may be a signal of its own.
    parts_->deleteLater();
    parts_ = nullptr;

    Video done = *std::exchange(current_, std::nullopt);

    if (!file.isEmpty()) {
        files_.insert(done.origin + u'\n' + done.attachment_id, file);
        emit changed();
    }

    next();
}

} // namespace binguschat::ui
