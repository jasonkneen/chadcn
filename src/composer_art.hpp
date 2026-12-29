// SPDX-License-Identifier: MIT
// Vector artwork from the supplied Agent Composer. Coordinates are on a 24px grid.
#pragma once
#include <QPainter>
#include <QPainterPath>

namespace shadcn::detail {
inline void composerIcon(QPainter& p, const QString& icon, const QRectF& box, const QColor& ink) {
    p.save();
    p.translate(box.topLeft());
    p.scale(box.width() / 24, box.height() / 24);
    p.setRenderHint(QPainter::Antialiasing);
    auto path = QPainterPath{};
    if (icon == QLatin1String("github")) {
        path = QPainterPath();
        path.moveTo(9, 19);
        path.cubicTo(5, 20, 3, 17, 3, 14);
        path.cubicTo(3, 11, 4, 10, 5, 9);
        path.cubicTo(4.8, 8, 4.7, 6, 5.6, 5);
        path.cubicTo(6.8, 5, 8.1, 5.8, 8.6, 6);
        path.cubicTo(10.9047, 5.4833, 13.2953, 5.4833, 15.6, 6);
        path.cubicTo(16.3, 5.5, 17.5, 5, 18.6, 5);
        path.cubicTo(19.3, 6, 19.4, 7.7, 19.2, 9);
        path.cubicTo(20.2, 10, 21.2, 11.3, 21.2, 14);
        path.cubicTo(21.2, 17, 19, 19.5, 15.2, 19.4);
        path.lineTo(15.2, 16.4);
        path.cubicTo(15.2, 15.2, 14.8, 14.4, 14.2, 14);
        path.cubicTo(16.4, 13.8, 18.7, 13, 18.7, 9.6);
        path.cubicTo(18.7, 8.6, 18.3, 7.7, 17.7, 7.1);
        path.cubicTo(15.2, 6.8, 12.2, 6.8, 9.7, 7.1);
        path.cubicTo(9.1, 7.7, 8.7, 8.6, 8.7, 9.6);
        path.cubicTo(8.7, 12.9, 11, 13.7, 13.2, 14);
        path.cubicTo(12.7, 14.5, 12.4, 15.1, 12.3, 16.1);
        path.lineTo(12.3, 19.7);
        p.setBrush(ink);
        p.setPen(Qt::NoPen);
        p.drawPath(path);
    }
    if (icon == QLatin1String("folder")) {
        path = QPainterPath();
        path.moveTo(3, 6);
        path.cubicTo(3, 4.8954, 3.8954, 4, 5, 4);
        path.lineTo(9, 4);
        path.lineTo(11.1, 6);
        path.lineTo(19, 6);
        path.cubicTo(20.1046, 6, 21, 6.8954, 21, 8);
        path.lineTo(21, 17);
        path.cubicTo(21, 18.1046, 20.1046, 19, 19, 19);
        path.lineTo(5, 19);
        path.cubicTo(3.8954, 19, 3, 18.1046, 3, 17);
        path.closeSubpath();
        p.setBrush(ink);
        p.setPen(Qt::NoPen);
        p.drawPath(path);
    }
    if (icon == QLatin1String("branch")) {
        p.setBrush(ink);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(6, 5), 2, 2);
        p.setBrush(ink);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(18, 6), 2, 2);
        p.setBrush(ink);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(6, 19), 2, 2);
        path = QPainterPath();
        path.moveTo(6, 7);
        path.lineTo(6, 17);
        path.moveTo(6, 12);
        path.cubicTo(6, 7, 10, 6, 16, 6);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
    }
    if (icon == QLatin1String("layers")) {
        path = QPainterPath();
        path.moveTo(12, 3);
        path.lineTo(21, 8);
        path.lineTo(12, 13);
        path.lineTo(3, 8);
        path.closeSubpath();
        path.moveTo(3, 12);
        path.lineTo(12, 17);
        path.lineTo(21, 12);
        path.moveTo(3, 16);
        path.lineTo(12, 21);
        path.lineTo(21, 16);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ink, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
    }
    if (icon == QLatin1String("image")) {
        p.setBrush(ink);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRectF(3, 4, 18, 16), 3, 3);
        p.setBrush(QColor("#464646"));
        p.setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawEllipse(QPointF(8.5, 9), 2, 2);
        path = QPainterPath();
        path.moveTo(5, 17);
        path.lineTo(10, 12);
        path.lineTo(13, 15);
        path.lineTo(16, 10);
        path.lineTo(19, 17);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor("#464646"), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
    }
    if (icon == QLatin1String("plus")) {
        path = QPainterPath();
        path.moveTo(12, 5);
        path.lineTo(12, 19);
        path.moveTo(5, 12);
        path.lineTo(19, 12);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
    }
    if (icon == QLatin1String("plus-circle")) {
        p.setBrush(ink);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(12, 12), 9, 9);
        path = QPainterPath();
        path.moveTo(12, 8);
        path.lineTo(12, 16);
        path.moveTo(8, 12);
        path.lineTo(16, 12);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor("#454545"), 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
    }
    if (icon == QLatin1String("mic")) {
        p.setBrush(ink);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRectF(9, 2, 6, 12), 3, 3);
        path = QPainterPath();
        path.moveTo(5, 11);
        path.cubicTo(5, 14.866, 8.134, 18, 12, 18);
        path.cubicTo(15.866, 18, 19, 14.866, 19, 11);
        path.moveTo(12, 18);
        path.lineTo(12, 22);
        path.moveTo(8, 22);
        path.lineTo(16, 22);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
    }
    if (icon == QLatin1String("globe")) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawEllipse(QPointF(12, 12), 9, 9);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawEllipse(QPointF(12, 12), 4, 9);
        path = QPainterPath();
        path.moveTo(3, 12);
        path.lineTo(21, 12);
        path.moveTo(5, 7);
        path.lineTo(19, 7);
        path.moveTo(5, 17);
        path.lineTo(19, 17);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
    }
    if (icon == QLatin1String("bot")) {
        p.setBrush(ink);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRectF(4, 7, 16, 13), 4, 4);
        path = QPainterPath();
        path.moveTo(12, 4);
        path.lineTo(12, 7);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
        p.setBrush(ink);
        p.setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawEllipse(QPointF(12, 3), 1.4, 1.4);
        p.setBrush(QColor("#3e3e3e"));
        p.setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawEllipse(QPointF(9, 13), 1.5, 1.5);
        p.setBrush(QColor("#3e3e3e"));
        p.setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawEllipse(QPointF(15, 13), 1.5, 1.5);
    }
    if (icon == QLatin1String("arrow-up")) {
        path = QPainterPath();
        path.moveTo(12, 20);
        path.lineTo(12, 5);
        path.moveTo(12, 5);
        path.lineTo(6, 11);
        path.moveTo(12, 5);
        path.lineTo(18, 11);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ink, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
    }
    if (icon == QLatin1String("box")) {
        path = QPainterPath();
        path.moveTo(12, 2);
        path.lineTo(21, 7);
        path.lineTo(12, 12);
        path.lineTo(3, 7);
        path.closeSubpath();
        path.moveTo(3, 7);
        path.lineTo(3, 17);
        path.lineTo(12, 22);
        path.lineTo(21, 17);
        path.lineTo(21, 7);
        path.moveTo(12, 12);
        path.lineTo(12, 22);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
    }
    if (icon == QLatin1String("search")) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawEllipse(QPointF(10.5, 10.5), 6.5, 6.5);
        path = QPainterPath();
        path.moveTo(16, 16);
        path.lineTo(21, 21);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ink, 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
    }
    if (icon == QLatin1String("check")) {
        p.setBrush(ink);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(12, 12), 10, 10);
        path = QPainterPath();
        path.moveTo(7, 12);
        path.lineTo(10.2, 15.2);
        path.lineTo(17, 8.5);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor("#31575b"), 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
    }
    if (icon == QLatin1String("bookmark")) {
        path = QPainterPath();
        path.moveTo(6, 3);
        path.lineTo(18, 3);
        path.cubicTo(18.5523, 3, 19, 3.4477, 19, 4);
        path.lineTo(19, 21);
        path.lineTo(12, 16);
        path.lineTo(5, 21);
        path.lineTo(5, 4);
        path.cubicTo(5, 3.4477, 5.4477, 3, 6, 3);
        p.setBrush(ink);
        p.setPen(Qt::NoPen);
        p.drawPath(path);
    }
    if (icon == QLatin1String("document")) {
        path = QPainterPath();
        path.moveTo(6, 2);
        path.lineTo(14, 2);
        path.lineTo(19, 7);
        path.lineTo(19, 21);
        path.lineTo(6, 21);
        path.cubicTo(4.8954, 21, 4, 20.1046, 4, 19);
        path.lineTo(4, 4);
        path.cubicTo(4, 2.8954, 4.8954, 2, 6, 2);
        path.closeSubpath();
        path.moveTo(13, 2);
        path.lineTo(13, 8);
        path.lineTo(19, 8);
        p.setBrush(ink);
        p.setPen(Qt::NoPen);
        p.drawPath(path);
    }
    if (icon == QLatin1String("play")) {
        path = QPainterPath();
        path.moveTo(8, 5);
        path.lineTo(20, 12);
        path.lineTo(8, 19);
        path.closeSubpath();
        p.setBrush(ink);
        p.setPen(Qt::NoPen);
        p.drawPath(path);
    }
    p.restore();
}
} // namespace shadcn::detail
