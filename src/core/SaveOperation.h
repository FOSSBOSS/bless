// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include "AsyncOperation.h"
#include "ByteBuffer.h"

class QFile;

/// Saves a buffer to a file; see ByteBuffer::save().
///
/// If the length is unchanged and no data has moved, only the modified bytes
/// are written, directly to the file. Otherwise the new contents are written
/// to a temporary file first, which then takes the place of the original, so
/// the original is intact until a complete new version exists.
class SaveOperation : public AsyncOperation
{
    Q_OBJECT
public:
    QString targetPath() const { return m_target; }

protected:
    void run() override;

private:
    friend class ByteBuffer;
    SaveOperation(ByteBuffer *buffer, const QString &path);

    bool canSaveInPlace() const;
    void saveInPlace();
    void saveThroughTempFile();
    void installTempFile(const QString &tempPath);
    QString chooseTempDir(bool overwriting) const;
    void writeAll(QFile &out);
    void preserveUndo();

    // For the buffer, once finished:

    /// Whether writing to the final file has begun.
    bool hasModifiedTarget() const { return m_targetModified; }
    /// If overwriting the original failed half way, the file with the full contents.
    std::shared_ptr<const FileSource> rescuedFile() const { return m_rescued; }
    /// Make the undo history independent of the old file.
    void applyPreservedUndo(ByteBuffer *buffer) const;

    const SnapshotPtr m_snapshot;
    const std::shared_ptr<const FileSource> m_file; ///< the file being edited, if any
    const QString m_target;
    const QString m_tempDir;
    bool m_inPlace;
    bool m_targetModified = false;
    std::shared_ptr<const FileSource> m_rescued;

    // Data in the history that comes from files, for each action, latest first.
    const KeepUndo m_keepUndo;
    std::vector<std::vector<Segment>> m_undoSegments;
    size_t m_undoKept = 0;
};
