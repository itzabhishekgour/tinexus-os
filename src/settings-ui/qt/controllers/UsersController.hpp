// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "AsyncUiDispatch.hpp"
#include <QObject>
#include <QString>
#include <QVariantList>

namespace tinexus::settings_ui {

class UsersController : public QObject {
    Q_OBJECT

    Q_PROPERTY(QVariantList users READ users NOTIFY usersChanged)
    Q_PROPERTY(QString currentUser READ currentUser NOTIFY usersChanged)

public:
    explicit UsersController(QObject* parent = nullptr);
    ~UsersController() override { m_uiDispatch->invalidate(); }

    QVariantList users() const { return m_users; }
    QString currentUser() const { return m_currentUser; }

public slots:
    void refreshUsers();
    void createUser(const QString& username, const QString& fullName, const QString& password, bool isAdmin);
    void changePassword(const QString& username, const QString& currentPassword, const QString& newPassword);
    void setUserAdmin(const QString& username, bool isAdmin);
    void setUserFullName(const QString& username, const QString& fullName);
    void deleteUser(const QString& username);

signals:
    void usersChanged();
    void userProfileUpdated();
    void toastRequested(const QString& message, bool isError);

private:
    QVariantList m_users;
    QString m_currentUser;
    std::shared_ptr<AsyncUiDispatch> m_uiDispatch{std::make_shared<AsyncUiDispatch>(this)};
};

} // namespace tinexus::settings_ui
