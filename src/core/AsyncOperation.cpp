// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "AsyncOperation.h"

#include "Error.h"

#include <QEventLoop>
#include <QThread>
#include <new>

AsyncOperation::AsyncOperation(const QString &description) : m_description(description) {}

AsyncOperation::~AsyncOperation()
{
    if (m_thread) {
        cancel();
        m_thread->wait();
        delete m_thread;
    }
}

void AsyncOperation::start()
{
    m_thread = QThread::create([this] { execute(); });
    connect(m_thread, &QThread::finished, this, [this] {
        emit finished();
        deleteLater();
    });
    m_thread->start();
}

void AsyncOperation::execute()
{
    try {
        run();
        m_result = m_cancelled ? Result::Cancelled : Result::Finished;
    } catch (const Error &e) {
        m_error = e.message();
        m_result = Result::Failed;
    } catch (const std::bad_alloc &) {
        m_error = tr("There is not enough memory to complete the operation.");
        m_result = Result::Failed;
    } catch (const std::exception &e) {
        m_error = QString::fromLocal8Bit(e.what());
        m_result = Result::Failed;
    }
}

AsyncOperation::Result AsyncOperation::waitForFinished()
{
    QEventLoop loop;
    Result result = Result::Pending;
    connect(this, &AsyncOperation::finished, &loop, [&] {
        result = m_result;
        loop.quit();
    });
    loop.exec();
    return result;
}
