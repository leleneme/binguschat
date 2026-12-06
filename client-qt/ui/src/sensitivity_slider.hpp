// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QWidget>

namespace binguschat::ui {

// The input sensitivity over the microphone's live level, from -100 to 0 dBFS: the level fills the
// bar, in the caution color below the threshold and green above it. Automatic hides the threshold
// and colors the level by whether it is sent.
class SensitivitySlider : public QWidget {
    Q_OBJECT

public:
    explicit SensitivitySlider(QWidget* parent = nullptr);

    [[nodiscard]] float threshold() const noexcept;
    void set_threshold(float threshold_db);
    void set_automatic(bool automatic);
    void set_level(float level_db, bool open);

    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;

signals:
    // While dragging too.
    void threshold_changed(float threshold_db);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    [[nodiscard]] QRectF track() const;
    [[nodiscard]] double position(float db) const;
    void drag_to(double x);
    void change_threshold(float threshold_db);

    float threshold_ = -50;
    float level_ = -100;
    bool open_ = false;
    bool automatic_ = false;
};

} // namespace binguschat::ui
