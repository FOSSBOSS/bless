// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "StatusBar.h"

#include "HexView.h"
#include "NumberFormat.h"

#include <QMouseEvent>

void ClickableLabel::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
        emit clicked();
    else
        QLabel::mousePressEvent(event);
}

StatusBar::StatusBar(QWidget *parent)
    : QStatusBar(parent),
      m_offset(new ClickableLabel(this)),
      m_selection(new ClickableLabel(this)),
      m_mode(new ClickableLabel(this))
{
    m_offset->setObjectName(QStringLiteral("offsetLabel"));
    m_selection->setObjectName(QStringLiteral("selectionLabel"));
    m_mode->setObjectName(QStringLiteral("modeLabel"));
    m_offset->setToolTip(tr("Click to change the number base"));
    m_selection->setToolTip(m_offset->toolTip());
    m_mode->setToolTip(tr("Click to switch between inserting and overwriting"));
    for (ClickableLabel *label : {m_offset, m_selection, m_mode}) {
        label->setContentsMargins(6, 0, 6, 0);
        addPermanentWidget(label);
    }
    connect(m_offset, &ClickableLabel::clicked, this, &StatusBar::cycleBase);
    connect(m_selection, &ClickableLabel::clicked, this, &StatusBar::cycleBase);
    showView(nullptr);
}

void StatusBar::cycleBase()
{
    m_base = m_base == 8 ? 10 : m_base == 10 ? 16 : 8;
    emit baseChanged();
}

void StatusBar::showView(const HexView *view)
{
    if (!view) {
        m_offset->setText(tr("Offset: -"));
        m_selection->setText(tr("Selection: None"));
        m_mode->clear();
        return;
    }

    const auto number = [this](qint64 n) { return NumberFormat::toString(n, m_base, true, true, 1); };
    m_offset->setText(tr("Offset: %1 / %2").arg(number(view->cursorOffset()),
                                                number(qMax<qint64>(0, view->buffer()->size() - 1))));
    const Range selection = view->selection();
    if (selection.isEmpty())
        m_selection->setText(tr("Selection: None"));
    else
        m_selection->setText((selection.size() == 1 ? tr("Selection: %1 to %2 (%3 byte)")
                                                    : tr("Selection: %1 to %2 (%3 bytes)"))
                                 .arg(number(selection.start), number(selection.end), number(selection.size())));
    m_mode->setText(view->isOverwriting() ? tr("OVR") : tr("INS"));
}
