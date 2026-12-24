// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "RawFile.h"

#include "Error.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>

#ifdef Q_OS_UNIX
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef Q_OS_LINUX
#include <linux/fs.h>
#include <sys/ioctl.h>
#endif
#else
#include <QMutex>
#endif

static QString tr(const char *text)
{
    return QCoreApplication::translate("RawFile", text);
}

#ifdef Q_OS_UNIX

struct RawFile::Private
{
    int fd = -1;
};

static Error systemError()
{
    return Error(qt_error_string(errno));
}

RawFile::RawFile(const QString &path, Mode mode) : d(new Private)
{
    // Look before opening: opening e.g. a FIFO would block.
    const QByteArray name = QFile::encodeName(path);
    struct stat st;
    if (::stat(name.constData(), &st) != 0)
        throw systemError();
    if (S_ISDIR(st.st_mode))
        throw Error(tr("It is a directory."));
    if (!S_ISREG(st.st_mode) && !S_ISBLK(st.st_mode))
        throw Error(tr("It is not a regular file or a block device."));

    d->fd = ::open(name.constData(), (mode == ReadOnly ? O_RDONLY : O_WRONLY) | O_CLOEXEC);
    if (d->fd < 0)
        throw systemError();

    if (S_ISBLK(st.st_mode)) {
        m_resizable = false;
#ifdef Q_OS_LINUX
        quint64 bytes = 0;
        if (::ioctl(d->fd, BLKGETSIZE64, &bytes) == 0)
            m_size = qint64(bytes);
#else
        m_size = ::lseek(d->fd, 0, SEEK_END);
#endif
    } else if (::fstat(d->fd, &st) == 0) {
        m_size = st.st_size;
    }
}

RawFile::~RawFile()
{
    if (d->fd >= 0)
        ::close(d->fd);
}

qint64 RawFile::readAt(char *data, qint64 pos, qint64 length) const
{
    qint64 done = 0;
    while (done < length) {
        const ssize_t n = ::pread(d->fd, data + done, size_t(length - done), off_t(pos + done));
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        done += n;
    }
    return done;
}

void RawFile::writeAt(const char *data, qint64 pos, qint64 length)
{
    qint64 done = 0;
    while (done < length) {
        const ssize_t n = ::pwrite(d->fd, data + done, size_t(length - done), off_t(pos + done));
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0)
            throw systemError();
        if (n == 0)
            throw Error(tr("No more data could be written."));
        done += n;
    }
}

void RawFile::truncate(qint64 size)
{
    if (::ftruncate(d->fd, off_t(size)) != 0)
        throw systemError();
}

void RawFile::sync()
{
    // Some special file systems don't support syncing; that is not a failure.
    if (::fsync(d->fd) != 0 && errno != EINVAL && errno != ENOTSUP)
        throw systemError();
}

bool RawFile::isSameFileAs(const QString &path) const
{
    struct stat a, b;
    return ::fstat(d->fd, &a) == 0 && ::stat(QFile::encodeName(path).constData(), &b) == 0
        && a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

#else // !Q_OS_UNIX

struct RawFile::Private
{
    QFile file;
    QString canonicalPath;
    QMutex mutex;
};

RawFile::RawFile(const QString &path, Mode mode) : d(new Private)
{
    const QFileInfo info(path);
    if (info.isDir())
        throw Error(tr("It is a directory."));
    if (!info.exists())
        throw Error(tr("The file does not exist."));
    d->file.setFileName(path);
    // ReadWrite, because WriteOnly would truncate the file.
    if (!d->file.open(mode == ReadOnly ? QIODevice::ReadOnly
                                       : QIODevice::ReadWrite | QIODevice::Unbuffered))
        throw Error(d->file.errorString());
    d->canonicalPath = info.canonicalFilePath();
    m_size = d->file.size();
}

RawFile::~RawFile() = default;

qint64 RawFile::readAt(char *data, qint64 pos, qint64 length) const
{
    QMutexLocker lock(&d->mutex);
    return d->file.seek(pos) ? qMax<qint64>(0, d->file.read(data, length)) : 0;
}

void RawFile::writeAt(const char *data, qint64 pos, qint64 length)
{
    QMutexLocker lock(&d->mutex);
    if (!d->file.seek(pos) || d->file.write(data, length) != length)
        throw Error(d->file.errorString());
}

void RawFile::truncate(qint64 size)
{
    if (!d->file.resize(size))
        throw Error(d->file.errorString());
}

void RawFile::sync()
{
    if (!d->file.flush())
        throw Error(d->file.errorString());
}

bool RawFile::isSameFileAs(const QString &path) const
{
    return QFileInfo(path).canonicalFilePath() == d->canonicalPath;
}

#endif
