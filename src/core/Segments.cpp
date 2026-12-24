// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "Segments.h"

#include <algorithm>
#include <cstring>

qint64 MemorySource::read(char *data, qint64 pos, qint64 length) const
{
    const qint64 n = std::min<qint64>(length, m_data.size() - pos);
    if (n <= 0)
        return 0;
    std::memcpy(data, m_data.constData() + pos, size_t(n));
    return n;
}

/// Read part of a segment, zeroing whatever can't be read.
static bool readSegment(const Segment &s, char *data, qint64 pos, qint64 length)
{
    const qint64 n = s.source->read(data, s.start + pos, length);
    if (n == length)
        return true;
    std::memset(data + n, 0, size_t(length - n));
    return false;
}

/// Append a segment, extending the last one if the two are contiguous.
template<typename Container>
static void appendMerged(Container &segments, const Segment &s)
{
    if (s.length <= 0)
        return;
    if (!segments.empty()) {
        Segment &last = segments.back();
        if (last.source == s.source && last.start + last.length == s.start) {
            last.length += s.length;
            return;
        }
    }
    segments.push_back(s);
}

//
// Snapshot
//

Snapshot::Snapshot(std::vector<Segment> segments) : m_segments(std::move(segments))
{
    m_offsets.reserve(m_segments.size());
    for (const Segment &s : m_segments) {
        m_offsets.push_back(m_size);
        m_size += s.length;
    }
}

bool Snapshot::read(char *data, qint64 pos, qint64 length) const
{
    Q_ASSERT(pos >= 0 && pos + length <= m_size);
    if (length <= 0)
        return true;

    bool ok = true;
    size_t i = size_t(std::upper_bound(m_offsets.begin(), m_offsets.end(), pos) - m_offsets.begin()) - 1;
    for (; length > 0; ++i) {
        const qint64 within = pos - m_offsets[i];
        const qint64 n = std::min(length, m_segments[i].length - within);
        ok &= readSegment(m_segments[i], data, within, n);
        data += n;
        pos += n;
        length -= n;
    }
    return ok;
}

QByteArray Snapshot::read(qint64 pos, qint64 length) const
{
    QByteArray data(int(length), Qt::Uninitialized);
    read(data.data(), pos, length);
    return data;
}

//
// SegmentList
//

SegmentList::SegmentList(const Segment &segment)
{
    appendMerged(m_list, segment);
    m_size = segment.length;
}

SegmentList &SegmentList::operator=(SegmentList &&other) noexcept
{
    if (this != &other) {
        m_list = std::move(other.m_list);
        m_size = other.m_size;
        m_cached = m_list.end();
        other.m_list.clear();
        other.m_size = 0;
        other.m_cached = other.m_list.end();
    }
    return *this;
}

void SegmentList::setCache(List::iterator it, qint64 offset) const
{
    m_cached = it;
    m_cachedOffset = offset;
}

SegmentList::List::iterator SegmentList::find(qint64 pos, qint64 *offset) const
{
    Q_ASSERT(pos >= 0 && pos <= m_size);
    if (pos >= m_size) {
        *offset = m_size;
        return m_list.end();
    }

    if (m_cached == m_list.end() || pos < m_cachedOffset / 2)
        setCache(m_list.begin(), 0);

    auto it = m_cached;
    qint64 at = m_cachedOffset;
    while (pos < at) {
        --it;
        at -= it->length;
    }
    while (pos >= at + it->length) {
        at += it->length;
        ++it;
    }
    setCache(it, at);
    *offset = at;
    return it;
}

SegmentList::List::iterator SegmentList::splitAt(qint64 pos)
{
    qint64 offset;
    const auto it = find(pos, &offset);
    if (it == m_list.end() || offset == pos)
        return it;

    const qint64 head = pos - offset;
    const auto tail = m_list.insert(std::next(it),
                                    Segment{it->source, it->start + head, it->length - head});
    it->length = head;
    return tail;
}

void SegmentList::mergeWithPrevious(List::iterator it, qint64 offset)
{
    if (it == m_list.end() || it == m_list.begin())
        return;
    const auto prev = std::prev(it);
    if (prev->source != it->source || prev->start + prev->length != it->start)
        return;
    const qint64 prevOffset = offset - prev->length;
    prev->length += it->length;
    m_list.erase(it);
    setCache(prev, prevOffset);
}

void SegmentList::insert(qint64 pos, const std::vector<Segment> &segments)
{
    List added;
    qint64 length = 0;
    for (const Segment &s : segments) {
        appendMerged(added, s);
        length += s.length;
    }
    if (added.empty())
        return;

    const auto next = splitAt(pos);
    const auto first = added.begin();
    m_list.splice(next, added);
    m_size += length;

    setCache(first, pos);
    mergeWithPrevious(next, pos + length);
    // The merge above can only have extended the last added segment, so first is still valid.
    setCache(first, pos);
    mergeWithPrevious(first, pos);
}

std::vector<Segment> SegmentList::remove(qint64 pos, qint64 length)
{
    Q_ASSERT(pos >= 0 && length >= 0 && pos + length <= m_size);
    if (length <= 0)
        return {};

    const auto first = splitAt(pos);
    const auto last = splitAt(pos + length);
    std::vector<Segment> removed(first, last);
    m_list.erase(first, last);
    m_size -= length;

    if (last != m_list.end()) {
        setCache(last, pos);
        mergeWithPrevious(last, pos);
    } else {
        setCache(m_list.end(), 0);
    }
    return removed;
}

void SegmentList::replaceMany(const std::vector<qint64> &positions, qint64 oldLength,
                              const DataSourcePtr &source)
{
    List result;
    auto it = m_list.begin();
    qint64 within = 0; // position in *it
    qint64 at = 0;     // position in the old contents

    const auto advance = [&](qint64 n, bool keep) {
        while (n > 0) {
            const qint64 k = std::min(n, it->length - within);
            if (keep)
                appendMerged(result, Segment{it->source, it->start + within, k});
            n -= k;
            at += k;
            within += k;
            if (within == it->length) {
                ++it;
                within = 0;
            }
        }
    };

    for (qint64 pos : positions) {
        Q_ASSERT(pos >= at && pos + oldLength <= m_size);
        advance(pos - at, true);
        advance(oldLength, false);
        appendMerged(result, Segment{source, 0, source->size()});
    }
    advance(m_size - at, true);

    m_list = std::move(result);
    m_size += qint64(positions.size()) * (source->size() - oldLength);
    setCache(m_list.end(), 0);
}

bool SegmentList::read(char *data, qint64 pos, qint64 length) const
{
    if (length <= 0)
        return true;
    Q_ASSERT(pos >= 0 && pos + length <= m_size);

    bool ok = true;
    qint64 offset;
    auto it = find(pos, &offset);
    while (true) {
        const qint64 within = pos - offset;
        const qint64 n = std::min(length, it->length - within);
        ok &= readSegment(*it, data, within, n);
        data += n;
        pos += n;
        length -= n;
        if (length <= 0)
            break;
        offset += it->length;
        ++it;
    }
    return ok;
}
