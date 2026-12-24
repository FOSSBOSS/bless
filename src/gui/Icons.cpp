// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "Icons.h"

#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>

/// Draw on a grid of 24 by 24 units.
static void draw(QPainter &p, Icons::Id id)
{
    const auto page = [&](qreal x, qreal y, qreal w, qreal h) {
        QPainterPath path;
        path.moveTo(x + w - 5, y);
        path.lineTo(x, y);
        path.lineTo(x, y + h);
        path.lineTo(x + w, y + h);
        path.lineTo(x + w, y + 5);
        path.lineTo(x + w - 5, y);
        path.lineTo(x + w - 5, y + 5);
        path.lineTo(x + w, y + 5);
        p.drawPath(path);
    };
    const auto backArrow = [&] {
        QPainterPath path;
        path.moveTo(4, 9);
        path.lineTo(14, 9);
        path.arcTo(QRectF(9, 9, 10, 10), 90, -180);
        path.lineTo(8, 19);
        p.drawPath(path);
        p.drawPolyline(QPolygonF({{8, 5}, {4, 9}, {8, 13}}));
    };
    const auto lens = [&] {
        p.drawEllipse(QPointF(10, 10), 6, 6);
        p.drawLine(QPointF(14.5, 14.5), QPointF(20, 20));
    };

    switch (id) {
    case Icons::New:
        page(5, 3, 14, 18);
        break;
    case Icons::Open:
        p.drawPolyline(QPolygonF({{3, 19}, {3, 5}, {9, 5}, {11, 8}, {19, 8}, {19, 11}}));
        p.drawPolygon(QPolygonF({{3, 19}, {6, 11}, {22, 11}, {19, 19}}));
        break;
    case Icons::Save:
        p.drawPolygon(QPolygonF({{4, 4}, {17, 4}, {20, 7}, {20, 20}, {4, 20}}));
        p.drawRect(QRectF(8, 4, 7, 5));
        p.drawRect(QRectF(7, 13, 10, 7));
        break;
    case Icons::Redo:
        p.translate(24, 0);
        p.scale(-1, 1);
        backArrow();
        break;
    case Icons::Undo:
        backArrow();
        break;
    case Icons::Cut:
        p.drawLine(QPointF(7, 3), QPointF(15.5, 16));
        p.drawLine(QPointF(17, 3), QPointF(8.5, 16));
        p.drawEllipse(QPointF(7, 18), 2.7, 2.7);
        p.drawEllipse(QPointF(17, 18), 2.7, 2.7);
        break;
    case Icons::Copy:
        p.drawPolyline(QPolygonF({{6, 16}, {4, 16}, {4, 3}, {14, 3}, {14, 5}}));
        page(9, 8, 11, 13);
        break;
    case Icons::Paste:
        p.drawPolyline(QPolygonF({{9, 5}, {5, 5}, {5, 21}, {19, 21}, {19, 5}, {15, 5}}));
        p.drawRect(QRectF(9, 3, 6, 4));
        p.drawLine(QPointF(8, 12), QPointF(16, 12));
        p.drawLine(QPointF(8, 16), QPointF(16, 16));
        break;
    case Icons::Find:
        lens();
        break;
    case Icons::Replace:
        lens();
        p.drawPolyline(QPolygonF({{16, 3}, {21, 3}, {21, 8}}));
        p.drawPolyline(QPolygonF({{3, 16}, {3, 21}, {8, 21}}));
        break;
    }
}

QIcon Icons::get(Id id)
{
    static const char *const names[] = {
        "document-new", "document-open", "document-save", "edit-undo", "edit-redo",
        "edit-cut", "edit-copy", "edit-paste", "edit-find", "edit-find-replace",
    };
    const QIcon themed = QIcon::fromTheme(QLatin1String(names[id]));
    if (!themed.isNull() && !themed.pixmap(24).isNull())
        return themed;

    QIcon icon;
    for (int size : {16, 24, 32, 48, 64}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(size / 24.0, size / 24.0);
        p.setPen(QPen(QGuiApplication::palette().color(QPalette::ButtonText), 1.6, Qt::SolidLine,
                      Qt::RoundCap, Qt::RoundJoin));
        draw(p, id);
        icon.addPixmap(pixmap);
    }
    return icon;
}
