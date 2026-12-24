// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include <QString>
#include <memory>

/// Positioned 64-bit access to an existing regular file or block device.
/// readAt() may be called from several threads at once.
class RawFile
{
public:
    enum Mode { ReadOnly, WriteOnly };

    /// Throws Error if the file cannot be opened or is not a file or block device.
    RawFile(const QString &path, Mode mode);
    ~RawFile();
    RawFile(const RawFile &) = delete;
    RawFile &operator=(const RawFile &) = delete;

    /// Size when the file was opened.
    qint64 size() const { return m_size; }
    /// Block devices cannot change size.
    bool isResizable() const { return m_resizable; }

    /// Returns the number of bytes read, short at end of file or on I/O errors.
    qint64 readAt(char *data, qint64 pos, qint64 length) const;
    /// Throws Error unless everything is written.
    void writeAt(const char *data, qint64 pos, qint64 length);
    void truncate(qint64 size);
    /// Force the data to the storage device.
    void sync();

    /// Whether path currently names this very file (it may have been replaced).
    bool isSameFileAs(const QString &path) const;

private:
    struct Private;
    std::unique_ptr<Private> d;
    qint64 m_size = 0;
    bool m_resizable = true;
};
