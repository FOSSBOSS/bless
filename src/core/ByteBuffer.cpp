// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "ByteBuffer.h"

#include "Error.h"
#include "SaveOperation.h"

#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QTimer>

//
// Undoable actions
//

class ByteBuffer::Action
{
public:
    virtual ~Action() = default;
    virtual void apply(SegmentList &data) = 0;
    virtual void revert(SegmentList &data) = 0;
    /// Collect the segments whose data must survive if the file gets replaced.
    virtual void collectFileSegments(std::vector<Segment *> &) {}
};

/// Replaces a (possibly empty) range with (possibly no) new data.
class ByteBuffer::EditAction : public Action
{
public:
    EditAction(qint64 pos, qint64 oldLength, const QByteArray &data)
        : m_pos(pos), m_oldLength(oldLength), m_newLength(data.size())
    {
        if (m_newLength > 0)
            m_new = std::make_shared<MemorySource>(data);
    }

    void apply(SegmentList &data) override
    {
        m_old = data.remove(m_pos, m_oldLength);
        if (m_new)
            data.insert(m_pos, {Segment{m_new, 0, m_newLength}});
    }

    void revert(SegmentList &data) override
    {
        data.remove(m_pos, m_newLength);
        data.insert(m_pos, m_old);
        m_old.clear();
    }

    void collectFileSegments(std::vector<Segment *> &segments) override
    {
        for (Segment &s : m_old)
            if (s.source->isFile())
                segments.push_back(&s);
    }

private:
    const qint64 m_pos;
    const qint64 m_oldLength;
    const qint64 m_newLength;
    DataSourcePtr m_new;
    std::vector<Segment> m_old;
};

/// All matches have the same contents, so only their positions are stored.
class ByteBuffer::ReplaceAllAction : public Action
{
public:
    ReplaceAllAction(std::vector<qint64> positions, const QByteArray &pattern,
                     const QByteArray &replacement)
        : m_positions(std::move(positions)),
          m_old(std::make_shared<MemorySource>(pattern)),
          m_new(std::make_shared<MemorySource>(replacement))
    {
    }

    void apply(SegmentList &data) override { data.replaceMany(m_positions, m_old->size(), m_new); }

    void revert(SegmentList &data) override
    {
        const qint64 growth = m_new->size() - m_old->size();
        std::vector<qint64> positions = m_positions;
        for (size_t i = 0; i < positions.size(); ++i)
            positions[i] += qint64(i) * growth;
        data.replaceMany(positions, m_new->size(), m_old);
    }

private:
    const std::vector<qint64> m_positions;
    const DataSourcePtr m_old;
    const DataSourcePtr m_new;
};

class ByteBuffer::GroupAction : public Action
{
public:
    void add(std::unique_ptr<Action> action) { m_actions.push_back(std::move(action)); }
    bool isEmpty() const { return m_actions.empty(); }

    void apply(SegmentList &data) override
    {
        for (auto &a : m_actions)
            a->apply(data);
    }

    void revert(SegmentList &data) override
    {
        for (auto it = m_actions.rbegin(); it != m_actions.rend(); ++it)
            (*it)->revert(data);
    }

    void collectFileSegments(std::vector<Segment *> &segments) override
    {
        for (auto &a : m_actions)
            a->collectFileSegments(segments);
    }

private:
    std::vector<std::unique_ptr<Action>> m_actions;
};

//
// ByteBuffer
//

ByteBuffer::ByteBuffer(QObject *parent) : QObject(parent)
{
    static int number = 0;
    init();
    m_fileName = tr("Untitled %1").arg(++number);
}

ByteBuffer::ByteBuffer(const QString &path, QObject *parent) : QObject(parent)
{
    init();
    load(path);
}

void ByteBuffer::init()
{
    m_watcher = new QFileSystemWatcher(this);
    // Programs often replace files in several steps, so give them time to finish.
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this,
            [this] { QTimer::singleShot(100, this, &ByteBuffer::checkFileOnDisk); });
}

ByteBuffer::~ByteBuffer() = default;

quint8 ByteBuffer::at(qint64 pos) const
{
    char c = 0;
    if (pos >= 0 && pos < size())
        m_data.read(&c, pos, 1);
    return quint8(c);
}

QByteArray ByteBuffer::read(qint64 pos, qint64 length) const
{
    pos = std::max<qint64>(pos, 0);
    length = std::min(length, size() - pos);
    if (length <= 0)
        return QByteArray();
    QByteArray data(int(length), Qt::Uninitialized);
    m_data.read(data.data(), pos, length);
    return data;
}

SnapshotPtr ByteBuffer::snapshot() const
{
    return std::make_shared<const Snapshot>(m_data.segments());
}

bool ByteBuffer::insert(qint64 pos, const QByteArray &data)
{
    if (m_busy || !isResizable() || pos < 0 || pos > size())
        return false;
    perform(std::make_unique<EditAction>(pos, 0, data));
    return true;
}

bool ByteBuffer::remove(const Range &range)
{
    if (m_busy || !isResizable() || range.isEmpty() || range.end >= size())
        return false;
    perform(std::make_unique<EditAction>(range.start, range.size(), QByteArray()));
    return true;
}

bool ByteBuffer::replace(const Range &range, const QByteArray &data)
{
    if (m_busy || range.isEmpty() || range.end >= size())
        return false;
    if (!isResizable() && range.size() != data.size())
        return false;
    perform(std::make_unique<EditAction>(range.start, range.size(), data));
    return true;
}

bool ByteBuffer::replaceAll(std::vector<qint64> positions, const QByteArray &pattern,
                            const QByteArray &replacement)
{
    if (m_busy || positions.empty() || pattern.isEmpty())
        return false;
    if (!isResizable() && pattern.size() != replacement.size())
        return false;
    perform(std::make_unique<ReplaceAllAction>(std::move(positions), pattern, replacement));
    return true;
}

void ByteBuffer::perform(std::unique_ptr<Action> action)
{
    action->apply(m_data);
    if (m_grouping) {
        m_group->add(std::move(action));
        return;
    }
    push(std::move(action));
}

void ByteBuffer::push(std::unique_ptr<Action> action)
{
    m_redo.clear();
    m_undo.push_back(UndoEntry{++m_lastState, std::move(action), std::nullopt});
    limitUndo();
    emit changed();
}

void ByteBuffer::beginGroup()
{
    Q_ASSERT(!m_grouping);
    m_grouping = true;
    m_group = std::make_unique<GroupAction>();
}

void ByteBuffer::endGroup()
{
    m_grouping = false;
    if (m_group && !m_group->isEmpty())
        push(std::move(m_group));
    m_group.reset();
}

void ByteBuffer::setLastEditCursor(const CursorState &state)
{
    if (!m_undo.empty())
        m_undo.back().cursor = state;
}

std::optional<CursorState> ByteBuffer::undo()
{
    if (m_busy || m_undo.empty())
        return std::nullopt;
    UndoEntry entry = std::move(m_undo.back());
    m_undo.pop_back();
    entry.action->revert(m_data);
    const auto cursor = entry.cursor;
    m_redo.push_back(std::move(entry));
    emit changed();
    return cursor;
}

std::optional<CursorState> ByteBuffer::redo()
{
    if (m_busy || m_redo.empty())
        return std::nullopt;
    UndoEntry entry = std::move(m_redo.back());
    m_redo.pop_back();
    entry.action->apply(m_data);
    const auto cursor = entry.cursor;
    m_undo.push_back(std::move(entry));
    limitUndo();
    emit changed();
    return cursor;
}

void ByteBuffer::setMaxUndoActions(int count)
{
    m_maxUndo = count;
    if (!m_busy)
        limitUndo();
}

void ByteBuffer::limitUndo()
{
    // Always keep the last action, so that callers can attach a cursor to it.
    const size_t limit = size_t(std::max(m_maxUndo, 1));
    if (m_maxUndo >= 0 && m_undo.size() > limit)
        dropOldestUndo(m_undo.size() - limit);
}

void ByteBuffer::dropOldestUndo(size_t count)
{
    if (count == 0)
        return;
    m_baseState = m_undo[count - 1].state;
    m_undo.erase(m_undo.begin(), m_undo.begin() + std::ptrdiff_t(count));
}

void ByteBuffer::clearRedo()
{
    m_redo.clear();
}

std::vector<std::vector<Segment *>> ByteBuffer::undoFileSegments()
{
    std::vector<std::vector<Segment *>> result;
    for (auto it = m_undo.rbegin(); it != m_undo.rend(); ++it) {
        result.emplace_back();
        it->action->collectFileSegments(result.back());
    }
    return result;
}

void ByteBuffer::load(const QString &path)
{
    auto file = std::make_shared<FileSource>(path);
    m_data = SegmentList(Segment{file, 0, file->size()});
    m_file = std::move(file);
    m_fileName = QFileInfo(path).absoluteFilePath();
    m_diskConflict = false;
    watchFile(true);
}

void ByteBuffer::revert()
{
    if (m_busy || !m_file)
        return;
    load(m_fileName);
    m_undo.clear();
    m_redo.clear();
    m_baseState = m_savedState = ++m_lastState;
    emit availabilityChanged();
    emit changed();
}

void ByteBuffer::setBusy(bool busy)
{
    if (m_busy == busy)
        return;
    m_busy = busy;
    if (!busy)
        limitUndo();
    emit availabilityChanged();
}

SaveOperation *ByteBuffer::save(const QString &path)
{
    if (m_busy || m_diskConflict || (path.isEmpty() && !m_file))
        return nullptr;

    if (path.isEmpty() || QFileInfo(path) == QFileInfo(m_fileName)) {
        checkFileOnDisk(); // don't silently overwrite somebody else's changes
        if (m_diskConflict)
            return nullptr;
    }

    auto *op = new SaveOperation(this, path.isEmpty() ? m_fileName : path);
    // Connected first, so everybody else sees the buffer in its final state.
    connect(op, &AsyncOperation::finished, this, [this, op] { saveFinished(op); });
    watchFile(false);
    setBusy(true);
    op->start();
    return op;
}

void ByteBuffer::saveFinished(SaveOperation *op)
{
    const bool saved = op->result() == AsyncOperation::Result::Finished;

    // The old file may no longer have the data that the history refers to.
    if (saved || op->hasModifiedTarget())
        op->applyPreservedUndo(this);

    if (saved) {
        try {
            load(op->targetPath());
            m_savedState = currentState();
        } catch (const Error &) {
            // Saved, but not readable any more. All we can do is keep the old contents.
            watchFile(true);
        }
    } else {
        if (op->rescuedFile())
            m_data = SegmentList(Segment{op->rescuedFile(), 0, op->rescuedFile()->size()});
        watchFile(true);
    }

    setBusy(false);
    emit changed();
}

void ByteBuffer::watchFile(bool watch)
{
    if (!m_watcher->files().isEmpty())
        m_watcher->removePaths(m_watcher->files());
    if (!watch || !m_file)
        return;
    m_stamp = stampOf(m_fileName);
    if (m_file->file().isResizable())
        m_watcher->addPath(m_fileName);
}

ByteBuffer::FileStamp ByteBuffer::stampOf(const QString &path)
{
    const QFileInfo info(path);
    return info.exists() ? FileStamp{info.lastModified(), info.size()} : FileStamp();
}

void ByteBuffer::checkFileOnDisk()
{
    if (m_busy || !m_file || !m_file->file().isResizable())
        return;
    const FileStamp stamp = stampOf(m_fileName);
    if (stamp.size < 0)
        return; // Deleted. Our open file still has the data, so nothing is lost.

    // The watcher forgets files that are replaced.
    if (!m_watcher->files().contains(m_fileName))
        m_watcher->addPath(m_fileName);
    if (stamp == m_stamp)
        return; // only the attributes have changed

    m_stamp = stamp;
    m_diskConflict = true;
    emit availabilityChanged();
    emit fileChangedOnDisk();
}

void ByteBuffer::ignoreDiskConflict()
{
    if (!m_diskConflict)
        return;
    m_diskConflict = false;
    emit availabilityChanged();
}
