#include "core.h"
#include <QtNetwork/QHostAddress>
#include <algorithm>
#include <cmath>
#include <future>
#include <limits>

namespace murik {
void checkCancel(const Cancel &c) {
    if (c && c->load())
        throw Canceled();
}
QString message(const std::exception &e) {
    return QString::fromUtf8(e.what());
}
QString guidKey(const QString &s) {
    QUuid id(s);
    return id.isNull() ? QString() : id.toString(QUuid::WithBraces).toLower();
}
bool ipv4(const QString &s) {
    QHostAddress ip(s);
    return ip.protocol() == QAbstractSocket::IPv4Protocol;
}
QJsonValue field(const QJsonObject &o, const QString &k) {
    for (auto i = o.begin(); i != o.end(); ++i)
        if (i.key().compare(k, Qt::CaseInsensitive) == 0)
            return i.value();
    return {};
}
QString str(const QJsonObject &o, const QString &k, const QString &fallback) {
    auto v = field(o, k);
    return v.isString() ? v.toString() : fallback;
}
bool boolean(const QJsonObject &o, const QString &k, bool fallback) {
    auto v = field(o, k);
    return v.isBool() ? v.toBool() : fallback;
}
QStringList strings(const QJsonValue &v) {
    QStringList r;
    for (const auto &s : v.toArray())
        if (s.isString())
            r << s.toString();
    return r;
}
const std::vector<Profile> &profiles() {
    static const auto all = []() {
        QFile f(":/brand/profiles.json");
        if (!f.open(QIODevice::ReadOnly))
            throw Error("Нет списка DNS");
        std::vector<Profile> p;
        for (auto v : QJsonDocument::fromJson(f.readAll()).array()) {
            auto o = v.toObject();
            p.push_back({str(o, "Name"), strings(field(o, "Addresses")), str(o, "Doh")});
        }
        if (p.size() != 15)
            throw Error("Повреждён список DNS");
        return p;
    }();
    return all;
}
const Profile *findProfile(const QString &name) {
    for (const auto &p : profiles())
        if (p.name == name)
            return &p;
    return nullptr;
}
Preferences::Preferences() : profile(profiles().front().name) {}
Preferences Preferences::fromJson(const QJsonObject &o) {
    Preferences p;
    p.extra = o;
    p.autoConnect = boolean(o, "AutoConnect");
    p.startMinimized = boolean(o, "StartMinimized", true);
    p.dark = boolean(o, "DarkTheme");
    p.ipv4Only = boolean(o, "IPv4Only", true);
    p.autoReconnect = boolean(o, "AutoReconnect", true);
    p.followNetwork = boolean(o, "FollowNetwork", true);
    p.profile = str(o, "Profile", p.profile);
    p.adapterGuid = guidKey(str(o, "AdapterGuid"));
    if (!findProfile(p.profile)) {
        p.profile = profiles().front().name;
        p.autoConnect = false;
    }
    if (!p.followNetwork && p.adapterGuid.isEmpty())
        p.autoConnect = false;
    for (const auto &n : strings(field(o, "ExcludedProfiles")))
        if (findProfile(n) && !p.excluded.contains(n))
            p.excluded << n;
    auto preferred = field(o, "PreferredServers").toObject();
    for (auto i = preferred.begin(); i != preferred.end(); ++i)
        if (auto f = findProfile(i.key());
            f && i.value().isString() && f->contains(i.value().toString()))
            p.preferred[i.key()] = i.value().toString();
    return p;
}
QJsonObject Preferences::json() const {
    auto o = extra;
    for (auto it = o.begin(); it != o.end();) {
        static const QStringList keys = {"AutoConnect",     "StartMinimized", "DarkTheme",
                                         "IPv4Only",        "AutoReconnect",  "FollowNetwork",
                                         "Profile",         "AdapterGuid",    "ExcludedProfiles",
                                         "PreferredServers"};
        bool known = false;
        for (const auto &k : keys)
            if (k.compare(it.key(), Qt::CaseInsensitive) == 0)
                known = true;
        if (known)
            it = o.erase(it);
        else
            ++it;
    }
    QJsonObject preferredJson;
    for (auto i = preferred.begin(); i != preferred.end(); ++i)
        preferredJson[i.key()] = i.value();
    o["AutoConnect"] = autoConnect;
    o["StartMinimized"] = startMinimized;
    o["DarkTheme"] = dark;
    o["IPv4Only"] = ipv4Only;
    o["AutoReconnect"] = autoReconnect;
    o["FollowNetwork"] = followNetwork;
    o["Profile"] = profile;
    o["AdapterGuid"] = adapterGuid;
    o["ExcludedProfiles"] = QJsonArray::fromStringList(excluded);
    o["PreferredServers"] = preferredJson;
    return o;
}
QString Adapter::fingerprint() const {
    return guidKey(guid) + "|" + addresses + "|" + gateways + "|" + networkName;
}
QString Adapter::networkKey() const {
    return guidKey(guid).toUpper() + "|" + networkName + "|" + gateways;
}
static void required(const QJsonObject &o, const QString &key, QJsonValue::Type type) {
    if (field(o, key).type() != type)
        throw Error("Неполная копия настроек: " + key);
}
Backup Backup::fromJson(const QJsonObject &o, bool legacy) {
    required(o, "InterfaceGuid", QJsonValue::String);
    required(o, "WasStatic", QJsonValue::Bool);
    required(o, "IPv4Servers", QJsonValue::Array);
    if (!legacy)
        required(o, "Applied", QJsonValue::Bool);
    Backup b;
    b.guid = guidKey(str(o, "InterfaceGuid"));
    b.alias = str(o, "InterfaceAlias");
    b.wasStatic = boolean(o, "WasStatic");
    b.applied = legacy || boolean(o, "Applied");
    auto a = field(o, "IPv4Servers").toArray();
    for (auto v : a) {
        if (!v.isString() || !ipv4(v.toString()))
            throw Error("Некорректная копия DNS");
        b.servers << v.toString();
    }
    auto v = field(o, "IPv6WasEnabled");
    if (v.isBool())
        b.ipv6 = v.toBool();
    else if (!v.isNull() && !v.isUndefined())
        throw Error("Некорректная копия IPv6");
    if (b.guid.isEmpty() || (b.wasStatic && b.servers.isEmpty()))
        throw Error("Некорректная копия адаптера");
    return b;
}
QJsonObject Backup::json() const {
    QJsonObject o{{"InterfaceGuid", guid},
                  {"InterfaceAlias", alias},
                  {"WasStatic", wasStatic},
                  {"IPv4Servers", QJsonArray::fromStringList(servers)},
                  {"Applied", applied}};
    if (ipv6)
        o["IPv6WasEnabled"] = *ipv6;
    return o;
}
Doh Doh::fromJson(const QJsonObject &o) {
    for (auto k : {"HadEntry", "AutoUpgrade", "Fallback"})
        required(o, k, QJsonValue::Bool);
    required(o, "Address", QJsonValue::String);
    Doh d{str(o, "Address"), str(o, "Template"), boolean(o, "HadEntry"), boolean(o, "AutoUpgrade"),
          boolean(o, "Fallback")};
    QUrl u(d.endpoint);
    if (!ipv4(d.address) || (d.had && (u.scheme() != "https" || u.host().isEmpty())))
        throw Error("Некорректная копия DoH");
    return d;
}
QJsonObject Doh::json() const {
    return {{"Address", address},
            {"Template", endpoint},
            {"HadEntry", had},
            {"AutoUpgrade", upgrade},
            {"Fallback", fallback}};
}
State State::fromJson(const QJsonObject &o) {
    required(o, "Version", QJsonValue::Double);
    required(o, "Active", QJsonValue::Bool);
    required(o, "Adapters", QJsonValue::Array);
    required(o, "DohEntries", QJsonValue::Array);
    if (field(o, "Version").toDouble() != 2)
        throw Error("Неизвестная версия сетевой копии");
    State s;
    s.active = boolean(o, "Active");
    s.profile = str(o, "ActiveProfile");
    s.guid = guidKey(str(o, "CurrentAdapterGuid"));
    s.server = str(o, "ActiveServer");
    auto g = field(o, "GlobalDohMode");
    if (!g.isNull() && !g.isUndefined()) {
        if (!g.isString())
            throw Error("Повреждён режим DoH");
        s.global = g.toString();
    }
    for (auto v : field(o, "Adapters").toArray()) {
        if (!v.isObject())
            throw Error("Повреждён адаптер");
        s.adapters.push_back(Backup::fromJson(v.toObject()));
    }
    for (auto v : field(o, "DohEntries").toArray()) {
        if (!v.isObject())
            throw Error("Повреждён DoH");
        s.doh.push_back(Doh::fromJson(v.toObject()));
    }
    s.validate();
    return s;
}
QJsonObject State::json() const {
    QJsonArray a, d;
    for (const auto &b : adapters)
        a.append(b.json());
    for (const auto &e : doh)
        d.append(e.json());
    QJsonObject o{{"Version", 2},
                  {"Active", active},
                  {"ActiveProfile", profile},
                  {"CurrentAdapterGuid", guid},
                  {"ActiveServer", server},
                  {"Adapters", a},
                  {"DohEntries", d}};
    if (global)
        o["GlobalDohMode"] = *global;
    return o;
}
void State::validate() const {
    if (global && *global != "yes" && *global != "no" && *global != "auto")
        throw Error("Некорректный режим DoH");
    if (!server.isEmpty() && !ipv4(server))
        throw Error("Некорректный активный DNS");
    QSet<QString> ids;
    bool applied = false;
    for (const auto &b : adapters) {
        Backup::fromJson(b.json());
        if (ids.contains(guidKey(b.guid)))
            throw Error("Повтор адаптера в копии");
        ids.insert(guidKey(b.guid));
        if (b.applied && guidKey(b.guid) == guidKey(guid))
            applied = true;
    }
    if (active && !applied)
        throw Error("Нет исходной копии активного адаптера");
    QSet<QString> addresses;
    for (const auto &d : doh) {
        Doh::fromJson(d.json());
        if (addresses.contains(d.address))
            throw Error("Повтор записи DoH");
        addresses.insert(d.address);
    }
}
Backup Network::capture(const Adapter &a) {
    auto s = dns(a.guid);
    return {a.guid, a.name, !s.isEmpty(), false, s, ipv6(a)};
}
qint64 clockMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
void Policy::arm(const Preferences &p, qint64 now) {
    settings = p;
    wanted = true;
    generation++;
    failures = 0;
    topology.clear();
    connected.clear();
    nextAttempt = now;
    force = true;
}
void Policy::stop() {
    wanted = false;
    generation++;
    force = false;
}
void Policy::update(const Preferences &p, qint64 now) {
    auto oldProfile = settings.profile;
    auto oldServer = settings.preferred.value(oldProfile);
    bool reapply = settings.ipv4Only != p.ipv4Only;
    settings = p;
    settings.profile = oldProfile;
    if (!oldServer.isEmpty())
        settings.preferred[oldProfile] = oldServer;
    generation++;
    if (reapply) {
        force = true;
        nextAttempt = now;
    }
}
std::optional<Adapter> Policy::choose(const std::vector<Adapter> &all) const {
    std::optional<Adapter> best;
    for (const auto &a : all)
        if (a.up && a.route &&
            (settings.followNetwork || guidKey(a.guid) == guidKey(settings.adapterGuid)))
            if (!best || a.metric < best->metric)
                best = a;
    return best;
}
Decision Policy::evaluate(const std::vector<Adapter> &all, bool configured, qint64 now) {
    if (!wanted)
        return {};
    auto a = choose(all);
    if (!a) {
        topology.clear();
        return {AutoAction::WaitingNetwork, {}};
    }
    if ((!connected.isEmpty() || failures > 0) && !settings.autoReconnect)
        return {};
    if (topology != a->fingerprint()) {
        topology = a->fingerprint();
        nextAttempt = now + 3000;
        failures = 0;
    }
    if (now < nextAttempt)
        return {AutoAction::WaitingStable, a};
    if (configured && connected == a->fingerprint() && !force)
        return {now >= nextHealth && settings.autoReconnect ? AutoAction::Health : AutoAction::None,
                a};
    return {AutoAction::Connect, a};
}
void Policy::succeeded(const Adapter &a, qint64 now) {
    connected = topology = a.fingerprint();
    force = false;
    failures = 0;
    nextAttempt = now;
    nextHealth = now + 60000;
}
void Policy::failed(qint64 now) {
    failures++;
    force = true;
    nextAttempt = now + std::min<qint64>(60000, 5000LL << std::min(failures - 1, 4));
}
State Engine::read() {
    std::lock_guard lock(gate);
    current = store.state();
    return current;
}
State Engine::snapshot() {
    std::lock_guard lock(gate);
    return current;
}
bool Engine::configured(const Adapter &a, const Preferences &p) {
    std::lock_guard lock(gate);
    auto f = findProfile(p.profile);
    if (!f || !current.active || guidKey(a.guid) != guidKey(current.guid) ||
        p.profile != current.profile)
        return false;
    auto expected = p.preferred.value(f->name, current.server);
    auto dns = network.dns(a.guid);
    if (dns.size() != 1 || !f->contains(dns.front()) ||
        (!expected.isEmpty() && dns.front() != expected))
        return false;
    if (network.supportsDoh()) {
        auto d = network.captureDoh(dns.front());
        if (!d.had || d.endpoint != f->doh || !d.upgrade || d.fallback ||
            network.globalDoh() == "no")
            return false;
    }
    return !p.ipv4Only || !network.ipv6(a);
}
Preferences Engine::resume(const Preferences &p) {
    std::lock_guard lock(gate);
    auto copy = p;
    auto f = findProfile(current.profile);
    if (!current.active || !f)
        return copy;
    copy.profile = f->name;
    copy.adapterGuid = current.guid;
    auto dns = network.dns(current.guid);
    auto server = f->contains(current.server)                   ? current.server
                  : dns.size() == 1 && f->contains(dns.front()) ? dns.front()
                                                                : copy.preferred.value(f->name);
    if (f->contains(server))
        copy.preferred[f->name] = server;
    return copy;
}
void Engine::restoreAdapter(const Adapter &a, const Backup &b) {
    network.setDns(a, b.servers, !b.wasStatic);
    if (b.ipv6)
        network.setIpv6(a, *b.ipv6);
    network.flush();
}
static auto adapterAt(const std::vector<Adapter> &all, const QString &id) {
    return std::find_if(all.begin(), all.end(),
                        [&](const auto &a) { return guidKey(a.guid) == guidKey(id); });
}
QString Engine::connect(const Adapter &chosen, Preferences &p, const Cancel &cancel) {
    std::lock_guard lock(gate);
    auto f = findProfile(p.profile);
    if (!f)
        throw Error("Выбери DNS-профиль");
    Profile selected = *f;
    auto preferred = p.preferred.value(f->name);
    if (f->contains(preferred))
        selected.addresses = {preferred};
    auto reply = probe.check(selected, network.supportsDoh(), false, "chatgpt.com", cancel,
                             clockMs() + 8000);
    if (!reply.dnsOk || !f->contains(reply.server))
        throw Error("Выбранный DNS не отвечает. Исходные настройки сохранены. " + reply.error);
    checkCancel(cancel);
    auto all = network.adapters();
    auto it = adapterAt(all, chosen.guid);
    if (it == all.end() || !it->up || !it->route)
        throw Error("Сеть изменилась во время проверки. Ожидаю восстановления подключения.");
    const Adapter a = *it;
    current = store.state();
    State before = current;
    auto rollback = network.capture(a);
    std::optional<Doh> rollbackDoh;
    std::optional<QString> rollbackGlobal;
    if (network.supportsDoh()) {
        rollbackDoh = network.captureDoh(reply.server);
        rollbackGlobal = network.globalDoh();
    }
    auto original = std::find_if(current.adapters.begin(), current.adapters.end(),
                                 [&](const auto &b) { return guidKey(b.guid) == guidKey(a.guid); });
    if (original == current.adapters.end()) {
        auto pending = store.pending(a.guid);
        current.adapters.push_back(pending ? pending->adapters.front() : network.capture(a));
        original = std::prev(current.adapters.end());
        if (pending) {
            if (!current.global)
                current.global = pending->global;
            for (const auto &d : pending->doh)
                if (std::none_of(current.doh.begin(), current.doh.end(),
                                 [&](const auto &x) { return x.address == d.address; }))
                    current.doh.push_back(d);
        }
    }
    const bool previouslyApplied = original->applied;
    if (network.supportsDoh()) {
        if (!current.global)
            current.global = network.globalDoh();
        if (std::none_of(current.doh.begin(), current.doh.end(),
                         [&](const auto &x) { return x.address == reply.server; }))
            current.doh.push_back(network.captureDoh(reply.server));
    }
    original->applied = true;
    current.active = true;
    current.profile = f->name;
    current.guid = a.guid;
    current.server = reply.server;
    store.save(current);
    try {
        if (network.supportsDoh()) {
            network.setGlobalDoh("yes");
            network.setDoh({reply.server, f->doh, true, true, false});
        }
        network.setDns(a, {reply.server}, false);
        if (p.ipv4Only)
            network.setIpv6(a, false);
        else if (original->ipv6)
            network.setIpv6(a, *original->ipv6);
        network.flush();
    } catch (const std::exception &e) {
        QString applyError = message(e);
        try {
            restoreAdapter(a, rollback);
            if (rollbackDoh)
                network.setDoh(*rollbackDoh);
            if (rollbackGlobal)
                network.setGlobalDoh(*rollbackGlobal);
            original->applied = previouslyApplied;
            current.active = before.active;
            current.guid = before.guid;
            current.profile = before.profile;
            current.server = before.server;
            store.save(current);
        } catch (const std::exception &restoreError) {
            store.log("Rollback deferred: " + message(restoreError));
        }
        throw Error("Не удалось настроить DNS. Копия исходных настроек сохранена. " + applyError);
    }
    QStringList warnings;
    for (auto &b : current.adapters)
        if (b.applied && guidKey(b.guid) != guidKey(a.guid)) {
            auto old = adapterAt(all, b.guid);
            if (old == all.end())
                continue;
            try {
                restoreAdapter(*old, b);
                b.applied = false;
                store.save(current);
            } catch (const std::exception &e) {
                warnings << "Прежний адаптер: восстановление отложено";
                store.log(message(e));
            }
        }
    store.save(current);
    p.preferred[f->name] = reply.server;
    return "Подключено: " + f->name + " · " + a.name + ". DNS отвечает. " + warnings.join(' ');
}
QString Engine::restore() {
    std::lock_guard lock(gate);
    current = store.state();
    current.active = false;
    store.save(current);
    if (current.adapters.empty() && !current.global && current.doh.empty())
        return "Исходные настройки уже восстановлены.";
    store.archive(current, "disconnect");
    auto all = network.adapters();
    QStringList errors;
    for (size_t i = 0; i < current.adapters.size();) {
        auto original = current.adapters[i];
        auto a = adapterAt(all, original.guid);
        if (original.applied && a == all.end()) {
            i++;
            continue;
        }
        try {
            if (original.applied)
                restoreAdapter(*a, original);
            store.completePending(original.guid);
            auto next = current;
            next.adapters.erase(next.adapters.begin() + static_cast<std::ptrdiff_t>(i));
            store.save(next);
            current = std::move(next);
        } catch (const std::exception &e) {
            errors << original.alias + ": " + message(e);
            i++;
        }
    }
    if (network.supportsDoh() && std::none_of(current.adapters.begin(), current.adapters.end(),
                                              [](const auto &b) { return b.applied; })) {
        for (size_t i = 0; i < current.doh.size();) {
            auto original = current.doh[i];
            try {
                network.setDoh(original);
                auto next = current;
                next.doh.erase(next.doh.begin() + static_cast<std::ptrdiff_t>(i));
                store.save(next);
                current = std::move(next);
            } catch (const std::exception &e) {
                errors << "DoH " + original.address + ": " + message(e);
                i++;
            }
        }
        if (current.global) {
            try {
                network.setGlobalDoh(*current.global);
                auto next = current;
                next.global.reset();
                store.save(next);
                current = std::move(next);
            } catch (const std::exception &e) {
                errors << message(e);
            }
        }
    }
    if (!errors.isEmpty())
        throw Error("Восстановление не завершено. Копии сохранены.\n" + errors.join('\n'));
    return current.adapters.empty() ? "DNS отключён. Исходные настройки восстановлены."
                                    : "DNS отключён. Копии отсутствующих адаптеров сохранены; "
                                      "восстановлю при их появлении.";
}
void Engine::restorePrevious() {
    std::lock_guard lock(gate);
    auto all = network.adapters();
    for (auto &b : current.adapters)
        if (b.applied && guidKey(b.guid) != guidKey(current.guid)) {
            auto a = adapterAt(all, b.guid);
            if (a != all.end()) {
                restoreAdapter(*a, b);
                b.applied = false;
                store.save(current);
            }
        }
}
static bool timeValid(const std::optional<double> &v) {
    return v && std::isfinite(*v) && *v >= 0 && *v <= 60000;
}
bool Measurement::usable() const {
    auto f = findProfile(profile);
    return f && f->contains(server) && dnsOk && chatOk && claudeOk && timeValid(dns) &&
           timeValid(chat) && timeValid(claude) && (!ping || timeValid(ping));
}
double Measurement::score() const {
    return usable() ? *dns + *chat + *claude + ping.value_or(0) * .25
                    : std::numeric_limits<double>::max();
}
QJsonObject Measurement::json() const {
    QJsonObject o{{"Profile", profile}, {"Server", server},  {"Error", error},
                  {"DnsOk", dnsOk},     {"HttpsOk", chatOk}, {"ClaudeOk", claudeOk}};
    auto add = [&](const char *k, auto v) {
        o[k] = v ? QJsonValue(*v) : QJsonValue(QJsonValue::Null);
    };
    add("PingMs", ping);
    add("DnsMs", dns);
    add("HttpsMs", chat);
    add("ClaudeMs", claude);
    return o;
}
Measurement Measurement::fromJson(const QJsonObject &o) {
    Measurement m;
    m.profile = str(o, "Profile");
    m.server = str(o, "Server");
    m.error = str(o, "Error");
    m.dnsOk = boolean(o, "DnsOk");
    m.chatOk = boolean(o, "HttpsOk");
    m.claudeOk = boolean(o, "ClaudeOk");
    auto get = [&](const char *k) -> std::optional<double> {
        auto v = field(o, k);
        return v.isDouble() ? std::optional<double>(v.toDouble()) : std::nullopt;
    };
    m.ping = get("PingMs");
    m.dns = get("DnsMs");
    m.chat = get("HttpsMs");
    m.claude = get("ClaudeMs");
    return m;
}
QJsonObject BenchmarkRun::json() const {
    QJsonArray a;
    for (const auto &m : results)
        a.append(m.json());
    return {{"Network", network},
            {"CheckedAt", checkedAt},
            {"Results", a},
            {"Best", QJsonArray::fromStringList(best)},
            {"SavedBest", QJsonArray::fromStringList(savedBest)}};
}
BenchmarkRun BenchmarkRun::fromJson(const QJsonObject &o) {
    BenchmarkRun r;
    r.network = str(o, "Network");
    r.checkedAt = str(o, "CheckedAt");
    for (auto v : field(o, "Results").toArray()) {
        auto m = Measurement::fromJson(v.toObject());
        if (auto f = findProfile(m.profile); f && f->contains(m.server))
            r.results.push_back(m);
    }
    for (auto k : {"Best", "SavedBest"}) {
        auto &target = QString(k) == "Best" ? r.best : r.savedBest;
        for (const auto &n : strings(field(o, k)))
            if (findProfile(n) && !target.contains(n))
                target << n;
    }
    return r;
}
std::vector<Measurement> Benchmarks::rank(const std::vector<Measurement> &all,
                                          const QStringList &excluded) {
    std::vector<Measurement> r;
    for (const auto &m : all)
        if (m.usable() && !excluded.contains(m.profile))
            r.push_back(m);
    std::sort(r.begin(), r.end(), [](const auto &a, const auto &b) {
        return a.score() == b.score() ? a.profile < b.profile : a.score() < b.score();
    });
    return r;
}
std::optional<BenchmarkRun> Benchmarks::remembered(const Adapter &a) const {
    try {
        auto o = Storage::read(store.root + "/benchmarks.json");
        for (auto v : field(o, "Networks").toArray()) {
            auto r = BenchmarkRun::fromJson(v.toObject());
            if (r.network == a.networkKey())
                return r;
        }
    } catch (const std::exception &) {
    }
    return {};
}
void Benchmarks::remember(BenchmarkRun &run) {
    QJsonArray remaining;
    std::optional<BenchmarkRun> previous;
    try {
        for (auto v : field(Storage::read(store.root + "/benchmarks.json"), "Networks").toArray()) {
            if (!v.isObject())
                continue;
            auto old = BenchmarkRun::fromJson(v.toObject());
            if (old.network == run.network)
                previous = old;
            else if (!old.network.isEmpty() && remaining.size() < 19)
                remaining.append(old.json());
        }
    } catch (const std::exception &) {
    }
    run.savedBest = run.best;
    if (previous)
        for (const auto &n : previous->savedBest.isEmpty() ? previous->best : previous->savedBest)
            if (!run.savedBest.contains(n) && run.savedBest.size() < 3)
                run.savedBest << n;
    remaining.prepend(run.json());
    Storage::write(store.root + "/benchmarks.json", {{"Networks", remaining}});
}
BenchmarkRun Benchmarks::run(const Adapter &a, const Preferences &p, bool doh,
                             const Cancel &cancel) {
    struct Job {
        Profile p;
        QString ip;
        std::future<Measurement> future;
    };
    std::vector<Job> jobs;
    auto deadline = clockMs() + 8000;
    for (const auto &f : profiles())
        if (!p.excluded.contains(f.name))
            for (const auto &ip : f.addresses) {
                jobs.push_back(
                    {f, ip, std::async(std::launch::async, [this, f, ip, doh, cancel, deadline]() {
                         if (measureOverride)
                             return measureOverride(f, ip, doh, cancel, deadline);
                         Measurement m;
                         m.profile = f.name;
                         m.server = ip;
                         try {
                             Profile fixed = f;
                             fixed.addresses = {ip};
                             auto ping =
                                 std::async(std::launch::async, [&]() { return pingIp(ip); });
                             auto chat = std::async(std::launch::async, [&]() {
                                 return probe.check(fixed, doh, true, "chatgpt.com", cancel,
                                                    deadline);
                             });
                             auto claude =
                                 probe.check(fixed, doh, true, "claude.ai", cancel, deadline);
                             auto g = chat.get();
                             m.ping = ping.get();
                             m.dnsOk = g.dnsOk && claude.dnsOk;
                             m.chatOk = g.httpOk;
                             m.claudeOk = claude.httpOk;
                             if (m.dnsOk)
                                 m.dns = (g.dnsMs + claude.dnsMs) / 2;
                             if (g.httpOk)
                                 m.chat = g.httpsMs;
                             if (claude.httpOk)
                                 m.claude = claude.httpsMs;
                             m.error = !m.dnsOk      ? "DNS не отвечает"
                                       : !m.chatOk   ? "ChatGPT: нет HTTPS"
                                       : !m.claudeOk ? "Claude: нет HTTPS"
                                                     : "";
                         } catch (const std::exception &e) {
                             m.error = message(e);
                         }
                         return m;
                     })});
            }
    if (jobs.empty())
        throw Error("Все DNS исключены. Сними хотя бы одну галочку в таблице.");
    QMap<QString, Measurement> best;
    for (auto &job : jobs) {
        auto m = job.future.get();
        if (!best.contains(m.profile) || m.score() < best[m.profile].score() ||
            (!best[m.profile].dnsOk && m.dnsOk))
            best[m.profile] = m;
    }
    checkCancel(cancel);
    BenchmarkRun r;
    r.network = a.networkKey();
    r.checkedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    for (auto it = best.begin(); it != best.end(); ++it)
        r.results.push_back(it.value());
    auto ranked = rank(r.results, p.excluded);
    for (size_t i = 0; i < std::min<size_t>(3, ranked.size()); i++)
        r.best << ranked[i].profile;
    return r;
}
} // namespace murik
