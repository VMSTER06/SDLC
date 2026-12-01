#include "core.h"
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <windns.h>
#include <wbemidl.h>
#include <taskschd.h>
#include <sddl.h>
#include <algorithm>
#include <bit>

namespace murik {
template <class T> struct Com {
    T *p = nullptr;
    Com() = default;
    Com(const Com &) = delete;
    ~Com() {
        if (p)
            p->Release();
    }
    T *operator->() const {
        return p;
    }
    T **out() {
        if (p) {
            p->Release();
            p = nullptr;
        }
        return &p;
    }
};
struct Bstr {
    BSTR p;
    explicit Bstr(const QString &s)
        : p(SysAllocString(reinterpret_cast<const OLECHAR *>(s.utf16()))) {}
    ~Bstr() {
        SysFreeString(p);
    }
    operator BSTR() const {
        return p;
    }
};
struct Apartment {
    HRESULT code = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~Apartment() {
        if (SUCCEEDED(code))
            CoUninitialize();
    }
};
static void hr(HRESULT code, const QString &what) {
    if (FAILED(code))
        throw Error(what + " (0x" + QString::number(static_cast<quint32>(code), 16) + ")");
}
static QString winText(const QByteArray &bytes) {
    if (bytes.isEmpty())
        return {};
    int n = MultiByteToWideChar(GetOEMCP(), 0, bytes.constData(), static_cast<int>(bytes.size()),
                                nullptr, 0);
    QString text(n, Qt::Uninitialized);
    MultiByteToWideChar(GetOEMCP(), 0, bytes.constData(), static_cast<int>(bytes.size()),
                        reinterpret_cast<LPWSTR>(text.data()), n);
    return text;
}
CommandResult command(const QString &file, const QStringList &args, int timeout) {
    QProcess p;
    p.setProgram(file);
    p.setArguments(args);
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.setCreateProcessArgumentsModifier(
        [](QProcess::CreateProcessArguments *a) { a->flags |= CREATE_NO_WINDOW; });
    p.start();
    if (!p.waitForStarted(5000))
        throw Error("Не удалось запустить " + file);
    if (!p.waitForFinished(timeout)) {
        p.kill();
        p.waitForFinished(5000);
        throw Error(
            "Windows не завершила сетевую команду вовремя. Копия исходных настроек сохранена.");
    }
    if (p.exitStatus() != QProcess::NormalExit)
        throw Error("Сетевая команда Windows прервана");
    return {p.exitCode(), winText(p.readAll())};
}
QString netsh(const QStringList &args) {
    wchar_t directory[MAX_PATH];
    GetSystemDirectoryW(directory, MAX_PATH);
    auto r = command(QString::fromWCharArray(directory) + "/netsh.exe", args);
    if (r.code)
        throw Error("Windows не применила настройку (" + QString::number(r.code) +
                    "): " + r.output.trimmed());
    return r.output;
}
struct Wmi {
    Apartment apartment;
    Com<IWbemLocator> locator;
    Com<IWbemServices> services;
    Wmi() {
        hr(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_IWbemLocator,
                            reinterpret_cast<void **>(locator.out())),
           "WMI");
        hr(locator->ConnectServer(Bstr("ROOT\\StandardCimv2"), nullptr, nullptr, nullptr, 0,
                                  nullptr, nullptr, services.out()),
           "WMI namespace");
        hr(CoSetProxyBlanket(services.p, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                             RPC_C_AUTHN_LEVEL_PKT_PRIVACY, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr,
                             EOAC_NONE),
           "WMI security");
    }
    std::vector<QVariantMap> query(const QString &sql) {
        Com<IEnumWbemClassObject> rows;
        hr(services->ExecQuery(Bstr("WQL"), Bstr(sql),
                               WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr,
                               rows.out()),
           "WMI query");
        std::vector<QVariantMap> output;
        auto deadline = clockMs() + 15000;
        for (;;) {
            Com<IWbemClassObject> row;
            ULONG count = 0;
            HRESULT result = rows->Next(1000, 1, row.out(), &count);
            hr(result, "WMI result");
            if (result == WBEM_S_TIMEDOUT) {
                if (clockMs() > deadline)
                    throw Error("Превышено время чтения сетевых адаптеров");
                continue;
            }
            if (!count)
                break;
            QVariantMap values;
            hr(row->BeginEnumeration(0), "WMI fields");
            for (;;) {
                BSTR name = nullptr;
                VARIANT value;
                VariantInit(&value);
                result = row->Next(0, &name, &value, nullptr, nullptr);
                if (result == WBEM_S_NO_MORE_DATA) {
                    VariantClear(&value);
                    break;
                }
                if (FAILED(result)) {
                    VariantClear(&value);
                    SysFreeString(name);
                    hr(result, "WMI property");
                }
                auto key = QString::fromWCharArray(name);
                QVariant data;
                if (value.vt == VT_BSTR)
                    data = QString::fromWCharArray(value.bstrVal);
                else if (value.vt == VT_BOOL)
                    data = value.boolVal == VARIANT_TRUE;
                else if (value.vt == VT_I4)
                    data = static_cast<int>(value.lVal);
                else if (value.vt == VT_UI4)
                    data = static_cast<uint>(value.ulVal);
                else if (value.vt == VT_I2)
                    data = value.iVal;
                else if (value.vt == VT_UI2)
                    data = value.uiVal;
                else if (value.vt == VT_UI8)
                    data = static_cast<qulonglong>(value.ullVal);
                values[key] = data;
                VariantClear(&value);
                SysFreeString(name);
            }
            row->EndEnumeration();
            output.push_back(values);
            if (output.size() > 4096)
                throw Error("Слишком много сетевых объектов WMI");
        }
        return output;
    }
    void method(const QString &path, const QString &methodName) {
        Com<IWbemClassObject> result;
        hr(services->ExecMethod(Bstr(path), Bstr(methodName), 0, nullptr, nullptr, result.out(),
                                nullptr),
           "IPv6 method");
        if (!result.p)
            throw Error("Windows не вернула результат изменения IPv6. Копия сохранена.");
        VARIANT value;
        VariantInit(&value);
        HRESULT code = result->Get(Bstr("ReturnValue"), 0, &value, nullptr, nullptr);
        if (FAILED(code)) {
            VariantClear(&value);
            hr(code, "IPv6 code");
        }
        if (value.vt != VT_UI4 && value.vt != VT_I4) {
            VariantClear(&value);
            throw Error("Некорректный результат изменения IPv6");
        }
        auto status = value.vt == VT_UI4 ? value.ulVal : static_cast<ULONG>(value.lVal);
        VariantClear(&value);
        if (status)
            throw Error("Не удалось переключить IPv6: " + QString::number(status));
    }
};
static QString escapeWmi(QString s) {
    s.replace('\\', "\\\\");
    s.replace('\'', "\\'");
    return s;
}
bool WindowsNetwork::supportsDoh() const {
    using RtlGetVersionFn = LONG(WINAPI *)(OSVERSIONINFOW *);
    auto f = std::bit_cast<RtlGetVersionFn>(
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    OSVERSIONINFOW v{};
    v.dwOSVersionInfoSize = sizeof(v);
    return f && f(&v) == 0 && v.dwBuildNumber >= 22000;
}
std::vector<Adapter> WindowsNetwork::adapters() {
    Wmi w;
    QMap<int, int> metrics, routes;
    QMap<int, QString> names;
    for (const auto &r : w.query("SELECT InterfaceIndex,InterfaceMetric FROM MSFT_NetIPInterface "
                                 "WHERE AddressFamily=2"))
        metrics[r.value("InterfaceIndex").toInt()] = r.value("InterfaceMetric").toInt();
    for (const auto &r : w.query("SELECT InterfaceIndex,RouteMetric FROM MSFT_NetRoute WHERE "
                                 "DestinationPrefix='0.0.0.0/0'")) {
        int i = r.value("InterfaceIndex").toInt();
        int m = r.value("RouteMetric").toInt() + metrics.value(i);
        routes[i] = std::min(routes.value(i, INT_MAX), m);
    }
    for (const auto &r : w.query("SELECT InterfaceIndex,Name FROM MSFT_NetConnectionProfile"))
        names[r.value("InterfaceIndex").toInt()] = r.value("Name").toString();
    ULONG length = 16384;
    QByteArray buffer(static_cast<qsizetype>(length), 0);
    ULONG status;
    for (int attempt = 0;; attempt++) {
        status =
            GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS, nullptr,
                                 reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data()), &length);
        if (status == NO_ERROR)
            break;
        if (status != ERROR_BUFFER_OVERFLOW || attempt >= 3)
            throw Error("Не удалось прочитать IP-адреса адаптеров: " + QString::number(status));
        buffer.resize(static_cast<qsizetype>(length));
    }
    QMap<QString, QPair<QString, QString>> ipInfo;
    for (auto a = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data()); a; a = a->Next) {
        QStringList ips, gateways;
        auto address = [](SOCKET_ADDRESS s) {
            if (!s.lpSockaddr || s.lpSockaddr->sa_family != AF_INET)
                return QString();
            auto *in = reinterpret_cast<sockaddr_in *>(s.lpSockaddr);
            auto ip = ntohl(in->sin_addr.s_addr);
            return QString::number((ip >> 24) & 255) + '.' + QString::number((ip >> 16) & 255) +
                   '.' + QString::number((ip >> 8) & 255) + '.' + QString::number(ip & 255);
        };
        for (auto u = a->FirstUnicastAddress; u; u = u->Next) {
            auto ip = address(u->Address);
            if (!ip.isEmpty() && !ip.startsWith("169.254."))
                ips << ip;
        }
        for (auto g = a->FirstGatewayAddress; g; g = g->Next) {
            auto ip = address(g->Address);
            if (!ip.isEmpty())
                gateways << ip;
        }
        ips.sort();
        gateways.sort();
        ipInfo[guidKey(QString::fromLatin1(a->AdapterName))] = {ips.join(','), gateways.join(',')};
    }
    std::vector<Adapter> result;
    for (const auto &r :
         w.query("SELECT "
                 "Name,InterfaceGuid,InterfaceDescription,InterfaceIndex,"
                 "InterfaceOperationalStatus FROM MSFT_NetAdapter WHERE HardwareInterface=True")) {
        auto id = guidKey(r.value("InterfaceGuid").toString());
        if (id.isEmpty() || !ipInfo.contains(id))
            continue;
        int i = r.value("InterfaceIndex").toInt();
        auto info = ipInfo.value(id);
        bool up = r.value("InterfaceOperationalStatus").toInt() == 1 && !info.first.isEmpty();
        result.push_back({id, r.value("Name").toString(),
                          r.value("InterfaceDescription").toString(), info.first, info.second,
                          names.value(i), i, routes.value(i, INT_MAX), up, routes.contains(i)});
    }
    std::sort(result.begin(), result.end(), [](const auto &a, const auto &b) {
        bool aa = a.up && a.route, bb = b.up && b.route;
        return aa != bb ? aa : a.metric != b.metric ? a.metric < b.metric : a.name < b.name;
    });
    return result;
}
QStringList WindowsNetwork::dns(const QString &id) {
    auto guid = guidKey(id);
    if (guid.isEmpty())
        throw Error("Некорректный адаптер");
    auto path = "SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters\\Interfaces\\" + guid;
    HKEY key = nullptr;
    LONG code = RegOpenKeyExW(HKEY_LOCAL_MACHINE, reinterpret_cast<LPCWSTR>(path.utf16()), 0,
                              KEY_QUERY_VALUE, &key);
    if (code == ERROR_FILE_NOT_FOUND)
        return {};
    if (code != ERROR_SUCCESS)
        throw Error("Не удалось прочитать DNS адаптера");
    DWORD type = 0, length = 0;
    code = RegQueryValueExW(key, L"NameServer", nullptr, &type, nullptr, &length);
    if (code == ERROR_FILE_NOT_FOUND) {
        RegCloseKey(key);
        return {};
    }
    if (code != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || length > 65536) {
        RegCloseKey(key);
        throw Error("Повреждена настройка DNS Windows");
    }
    std::vector<wchar_t> data(length / 2 + 1);
    code = RegQueryValueExW(key, L"NameServer", nullptr, &type,
                            reinterpret_cast<BYTE *>(data.data()), &length);
    RegCloseKey(key);
    if (code != ERROR_SUCCESS)
        throw Error("Не удалось прочитать адреса DNS");
    return QString::fromWCharArray(data.data())
        .split(QRegularExpression("[,;\\s]+"), Qt::SkipEmptyParts);
}
void WindowsNetwork::setDns(const Adapter &a, const QStringList &servers, bool automatic) {
    for (const auto &ip : servers)
        if (!murik::ipv4(ip))
            throw Error("Некорректный DNS-адрес");
    if (automatic)
        netsh({"interface", "ipv4", "set", "dnsservers", "name=" + QString::number(a.index),
               "source=dhcp"});
    else {
        netsh({"interface", "ipv4", "set", "dnsservers", "name=" + QString::number(a.index),
               "source=static",
               "address=" + (servers.isEmpty() ? QString("none") : servers.front()),
               "validate=no"});
        for (qsizetype i = 1; i < servers.size(); i++)
            netsh({"interface", "ipv4", "add", "dnsservers", "name=" + QString::number(a.index),
                   "address=" + servers[i], "index=" + QString::number(i + 1), "validate=no"});
    }
    if (dns(a.guid) != (automatic ? QStringList{} : servers))
        throw Error("Windows не подтвердила DNS. Исходная копия сохранена.");
}
static QVariantMap binding(Wmi &w, const Adapter &a) {
    for (const auto &r : w.query("SELECT * FROM MSFT_NetAdapterBindingSettingData WHERE "
                                 "ComponentID='ms_tcpip6' AND InterfaceDescription='" +
                                 escapeWmi(a.description) + "'"))
        if (r.value("InstanceID").toString().startsWith(a.guid, Qt::CaseInsensitive))
            return r;
    throw Error("Не найдена привязка IPv6 для " + a.name);
}
bool WindowsNetwork::ipv6(const Adapter &a) {
    Wmi w;
    return binding(w, a).value("Enabled").toBool();
}
void WindowsNetwork::setIpv6(const Adapter &a, bool enabled) {
    Wmi w;
    auto r = binding(w, a);
    if (r.value("Enabled").toBool() == enabled)
        return;
    w.method(r.value("__PATH").toString(), enabled ? "Enable" : "Disable");
    if (ipv6(a) != enabled)
        throw Error("Windows не подтвердила состояние IPv6");
}
Doh WindowsNetwork::captureDoh(const QString &ip) {
    if (!murik::ipv4(ip))
        throw Error("Некорректный DNS");
    Wmi w;
    auto rows = w.query("SELECT * FROM MSFT_DNSClientDohServerAddress WHERE ServerAddress='" +
                        escapeWmi(ip) + "'");
    if (rows.empty())
        return {ip};
    const auto &r = rows.front();
    return {ip, r.value("DohTemplate").toString(), true, r.value("AutoUpgrade").toBool(),
            r.value("AllowFallbackToUdp").toBool()};
}
void WindowsNetwork::setDoh(const Doh &d) {
    auto current = captureDoh(d.address);
    if (!d.had) {
        if (current.had)
            netsh({"dnsclient", "delete", "encryption", "server=" + d.address, "protocol=doh"});
        return;
    }
    QUrl url(d.endpoint);
    if (url.scheme() != "https" || url.host().isEmpty())
        throw Error("Некорректный шаблон DoH");
    if (current == d)
        return;
    netsh({"dnsclient", current.had ? "set" : "add", "encryption", "server=" + d.address,
           "dohtemplate=" + d.endpoint, "autoupgrade=" + QString(d.upgrade ? "yes" : "no"),
           "udpfallback=" + QString(d.fallback ? "yes" : "no")});
    if (captureDoh(d.address) != d)
        throw Error("Windows не подтвердила настройку DoH");
}
QString WindowsNetwork::globalDoh() {
    auto output = netsh({"dnsclient", "show", "global"});
    for (const auto &line : output.split('\n'))
        if (line.contains("DoH", Qt::CaseInsensitive)) {
            auto value = line.section(':', 1).trimmed().toLower();
            if (QStringList{"enabled", "включено", "включен"}.contains(value))
                return "yes";
            if (QStringList{"disabled", "отключено", "отключен"}.contains(value))
                return "no";
            if (QStringList{"auto", "automatic", "автоматически"}.contains(value))
                return "auto";
        }
    throw Error("Не удалось прочитать системный режим DoH");
}
void WindowsNetwork::setGlobalDoh(const QString &mode) {
    if (!QStringList{"yes", "no", "auto"}.contains(mode))
        throw Error("Некорректный режим DoH");
    netsh({"dnsclient", "set", "global", "doh=" + mode});
    if (globalDoh() != mode)
        throw Error("Windows не подтвердила системный режим DoH");
}
void WindowsNetwork::flush() {
    using Flush = BOOL(WINAPI *)();
    static auto module = LoadLibraryExW(L"dnsapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    static auto call =
        module ? std::bit_cast<Flush>(GetProcAddress(module, "DnsFlushResolverCache")) : nullptr;
    if (call)
        call();
}
bool administrator() {
    SID_IDENTIFIER_AUTHORITY authority = SECURITY_NT_AUTHORITY;
    PSID sid = nullptr;
    BOOL member = FALSE;
    if (AllocateAndInitializeSid(&authority, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                 DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &sid)) {
        CheckTokenMembership(nullptr, sid, &member);
        FreeSid(sid);
    }
    return member != FALSE;
}
QString userName() {
    wchar_t name[256];
    DWORD n = 256;
    if (!GetUserNameW(name, &n))
        throw Error("Не удалось определить пользователя");
    return QString::fromWCharArray(name);
}
QString userSid() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        throw Error("Не удалось прочитать пользователя");
    DWORD length = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &length);
    QByteArray bytes(static_cast<qsizetype>(length), 0);
    if (!GetTokenInformation(token, TokenUser, bytes.data(), length, &length)) {
        CloseHandle(token);
        throw Error("Не удалось прочитать SID");
    }
    CloseHandle(token);
    LPWSTR s = nullptr;
    if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER *>(bytes.data())->User.Sid, &s))
        throw Error("Некорректный SID");
    auto result = QString::fromWCharArray(s);
    LocalFree(s);
    return result;
}
struct Scheduler {
    Apartment apartment;
    Com<ITaskService> service;
    Com<ITaskFolder> folder;
    Scheduler() {
        hr(CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_ITaskService,
                            reinterpret_cast<void **>(service.out())),
           "Task Scheduler");
        VARIANT empty;
        VariantInit(&empty);
        hr(service->Connect(empty, empty, empty, empty), "Task Scheduler connection");
        hr(service->GetFolder(Bstr("\\"), folder.out()), "Task Scheduler folder");
    }
};
static QString taskName() {
    return "SmartDNS-" + userSid();
}
bool startupEnabled() {
    Scheduler s;
    Com<IRegisteredTask> task;
    auto code = s.folder->GetTask(Bstr(taskName()), task.out());
    if (code == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND))
        return false;
    hr(code, "Чтение автозапуска");
    VARIANT_BOOL enabled;
    hr(task->get_Enabled(&enabled), "Autostart enabled");
    return enabled == VARIANT_TRUE;
}
bool startupCurrent() {
    Scheduler s;
    Com<IRegisteredTask> task;
    auto code = s.folder->GetTask(Bstr(taskName()), task.out());
    if (code == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND))
        return false;
    hr(code, "Чтение автозапуска");
    BSTR xml = nullptr;
    hr(task->get_Xml(&xml), "Autostart XML");
    auto doc = QString::fromWCharArray(xml);
    SysFreeString(xml);
    QXmlStreamReader reader(doc);
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement() && reader.name() == u"Command")
            return QDir::cleanPath(reader.readElementText())
                       .compare(QDir::cleanPath(QCoreApplication::applicationFilePath()),
                                Qt::CaseInsensitive) == 0;
    }
    return false;
}
void setStartup(bool enabled) {
    Scheduler s;
    if (!enabled) {
        auto code = s.folder->DeleteTask(Bstr(taskName()), 0);
        if (code != HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND))
            hr(code, "Удаление автозапуска");
        return;
    }
    QString sid = userSid();
    QString path = QDir::toNativeSeparators(QCoreApplication::applicationFilePath()),
            directory = QDir::toNativeSeparators(QCoreApplication::applicationDirPath());
    auto esc = [](QString v) { return v.toHtmlEscaped(); };
    QString xml =
        "<?xml version=\"1.0\" encoding=\"UTF-16\"?><Task version=\"1.2\" "
        "xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/"
        "task\"><RegistrationInfo><Description>Murik DNS — запуск при входе в "
        "Windows</Description></RegistrationInfo><Triggers><LogonTrigger><Enabled>true</"
        "Enabled><Delay>PT20S</Delay><UserId>" +
        esc(sid) +
        "</UserId></LogonTrigger></Triggers><Principals><Principal id=\"Author\"><UserId>" +
        esc(sid) +
        "</UserId><LogonType>InteractiveToken</LogonType><RunLevel>HighestAvailable</RunLevel></"
        "Principal></Principals><Settings><MultipleInstancesPolicy>IgnoreNew</"
        "MultipleInstancesPolicy><DisallowStartIfOnBatteries>false</"
        "DisallowStartIfOnBatteries><StopIfGoingOnBatteries>false</"
        "StopIfGoingOnBatteries><StartWhenAvailable>true</StartWhenAvailable><Enabled>true</"
        "Enabled><ExecutionTimeLimit>PT0S</ExecutionTimeLimit></Settings><Actions "
        "Context=\"Author\"><Exec><Command>" +
        esc(path) + "</Command><Arguments>--startup</Arguments><WorkingDirectory>" +
        esc(directory) + "</WorkingDirectory></Exec></Actions></Task>";
    VARIANT user, password, sddl;
    VariantInit(&user);
    VariantInit(&password);
    VariantInit(&sddl);
    user.vt = VT_BSTR;
    user.bstrVal = SysAllocString(reinterpret_cast<const OLECHAR *>(sid.utf16()));
    Com<IRegisteredTask> task;
    auto code = s.folder->RegisterTask(Bstr(taskName()), Bstr(xml), TASK_CREATE_OR_UPDATE, user,
                                       password, TASK_LOGON_INTERACTIVE_TOKEN, sddl, task.out());
    VariantClear(&user);
    hr(code, "Сохранение автозапуска");
}
} // namespace murik
