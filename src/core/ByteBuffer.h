// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include "Range.h"
#include "Segments.h"

#include <QDateTime>
#include <QObject>
#include <deque>
#include <optional>

class QFileSystemWatcher;
class SaveOperation;

/// Where the cursor belongs after an edit is undone or redone.
struct CursorState
{
    qint64 undoOffset = 0;
    int undoDigit = 0;
    qint64 redoOffset = 0;
    int redoDigit = 0;
};

/// What to do with the undo history when a file is saved.
enum class KeepUndo {
    Always,
    IfFitsInMemory, ///< drop the oldest actions that would not fit in free memory
    Never
};

/// The bytes being edited, with unlimited undo and redo. Files are never
/// loaded into memory, so even huge ones can be edited efficiently.
///
/// Buffers belong to the GUI thread. Other threads work on a snapshot().
class ByteBuffer : public QObject
{
    Q_OBJECT
public:
    /// Create an empty buffer called "Untitled N".
    explicit ByteBuffer(QObject *parent = nullptr);
    /// Create a buffer with the contents of a file. Throws Error.
    explicit ByteBuffer(const QString &path, QObject *parent = nullptr);
    ~ByteBuffer() override;

    // Contents

    qint64 size() const { return m_data.size(); }
    quint8 at(qint64 pos) const;
    /// Read a range, which is clipped to the size of the buffer.
    QByteArray read(qint64 pos, qint64 length) const;
    SnapshotPtr snapshot() const;

    // Editing. These return false, and do nothing, if the edit is not allowed.

    bool insert(qint64 pos, const QByteArray &data);
    bool append(const QByteArray &data) { return insert(size(), data); }
    bool remove(const Range &range);
    bool replace(const Range &range, const QByteArray &data);
    /// Replace every occurrence of pattern at the given (ascending, non
    /// overlapping) positions as a single action.
    bool replaceAll(std::vector<qint64> positions, const QByteArray &pattern,
                    const QByteArray &replacement);

    /// All edits between these calls are undone and redone together.
    void beginGroup();
    void endGroup();

    /// Remember where the cursor should be when the last edit is undone or redone.
    void setLastEditCursor(const CursorState &state);

    bool canUndo() const { return !m_undo.empty(); }
    bool canRedo() const { return !m_redo.empty(); }
    /// Returns the cursor state of the affected edit, if it has one.
    std::optional<CursorState> undo();
    std::optional<CursorState> redo();

    /// Limit the number of actions that can be undone; -1 means unlimited.
    void setMaxUndoActions(int count);
    void setKeepUndo(KeepUndo keep) { m_keepUndo = keep; }

    // The file

    bool hasFile() const { return bool(m_file); }
    /// The full path, or the name of the buffer if it has no file.
    QString fileName() const { return m_fileName; }
    /// Whether there are unsaved changes.
    bool hasChanged() const { return currentState() != m_savedState; }
    /// Block devices can only be overwritten.
    bool isResizable() const { return !m_file || m_file->file().isResizable(); }

    /// Start saving to the given path, or to the current file if it is empty.
    /// The buffer is busy until the returned operation finishes. Returns
    /// nullptr if saving is currently not allowed.
    SaveOperation *save(const QString &path = QString());
    /// Directory for temporary files; empty to use the best one for each file.
    void setTempDir(const QString &dir) { m_tempDir = dir; }

    /// Discard all changes and the undo history. Throws Error.
    void revert();

    /// Whether the file was changed by another program and the user has not
    /// decided what to do about it yet.
    bool hasDiskConflict() const { return m_diskConflict; }
    void ignoreDiskConflict();

    // Operations running in the background

    /// A busy buffer can be read but not edited, saved or closed.
    bool isBusy() const { return m_busy; }
    void setBusy(bool busy);

signals:
    /// The contents or the undo history have changed.
    void changed();
    /// isBusy() or hasDiskConflict() have changed.
    void availabilityChanged();
    /// Another program has changed the file.
    void fileChangedOnDisk();

private:
    friend class SaveOperation;
    class Action;
    class EditAction;
    class ReplaceAllAction;
    class GroupAction;

    struct UndoEntry
    {
        quint64 state = 0; ///< identifies the contents after this action
        std::unique_ptr<Action> action;
        std::optional<CursorState> cursor;
    };

    struct FileStamp
    {
        QDateTime modified;
        qint64 size = -1;
        bool operator==(const FileStamp &o) const { return modified == o.modified && size == o.size; }
    };

    void init();
    void perform(std::unique_ptr<Action> action);
    void push(std::unique_ptr<Action> action);
    /// The segments of the undo history that refer to files, for each action, latest first.
    std::vector<std::vector<Segment *>> undoFileSegments();
    void dropOldestUndo(size_t count);
    void clearRedo();
    void limitUndo();
    quint64 currentState() const { return m_undo.empty() ? m_baseState : m_undo.back().state; }
    void load(const QString &path);
    void saveFinished(SaveOperation *op);
    void watchFile(bool watch);
    void checkFileOnDisk();
    static FileStamp stampOf(const QString &path);

    SegmentList m_data;
    std::shared_ptr<const FileSource> m_file;
    QString m_fileName;

    std::deque<UndoEntry> m_undo; ///< most recent at the back
    std::deque<UndoEntry> m_redo; ///< next to redo at the back
    quint64 m_lastState = 0;
    quint64 m_baseState = 0; ///< contents once everything has been undone
    quint64 m_savedState = 0;
    int m_maxUndo = -1;
    KeepUndo m_keepUndo = KeepUndo::IfFitsInMemory;

    std::unique_ptr<GroupAction> m_group;
    bool m_grouping = false;

    QString m_tempDir;
    bool m_busy = false;
    bool m_diskConflict = false;
    QFileSystemWatcher *m_watcher;
    FileStamp m_stamp;
};
