// SPDX-License-Identifier: GPL-2.0-or-later
#include <CalcBridge.hpp>
#include <CalcEngine.hpp>
#include <EditorBridge.hpp>
#include <FileChooserBridge.hpp>
#include <PhotosBridge.hpp>

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMetaMethod>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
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

        // Overflow & underflow
        auto ov = CalcEngine::evaluate("1e308*10", true);
        QVERIFY(!ov.ok);
        QCOMPARE(QString::fromStdString(ov.error), QStringLiteral("Overflow"));

        auto uf = CalcEngine::evaluate("1e-308/1e30", true);
        QVERIFY(uf.ok);
        QCOMPARE(QString::fromStdString(uf.formatted), QStringLiteral("0"));
        auto sub = CalcEngine::evaluate("1e-308/1e10", true);
        QVERIFY(sub.ok);
        QVERIFY(sub.value > 0.0 && sub.formatted != "0");

        // Integers below 1e15 stay non-scientific
        auto bigInt = CalcEngine::evaluate("12345678901234", true);
        QVERIFY(bigInt.ok);
        QCOMPARE(QString::fromStdString(bigInt.formatted), QStringLiteral("12345678901234"));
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

        // Compound expression toggleSign with unicode operators
        b.clearAll();
        b.appendToken(QStringLiteral("2"));
        b.appendToken(QStringLiteral("×"));
        b.appendToken(QStringLiteral("3"));
        b.toggleSign();
        QCOMPARE(b.expression(), QStringLiteral("-(2×3)"));
        b.toggleSign();
        QCOMPARE(b.expression(), QStringLiteral("2×3"));

        // Backspace removes entire inv( suffix atomically
        b.clearAll();
        b.appendToken(QStringLiteral("inv("));
        b.backspace();
        QVERIFY(b.expression().isEmpty());

        // Error state cleared before appending next digit
        b.clearAll();
        b.appendToken(QStringLiteral("1"));
        b.appendToken(QStringLiteral("÷"));
        b.appendToken(QStringLiteral("0"));
        b.evaluate();
        QCOMPARE(b.result(), QStringLiteral("Error"));
        b.appendToken(QStringLiteral("7"));
        QCOMPARE(b.expression(), QStringLiteral("7"));

        // DEG <-> RAD recomputes result
        b.clearAll();
        b.appendToken(QStringLiteral("sin("));
        b.appendToken(QStringLiteral("90"));
        b.appendToken(QStringLiteral(")"));
        b.evaluate();
        QCOMPARE(b.result(), QStringLiteral("1"));
        b.toggleDegreesMode();
        QVERIFY(b.result() != QStringLiteral("1"));
        b.toggleDegreesMode();
        QCOMPARE(b.result(), QStringLiteral("1"));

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

    void editor_encodings_size_cap_symlink_delete_and_stale_save_tab() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        EditorBridge ed;

        // UTF-16 LE round trip
        const QString u16le = tmp.filePath(QStringLiteral("u16le.txt"));
        {
            QFile f(u16le);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QByteArray raw("\xFF\xFE", 2);
            const QString s = QStringLiteral("hi\r\n");
            for (QChar ch : s) {
                const ushort u = ch.unicode();
                raw.append(static_cast<char>(u & 0xFF));
                raw.append(static_cast<char>((u >> 8) & 0xFF));
            }
            f.write(raw);
        }
        QVERIFY(ed.openFile(u16le));
        QCOMPARE(ed.activeEncodingLabel(), QStringLiteral("UTF-16 LE"));
        QVERIFY(ed.saveCurrent());
        {
            QFile f(u16le); QVERIFY(f.open(QIODevice::ReadOnly));
            QVERIFY(f.readAll().startsWith(QByteArray("\xFF\xFE", 2)));
        }

        // Lossless Latin-1 round trip
        const QString lat1 = tmp.filePath(QStringLiteral("lat1.txt"));
        {
            QFile f(lat1); QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QByteArray("caf\xE9\n", 5));
        }
        QVERIFY(ed.openFile(lat1));
        QCOMPARE(ed.activeEncodingLabel(), QStringLiteral("Latin-1"));
        QCOMPARE(ed.activeContent(), QStringLiteral("café\n"));
        QVERIFY(ed.saveCurrent());
        {
            QFile f(lat1); QVERIFY(f.open(QIODevice::ReadOnly));
            QCOMPARE(f.readAll(), QByteArray("caf\xE9\n", 5));
        }

        // >16 MiB file rejected cleanly
        const QString huge = tmp.filePath(QStringLiteral("huge.txt"));
        {
            QFile f(huge); QVERIFY(f.open(QIODevice::WriteOnly));
            QVERIFY(f.resize(EditorBridge::kMaxFileBytes + 1024));
        }
        QVERIFY(!ed.openFile(huge));
        QVERIFY(ed.statusIsError());

        // Symlink deduplicates tab via canonicalFilePath()
        const QString realFile = tmp.filePath(QStringLiteral("real.txt"));
        const QString linkFile = tmp.filePath(QStringLiteral("link.txt"));
        {
            QFile f(realFile); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("one");
        }
        QVERIFY(QFile::link(realFile, linkFile));
        QVERIFY(ed.openFile(realFile));
        const qsizetype tabsBefore = ed.tabs().size();
        QVERIFY(ed.openFile(linkFile));
        QCOMPARE(ed.tabs().size(), tabsBefore);

        // Stale tab reference around save-as chooser saves the ORIGINAL tab
        ed.newTab();
        ed.updateActiveContent(QStringLiteral("tabA content"));
        ed.enableQmlChooser(true);
        ed.saveAsDialog(); // captures tabA id
        ed.newTab();       // switches active tab to tabB
        ed.updateActiveContent(QStringLiteral("tabB content"));
        const QString savedA = tmp.filePath(QStringLiteral("savedA.txt"));
        QVERIFY(ed.completeSaveChooser(savedA));
        {
            QFile f(savedA); QVERIFY(f.open(QIODevice::ReadOnly));
            QCOMPARE(f.readAll(), QByteArray("tabA content"));
        }

        // External deletion detected
        const QString delFile = tmp.filePath(QStringLiteral("del.txt"));
        {
            QFile f(delFile); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("temp");
        }
        QVERIFY(ed.openFile(delFile));
        QTest::qWait(50);
        QVERIFY(QFile::remove(delFile));
        QTRY_VERIFY_WITH_TIMEOUT(ed.activeExternalDeleted(), 2000);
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

        // setAsWallpaper refuses corrupt image
        QVERIFY(!pb.openImage(badPath));
        QVERIFY(!pb.setAsWallpaper());

        // SVG & WebP wallpaper conversion writes full 64-hex SHA-256 cache file
        const QString cacheTmp = tmp.filePath(QStringLiteral("xdg_cache"));
        qputenv("XDG_CACHE_HOME", cacheTmp.toUtf8());
        const QString rtTmp = tmp.filePath(QStringLiteral("xdg_rt"));
        QDir().mkpath(rtTmp);
        qputenv("XDG_RUNTIME_DIR", rtTmp.toUtf8());

        const QString svgPath = tmp.filePath(QStringLiteral("wall.svg"));
        {
            QFile f(svgPath); QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("<svg xmlns='http://www.w3.org/2000/svg' width='64' height='64'><rect width='64' height='64' fill='#3366ff'/></svg>");
        }
        QVERIFY(pb.openImage(svgPath));
        QVERIFY(pb.imageValid());
        pb.setAsWallpaper(); // returns true when no wallpaper daemon on isolated bus, or false if bus error
        const QStringList svgCached = QDir(cacheTmp + QStringLiteral("/tinexus/wallpaper-converted")).entryList({QStringLiteral("*.png")}, QDir::Files);
        QVERIFY(!svgCached.isEmpty());
        QCOMPARE(svgCached.first().size(), 64 + 4); // 64-hex SHA-256 + ".png"

        // EXIF bitmask check: Orientation 2 (Mirror) and 3 (Rotate180) must NOT swap W/H;
        // Orientation 6 (Rotate90) MUST swap W/H.
        auto writeExifJpeg = [&](const QString& outPath, quint16 orient) {
            QImage base(40, 20, QImage::Format_RGB32);
            base.fill(Qt::green);
            QByteArray jpeg;
            QBuffer buf(&jpeg);
            buf.open(QIODevice::WriteOnly);
            base.save(&buf, "JPEG");
            // Minimal big-endian TIFF EXIF APP1 segment with Orientation tag (0x0112)
            QByteArray app1;
            app1.append("Exif\0\0", 6);
            app1.append("MM\x00\x2A\x00\x00\x00\x08", 8);
            app1.append("\x00\x01", 2); // 1 IFD entry
            app1.append("\x01\x12\x00\x03\x00\x00\x00\x01", 8);
            app1.append(static_cast<char>((orient >> 8) & 0xFF));
            app1.append(static_cast<char>(orient & 0xFF));
            app1.append("\x00\x00", 2);
            app1.append("\x00\x00\x00\x00", 4);
            const quint16 len = static_cast<quint16>(app1.size() + 2);
            QByteArray seg;
            seg.append("\xFF\xE1", 2);
            seg.append(static_cast<char>((len >> 8) & 0xFF));
            seg.append(static_cast<char>(len & 0xFF));
            seg.append(app1);
            jpeg.insert(2, seg);
            QFile f(outPath); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(jpeg);
        };
        const QString mirrorJpg = tmp.filePath(QStringLiteral("mirror.jpg"));
        const QString rot90Jpg = tmp.filePath(QStringLiteral("rot90.jpg"));
        writeExifJpeg(mirrorJpg, 2);
        writeExifJpeg(rot90Jpg, 6);
        QVERIFY(pb.openImage(mirrorJpg));
        QCOMPARE(pb.imageWidth(), 40);
        QCOMPARE(pb.imageHeight(), 20);
        QVERIFY(pb.openImage(rot90Jpg));
        QCOMPARE(pb.imageWidth(), 20);
        QCOMPARE(pb.imageHeight(), 40);
    }

    void qml_light_mode_pill_and_calc_min_width() {
        const QString srcRoot = QStringLiteral(TINEXUS_SOURCE_DIR);
        QTemporaryDir cfgTmp;
        QVERIFY(cfgTmp.isValid());
        const QString tinDir = cfgTmp.filePath(QStringLiteral("tinexus"));
        QDir().mkpath(tinDir);
        {
            QFile f(tinDir + QStringLiteral("/settings.toml"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("theme_mode = \"Light\"\naccent_index = 0\n");
        }
        qputenv("XDG_CONFIG_HOME", cfgTmp.path().toUtf8());

        QQmlEngine engine;
        engine.addImportPath(srcRoot + QStringLiteral("/src/common/qml"));

        // Verify Photos light-mode pillBg and arrowBg are bright (NOT rgba(0,0,0,0.88))
        PhotosBridge pb;
        pb.loadThemeConfig();
        QVERIFY(!pb.darkMode());
        QQmlComponent pComp(&engine, QUrl::fromLocalFile(srcRoot + QStringLiteral("/src/photos/qml/PhotosWindow.qml")));
        QVERIFY2(pComp.isReady(), qPrintable(pComp.errorString()));
        engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &pb);
        auto* pWin = qobject_cast<QQuickWindow*>(pComp.create());
        QVERIFY(pWin != nullptr);
        pWin->setProperty("visible", false);
        const QColor pillLight = pWin->property("pillBg").value<QColor>();
        const QColor arrowLight = pWin->property("arrowBg").value<QColor>();
        QVERIFY2(pillLight.red() > 220 && pillLight.green() > 220 && pillLight.blue() > 220,
                 qPrintable(QStringLiteral("Expected bright light-mode pillBg, got ") + pillLight.name(QColor::HexArgb)));
        QVERIFY2(arrowLight.red() > 220 && arrowLight.green() > 220 && arrowLight.blue() > 220,
                 qPrintable(QStringLiteral("Expected bright light-mode arrowBg, got ") + arrowLight.name(QColor::HexArgb)));
        delete pWin;

        // Verify CalcWindow minimumWidth adds 236 when historyOpen is true
        CalcBridge cb;
        QQmlComponent cComp(&engine, QUrl::fromLocalFile(srcRoot + QStringLiteral("/src/calc/qml/CalcWindow.qml")));
        QVERIFY2(cComp.isReady(), qPrintable(cComp.errorString()));
        engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &cb);
        auto* cWin = qobject_cast<QQuickWindow*>(cComp.create());
        QVERIFY(cWin != nullptr);
        const int wClosed = cWin->minimumWidth();
        cb.setHistoryOpen(true);
        QCOMPARE(cWin->minimumWidth(), wClosed + 236);

        // Verify close button stays fully inside CalcWindow at minimumWidth (Std & Sci, with & without Tape)
        auto checkControlsInside = [&](const char* label) {
            QTest::qWait(40);
            QQuickItem* controls = cWin->findChild<QQuickItem*>(QStringLiteral("calcWindowControls"));
            if (!controls) {
                for (auto* it : cWin->contentItem()->findChildren<QQuickItem*>()) {
                    if (it->property("showClose").isValid() || it->objectName() == QStringLiteral("calcWindowControls")) {
                        controls = it; break;
                    }
                }
            }
            if (controls) {
                const QPointF rightPt = controls->mapToScene(QPointF(controls->width(), 0));
                QVERIFY2(rightPt.x() <= cWin->width() - 4.0,
                         qPrintable(QStringLiteral("[%1] WindowControls clipped: right=%2 > winWidth=%3")
                                    .arg(QLatin1String(label)).arg(rightPt.x()).arg(cWin->width())));
            }
        };
        cb.setHistoryOpen(false);
        cWin->setWidth(cWin->minimumWidth());
        checkControlsInside("Std-min");
        cb.toggleScientificMode();
        cWin->setWidth(cWin->minimumWidth());
        checkControlsInside("Sci-min");
        cb.setHistoryOpen(true);
        cWin->setWidth(cWin->minimumWidth());
        checkControlsInside("Sci-Tape-min");
        delete cWin;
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

    void chooser_window_is_separate_close_only_modal_and_blocks_no_backdrop_close() {
        const QString srcRoot = QStringLiteral(TINEXUS_SOURCE_DIR);
        QQmlEngine engine;
        engine.addImportPath(srcRoot + QStringLiteral("/src/common/qml"));
        engine.addImportPath(srcRoot + QStringLiteral("/src/portal-chooser/qml"));

        FileChooserBridge fc;
        QQmlComponent comp(&engine, QUrl::fromLocalFile(srcRoot + QStringLiteral("/src/portal-chooser/qml/PortalChooserWindow.qml")));
        QVERIFY2(comp.isReady(), qPrintable(comp.errorString()));
        engine.rootContext()->setContextProperty(QStringLiteral("chooserBridge"), &fc);
        auto* win = qobject_cast<QQuickWindow*>(comp.create());
        QVERIFY(win != nullptr);
        QCOMPARE(win->modality(), Qt::WindowModal);
        QVERIFY((win->flags() & Qt::Dialog) == Qt::Dialog);
        // Close button only (no minimize, no maximize)
        QQuickItem* controls = nullptr;
        for (auto* it : win->findChildren<QQuickItem*>()) {
            if (it->property("showMinimize").isValid() && it->property("showMaximize").isValid()) {
                controls = it;
                break;
            }
        }
        QVERIFY(controls != nullptr);
        QCOMPARE(controls->property("showMinimize").toBool(), false);
        QCOMPARE(controls->property("showMaximize").toBool(), false);
        delete win;
    }
};

QTEST_MAIN(TestAppsAndChooser)
#include "test_apps_and_chooser.moc"
