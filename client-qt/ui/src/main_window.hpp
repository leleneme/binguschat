// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QMainWindow>

class QLabel;
class QLineEdit;
class QPushButton;

namespace binguschat::ui {

class Bridge;

// A placeholder window that proves the round trip through the core: type text, ping, see the reply.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(Bridge& bridge, QWidget* parent = nullptr);

    [[nodiscard]] QString reply_text() const;

private:
    void send_ping();

    Bridge& bridge_;
    QLineEdit* input_ = nullptr;
    QPushButton* send_ = nullptr;
    QLabel* reply_ = nullptr;
};

} // namespace binguschat::ui
