// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "gif_library.hpp"

#include <QBuffer>
#include <QMovie>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QString>
#include <QtQmlIntegration>

#include <memory>

namespace binguschat::ui {

// A GIF of Klipy's, filling the item and moving while it is visible. Draws nothing until it is here.
class GifImage : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(binguschat::ui::GifLibrary* library READ library WRITE set_library NOTIFY library_changed REQUIRED)
    Q_PROPERTY(QString source READ source WRITE set_source NOTIFY source_changed REQUIRED)
    Q_PROPERTY(qreal radius READ radius WRITE set_radius NOTIFY radius_changed)

public:
    explicit GifImage(QQuickItem* parent = nullptr);

    [[nodiscard]] GifLibrary* library() const noexcept { return library_; }
    void set_library(GifLibrary* library);
    [[nodiscard]] QString source() const { return source_; }
    void set_source(const QString& source);
    [[nodiscard]] qreal radius() const noexcept { return radius_; }
    void set_radius(qreal radius);

    void paint(QPainter* painter) override;

signals:
    void library_changed();
    void source_changed();
    void radius_changed();

protected:
    void componentComplete() override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;

private:
    void load();

    QPointer<GifLibrary> library_;
    QString source_;
    qreal radius_ = 0;

    // Before the movie, which reads from it.
    QBuffer file_;
    std::unique_ptr<QMovie> movie_;
};

} // namespace binguschat::ui
