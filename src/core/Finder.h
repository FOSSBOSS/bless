// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include "AsyncOperation.h"
#include "ByteBuffer.h"

#include <functional>

/// Searching for byte patterns in a snapshot of a buffer.
class Finder
{
public:
    /// Called now and then with the position reached; return false to stop.
    using Progress = std::function<bool(qint64)>;

    Finder(SnapshotPtr data, const QByteArray &pattern) : m_data(std::move(data)), m_pattern(pattern) {}

    /// The first match that starts at from or later and ends at last or
    /// earlier. Empty if there is none or the search was stopped.
    Range findNext(qint64 from, qint64 last, const Progress &progress = nullptr) const;
    /// The last match that ends before the given position.
    Range findPrevious(qint64 before, const Progress &progress = nullptr) const;
    /// Every match within a range, skipping those that overlap a previous one
    /// unless allowOverlap is set.
    std::vector<qint64> findAll(const Range &range, bool allowOverlap = false,
                                const Progress &progress = nullptr) const;

private:
    template<typename OnMatch>
    void scan(qint64 from, qint64 last, const Progress &progress, OnMatch onMatch) const;

    const SnapshotPtr m_data;
    const QByteArray m_pattern;
};

/// Finds the next or the previous match in the background.
class FindOperation : public AsyncOperation
{
    Q_OBJECT
public:
    enum Direction { Next, Previous };

    /// For Next, position is the first possible start of a match.
    /// For Previous, a match must end before it.
    FindOperation(const ByteBuffer *buffer, const QByteArray &pattern, Direction direction,
                  qint64 position);

    Direction direction() const { return m_direction; }
    Range match() const { return m_match; }

protected:
    void run() override;

private:
    const SnapshotPtr m_data;
    const QByteArray m_pattern;
    const Direction m_direction;
    const qint64 m_position;
    Range m_match;
};

/// Finds the positions of all the matches that should be replaced.
class FindAllOperation : public AsyncOperation
{
    Q_OBJECT
public:
    FindAllOperation(const ByteBuffer *buffer, const QByteArray &pattern, const Range &range);

    std::vector<qint64> takeMatches() { return std::move(m_matches); }

protected:
    void run() override;

private:
    const SnapshotPtr m_data;
    const QByteArray m_pattern;
    const Range m_range;
    std::vector<qint64> m_matches;
};
