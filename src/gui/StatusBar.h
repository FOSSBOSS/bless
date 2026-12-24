// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include <QLabel>
#include <QStatusBar>

class HexView;

/// A label that can be clicked.
class ClickableLabel : public QLabel
{
    Q_OBJECT
public:
    using QLabel::QLabel;

signals:
    void clicked();

protected:
    void mousePressEvent(QMouseEvent *event) override;
};

/// Shows messages and the position of the cursor, the selection and the edit mode.
class StatusBar : public QStatusBar
{
    Q_OBJECT
public:
    explicit StatusBar(QWidget *parent = nullptr);

    ClickableLabel *offsetLabel() const { return m_offset; }
    ClickableLabel *selectionLabel() const { return m_selection; }
    ClickableLabel *modeLabel() const { return m_mode; }

    /// The view may be null.
    void showView(const HexView *view);
    /// Display a message for a few seconds.
    void showInfo(const QString &message) { showMessage(message, 5000); }

signals:
    /// The user wants to see offsets in another number base.
    void baseChanged();

private:
    void cycleBase();

    ClickableLabel *m_offset;
    ClickableLabel *m_selection;
    ClickableLabel *m_mode;
    int m_base = 16;
};
