// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariant>
#include <QVariantList>

namespace tinexus::settings_ui {

class PersonalizationController : public QObject {
    Q_OBJECT

    Q_PROPERTY(int accentIndex READ accentIndex WRITE setAccentIndex NOTIFY accentIndexChanged)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY accentColorChanged)
    Q_PROPERTY(QString accentBtnText READ accentBtnText NOTIFY accentColorChanged)
    Q_PROPERTY(QString themeMode READ themeMode WRITE setThemeMode NOTIFY themeModeChanged)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY themeModeChanged)
    Q_PROPERTY(int fontSizeIndex READ fontSizeIndex WRITE setFontSizeIndex NOTIFY fontSizeIndexChanged)
    Q_PROPERTY(double fontScale READ fontScale NOTIFY fontSizeIndexChanged)
    Q_PROPERTY(QString alttabStyle READ alttabStyle WRITE setAlttabStyle NOTIFY alttabStyleChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY reducedMotionChanged)
    Q_PROPERTY(QString wallpaperMode READ wallpaperMode WRITE setWallpaperMode NOTIFY wallpaperModeChanged)
    Q_PROPERTY(int selectedWallpaperIndex READ selectedWallpaperIndex WRITE setSelectedWallpaperIndex NOTIFY selectedWallpaperIndexChanged)
    Q_PROPERTY(QString wallpaperLightPath READ wallpaperLightPath NOTIFY wallpapersChanged)
    Q_PROPERTY(QString wallpaperDarkPath READ wallpaperDarkPath NOTIFY wallpapersChanged)
    Q_PROPERTY(QVariantList wallpapers READ wallpapers NOTIFY wallpapersChanged)
    Q_PROPERTY(bool wallpaperPickerOpen READ wallpaperPickerOpen NOTIFY wallpaperPickerChanged)
    Q_PROPERTY(QString pickerCurrentDir READ pickerCurrentDir NOTIFY wallpaperPickerChanged)
    Q_PROPERTY(QString pickerDirName READ pickerDirName NOTIFY wallpaperPickerChanged)
    Q_PROPERTY(bool pickerCanGoUp READ pickerCanGoUp NOTIFY wallpaperPickerChanged)
    Q_PROPERTY(QVariantList pickerPlaces READ pickerPlaces NOTIFY wallpaperPickerChanged)
    Q_PROPERTY(QVariantList pickerEntries READ pickerEntries NOTIFY wallpaperPickerChanged)

public:
    explicit PersonalizationController(QObject* parent = nullptr);
    ~PersonalizationController() override = default;

    int accentIndex() const { return m_accentIndex; }
    QString accentColor() const;
    QString accentBtnText() const;
    QString themeMode() const { return m_themeMode; }
    bool darkMode() const;
    int fontSizeIndex() const { return m_fontSizeIndex; }
    double fontScale() const;
    QString alttabStyle() const { return m_alttabStyle; }
    bool reducedMotion() const { return m_reducedMotion; }
    int selectedWallpaperIndex() const { return m_selectedWallpaperIndex; }
    QString wallpaperLightPath() const { return m_wallpaperLightPath; }
    QString wallpaperDarkPath() const { return m_wallpaperDarkPath; }
    QVariantList wallpapers() const { return m_wallpapers; }
    bool wallpaperPickerOpen() const { return m_wallpaperPickerOpen; }
    QString pickerCurrentDir() const { return m_pickerCurrentDir; }
    QString pickerDirName() const { return m_pickerDirName; }
    bool pickerCanGoUp() const { return m_pickerCanGoUp; }
    QVariantList pickerPlaces() const { return m_pickerPlaces; }
    QVariantList pickerEntries() const { return m_pickerEntries; }

public slots:
    void setAccentIndex(int index);
    void setAccentIndexSilent(int index);
    void setThemeMode(const QString& mode);
    void setThemeModeSilent(const QString& mode);
    void setFontSizeIndex(int index);
    void setFontSizeIndexSilent(int index);
    void setAlttabStyle(const QString& style);
    void setAlttabStyleSilent(const QString& style);
    void setReducedMotion(bool enabled);
    void setReducedMotionSilent(bool enabled);
    QString wallpaperMode() const { return m_wallpaperMode; }
    void setWallpaperMode(const QString& mode);
    void setWallpaperModeSilent(const QString& mode);
    void setSelectedWallpaperIndex(int index);
    void importAndSelectWallpaper(const QUrl& fileUrl);
    void pickWallpaperFile();
    void closeWallpaperPicker();
    void openPickerDir(const QString& path);
    void goPickerUp();
    void selectPickerFile(const QString& path);
    void applyLoadedConfig(int accentIndex, const QString& themeMode,
                           const QString& wallpaperPath, const QString& wallpaperLightPath,
                           const QString& wallpaperDarkPath, int wallpaperIndex);
    void refreshActiveThemeWallpapers();
    void scanWallpapers();

signals:
    void accentIndexChanged();
    void accentColorChanged();
    void themeModeChanged();
    void fontSizeIndexChanged();
    void alttabStyleChanged();
    void reducedMotionChanged();
    void wallpaperModeChanged();
    void selectedWallpaperIndexChanged();
    void wallpapersChanged();
    void wallpaperPickerChanged();
    void toastRequested(const QString& message, bool isError);
    void settingModified(const QString& key, const QVariant& value);

private:
    void populatePickerPlaces();

    int m_accentIndex{0};
    QString m_themeMode{"Dark"};
    int m_fontSizeIndex{1};
    QString m_alttabStyle{QStringLiteral("grid")};
    bool m_reducedMotion{false};
    QString m_wallpaperMode{QStringLiteral("fill")};
    int m_selectedWallpaperIndex{0};
    QString m_wallpaperLightPath;
    QString m_wallpaperDarkPath;
    QVariantList m_wallpapers;
    bool m_wallpaperPickerOpen{false};
    QString m_pickerCurrentDir;
    QString m_pickerDirName;
    bool m_pickerCanGoUp{false};
    QVariantList m_pickerPlaces;
    QVariantList m_pickerEntries;
};

} // namespace tinexus::settings_ui
