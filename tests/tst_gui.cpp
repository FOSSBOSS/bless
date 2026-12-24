// SPDX-License-Identifier: GPL-2.0-or-later
// Tests for the user interface of Bless. They run without a display, and use
// a temporary directory for the configuration.

#include "Bars.h"
#include "Config.h"
#include "Error.h"
#include "ExportDialog.h"
#include "MainWindow.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QScrollBar>
#include <QStatusBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolBar>
#include <QtTest>

static QTemporaryDir *s_dir;

static QString text(const char *s)
{
    return QString::fromUtf8(s);
}

static QByteArray readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<unreadable>");
}

static QString newFile(const QByteArray &data, const char *name = nullptr)
{
    static int count = 0;
    const QString path = s_dir->filePath(name ? text(name) : text("file%1").arg(++count));
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size())
        qFatal("Cannot write a test file");
    return path;
}

static QByteArray counting(int n)
{
    QByteArray data;
    for (int i = 0; i < n; ++i)
        data.append(char(i));
    return data;
}

static HexLayout layoutFrom(const char *xml)
{
    return HexLayout::load(newFile(QByteArray("<layout>") + xml + "</layout>"));
}

/// A hex view with its own buffer.
struct View
{
    ByteBuffer buffer;
    HexView view{&buffer};

    explicit View(const QByteArray &data = QByteArray(), const char *layout = nullptr)
    {
        if (!data.isEmpty())
            buffer.append(data);
        view.setHexLayout(layout ? layoutFrom(layout)
                                 : HexLayout::load(HexLayout::builtInDir() + text("/bless-16-bytes-per-row.layout")));
        view.resize(1000, 300);
        view.show();
        view.setFocus();
    }

    QByteArray contents() const { return buffer.read(0, buffer.size()); }
    void type(const char *keys) { QTest::keyClicks(&view, text(keys)); }
    void press(int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) { QTest::keyClick(&view, Qt::Key(key), modifiers); }

    int area(HexLayout::Area::Type type) const
    {
        for (size_t i = 0; i < view.hexLayout().areas.size(); ++i)
            if (view.hexLayout().areas[i].type == type)
                return int(i);
        return -1;
    }
    void mouse(QEvent::Type type, const QPoint &pos, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        const bool move = type == QEvent::MouseMove;
        const bool release = type == QEvent::MouseButtonRelease;
        QMouseEvent event(type, pos, view.viewport()->mapToGlobal(pos), move ? Qt::NoButton : Qt::LeftButton,
                          release ? Qt::NoButton : Qt::LeftButton, modifiers);
        QCoreApplication::sendEvent(view.viewport(), &event);
    }
    void click(const QPoint &pos, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        mouse(QEvent::MouseButtonPress, pos, modifiers);
        mouse(QEvent::MouseButtonRelease, pos, modifiers);
    }
};

using Area = HexLayout::Area;

class TestGui : public QObject
{
    Q_OBJECT

private slots:
    void cleanup()
    {
        for (const char *name : {"preferences.xml", "history.xml", "last.session", "export_patterns"})
            QFile::remove(Config::userPath(text(name)));
    }

    //
    // Layouts
    //

    void builtInLayouts()
    {
        const QStringList files = QDir(HexLayout::builtInDir()).entryList();
        QCOMPARE(int(files.size()), 4);
        for (const QString &file : files)
            QVERIFY(HexLayout::load(HexLayout::builtInDir() + QLatin1Char('/') + file).areas.size() >= 3);

        const HexLayout layout = HexLayout::load(HexLayout::defaultPath());
        QCOMPARE(int(layout.areas.size()), 5);
        QCOMPARE(layout.areas[0].normal[1][0].foreground, QColor(139, 0, 0)); // "dark red"
        QCOMPARE(layout.areas[2].type, Area::Hexadecimal);
        QVERIFY(layout.areas[2].uppercase);
        QCOMPARE(layout.areas[4].type, Area::Ascii);
    }

    void layoutParsing()
    {
        const HexLayout layout = layoutFrom(
            "<area type=\"decimal\"><bpr>12</bpr><grouping>3</grouping><display><font>Foo, Bar Bold 9</font>"
            "<oddrow><selectedcolumn><foreground>green</foreground><background>#123456</background>"
            "</selectedcolumn></oddrow></display></area><area type=\"unknown\"/><area type=\"offset\"><bytes>6</bytes></area>");
        QCOMPARE(int(layout.areas.size()), 2);
        const Area &a = layout.areas[0];
        QCOMPARE(a.fixedBytesPerRow, 12);
        QCOMPARE(a.grouping, 3);
        QCOMPARE(a.selection[1].foreground, QColor(0, 255, 0));
        QCOMPARE(a.selection[1].background, QColor(0x12, 0x34, 0x56));
        QVERIFY(!a.selection[0].background.isValid());
        QCOMPARE(a.font.families().mid(0, 2), (QStringList{text("Foo"), text("Bar")}));
        QVERIFY(a.font.bold());
        QCOMPARE(a.font.pointSizeF(), 9.0);
        QCOMPARE(layout.areas[1].offsetBytes, 6);

        QCOMPARE(HexLayout::parseColor(text("Dark Green")), QColor(0, 100, 0));
        QCOMPARE(HexLayout::parseColor(text("gray")), QColor(190, 190, 190));
        QCOMPARE(HexLayout::parseColor(text("gray50")).red(), 127);

        for (const char *bad : {"", "<area", "<area type=\"hexadecimal\"><bpr>0</bpr></area>"})
            QVERIFY_EXCEPTION_THROWN(layoutFrom(bad), Error);
        QVERIFY_EXCEPTION_THROWN(HexLayout::load(newFile("<other/>")), Error);

        QCOMPARE(HexLayout::findFile(QString()), HexLayout::defaultPath());
        QCOMPARE(HexLayout::findFile(text("/no/such/bless-binary-ascii.layout")),
                 HexLayout::builtInDir() + text("/bless-binary-ascii.layout"));
        QCOMPARE(HexLayout::findFile(text("/no/such/file.layout")), HexLayout::defaultPath());
    }

    void bytesPerRow()
    {
        View v(counting(256), "<area type=\"hexadecimal\"><grouping>4</grouping></area><area type=\"ascii\"/>");
        for (int width = 60; width < 1600; width += 37) {
            v.view.resize(width, 300);
            const int n = v.view.bytesPerRow();
            QCOMPARE(n % 4, 0);
            const QRect last = v.view.byteRect(1, n - 1);
            if (n > 4)
                QVERIFY(last.right() < v.view.viewport()->width());
            else if (last.right() >= v.view.viewport()->width())
                QVERIFY(v.view.horizontalScrollBar()->maximum() > 0);
        }

        // The original never returned from this.
        View small(counting(64), "<area type=\"hexadecimal\"><bpr>6</bpr><grouping>8</grouping></area>");
        QCOMPARE(small.view.bytesPerRow(), 6);
        View fixed(counting(64), "<area type=\"hexadecimal\"><bpr>10</bpr><grouping>4</grouping></area>");
        QCOMPARE(fixed.view.bytesPerRow(), 8);
    }

    //
    // Typing
    //

    void typeHexadecimal()
    {
        View v;
        v.type("4");
        QCOMPARE(v.contents(), QByteArray("\x40"));
        QCOMPARE(v.view.cursorOffset(), 0);
        QCOMPARE(v.view.cursorDigit(), 1);
        v.type("1g4 2eF");
        QCOMPARE(v.contents(), QByteArray("AB\xef"));
        QCOMPARE(v.view.cursorOffset(), 3);

        v.press(Qt::Key_Home);
        v.type("5"); // a new byte
        QCOMPARE(v.contents(), QByteArray("\x50" "AB\xef"));
        v.type("a");
        QCOMPARE(v.contents(), QByteArray("\x5a" "AB\xef"));

        v.press(Qt::Key_Insert);
        QVERIFY(v.view.isOverwriting());
        v.type("6");
        QCOMPARE(v.contents(), QByteArray("\x5a" "aB\xef"));
        v.view.undo();
        QCOMPARE(v.contents(), QByteArray("\x5a" "AB\xef"));
        QCOMPARE(v.view.cursorOffset(), 1);
        QCOMPARE(v.view.cursorDigit(), 0);
        v.view.redo();
        QCOMPARE(v.view.cursorDigit(), 1);
    }

    void typeOtherBases()
    {
        View v("\x01", "<area type=\"decimal\"/><area type=\"octal\"/><area type=\"binary\"/><area type=\"ascii\"/>");
        v.view.setOverwriting(true);
        v.type("3"); // 301 doesn't fit
        QCOMPARE(v.contents(), QByteArray("\x01"));
        QCOMPARE(v.view.cursorDigit(), 0);
        v.type("25");
        QCOMPARE(v.contents(), QByteArray("\xfb"));
        v.type("9"); // 259 doesn't either
        QCOMPARE(v.contents(), QByteArray("\xfb"));
        v.type("5");
        QCOMPARE(v.contents(), QByteArray("\xff"));

        v.press(Qt::Key_Tab);
        QCOMPARE(v.view.focusedBase(), 8);
        v.type("0178");
        QCOMPARE(v.contents(), QByteArray("\xff\x0f"));
        v.press(Qt::Key_Tab);
        v.view.setCursor(1);
        v.type("11111110");
        QCOMPARE(v.contents(), QByteArray("\xff\xfe"));
        v.press(Qt::Key_Tab);
        v.type("a ~");
        QCOMPARE(v.contents(), QByteArray("\xff\xfe" "a ~"));
        v.press(Qt::Key_Tab);
        QCOMPARE(v.view.focusedBase(), 10);
        v.press(Qt::Key_Backtab, Qt::ShiftModifier);
        QCOMPARE(v.view.focusedBase(), 0);
    }

    void typeOverSelection()
    {
        View v("0123456789");
        v.view.setFocusedArea(v.area(Area::Ascii));
        v.view.setSelection(Range(2, 5));
        v.type("x");
        QCOMPARE(v.contents(), QByteArray("01x6789"));
        QCOMPARE(v.view.cursorOffset(), 3); // the original stayed before the character
        v.type("y");
        QCOMPARE(v.contents(), QByteArray("01xy6789"));
        v.view.undo();
        v.view.undo(); // a single action
        QCOMPARE(v.contents(), QByteArray("0123456789"));
    }

    void deleting()
    {
        View v("abcdef");
        v.view.setCursor(2);
        v.press(Qt::Key_Backspace);
        QCOMPARE(v.contents(), QByteArray("acdef"));
        QCOMPARE(v.view.cursorOffset(), 1);
        v.view.deleteForward();
        QCOMPARE(v.contents(), QByteArray("adef"));
        QCOMPARE(v.view.cursorOffset(), 1);
        v.view.setSelection(Range(1, 2));
        v.press(Qt::Key_Backspace);
        QCOMPARE(v.contents(), QByteArray("af"));
        v.view.undo();
        v.view.undo();
        v.view.undo();
        QCOMPARE(v.contents(), QByteArray("abcdef"));
        QCOMPARE(v.view.cursorOffset(), 2);
        v.press(Qt::Key_End);
        v.view.deleteForward();
        v.press(Qt::Key_Home);
        v.press(Qt::Key_Backspace);
        QCOMPARE(v.contents(), QByteArray("abcdef"));
    }

    //
    // Moving and selecting
    //

    void keyboardMovement()
    {
        View v(counting(100));
        QCOMPARE(v.view.bytesPerRow(), 16);
        v.press(Qt::Key_Down);
        QCOMPARE(v.view.cursorOffset(), 16);
        v.press(Qt::Key_Right);
        QCOMPARE(v.view.cursorDigit(), 1);
        v.press(Qt::Key_Right);
        QCOMPARE(v.view.cursorOffset(), 17);
        v.press(Qt::Key_Left);
        QCOMPARE(v.view.cursorOffset(), 16);
        QCOMPARE(v.view.cursorDigit(), 1);
        v.press(Qt::Key_Up);
        v.press(Qt::Key_Up);
        QCOMPARE(v.view.cursorOffset(), 0);
        v.press(Qt::Key_End);
        QCOMPARE(v.view.cursorOffset(), 100);
        v.press(Qt::Key_Down);
        QCOMPARE(v.view.cursorOffset(), 100);
        v.press(Qt::Key_Home);
        QCOMPARE(v.view.cursorOffset(), 0);
    }

    void keyboardSelection()
    {
        View v(counting(100));
        const auto shift = Qt::ShiftModifier;
        v.view.setCursor(5);
        v.press(Qt::Key_Right, shift);
        QCOMPARE(v.view.selection(), Range(5, 5));
        v.press(Qt::Key_Down, shift);
        QCOMPARE(v.view.selection(), Range(5, 21));
        v.press(Qt::Key_Up, shift);
        v.press(Qt::Key_Left, shift);
        QVERIFY(v.view.selection().isEmpty());
        QCOMPARE(v.view.cursorOffset(), 5);
        v.press(Qt::Key_Left, shift);
        QCOMPARE(v.view.selection(), Range(4, 4));
        v.press(Qt::Key_Home, shift);
        QCOMPARE(v.view.selection(), Range(0, 4));
        v.press(Qt::Key_End, shift);
        QCOMPARE(v.view.selection(), Range(5, 99));
        v.press(Qt::Key_PageUp, shift);
        const qint64 page = qint64(v.view.visibleRows() - 1) * 16;
        QCOMPARE(v.view.selection(), page <= 95 ? Range(5, 99 - page) : Range(qMax<qint64>(0, 100 - page), 4));
        v.press(Qt::Key_Left);
        QVERIFY(v.view.selection().isEmpty());
        v.view.selectAll();
        QCOMPARE(v.view.selection(), Range(0, 99));
    }

    void mouseSelection()
    {
        View v(counting(100));
        const int hex = v.area(Area::Hexadecimal);
        const int ascii = v.area(Area::Ascii);
        const auto at = [&](int area, qint64 offset) { return v.view.byteRect(area, offset).center(); };

        v.click(at(hex, 20) + QPoint(2, 0));
        QCOMPARE(v.view.cursorOffset(), 20);
        QCOMPARE(v.view.cursorDigit(), 1);
        QVERIFY(v.view.selection().isEmpty());

        // Both the byte that was clicked and the last one are selected.
        v.mouse(QEvent::MouseButtonPress, at(hex, 20));
        v.mouse(QEvent::MouseMove, at(hex, 23));
        QCOMPARE(v.view.selection(), Range(20, 23));
        QCOMPARE(v.view.cursorOffset(), 24);
        v.mouse(QEvent::MouseMove, at(hex, 18));
        QCOMPARE(v.view.selection(), Range(18, 20));
        v.mouse(QEvent::MouseButtonRelease, at(hex, 18));
        // ...also when going on with the keyboard
        v.press(Qt::Key_Left, Qt::ShiftModifier);
        QCOMPARE(v.view.selection(), Range(17, 20));

        v.click(at(ascii, 40));
        QCOMPARE(v.view.focusedArea(), ascii);
        v.click(at(ascii, 45), Qt::ShiftModifier);
        QCOMPARE(v.view.selection(), Range(40, 45));

        // From one gap to another
        const QPoint gap(v.view.byteRect(hex, 3).right() + 4, v.view.byteRect(hex, 3).center().y());
        const QPoint gap2(v.view.byteRect(hex, 5).right() + 4, gap.y());
        v.mouse(QEvent::MouseButtonPress, gap);
        QCOMPARE(v.view.cursorOffset(), 4);
        v.mouse(QEvent::MouseMove, gap2);
        QCOMPARE(v.view.selection(), Range(4, 5));
        v.mouse(QEvent::MouseButtonRelease, gap2);

        // Beyond the end
        v.mouse(QEvent::MouseButtonPress, at(hex, 95));
        v.mouse(QEvent::MouseMove, v.view.viewport()->rect().bottomRight() - QPoint(400, 5));
        QCOMPARE(v.view.selection(), Range(95, 99));
        v.mouse(QEvent::MouseButtonRelease, QPoint(5, 5));
        v.click(v.view.byteRect(hex, 99).center() + QPoint(100, 0));
        QCOMPARE(v.view.cursorOffset(), 100);
    }

    void dragScrolls()
    {
        View v(QByteArray(100000, 'x'));
        const int hex = v.area(Area::Hexadecimal);
        v.mouse(QEvent::MouseButtonPress, v.view.byteRect(hex, 0).center());
        v.mouse(QEvent::MouseMove, QPoint(200, v.view.viewport()->height() + 30));
        const qint64 top = v.view.topOffset();
        QVERIFY(top > 0);
        QTRY_VERIFY(v.view.topOffset() > top + 32); // without moving the mouse
        v.mouse(QEvent::MouseButtonRelease, QPoint(200, v.view.viewport()->height() + 30));
        const qint64 end = v.view.topOffset();
        QTest::qWait(150);
        QCOMPARE(v.view.topOffset(), end);
        QCOMPARE(v.view.selection().start, 0);
    }

    void scrolling()
    {
        View v(QByteArray(16 * 1000, 'x'));
        HexView &view = v.view;
        const int rows = view.visibleRows();
        QVERIFY(view.verticalScrollBar()->isVisible());
        QCOMPARE(view.verticalScrollBar()->maximum(), 1001 - rows); // including the row after the last byte
        v.press(Qt::Key_End);
        QCOMPARE(view.topOffset(), 16 * (1001 - rows));
        v.press(Qt::Key_Home);
        QCOMPARE(view.topOffset(), 0);
        v.press(Qt::Key_PageDown);
        QCOMPARE(view.cursorOffset(), 16 * (rows - 1));
        QCOMPARE(view.topOffset(), 16 * (rows - 1));
        view.verticalScrollBar()->setValue(500);
        QCOMPARE(view.topOffset(), 8000);
        view.showOffset(8000 + 16 * rows);
        QCOMPARE(view.topOffset(), 8016);
        view.showOffset(8020);
        QCOMPARE(view.topOffset(), 8016);
        view.showOffset(0);
        QCOMPARE(view.topOffset(), 0);

        // Everything fits, so there is nothing to scroll.
        View small("abc");
        QVERIFY(!small.view.verticalScrollBar()->isVisible());
    }

    void hugeFile()
    {
        const QString path = s_dir->filePath(text("huge"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        const qint64 size = 200LL * 1024 * 1024 * 1024 + 5;
        if (!f.resize(size))
            QSKIP("Cannot create a huge file");
        f.close();
        {
            ByteBuffer buffer(path);
            HexView view(&buffer);
            view.setHexLayout(layoutFrom("<area type=\"offset\"/><area type=\"hexadecimal\"><bpr>16</bpr></area>"));
            view.resize(700, 400);
            view.show();
            QTest::keyClick(&view, Qt::Key_End);
            QCOMPARE(view.cursorOffset(), size);
            QVERIFY(view.byteRect(1, size).bottom() <= view.viewport()->height());
            QCOMPARE(view.verticalScrollBar()->value(), view.verticalScrollBar()->maximum());
            // The offsets have grown a byte.
            QCOMPARE(view.byteRect(1, view.topOffset()).left() / (view.byteRect(1, 0).width() / 2), 10);
            view.verticalScrollBar()->setValue(view.verticalScrollBar()->maximum() / 2);
            QVERIFY(qAbs(view.topOffset() - size / 2) < 1024 * 1024);
            view.grab();
        }
        QFile::remove(path);
    }

    //
    // Clipboard
    //

    void copyAndPaste()
    {
        View v("0123\xff");
        v.view.setSelection(Range(3, 4));
        v.view.copy();
        QCOMPARE(QApplication::clipboard()->text(), text("33 FF"));
        v.press(Qt::Key_Home);
        v.view.paste();
        QCOMPARE(v.contents(), QByteArray("3\xff" "0123\xff"));
        QCOMPARE(v.view.cursorOffset(), 2);
        v.view.setOverwriting(true);
        v.view.paste();
        QCOMPARE(v.contents(), QByteArray("3\xff" "3\xff" "23\xff"));
        v.view.setCursor(6);
        v.view.paste(); // partly beyond the end
        QCOMPARE(v.contents(), QByteArray("3\xff" "3\xff" "233\xff"));
        v.view.undo();
        QCOMPARE(v.contents(), QByteArray("3\xff" "3\xff" "23\xff"));

        v.view.setOverwriting(false);
        v.view.setSelection(Range(0, 5));
        v.view.cut();
        QCOMPARE(v.contents(), QByteArray("\xff"));
        v.view.setSelection(Range(0, 0));
        v.view.paste();
        QCOMPARE(v.contents(), QByteArray("3\xff" "3\xff" "23"));

        // Text from other programs is taken for numbers, if it can be.
        v.view.selectAll();
        QApplication::clipboard()->setText(text("41 42\n43"));
        v.view.paste();
        QCOMPARE(v.contents(), QByteArray("ABC"));
        QApplication::clipboard()->setText(text("héllo"));
        v.view.selectAll();
        v.view.paste();
        QCOMPARE(v.contents(), QByteArray("h\xc3\xa9llo"));
        v.view.setFocusedArea(v.area(Area::Ascii));
        QApplication::clipboard()->setText(text("41"));
        v.view.selectAll();
        v.view.paste();
        QCOMPARE(v.contents(), QByteArray("41"));
    }

    void painting()
    {
        View v(counting(64) + counting(64));
        v.view.setHighlightMatches(true);
        const int hex = v.area(Area::Hexadecimal);
        const QColor highlight = v.view.palette().color(QPalette::Active, QPalette::Highlight);
        v.view.setSelection(Range(4, 6));
        const QImage image = v.view.viewport()->grab().toImage();
        const qreal ratio = image.devicePixelRatio();
        const auto corner = [&](qint64 offset) { return image.pixelColor((QPointF(v.view.byteRect(hex, offset).topLeft()) * ratio).toPoint()); };
        const auto gapAfter = [&](qint64 offset) {
            return image.pixelColor((QPointF(v.view.byteRect(hex, offset).topRight() + QPoint(3, 0)) * ratio).toPoint());
        };
        QCOMPARE(corner(4), highlight);
        QCOMPARE(corner(3), QColor(Qt::white));
        QCOMPARE(gapAfter(4), highlight);
        QVERIFY(gapAfter(6) != highlight);
        const QColor match = corner(68); // the same bytes appear again
        QVERIFY(match != highlight && match != QColor(Qt::white));
        QCOMPARE(corner(70), match);
        QCOMPARE(gapAfter(69), match);
        QVERIFY(corner(71) != match);
    }

    //
    // The main window
    //

private:
    static QAction *action(MainWindow &w, const char *menu, const char *item)
    {
        const auto plain = [](QString s) { return s.remove(QLatin1Char('&')); };
        const auto find = [&](const QList<QAction *> &actions, const char *name) -> QAction * {
            for (QAction *a : actions)
                if (plain(a->text()) == text(name))
                    return a;
            qFatal("There is no action called %s", name);
            return nullptr;
        };
        return find(find(w.menuBar()->actions(), menu)->menu()->actions(), item);
    }

    template<typename T>
    static T *child(MainWindow &w, const char *name)
    {
        T *widget = w.findChild<T *>(text(name));
        if (!widget)
            qFatal("There is no widget called %s", name);
        return widget;
    }

    static HexView *view(MainWindow &w) { return w.currentDocument()->hexView(); }
    static QByteArray contents(MainWindow &w)
    {
        const ByteBuffer *b = w.currentDocument()->buffer();
        return b->read(0, b->size());
    }

    /// The text of the message box that is open, which gets closed.
    static QString message(MainWindow &w)
    {
        QMessageBox *box = nullptr;
        const QList<QMessageBox *> boxes = w.findChildren<QMessageBox *>();
        for (QMessageBox *b : boxes)
            if (b->isVisible())
                box = b;
        if (!box)
            return QString();
        const QString s = box->text() + QLatin1Char('|') + box->informativeText();
        delete box;
        return s;
    }

    /// Press a button of the next modal message box.
    static void answer(const char *button)
    {
        auto *timer = new QTimer(qApp);
        QObject::connect(timer, &QTimer::timeout, timer, [=] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box)
                return;
            timer->deleteLater();
            timer->stop();
            const auto buttons = box->buttons();
            for (QAbstractButton *b : buttons)
                if (b->text().remove(QLatin1Char('&')) == text(button))
                    return b->click();
            qFatal("There is no button called %s", button);
        });
        timer->start(10);
    }

    static bool isIdle(MainWindow &w) { return !w.currentDocument()->buffer()->isBusy(); }

private slots:
    void openAndSave()
    {
        MainWindow w;
        w.show();
        w.start({});
        QCOMPARE(int(w.documents().size()), 1);
        QVERIFY(w.windowTitle().startsWith(text("Untitled")));

        const QString a = newFile("first"), b = newFile("second");
        w.openFiles({a, b});
        QCOMPARE(int(w.documents().size()), 2); // the empty document is gone
        QCOMPARE(w.windowTitle(), b + text(" - Bless"));
        w.openFiles({a});
        QCOMPARE(int(w.documents().size()), 2);
        QCOMPARE(w.windowTitle(), a + text(" - Bless"));

        QVERIFY(view(w)->hasFocus() || !w.isActiveWindow());
        QTest::keyClicks(view(w), text("41"));
        QCOMPARE(w.windowTitle(), a + text(" * - Bless"));
        auto *tabs = w.findChild<QTabWidget *>();
        QVERIFY(tabs->tabText(tabs->currentIndex()).endsWith(QLatin1Char('*')));
        QVERIFY(action(w, "File", "Revert")->isEnabled());
        action(w, "File", "Save")->trigger();
        QTRY_VERIFY(isIdle(w));
        QCOMPARE(readFile(a), QByteArray("Afirst"));
        QCOMPARE(w.windowTitle(), a + text(" - Bless"));
        QVERIFY(w.statusBar()->currentMessage().contains(text("has been saved")));

        QTest::keyClicks(view(w), text("42"));
        answer("Revert");
        action(w, "File", "Revert")->trigger();
        QCOMPARE(contents(w), QByteArray("Afirst"));

        w.openFiles({text("/no/such/file")});
        QVERIFY(message(w).contains(text("/no/such/file")));
        QCOMPARE(int(w.documents().size()), 2);
        QCOMPARE(action(w, "File", QFileInfo(b).fileName().prepend(text("2. ")).toUtf8().constData())->data().toString(), b);
    }

    void closing()
    {
        MainWindow w;
        w.show();
        const QString path = newFile("abc");
        w.start({path});
        QTest::keyClicks(view(w), text("41"));

        answer("Cancel");
        action(w, "File", "Close")->trigger();
        QCOMPARE(int(w.documents().size()), 1);
        answer("Save");
        action(w, "File", "Close")->trigger();
        QCOMPARE(int(w.documents().size()), 0);
        QCOMPARE(readFile(path), QByteArray("Aabc"));
        QVERIFY(!action(w, "File", "Close")->isEnabled());
        QVERIFY(!action(w, "Search", "Find")->isEnabled());
        QCOMPARE(w.windowTitle(), text("Bless"));

        w.openFiles({path});
        QTest::keyClicks(view(w), text("41"));
        answer("Cancel");
        QVERIFY(!w.close());
        answer("Close without Saving");
        QVERIFY(w.close());
        QCOMPARE(readFile(path), QByteArray("Aabc"));
    }

    void failedSaveKeepsChanges()
    {
        const QString dir = s_dir->filePath(text("locked"));
        QVERIFY(QDir().mkpath(dir));
        const QString path = newFile("abc", "locked/file");
        QFile::setPermissions(path, QFile::ReadOwner);
        QFile::setPermissions(dir, QFile::ReadOwner | QFile::ExeOwner);
        if (QFileInfo(path).isWritable())
            QSKIP("This user may write anywhere");
        MainWindow w;
        w.show();
        w.start({path});
        QTest::keyClicks(view(w), text("41"));
        answer("Save");
        const bool closed = w.close();
        QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QVERIFY(!closed);
        QVERIFY(message(w).contains(text("Error saving file")));
        QCOMPARE(readFile(path), QByteArray("abc"));
        QCOMPARE(contents(w), QByteArray("Aabc"));
        QVERIFY(w.currentDocument()->buffer()->hasChanged());
        QVERIFY(action(w, "File", "Save")->isEnabled());
    }

    void quittingWithSeveralChanges()
    {
        const QString a = newFile("a"), b = newFile("b"), c = newFile("c");
        MainWindow w;
        w.show();
        w.start({a, b, c});
        for (int i = 0; i < 2; ++i) {
            w.findChild<QTabWidget *>()->setCurrentIndex(i);
            QTest::keyClicks(view(w), text("41"));
        }
        const auto press = [&](QDialogButtonBox::StandardButton button, bool uncheckFirst) {
            QTimer::singleShot(100, &w, [=] {
                QWidget *dialog = QApplication::activeModalWidget();
                auto *list = dialog->findChild<QListWidget *>();
                QCOMPARE(list->count(), 2);
                if (uncheckFirst)
                    list->item(0)->setCheckState(Qt::Unchecked);
                dialog->findChild<QDialogButtonBox *>()->button(button)->click();
            });
        };
        press(QDialogButtonBox::Cancel, false);
        QVERIFY(!w.close());
        QCOMPARE(readFile(b), QByteArray("b"));
        press(QDialogButtonBox::Save, true);
        QVERIFY(w.close());
        QCOMPARE(readFile(a), QByteArray("a"));
        QCOMPARE(readFile(b), QByteArray("Ab"));
        QCOMPARE(readFile(c), QByteArray("c"));
    }

    void busyDocument()
    {
        MainWindow w;
        w.show();
        w.start({newFile("abc")});
        w.currentDocument()->buffer()->setBusy(true);
        for (const char *name : {"Save", "Save As...", "Revert", "Close"})
            QVERIFY(!action(w, "File", name)->isEnabled());
        QTest::keyClicks(view(w), text("41"));
        view(w)->paste();
        view(w)->deleteForward();
        QCOMPARE(contents(w), QByteArray("abc"));
        emit w.findChild<QTabWidget *>()->tabCloseRequested(0);
        QCOMPARE(int(w.documents().size()), 1);
        w.currentDocument()->buffer()->setBusy(false);
        QVERIFY(action(w, "File", "Close")->isEnabled());
    }

    void changedOnDisk()
    {
        MainWindow w;
        w.show();
        const QString path = newFile("abc");
        w.start({path});
        auto *bar = w.currentDocument()->findChild<QWidget *>(text("diskBar"));
        QVERIFY(!bar->isVisible());
        newFile("somebody else", QFileInfo(path).fileName().toUtf8().constData());
        QTRY_VERIFY(bar->isVisible());
        QVERIFY(!action(w, "File", "Save")->isEnabled());
        const auto buttons = bar->findChildren<QPushButton *>();
        for (QPushButton *button : buttons)
            if (button->text() == text("Reload"))
                button->click();
        QCOMPARE(contents(w), QByteArray("somebody else"));
        QVERIFY(!bar->isVisible());
        QVERIFY(action(w, "File", "Save")->isEnabled());
    }

    void findAndReplace()
    {
        MainWindow w;
        w.show();
        w.start({newFile("one two one two one")});
        action(w, "Search", "Find")->trigger();
        auto *bar = w.findChild<FindReplaceBar *>();
        QVERIFY(bar->isVisible());
        bar->searchPattern()->setBytes("one", 0);

        const auto find = [&](const char *name) {
            action(w, "Search", name)->trigger();
            while (!isIdle(w))
                QTest::qWait(1);
            return view(w)->selection();
        };
        QCOMPARE(find("Find Next"), Range(0, 2));
        QCOMPARE(find("Find Next"), Range(8, 10));
        QCOMPARE(find("Find Next"), Range(16, 18));
        QCOMPARE(message(w), QString());
        QCOMPARE(find("Find Next"), Range(16, 18));
        QVERIFY(message(w).endsWith(text("End of file reached.")));
        QCOMPARE(find("Find Previous"), Range(8, 10));
        QCOMPARE(view(w)->cursorOffset(), 11);

        bar->replacement()->setBytes("1", 0);
        emit bar->replaceRequested();
        QTRY_VERIFY(isIdle(w));
        QCOMPARE(contents(w), QByteArray("one two 1 two one"));
        QCOMPARE(view(w)->selection(), Range(14, 16));
        emit bar->replaceAllRequested();
        QTRY_VERIFY(isIdle(w));
        QCOMPARE(contents(w), QByteArray("1 two 1 two 1"));
        QCOMPARE(view(w)->cursorOffset(), 13);
        view(w)->undo();
        QCOMPARE(contents(w), QByteArray("one two 1 two one"));
        emit bar->replaceAllRequested();
        QTRY_VERIFY(isIdle(w));
        emit bar->replaceAllRequested();
        QTRY_VERIFY(isIdle(w));
        QVERIFY(message(w).contains(text("not found")));

        bar->searchPattern()->baseCombo()->setCurrentIndex(0);
        bar->searchPattern()->edit()->setText(text("xyz"));
        action(w, "Search", "Find Next")->trigger();
        QVERIFY(message(w).startsWith(text("Invalid Search Pattern")));
        bar->searchPattern()->edit()->setText(text("   "));
        action(w, "Search", "Find Next")->trigger();
        QVERIFY(message(w).contains(text("whitespace")));

        // The selection becomes the pattern.
        view(w)->setSelection(Range(0, 1));
        action(w, "Search", "Replace")->trigger();
        QCOMPARE(bar->searchPattern()->edit()->text(), text("31 20"));
        QTest::keyClick(bar->searchPattern()->edit(), Qt::Key_Escape);
        QVERIFY(!bar->isVisible());
    }

    void gotoAndSelectRange()
    {
        MainWindow w;
        w.show();
        w.start({newFile(counting(200))});
        action(w, "Search", "Goto Offset")->trigger();
        auto *offset = child<QLineEdit>(w, "gotoOffset");
        const auto go = [&](const char *s) {
            offset->setText(text(s));
            QTest::keyClick(offset, Qt::Key_Return);
            return view(w)->cursorOffset();
        };
        QCOMPARE(go("0x10"), 16);
        QCOMPARE(go("010"), 8);
        QCOMPARE(go("200"), 200);
        QCOMPARE(go("201"), 200);
        QVERIFY(message(w).startsWith(text("Invalid Offset")));
        QCOMPARE(go("abc"), 200);
        QVERIFY(message(w).startsWith(text("Error in Offset Format")));

        action(w, "Edit", "Select Range")->trigger();
        QVERIFY(!offset->isVisible());
        auto *from = child<QLineEdit>(w, "selectFrom");
        auto *to = child<QLineEdit>(w, "selectTo");
        QCOMPARE(from->text(), text("200"));
        const auto select = [&](const char *a, const char *b) {
            from->setText(text(a));
            to->setText(text(b));
            QTest::keyClick(to, Qt::Key_Return);
            return view(w)->selection();
        };
        QCOMPARE(select("0x10", "20"), Range(16, 20));
        QCOMPARE(select("20", "16"), Range(16, 20));
        QCOMPARE(select("10", "+5"), Range(10, 14));
        QCOMPARE(select("10", "-5"), Range(6, 10));
        QCOMPARE(select("10", "200"), Range(6, 10));
        QVERIFY(message(w).startsWith(text("Invalid Range")));
        QCOMPARE(select("3", "-5"), Range(6, 10));
        QVERIFY(message(w).startsWith(text("Invalid Range")));
        QCOMPARE(select("3", "+x"), Range(6, 10));
        QVERIFY(message(w).startsWith(text("Error in To Offset Format")));

        action(w, "Edit", "Copy Offset(s)")->trigger();
        QCOMPARE(QApplication::clipboard()->text(), text("6,10"));
    }

    void bitwise()
    {
        MainWindow w;
        w.show();
        w.start({newFile("\x01\x02\x03\x04\x05")});
        action(w, "Tools", "Bitwise Operations")->trigger();
        auto *bar = w.findChild<BitwiseBar *>();
        auto *operation = child<QComboBox>(w, "operation");
        QVERIFY(!bar->isReady());
        const auto perform = [&](int type, const QByteArray &operand) {
            operation->setCurrentIndex(type);
            bar->operand()->setBytes(operand, 16);
            emit bar->requested();
            while (!isIdle(w))
                QTest::qWait(1);
            return contents(w);
        };
        QCOMPARE(perform(BitwiseBar::Xor, "\xf0\x0f"), QByteArray("\xf1\x0d\x03\x04\x05"));
        view(w)->undo();
        view(w)->selectAll();
        QCOMPARE(perform(BitwiseBar::Or, "\x10\x20"), QByteArray("\x11\x22\x13\x24\x15"));
        QCOMPARE(view(w)->selection(), Range(0, 4));
        view(w)->undo();
        view(w)->setSelection(Range(1, 2));
        QCOMPARE(perform(BitwiseBar::And, "\x02"), QByteArray("\x01\x02\x02\x04\x05"));
        view(w)->setCursor(4);
        QCOMPARE(perform(BitwiseBar::Not, ""), QByteArray("\x01\x02\x02\x04\xfa"));
        view(w)->setCursor(4);
        QCOMPARE(perform(BitwiseBar::Xor, "\xff\xff\xff"), QByteArray("\x01\x02\x02\x04\x05"));
        QVERIFY(bar->findChild<QLabel *>()->text().startsWith(text("(0x4,0x4)")));
    }

    void conversionTable()
    {
        MainWindow w;
        w.show();
        w.start({newFile(QByteArray("\xc0\x49\x0f\xdb\x00\x00\x00\x01\x41", 9))});
        const auto field = [&](const char *name) { return child<QLineEdit>(w, name)->text(); };
        QCOMPARE(field("signed8"), text("-64"));
        QCOMPARE(field("unsigned8"), text("192"));
        QCOMPARE(field("signed16"), text("-16311"));
        QCOMPARE(field("unsigned16"), text("49225"));
        QCOMPARE(field("signed32"), text("-1068953637"));
        QCOMPARE(field("unsigned32"), text("3226013659"));
        QCOMPARE(field("signed64"), text("-4591120911855255551"));
        QCOMPARE(field("unsigned64"), text("13855623161854296065"));
        QCOMPARE(field("float32"), text("-3.141593"));
        QCOMPARE(field("hexadecimal"), text("C0 49 0F DB"));
        QCOMPARE(field("ascii"), text(".I.."));

        const auto boxes = w.findChildren<QCheckBox *>();
        for (QCheckBox *box : boxes)
            box->click();
        QCOMPARE(field("unsigned16"), text("0x49c0"));
        QCOMPARE(field("unsigned64"), text("0x1000000db0f49c0"));
        QCOMPARE(field("signed32"), text("-619755072"));
        view(w)->setCursor(8);
        QCOMPARE(field("unsigned8"), text("0x41"));
        QCOMPARE(field("signed16"), text("---"));
        QCOMPARE(field("binary"), text("01000001"));
        view(w)->setCursor(9);
        QCOMPARE(field("signed8"), text("---"));
        QCOMPARE(field("ascii"), text("---"));

        action(w, "Tools", "Conversion Table")->trigger();
        QVERIFY(!child<QLineEdit>(w, "signed8")->isVisible());
        const Preferences saved(text(":/default-preferences.xml"), Config::userPath(text("preferences.xml")));
        QVERIFY(!saved.isTrue(text("Tools.ConversionTable.Show")));
        QVERIFY(saved.isTrue(text("Tools.ConversionTable.LEDecoding")));
    }

    void statusBar()
    {
        MainWindow w;
        w.show();
        w.start({newFile(counting(32))});
        auto *offset = child<QLabel>(w, "offsetLabel");
        auto *selection = child<QLabel>(w, "selectionLabel");
        auto *mode = child<QLabel>(w, "modeLabel");
        QCOMPARE(offset->text(), text("Offset: 0x0 / 0x1f"));
        QCOMPARE(selection->text(), text("Selection: None"));
        QCOMPARE(mode->text(), text("INS"));
        view(w)->setSelection(Range(10, 19));
        QCOMPARE(selection->text(), text("Selection: 0xa to 0x13 (0xa bytes)"));
        QTest::mouseClick(offset, Qt::LeftButton);
        QCOMPARE(offset->text(), text("Offset: 024 / 037"));
        QTest::mouseClick(selection, Qt::LeftButton);
        QCOMPARE(selection->text(), text("Selection: 10 to 19 (10 bytes)"));
        QTest::mouseClick(mode, Qt::LeftButton);
        QCOMPARE(mode->text(), text("OVR"));
        QVERIFY(view(w)->isOverwriting());
    }

    void editingTextFields()
    {
        MainWindow w;
        w.show();
        w.start({newFile("abc")});
        action(w, "Search", "Goto Offset")->trigger();
        auto *offset = child<QLineEdit>(w, "gotoOffset");
        offset->setText(text("123"));
        offset->setFocus();
        action(w, "Edit", "Select All")->trigger();
        action(w, "Edit", "Paste")->trigger();
        QCOMPARE(contents(w), QByteArray("abc")); // the paste went into the field
        QVERIFY(view(w)->selection().isEmpty());
    }

    void session()
    {
        const QString a = newFile(counting(250) + counting(250) + counting(250));
        const QString b = newFile("abc");
        {
            MainWindow w;
            w.show();
            w.start({a, b});
            w.resize(900, 650);
            w.findChild<QTabWidget *>()->setCurrentIndex(0);
            view(w)->setHexLayout(HexLayout::load(HexLayout::builtInDir() + text("/bless-binary-ascii.layout")));
            view(w)->setCursor(600, 3);
            view(w)->showOffset(600);
            QVERIFY(w.close());
        }
        Session session;
        QVERIFY(session.load(Config::userPath(text("last.session"))));
        QCOMPARE(int(session.files.size()), 2);
        {
            QFile::remove(b);
            MainWindow w;
            w.show();
            w.start({});
            QVERIFY(message(w).contains(b)); // it is missing
            QCOMPARE(int(w.documents().size()), 1);
            QCOMPARE(w.size(), QSize(900, 650));
            QCOMPARE(w.currentDocument()->buffer()->fileName(), a);
            QCOMPARE(view(w)->cursorOffset(), 600);
            QCOMPARE(view(w)->cursorDigit(), 3);
            QCOMPARE(view(w)->topOffset(), session.files[0].offset);
            QVERIFY(view(w)->hexLayout().path.endsWith(text("bless-binary-ascii.layout")));
            QCOMPARE(w.findChild<QMenuBar *>()->actions().size(), 6);
        }
    }

    void preferencesOfTheOriginal()
    {
        // The layout is one of an installation that no longer exists.
        QDir().mkpath(Config::userDir());
        QFile f(Config::userPath(text("preferences.xml")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("<?xml version=\"1.0\"?>\n<preferences>\n\t"
                "<pref name=\"Default.Layout.File\">/gone/share/bless/bless-binary-ascii.layout</pref>\n\t"
                "<pref name=\"Default.EditMode\">Overwrite</pref>\n\t"
                "<pref name=\"View.Toolbar.Show\">False</pref>\n</preferences>");
        f.close();
        MainWindow w;
        w.show();
        w.start({});
        QVERIFY(view(w)->hexLayout().path.endsWith(text("bless-binary-ascii.layout")));
        QVERIFY(view(w)->isOverwriting());
        QVERIFY(!w.findChild<QToolBar *>()->isVisible());
        QCOMPARE(message(w), QString());
    }

    void exporting()
    {
        MainWindow w;
        w.show();
        w.start({newFile("\x01\x02\x03")});
        action(w, "File", "Export...")->trigger();
        auto *dialog = w.findChild<ExportDialog *>();
        QVERIFY(dialog && dialog->isVisible());
        const QString path = s_dir->filePath(text("exported.txt"));
        dialog->findChild<QLineEdit *>(text("exportFile"))->setText(path);
        auto *pattern = dialog->findChild<QComboBox *>(text("exportPattern"));
        QPushButton *exportButton = nullptr, *saveButton = nullptr;
        const auto buttons = dialog->findChildren<QPushButton *>();
        for (QPushButton *b : buttons) {
            if (b->text() == text("Export"))
                exportButton = b;
            if (b->text() == text("Save"))
                saveButton = b;
        }
        pattern->setEditText(text("%E"));
        exportButton->click();
        QTRY_VERIFY(!dialog->isRunning());
        QVERIFY(message(w).startsWith(text("Export Pattern Error")));
        QVERIFY(!QFile::exists(path));
        pattern->setEditText(text("%E\"1\"p\"0x\"%,"));
        saveButton->click();
        exportButton->click();
        QTRY_VERIFY(!dialog->isVisible());
        QCOMPARE(readFile(path), QByteArray("0x01,0x02,0x03,"));
        QCOMPARE(readFile(Config::userPath(text("export_patterns"))), QByteArray("%E\"1\"p\"0x\"%,\n"));
    }
};

int main(int argc, char **argv)
{
    // Never touch the configuration of the person who runs the tests.
    QTemporaryDir dir;
    s_dir = &dir;
    qputenv("XDG_CONFIG_HOME", QFile::encodeName(dir.filePath(text("config"))));
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
#ifndef Q_OS_LINUX
    qputenv("BLESS_CONFIG_DIR", QFile::encodeName(dir.filePath(text("config/bless"))));
#endif
    TestGui test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_gui.moc"
