// SPDX-License-Identifier: GPL-2.0-or-later
#include "EditorBridge.hpp"
#include "PhotosBridge.hpp"
#include "TerminalBridge.hpp"
#include "TinexusIconProvider.hpp"

#include <QApplication>
#include <QFile>
#include <QImage>
#include <QPixmap>
#include <QTemporaryDir>
#include <cstdlib>
#include <iostream>
#include <thread>
#include <chrono>

#define CHECK(cond, msg)                                                      \
    do {                                                                      \
        if (!(cond)) {                                                        \
            std::cerr << "[FAIL] " << (msg) << " (" << #cond << ") at "       \
                      << __FILE__ << ":" << __LINE__ << "\n";                 \
            std::abort();                                                     \
        }                                                                     \
    } while (false)

static void test_editor_dirty_tab_confirmation() {
    tinexus::editor::EditorBridge ed;
    CHECK(ed.tabs().size() == 1, "Initial editor tab count must be 1");

    // 1. Dirty tab must NOT be discarded by closeTab()
    ed.updateActiveContent(QStringLiteral("unsaved content"));
    CHECK(ed.activeDirty(), "Active tab should be dirty");
    CHECK(ed.isTabDirty(0), "Tab 0 should be dirty");
    CHECK(ed.hasDirtyTabs(), "Editor should report dirty tabs");

    int confirmIdx = -1;
    QString confirmTitle;
    QObject::connect(&ed, &tinexus::editor::EditorBridge::closeConfirmationRequested,
                     [&](int idx, const QString& title) {
                         confirmIdx = idx;
                         confirmTitle = title;
                     });

    ed.closeTab(0);
    CHECK(confirmIdx == 0, "closeTab on dirty tab must emit closeConfirmationRequested");
    CHECK(!confirmTitle.isEmpty(), "Confirmation title must be non-empty");
    CHECK(ed.tabs().size() == 1, "Dirty tab must remain open after closeTab");
    CHECK(ed.activeContent() == QStringLiteral("unsaved content"), "Dirty tab content must survive closeTab");

    // 2. Saving to a temp file and calling saveAndCloseTab() succeeds and closes cleanly
    QTemporaryDir tmp;
    CHECK(tmp.isValid(), "QTemporaryDir must be valid");
    const QString filePath = tmp.path() + QStringLiteral("/note.txt");
    CHECK(ed.saveCurrentAs(filePath), "saveCurrentAs must succeed");
    CHECK(!ed.isTabDirty(0), "Tab should be clean after saveCurrentAs");
    ed.updateActiveContent(QStringLiteral("updated text"));
    CHECK(ed.isTabDirty(0), "Tab should be dirty after edit");
    CHECK(ed.saveAndCloseTab(0), "saveAndCloseTab must succeed");
    CHECK(ed.tabs().size() == 1, "Editor opens fresh tab after closing last tab");
    CHECK(!ed.activeDirty(), "Fresh replacement tab must be clean");

    // 3. forceCloseTab() closes even when dirty
    ed.updateActiveContent(QStringLiteral("discard me"));
    CHECK(ed.isTabDirty(0), "Tab should be dirty before forceCloseTab");
    ed.forceCloseTab(0);
    CHECK(ed.tabs().size() == 1, "Editor keeps fresh tab after forceCloseTab");
    CHECK(!ed.activeDirty(), "Fresh replacement tab must be clean after discard");

    std::cout << "[PASS] test_editor_dirty_tab_confirmation\n";
}

static void test_photos_rotation_continuity() {
    tinexus::photos::PhotosBridge pb;
    CHECK(pb.rotationAngle() == 0, "Initial rotation must be 0");

    // Since 7dc6890, rotateLeft/rotateRight are no-ops when no valid image is loaded.
    pb.rotateLeft();
    CHECK(pb.rotationAngle() == 0, "rotateLeft with no image must remain 0");

    QTemporaryDir tmp;
    CHECK(tmp.isValid(), "temp dir must be created");
    const QString imgPath = tmp.filePath(QStringLiteral("sample.png"));
    QImage img(16, 16, QImage::Format_ARGB32);
    img.fill(Qt::blue);
    CHECK(img.save(imgPath), "sample.png must save");
    pb.openImage(imgPath);
    CHECK(pb.imageValid(), "sample.png must load cleanly");

    pb.rotateLeft();
    CHECK(pb.rotationAngle() == -90, "rotateLeft -> -90");
    pb.rotateLeft();
    CHECK(pb.rotationAngle() == -180, "rotateLeft -> -180");
    pb.rotateLeft();
    CHECK(pb.rotationAngle() == -270, "rotateLeft -> -270");
    pb.rotateLeft();
    CHECK(pb.rotationAngle() == -360, "rotateLeft -> -360");

    pb.rotateRight();
    CHECK(pb.rotationAngle() == -270, "rotateRight -> -270");
    pb.rotateRight();
    CHECK(pb.rotationAngle() == -180, "rotateRight -> -180");
    pb.rotateRight();
    CHECK(pb.rotationAngle() == -90, "rotateRight -> -90");
    pb.rotateRight();
    CHECK(pb.rotationAngle() == 0, "rotateRight -> 0");
    pb.rotateRight();
    CHECK(pb.rotationAngle() == 90, "rotateRight -> 90");
    pb.rotateRight();
    pb.rotateRight();
    pb.rotateRight();
    CHECK(pb.rotationAngle() == 360, "rotateRight -> 360");

    std::cout << "[PASS] test_photos_rotation_continuity\n";
}

static void test_terminal_non_bmp_and_alt_key() {
    tinexus::terminal::TerminalBridge tb;
    CHECK(tb.emulator() != nullptr, "TerminalBridge emulator must exist");

    // 1. Write UTF-8 non-BMP emoji (U+1F680 ROCKET) into emulator and verify getSelectedText preserves surrogate pair
    const char rocketUtf8[] = "\xF0\x9F\x9A\x80"; // 🚀
    tb.emulator()->write_input(rocketUtf8, sizeof(rocketUtf8) - 1);
    const QString copied = tb.getSelectedText(0, 0, 0, 0);
    CHECK(copied == QString::fromUtf8(rocketUtf8), "getSelectedText must preserve non-BMP UTF-8 surrogate pair");

    // 2. Verify out-of-bounds cell & selection queries return safely without garbage
    const auto oobNeg = tb.emulator()->get_cell(-1, 0);
    const auto oobLarge = tb.emulator()->get_cell(9999, 9999);
    const QString clampedSel = tb.getSelectedText(-5, -5, 9999, 9999);
    CHECK(oobNeg.codepoint == 0, "Negative OOB cell must return empty");
    CHECK(oobLarge.codepoint == 0, "Large OOB cell must return empty");
    CHECK(!clampedSel.isEmpty(), "Clamped selection must return non-empty text");

    // 3. Verify Alt+<key> writes ESC + key bytes into PTY end-to-end
    tinexus::terminal::TerminalBridge altBridge;
    altBridge.startShell(QStringLiteral("/bin/sh"));
    // Wait for the shell to be ready and enter raw mode before sending Alt+b.
    altBridge.sendInput(QStringLiteral("printf 'TNX_%s\\n' 'RDY'; stty raw -echo; head -c 2 | od -An -tx1\n"));
    bool shellReady = false;
    for (int i = 0; i < 80; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
        QCoreApplication::processEvents();
        if (altBridge.getSelectedText(0, 0, 6, 60).contains(QStringLiteral("TNX_RDY"))) {
            shellReady = true;
            break;
        }
    }
    CHECK(shellReady, "Shell must emit readiness sentinel before Alt+b test");
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    altBridge.sendKey(Qt::Key_B, Qt::AltModifier, QStringLiteral("b"));
    QString hexScreen;
    for (int i = 0; i < 60; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
        QCoreApplication::processEvents();
        hexScreen = altBridge.getSelectedText(0, 0, 6, 60);
        if (hexScreen.contains(QStringLiteral("1b")) && hexScreen.contains(QStringLiteral("62"))) {
            break;
        }
    }
    CHECK(hexScreen.contains(QStringLiteral("1b")) && hexScreen.contains(QStringLiteral("62")),
          "Alt+b must send ESC (1b) + 'b' (62) to PTY");
    altBridge.sendInput(QStringLiteral("exit\n"));

    std::cout << "[PASS] test_terminal_non_bmp_and_alt_key\n";
}

static void test_icon_provider_color_encoding() {
    tinexus::shell::TinexusIconProvider provider;
    // Verify %23RRGGBB decodes properly without fragment truncation
    QSize sz1, sz2;
    QPixmap pRed = provider.requestPixmap(QStringLiteral("display-brightness-symbolic?color=%23FF0000"), &sz1, QSize(16, 16));
    QPixmap pBlue = provider.requestPixmap(QStringLiteral("display-brightness-symbolic?color=%230000FF"), &sz2, QSize(16, 16));
    CHECK(!pRed.isNull() && !pBlue.isNull(), "Icon pixmaps must load for color tinting test");
    QImage imgRed = pRed.toImage();
    QImage imgBlue = pBlue.toImage();
    bool foundDiff = false;
    for (int y = 0; y < imgRed.height() && !foundDiff; ++y) {
        for (int x = 0; x < imgRed.width(); ++x) {
            const QColor c1 = imgRed.pixelColor(x, y);
            const QColor c2 = imgBlue.pixelColor(x, y);
            if (c1.alpha() > 20 && c1 != c2) {
                CHECK(c1.red() > c1.blue(), "Red-tinted icon pixel must be red-dominant");
                CHECK(c2.blue() > c2.red(), "Blue-tinted icon pixel must be blue-dominant");
                foundDiff = true;
                break;
            }
        }
    }
    CHECK(foundDiff, "Encoded ?color=%23RRGGBB must visibly tint SVG icon pixels");
    std::cout << "[PASS] test_icon_provider_color_encoding\n";
}

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);

    test_editor_dirty_tab_confirmation();
    test_photos_rotation_continuity();
    test_terminal_non_bmp_and_alt_key();
    test_icon_provider_color_encoding();

    std::cout << "=== All Qt App Fix Tests PASSED ===\n";
    return 0;
}
