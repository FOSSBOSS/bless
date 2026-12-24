// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include "AsyncOperation.h"
#include "ByteBuffer.h"

/// Combines a range of bytes with an operand, which is repeated as often as
/// needed. The buffer is not changed until apply() is called.
class BitwiseOperation : public AsyncOperation
{
    Q_OBJECT
public:
    enum Type { And, Or, Xor, Not };

    /// The operand must not be empty, except for Not.
    BitwiseOperation(const ByteBuffer *buffer, const Range &range, Type type, const QByteArray &operand);

    /// Replace the range with the result, as a single action. Returns false
    /// if the buffer can't be changed.
    bool apply(ByteBuffer *buffer) const;

protected:
    void run() override;

private:
    const SnapshotPtr m_data;
    const Range m_range;
    const Type m_type;
    const QByteArray m_operand;
    std::vector<QByteArray> m_blocks;
};
