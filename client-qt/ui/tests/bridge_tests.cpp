// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "bridge.hpp"

#include <QSignalSpy>
#include <QTest>

using binguschat::ui::Bridge;

class BridgeTests : public QObject {
    Q_OBJECT

private slots:
    void ping_round_trips_through_the_core_threads()
    {
        Bridge bridge;
        QSignalSpy pongs { &bridge, &Bridge::pong };

        quint64 request = bridge.ping(QStringLiteral("héllo"));
        QVERIFY(request != 0);
        QVERIFY(pongs.wait(5000));

        auto arguments = pongs.takeFirst();
        QCOMPARE(arguments.at(0).toULongLong(), request);
        QCOMPARE(arguments.at(1).toString(), QStringLiteral("héllo"));
        QCOMPARE(arguments.at(2).toULongLong(), 1ULL);
    }

    void destroying_the_bridge_with_events_pending_is_safe()
    {
        for (int round = 0; round < 20; ++round) {
            Bridge bridge;

            for (int index = 0; index < 10; ++index) {
                QVERIFY(bridge.ping(QStringLiteral("x")) != 0);
            }
        }
    }
};

QTEST_GUILESS_MAIN(BridgeTests)
#include "bridge_tests.moc"
