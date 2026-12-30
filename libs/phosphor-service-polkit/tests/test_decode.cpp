// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Decode unit test for phosphor-service-polkit (milestone 7). The agent's
// register / request / PAM lifecycle needs a live polkitd to exercise (covered
// by the CLI demo in milestone 6), but the pure transformation it applies to
// polkit's request data is testable in isolation: this constructs real
// PolkitQt1::Details + Identity values and asserts they decode into the plain Qt
// types AuthRequest exposes.

// Before the headers of Qt: a header of GIO has a member `signals`, which is a
// keyword of Qt.
#include <polkit/polkit.h>

#include "polkitdecode.h"

#include <polkitqt1-details.h>
#include <polkitqt1-identity.h>

#include <QStringList>
#include <QTest>
#include <QVariantMap>

#include <dlfcn.h>

using namespace PhosphorServicePolkit;

namespace {
/// The last text that polkit gave for an identity, until something frees it.
void* s_text = nullptr;
int s_texts = 0;
} // namespace

// These take the place of the functions of polkit and GLib in this program.
extern "C" __attribute__((visibility("default"))) gchar* polkit_identity_to_string(PolkitIdentity* identity)
{
    static const auto real =
        reinterpret_cast<gchar* (*)(PolkitIdentity*)>(::dlsym(RTLD_NEXT, "polkit_identity_to_string"));
    gchar* const text = real(identity);
    s_text = text;
    ++s_texts;
    return text;
}

#undef g_free
extern "C" __attribute__((visibility("default"))) void g_free(gpointer memory)
{
    static const auto real = reinterpret_cast<void (*)(gpointer)>(::dlsym(RTLD_NEXT, "g_free"));
    if (memory && memory == s_text) {
        s_text = nullptr;
    }
    real(memory);
}

class PolkitDecodeTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void detailsDecodeToVariantMap();
    void emptyDetailsDecodeToEmptyMap();
    void identitiesDecodeToDisplayStrings();
    void emptyIdentitiesDecodeToEmptyList();
};

void PolkitDecodeTest::detailsDecodeToVariantMap()
{
    PolkitQt1::Details details;
    details.insert(QStringLiteral("polkit.message"), QStringLiteral("Authentication is required"));
    details.insert(QStringLiteral("org.example.path"), QStringLiteral("/usr/bin/thing"));

    const QVariantMap map = detail::detailsToMap(details);
    QCOMPARE(map.size(), 2);
    QCOMPARE(map.value(QStringLiteral("polkit.message")).toString(), QStringLiteral("Authentication is required"));
    QCOMPARE(map.value(QStringLiteral("org.example.path")).toString(), QStringLiteral("/usr/bin/thing"));
}

void PolkitDecodeTest::emptyDetailsDecodeToEmptyMap()
{
    const PolkitQt1::Details details;
    QVERIFY(detail::detailsToMap(details).isEmpty());
}

void PolkitDecodeTest::identitiesDecodeToDisplayStrings()
{
    // uid 0 always exists, so its identity is valid and toString() is non-empty
    // (e.g. "unix-user:0" / "unix-user:root").
    PolkitQt1::Identity::List identities;
    // UnixUserIdentity(uid_t) of polkit-qt keeps a reference too many.
    PolkitIdentity* const user = polkit_unix_user_new(0);
    identities << PolkitQt1::Identity(user);
    g_object_unref(user);

    const QStringList names = detail::identityNames(identities);
    QCOMPARE(names.size(), 1);
    // toString() is "unix-user:<uid>" for a UnixUserIdentity across polkit-qt6
    // versions; assert the stable prefix (not the NSS-dependent name form) plus a
    // non-empty uid suffix, so a bare "unix-user:" could not pass.
    QVERIFY(names.at(0).startsWith(QStringLiteral("unix-user:")));
    QVERIFY(names.at(0).size() > QStringLiteral("unix-user:").size());
    // polkit gives the text to its caller, who frees it.
    QCOMPARE(s_texts, 1);
    QVERIFY(!s_text);
}

void PolkitDecodeTest::emptyIdentitiesDecodeToEmptyList()
{
    const PolkitQt1::Identity::List identities;
    QVERIFY(detail::identityNames(identities).isEmpty());
}

QTEST_GUILESS_MAIN(PolkitDecodeTest)
#include "test_decode.moc"
