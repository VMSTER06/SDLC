#pragma once
#include <QtCore>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <vector>

namespace murik {
struct Error : std::runtime_error {
    explicit Error(const QString &s) : std::runtime_error(s.toUtf8().constData()) {}
};
struct Canceled : Error {
    Canceled() : Error(QStringLiteral("Операция отменена")) {}
};
using Cancel = std::shared_ptr<std::atomic_bool>;
void checkCancel(const Cancel &c);
QString message(const std::exception &e);
QString guidKey(const QString &s);
bool ipv4(const QString &s);
QJsonValue field(const QJsonObject &o, const QString &key);
QString str(const QJsonObject &o, const QString &key, const QString &fallback = {});
bool boolean(const QJsonObject &o, const QString &key, bool fallback = false);
QStringList strings(const QJsonValue &v);
struct Profile {
    QString name;
    QStringList addresses;
    QString doh;
    bool contains(const QString &ip) const {
        return addresses.contains(ip);
    }
};
const std::vector<Profile> &profiles();
const Profile *findProfile(const QString &name);
struct Preferences {
    bool autoConnect = false, startMinimized = true, dark = false, ipv4Only = true,
         autoReconnect = true, followNetwork = true;
    QString profile, adapterGuid;
    QStringList excluded;
    QMap<QString, QString> preferred;
    QJsonObject extra;
    Preferences();
    static Preferences fromJson(const QJsonObject &o);
    QJsonObject json() const;
};
struct Adapter {
    QString guid, name, description, addresses, gateways, networkName;
    int index = 0, metric = INT_MAX;
    bool up = false, route = false;
    QString fingerprint() const;
    QString networkKey() const;
    bool operator==(const Adapter &) const = default;
};
struct Backup {
    QString guid, alias;
    bool wasStatic = false, applied = false;
    QStringList servers;
    std::optional<bool> ipv6;
    static Backup fromJson(const QJsonObject &o, bool legacy = false);
    QJsonObject json() const;
};
struct Doh {
    QString address, endpoint;
    bool had = false, upgrade = false, fallback = false;
    static Doh fromJson(const QJsonObject &o);
    QJsonObject json() const;
    bool operator==(const Doh &) const = default;
};
struct State {
    bool active = false;
    QString profile, guid, server;
    std::optional<QString> global;
    std::vector<Backup> adapters;
    std::vector<Doh> doh;
    static State fromJson(const QJsonObject &o);
    QJsonObject json() const;
    void validate() const;
};
struct Storage {
    QString root;
    explicit Storage(QString directory = {});
    static QJsonObject read(const QString &path);
    static void write(const QString &path, const QJsonObject &data);
    void log(const QString &s) const;
    Preferences preferences() const;
    void save(const Preferences &p) const;
    State state() const;
    void save(const State &s) const;
    void archive(const State &s, const QString &reason) const;
    std::optional<State> pending(const QString &guid) const;
    void completePending(const QString &guid) const;
};
struct Network {
    virtual ~Network() = default;
    virtual bool supportsDoh() const = 0;
    virtual std::vector<Adapter> adapters() = 0;
    virtual QStringList dns(const QString &guid) = 0;
    virtual bool ipv6(const Adapter &a) = 0;
    virtual void setDns(const Adapter &a, const QStringList &servers, bool automatic) = 0;
    virtual void setIpv6(const Adapter &a, bool enabled) = 0;
    virtual Doh captureDoh(const QString &address) = 0;
    virtual void setDoh(const Doh &d) = 0;
    virtual QString globalDoh() = 0;
    virtual void setGlobalDoh(const QString &mode) = 0;
    virtual void flush() = 0;
    Backup capture(const Adapter &a);
};
struct WindowsNetwork final : Network {
    bool supportsDoh() const override;
    std::vector<Adapter> adapters() override;
    QStringList dns(const QString &) override;
    bool ipv6(const Adapter &) override;
    void setDns(const Adapter &, const QStringList &, bool) override;
    void setIpv6(const Adapter &, bool) override;
    Doh captureDoh(const QString &) override;
    void setDoh(const Doh &) override;
    QString globalDoh() override;
    void setGlobalDoh(const QString &) override;
    void flush() override;
};
struct CommandResult {
    int code;
    QString output;
};
CommandResult command(const QString &file, const QStringList &args, int timeout = 25000);
QString netsh(const QStringList &args);
bool administrator();
QString userSid();
QString userName();
bool startupEnabled();
bool startupCurrent();
void setStartup(bool enabled);
struct ProbeReply {
    QString server;
    QStringList answers;
    double dnsMs = 0, httpsMs = 0;
    bool dnsOk = false, httpOk = false;
    QString error;
};
struct Probe {
    virtual ~Probe() = default;
    virtual ProbeReply check(const Profile &, bool doh, bool https, const QString &host,
                             const Cancel &, qint64 deadline) = 0;
};
QByteArray dnsQuery(quint16 id, const QString &host);
QStringList dnsReply(const QByteArray &bytes, quint16 id, const QString &host);
struct NativeProbe final : Probe {
    ProbeReply check(const Profile &, bool, bool, const QString &, const Cancel &, qint64) override;
};
qint64 clockMs();
std::optional<double> pingIp(const QString &ip);
struct HttpResult {
    int status = 0;
    QByteArray body;
    QString contentType;
};
HttpResult pinnedHttp(const QString &ip, const QUrl &url, const QByteArray &body,
                      const QString &accept, int maximum, const Cancel &, qint64 deadline);
struct Measurement {
    QString profile, server, error;
    bool dnsOk = false, chatOk = false, claudeOk = false;
    std::optional<double> ping, dns, chat, claude;
    bool usable() const;
    double score() const;
    QJsonObject json() const;
    static Measurement fromJson(const QJsonObject &);
};
struct BenchmarkRun {
    QString network, checkedAt;
    std::vector<Measurement> results;
    QStringList best, savedBest;
    QJsonObject json() const;
    static BenchmarkRun fromJson(const QJsonObject &);
};
struct Benchmarks {
    Storage &store;
    Probe &probe;
    std::function<Measurement(const Profile &, const QString &, bool, const Cancel &, qint64)>
        measureOverride;
    static std::vector<Measurement> rank(const std::vector<Measurement> &,
                                         const QStringList &excluded);
    BenchmarkRun run(const Adapter &, const Preferences &, bool, const Cancel &);
    std::optional<BenchmarkRun> remembered(const Adapter &) const;
    void remember(BenchmarkRun &);
};
enum class AutoAction { None, WaitingNetwork, WaitingStable, Connect, Health };
struct Decision {
    AutoAction action = AutoAction::None;
    std::optional<Adapter> adapter;
};
struct Policy {
    Preferences settings;
    bool wanted = false;
    int generation = 0, failures = 0;
    qint64 nextAttempt = 0, nextHealth = 0;
    QString topology, connected;
    bool force = false;
    void arm(const Preferences &, qint64);
    void stop();
    void update(const Preferences &, qint64);
    std::optional<Adapter> choose(const std::vector<Adapter> &) const;
    Decision evaluate(const std::vector<Adapter> &, bool, qint64);
    void succeeded(const Adapter &, qint64);
    void failed(qint64);
    void healthy(qint64 now) {
        nextHealth = now + 60000;
    }
};
class Engine {
    Storage &store;
    Network &network;
    Probe &probe;
    std::mutex gate;
    State current;
    void restoreAdapter(const Adapter &, const Backup &);

  public:
    Engine(Storage &s, Network &n, Probe &p) : store(s), network(n), probe(p) {}
    State read();
    State snapshot();
    bool configured(const Adapter &, const Preferences &);
    Preferences resume(const Preferences &);
    QString connect(const Adapter &, Preferences &, const Cancel &);
    QString restore();
    void restorePrevious();
};
QStringList runCoreTests();
QStringList runInterfaceTests();
int runTrayProcessTest(const QString &result);
} // namespace murik
