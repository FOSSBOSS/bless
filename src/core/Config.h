// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include <QMap>
#include <QObject>
#include <QStringList>
#include <vector>

/// Files that hold the user's configuration. Their formats are the same as in
/// the original Bless, so both programs can share them.
namespace Config {

/// The directory for the user's files, usually ~/.config/bless.
QString userDir();
/// A file in userDir().
QString userPath(const QString &fileName);

} // namespace Config

/// Named settings, saved whenever one of them changes.
class Preferences : public QObject
{
    Q_OBJECT
public:
    /// Load the defaults and then the user's changes, if they exist.
    Preferences(const QString &defaultsPath, const QString &userPath, QObject *parent = nullptr);

    QString value(const QString &key) const { return m_values.value(key); }
    bool isTrue(const QString &key) const { return value(key) == QLatin1String("True"); }
    int toInt(const QString &key, int fallback) const;

    void set(const QString &key, const QString &value);
    void set(const QString &key, bool value) { set(key, QString::fromLatin1(value ? "True" : "False")); }
    void set(const QString &key, const char *value) { set(key, QString::fromUtf8(value)); }

signals:
    void changed(const QString &key);

private:
    void load(const QString &path);
    void save() const;

    const QString m_userPath;
    QMap<QString, QString> m_values;
};

/// The most recently used files, latest first.
class History : public QObject
{
    Q_OBJECT
public:
    static const int MaxSize = 5;

    explicit History(const QString &path, QObject *parent = nullptr);

    QStringList files() const { return m_files; }
    void add(const QString &file);
    bool save() const;

signals:
    void changed();

private:
    const QString m_path;
    QStringList m_files;
};

/// The files that were open, and the size of the window, when the program ended.
struct Session
{
    struct File
    {
        QString path;
        qint64 offset = 0; ///< first visible offset
        qint64 cursorOffset = 0;
        int cursorDigit = 0;
        QString layout;
        int focusedArea = 0;
    };

    int windowWidth = 0;
    int windowHeight = 0;
    QString activeFile;
    std::vector<File> files;

    /// Returns false if there is no valid session in the file.
    bool load(const QString &path);
    bool save(const QString &path) const;
};
