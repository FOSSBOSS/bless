// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "Exporter.h"

#include "Error.h"
#include "NumberFormat.h"

#include <QCoreApplication>
#include <QMap>
#include <QSaveFile>
#include <limits>

static QString tr(const char *text)
{
    return QCoreApplication::translate("Exporter", text);
}

struct Exporter::Run
{
    enum class Token { LeftBracket, RightBracket, Percent, Character, String, End };
    using Command = QMap<QChar, QString>;

    const QString pattern;
    const Format format;
    const Snapshot &data;
    const Range range;
    QIODevice &out;

    int index = 0;  // in the pattern
    QString text;   // of the current token
    qint64 pos;     // in the data
    qint64 alignment = 1;
    std::vector<qint64> savedPositions;

    QString output;
    QByteArray cache; // data that has been read ahead
    qint64 cacheStart = 0;

    Run(const QString &pattern, Format format, const Snapshot &data, const Range &range, QIODevice &out)
        : pattern(pattern), format(format), data(data), range(range), out(out), pos(range.start)
    {
    }

    //
    // Interpreting the pattern
    //

    [[noreturn]] void fail() const
    {
        throw FormatError(tr("Error at format position %1").arg(index));
    }

    Token nextToken()
    {
        if (index >= pattern.size())
            return Token::End;
        const QChar c = pattern[index];
        switch (c.unicode()) {
        case '[': ++index; return Token::LeftBracket;
        case ']': ++index; return Token::RightBracket;
        case '%': ++index; return Token::Percent;
        case '"': ++index; text = quotedString(); return Token::String;
        case '\\': text = escapedCharacter(); return Token::Character;
        default: ++index; text = c; return Token::Character;
        }
    }

    QString quotedString()
    {
        QString s;
        while (index < pattern.size()) {
            if (pattern[index] == QLatin1Char('\\')) {
                s += escapedCharacter();
            } else if (pattern[index] == QLatin1Char('"')) {
                ++index;
                return s;
            } else {
                s += pattern[index++];
            }
        }
        fail();
    }

    QChar escapedCharacter()
    {
        ++index;
        if (index >= pattern.size())
            fail();
        const QChar c = pattern[index++];
        if (c == QLatin1Char('n'))
            return QLatin1Char('\n');
        if (c == QLatin1Char('t'))
            return QLatin1Char('\t');
        return c;
    }

    /// Parse what follows a '%', up to and including the next one.
    Command parseCommand()
    {
        Command command;
        QChar option = QLatin1Char(' ');
        while (true) {
            switch (nextToken()) {
            case Token::Percent:
                return command;
            case Token::Character:
                option = text[0];
                command[option] = QString();
                break;
            case Token::String:
                command[option] = text;
                break;
            default:
                fail();
            }
        }
    }

    int number(const QString &s, int defaultValue, int minimum) const
    {
        if (s.isEmpty())
            return defaultValue;
        bool ok;
        const int n = s.toInt(&ok);
        if (!ok || n < minimum)
            fail();
        return n;
    }

    /// The base for a type option; 0 stands for ASCII.
    int base(const Command &command, bool *lowercase) const
    {
        const QString type = command.value(QLatin1Char('t'), QStringLiteral("H"));
        *lowercase = type == QLatin1String("h");
        if (type == QLatin1String("H") || *lowercase)
            return 16;
        if (type == QLatin1String("D"))
            return 10;
        if (type == QLatin1String("O"))
            return 8;
        if (type == QLatin1String("B"))
            return 2;
        if (type == QLatin1String("A"))
            return 0;
        fail();
    }

    void execute(const Command &command)
    {
        const auto has = [&](char c) { return command.contains(QLatin1Char(c)); };
        const auto value = [&](char c) { return command.value(QLatin1Char(c)); };

        if (has('E')) {
            pos += writeBytes(command, number(value('E'), 1, 0));
        } else if (has('I')) {
            pos += number(value('I'), 1, 0);
        } else if (has('O')) {
            bool lowercase;
            const int b = base(command, &lowercase);
            if (b == 0)
                fail();
            output += NumberFormat::toString(pos / alignment * alignment, b, false, lowercase,
                                             number(value('O'), 8, 1));
        } else if (has('A')) {
            alignment = number(value('A'), 0, 1);
            if (alignment == 0)
                fail();
        }
    }

    //
    // Writing
    //

    quint8 byteAt(qint64 at)
    {
        if (at < cacheStart || at >= cacheStart + cache.size()) {
            cacheStart = at;
            cache.resize(int(std::min<qint64>(256 * 1024, data.size() - at)));
            if (!data.read(cache.data(), at, cache.size()))
                throw Error(tr("Some of the data could not be read."));
        }
        return quint8(cache[int(at - cacheStart)]);
    }

    /// Fill the space that s would have taken.
    void writeFiller(const QString &s, const QString &filler)
    {
        const QString &f = filler.isEmpty() ? QStringLiteral(" ") : filler;
        output += f.repeated(int(s.size() / f.size()) + 1).left(s.size());
    }

    void writeByte(const Command &command, qint64 at, bool present)
    {
        const QString prefix = command.value(QLatin1Char('p'));
        const QString suffix = command.value(QLatin1Char('s'));
        bool lowercase;
        const int b = base(command, &lowercase);
        const quint8 byte = present ? byteAt(at) : 0;
        const QString s = b != 0 ? NumberFormat::toString(byte, b, false, lowercase)
            : byte >= 32 && byte < 127 ? QString(QLatin1Char(char(byte)))
                                       : QStringLiteral(".");

        const bool coloured = format == Html && at % 2 == 0;
        if (coloured)
            output += QLatin1String("<span style=\"color:blue\">");
        if (present) {
            output += prefix;
            output += format == Html ? s.toHtmlEscaped() : s;
            output += suffix;
        } else {
            writeFiller(prefix, QString());
            writeFiller(s, command.value(QLatin1Char('e')));
            writeFiller(suffix, QString());
        }
        if (coloured)
            output += QLatin1String("</span>");
    }

    /// Returns the number of bytes of data that were written.
    int writeBytes(const Command &command, int count)
    {
        const QString separator = command.value(QLatin1Char('x'));
        int written = 0;
        const qint64 aligned = pos / alignment * alignment;
        // Leave empty places before the first byte if it is not aligned.
        const qint64 end = std::max(aligned + count, pos);
        for (qint64 at = aligned; at < end; ++at) {
            if (at != aligned)
                output += separator;
            const bool present = at >= pos && at <= range.end;
            writeByte(command, at, present);
            written += present ? 1 : 0;
            flush(false);
        }
        return written;
    }

    void flush(bool all)
    {
        if (!all && output.size() < 64 * 1024)
            return;
        const QByteArray bytes = output.toUtf8();
        output.clear();
        if (out.write(bytes) != bytes.size())
            throw Error(out.errorString());
    }

    //
    // The main loop
    //

    void run(const Progress &progress)
    {
        if (format == Html)
            output += QLatin1String("<html><body><pre>");

        qint64 loopStart = pos;
        int loops = 0;
        while (true) {
            switch (nextToken()) {
            case Token::LeftBracket:
                savedPositions.push_back(pos);
                break;
            case Token::RightBracket:
                if (savedPositions.empty())
                    fail();
                pos = savedPositions.back();
                savedPositions.pop_back();
                break;
            case Token::Percent:
                execute(parseCommand());
                break;
            case Token::Character:
            case Token::String:
                output += text;
                break;
            case Token::End:
                if (pos > range.end) {
                    if (format == Html)
                        output += QLatin1String("</pre></body></html>");
                    flush(true);
                    return;
                }
                if (pos <= loopStart)
                    throw FormatError(tr("Pattern causes infinite loop"));
                loopStart = pos;
                savedPositions.clear();
                index = 0;
                flush(false);
                if (++loops % 256 == 0 && progress && !progress(pos))
                    return;
                break;
            }
        }
    }
};

void Exporter::run(const Snapshot &data, const Range &range, QIODevice &out,
                   const Progress &progress)
{
    const Range valid = range.intersected(Range::ofLength(0, data.size()));
    if (!valid.isEmpty())
        Run(m_pattern, m_format, data, valid, out).run(progress);
}

//
// ExportOperation
//

ExportOperation::ExportOperation(const ByteBuffer *buffer, const Range &range,
                                 const QString &pattern, Exporter::Format format,
                                 const QString &path)
    : AsyncOperation(tr("Exporting to '%1'").arg(path)),
      m_data(buffer->snapshot()),
      m_range(range),
      m_exporter(pattern, format),
      m_path(path)
{
}

void ExportOperation::run()
{
    QSaveFile file(m_path);
    file.setDirectWriteFallback(true);
    if (!file.open(QIODevice::WriteOnly))
        throw Error(file.errorString());
    try {
        m_exporter.run(*m_data, m_range, file, [&](qint64 pos) {
            setProgress(pos - m_range.start, m_range.size());
            return !isCancelled();
        });
    } catch (const FormatError &) {
        m_patternError = true;
        throw;
    }
    if (!isCancelled() && !file.commit())
        throw Error(file.errorString());
}
