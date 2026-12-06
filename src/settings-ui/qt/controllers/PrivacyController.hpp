// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QObject>
#include <QString>
#include <QVariant>
#include <QVariantList>

namespace tinexus::settings_ui {

class PrivacyController : public QObject {
    Q_OBJECT

    Q_PROPERTY(QVariantList unverifiedApps READ unverifiedApps NOTIFY unverifiedAppsChanged)
    Q_PROPERTY(int unverifiedAppsCount READ unverifiedAppsCount NOTIFY unverifiedAppsChanged)
    Q_PROPERTY(int auditedAppsCount READ auditedAppsCount NOTIFY unverifiedAppsChanged)
    Q_PROPERTY(int trustedOverridesCount READ trustedOverridesCount NOTIFY unverifiedAppsChanged)
    Q_PROPERTY(bool rootKeyPresent READ rootKeyPresent NOTIFY unverifiedAppsChanged)
    Q_PROPERTY(bool guardEnabled READ guardEnabled WRITE setGuardEnabled NOTIFY securityPolicyChanged)
    Q_PROPERTY(bool sandboxEnabled READ sandboxEnabled WRITE setSandboxEnabled NOTIFY securityPolicyChanged)

public:
    explicit PrivacyController(QObject* parent = nullptr);
    ~PrivacyController() override = default;

    QVariantList unverifiedApps() const { return m_unverifiedApps; }
    int unverifiedAppsCount() const { return static_cast<int>(m_unverifiedApps.size()); }
    int auditedAppsCount() const { return m_auditedAppsCount; }
    int trustedOverridesCount() const { return m_trustedOverridesCount; }
    bool rootKeyPresent() const { return m_rootKeyPresent; }
    bool guardEnabled() const { return m_guardEnabled; }
    bool sandboxEnabled() const { return m_sandboxEnabled; }

public slots:
    void rescanApps();
    void trustApp(const QString& hash);
    void clearTrustedOverrides();
    void setGuardEnabled(bool enabled);
    void setSandboxEnabled(bool enabled);

signals:
    void unverifiedAppsChanged();
    void securityPolicyChanged();
    void toastRequested(const QString& message, bool isError);
    void settingModified(const QString& key, const QVariant& value);

private:
    QVariantList m_unverifiedApps;
    int m_auditedAppsCount{0};
    int m_trustedOverridesCount{0};
    bool m_rootKeyPresent{false};
    bool m_guardEnabled{true};
    bool m_sandboxEnabled{true};
};

} // namespace tinexus::settings_ui
