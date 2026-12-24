// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include <QMetaType>
#include <QtGlobal>
#include <algorithm>

/// An inclusive range of byte offsets. A default constructed range is empty.
struct Range
{
    qint64 start = -1;
    qint64 end = -1;

    Range() = default;
    Range(qint64 a, qint64 b) : start(std::min(a, b)), end(std::max(a, b)) {}

    /// The range [start, start + length - 1]; empty if there is nothing in it.
    static Range ofLength(qint64 start, qint64 length)
    {
        return length > 0 ? Range(start, start + length - 1) : Range();
    }

    bool isEmpty() const { return start < 0; }
    qint64 size() const { return isEmpty() ? 0 : end - start + 1; }
    bool contains(qint64 n) const { return !isEmpty() && n >= start && n <= end; }

    Range intersected(const Range &o) const
    {
        const qint64 s = std::max(start, o.start);
        const qint64 e = std::min(end, o.end);
        return isEmpty() || o.isEmpty() || s > e ? Range() : Range(s, e);
    }

    bool operator==(const Range &o) const { return start == o.start && end == o.end; }
    bool operator!=(const Range &o) const { return !(*this == o); }
};

Q_DECLARE_METATYPE(Range)
