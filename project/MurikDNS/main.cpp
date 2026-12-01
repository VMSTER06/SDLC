#include "window.h"
#include <QtNetwork>
#include <windows.h>
#include <shellapi.h>

static QString value(const QStringList &args, const QString &key) {
    auto i = args.indexOf(key);
    return i >= 0 && i + 1 < args.size() ? args[i + 1] : QString();
}
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName("MurikDNS");
    QCoreApplication::setApplicationVersion("3.0.1");
    QCoreApplication::setOrganizationName("Murik");
    QApplication::setStyle("Fusion");
    QApplication::setFont(murik::uiFont("Segoe UI", 10.5));
    app.setQuitOnLastWindowClosed(false);
    QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
    auto arguments = app.arguments();
    bool selfTest = arguments.contains("--self-test"),
         preview = arguments.contains("--preview") || arguments.contains("--smoke-test") ||
                   arguments.contains("--inspect") || arguments.contains("--benchmark") ||
                   arguments.contains("--probe"),
         startup = arguments.contains("--startup");
    app.setProperty("selfTest", selfTest);
    QString result = value(arguments, "--result");
    murik::Storage storage;
    HANDLE mutex = nullptr;
    bool owns = false;
    try {
        if (!QSslSocket::setActiveBackend("schannel") || !QSslSocket::supportsSsl())
            throw murik::Error("Не найден TLS-модуль Windows. Распакуй весь архив Murik DNS.");
        if (selfTest) {
            auto tests = murik::runCoreTests();
            tests.append(murik::runInterfaceTests());
            if (!result.isEmpty())
                murik::Storage::write(result, {{"Ok", true},
                                               {"Tests", QJsonArray::fromStringList(tests)},
                                               {"Count", tests.size()},
                                               {"TlsBackend", QSslSocket::activeBackend()}});
            return 0;
        }
        if (arguments.contains("--tray-lifecycle-test"))
            return murik::runTrayProcessTest(result);
        if (!preview && !murik::administrator()) {
            if (startup) {
                storage.log("Autostart requires elevated interactive task; save startup in app.");
                return 1;
            }
            QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
            QString params = startup ? "--startup" : QString();
            SHELLEXECUTEINFOW info{};
            info.cbSize = sizeof(info);
            info.lpVerb = L"runas";
            info.lpFile = reinterpret_cast<LPCWSTR>(exe.utf16());
            info.lpParameters = reinterpret_cast<LPCWSTR>(params.utf16());
            info.nShow = SW_SHOWNORMAL;
            if (!ShellExecuteExW(&info))
                throw murik::Error("Запуск от администратора отменён");
            return 0;
        }
        murik::WindowsNetwork network;
        murik::NativeProbe probe;
        if (arguments.contains("--inspect")) {
            QJsonArray adapters;
            for (const auto &a : network.adapters())
                adapters.append(
                    QJsonObject{{"Guid", a.guid},
                                {"Name", a.name},
                                {"Up", a.up},
                                {"HasRoute", a.route},
                                {"Index", a.index},
                                {"Metric", a.metric},
                                {"NetworkName", a.networkName},
                                {"IPv4", a.addresses},
                                {"StaticDns", QJsonArray::fromStringList(network.dns(a.guid))}});
            if (!result.isEmpty())
                murik::Storage::write(result, {{"Ok", true},
                                               {"SupportsDoh", network.supportsDoh()},
                                               {"Adapters", adapters},
                                               {"State", storage.state().json()},
                                               {"TlsBackend", QSslSocket::activeBackend()}});
            return 0;
        }
        if (arguments.contains("--probe")) {
            auto p = storage.preferences();
            auto f = murik::findProfile(p.profile);
            auto reply =
                probe.check(*f, network.supportsDoh(), true, "chatgpt.com",
                            std::make_shared<std::atomic_bool>(false), murik::clockMs() + 8000);
            if (!result.isEmpty())
                murik::Storage::write(result, {{"Ok", reply.dnsOk && reply.httpOk},
                                               {"DnsOk", reply.dnsOk},
                                               {"HttpsOk", reply.httpOk},
                                               {"Server", reply.server},
                                               {"Message", reply.error}});
            return reply.dnsOk ? 0 : 2;
        }
        if (arguments.contains("--benchmark")) {
            auto all = network.adapters();
            auto a =
                std::find_if(all.begin(), all.end(), [](const auto &n) { return n.up && n.route; });
            if (a == all.end())
                throw murik::Error("Нет готовой сети");
            murik::Benchmarks benchmark{storage, probe};
            auto run = benchmark.run(*a, storage.preferences(), network.supportsDoh(),
                                     std::make_shared<std::atomic_bool>(false));
            if (!result.isEmpty())
                murik::Storage::write(result, run.json());
            return run.best.isEmpty() ? 2 : 0;
        }
        if (!preview) {
            QString name = "Local\\WebShiftDnsSwitcher-" + murik::userName();
            mutex = CreateMutexW(nullptr, FALSE, reinterpret_cast<LPCWSTR>(name.utf16()));
            if (!mutex)
                throw murik::Error("Не удалось создать блокировку приложения");
            auto wait = WaitForSingleObject(mutex, 0);
            owns = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
            if (!owns) {
                if (!startup)
                    QMessageBox::information(nullptr, "Murik DNS",
                                             "Murik DNS уже запущен. Закрой старую версию через "
                                             "трей → Выход и запусти новый ярлык.");
                CloseHandle(mutex);
                return 0;
            }
        }
        int code = 0;
        {
            murik::Window window(storage, network, probe, preview, startup);
            bool hidden = startup && storage.preferences().startMinimized && !preview;
            if (!hidden)
                window.show();
            if (arguments.contains("--smoke-test")) {
                if (result.isEmpty())
                    result = QDir::tempPath() + "/murik-native-smoke.json";
                auto timer = new QTimer(&window);
                timer->setInterval(50);
                auto deadline = murik::clockMs() + 45000;
                QObject::connect(timer, &QTimer::timeout, &window, [&, timer, deadline]() {
                    if (murik::clockMs() > deadline) {
                        murik::Storage::write(result,
                                              {{"Ok", false}, {"Error", "Preview timeout"}});
                        app.exit(3);
                    } else if (window.ready() && window.idle()) {
                        timer->stop();
                        try {
                            window.screenshots(result);
                            app.exit(0);
                        } catch (const std::exception &e) {
                            murik::Storage::write(result,
                                                  {{"Ok", false}, {"Error", murik::message(e)}});
                            app.exit(1);
                        }
                    }
                });
                timer->start();
            }
            QObject::connect(&window, &QObject::destroyed, &app, &QApplication::quit);
            QObject::connect(&app, &QGuiApplication::lastWindowClosed, &app, [&]() {
                if (preview)
                    app.quit();
            });
            code = app.exec();
        }
        if (owns)
            ReleaseMutex(mutex);
        if (mutex)
            CloseHandle(mutex);
        return code;
    } catch (const std::exception &e) {
        storage.log(murik::message(e));
        if (!result.isEmpty()) {
            try {
                murik::Storage::write(result, {{"Ok", false}, {"Error", murik::message(e)}});
            } catch (...) {
            }
        }
        if (!selfTest && !preview && !startup)
            QMessageBox::critical(nullptr, "Murik DNS", murik::message(e));
        if (owns)
            ReleaseMutex(mutex);
        if (mutex)
            CloseHandle(mutex);
        return 1;
    }
}
