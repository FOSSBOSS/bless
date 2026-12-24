// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include "RawFile.h"

#include <QByteArray>
#include <list>
#include <memory>
#include <vector>

/// An immutable source of bytes. Safe to read from any thread.
class DataSource
{
public:
    virtual ~DataSource() = default;
    virtual qint64 size() const = 0;
    /// Returns the number of bytes read; short only if the data is unreadable.
    virtual qint64 read(char *data, qint64 pos, qint64 length) const = 0;
    virtual bool isFile() const { return false; }
};
using DataSourcePtr = std::shared_ptr<const DataSource>;

/// Bytes typed, pasted or otherwise generated, kept in memory.
class MemorySource : public DataSource
{
public:
    explicit MemorySource(const QByteArray &data) : m_data(data) {}
    qint64 size() const override { return m_data.size(); }
    qint64 read(char *data, qint64 pos, qint64 length) const override;

private:
    const QByteArray m_data;
};

/// The contents of a file on disk, read only when needed.
class FileSource : public DataSource
{
public:
    explicit FileSource(const QString &path) : m_file(path, RawFile::ReadOnly) {}
    qint64 size() const override { return m_file.size(); }
    qint64 read(char *data, qint64 pos, qint64 length) const override
    {
        return m_file.readAt(data, pos, length);
    }
    bool isFile() const override { return true; }
    const RawFile &file() const { return m_file; }

private:
    const RawFile m_file;
};

/// A run of consecutive bytes of a data source.
struct Segment
{
    DataSourcePtr source;
    qint64 start = 0;
    qint64 length = 0;
};

/// A frozen copy of a buffer's contents. It stays valid and unchanged however
/// the buffer is edited afterwards, so background threads can work on it.
class Snapshot
{
public:
    explicit Snapshot(std::vector<Segment> segments);

    qint64 size() const { return m_size; }
    const std::vector<Segment> &segments() const { return m_segments; }

    /// Read a range that must lie within the snapshot. Bytes that can't be
    /// read from disk are set to zero, in which case false is returned.
    bool read(char *data, qint64 pos, qint64 length) const;
    QByteArray read(qint64 pos, qint64 length) const;

private:
    std::vector<Segment> m_segments;
    std::vector<qint64> m_offsets; ///< where each segment begins in the buffer
    qint64 m_size = 0;
};
using SnapshotPtr = std::shared_ptr<const Snapshot>;

/// The editable contents of a buffer: a list of segments. Edits only rearrange
/// segments, so their cost doesn't depend on the size of the file.
class SegmentList
{
public:
    SegmentList() = default;
    explicit SegmentList(const Segment &segment);
    SegmentList(const SegmentList &) = delete;
    SegmentList &operator=(const SegmentList &) = delete;
    SegmentList(SegmentList &&other) noexcept { *this = std::move(other); }
    SegmentList &operator=(SegmentList &&other) noexcept;

    qint64 size() const { return m_size; }
    int count() const { return int(m_list.size()); }
    std::vector<Segment> segments() const { return {m_list.begin(), m_list.end()}; }

    /// Insert segments so that they begin at pos (0 <= pos <= size()).
    void insert(qint64 pos, const std::vector<Segment> &segments);
    /// Remove a range, which must be within the list, and return its segments.
    std::vector<Segment> remove(qint64 pos, qint64 length);
    /// Replace the oldLength bytes at each of the given positions, which must
    /// be ascending and not overlap, with the whole contents of source.
    void replaceMany(const std::vector<qint64> &positions, qint64 oldLength,
                     const DataSourcePtr &source);

    /// As Snapshot::read().
    bool read(char *data, qint64 pos, qint64 length) const;

private:
    using List = std::list<Segment>;

    /// Find the segment that contains pos; end() if pos == size().
    List::iterator find(qint64 pos, qint64 *offset) const;
    /// Make a segment begin exactly at pos and return it; end() if pos == size().
    List::iterator splitAt(qint64 pos);
    void mergeWithPrevious(List::iterator it, qint64 offset);
    void setCache(List::iterator it, qint64 offset) const;

    mutable List m_list;
    qint64 m_size = 0;

    // Consecutive accesses are usually close together, so searches start
    // from the segment that was found last.
    mutable List::iterator m_cached = m_list.end();
    mutable qint64 m_cachedOffset = 0;
};
