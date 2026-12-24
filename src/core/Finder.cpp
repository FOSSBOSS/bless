// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "Finder.h"

#include <algorithm>
#include <functional>

static const qint64 BlockSize = 1024 * 1024;

/// Call onMatch(position) for every match, in order, until it returns the
/// position to go on from, or -1 to stop.
template<typename OnMatch>
void Finder::scan(qint64 from, qint64 last, const Progress &progress, OnMatch onMatch) const
{
    const qint64 length = m_pattern.size();
    const qint64 end = std::min(last, m_data->size() - 1) + 1;
    from = std::max<qint64>(from, 0);
    if (length == 0)
        return;

    const std::boyer_moore_horspool_searcher searcher(m_pattern.cbegin(), m_pattern.cend());
    QByteArray block;
    while (from + length <= end) {
        if (progress && !progress(from))
            return;
        // Blocks overlap, so that matches across their boundaries are found.
        const qint64 n = std::min(end - from, std::max(BlockSize, 2 * length));
        block.resize(int(n));
        m_data->read(block.data(), from, n);

        auto it = block.cbegin();
        qint64 next = from + n - length + 1;
        while (true) {
            it = std::search(it, block.cend(), searcher);
            if (it == block.cend())
                break;
            const qint64 goOn = onMatch(from + (it - block.cbegin()));
            if (goOn < 0)
                return;
            if (goOn - from >= n) {
                next = goOn;
                break;
            }
            it = block.cbegin() + (goOn - from);
            next = std::max(next, goOn);
        }
        from = next;
    }
}

Range Finder::findNext(qint64 from, qint64 last, const Progress &progress) const
{
    Range match;
    scan(from, last, progress, [&](qint64 pos) {
        match = Range::ofLength(pos, m_pattern.size());
        return qint64(-1);
    });
    return match;
}

Range Finder::findPrevious(qint64 before, const Progress &progress) const
{
    const qint64 length = m_pattern.size();
    qint64 end = std::min(before, m_data->size());
    if (length == 0)
        return Range();

    const std::boyer_moore_horspool_searcher searcher(m_pattern.crbegin(), m_pattern.crend());
    QByteArray block;
    while (end >= length) {
        if (progress && !progress(end))
            break;
        const qint64 n = std::min(end, std::max(BlockSize, 2 * length));
        const qint64 start = end - n;
        block.resize(int(n));
        m_data->read(block.data(), start, n);

        const auto it = std::search(block.crbegin(), block.crend(), searcher);
        if (it != block.crend())
            return Range::ofLength(end - (it - block.crbegin()) - length, length);
        end = start + length - 1;
        if (start == 0)
            break;
    }
    return Range();
}

std::vector<qint64> Finder::findAll(const Range &range, bool allowOverlap,
                                    const Progress &progress) const
{
    std::vector<qint64> matches;
    if (!range.isEmpty()) {
        scan(range.start, range.end, progress, [&](qint64 pos) {
            matches.push_back(pos);
            return pos + (allowOverlap ? 1 : m_pattern.size());
        });
    }
    return matches;
}

//
// Operations
//

FindOperation::FindOperation(const ByteBuffer *buffer, const QByteArray &pattern,
                             Direction direction, qint64 position)
    : AsyncOperation(tr("Searching")),
      m_data(buffer->snapshot()),
      m_pattern(pattern),
      m_direction(direction),
      m_position(position)
{
}

void FindOperation::run()
{
    const Finder finder(m_data, m_pattern);
    if (m_direction == Next) {
        const qint64 total = m_data->size() - m_position;
        m_match = finder.findNext(m_position, m_data->size() - 1, [&](qint64 pos) {
            setProgress(pos - m_position, total);
            return !isCancelled();
        });
    } else {
        m_match = finder.findPrevious(m_position, [&](qint64 pos) {
            setProgress(m_position - pos, m_position);
            return !isCancelled();
        });
    }
}

FindAllOperation::FindAllOperation(const ByteBuffer *buffer, const QByteArray &pattern,
                                   const Range &range)
    : AsyncOperation(tr("Replacing")), m_data(buffer->snapshot()), m_pattern(pattern), m_range(range)
{
}

void FindAllOperation::run()
{
    m_matches = Finder(m_data, m_pattern).findAll(m_range, false, [&](qint64 pos) {
        setProgress(pos - m_range.start, m_range.size());
        return !isCancelled();
    });
}
