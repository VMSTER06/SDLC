#include "window.h"
#include <QtNetwork>
#include <QtTest>
#include <future>
#include <random>
#include <thread>

namespace murik {
static void ensure(bool condition, const QString &s) {
    if (!condition)
        throw Error(s);
}
static const QString wifiId = "{11111111-1111-1111-1111-111111111111}",
                     lanId = "{22222222-2222-2222-2222-222222222222}";
static Adapter wifi(bool up = true) {
    return {wifiId, "Wi-Fi", "fixture wifi", "10.0.0.2", "10.0.0.1", "test ssid", 7, 20, up, up};
}
static Adapter lan(bool up = true) {
    return {lanId, "Ethernet", "fixture lan", "10.1.0.2", "10.1.0.1", "test ethernet", 8, 10,
            up,    up};
}
static Preferences settings() {
    Preferences p;
    p.profile = profiles()[1].name;
    p.autoConnect = true;
    p.adapterGuid = wifiId;
    return p;
}
struct FakeNetwork final : Network {
    std::vector<Adapter> all{wifi()};
    QMap<QString, QStringList> servers{{wifiId, {"10.0.0.53"}}, {lanId, {"10.1.0.53"}}};
    QMap<QString, bool> six{{wifiId, true}, {lanId, true}};
    QMap<QString, Doh> doh;
    QString global = "no";
    int mutations = 0;
    bool failIpv6 = false, failRestore = false;
    std::function<void()> afterDns;
    bool supportsDoh() const override {
        return true;
    }
    std::vector<Adapter> adapters() override {
        return all;
    }
    QStringList dns(const QString &g) override {
        return servers.value(guidKey(g));
    }
    bool ipv6(const Adapter &a) override {
        return six.value(guidKey(a.guid));
    }
    void setDns(const Adapter &a, const QStringList &s, bool automatic) override {
        mutations++;
        if (failRestore && (automatic || s == QStringList{"10.0.0.53"}))
            throw Error("Fixture restore failure");
        servers[guidKey(a.guid)] = automatic ? QStringList{} : s;
        if (afterDns)
            afterDns();
    }
    void setIpv6(const Adapter &a, bool enabled) override {
        mutations++;
        if (failIpv6) {
            failIpv6 = false;
            throw Error("Fixture binding failure");
        }
        six[guidKey(a.guid)] = enabled;
    }
    Doh captureDoh(const QString &s) override {
        return doh.value(s, {s});
    }
    void setDoh(const Doh &d) override {
        mutations++;
        if (d.had)
            doh[d.address] = d;
        else
            doh.remove(d.address);
    }
    QString globalDoh() override {
        return global;
    }
    void setGlobalDoh(const QString &g) override {
        mutations++;
        global = g;
    }
    void flush() override {}
};
struct FakeProbe final : Probe {
    bool works = true;
    QStringList requests;
    std::mutex mutex;
    ProbeReply check(const Profile &p, bool, bool https, const QString &, const Cancel &c,
                     qint64) override {
        checkCancel(c);
        {
            std::lock_guard lock(mutex);
            requests.append(p.addresses);
        }
        return {p.addresses.front(),
                {"203.0.113.7"},
                2,
                3,
                works,
                works && https,
                works ? QString() : QString("Fixture offline")};
    }
};
static Cancel token() {
    return std::make_shared<std::atomic_bool>(false);
}
static QByteArray answer(const QByteArray &q) {
    auto b = q;
    b[2] = char(0x81);
    b[3] = char(0x80);
    b[7] = 1;
    b.append(QByteArray::fromHex("c00c000100010000003c0004cb007107"));
    return b;
}
QStringList runCoreTests() {
    QStringList passed;
    auto test = [&](const QString &name, auto fn) {
        try {
            fn();
            passed << name;
        } catch (const std::exception &e) {
            throw Error(name + ": " + message(e));
        }
    };
    test("Catalog and canonical GUID compatibility", [] {
        ensure(profiles().size() == 15, "Profile count");
        ensure(guidKey("11111111-1111-1111-1111-111111111111") == wifiId, "GUID normalization");
        ensure(guidKey("../pending").isEmpty(), "Path traversal GUID");
    });
    test("C# preferences, null collections, unknown profile and independent copies", [] {
        auto p = settings();
        p.dark = true;
        p.startMinimized = false;
        p.excluded = {profiles()[2].name};
        p.preferred[p.profile] = profiles()[1].addresses[1];
        auto j = p.json();
        auto round = Preferences::fromJson(j);
        ensure(round.dark && !round.startMinimized && round.preferred == p.preferred,
               "Preference compatibility");
        round.excluded.clear();
        ensure(p.excluded.size() == 1, "Shared exclusions");
        j["Profile"] = "unknown";
        j["ExcludedProfiles"] = QJsonValue(QJsonValue::Null);
        j["PreferredServers"] = QJsonValue(QJsonValue::Null);
        auto clean = Preferences::fromJson(j);
        ensure(!clean.autoConnect && clean.excluded.isEmpty() && clean.preferred.isEmpty(),
               "Corrupt preferences");
    });
    test("Atomic JSON replacement, failed write, Cyrillic paths", [] {
        QTemporaryDir dir;
        Storage s(dir.path() + "/Копия с пробелами");
        auto p = settings();
        s.save(p);
        p.dark = true;
        s.save(p);
        ensure(s.preferences().dark, "Atomic replacement");
        ensure(QFileInfo::exists(s.root + "/preferences.json.previous"), "Previous copy missing");
        bool blocked = false;
        try {
            Storage::write(s.root, {{"bad", true}});
        } catch (const Error &) {
            blocked = true;
        }
        ensure(blocked && s.preferences().dark, "Failed write destroyed existing file");
    });
    test("Recovery-only state and corrupt primary fallback", [] {
        QTemporaryDir dir;
        Storage s(dir.path());
        State state;
        Backup b{wifiId, "Wi-Fi", true, true, {"10.0.0.53"}, true};
        state.adapters = {b};
        state.active = true;
        state.guid = wifiId;
        state.profile = profiles()[0].name;
        s.save(state);
        QFile f(s.root + "/connection-state.json");
        ensure(f.open(QIODevice::WriteOnly), "Fixture write failed");
        f.write("{");
        f.close();
        ensure(s.state().adapters[0].servers == b.servers, "Recovery lost");
        QFile::remove(s.root + "/connection-state.json");
        ensure(s.state().active, "Recovery-only missing");
    });
    test("Incomplete/ambiguous originals fail closed", [] {
        for (auto j : {QJsonObject{}, QJsonObject{{"Version", 2},
                                                  {"Active", true},
                                                  {"Adapters", QJsonArray{}},
                                                  {"DohEntries", QJsonArray{}}}}) {
            bool blocked = false;
            try {
                State::fromJson(j);
            } catch (const Error &) {
                blocked = true;
            }
            ensure(blocked, "Incomplete state accepted");
        }
        State s;
        s.adapters = {{wifiId, "Wi-Fi", true, false, {"10.0.0.53"}, true},
                      {wifiId, "Wi-Fi", true, false, {"10.0.0.53"}, true}};
        bool blocked = false;
        try {
            s.validate();
        } catch (const Error &) {
            blocked = true;
        }
        ensure(blocked, "Duplicate GUID accepted");
    });
    test("Originals saved before mutation, connect/reconnect/disconnect", [] {
        QTemporaryDir dir;
        Storage s(dir.path());
        FakeNetwork n;
        FakeProbe p;
        Engine e(s, n, p);
        auto pref = settings();
        n.afterDns = [&]() {
            ensure(s.state().adapters.front().servers == QStringList{"10.0.0.53"},
                   "Original not durable before mutation");
        };
        e.connect(wifi(), pref, token());
        e.connect(wifi(), pref, token());
        ensure(s.state().adapters.size() == 1 &&
                   s.state().adapters.front().servers == QStringList{"10.0.0.53"},
               "Reconnect recaptured modified DNS");
        n.afterDns = {};
        e.restore();
        ensure(n.servers[wifiId] == QStringList{"10.0.0.53"} && n.six[wifiId] && n.global == "no" &&
                   s.state().adapters.empty(),
               "Incomplete restoration");
        e.restore();
    });
    test("Failed probe makes zero mutations", [] {
        QTemporaryDir dir;
        Storage s(dir.path());
        FakeNetwork n;
        FakeProbe p;
        p.works = false;
        Engine e(s, n, p);
        auto pref = settings();
        bool blocked = false;
        try {
            e.connect(wifi(), pref, token());
        } catch (const Error &) {
            blocked = true;
        }
        ensure(blocked && n.mutations == 0 && !QFileInfo::exists(s.root + "/connection-state.json"),
               "Offline preflight modified settings");
    });
    test("Partial apply rolls back and retains originals", [] {
        QTemporaryDir dir;
        Storage s(dir.path());
        FakeNetwork n;
        n.failIpv6 = true;
        FakeProbe p;
        Engine e(s, n, p);
        auto pref = settings();
        bool failed = false;
        try {
            e.connect(wifi(), pref, token());
        } catch (const Error &) {
            failed = true;
        }
        ensure(failed && n.servers[wifiId] == QStringList{"10.0.0.53"} && n.global == "no" &&
                   !s.state().active,
               "Rollback incomplete");
        ensure(s.state().adapters.front().servers == QStringList{"10.0.0.53"},
               "Lost original on rollback");
    });
    test("Exact endpoint, strict DoH, fallback and IPv6 drift", [] {
        QTemporaryDir dir;
        Storage s(dir.path());
        FakeNetwork n;
        FakeProbe p;
        Engine e(s, n, p);
        auto pref = settings();
        pref.preferred[pref.profile] = profiles()[1].addresses[1];
        e.connect(wifi(), pref, token());
        ensure(e.configured(wifi(), pref), "Configured false");
        n.servers[wifiId] = {profiles()[1].addresses[0]};
        ensure(!e.configured(wifi(), pref), "Wrong endpoint accepted");
        n.servers[wifiId] = {pref.preferred[pref.profile]};
        n.doh[n.servers[wifiId].front()].fallback = true;
        ensure(!e.configured(wifi(), pref), "Plaintext fallback accepted");
        n.doh[n.servers[wifiId].front()].fallback = false;
        n.six[wifiId] = true;
        ensure(!e.configured(wifi(), pref), "IPv6 drift accepted");
    });
    test("Absent adapters retain shared DoH until return", [] {
        QTemporaryDir dir;
        Storage s(dir.path());
        FakeNetwork n;
        FakeProbe p;
        Engine e(s, n, p);
        auto pref = settings();
        e.connect(wifi(), pref, token());
        n.all.clear();
        e.restore();
        ensure(!s.state().active && s.state().adapters.size() == 1 &&
                   s.state().global.has_value() && n.global == "yes",
               "Absent adapter lost originals/DoH");
        n.all = {wifi()};
        e.restore();
        ensure(s.state().adapters.empty() && !s.state().global && n.global == "no",
               "Returned adapter did not restore");
    });
    test("Adapter switch restores previous and preserves both originals", [] {
        QTemporaryDir dir;
        Storage s(dir.path());
        FakeNetwork n;
        n.all = {wifi(), lan()};
        FakeProbe p;
        Engine e(s, n, p);
        auto pref = settings();
        e.connect(wifi(), pref, token());
        e.connect(lan(), pref, token());
        ensure(n.servers[wifiId] == QStringList{"10.0.0.53"}, "Old adapter not restored");
        e.restore();
        ensure(n.servers[lanId] == QStringList{"10.1.0.53"} && s.state().adapters.empty(),
               "LAN original not restored");
    });
    test("Restore failure retains recoverable state", [] {
        QTemporaryDir dir;
        Storage s(dir.path());
        FakeNetwork n;
        FakeProbe p;
        Engine e(s, n, p);
        auto pref = settings();
        e.connect(wifi(), pref, token());
        n.failRestore = true;
        bool failed = false;
        try {
            e.restore();
        } catch (const Error &) {
            failed = true;
        }
        ensure(failed && !s.state().adapters.empty() && s.state().global.has_value(),
               "Failed restore lost copies");
        n.failRestore = false;
        e.restore();
        ensure(n.global == "no", "Restore retry failed");
    });
    test("Restart resumes actual profile and pinned server", [] {
        QTemporaryDir dir;
        Storage s(dir.path());
        FakeNetwork n;
        FakeProbe p;
        Engine e(s, n, p);
        auto pref = settings();
        pref.preferred[pref.profile] = profiles()[1].addresses[1];
        e.connect(wifi(), pref, token());
        auto stale = settings();
        stale.profile = profiles()[0].name;
        Engine restarted(s, n, p);
        restarted.read();
        auto resumed = restarted.resume(stale);
        ensure(resumed.profile == pref.profile &&
                   resumed.preferred[pref.profile] == profiles()[1].addresses[1],
               "Restart changed active endpoint");
    });
    test("Legacy recovery and pending-original import", [] {
        QTemporaryDir dir;
        Storage s(dir.path());
        auto b = Backup{wifiId, "Wi-Fi", true, true, {"10.0.0.53"}, true};
        auto legacy = b.json();
        legacy["ActiveProfile"] = profiles()[1].name;
        legacy["GlobalDohMode"] = "no";
        legacy["DohEntries"] = QJsonArray{};
        Storage::write(s.root + "/backup.json.recovery", legacy);
        ensure(s.state().adapters.front().servers == b.servers, "Recovery legacy missing");
        QFile::remove(s.root + "/backup.json.recovery");
        Storage::write(s.root + "/pending/11111111-1111-1111-1111-111111111111.json", legacy);
        FakeNetwork n;
        n.servers[wifiId] = {profiles()[0].addresses[0]};
        n.global = "yes";
        FakeProbe p;
        Engine e(s, n, p);
        auto pref = settings();
        e.connect(wifi(), pref, token());
        ensure(s.state().global == std::optional<QString>("no") &&
                   s.state().adapters.front().servers == b.servers,
               "Pending original recaptured");
        e.restore();
        ensure(n.servers[wifiId] == b.servers && n.global == "no", "Pending restore failed");
    });
    test("Cancellation before apply changes nothing", [] {
        QTemporaryDir dir;
        Storage s(dir.path());
        FakeNetwork n;
        FakeProbe p;
        Engine e(s, n, p);
        auto pref = settings();
        auto c = token();
        c->store(true);
        bool stopped = false;
        try {
            e.connect(wifi(), pref, c);
        } catch (const Canceled &) {
            stopped = true;
        }
        ensure(stopped && n.mutations == 0, "Cancel modified DNS");
    });
    test("Pending rollback retains applied original for later restoration", [] {
        QTemporaryDir dir;
        Storage s(dir.path());
        auto original = Backup{wifiId, "Wi-Fi", true, true, {"10.0.0.53"}, true};
        auto legacy = original.json();
        legacy["GlobalDohMode"] = "no";
        legacy["DohEntries"] = QJsonArray{};
        Storage::write(s.root + "/pending/11111111-1111-1111-1111-111111111111.json", legacy);
        FakeNetwork n;
        n.servers[wifiId] = {profiles()[0].addresses[0]};
        n.global = "yes";
        n.failIpv6 = true;
        FakeProbe p;
        Engine e(s, n, p);
        auto pref = settings();
        bool failed = false;
        try {
            e.connect(wifi(), pref, token());
        } catch (const Error &) {
            failed = true;
        }
        ensure(failed && s.state().adapters.front().applied,
               "Imported pending was marked restored");
        e.restore();
        ensure(n.servers[wifiId] == original.servers && n.global == "no",
               "Pending rollback lost real originals");
    });
    test("Cancel during apply serializes subsequent restore", [] {
        QTemporaryDir dir;
        Storage s(dir.path());
        FakeNetwork n;
        FakeProbe p;
        Engine e(s, n, p);
        auto pref = settings();
        auto c = token();
        std::promise<void> entered, release;
        auto allow = release.get_future().share();
        std::atomic_bool once = false;
        n.afterDns = [&]() {
            if (!once.exchange(true)) {
                entered.set_value();
                allow.wait();
            }
        };
        auto applying =
            std::async(std::launch::async, [&]() { return e.connect(wifi(), pref, c); });
        ensure(entered.get_future().wait_for(std::chrono::seconds(3)) == std::future_status::ready,
               "Apply timeout");
        c->store(true);
        auto restoring = std::async(std::launch::async, [&]() { return e.restore(); });
        ensure(restoring.wait_for(std::chrono::milliseconds(50)) == std::future_status::timeout,
               "Restore interleaved apply");
        release.set_value();
        applying.get();
        restoring.get();
        ensure(n.servers[wifiId] == QStringList{"10.0.0.53"} && s.state().adapters.empty(),
               "Cancel/apply race lost original");
    });
    test("Network recovery debounce, backoff and manual stop", [] {
        Policy p;
        auto pref = settings();
        p.arm(pref, 0);
        ensure(p.evaluate({}, false, 0).action == AutoAction::WaitingNetwork, "Offline startup");
        ensure(p.evaluate({wifi()}, false, 100).action == AutoAction::WaitingStable, "No debounce");
        ensure(p.evaluate({wifi()}, false, 3200).action == AutoAction::Connect, "No reconnect");
        p.succeeded(wifi(), 3200);
        ensure(p.evaluate({wifi()}, true, 4000).action == AutoAction::None, "Own DNS event loop");
        p.failed(5000);
        ensure(p.evaluate({wifi()}, false, 6000).action == AutoAction::WaitingStable, "No backoff");
        p.stop();
        ensure(p.evaluate({lan()}, false, 999999).action == AutoAction::None,
               "Manual stop restarted");
    });
    test("Pinned selection survives network/option/exclusion changes", [] {
        Policy p;
        auto pref = settings();
        pref.preferred[pref.profile] = profiles()[1].addresses[1];
        p.arm(pref, 0);
        p.evaluate({wifi()}, false, 0);
        p.succeeded(wifi(), 3000);
        auto changed = pref;
        changed.profile = profiles()[0].name;
        changed.excluded << pref.profile;
        p.update(changed, 4000);
        ensure(p.settings.profile == pref.profile &&
                   p.settings.preferred[pref.profile] == pref.preferred[pref.profile],
               "Options changed selected DNS");
        ensure(p.evaluate({wifi()}, true, 5000).action == AutoAction::None,
               "Options forced reconnect");
        p.evaluate({lan()}, false, 6000);
        ensure(p.evaluate({lan()}, false, 9001).action == AutoAction::Connect &&
                   p.settings.profile == pref.profile,
               "Network change changed DNS");
    });
    test("Disabled reconnect and fixed adapter respected", [] {
        auto pref = settings();
        pref.autoReconnect = false;
        pref.followNetwork = false;
        Policy p;
        p.arm(pref, 0);
        ensure(!p.choose({lan()}), "Fixed adapter ignored");
        p.evaluate({wifi()}, false, 0);
        p.succeeded(wifi(), 3000);
        ensure(p.evaluate({wifi()}, false, 5000).action == AutoAction::None,
               "Disabled reconnect ignored");
    });
    test("DNS wire question, compressed records and case", [] {
        auto q = dnsQuery(0x1234, "chatgpt.com");
        auto a = answer(q);
        ensure(dnsReply(a, 0x1234, "CHATGPT.COM") == QStringList{"203.0.113.7"},
               "Valid compressed DNS failed");
        a[13] = 'C';
        ensure(!dnsReply(a, 0x1234, "chatgpt.com").isEmpty(), "Case-only DNS rejected");
    });
    test("DNS rejects wrong question, IDs, loops, malformed labels", [] {
        auto q = dnsQuery(42, "chatgpt.com");
        auto valid = answer(q);
        for (int mode = 0; mode < 5; mode++) {
            auto b = valid;
            if (mode == 0)
                b[0] = 99;
            if (mode == 1)
                b[13] = 'x';
            if (mode == 2) {
                b[12] = char(0xc0);
                b[13] = 12;
            }
            if (mode == 3)
                b[2] = 0;
            if (mode == 4)
                b[12] = 64;
            bool rejected = false;
            try {
                dnsReply(b, 42, "chatgpt.com");
            } catch (const Error &) {
                rejected = true;
            }
            ensure(rejected, "Malformed DNS accepted");
        }
        bool rejected = false;
        try {
            dnsQuery(1, "a..test");
        } catch (const Error &) {
            rejected = true;
        }
        ensure(rejected, "Invalid query accepted");
    });
    test("Unrecoverable backups block every network mutation", [] {
        QTemporaryDir dir;
        Storage s(dir.path());
        Storage::write(s.root + "/connection-state.json", {});
        Storage::write(s.root + "/connection-state.json.recovery", {});
        FakeNetwork n;
        FakeProbe p;
        Engine e(s, n, p);
        auto pref = settings();
        bool failed = false;
        try {
            e.connect(wifi(), pref, token());
        } catch (const Error &) {
            failed = true;
        }
        ensure(failed && n.mutations == 0, "Lost originals allowed network changes");
        ensure(QFileInfo::exists(s.root + "/connection-state.json"), "Bad originals were deleted");
    });
    test("20000 malformed DNS packets are bounded", [] {
        std::mt19937 rng(51328);
        for (int i = 0; i < 20000; i++) {
            QByteArray b(static_cast<qsizetype>(rng() % 260), 0);
            for (auto &c : b)
                c = static_cast<char>(rng());
            if (b.size() >= 12 && i % 2 == 0) {
                b[0] = 9;
                b[1] = 9;
                b[2] = char(0x81);
                b[4] = 0;
                b[5] = 1;
            }
            try {
                dnsReply(b, 0x0909, "chatgpt.com");
            } catch (const Error &) {
            }
        }
    });
    test("Real stalled TLS cancellation returns promptly", [] {
        QTcpServer stalled;
        ensure(stalled.listen(QHostAddress::LocalHost, 0), "Local fixture port");
        auto c = token();
        auto port = stalled.serverPort();
        std::thread trigger([c]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            c->store(true);
        });
        auto start = clockMs();
        bool canceled = false;
        try {
            pinnedHttp("127.0.0.1", QUrl("https://fixture.test:" + QString::number(port) + "/"), {},
                       "text/plain", 128, c, start + 3000);
        } catch (const Canceled &) {
            canceled = true;
        } catch (const Error &) {
        }
        trigger.join();
        ensure(canceled && clockMs() - start < 1500, "TLS cancellation hung");
    });
    test("Parallel benchmark gates HTTPS and honors exclusions", [] {
        QTemporaryDir dir;
        Storage s(dir.path());
        FakeProbe p;
        Benchmarks b{s, p};
        auto pref = settings();
        for (const auto &f : profiles())
            if (f.name != profiles()[0].name && f.name != profiles()[1].name)
                pref.excluded << f.name;
        std::atomic_int calls = 0, active = 0, maximum = 0;
        b.measureOverride = [&](const Profile &f, const QString &ip, bool, const Cancel &, qint64) {
            calls++;
            int current = ++active;
            int old = maximum.load();
            while (current > old && !maximum.compare_exchange_weak(old, current)) {
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            active--;
            Measurement m;
            m.profile = f.name;
            m.server = ip;
            m.dnsOk = m.chatOk = true;
            m.claudeOk = f.name != profiles()[0].name;
            m.dns = 2;
            m.chat = 3;
            m.claude = m.claudeOk ? std::optional<double>(4) : std::nullopt;
            return m;
        };
        auto run = b.run(wifi(), pref, true, token());
        ensure(calls == 3 && maximum > 1 && run.best == QStringList{profiles()[1].name},
               "Benchmark exclusions/concurrency/HTTPS gating");
        b.remember(run);
        ensure(b.remembered(wifi())->best == run.best && !b.remembered(lan()),
               "Network history leaked");
        auto outage = run;
        outage.best.clear();
        b.remember(outage);
        ensure(!b.remembered(wifi())->savedBest.isEmpty(), "Outage erased best history");
    });
    test("Corrupt benchmark history cannot block new result", [] {
        QTemporaryDir dir;
        Storage s(dir.path());
        FakeProbe p;
        Benchmarks b{s, p};
        Storage::write(s.root + "/benchmarks.json", {{"Networks", QJsonValue(QJsonValue::Null)}});
        BenchmarkRun r;
        r.network = wifi().networkKey();
        r.best = {profiles()[1].name};
        b.remember(r);
        ensure(b.remembered(wifi())->best == r.best, "Corrupt history blocked save");
    });
    test("Invalid/overflow metrics and foreign endpoints excluded", [] {
        Measurement m;
        m.profile = profiles()[0].name;
        m.server = profiles()[0].addresses[0];
        m.dnsOk = m.chatOk = m.claudeOk = true;
        m.dns = 1;
        m.chat = 1;
        m.claude = 1;
        ensure(m.usable(), "Valid metrics rejected");
        m.chat = std::numeric_limits<double>::infinity();
        ensure(!m.usable(), "Infinity accepted");
        m.chat = 1;
        m.server = "127.0.0.1";
        ensure(!m.usable(), "Foreign endpoint accepted");
    });
    return passed;
}
int runTrayProcessTest(const QString &result) {
    QTemporaryDir directory;
    Storage store(directory.path());
    FakeNetwork network;
    FakeProbe probe;
    Window window(store, network, probe, false, false);
    window.show();
    qApp->setProperty("selfTest", false);
    QTimer timer;
    timer.setInterval(10);
    auto deadline = clockMs() + 15000;
    int stage = 0;
    qint64 minimizedAt = 0;
    QObject::connect(&timer, &QTimer::timeout, &window, [&]() {
        try {
            if (clockMs() > deadline)
                throw Error("Tray process test timeout");
            if (!window.ready() || !window.idle())
                return;
            if (stage == 0) {
                window.minimizeToTray();
                ensure(!window.isVisible(), "Tray button left window visible");
                window.openWindow();
                window.showMinimized();
                stage = 1;
                minimizedAt = clockMs();
                return;
            }
            if (window.isVisible() && clockMs() - minimizedAt < 1500)
                return;
            ensure(!window.isVisible() && window.tray.isVisible(), "Native minimize lost tray");
            window.openWindow();
            window.close();
            ensure(!window.isVisible(), "Close did not hide to tray");
            timer.stop();
            window.openWindow();
            window.exitApp();
        } catch (const std::exception &e) {
            timer.stop();
            Storage::write(result, {{"Ok", false}, {"Error", message(e)}});
            qApp->exit(1);
        }
    });
    timer.start();
    int code = qApp->exec();
    if (code == 0) {
        ensure(network.mutations == 0 && !window.tray.isVisible(),
               "Tray exit mutated network or left icon");
        Storage::write(result,
                       {{"Ok", true}, {"NativeEventLoopExit", true}, {"NetworkMutations", 0}});
    }
    return code;
}
QStringList runInterfaceTests() {
    QTemporaryDir dir;
    Storage store(dir.path());
    FakeNetwork network;
    FakeProbe probe;
    Window window(store, network, probe, true, false);
    window.show();
    QElapsedTimer limit;
    limit.start();
    while (!window.ready() && limit.elapsed() < 8000) {
        QApplication::processEvents();
        QTest::qWait(5);
    }
    ensure(window.ready() && window.idle(), "UI initialization");
    ensure(!window.results->isVisible(), "DNS list leaked onto home");
    ensure(window.dotFamily == "Murik Dot" && !window.windowIcon().isNull(),
           "Embedded font/icon missing");
    window.showPage(true);
    ensure(window.results->isVisible() && window.profileBox->isVisible(), "DNS settings missing");
    window.showSection(true);
    QApplication::processEvents();
    ensure(window.darkTheme->isVisible() && !window.results->isVisible(), "Settings overlap");
    window.optionsScroll->ensureWidgetVisible(window.ipv4Only);
    ensure(window.optionsScroll->verticalScrollBar()->maximum() > 0,
           "Settings scroll not available");
    window.optionsScroll->ensureWidgetVisible(window.darkTheme);
    QApplication::processEvents();
    QTest::mouseClick(window.darkTheme, Qt::LeftButton, Qt::NoModifier,
                      QPoint(window.darkTheme->width() - 25, 30));
    ensure(window.preferences.dark, "Click on visible right-hand switch was ignored");
    QTest::mouseClick(window.darkTheme, Qt::LeftButton, Qt::NoModifier, QPoint(15, 20));
    ensure(!window.preferences.dark, "Click on settings label was ignored");
    window.darkTheme->setChecked(true);
    QApplication::processEvents();
    ensure(window.preferences.dark && window.colors.canvas == QColor("#101110"),
           "Dark theme switch");
    for (int r = 0; r < window.results->rowCount(); r++)
        for (int c = 0; c < 7; c++)
            ensure(window.results->item(r, c)->background().color() == window.colors.canvas &&
                       window.results->item(r, c)->foreground().color() == window.colors.text,
                   "Stale table theme");
    window.darkTheme->setChecked(false);
    window.showPage(false);
    window.resize(window.minimumSize());
    QApplication::processEvents();
    ensure(window.best->width() >= 350 && window.best->height() >= 50 &&
               window.disconnect->isVisible(),
           "Minimum-size controls clipped");
    ensure(network.mutations == 0 && !QFileInfo::exists(store.root + "/preferences.json"),
           "Preview changed system/preferences");
    window.timer.stop();
    int queuedCalls = 0;
    window.polling = true;
    window.perform("queued-fixture", [&](Work &, const Cancel &) { ++queuedCalls; });
    ensure(bool(window.afterPoll) && !window.busy && !window.best->isEnabled(),
           "Click during network poll was dropped or ran concurrently");
    window.pollWatcher.setFuture(QtConcurrent::run([] { return Work{}; }));
    limit.restart();
    while ((!window.idle() || window.afterPoll || queuedCalls == 0) && limit.elapsed() < 8000) {
        QApplication::processEvents();
        QTest::qWait(5);
    }
    ensure(queuedCalls == 1 && window.idle() && !window.afterPoll,
           "Deferred click did not run exactly once");
    window.exiting = true;
    window.close();
    for (auto pair : {std::pair{false, true}, std::pair{true, true}, std::pair{true, false}}) {
        QTemporaryDir root;
        Storage storage(root.path());
        Preferences pref;
        pref.startMinimized = pair.second;
        pref.autoReconnect = false;
        storage.save(pref);
        Window trayWindow(storage, network, probe, false, pair.first);
        if (!(pair.first && pair.second))
            trayWindow.show();
        limit.restart();
        while (!trayWindow.ready() && limit.elapsed() < 8000) {
            QApplication::processEvents();
            QTest::qWait(5);
        }
        ensure(trayWindow.ready(), "Tray UI initialization");
        ensure(!QFileInfo::exists(storage.root + "/preferences.json.previous"),
               "Startup/theme wrote preferences without user action");
        ensure(trayWindow.isVisible() != bool(pair.first && pair.second),
               "Hidden startup behavior");
        trayWindow.showPage(true);
        trayWindow.showSection(false);
        QApplication::processEvents();
        int row = 0;
        auto item = trayWindow.results->item(row, 6);
        auto profileName = trayWindow.results->item(row, 0)->data(Qt::UserRole).toString();
        auto point = trayWindow.results->visualItemRect(item).center();
        bool wasExcluded = item->checkState() == Qt::Checked;
        QTest::mouseClick(trayWindow.results->viewport(), Qt::LeftButton, Qt::NoModifier, point);
        ensure((item->checkState() == Qt::Checked) != wasExcluded &&
                   storage.preferences().excluded.contains(profileName) != wasExcluded,
               "Centered exclusion checkbox did not persist mouse click");
        QTest::mouseClick(trayWindow.results->viewport(), Qt::LeftButton, Qt::NoModifier, point);
        ensure(storage.preferences().excluded.contains(profileName) == wasExcluded,
               "Second exclusion click did not restore value");
        auto targetItem = trayWindow.results->item(1, 0);
        QTest::mouseClick(trayWindow.results->viewport(), Qt::LeftButton, Qt::NoModifier,
                          trayWindow.results->visualItemRect(targetItem).center());
        ensure(trayWindow.profileBox->currentText() == targetItem->data(Qt::UserRole).toString(),
               "Click on DNS row did not select manual target");
        trayWindow.timer.stop();
        trayWindow.polling = true;
        trayWindow.perform("canceled-fixture", [&](Work &, const Cancel &) { ++queuedCalls; });
        trayWindow.restore();
        ensure(!trayWindow.afterPoll && trayWindow.disconnecting,
               "Disconnect did not cancel queued click");
        trayWindow.pollWatcher.setFuture(QtConcurrent::run([] { return Work{}; }));
        limit.restart();
        while ((!trayWindow.idle() || trayWindow.disconnecting) && limit.elapsed() < 8000) {
            QApplication::processEvents();
            QTest::qWait(5);
        }
        ensure(queuedCalls == 1 && trayWindow.idle() && !trayWindow.disconnecting,
               "Queued operation ran after disconnect");
        trayWindow.openWindow();
        trayWindow.minimizeToTray();
        ensure(!trayWindow.isVisible() && trayWindow.tray.isVisible(), "Minimize to tray");
        trayWindow.openWindow();
        trayWindow.close();
        ensure(!trayWindow.isVisible() && trayWindow.tray.isVisible(), "Close to tray");
        trayWindow.openWindow();
        trayWindow.exitApp();
        ensure(!trayWindow.tray.isVisible(), "Tray exit");
    }
    ensure(network.mutations == 0, "Tray changed network");
    {
        QTemporaryDir manualRoot;
        Storage manualStore(manualRoot.path());
        FakeNetwork manualNetwork;
        FakeProbe manualProbe;
        auto pref = settings();
        pref.autoConnect = false;
        pref.autoReconnect = false;
        pref.excluded = {profiles()[2].name};
        manualStore.save(pref);
        Window manualWindow(manualStore, manualNetwork, manualProbe, false, false);
        manualWindow.show();
        limit.restart();
        while (!manualWindow.ready() && limit.elapsed() < 8000) {
            QApplication::processEvents();
            QTest::qWait(5);
        }
        manualWindow.timer.stop();
        manualWindow.showPage(true);
        manualWindow.showSection(false);
        manualWindow.profileBox->setCurrentText(profiles()[2].name);
        QApplication::processEvents();
        QTest::mouseClick(manualWindow.manual, Qt::LeftButton);
        limit.restart();
        while (!manualWindow.idle() && limit.elapsed() < 8000) {
            QApplication::processEvents();
            QTest::qWait(5);
        }
        ensure(manualWindow.state.active && manualWindow.state.profile == profiles()[2].name &&
                   manualStore.preferences().profile == profiles()[2].name,
               "Manual connect did not use explicit excluded profile");
        manualWindow.restore();
        limit.restart();
        while ((!manualWindow.idle() || manualWindow.disconnecting) && limit.elapsed() < 8000) {
            QApplication::processEvents();
            QTest::qWait(5);
        }
        ensure(manualNetwork.servers.value(wifiId) == QStringList{"10.0.0.53"},
               "Manual connection did not restore original DNS");
        manualWindow.exitApp();
    }
    return {"UI: native startup, font/icon, settings navigation, scroll, light/dark table, minimum "
            "window, zero mutations",
            "UI: optional hidden startup, minimize/close to tray, restore and exit",
            "UI: click during network poll queued exactly once; disconnect cancels queued work",
            "UI: real mouse clicks on switch, centered exclusion, persisted exclusion and manual "
            "DNS row"};
}
} // namespace murik
