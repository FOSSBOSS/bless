// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "Bitwise.h"

#include "Error.h"

static const qint64 BlockSize = 4 * 1024 * 1024;

BitwiseOperation::BitwiseOperation(const ByteBuffer *buffer, const Range &range, Type type,
                                   const QByteArray &operand)
    : AsyncOperation(tr("Performing operation")),
      m_data(buffer->snapshot()),
      m_range(range.intersected(Range::ofLength(0, buffer->size()))),
      m_type(type),
      m_operand(operand)
{
    Q_ASSERT(type == Not || !operand.isEmpty());
}

void BitwiseOperation::run()
{
    const qint64 size = m_range.size();
    for (qint64 done = 0; done < size && !isCancelled(); done += BlockSize) {
        QByteArray block(int(std::min(BlockSize, size - done)), Qt::Uninitialized);
        if (!m_data->read(block.data(), m_range.start + done, block.size()))
            throw Error(tr("Some of the data could not be read."));

        char *bytes = block.data();
        const char *operand = m_operand.constData();
        const qint64 length = m_operand.size();
        for (qint64 i = 0; i < block.size(); ++i) {
            const char other = m_type == Not ? 0 : operand[(done + i) % length];
            switch (m_type) {
            case And: bytes[i] = char(bytes[i] & other); break;
            case Or: bytes[i] = char(bytes[i] | other); break;
            case Xor: bytes[i] = char(bytes[i] ^ other); break;
            case Not: bytes[i] = char(~bytes[i]); break;
            }
        }
        m_blocks.push_back(block);
        setProgress(done, size);
    }
}

bool BitwiseOperation::apply(ByteBuffer *buffer) const
{
    if (m_range.isEmpty() || m_range.end >= buffer->size() || buffer->isBusy())
        return false;
    buffer->beginGroup();
    qint64 pos = m_range.start;
    for (const QByteArray &block : m_blocks) {
        buffer->replace(Range::ofLength(pos, block.size()), block);
        pos += block.size();
    }
    buffer->endGroup();
    return true;
}
