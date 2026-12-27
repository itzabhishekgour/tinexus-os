// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>

namespace tinexus::photos {

class PhotosBridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY imageChanged)
    Q_PROPERTY(QUrl currentImageUrl READ currentImageUrl NOTIFY imageChanged)
    Q_PROPERTY(QString fileName READ fileName NOTIFY imageChanged)
    Q_PROPERTY(int imageWidth READ imageWidth NOTIFY imageChanged)
    Q_PROPERTY(int imageHeight READ imageHeight NOTIFY imageChanged)
    Q_PROPERTY(QString fileSizeStr READ fileSizeStr NOTIFY imageChanged)
    Q_PROPERTY(QString formatStr READ formatStr NOTIFY imageChanged)
    Q_PROPERTY(bool imageValid READ imageValid NOTIFY imageChanged)
    Q_PROPERTY(QString imageError READ imageError NOTIFY imageChanged)
    Q_PROPERTY(bool isAnimated READ isAnimated NOTIFY imageChanged)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY imageChanged)
    Q_PROPERTY(int folderCount READ folderCount NOTIFY imageChanged)
    Q_PROPERTY(bool canGoPrev READ canGoPrev NOTIFY imageChanged)
    Q_PROPERTY(bool canGoNext READ canGoNext NOTIFY imageChanged)
    Q_PROPERTY(int rotationAngle READ rotationAngle NOTIFY transformChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
    Q_PROPERTY(bool statusIsError READ statusIsError NOTIFY statusMessageChanged)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
    Q_PROPERTY(QVariantList whatsNewEntries READ whatsNewEntries CONSTANT)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY themeChanged)
    Q_PROPERTY(int accentIndex READ accentIndex NOTIFY themeChanged)
    Q_PROPERTY(QString accentBtnText READ accentBtnText NOTIFY themeChanged)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY themeChanged)

public:
    explicit PhotosBridge(QObject* parent = nullptr);
    ~PhotosBridge() override = default;

    [[nodiscard]] QString currentPath() const noexcept { return m_currentPath; }
    [[nodiscard]] QUrl currentImageUrl() const;
    [[nodiscard]] QString fileName() const;
    [[nodiscard]] int imageWidth() const noexcept { return m_imageWidth; }
    [[nodiscard]] int imageHeight() const noexcept { return m_imageHeight; }
    [[nodiscard]] QString fileSizeStr() const noexcept { return m_fileSizeStr; }
    [[nodiscard]] QString formatStr() const noexcept { return m_formatStr; }
    [[nodiscard]] bool imageValid() const noexcept { return m_imageValid; }
    [[nodiscard]] QString imageError() const noexcept { return m_imageError; }
    [[nodiscard]] bool isAnimated() const noexcept { return m_isAnimated; }
    [[nodiscard]] int currentIndex() const noexcept { return m_currentIndex; }
    [[nodiscard]] int folderCount() const noexcept { return static_cast<int>(m_folderImages.size()); }
    [[nodiscard]] bool canGoPrev() const noexcept { return m_folderImages.size() > 1; }
    [[nodiscard]] bool canGoNext() const noexcept { return m_folderImages.size() > 1; }
    [[nodiscard]] int rotationAngle() const noexcept { return m_rotationAngle; }
    [[nodiscard]] QString statusMessage() const noexcept { return m_statusMessage; }
    [[nodiscard]] bool statusIsError() const noexcept { return m_statusIsError; }
    [[nodiscard]] QString appVersion() const;
    [[nodiscard]] QVariantList whatsNewEntries() const;
    [[nodiscard]] QString accentColor() const noexcept { return m_accentColor; }
    [[nodiscard]] int accentIndex() const noexcept { return m_accentIndex; }
    [[nodiscard]] QString accentBtnText() const noexcept { return m_accentBtnText; }
    [[nodiscard]] bool darkMode() const noexcept { return m_darkMode; }

public slots:
    void loadThemeConfig();

    Q_INVOKABLE bool openImage(const QString& path);
    Q_INVOKABLE void openFileDialog();
    Q_INVOKABLE void nextImage();
    Q_INVOKABLE void prevImage();
    Q_INVOKABLE void rotateLeft();
    Q_INVOKABLE void rotateRight();
    Q_INVOKABLE bool setAsWallpaper();
    Q_INVOKABLE bool moveCurrentToTrash();
    Q_INVOKABLE bool copyImageToClipboard();
    Q_INVOKABLE QString activeStartDir() const;
    Q_INVOKABLE void enableQmlChooser(bool enabled);
    Q_INVOKABLE bool openFileWithFallback();

signals:
    void imageChanged();
    void transformChanged();
    void statusMessageChanged();
    void themeChanged();
    void showOpenChooserRequested(const QString& startDir);

private:
    void scanFolder(const QString& targetFile);
    void readImageMetadata(const QString& path);
    void setStatus(const QString& msg, bool isError = false);
    static QString formatBytes(qint64 bytes);

    QString m_currentPath;
    QStringList m_folderImages;
    int m_currentIndex{-1};
    int m_imageWidth{0};
    int m_imageHeight{0};
    QString m_fileSizeStr;
    QString m_formatStr;
    bool m_imageValid{false};
    QString m_imageError;
    bool m_isAnimated{false};
    int m_imageRevision{0};
    int m_rotationAngle{0};
    QString m_statusMessage;
    bool m_statusIsError{false};
    bool m_useQmlChooser{false};
    QString m_accentColor{QStringLiteral("#4E88EB")};
    int m_accentIndex{0};
    QString m_accentBtnText{QStringLiteral("#191816")};
    bool m_darkMode{true};
    QFileSystemWatcher m_settingsWatcher;
};

} // namespace tinexus::photos
