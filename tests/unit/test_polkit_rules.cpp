// SPDX-License-Identifier: GPL-2.0-or-later
#include <QCoreApplication>
#include <QFile>
#include <QJSEngine>
#include <QJSValue>
#include <QString>
#include <QStringList>
#include <cstdlib>
#include <iostream>

#define TEST_CHECK(expr)                                                     \
    do {                                                                     \
        if (!(expr)) {                                                       \
            std::cerr << "Test check failed (" << __FILE__ << ":"           \
                      << __LINE__ << "): " << #expr << "\n";                 \
            std::abort();                                                    \
        }                                                                    \
    } while (false)

namespace {

QString evaluate_rule(QJSEngine& engine,
                      const QString& action_id,
                      const QString& user,
                      bool local,
                      bool active,
                      const QStringList& groups) {
    QString group_array = "[";
    for (int i = 0; i < groups.size(); ++i) {
        if (i > 0) group_array += ",";
        group_array += "\"" + groups[i] + "\"";
    }
    group_array += "]";

    const QString script = QStringLiteral(
        "__evalPolkitRule({id: '%1'}, {user: '%2', local: %3, active: %4, "
        "isInGroup: function(g){ return %5.indexOf(g) !== -1; }});")
                               .arg(action_id,
                                    user,
                                    local ? "true" : "false",
                                    active ? "true" : "false",
                                    group_array);
    QJSValue res = engine.evaluate(script);
    TEST_CHECK(!res.isError());
    return res.isUndefined() ? QString() : res.toString();
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);

    QFile ruleFile(QStringLiteral(TINEXUS_SOURCE_DIR "/data/polkit/50-tinexus-power.rules"));
    TEST_CHECK(ruleFile.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString ruleText = QString::fromUtf8(ruleFile.readAll());
    TEST_CHECK(!ruleText.contains(QStringLiteral("\"org.freedesktop.UDisks2.\"")));
    TEST_CHECK(!ruleText.contains(QStringLiteral("\"org.freedesktop.udisks2.\"")));

    QJSEngine engine;
    const QString harness = QStringLiteral(
        "var __rules = [];"
        "var polkit = { Result: { YES: 'YES', AUTH_ADMIN: 'AUTH_ADMIN' }, "
        "addRule: function(fn) { __rules.push(fn); } };"
        "function __evalPolkitRule(action, subject) {"
        "  for (var i = 0; i < __rules.length; ++i) {"
        "    var r = __rules[i](action, subject);"
        "    if (r !== undefined) return r;"
        "  }"
        "  return undefined;"
        "}\n") + ruleText;
    QJSValue loadRes = engine.evaluate(harness);
    if (loadRes.isError()) {
        std::cerr << "Polkit JS error: " << loadRes.toString().toStdString() << "\n";
        return 1;
    }

    // Active local user mounting/ejecting removable drives -> allowed
    TEST_CHECK(evaluate_rule(engine, "org.freedesktop.udisks2.filesystem-mount", "alice", true, true, {}) == "YES");
    TEST_CHECK(evaluate_rule(engine, "org.freedesktop.udisks2.eject-media", "alice", true, true, {}) == "YES");
    TEST_CHECK(evaluate_rule(engine, "org.freedesktop.udisks2.power-off-drive", "alice", true, true, {}) == "YES");

    // Non-local or inactive sessions (even in sudo/tinexus) -> NOT auto-allowed
    TEST_CHECK(evaluate_rule(engine, "org.freedesktop.udisks2.filesystem-mount", "tinexus", false, true, {"tinexus", "sudo"}).isEmpty());
    TEST_CHECK(evaluate_rule(engine, "org.freedesktop.udisks2.filesystem-mount", "tinexus", true, false, {"tinexus", "sudo"}).isEmpty());

    // Internal disk mounts, other-user unmounts, formatting, LUKS, erase -> NOT auto-allowed
    const char* denied_udisks[] = {
        "org.freedesktop.udisks2.filesystem-mount-system",
        "org.freedesktop.udisks2.filesystem-mount-other-seat",
        "org.freedesktop.udisks2.filesystem-unmount-others",
        "org.freedesktop.udisks2.modify-device",
        "org.freedesktop.udisks2.modify-device-system",
        "org.freedesktop.udisks2.encrypted-unlock",
        "org.freedesktop.udisks2.ata-secure-erase",
        "org.freedesktop.udisks2.loop-setup"
    };
    for (const char* act : denied_udisks) {
        TEST_CHECK(evaluate_rule(engine, QString::fromLatin1(act), "tinexus", true, true, {"tinexus", "sudo"}).isEmpty());
    }

    // Power & power profiles still work cleanly
    TEST_CHECK(evaluate_rule(engine, "org.freedesktop.login1.power-off", "alice", true, true, {}) == "YES");
    TEST_CHECK(evaluate_rule(engine, "org.freedesktop.login1.reboot", "alice", true, true, {}) == "YES");
    TEST_CHECK(evaluate_rule(engine, "org.freedesktop.login1.suspend", "alice", true, true, {}) == "YES");
    TEST_CHECK(evaluate_rule(engine, "org.freedesktop.login1.hibernate", "alice", true, true, {}) == "YES");
    TEST_CHECK(evaluate_rule(engine, "net.hadess.PowerProfiles.switch-profile", "tinexus", true, true, {"tinexus"}) == "YES");

    // KI-005: *-multiple-sessions and *-ignore-inhibit MUST NOT be granted without Polkit auth
    const char* restricted_power[] = {
        "org.freedesktop.login1.power-off-multiple-sessions",
        "org.freedesktop.login1.power-off-ignore-inhibit",
        "org.freedesktop.login1.reboot-multiple-sessions",
        "org.freedesktop.login1.reboot-ignore-inhibit",
        "org.freedesktop.login1.suspend-multiple-sessions",
        "org.freedesktop.login1.suspend-ignore-inhibit",
        "org.freedesktop.login1.hibernate-multiple-sessions",
        "org.freedesktop.login1.hibernate-ignore-inhibit",
    };
    for (const char* act : restricted_power) {
        TEST_CHECK(evaluate_rule(engine, QString::fromLatin1(act), "alice", true, true, {"sudo"}).isEmpty());
    }

    // Verify narrowed NetworkManager policy rules (50-tinexus-network.rules)
    QFile netRuleFile(QStringLiteral(TINEXUS_SOURCE_DIR "/data/polkit/50-tinexus-network.rules"));
    TEST_CHECK(netRuleFile.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString netRuleText = QString::fromUtf8(netRuleFile.readAll());
    TEST_CHECK(!netRuleText.contains(QStringLiteral("\"tinexus\"")));

    QJSEngine netEngine;
    const QString netHarness = QStringLiteral(
        "var __rules = [];"
        "var polkit = { Result: { YES: 'YES', AUTH_ADMIN: 'AUTH_ADMIN' }, "
        "addRule: function(fn) { __rules.push(fn); } };"
        "function __evalPolkitRule(action, subject) {"
        "  for (var i = 0; i < __rules.length; ++i) {"
        "    var r = __rules[i](action, subject);"
        "    if (r !== undefined) return r;"
        "  }"
        "  return undefined;"
        "}\n") + netRuleText;
    QJSValue netLoadRes = netEngine.evaluate(netHarness);
    if (netLoadRes.isError()) {
        std::cerr << "Polkit NM JS error: " << netLoadRes.toString().toStdString() << "\n";
        return 1;
    }

    const char* allowed_nm[] = {
        "org.freedesktop.NetworkManager.enable-disable-wifi",
        "org.freedesktop.NetworkManager.network-control",
        "org.freedesktop.NetworkManager.wifi.scan",
        "org.freedesktop.NetworkManager.settings.modify.own"
    };
    for (const char* act : allowed_nm) {
        TEST_CHECK(evaluate_rule(netEngine, QString::fromLatin1(act), "alice", true, true, {}) == "YES");
        TEST_CHECK(evaluate_rule(netEngine, QString::fromLatin1(act), "tinexus", false, true, {"netdev", "sudo"}).isEmpty());
        TEST_CHECK(evaluate_rule(netEngine, QString::fromLatin1(act), "tinexus", true, false, {"netdev", "sudo"}).isEmpty());
    }

    const char* restricted_nm[] = {
        "org.freedesktop.NetworkManager.settings.modify.system",
        "org.freedesktop.NetworkManager.settings.modify.hostname",
        "org.freedesktop.NetworkManager.settings.modify.global-dns",
        "org.freedesktop.NetworkManager.checkpoint-rollback",
        "org.freedesktop.NetworkManager.reload",
        "org.freedesktop.NetworkManager.sleep-wake"
    };
    for (const char* act : restricted_nm) {
        TEST_CHECK(evaluate_rule(netEngine, QString::fromLatin1(act), "alice", true, true, {}).isEmpty());
    }

    std::cout << "[PASS] unit_test_polkit_rules\n";
    return 0;
}
