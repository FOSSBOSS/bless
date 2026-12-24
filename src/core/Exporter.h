// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include "AsyncOperation.h"
#include "ByteBuffer.h"

#include <functional>

class QIODevice;

/// Writes bytes as text, as directed by a pattern. For example
///     %A"4"%[%O"4"%: %E"4"e"_"p"0x"x"|"%] - %E"2"s"*"%%I"2"%\n
/// The pattern is repeated until the whole range has been exported. In it
///     %E"n"%  exports n bytes and moves past them. More options may follow:
///             p"" prefix, s"" suffix, x"" separator, e"" filler for missing
///             bytes, t"" type: H h (hexadecimal) D (decimal) O (octal)
///             B (binary) A (ASCII)
///     %I"n"%  skips n bytes
///     %O"n"%  writes the current offset with n digits; t"" sets the type
///     %A"n"%  aligns offsets and bytes to multiples of n
///     [ ]     return to the position at the opening bracket
///     "text"  and other characters are written as they are, \\ escapes
class Exporter
{
public:
    enum Format { Text, Html };

    Exporter(const QString &pattern, Format format) : m_pattern(pattern), m_format(format) {}

    /// Called now and then with the position reached; return false to stop.
    using Progress = std::function<bool(qint64)>;

    /// Throws FormatError if the pattern is wrong and Error if writing fails.
    void run(const Snapshot &data, const Range &range, QIODevice &out,
             const Progress &progress = nullptr);

private:
    struct Run;

    const QString m_pattern;
    const Format m_format;
};

/// Exports to a file in the background. An existing file is only replaced once
/// everything has been exported.
class ExportOperation : public AsyncOperation
{
    Q_OBJECT
public:
    ExportOperation(const ByteBuffer *buffer, const Range &range, const QString &pattern,
                    Exporter::Format format, const QString &path);

    QString path() const { return m_path; }
    /// Whether the operation failed because of a mistake in the pattern.
    bool isPatternError() const { return m_patternError; }

protected:
    void run() override;

private:
    const SnapshotPtr m_data;
    const Range m_range;
    Exporter m_exporter;
    const QString m_path;
    bool m_patternError = false;
};
