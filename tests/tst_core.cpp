// SPDX-License-Identifier: GPL-2.0-or-later
// Tests for the parts of Bless that don't need a user interface. The basic
// cases come from the test suite of the original Bless.

#include "ByteBuffer.h"
#include "Config.h"
#include "Error.h"
#include "Exporter.h"
#include "Finder.h"
#include "NumberFormat.h"
#include "SaveOperation.h"

#include <QBuffer>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QtTest>

#ifdef Q_OS_UNIX
#include <sys/stat.h>
#include <unistd.h>
#endif

using Result = AsyncOperation::Result;

static QByteArray readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<unreadable>");
}

static void writeFile(const QString &path, const QByteArray &data)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    QCOMPARE(qint64(f.write(data)), qint64(data.size()));
}

static QByteArray contents(const ByteBuffer &b)
{
    return b.read(0, b.size());
}

static QByteArray counting(int n)
{
    QByteArray data;
    for (int i = 0; i < n; ++i)
        data.append(char(i));
    return data;
}

static Result save(ByteBuffer &b, const QString &path = QString())
{
    SaveOperation *op = b.save(path);
    return op ? op->waitForFinished() : Result::Pending;
}

class TestCore : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    int m_files = 0;

    QString newPath() { return m_dir.filePath(QStringLiteral("file%1").arg(++m_files)); }
    QString newFile(const QByteArray &data)
    {
        const QString path = newPath();
        writeFile(path, data);
        return path;
    }
    QStringList leftovers()
    {
        return QDir(m_dir.path()).entryList({QStringLiteral(".bless*")}, QDir::Files | QDir::Hidden);
    }

private slots:
    //
    // Numbers
    //

    void numbers()
    {
        using namespace NumberFormat;
        QCOMPARE(toString(0, 16), QStringLiteral("00"));
        QCOMPARE(toString(255, 16), QStringLiteral("FF"));
        QCOMPARE(toString(255, 16, true, true), QStringLiteral("0xff"));
        QCOMPARE(toString(8, 8, true), QStringLiteral("010"));
        QCOMPARE(toString(64, 8, true), QStringLiteral("0100"));
        QCOMPARE(toString(5, 2), QStringLiteral("00000101"));
        QCOMPARE(toString(7, 10), QStringLiteral("007"));
        QCOMPARE(toString(0x123456789LL, 16, false, false, 8), QStringLiteral("123456789"));

        QCOMPARE(parse(QStringLiteral("0x1fF")), 0x1ff);
        QCOMPARE(parse(QStringLiteral("017")), 15);
        QCOMPARE(parse(QStringLiteral(" 17 ")), 17);
        QCOMPARE(parse(QStringLiteral("0")), 0);
        QCOMPARE(parse(QStringLiteral("0x7fffffffffffffff")), std::numeric_limits<qint64>::max());
        for (const char *s : {"", "0x", "08", "12a", "-1", "0xg", "0x8000000000000000"})
            QVERIFY_EXCEPTION_THROWN(parse(QString::fromLatin1(s)), FormatError);
    }

    void byteStrings()
    {
        using namespace NumberFormat;
        const auto parse = [](const char *s, int base) { return bytesFromString(QString::fromLatin1(s), base); };
        QCOMPARE(parse("03 ff1a\n7", 16), QByteArray("\x03\xff\x1a\x07"));
        QCOMPARE(parse("255 1 016", 10), QByteArray("\xff\x01\x10"));
        QCOMPARE(parse("377001", 8), QByteArray("\xff\x01"));
        QCOMPARE(parse("1010 11111111", 2), QByteArray("\x0a\xff"));
        QCOMPARE(parse("  ", 16), QByteArray());
        QVERIFY_EXCEPTION_THROWN(parse("256", 10), FormatError);
        QVERIFY_EXCEPTION_THROWN(parse("400", 8), FormatError);
        QVERIFY_EXCEPTION_THROWN(parse("0g", 16), FormatError);
        QCOMPARE(bytesToString("\x03\xff", 16), QStringLiteral("03 FF"));

        const QByteArray all = counting(256);
        for (int base : {2, 8, 10, 16})
            QCOMPARE(bytesFromString(bytesToString(all, base), base), all);
    }

    void ranges()
    {
        QVERIFY(Range().isEmpty());
        QCOMPARE(Range(5, 2), Range(2, 5));
        QCOMPARE(Range(2, 5).size(), 4);
        QCOMPARE(Range(2, 5).intersected(Range(4, 9)), Range(4, 5));
        QVERIFY(Range(2, 5).intersected(Range(6, 9)).isEmpty());
        QVERIFY(Range::ofLength(3, 0).isEmpty());
    }

    //
    // Editing
    //

    void editing()
    {
        ByteBuffer b;
        QVERIFY(!b.hasChanged());
        QVERIFY(!b.hasFile());
        QVERIFY(b.append("Hello world"));
        QVERIFY(b.insert(5, ","));
        QCOMPARE(contents(b), QByteArray("Hello, world"));
        QVERIFY(b.replace(Range(7, 11), "you"));
        QCOMPARE(contents(b), QByteArray("Hello, you"));
        QVERIFY(b.remove(Range(0, 6)));
        QCOMPARE(contents(b), QByteArray("you"));
        QVERIFY(b.hasChanged());
        QVERIFY(!b.insert(4, "x"));
        QVERIFY(!b.remove(Range(2, 3)));
        QVERIFY(!b.replace(Range(3, 3), "x"));
        QCOMPARE(b.at(1), quint8('o'));

        for (int i = 0; i < 4; ++i)
            b.undo();
        QVERIFY(!b.canUndo());
        QVERIFY(!b.hasChanged());
        QCOMPARE(b.size(), 0);
        for (int i = 0; i < 4; ++i)
            b.redo();
        QVERIFY(!b.canRedo());
        QCOMPARE(contents(b), QByteArray("you"));
    }

    void groups()
    {
        ByteBuffer b;
        b.append("abc");
        b.undo();
        QVERIFY(b.canRedo());
        b.beginGroup();
        b.append("one");
        b.append("two");
        b.endGroup();
        QVERIFY(!b.canRedo()); // the original forgot to clear the redo history
        b.undo();
        QCOMPARE(b.size(), 0);
        QVERIFY(!b.canUndo());
        b.redo();
        QCOMPARE(contents(b), QByteArray("onetwo"));
        b.beginGroup();
        b.endGroup();
        b.undo();
        QVERIFY(!b.canUndo());
    }

    void cursorStates()
    {
        ByteBuffer b;
        b.append("abc");
        b.setLastEditCursor({1, 2, 3, 4});
        const auto u = b.undo();
        QVERIFY(u && u->undoOffset == 1 && u->undoDigit == 2);
        const auto r = b.redo();
        QVERIFY(r && r->redoOffset == 3 && r->redoDigit == 4);
    }

    void replaceAll()
    {
        ByteBuffer b(newFile("a--b--c--"));
        QVERIFY(b.replaceAll({1, 4, 7}, "--", "+++"));
        QCOMPARE(contents(b), QByteArray("a+++b+++c+++"));
        b.undo();
        QCOMPARE(contents(b), QByteArray("a--b--c--"));
        b.redo();
        QVERIFY(b.replaceAll({0, 11}, "?", ""));
        QCOMPARE(contents(b), QByteArray("+++b+++c++"));
        b.undo();
        QCOMPARE(b.size(), 12);
        b.undo();
        QVERIFY(!b.hasChanged());
    }

    void undoLimit()
    {
        ByteBuffer b;
        for (char c = 'a'; c <= 'e'; ++c)
            b.append(QByteArray(1, c));
        b.setMaxUndoActions(3);
        while (b.canUndo())
            b.undo();
        QCOMPARE(contents(b), QByteArray("ab"));
        QVERIFY(b.hasChanged()); // the saved state can't be reached any more
        b.setMaxUndoActions(0);
        b.append("x");
        b.append("y");
        b.undo();
        QCOMPARE(contents(b), QByteArray("abx"));
    }

    void snapshotsAreFrozen()
    {
        ByteBuffer b(newFile("0123456789"));
        b.insert(5, "abc");
        const SnapshotPtr s = b.snapshot();
        b.remove(Range(0, 9));
        b.append("zzz");
        QCOMPARE(s->read(0, s->size()), QByteArray("01234abc56789"));
        QCOMPARE(s->read(4, 5), QByteArray("4abc5"));
    }

    void openErrors()
    {
        QVERIFY_EXCEPTION_THROWN(ByteBuffer{m_dir.path()}, Error);
        QVERIFY_EXCEPTION_THROWN(ByteBuffer{newPath()}, Error);
#ifdef Q_OS_UNIX
        const QString fifo = newPath();
        QCOMPARE(::mkfifo(QFile::encodeName(fifo).constData(), 0600), 0);
        QVERIFY_EXCEPTION_THROWN(ByteBuffer{fifo}, Error); // and must not block
#endif
    }

    //
    // Saving
    //

    void saveNew()
    {
        ByteBuffer b;
        b.append("data");
        QVERIFY(!b.save());
        const QString path = newPath();
        QCOMPARE(save(b, path), Result::Finished);
        QCOMPARE(readFile(path), QByteArray("data"));
        QCOMPARE(b.fileName(), path);
        QVERIFY(b.hasFile());
        QVERIFY(!b.hasChanged());
        b.undo();
        QVERIFY(b.hasChanged());
        QCOMPARE(b.size(), 0);
        QCOMPARE(save(b), Result::Finished);
        QCOMPARE(readFile(path), QByteArray());
        b.redo();
        QCOMPARE(contents(b), QByteArray("data"));
        QCOMPARE(leftovers(), QStringList());
    }

    void saveSameSizeButMoved()
    {
        // The original skips everything that is not new when the size is
        // unchanged, and so corrupts the file.
        const QString path = newFile("0123456789");
        ByteBuffer b(path);
        b.remove(Range(2, 2));
        b.insert(8, "X");
        QCOMPARE(contents(b), QByteArray("01345678X9"));
        QCOMPARE(save(b), Result::Finished);
        QCOMPARE(readFile(path), QByteArray("01345678X9"));
        b.undo();
        b.undo();
        QCOMPARE(contents(b), QByteArray("0123456789"));
    }

    void saveOverwrittenInPlace()
    {
#ifdef Q_OS_UNIX
        const QString path = newFile("0123456789");
        struct stat before, after;
        ::stat(QFile::encodeName(path).constData(), &before);
        ByteBuffer b(path);
        b.replace(Range(3, 4), "ab");
        QCOMPARE(save(b), Result::Finished);
        QCOMPARE(readFile(path), QByteArray("012ab56789"));
        ::stat(QFile::encodeName(path).constData(), &after);
        QCOMPARE(after.st_ino, before.st_ino);
        // The old bytes are not in the file any more, but can still be restored.
        b.undo();
        QCOMPARE(contents(b), QByteArray("0123456789"));
        QCOMPARE(save(b), Result::Finished);
        QCOMPARE(readFile(path), QByteArray("0123456789"));
#endif
    }

    void saveKeepsFileProperties()
    {
#ifdef Q_OS_UNIX
        const QString path = newFile("0123456789");
        const QByteArray name = QFile::encodeName(path);
        ::chmod(name.constData(), 0750);

        const QString link = newPath();
        QVERIFY(QFile::link(path, link));
        ByteBuffer viaLink(link);
        viaLink.append("!");
        QCOMPARE(save(viaLink), Result::Finished);
        QCOMPARE(readFile(path), QByteArray("0123456789!"));
        QVERIFY(QFileInfo(link).isSymLink());
        struct stat st;
        ::stat(name.constData(), &st);
        QCOMPARE(int(st.st_mode & 0777), 0750);

        const QString hard = newPath();
        QCOMPARE(::link(name.constData(), QFile::encodeName(hard).constData()), 0);
        ByteBuffer b(path);
        b.remove(Range(0, 4));
        QCOMPARE(save(b), Result::Finished);
        QCOMPARE(readFile(hard), QByteArray("56789!"));
        QCOMPARE(leftovers(), QStringList());
#endif
    }

    void saveWithTempDir()
    {
        QTemporaryDir other;
        const QString path = newFile("abc");
        ByteBuffer b(path);
        b.setTempDir(other.path());
        b.append("def");
        QCOMPARE(save(b), Result::Finished);
        QCOMPARE(readFile(path), QByteArray("abcdef"));
        QVERIFY(QDir(other.path()).entryList(QDir::Files | QDir::Hidden).isEmpty());
    }

    void saveFailure()
    {
        const QString path = newFile("abc");
        ByteBuffer b(path);
        b.append("def");
        QCOMPARE(save(b, m_dir.path() + QStringLiteral("/missing/file")), Result::Failed);
        QCOMPARE(b.fileName(), path);
        QVERIFY(b.hasChanged());
        QVERIFY(!b.isBusy());
        QCOMPARE(contents(b), QByteArray("abcdef"));
        QCOMPARE(readFile(path), QByteArray("abc"));
        b.undo();
        QCOMPARE(contents(b), QByteArray("abc"));
        b.redo();
        QCOMPARE(save(b), Result::Finished);
        QCOMPARE(readFile(path), QByteArray("abcdef"));
    }

    void saveReadOnly()
    {
#ifdef Q_OS_UNIX
        if (::geteuid() == 0)
            QSKIP("root can write to every file");
        const QString path = newFile("abc");
        QFile::setPermissions(path, QFile::ReadOwner);
        for (const char *data : {"xyz", "longer"}) {
            ByteBuffer b(path);
            b.replace(Range(0, 2), data);
            QCOMPARE(save(b), Result::Failed);
            QCOMPARE(contents(b), QByteArray(data));
            QCOMPARE(readFile(path), QByteArray("abc"));
        }
#endif
    }

    void saveCancelled()
    {
        const QByteArray big(64 * 1024 * 1024, 'x');
        const QString path = newFile(big);
        ByteBuffer b(path);
        b.insert(0, "new");
        SaveOperation *op = b.save();
        QVERIFY(op);
        QVERIFY(b.isBusy());
        QVERIFY(!b.insert(0, "more"));
        QVERIFY(!b.save());
        op->cancel();
        QCOMPARE(op->waitForFinished(), Result::Cancelled);
        QCOMPARE(QFileInfo(path).size(), qint64(big.size()));
        QVERIFY(b.hasChanged());
        QCOMPARE(b.read(0, 4), QByteArray("newx"));
        QCOMPARE(leftovers(), QStringList());
        QVERIFY(b.insert(0, "more"));
    }

    void saveAndUndoHistory()
    {
        for (KeepUndo keep : {KeepUndo::Always, KeepUndo::IfFitsInMemory, KeepUndo::Never}) {
            ByteBuffer b(newFile("0123456789"));
            b.setKeepUndo(keep);
            b.remove(Range(0, 4));
            b.append("x");
            b.undo();
            QCOMPARE(save(b), Result::Finished);
            QVERIFY(!b.hasChanged());
            QCOMPARE(b.canUndo(), keep != KeepUndo::Never);
            QCOMPARE(b.canRedo(), keep != KeepUndo::Never);
            if (keep != KeepUndo::Never) {
                b.redo();
                b.undo();
                QVERIFY(!b.hasChanged());
                b.undo();
                QCOMPARE(contents(b), QByteArray("0123456789"));
                QVERIFY(b.hasChanged());
            }
        }
    }

    void revert()
    {
        const QString path = newFile("abc");
        ByteBuffer b(path);
        b.append("def");
        writeFile(path, "changed");
        b.revert();
        QCOMPARE(contents(b), QByteArray("changed"));
        QVERIFY(!b.canUndo() && !b.canRedo() && !b.hasChanged());
        b.append("x");
        QVERIFY(b.hasChanged());
        b.undo();
        QVERIFY(!b.hasChanged());
    }

    void changesByOthers()
    {
        const QString path = newFile("abc");
        ByteBuffer b(path);
        QSignalSpy spy(&b, &ByteBuffer::fileChangedOnDisk);

        b.append("own change");
        QCOMPARE(save(b), Result::Finished);
        QTest::qWait(300);
        QCOMPARE(spy.count(), 0);

        writeFile(path, "somebody else");
        QTRY_COMPARE(spy.count(), 1);
        QVERIFY(b.hasDiskConflict());
        QVERIFY(!b.save());
        b.revert();
        QVERIFY(!b.hasDiskConflict());
        QCOMPARE(contents(b), QByteArray("somebody else"));

        // Many programs save by replacing the file.
        const QString other = newFile("a new file");
        QVERIFY(QFile::remove(path));
        QVERIFY(QFile::rename(other, path));
        QTRY_COMPARE(spy.count(), 2);
        b.ignoreDiskConflict();
        QCOMPARE(contents(b), QByteArray("somebody else"));
        QTest::qWait(300);

        // Noticed on saving, even if the notification is late.
        writeFile(path, "yet another");
        QVERIFY(!b.save());
        QCOMPARE(spy.count(), 3);
        b.ignoreDiskConflict();
        b.append("!");
        QCOMPARE(save(b), Result::Finished);
        QCOMPARE(readFile(path), QByteArray("somebody else!"));
    }

    /// Compare thousands of random edits, undos and saves with a simple model.
    void randomized_data()
    {
        QTest::addColumn<int>("seed");
        for (int seed = 1; seed <= 12; ++seed)
            QTest::addRow("seed %d", seed) << seed;
    }

    void randomized()
    {
        QFETCH(int, seed);
        QRandomGenerator rng{quint32(seed)};
        const auto random = [&](qint64 n) { return n > 0 ? qint64(rng.generate64() % quint64(n)) : 0; };
        const auto randomBytes = [&](qint64 n) {
            QByteArray data;
            for (qint64 i = 0; i < n; ++i)
                data.append(char('a' + random(4)));
            return data;
        };

        const QString path = newFile(randomBytes(random(200)));
        ByteBuffer b(path);
        std::vector<QByteArray> states{readFile(path)};
        size_t current = 0;
        size_t saved = 0;

        for (int step = 0; step < 1500; ++step) {
            QByteArray model = states[current];
            const qint64 pos = random(model.size() + 1);
            const qint64 length = std::min<qint64>(random(12) + 1, model.size() - pos);
            bool edited = false;

            switch (random(12)) {
            case 0: case 1: {
                const QByteArray data = randomBytes(random(8) + 1);
                QVERIFY(b.insert(pos, data));
                model.insert(int(pos), data);
                edited = true;
                break;
            }
            case 2: case 3:
                if (length > 0) {
                    QVERIFY(b.remove(Range::ofLength(pos, length)));
                    model.remove(int(pos), int(length));
                    edited = true;
                }
                break;
            case 4: case 5:
                if (length > 0) {
                    const QByteArray data = randomBytes(random(2) ? length : random(12));
                    QVERIFY(b.replace(Range::ofLength(pos, length), data));
                    model.replace(int(pos), int(length), data);
                    edited = true;
                }
                break;
            case 6: {
                const QByteArray pattern = randomBytes(random(3) + 1);
                const QByteArray replacement = randomBytes(random(4));
                const auto matches = Finder(b.snapshot(), pattern).findAll(Range::ofLength(0, b.size()));
                edited = b.replaceAll(matches, pattern, replacement);
                QCOMPARE(edited, model.contains(pattern));
                model.replace(pattern, replacement);
                break;
            }
            case 7: case 8: case 9:
                for (qint64 i = random(6); i > 0 && current > 0; --i, --current)
                    b.undo();
                break;
            case 10:
                for (qint64 i = random(6); i > 0 && current + 1 < states.size(); --i, ++current)
                    b.redo();
                break;
            case 11:
                if (random(8) == 0) {
                    QCOMPARE(save(b), Result::Finished);
                    QCOMPARE(readFile(path), states[current]);
                    saved = current;
                }
                break;
            }
            if (edited) {
                states.resize(++current);
                states.push_back(model);
                if (saved >= current)
                    saved = size_t(-1);
            }
            QCOMPARE(contents(b), states[current]);
            QCOMPARE(b.hasChanged(), saved != current);
            QCOMPARE(b.canUndo(), current > 0);
            QCOMPARE(b.canRedo(), current + 1 < states.size());
            const qint64 from = random(b.size() + 1);
            QCOMPARE(b.read(from, 7), states[current].mid(int(from), 7));
        }
    }

    void hugeFile()
    {
        // Sparse, so it takes no space on file systems that support that.
        const QString path = newPath();
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        const qint64 size = 5LL * 1024 * 1024 * 1024;
        if (!f.resize(size))
            QSKIP("Cannot create a huge file");
        f.close();

        ByteBuffer b(path);
        QCOMPARE(b.size(), size);
        b.replace(Range(size - 4, size - 1), "tail");
        QCOMPARE(save(b), Result::Finished);
        QCOMPARE(b.read(size - 6, 100), QByteArray("\0\0tail", 6));
        QCOMPARE(Finder(b.snapshot(), "tail").findPrevious(size), Range(size - 4, size - 1));
        b.undo();
        QCOMPARE(b.at(size - 1), quint8(0));
        b.insert(0, "x");
        QCOMPARE(b.size(), size + 1);
        QFile::remove(path);
    }

    //
    // Finding
    //

    void find()
    {
        ByteBuffer b;
        b.append("abcabcabcab");
        const Finder f(b.snapshot(), "abca");
        QCOMPARE(f.findNext(0, 100), Range(0, 3));
        QCOMPARE(f.findNext(1, 100), Range(3, 6));
        QCOMPARE(f.findNext(1, 5), Range());
        QCOMPARE(f.findNext(7, 100), Range());
        QCOMPARE(f.findPrevious(11), Range(6, 9));
        QCOMPARE(f.findPrevious(9), Range(3, 6));
        QCOMPARE(f.findPrevious(3), Range());
        QCOMPARE(f.findAll(Range(0, 10)), (std::vector<qint64>{0, 6}));
        QCOMPARE(f.findAll(Range(0, 10), true), (std::vector<qint64>{0, 3, 6}));
        QCOMPARE(Finder(b.snapshot(), "b").findPrevious(10), Range(7, 7));
        QVERIFY(Finder(b.snapshot(), "").findNext(0, 100).isEmpty());
        QVERIFY(Finder(b.snapshot(), "").findPrevious(5).isEmpty());
    }

    void findAcrossBlocks()
    {
        const int block = 1024 * 1024;
        QByteArray data(3 * block, '.');
        const QByteArray pattern("needle");
        const QList<int> positions{0, block - 3, 2 * block - 6, 2 * block, 3 * block - 6};
        for (int p : positions)
            data.replace(p, pattern.size(), pattern);
        ByteBuffer b;
        b.append(data);
        const Finder f(b.snapshot(), pattern);

        qint64 from = 0;
        for (int p : positions) {
            QCOMPARE(f.findNext(from, data.size()).start, qint64(p));
            from = p + 1;
        }
        QVERIFY(f.findNext(from, data.size()).isEmpty());
        qint64 before = data.size();
        for (int i = int(positions.size()) - 1; i >= 0; --i) {
            QCOMPARE(f.findPrevious(before).start, qint64(positions[i]));
            before = positions[i] + pattern.size() - 1;
        }
        QVERIFY(f.findPrevious(before).isEmpty());
        QCOMPARE(int(f.findAll(Range(0, data.size() - 1)).size()), int(positions.size()));
    }

    //
    // Exporting
    //

    QString exported(const QByteArray &data, const char *pattern, Range range = Range(),
                     Exporter::Format format = Exporter::Text)
    {
        ByteBuffer b;
        b.append(data);
        QBuffer out;
        out.open(QIODevice::WriteOnly);
        Exporter(QString::fromUtf8(pattern), format)
            .run(*b.snapshot(), range.isEmpty() ? Range(0, data.size() - 1) : range, out);
        return QString::fromUtf8(out.data());
    }

    void exportPattern()
    {
        const QByteArray data = counting(15) + "\x10\x10\x11\x12\x13\x14";
        QCOMPARE(exported(data, "%A\"4\"%[%O\"4\"%: %E\"4\"e\"_\"p\"0x\"x\"|\"%] - %E\"2\"s\"*\"%%I\"2\"%\n",
                          Range(2, 20)),
                 QStringLiteral("0000:   __|  __|0x02|0x03 -       \n"
                                "0004: 0x04|0x05|0x06|0x07 - 04*05*\n"
                                "0008: 0x08|0x09|0x0A|0x0B - 08*09*\n"
                                "000C: 0x0C|0x0D|0x0E|0x10 - 0C*0D*\n"
                                "0010: 0x10|0x11|0x12|0x13 - 10*11*\n"
                                "0014: 0x14|  __|  __|  __ - 14*   \n"));
        QCOMPARE(exported("a\n<", "%E\"3\"t\"A\"%"), QStringLiteral("a.<"));
        QCOMPARE(exported("\xab", "%E\"\"t\"h\"%\\%\\n\\t\"[\\\"]\""), QStringLiteral("ab%\n\t[\"]"));
        QCOMPARE(exported("\x05", "%E\"1\"t\"B\"% "), QStringLiteral("00000101 "));
        // The example in help.html
        QCOMPARE(exported("Hello, Bless", "[%O\"6\"t\"h\"%  %E\"8\"x\" \"e\"  \"%]  %E\"8\"t\"A\"%\\n"),
                 QStringLiteral("000000  48 65 6C 6C 6F 2C 20 42  Hello, B\n"
                                "000008  6C 65 73 73              less    \n"));
        // Nothing outside of the range is exported.
        QCOMPARE(exported("\1\2\3\4", "%E\"4\"%", Range(0, 1)), QStringLiteral("0102    "));
        QCOMPARE(exported("a<", "%E\"1\"t\"A\"%", Range(), Exporter::Html),
                 QStringLiteral("<html><body><pre><span style=\"color:blue\">a</span>&lt;</pre></body></html>"));
        for (const char *bad : {"", "abc", "%E", "%E\"x\"%", "%E\"-1\"%", "%E\"1\"t\"Z\"%", "]",
                                "\"abc", "%A\"0\"%%E%", "[%E%]", "\\"})
            QVERIFY_EXCEPTION_THROWN(exported("abc", bad), FormatError);
    }

    void exportToFile()
    {
        ByteBuffer b;
        b.append("\1\2");
        const QString path = newFile("previous");
        auto *bad = new ExportOperation(&b, Range(0, 1), QStringLiteral("%E"), Exporter::Text, path);
        bool patternError = false;
        connect(bad, &AsyncOperation::finished, this, [&] { patternError = bad->isPatternError(); });
        bad->start();
        QCOMPARE(bad->waitForFinished(), Result::Failed);
        QVERIFY(patternError);
        QCOMPARE(readFile(path), QByteArray("previous"));
        auto *good = new ExportOperation(&b, Range(0, 1), QStringLiteral("%E%;"), Exporter::Text, path);
        good->start();
        QCOMPARE(good->waitForFinished(), Result::Finished);
        QCOMPARE(readFile(path), QByteArray("01;02;"));
    }

    //
    // Configuration
    //

    void preferences()
    {
        const QString defaults = QStringLiteral(BLESS_SOURCE_DIR "/resources/default-preferences.xml");
        const QString user = m_dir.filePath(QStringLiteral("config/preferences.xml"));
        {
            Preferences p(defaults, user);
            QVERIFY(p.isTrue(QStringLiteral("Session.LoadPrevious")));
            QCOMPARE(p.toInt(QStringLiteral("Undo.Actions"), 0), 100);
            QCOMPARE(p.toInt(QStringLiteral("CopyOffset.NumberBase"), 10), 10);
            QSignalSpy spy(&p, &Preferences::changed);
            p.set(QStringLiteral("Session.LoadPrevious"), false);
            p.set(QStringLiteral("Session.LoadPrevious"), false);
            p.set(QStringLiteral("Default.Layout.File"), QStringLiteral("/a <b> & \"c\""));
            QCOMPARE(spy.count(), 2);
        }
        Preferences p(defaults, user);
        QVERIFY(!p.isTrue(QStringLiteral("Session.LoadPrevious")));
        QCOMPARE(p.value(QStringLiteral("Default.Layout.File")), QStringLiteral("/a <b> & \"c\""));
        QCOMPARE(p.value(QStringLiteral("Undo.KeepAfterSave")), QStringLiteral("Memory"));
    }

    void history()
    {
        const QString path = newPath();
        {
            History h(path);
            for (const char *f : {"/1", "/2", "/3", "/4", "/5", "/6", "/3"})
                h.add(QString::fromLatin1(f));
            QVERIFY(h.save());
        }
        const QStringList expected{QStringLiteral("/3"), QStringLiteral("/6"), QStringLiteral("/5"),
                                   QStringLiteral("/4"), QStringLiteral("/2")};
        QCOMPARE(History(path).files(), expected);
    }

    void session()
    {
        // As written by the original.
        const QString path = newFile(
            "<?xml version=\"1.0\"?>\n<session>\n\t<windowheight>400</windowheight>\n"
            "\t<windowwidth>600</windowwidth>\n\t<activefile>/b</activefile>\n"
            "\t<file>\n\t\t<path>/a &amp; b</path>\n\t\t<offset>16</offset>\n"
            "\t\t<cursoroffset>5000000000</cursoroffset>\n\t\t<cursordigit>1</cursordigit>\n"
            "\t\t<layout>/x.layout</layout>\n\t\t<focusedarea>4</focusedarea>\n\t</file>\n</session>");
        Session s;
        QVERIFY(s.load(path));
        const QString copy = newPath();
        QVERIFY(s.save(copy));
        QVERIFY(s.load(copy));
        QCOMPARE(s.windowWidth, 600);
        QCOMPARE(s.windowHeight, 400);
        QCOMPARE(s.activeFile, QStringLiteral("/b"));
        QCOMPARE(int(s.files.size()), 1);
        const Session::File &f = s.files[0];
        QCOMPARE(f.path, QStringLiteral("/a & b"));
        QCOMPARE(f.offset, 16);
        QCOMPARE(f.cursorOffset, 5000000000LL);
        QCOMPARE(f.cursorDigit, 1);
        QCOMPARE(f.layout, QStringLiteral("/x.layout"));
        QCOMPARE(f.focusedArea, 4);
        QVERIFY(!s.load(newFile("<session><file>")));
        QVERIFY(!s.load(newFile("")));
        QCOMPARE(int(s.files.size()), 1);
    }
};

QTEST_GUILESS_MAIN(TestCore)
#include "tst_core.moc"
