// SPDX-License-Identifier: MIT
// Lucide/Feather artwork: LICENSES/lucide-ISC.txt. The web gallery's original
// 24x24 paths, with SVG arcs converted to cubic curves for Qt.
#include <shadcn/werk_icons.hpp>

#include <QApplication>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>

namespace shadcn {
namespace {
QPainterPath artwork(const QString& name) {
    QPainterPath path;
    if (name == QLatin1String("archive")) {
        path.moveTo(4, 8);
        path.lineTo(4, 19);
        path.cubicTo(4, 20.1046, 4.8954, 21, 6, 21);
        path.lineTo(18, 21);
        path.cubicTo(19.1046, 21, 20, 20.1046, 20, 19);
        path.lineTo(20, 8);
        path.moveTo(2, 3);
        path.lineTo(22, 3);
        path.lineTo(22, 8);
        path.lineTo(2, 8);
        path.closeSubpath();
        path.moveTo(10, 12);
        path.lineTo(14, 12);
        return path;
    }
    if (name == QLatin1String("arrow-down")) {
        path.moveTo(5, 12);
        path.lineTo(12, 19);
        path.lineTo(19, 12);
        path.moveTo(12, 19);
        path.lineTo(12, 5);
        return path;
    }
    if (name == QLatin1String("arrow-up")) {
        path.moveTo(5, 12);
        path.lineTo(12, 5);
        path.lineTo(19, 12);
        path.moveTo(12, 19);
        path.lineTo(12, 5);
        return path;
    }
    if (name == QLatin1String("brain")) {
        path.moveTo(12, 5);
        path.cubicTo(11.9724, 3.3431, 10.6069, 2.0224, 8.95, 2.05);
        path.cubicTo(7.2931, 2.0776, 5.9724, 3.4431, 6, 5.1);
        path.cubicTo(4.8049, 5.4101, 3.82, 6.2547, 3.3313, 7.3885);
        path.cubicTo(2.8426, 8.5223, 2.9048, 9.8183, 3.5, 10.9);
        path.cubicTo(2.4627, 11.7252, 1.9015, 13.0107, 2.0017, 14.3324);
        path.cubicTo(2.1018, 15.6542, 2.8502, 16.8405, 4, 17.5);
        path.cubicTo(3.8619, 19.7091, 5.5409, 21.6119, 7.75, 21.75);
        path.cubicTo(9.9591, 21.8881, 11.8619, 20.2091, 12, 18);
        path.closeSubpath();
        path.moveTo(12, 5);
        path.cubicTo(12.0276, 3.3431, 13.3931, 2.0224, 15.05, 2.05);
        path.cubicTo(16.7069, 2.0776, 18.0276, 3.4431, 18, 5.1);
        path.cubicTo(19.1951, 5.4101, 20.18, 6.2547, 20.6687, 7.3885);
        path.cubicTo(21.1574, 8.5223, 21.0952, 9.8183, 20.5, 10.9);
        path.cubicTo(21.5373, 11.7252, 22.0985, 13.0107, 21.9983, 14.3324);
        path.cubicTo(21.8982, 15.6542, 21.1498, 16.8405, 20, 17.5);
        path.cubicTo(20.1381, 19.7091, 18.4591, 21.6119, 16.25, 21.75);
        path.cubicTo(14.0409, 21.8881, 12.1381, 20.2091, 12, 18);
        path.closeSubpath();
        return path;
    }
    if (name == QLatin1String("check")) {
        path.moveTo(20, 6);
        path.lineTo(9, 17);
        path.lineTo(4, 12);
        return path;
    }
    if (name == QLatin1String("chevron-down")) {
        path.moveTo(6, 9);
        path.lineTo(12, 15);
        path.lineTo(18, 9);
        return path;
    }
    if (name == QLatin1String("chevron-left")) {
        path.moveTo(15, 18);
        path.lineTo(9, 12);
        path.lineTo(15, 6);
        return path;
    }
    if (name == QLatin1String("chevron-right")) {
        path.moveTo(9, 18);
        path.lineTo(15, 12);
        path.lineTo(9, 6);
        return path;
    }
    if (name == QLatin1String("chevron-up")) {
        path.moveTo(18, 15);
        path.lineTo(12, 9);
        path.lineTo(6, 15);
        return path;
    }
    if (name == QLatin1String("circle")) {
        path.moveTo(22, 12);
        path.cubicTo(22, 17.5228, 17.5228, 22, 12, 22);
        path.cubicTo(6.4772, 22, 2, 17.5228, 2, 12);
        path.cubicTo(2, 6.4772, 6.4772, 2, 12, 2);
        path.cubicTo(17.5228, 2, 22, 6.4772, 22, 12);
        path.closeSubpath();
        return path;
    }
    if (name == QLatin1String("circle-check")) {
        path.moveTo(22, 12);
        path.cubicTo(22, 17.5228, 17.5228, 22, 12, 22);
        path.cubicTo(6.4772, 22, 2, 17.5228, 2, 12);
        path.cubicTo(2, 6.4772, 6.4772, 2, 12, 2);
        path.cubicTo(17.5228, 2, 22, 6.4772, 22, 12);
        path.closeSubpath();
        path.moveTo(9, 12);
        path.lineTo(11, 14);
        path.lineTo(15, 10);
        return path;
    }
    if (name == QLatin1String("circle-dot")) {
        path.moveTo(22, 12);
        path.cubicTo(22, 17.5228, 17.5228, 22, 12, 22);
        path.cubicTo(6.4772, 22, 2, 17.5228, 2, 12);
        path.cubicTo(2, 6.4772, 6.4772, 2, 12, 2);
        path.cubicTo(17.5228, 2, 22, 6.4772, 22, 12);
        path.closeSubpath();
        path.moveTo(13, 12);
        path.cubicTo(13, 12.5523, 12.5523, 13, 12, 13);
        path.cubicTo(11.4477, 13, 11, 12.5523, 11, 12);
        path.cubicTo(11, 11.4477, 11.4477, 11, 12, 11);
        path.cubicTo(12.5523, 11, 13, 11.4477, 13, 12);
        path.closeSubpath();
        return path;
    }
    if (name == QLatin1String("circle-x")) {
        path.moveTo(22, 12);
        path.cubicTo(22, 17.5228, 17.5228, 22, 12, 22);
        path.cubicTo(6.4772, 22, 2, 17.5228, 2, 12);
        path.cubicTo(2, 6.4772, 6.4772, 2, 12, 2);
        path.cubicTo(17.5228, 2, 22, 6.4772, 22, 12);
        path.closeSubpath();
        path.moveTo(15, 9);
        path.lineTo(9, 15);
        path.moveTo(9, 9);
        path.lineTo(15, 15);
        return path;
    }
    if (name == QLatin1String("code")) {
        path.moveTo(16, 18);
        path.lineTo(22, 12);
        path.lineTo(16, 6);
        path.moveTo(8, 6);
        path.lineTo(2, 12);
        path.lineTo(8, 18);
        return path;
    }
    if (name == QLatin1String("copy")) {
        path.moveTo(10, 8);
        path.lineTo(20, 8);
        path.cubicTo(21.1046, 8, 22, 8.8954, 22, 10);
        path.lineTo(22, 20);
        path.cubicTo(22, 21.1046, 21.1046, 22, 20, 22);
        path.lineTo(10, 22);
        path.cubicTo(8.8954, 22, 8, 21.1046, 8, 20);
        path.lineTo(8, 10);
        path.cubicTo(8, 8.8954, 8.8954, 8, 10, 8);
        path.closeSubpath();
        path.moveTo(4, 16);
        path.cubicTo(2.8954, 16, 2, 15.1046, 2, 14);
        path.lineTo(2, 4);
        path.cubicTo(2, 2.8954, 2.8954, 2, 4, 2);
        path.lineTo(14, 2);
        path.cubicTo(15.1046, 2, 16, 2.8954, 16, 4);
        return path;
    }
    if (name == QLatin1String("ellipsis")) {
        path.moveTo(4, 12);
        path.lineTo(4.01, 12);
        path.moveTo(12, 12);
        path.lineTo(12.01, 12);
        path.moveTo(20, 12);
        path.lineTo(20.01, 12);
        return path;
    }
    if (name == QLatin1String("eye")) {
        path.moveTo(2, 12);
        path.cubicTo(2, 12, 5.5, 5, 12, 5);
        path.cubicTo(18.5, 5, 22, 12, 22, 12);
        path.cubicTo(22, 12, 18.5, 19, 12, 19);
        path.cubicTo(5.5, 19, 2, 12, 2, 12);
        path.closeSubpath();
        path.moveTo(15, 12);
        path.cubicTo(15, 13.6569, 13.6569, 15, 12, 15);
        path.cubicTo(10.3431, 15, 9, 13.6569, 9, 12);
        path.cubicTo(9, 10.3431, 10.3431, 9, 12, 9);
        path.cubicTo(13.6569, 9, 15, 10.3431, 15, 12);
        path.closeSubpath();
        return path;
    }
    if (name == QLatin1String("file")) {
        path.moveTo(15, 2);
        path.lineTo(6, 2);
        path.cubicTo(4.8954, 2, 4, 2.8954, 4, 4);
        path.lineTo(4, 20);
        path.cubicTo(4, 21.1046, 4.8954, 22, 6, 22);
        path.lineTo(18, 22);
        path.cubicTo(19.1046, 22, 20, 21.1046, 20, 20);
        path.lineTo(20, 7);
        path.closeSubpath();
        path.moveTo(14, 2);
        path.lineTo(14, 6);
        path.cubicTo(14, 7.1046, 14.8954, 8, 16, 8);
        path.lineTo(20, 8);
        return path;
    }
    if (name == QLatin1String("folder")) {
        path.moveTo(3, 6);
        path.cubicTo(3, 4.8954, 3.8954, 4, 5, 4);
        path.lineTo(10, 4);
        path.lineTo(12, 7);
        path.lineTo(19, 7);
        path.cubicTo(20.1046, 7, 21, 7.8954, 21, 9);
        path.lineTo(21, 18);
        path.cubicTo(21, 19.1046, 20.1046, 20, 19, 20);
        path.lineTo(5, 20);
        path.cubicTo(3.8954, 20, 3, 19.1046, 3, 18);
        path.closeSubpath();
        return path;
    }
    if (name == QLatin1String("folder-open")) {
        path.moveTo(2, 18);
        path.lineTo(2, 6);
        path.cubicTo(2, 4.8954, 2.8954, 4, 4, 4);
        path.lineTo(9, 4);
        path.lineTo(11, 7);
        path.lineTo(18, 7);
        path.cubicTo(19.1046, 7, 20, 7.8954, 20, 9);
        path.lineTo(20, 11);
        path.moveTo(2, 19);
        path.lineTo(5, 11);
        path.lineTo(22, 11);
        path.lineTo(19, 19);
        path.closeSubpath();
        return path;
    }
    if (name == QLatin1String("globe")) {
        path.moveTo(22, 12);
        path.cubicTo(22, 17.5228, 17.5228, 22, 12, 22);
        path.cubicTo(6.4772, 22, 2, 17.5228, 2, 12);
        path.cubicTo(2, 6.4772, 6.4772, 2, 12, 2);
        path.cubicTo(17.5228, 2, 22, 6.4772, 22, 12);
        path.closeSubpath();
        path.moveTo(12, 2);
        path.cubicTo(6.6667, 7.6, 6.6667, 16.4, 12, 22);
        path.cubicTo(17.3333, 16.4, 17.3333, 7.6, 12, 2);
        path.moveTo(2, 12);
        path.lineTo(22, 12);
        return path;
    }
    if (name == QLatin1String("list-todo")) {
        path.moveTo(3, 5);
        path.lineTo(9, 5);
        path.lineTo(9, 11);
        path.lineTo(3, 11);
        path.closeSubpath();
        path.moveTo(3, 17);
        path.lineTo(5, 19);
        path.lineTo(9, 15);
        path.moveTo(13, 6);
        path.lineTo(21, 6);
        path.moveTo(13, 12);
        path.lineTo(21, 12);
        path.moveTo(13, 18);
        path.lineTo(21, 18);
        return path;
    }
    if (name == QLatin1String("loader")) {
        path.moveTo(21, 12);
        path.cubicTo(20.9798, 15.8965, 18.4545, 19.3375, 14.7433, 20.5251);
        path.cubicTo(11.0322, 21.7128, 6.9782, 20.3774, 4.6995, 17.2166);
        path.cubicTo(2.4208, 14.0558, 2.4349, 9.7876, 4.7345, 6.642);
        path.cubicTo(7.0341, 3.4963, 11.0968, 2.1878, 14.8, 3.4);
        return path;
    }
    if (name == QLatin1String("moon")) {
        path.moveTo(20.98, 13.35);
        path.cubicTo(17.39, 15.3, 12.92, 13.98, 10.97, 10.4);
        path.cubicTo(9.7, 8.08, 9.8, 5.29, 11.17, 3.04);
        path.cubicTo(6.23, 3.5, 2.59, 7.88, 3.04, 12.83);
        path.cubicTo(3.5, 17.77, 7.88, 21.41, 12.83, 20.96);
        path.cubicTo(16.98, 20.57, 20.34, 17.47, 20.98, 13.35);
        path.closeSubpath();
        return path;
    }
    if (name == QLatin1String("sun")) {
        path.addEllipse(QPointF(12, 12), 4, 4);
        for (const QPointF direction : {QPointF(1, 0), QPointF(.707, .707), QPointF(0, 1), QPointF(-.707, .707)}) {
            for (int sign : {-1, 1}) {
                path.moveTo(QPointF(12, 12) + direction * (8 * sign));
                path.lineTo(QPointF(12, 12) + direction * (10 * sign));
            }
        }
        return path;
    }
    if (name == QLatin1String("minus")) {
        path.moveTo(5, 12);
        path.lineTo(19, 12);
        return path;
    }
    if (name == QLatin1String("panel-bottom")) {
        path.moveTo(5, 3);
        path.lineTo(19, 3);
        path.cubicTo(20.1046, 3, 21, 3.8954, 21, 5);
        path.lineTo(21, 19);
        path.cubicTo(21, 20.1046, 20.1046, 21, 19, 21);
        path.lineTo(5, 21);
        path.cubicTo(3.8954, 21, 3, 20.1046, 3, 19);
        path.lineTo(3, 5);
        path.cubicTo(3, 3.8954, 3.8954, 3, 5, 3);
        path.closeSubpath();
        path.moveTo(3, 15);
        path.lineTo(21, 15);
        return path;
    }
    if (name == QLatin1String("panel-left")) {
        path.moveTo(5, 3);
        path.lineTo(19, 3);
        path.cubicTo(20.1046, 3, 21, 3.8954, 21, 5);
        path.lineTo(21, 19);
        path.cubicTo(21, 20.1046, 20.1046, 21, 19, 21);
        path.lineTo(5, 21);
        path.cubicTo(3.8954, 21, 3, 20.1046, 3, 19);
        path.lineTo(3, 5);
        path.cubicTo(3, 3.8954, 3.8954, 3, 5, 3);
        path.closeSubpath();
        path.moveTo(9, 3);
        path.lineTo(9, 21);
        return path;
    }
    if (name == QLatin1String("panel-right")) {
        path.moveTo(5, 3);
        path.lineTo(19, 3);
        path.cubicTo(20.1046, 3, 21, 3.8954, 21, 5);
        path.lineTo(21, 19);
        path.cubicTo(21, 20.1046, 20.1046, 21, 19, 21);
        path.lineTo(5, 21);
        path.cubicTo(3.8954, 21, 3, 20.1046, 3, 19);
        path.lineTo(3, 5);
        path.cubicTo(3, 3.8954, 3.8954, 3, 5, 3);
        path.closeSubpath();
        path.moveTo(15, 3);
        path.lineTo(15, 21);
        return path;
    }
    if (name == QLatin1String("panel-top")) {
        path.moveTo(5, 3);
        path.lineTo(19, 3);
        path.cubicTo(20.1046, 3, 21, 3.8954, 21, 5);
        path.lineTo(21, 19);
        path.cubicTo(21, 20.1046, 20.1046, 21, 19, 21);
        path.lineTo(5, 21);
        path.cubicTo(3.8954, 21, 3, 20.1046, 3, 19);
        path.lineTo(3, 5);
        path.cubicTo(3, 3.8954, 3.8954, 3, 5, 3);
        path.closeSubpath();
        path.moveTo(3, 9);
        path.lineTo(21, 9);
        return path;
    }
    if (name == QLatin1String("pencil")) {
        path.moveTo(21.2, 6.8);
        path.cubicTo(22.3046, 5.6954, 22.3046, 3.9046, 21.2, 2.8);
        path.cubicTo(20.0954, 1.6954, 18.3046, 1.6954, 17.2, 2.8);
        path.lineTo(3.8, 16.2);
        path.lineTo(2, 22);
        path.lineTo(7.8, 20.2);
        path.closeSubpath();
        path.moveTo(15, 5);
        path.lineTo(19, 9);
        return path;
    }
    if (name == QLatin1String("pin")) {
        path.moveTo(12, 17);
        path.lineTo(12, 22);
        path.moveTo(5, 17);
        path.lineTo(19, 17);
        path.lineTo(19, 15);
        path.lineTo(16, 12);
        path.lineTo(16, 6);
        path.lineTo(18, 4);
        path.lineTo(18, 2);
        path.lineTo(6, 2);
        path.lineTo(6, 4);
        path.lineTo(8, 6);
        path.lineTo(8, 12);
        path.lineTo(5, 15);
        path.closeSubpath();
        return path;
    }
    if (name == QLatin1String("play")) {
        path.moveTo(6, 3);
        path.lineTo(20, 12);
        path.lineTo(6, 21);
        path.closeSubpath();
        return path;
    }
    if (name == QLatin1String("plus")) {
        path.moveTo(5, 12);
        path.lineTo(19, 12);
        path.moveTo(12, 5);
        path.lineTo(12, 19);
        return path;
    }
    if (name == QLatin1String("retry")) {
        path.moveTo(21, 12);
        path.cubicTo(21, 7.0294, 16.9706, 3, 12, 3);
        path.cubicTo(9.484, 3.0095, 7.069, 3.9912, 5.26, 5.74);
        path.lineTo(3, 8);
        path.moveTo(3, 3);
        path.lineTo(3, 8);
        path.lineTo(8, 8);
        path.moveTo(3, 12);
        path.cubicTo(3, 16.9706, 7.0294, 21, 12, 21);
        path.cubicTo(14.516, 20.9905, 16.931, 20.0088, 18.74, 18.26);
        path.lineTo(21, 16);
        path.moveTo(16, 16);
        path.lineTo(21, 16);
        path.lineTo(21, 21);
        return path;
    }
    if (name == QLatin1String("search")) {
        path.moveTo(21, 21);
        path.lineTo(16.7, 16.7);
        path.moveTo(19, 11);
        path.cubicTo(19, 15.4183, 15.4183, 19, 11, 19);
        path.cubicTo(6.5817, 19, 3, 15.4183, 3, 11);
        path.cubicTo(3, 6.5817, 6.5817, 3, 11, 3);
        path.cubicTo(15.4183, 3, 19, 6.5817, 19, 11);
        path.closeSubpath();
        return path;
    }
    if (name == QLatin1String("shield")) {
        path.moveTo(20, 13);
        path.cubicTo(20, 18, 16.5, 20.5, 12.3, 22);
        path.cubicTo(12.1047, 22.0614, 11.8953, 22.0614, 11.7, 22);
        path.cubicTo(7.5, 20.5, 4, 18, 4, 13);
        path.lineTo(4, 6);
        path.cubicTo(4, 5.4477, 4.4477, 5, 5, 5);
        path.cubicTo(7, 5, 9.5, 3.8, 11.2, 2.3);
        path.cubicTo(11.6555, 1.8926, 12.3445, 1.8926, 12.8, 2.3);
        path.cubicTo(14.5, 3.8, 17, 5, 19, 5);
        path.cubicTo(19.5523, 5, 20, 5.4477, 20, 6);
        path.closeSubpath();
        return path;
    }
    if (name == QLatin1String("sparkles")) {
        path.moveTo(12, 3);
        path.lineTo(13.9, 8.8);
        path.cubicTo(14.0967, 9.4186, 14.5814, 9.9033, 15.2, 10.1);
        path.lineTo(21, 12);
        path.lineTo(15.2, 13.9);
        path.cubicTo(14.5814, 14.0967, 14.0967, 14.5814, 13.9, 15.2);
        path.lineTo(12, 21);
        path.lineTo(10.1, 15.2);
        path.cubicTo(9.9033, 14.5814, 9.4186, 14.0967, 8.8, 13.9);
        path.lineTo(3, 12);
        path.lineTo(8.8, 10.1);
        path.cubicTo(9.4186, 9.9033, 9.9033, 9.4186, 10.1, 8.8);
        path.closeSubpath();
        return path;
    }
    if (name == QLatin1String("split-horizontal")) {
        path.moveTo(5, 3);
        path.lineTo(19, 3);
        path.cubicTo(20.1046, 3, 21, 3.8954, 21, 5);
        path.lineTo(21, 19);
        path.cubicTo(21, 20.1046, 20.1046, 21, 19, 21);
        path.lineTo(5, 21);
        path.cubicTo(3.8954, 21, 3, 20.1046, 3, 19);
        path.lineTo(3, 5);
        path.cubicTo(3, 3.8954, 3.8954, 3, 5, 3);
        path.closeSubpath();
        path.moveTo(12, 3);
        path.lineTo(12, 21);
        return path;
    }
    if (name == QLatin1String("square")) {
        path.moveTo(6, 6);
        path.lineTo(18, 6);
        path.lineTo(18, 18);
        path.lineTo(6, 18);
        path.closeSubpath();
        return path;
    }
    if (name == QLatin1String("terminal")) {
        path.moveTo(4, 17);
        path.lineTo(10, 11);
        path.lineTo(4, 5);
        path.moveTo(12, 19);
        path.lineTo(20, 19);
        return path;
    }
    if (name == QLatin1String("transfer")) {
        path.moveTo(3, 8);
        path.lineTo(20, 8);
        path.lineTo(16, 4);
        path.moveTo(21, 16);
        path.lineTo(4, 16);
        path.lineTo(8, 20);
        return path;
    }
    if (name == QLatin1String("trash")) {
        path.moveTo(3, 6);
        path.lineTo(21, 6);
        path.moveTo(19, 6);
        path.lineTo(19, 20);
        path.cubicTo(19, 21.1046, 18.1046, 22, 17, 22);
        path.lineTo(7, 22);
        path.cubicTo(5.8954, 22, 5, 21.1046, 5, 20);
        path.lineTo(5, 6);
        path.moveTo(8, 6);
        path.lineTo(8, 4);
        path.cubicTo(8, 2.8954, 8.8954, 2, 10, 2);
        path.lineTo(14, 2);
        path.cubicTo(15.1046, 2, 16, 2.8954, 16, 4);
        path.lineTo(16, 6);
        path.moveTo(10, 11);
        path.lineTo(10, 17);
        path.moveTo(14, 11);
        path.lineTo(14, 17);
        return path;
    }
    if (name == QLatin1String("wrench")) {
        path.moveTo(14.7, 6.3);
        path.cubicTo(14.3189, 6.6888, 14.3189, 7.3112, 14.7, 7.7);
        path.lineTo(16.3, 9.3);
        path.cubicTo(16.6888, 9.6811, 17.3112, 9.6811, 17.7, 9.3);
        path.lineTo(21.5, 5.5);
        path.cubicTo(22.4881, 7.7622, 21.9898, 10.3987, 20.2443, 12.1443);
        path.cubicTo(18.4987, 13.8898, 15.8622, 14.3881, 13.6, 13.4);
        path.lineTo(6.7, 20.3);
        path.cubicTo(5.8716, 21.1284, 4.5284, 21.1284, 3.7, 20.3);
        path.cubicTo(2.8716, 19.4716, 2.8716, 18.1284, 3.7, 17.3);
        path.lineTo(10.6, 10.4);
        path.cubicTo(9.6119, 8.1378, 10.1102, 5.5013, 11.8557, 3.7557);
        path.cubicTo(13.6013, 2.0102, 16.2378, 1.5119, 18.5, 2.5);
        path.closeSubpath();
        return path;
    }
    if (name == QLatin1String("x")) {
        path.moveTo(18, 6);
        path.lineTo(6, 18);
        path.moveTo(6, 6);
        path.lineTo(18, 18);
        return path;
    }
    return {};
}

class WerkIconEngine final : public QIconEngine {
public:
    WerkIconEngine(const QPainterPath& path, const QColor& ink) : path_(path), ink_(ink) {}
    QIconEngine* clone() const override { return new WerkIconEngine(path_, ink_); }
    QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale) override {
        auto image = pixmap(size, mode, state);
        image.setDevicePixelRatio(scale);
        return image;
    }
    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override {
        QPixmap image(size);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setPen(QApplication::palette().buttonText().color());
        paint(&painter, image.rect(), mode, state);
        return image;
    }
    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State) override {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->translate(rect.topLeft());
        painter->scale(rect.width() / 24., rect.height() / 24.);
        if (mode == QIcon::Disabled) painter->setOpacity(painter->opacity() * .5);
        painter->setPen(QPen(ink_.isValid() ? ink_ : painter->pen().color(), 2., Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->setBrush(Qt::NoBrush);
        painter->drawPath(path_);
        painter->restore();
    }
private:
    QPainterPath path_;
    QColor ink_;
};
} // namespace

QIcon werkIcon(const QString& name, const QColor& ink) {
    const auto path = artwork(name);
    return path.isEmpty() ? QIcon{} : QIcon(new WerkIconEngine(path, ink));
}
} // namespace shadcn
