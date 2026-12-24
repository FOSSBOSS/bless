// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "Config.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <functional>

QString Config::userDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/bless");
}

QString Config::userPath(const QString &fileName)
{
    return userDir() + QLatin1Char('/') + fileName;
}

/// Write an XML file, using a callback for the contents of the root element.
static bool writeXml(const QString &path, const QString &root,
                     const std::function<void(QXmlStreamWriter &)> &writeContents)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning("Cannot write '%s': %s", qPrintable(path), qPrintable(file.errorString()));
        return false;
    }
    QXmlStreamWriter xml(&file);
    xml.setAutoFormatting(true);
    xml.setAutoFormattingIndent(-1); // a tab
    xml.writeStartDocument();
    xml.writeStartElement(root);
    writeContents(xml);
    xml.writeEndElement();
    xml.writeEndDocument();
    return !xml.hasError() && file.commit();
}

//
// Preferences
//

Preferences::Preferences(const QString &defaultsPath, const QString &userPath, QObject *parent)
    : QObject(parent), m_userPath(userPath)
{
    load(defaultsPath);
    load(userPath);
}

int Preferences::toInt(const QString &key, int fallback) const
{
    bool ok;
    const int n = value(key).toInt(&ok);
    return ok ? n : fallback;
}

void Preferences::set(const QString &key, const QString &value)
{
    if (m_values.contains(key) && m_values.value(key) == value)
        return;
    m_values[key] = value;
    save();
    emit changed(key);
}

void Preferences::load(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return;
    QXmlStreamReader xml(&file);
    while (!xml.atEnd()) {
        if (xml.readNext() == QXmlStreamReader::StartElement && xml.name() == QLatin1String("pref")) {
            const QString name = xml.attributes().value(QLatin1String("name")).toString();
            const QString text = xml.readElementText(QXmlStreamReader::IncludeChildElements);
            if (!name.isEmpty() && !xml.hasError())
                m_values[name] = text;
        }
    }
    if (xml.hasError())
        qWarning("Error in '%s': %s", qPrintable(path), qPrintable(xml.errorString()));
}

void Preferences::save() const
{
    writeXml(m_userPath, QStringLiteral("preferences"), [this](QXmlStreamWriter &xml) {
        for (auto it = m_values.begin(); it != m_values.end(); ++it) {
            xml.writeStartElement(QStringLiteral("pref"));
            xml.writeAttribute(QStringLiteral("name"), it.key());
            xml.writeCharacters(it.value());
            xml.writeEndElement();
        }
    });
}

//
// History
//

History::History(const QString &path, QObject *parent) : QObject(parent), m_path(path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return;
    QXmlStreamReader xml(&file);
    while (!xml.atEnd())
        if (xml.readNext() == QXmlStreamReader::StartElement && xml.name() == QLatin1String("file"))
            add(xml.readElementText());
}

void History::add(const QString &file)
{
    if (file.isEmpty())
        return;
    m_files.removeAll(file);
    m_files.prepend(file);
    while (m_files.size() > MaxSize)
        m_files.removeLast();
    emit changed();
}

bool History::save() const
{
    return writeXml(m_path, QStringLiteral("history"), [this](QXmlStreamWriter &xml) {
        // The latest one goes last, as if they were added again one by one.
        for (int i = int(m_files.size()) - 1; i >= 0; --i)
            xml.writeTextElement(QStringLiteral("file"), m_files[i]);
    });
}

//
// Session
//

bool Session::load(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;

    Session session;
    QXmlStreamReader xml(&file);
    xml.readNextStartElement();
    if (xml.name() != QLatin1String("session"))
        return false;
    while (xml.readNextStartElement()) {
        if (xml.name() == QLatin1String("windowheight")) {
            session.windowHeight = xml.readElementText().toInt();
        } else if (xml.name() == QLatin1String("windowwidth")) {
            session.windowWidth = xml.readElementText().toInt();
        } else if (xml.name() == QLatin1String("activefile")) {
            session.activeFile = xml.readElementText();
        } else if (xml.name() == QLatin1String("file")) {
            File f;
            while (xml.readNextStartElement()) {
                const QString name = xml.name().toString();
                const QString text = xml.readElementText();
                if (name == QLatin1String("path"))
                    f.path = text;
                else if (name == QLatin1String("offset"))
                    f.offset = text.toLongLong();
                else if (name == QLatin1String("cursoroffset"))
                    f.cursorOffset = text.toLongLong();
                else if (name == QLatin1String("cursordigit"))
                    f.cursorDigit = text.toInt();
                else if (name == QLatin1String("layout"))
                    f.layout = text;
                else if (name == QLatin1String("focusedarea"))
                    f.focusedArea = text.toInt();
            }
            session.files.push_back(f);
        } else {
            xml.skipCurrentElement();
        }
    }
    if (xml.hasError())
        return false;
    *this = session;
    return true;
}

bool Session::save(const QString &path) const
{
    return writeXml(path, QStringLiteral("session"), [this](QXmlStreamWriter &xml) {
        const auto number = [&](const char *name, qint64 n) {
            xml.writeTextElement(QString::fromLatin1(name), QString::number(n));
        };
        number("windowheight", windowHeight);
        number("windowwidth", windowWidth);
        xml.writeTextElement(QStringLiteral("activefile"), activeFile);
        for (const File &f : files) {
            xml.writeStartElement(QStringLiteral("file"));
            xml.writeTextElement(QStringLiteral("path"), f.path);
            number("offset", f.offset);
            number("cursoroffset", f.cursorOffset);
            number("cursordigit", f.cursorDigit);
            xml.writeTextElement(QStringLiteral("layout"), f.layout);
            number("focusedarea", f.focusedArea);
            xml.writeEndElement();
        }
    });
}
