// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QObject>
#include <QPointer>
#include <QSize>
#include <QString>
#include <QTimer>
#include <QWidget>
#include <QtQmlIntegration>

class QQuickWidget;

namespace binguschat::ui {

class AttachmentPreviews;

struct ViewedPicture {
    QString id;
    QString filename;

    // The file when it is already on this device, as for an unsent picture.
    QString file;

    // The size in pixels the guild reported, for the space shown while it downloads.
    QSize size;

    // Who sent it and when.
    QString caption;
};

// What the image viewer shows, for its QML: the picture once it is on this device, or why it is
// not, and a short note after saving it. The QML reports how it is zoomed and where the pointer is.
class PictureView : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by ImageViewer")

    Q_PROPERTY(QString source READ source NOTIFY changed)
    Q_PROPERTY(bool animated READ animated NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString caption READ caption CONSTANT)

    // The size the guild reported, for the space shown while the picture downloads.
    Q_PROPERTY(QSize expected_size READ expected_size CONSTANT)

    Q_PROPERTY(bool can_save READ can_save NOTIFY changed)
    Q_PROPERTY(QString toast READ toast NOTIFY toast_changed)

    // Set by the QML: whether the picture is shown larger than fitted, at what scale, and what the
    // pointer is over ("zoom-in", "zoom-out", "drag" or nothing).
    Q_PROPERTY(bool loaded MEMBER loaded_ NOTIFY state_changed)
    Q_PROPERTY(bool zoomed MEMBER zoomed_ NOTIFY state_changed)
    Q_PROPERTY(qreal scale MEMBER scale_ NOTIFY state_changed)
    Q_PROPERTY(QString pointer MEMBER pointer_ NOTIFY pointer_changed)

public:
    PictureView(AttachmentPreviews* previews, const QString& origin, ViewedPicture picture, QObject* parent = nullptr);

    [[nodiscard]] QString source() const;
    [[nodiscard]] bool animated() const noexcept { return animated_; }
    [[nodiscard]] QString error() const { return error_; }
    [[nodiscard]] QString caption() const { return picture_.caption; }
    [[nodiscard]] QSize expected_size() const { return picture_.size; }
    [[nodiscard]] bool can_save() const noexcept { return !file_.isEmpty(); }
    [[nodiscard]] QString toast() const { return toast_; }
    [[nodiscard]] bool loaded() const noexcept { return loaded_; }
    [[nodiscard]] bool zoomed() const noexcept { return zoomed_; }
    [[nodiscard]] qreal scale() const noexcept { return scale_; }
    [[nodiscard]] QString pointer() const { return pointer_; }
    [[nodiscard]] QString file() const { return file_; }
    [[nodiscard]] QString filename() const { return picture_.filename; }

    void show_toast(const QString& text);

    // The picture could not be opened from its file.
    Q_INVOKABLE void failed();

    Q_INVOKABLE void save();

    // The QML ends its closing animation by calling this.
    Q_INVOKABLE void close();

signals:
    void changed();
    void toast_changed();
    void state_changed();
    void pointer_changed();
    void save_requested();
    void close_requested();

private:
    void load(const QString& file);

    QPointer<AttachmentPreviews> previews_;
    QString origin_;
    ViewedPicture picture_;
    QString file_;
    bool animated_ = false;
    QString error_;
    QString toast_;
    QTimer toast_timer_;
    bool loaded_ = false;
    bool zoomed_ = false;
    qreal scale_ = 1;
    QString pointer_;
};

// A picture shown over the whole window on a dark backdrop: fitted, zoomed to actual size by a click
// (or step by step with Ctrl and the wheel, or a pinch), panned by dragging or the wheel while
// zoomed, with the zoom and the opening and closing animated. Escape, the close button or a click
// outside the picture closes it.
class ImageViewer : public QWidget {
    Q_OBJECT

public:
    ImageViewer(AttachmentPreviews* previews, const QString& origin, ViewedPicture picture, QWidget* window);
    ~ImageViewer() override;

    // Shows it over its window and takes the keyboard focus.
    void open();

    [[nodiscard]] bool loaded() const noexcept;
    [[nodiscard]] bool zoomed() const noexcept;
    [[nodiscard]] qreal scale() const noexcept;

signals:
    void notice(const QString& message);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void dismiss();
    void save();
    void update_cursor();

    PictureView* view_;
    QQuickWidget* quick_;
    QPointer<QWidget> previous_focus_;
    bool closing_ = false;
};

} // namespace binguschat::ui
