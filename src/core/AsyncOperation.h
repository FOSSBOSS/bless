// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include <QObject>
#include <QString>
#include <atomic>

class QThread;

/// Work done in a background thread. Subclasses do it in run(), which must not
/// touch objects of the GUI thread. Objects delete themselves once finished()
/// has been delivered.
class AsyncOperation : public QObject
{
    Q_OBJECT
public:
    enum class Result { Pending, Finished, Cancelled, Failed };

    explicit AsyncOperation(const QString &description);
    ~AsyncOperation() override;

    void start();
    void cancel() { m_cancelled = true; }

    /// Block, while still processing events, until the operation finishes.
    /// finished() has been delivered, but the object is gone, on return.
    Result waitForFinished();

    QString description() const { return m_description; }
    double progress() const { return m_progress; } ///< from 0 to 1

    // These are meaningful once finished() has been emitted.
    Result result() const { return m_result; }
    QString errorString() const { return m_error; }

signals:
    /// Emitted in the GUI thread, however the operation ended.
    void finished();

protected:
    /// Do the work, polling isCancelled(). Report failures by throwing Error.
    virtual void run() = 0;

    bool isCancelled() const { return m_cancelled; }
    void setProgress(qint64 done, qint64 total)
    {
        m_progress = total > 0 ? double(done) / double(total) : 0.0;
    }

private:
    void execute();

    const QString m_description;
    std::atomic<bool> m_cancelled{false};
    std::atomic<double> m_progress{0.0};
    Result m_result = Result::Pending;
    QString m_error;
    QThread *m_thread = nullptr;
};
