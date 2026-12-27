// SPDX-License-Identifier: GPL-2.0-or-later
#include <CalcBridge.hpp>
#include <CalcEngine.hpp>
#include <EditorBridge.hpp>
#include <FileChooserBridge.hpp>
#include <PhotosBridge.hpp>

#include <QApplication>
#include <QClipboard>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMetaMethod>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QtTest>
#include <clocale>
#include <cmath>
#include <sys/stat.h>

using tinexus::calc::CalcBridge;
using tinexus::calc::CalcEngine;
using tinexus::chooser::FileChooserBridge;
using tinexus::editor::EditorBridge;
using tinexus::photos::PhotosBridge;

class TestAppsAndChooser : public QObject {
    Q_OBJECT

private slots:
    // ── Calculator Engine & Bridge ──────────────────────────────────────
    void calc_percent_semantics() {
        auto r1 = CalcEngine::evaluate("100+10%", true);
        QVERIFY(r1.ok);
        QCOMPARE(QString::fromStdString(r1.formatted), QStringLiteral("110"));

        auto r2 = CalcEngine::evaluate("100-10%", true);
        QVERIFY(r2.ok);
        QCOMPARE(QString::fromStdString(r2.formatted), QStringLiteral("90"));

        auto r3 = CalcEngine::evaluate("200*10%", true);
        QVERIFY(r3.ok);
        QCOMPARE(QString::fromStdString(r3.formatted), QStringLiteral("20"));

        auto r4 = CalcEngine::evaluate("50%", true);
        QVERIFY(r4.ok);
        QCOMPARE(QString::fromStdString(r4.formatted), QStringLiteral("0.5"));

        auto r5 = CalcEngine::evaluate("10%3", true);
        QVERIFY(!r5.ok);
    }

    void calc_rejects_malformed_numbers_and_parens() {
        QVERIFY(!CalcEngine::evaluate("1.2.3", true).ok);
        QVERIFY(!CalcEngine::evaluate("1.2.3+4", true).ok);
        QVERIFY(!CalcEngine::evaluate("((2+3)", true).ok);
        QVERIFY(!CalcEngine::evaluate("2+3))", true).ok);
        QVERIFY(!CalcEngine::evaluate("1e2.5", true).ok);
        QVERIFY(!CalcEngine::evaluate("tan(pi/2)", false).ok);

        auto m1 = CalcEngine::evaluate("mod(10,3)", true);
        QVERIFY(m1.ok);
        QCOMPARE(QString::fromStdString(m1.formatted), QStringLiteral("1"));

        auto m2 = CalcEngine::evaluate("10 mod 3", true);
        QVERIFY(m2.ok);
        QCOMPARE(QString::fromStdString(m2.formatted), QStringLiteral("1"));
    }

    void calc_tiny_numbers_and_locale() {
        auto tiny = CalcEngine::evaluate("1e-20", true);
        QVERIFY(tiny.ok);
        QVERIFY(std::abs(tiny.value - 1e-20) < 1e-30);
        QVERIFY(tiny.formatted != "0");

        auto hbar = CalcEngine::evaluate("6.626e-34", true);
        QVERIFY(hbar.ok);
        QVERIFY(hbar.formatted != "0");

        const char* prev = std::setlocale(LC_NUMERIC, nullptr);
        const QByteArray saved = prev ? QByteArray(prev) : QByteArray("C");
        if (std::setlocale(LC_NUMERIC, "de_DE.UTF-8") || std::setlocale(LC_NUMERIC, "fr_FR.UTF-8")) {
            auto loc = CalcEngine::evaluate("1.5+2.25", true);
            QVERIFY2(loc.ok, loc.error.c_str());
            QCOMPARE(QString::fromStdString(loc.formatted), QStringLiteral("3.75"));
        }
        std::setlocale(LC_NUMERIC, saved.constData());
    }

    void calc_bridge_interactions() {
        CalcBridge b;
        b.appendToken(QStringLiteral("5"));
        b.appendToken(QStringLiteral("inv("));
        b.evaluate();
        QCOMPARE(b.result(), QStringLiteral("0.2"));

        // Duplicate '=' must not duplicate history entry
        const qsizetype hCount = b.history().size();
        b.evaluate();
        QCOMPARE(b.history().size(), hCount);

        // toggleSign post-'=' negates result, never "-0"
        b.toggleSign();
        QCOMPARE(b.result(), QStringLiteral("-0.2"));
        b.clearAll();
        b.toggleSign();
        QCOMPARE(b.result(), QStringLiteral("0"));

        // Operator replacement collapses 5*-+ -> 5+
        b.appendToken(QStringLiteral("5"));
        b.appendToken(QStringLiteral("*"));
        b.appendToken(QStringLiteral("-"));
        b.appendToken(QStringLiteral("+"));
        QCOMPARE(b.expression(), QStringLiteral("5+"));

        // CE clears only trailing number segment
        b.appendToken(QStringLiteral("123"));
        b.clearEntry();
        QCOMPARE(b.expression(), QStringLiteral("5+"));

        // Memory keys
        b.clearAll();
        b.appendToken(QStringLiteral("40"));
        b.memoryStore();
        QVERIFY(b.hasMemory());
        b.clearAll();
        b.appendToken(QStringLiteral("2"));
        b.memoryAdd();
        b.clearAll();
        b.memoryRecall();
        QCOMPARE(b.result(), QStringLiteral("42"));
        b.memoryClear();
        QVERIFY(!b.hasMemory());

        // Leading postfix tokens rejected
        b.clearAll();
        b.appendToken(QStringLiteral(")"));
        b.appendToken(QStringLiteral("%"));
        b.appendToken(QStringLiteral("!"));
        QVERIFY(b.expression().isEmpty());

        QVERIFY(!b.whatsNewEntries().isEmpty());
    }

    // ── Editor Data Safety & Basics ─────────────────────────────────────
    void editor_crlf_and_find_offsets() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString p = tmp.filePath(QStringLiteral("win.txt"));
        {
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("line1\r\nline2\r\nTARGET\r\n");
        }

        EditorBridge ed;
        QVERIFY(ed.openFile(p));
        QCOMPARE(ed.activeLineEndingLabel(), QStringLiteral("CRLF"));
        QCOMPARE(ed.activeContent(), QStringLiteral("line1\nline2\nTARGET\n"));
        // Exact LF offset must be 12 (not 14!)
        QCOMPARE(ed.findNext(QStringLiteral("TARGET"), 0, false, true), 12);
        // Backward wrap from -1 reaches TARGET (12)
        QCOMPARE(ed.findNext(QStringLiteral("TARGET"), -1, true, true), 12);

        ed.updateActiveContent(ed.activeContent() + QStringLiteral("more\n"));
        QVERIFY(ed.saveCurrent());
        QFile f(p);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray raw = f.readAll();
        QCOMPARE(raw, QByteArray("line1\r\nline2\r\nTARGET\r\nmore\r\n"));
    }

    void editor_bom_binary_special_and_external_change() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        // UTF-8 BOM preserved
        const QString bomFile = tmp.filePath(QStringLiteral("bom.txt"));
        {
            QFile f(bomFile);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("\xEF\xBB\xBFhello");
        }
        EditorBridge ed;
        QVERIFY(ed.openFile(bomFile));
        QCOMPARE(ed.activeEncodingLabel(), QStringLiteral("UTF-8 BOM"));
        ed.updateActiveContent(QStringLiteral("hello world"));
        QVERIFY(ed.saveCurrent());
        {
            QFile f(bomFile);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QVERIFY(f.readAll().startsWith("\xEF\xBB\xBF"));
        }

        // Binary file is read-only and cannot be saved over
        const QString binFile = tmp.filePath(QStringLiteral("data.bin"));
        {
            QFile f(binFile);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QByteArray("ABC\0\0\x01\x02" "DEF", 10));
        }
        QVERIFY(ed.openFile(binFile));
        QVERIFY(ed.activeBinary());
        QVERIFY(ed.activeReadOnly());
        QCOMPARE(ed.replaceAll(QStringLiteral("A"), QStringLiteral("Z"), true), 0);

        // Directory and FIFO rejected
        QVERIFY(!ed.openFile(tmp.path()));
        const QString fifoPath = tmp.filePath(QStringLiteral("test.fifo"));
        if (::mkfifo(fifoPath.toLocal8Bit().constData(), 0600) == 0) {
            QVERIFY(!ed.openFile(fifoPath));
        }

        // External change detected
        const QString extFile = tmp.filePath(QStringLiteral("ext.txt"));
        {
            QFile f(extFile);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("original");
        }
        QVERIFY(ed.openFile(extFile));
        QVERIFY(!ed.activeExternalModified());
        QTest::qWait(50);
        {
            QFile f(extFile);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("changed outside");
        }
        QTRY_VERIFY_WITH_TIMEOUT(ed.activeExternalModified(), 2000);
        ed.reloadActiveFile();
        QCOMPARE(ed.activeContent(), QStringLiteral("changed outside"));

        // Chooser hook emits signal when enabled
        ed.enableQmlChooser(true);
        QSignalSpy openSpy(&ed, &EditorBridge::showOpenChooserRequested);
        QSignalSpy saveSpy(&ed, &EditorBridge::showSaveChooserRequested);
        ed.openFileDialog();
        ed.saveAsDialog();
        QCOMPARE(openSpy.count(), 1);
        QCOMPARE(saveSpy.count(), 1);
        QVERIFY(!ed.whatsNewEntries().isEmpty());
    }

    // ── Photos Safety, Trash & Clipboard ────────────────────────────────
    void photos_corrupt_valid_trash_and_copy() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        qputenv("XDG_DATA_HOME", tmp.filePath(QStringLiteral("xdg_data")).toUtf8());

        // Corrupt PNG reports invalid + error message
        const QString badPath = tmp.filePath(QStringLiteral("bad.png"));
        {
            QFile f(badPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("not a real png");
        }
        PhotosBridge pb;
        QVERIFY(!pb.openImage(badPath));
        QVERIFY(!pb.imageValid());
        QVERIFY(!pb.imageError().isEmpty());
        QVERIFY(!pb.copyImageToClipboard());

        // Valid PNG metadata + ?rev= URL + clipboard copy + Move to Trash
        const QString okPath = tmp.filePath(QStringLiteral("good.png"));
        QImage img(64, 48, QImage::Format_ARGB32);
        img.fill(Qt::blue);
        QVERIFY(img.save(okPath, "PNG"));
        QVERIFY(pb.openImage(okPath));
        QVERIFY(pb.imageValid());
        QCOMPARE(pb.imageWidth(), 64);
        QCOMPARE(pb.imageHeight(), 48);
        QVERIFY(pb.currentImageUrl().toString().contains(QStringLiteral("rev=")));
        QVERIFY(pb.copyImageToClipboard());

        QVERIFY(pb.moveCurrentToTrash());
        QVERIFY(!QFileInfo::exists(okPath));
        QVERIFY(!pb.whatsNewEntries().isEmpty());
    }

    // ── Shared FileChooser Security & Modes ─────────────────────────────
    void chooser_modes_filters_overwrite_and_no_destructive_actions() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString sub = tmp.filePath(QStringLiteral("sub"));
        QDir().mkpath(sub);
        const QString txtPath = tmp.filePath(QStringLiteral("notes.txt"));
        const QString pngPath = tmp.filePath(QStringLiteral("pic.png"));
        {
            QFile f(txtPath); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("hi");
            QFile g(pngPath); QVERIFY(g.open(QIODevice::WriteOnly)); g.write("img");
        }

        FileChooserBridge fc;
        // Safety contract: NO delete, move, rename, or trash methods exposed!
        const QMetaObject* mo = fc.metaObject();
        const QRegularExpression forbidden(QStringLiteral("(?:^|[_])(delete|trash|remove|rename|move)(?:$|[_A-Z])"),
                                           QRegularExpression::CaseInsensitiveOption);
        for (int i = mo->methodOffset(); i < mo->methodCount(); ++i) {
            const QString sig = QString::fromLatin1(mo->method(i).name());
            const bool bad = sig.contains(QStringLiteral("delete"), Qt::CaseInsensitive) ||
                             sig.contains(QStringLiteral("trash"), Qt::CaseInsensitive) ||
                             sig.contains(QStringLiteral("remove"), Qt::CaseInsensitive) ||
                             sig.contains(QStringLiteral("rename"), Qt::CaseInsensitive) ||
                             forbidden.match(sig).hasMatch();
            QVERIFY2(!bad, qPrintable(QStringLiteral("Forbidden destructive method on FileChooserBridge: ") + sig));
        }

        // Open mode with filter
        fc.configureOpen(QStringLiteral("Open"), tmp.path(), QStringLiteral("Text (*.txt);;All (*)"), false);
        QCOMPARE(fc.indexOfPath(pngPath), -1);
        QVERIFY(fc.indexOfPath(txtPath) >= 0);

        // Multi select + selectAll
        fc.configureOpen(QStringLiteral("Multi"), tmp.path(), QStringLiteral("All (*)"), true);
        fc.selectAll();
        QCOMPARE(fc.selectedCount(), 2);

        // Folder mode hides files
        fc.configureFolder(QStringLiteral("Pick Folder"), tmp.path());
        QCOMPARE(fc.indexOfPath(txtPath), -1);
        QVERIFY(fc.indexOfPath(sub) >= 0);
        QSignalSpy accSpy(&fc, &FileChooserBridge::accepted);
        fc.selectIndex(fc.indexOfPath(sub), false);
        fc.accept();
        QCOMPARE(accSpy.count(), 1);
        QCOMPARE(accSpy.at(0).at(0).toStringList(), QStringList{ sub });

        // Save mode triggers overwrite confirmation for existing file
        accSpy.clear();
        fc.configureSave(QStringLiteral("Save As"), txtPath, QStringLiteral("All (*)"));
        fc.accept();
        QVERIFY(fc.overwriteConfirmOpen());
        QCOMPARE(accSpy.count(), 0);
        fc.cancelOverwrite();
        QVERIFY(!fc.overwriteConfirmOpen());
        fc.accept();
        QVERIFY(fc.overwriteConfirmOpen());
        fc.confirmOverwrite();
        QCOMPARE(accSpy.count(), 1);
        QCOMPARE(accSpy.at(0).at(0).toStringList(), QStringList{ txtPath });
    }
};

QTEST_MAIN(TestAppsAndChooser)
#include "test_apps_and_chooser.moc"
