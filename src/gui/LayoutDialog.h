// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include "HexLayout.h"

#include <QDialog>

class ByteBuffer;
class HexView;
class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

/// Lets the user choose among the layouts that come with the program and
/// those in the configuration directory, with a preview.
class LayoutDialog : public QDialog
{
    Q_OBJECT
public:
    explicit LayoutDialog(const QString &currentPath, QWidget *parent = nullptr);
    ~LayoutDialog() override;

    QString selectedPath() const { return m_layout.path; }
    const HexLayout &selectedLayout() const { return m_layout; }

private:
    void addLayouts(const QString &title, const QString &dir, const QString &currentPath);
    void showItem(QTreeWidgetItem *item);

    QTreeWidget *m_list;
    ByteBuffer *m_buffer;
    HexView *m_preview;
    QLabel *m_error;
    QPushButton *m_ok;
    HexLayout m_layout;
};
