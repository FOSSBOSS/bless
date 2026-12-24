// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include "HexView.h"

#include <QWidget>

/// The contents of a tab: a buffer, the view that shows it, and a bar that
/// appears if another program changes the file.
class DocumentView : public QWidget
{
    Q_OBJECT
public:
    explicit DocumentView(std::unique_ptr<ByteBuffer> buffer, QWidget *parent = nullptr);
    ~DocumentView() override;

    ByteBuffer *buffer() const { return m_buffer.get(); }
    HexView *hexView() const { return m_view; }

    /// The name of the file, without its directory.
    QString name() const;
    /// Whether this is a new file that has never been changed.
    bool isPristine() const;

public slots:
    /// Discard all changes and read the file again.
    void reload();

private:
    void ignoreDiskChanges();

    std::unique_ptr<ByteBuffer> m_buffer;
    HexView *m_view;
    QWidget *m_diskBar;
};
