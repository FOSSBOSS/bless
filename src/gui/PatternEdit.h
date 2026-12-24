// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include <QByteArray>
#include <QComboBox>
#include <QLineEdit>

/// A line edit that offers its previous contents as completions.
class HistoryEdit : public QLineEdit
{
    Q_OBJECT
public:
    explicit HistoryEdit(QWidget *parent = nullptr);
    void rememberText();
};

/// The fields for entering some bytes as numbers in a certain base, or as text.
/// They are separate widgets, so that they can be put in different places.
class PatternEdit : public QObject
{
    Q_OBJECT
public:
    explicit PatternEdit(QWidget *parent);

    HistoryEdit *edit() const { return m_edit; }
    QComboBox *baseCombo() const { return m_base; }

    bool isEmpty() const { return m_edit->text().isEmpty(); }
    /// Parse what the user has entered. Throws FormatError.
    QByteArray bytes() const;
    /// Show some bytes in the given base, or as text if it is 0 and that is possible.
    void setBytes(const QByteArray &bytes, int base);

signals:
    void changed();

private:
    HistoryEdit *m_edit;
    QComboBox *m_base;
};
