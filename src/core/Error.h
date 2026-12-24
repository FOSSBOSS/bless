// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include <QString>
#include <exception>

/// An operation failed; message() is suitable for showing to the user.
class Error : public std::exception
{
public:
    explicit Error(const QString &message) : m_message(message), m_utf8(message.toUtf8()) {}
    QString message() const { return m_message; }
    const char *what() const noexcept override { return m_utf8.constData(); }

private:
    QString m_message;
    QByteArray m_utf8;
};

/// Text supplied by the user (a number, a pattern, a layout...) is malformed.
class FormatError : public Error
{
public:
    using Error::Error;
};
