// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "SaveOperation.h"

#include "Error.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>
#include <QTemporaryFile>
#include <filesystem>
#include <limits>

#ifdef Q_OS_UNIX
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

static const qint64 BlockSize = 1024 * 1024;

/// Bytes of memory that can be used without disturbing the system, or -1 if unknown.
static qint64 availableMemory()
{
#ifdef Q_OS_LINUX
    // Unlike the number of free pages, this includes memory used just for caching.
    QFile f(QStringLiteral("/proc/meminfo"));
    if (f.open(QIODevice::ReadOnly)) {
        const QList<QByteArray> lines = f.readAll().split('\n');
        for (const QByteArray &line : lines)
            if (line.startsWith("MemAvailable:"))
                return line.mid(13).trimmed().split(' ').first().toLongLong() * 1024;
    }
#endif
    return -1;
}

/// Follow symbolic links, so that the file they point to is saved instead of
/// the link being replaced.
static QString resolvePath(const QString &path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath(); // empty if it doesn't exist
    return canonical.isEmpty() ? info.absoluteFilePath() : canonical;
}

SaveOperation::SaveOperation(ByteBuffer *buffer, const QString &path)
    : AsyncOperation(tr("Saving '%1'").arg(path)),
      m_snapshot(buffer->snapshot()),
      m_file(buffer->m_file),
      m_target(path),
      m_tempDir(buffer->m_tempDir),
      m_inPlace(canSaveInPlace()),
      m_keepUndo(buffer->m_keepUndo)
{
    // Redoing recomputes everything it needs, so only the undo history matters.
    for (const std::vector<Segment *> &segments : buffer->undoFileSegments()) {
        m_undoSegments.emplace_back();
        for (const Segment *s : segments)
            m_undoSegments.back().push_back(*s);
    }
}

bool SaveOperation::canSaveInPlace() const
{
    if (!m_file || m_snapshot->size() != m_file->size() || !m_file->file().isSameFileAs(m_target))
        return false;

    // The parts that are left alone must already be at the right place. After
    // e.g. deleting one byte and inserting another elsewhere they are not,
    // although the size is the same.
    qint64 pos = 0;
    for (const Segment &s : m_snapshot->segments()) {
        if (s.source == m_file && s.start != pos)
            return false;
        pos += s.length;
    }
    return true;
}

void SaveOperation::run()
{
    if (m_inPlace)
        saveInPlace();
    else
        saveThroughTempFile();
}

void SaveOperation::preserveUndo()
{
    if (m_keepUndo == KeepUndo::Never)
        return;

    for (auto &segments : m_undoSegments) {
        qint64 needed = 0;
        for (const Segment &s : segments)
            needed += s.length;
        if (m_keepUndo == KeepUndo::IfFitsInMemory && needed > 0) {
            const qint64 available = availableMemory();
            if (available >= 0 && needed > available / 2)
                return;
        }

        try {
            for (Segment &s : segments) {
                if (s.length > std::numeric_limits<int>::max() / 2)
                    return; // more than a QByteArray can hold
                QByteArray data(int(s.length), Qt::Uninitialized);
                if (s.source->read(data.data(), s.start, s.length) != s.length)
                    return;
                s = Segment{std::make_shared<MemorySource>(data), 0, s.length};
            }
        } catch (const std::bad_alloc &) {
            return;
        }
        ++m_undoKept;
    }
}

void SaveOperation::applyPreservedUndo(ByteBuffer *buffer) const
{
    const auto history = buffer->undoFileSegments();
    Q_ASSERT(history.size() == m_undoSegments.size());
    for (size_t i = 0; i < m_undoKept; ++i)
        for (size_t j = 0; j < history[i].size(); ++j)
            *history[i][j] = m_undoSegments[i][j];
    buffer->dropOldestUndo(history.size() - m_undoKept);

    if (m_keepUndo == KeepUndo::Never)
        buffer->clearRedo();
}

void SaveOperation::saveInPlace()
{
    RawFile out(m_target, RawFile::WriteOnly);
    preserveUndo();
    if (isCancelled())
        return;

    // Leaving half of the changes in the file would be worse than finishing,
    // so from here on the operation can't be cancelled.
    m_targetModified = true;

    QByteArray block(int(BlockSize), Qt::Uninitialized);
    qint64 pos = 0;
    for (const Segment &s : m_snapshot->segments()) {
        if (s.source != m_file) {
            for (qint64 done = 0; done < s.length;) {
                const qint64 n = std::min(BlockSize, s.length - done);
                if (s.source->read(block.data(), s.start + done, n) != n)
                    throw Error(tr("Some of the data could not be read."));
                out.writeAt(block.constData(), pos + done, n);
                done += n;
                setProgress(pos + done, m_snapshot->size());
            }
        }
        pos += s.length;
    }
    out.sync();
}

/// Write the whole buffer to a file.
void SaveOperation::writeAll(QFile &out)
{
    QByteArray block(int(BlockSize), Qt::Uninitialized);
    const qint64 size = m_snapshot->size();
    for (qint64 pos = 0; pos < size && !isCancelled();) {
        const qint64 n = std::min(BlockSize, size - pos);
        if (!m_snapshot->read(block.data(), pos, n))
            throw Error(tr("Some of the data could not be read. The file may have been "
                           "truncated by another program."));
        if (out.write(block.constData(), n) != n)
            throw Error(out.errorString());
        pos += n;
        setProgress(pos, size);
    }
    if (!out.flush())
        throw Error(out.errorString());
#ifdef Q_OS_UNIX
    if (!isCancelled() && ::fsync(out.handle()) != 0 && errno != EINVAL && errno != ENOTSUP)
        throw Error(qt_error_string(errno));
#endif
}

/// Whether the file must be overwritten because replacing it with a new one
/// would break hard links or change its owner.
static bool mustKeepInode(const QString &path)
{
#ifdef Q_OS_UNIX
    struct stat st;
    return ::stat(QFile::encodeName(path).constData(), &st) == 0
        && (st.st_nlink > 1 || st.st_uid != ::geteuid());
#else
    Q_UNUSED(path)
    return false;
#endif
}

/// Give a new file the permissions it would have had without the detour
/// through a temporary file. Returns false if that's not possible.
static bool adoptPermissions(const QString &tempPath, const QString &target)
{
#ifdef Q_OS_UNIX
    const QByteArray temp = QFile::encodeName(tempPath);
    struct stat st, tempSt;
    if (::stat(QFile::encodeName(target).constData(), &st) != 0) {
        const mode_t mask = ::umask(0);
        ::umask(mask);
        return ::chmod(temp.constData(), 0666 & ~mask) == 0;
    }
    if (::stat(temp.constData(), &tempSt) != 0)
        return false;
    if (tempSt.st_gid != st.st_gid && ::chown(temp.constData(), uid_t(-1), st.st_gid) != 0)
        return false;
    return ::chmod(temp.constData(), st.st_mode & 07777) == 0;
#else
    return !QFile::exists(target) || QFile::setPermissions(tempPath, QFile::permissions(target));
#endif
}

QString SaveOperation::chooseTempDir(bool overwriting) const
{
    if (!m_tempDir.isEmpty() && QFileInfo(m_tempDir).isDir())
        return m_tempDir;
    // Next to the final file the temporary one can simply be renamed.
    const QFileInfo dir(QFileInfo(m_target).absolutePath());
    if (dir.isWritable() || !overwriting)
        return dir.absoluteFilePath();
    return QDir::tempPath();
}

void SaveOperation::saveThroughTempFile()
{
    const QString target = resolvePath(m_target);
    const QFileInfo info(target);
    if (info.isDir())
        throw Error(tr("It is a directory."));
    if (info.exists() && !info.isFile())
        throw Error(tr("It is not a regular file."));
    if (info.exists() && !info.isWritable())
        throw Error(tr("You do not have permission to write to this file."));

    const QString tempDir = chooseTempDir(info.exists());
    const QStorageInfo storage(tempDir);
    if (storage.isValid() && storage.isReady() && storage.bytesAvailable() < m_snapshot->size())
        throw Error(tr("There is not enough free space in '%1'.").arg(tempDir));

    // Removed automatically, unless it has been moved to its final location.
    QTemporaryFile temp(tempDir + QStringLiteral("/.bless-XXXXXX"));
    if (!temp.open())
        throw Error(tr("Cannot create a temporary file in '%1': %2").arg(tempDir, temp.errorString()));
    const QString tempPath = temp.fileName();

    writeAll(temp);
    if (!isCancelled())
        preserveUndo();
    if (isCancelled())
        return;
    temp.close();

    try {
        installTempFile(tempPath);
    } catch (const Error &e) {
        if (!m_targetModified)
            throw;
        // The original is damaged, so the temporary file is all there is.
        temp.setAutoRemove(false);
        m_rescued = std::make_shared<FileSource>(tempPath);
        throw Error(tr("%1\n\nThe file may be damaged now, but a complete copy of your data is "
                       "in '%2'.").arg(e.message(), tempPath));
    }
}

static std::filesystem::path nativePath(const QString &path)
{
#ifdef Q_OS_WIN
    return path.toStdWString();
#else
    return QFile::encodeName(path).toStdString();
#endif
}

/// Put the finished temporary file in the place of the final one.
void SaveOperation::installTempFile(const QString &tempPath)
{
    const QString target = resolvePath(m_target);

    if (!mustKeepInode(target) && adoptPermissions(tempPath, target)) {
        std::error_code error;
        std::filesystem::rename(nativePath(tempPath), nativePath(target), error);
        if (!error)
            return;
        // Probably on another file system. Fall through to copying.
    }

    RawFile in(tempPath, RawFile::ReadOnly);
    const QFileInfo info(target);
    if (!info.exists()) {
        QFile created(target);
        if (!created.open(QIODevice::WriteOnly))
            throw Error(created.errorString());
    }
    const QStorageInfo storage(QFileInfo(target).absolutePath());
    if (storage.isValid() && storage.isReady()
        && storage.bytesAvailable() < in.size() - QFileInfo(target).size())
        throw Error(tr("There is not enough free space to save the file."));

    RawFile out(target, RawFile::WriteOnly);
    m_targetModified = true;
    QByteArray block(int(BlockSize), Qt::Uninitialized);
    for (qint64 pos = 0; pos < in.size();) {
        const qint64 n = std::min(BlockSize, in.size() - pos);
        if (in.readAt(block.data(), pos, n) != n)
            throw Error(tr("The temporary file could not be read."));
        out.writeAt(block.constData(), pos, n);
        pos += n;
        setProgress(pos, in.size());
    }
    out.truncate(in.size());
    out.sync();
}
