// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

import QtQuick
import QtQuick.Shapes

// Work going on without a known end. Prefer showing the steps or early results when there are any.
Item {
    id: spinner

    property int size: Theme.icon_medium
    property color ink: Theme.accent
    property bool running: visible

    implicitWidth: size
    implicitHeight: size

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: Qt.alpha(spinner.ink, 0.2)
            strokeWidth: 2
            fillColor: "transparent"

            PathAngleArc {
                centerX: spinner.size / 2
                centerY: spinner.size / 2
                radiusX: spinner.size / 2 - 1
                radiusY: spinner.size / 2 - 1
                startAngle: 0
                sweepAngle: 360
            }
        }

        ShapePath {
            strokeColor: spinner.ink
            strokeWidth: 2
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap

            PathAngleArc {
                centerX: spinner.size / 2
                centerY: spinner.size / 2
                radiusX: spinner.size / 2 - 1
                radiusY: spinner.size / 2 - 1
                startAngle: -90
                sweepAngle: 100
            }
        }

        RotationAnimator on rotation {
            running: spinner.running
            from: 0
            to: 360
            duration: 900
            loops: Animation.Infinite
        }
    }
}
