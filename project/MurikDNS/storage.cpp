#include "core.h"
#include <windows.h>

namespace murik {
Storage::Storage(QString directory) : root(std::move(directory)) {
    if (root.isEmpty()) {
        auto local = qEnvironmentVariable("LOCALAPPDATA");
        if (local.isEmpty())
            throw Error("Не найден каталог LOCALAPPDATA");
        root = local + "/WebShiftDnsSwitcher";
    }
    root = QDir::cleanPath(root);
}
QJsonObject Storage::read(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        throw Error("Не удалось прочитать файл: " + path);
    if (f.size() > 4 * 1024 * 1024)
        throw Error("Слишком большой файл настроек");
    QJsonParseError e;
    auto j = QJsonDocument::fromJson(f.readAll(), &e);
    if (e.error != QJsonParseError::NoError || !j.isObject())
        throw Error("Повреждён файл настроек: " + path);
    return j.object();
}
void Storage::write(const QString &path, const QJsonObject &data) {
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        throw Error("Не удалось создать каталог настроек");
    auto temporary = path + "." + QUuid::createUuid().toString(QUuid::Id128) + ".tmp";
    auto bytes = QJsonDocument(data).toJson(QJsonDocument::Indented);
    HANDLE h = CreateFileW(reinterpret_cast<LPCWSTR>(temporary.utf16()), GENERIC_WRITE, 0, nullptr,
                           CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        throw Error("Не удалось записать временный файл");
    bool good = true;
    qsizetype offset = 0;
    while (offset < bytes.size()) {
        DWORD written = 0;
        if (!WriteFile(h, bytes.constData() + offset, static_cast<DWORD>(bytes.size() - offset),
                       &written, nullptr) ||
            written == 0) {
            good = false;
            break;
        }
        offset += written;
    }
    if (good)
        good = FlushFileBuffers(h) != 0;
    CloseHandle(h);
    if (!good) {
        DeleteFileW(reinterpret_cast<LPCWSTR>(temporary.utf16()));
        throw Error("Не удалось сохранить настройки на диск");
    }
    BOOL result = FALSE;
    if (QFileInfo::exists(path)) {
        auto previous = path + ".previous";
        result = ReplaceFileW(reinterpret_cast<LPCWSTR>(path.utf16()),
                              reinterpret_cast<LPCWSTR>(temporary.utf16()),
                              reinterpret_cast<LPCWSTR>(previous.utf16()), 0, nullptr, nullptr);
    } else
        result = MoveFileExW(reinterpret_cast<LPCWSTR>(temporary.utf16()),
                             reinterpret_cast<LPCWSTR>(path.utf16()), MOVEFILE_WRITE_THROUGH);
    if (!result) {
        auto error = GetLastError();
        DeleteFileW(reinterpret_cast<LPCWSTR>(temporary.utf16()));
        throw Error("Не удалось заменить файл настроек, код " + QString::number(error));
    }
}
void Storage::log(const QString &s) const {
    QDir().mkpath(root);
    QFile f(root + "/smartdns-native.log");
    if (f.open(QIODevice::Append))
        f.write((QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs) + " " + s + "\n")
                    .toUtf8());
}
Preferences Storage::preferences() const {
    auto path = root + "/preferences.json";
    if (!QFileInfo::exists(path))
        return {};
    try {
        return Preferences::fromJson(read(path));
    } catch (const std::exception &e) {
        log(message(e));
        Preferences p;
        p.autoConnect = false;
        return p;
    }
}
void Storage::save(const Preferences &p) const {
    write(root + "/preferences.json", p.json());
}
static State legacyState(const QJsonObject &o) {
    State s;
    auto b = Backup::fromJson(o, true);
    s.active = true;
    s.guid = b.guid;
    s.profile = str(o, "ActiveProfile");
    s.adapters.push_back(b);
    auto g = field(o, "GlobalDohMode");
    if (!g.isNull() && !g.isUndefined()) {
        if (!g.isString())
            throw Error("Некорректная старая копия DoH");
        s.global = g.toString();
    }
    auto entries = field(o, "DohEntries");
    if (!entries.isUndefined() && !entries.isArray())
        throw Error("Некорректная старая копия DoH");
    for (auto v : entries.toArray())
        s.doh.push_back(Doh::fromJson(v.toObject()));
    s.validate();
    return s;
}
State Storage::state() const {
    QString path = root + "/connection-state.json";
    if (QFileInfo::exists(path) || QFileInfo::exists(path + ".recovery")) {
        for (const auto &candidate : QStringList{path, path + ".recovery"})
            try {
                return State::fromJson(read(candidate));
            } catch (const std::exception &e) {
                log(message(e));
            }
        throw Error("Копии настроек повреждены. Новые настройки не применены; файлы сохранены.");
    }
    path = root + "/backup.json";
    if (!QFileInfo::exists(path) && !QFileInfo::exists(path + ".recovery") &&
        !QFileInfo::exists(path + ".active"))
        return {};
    for (const auto &candidate : QStringList{path, path + ".recovery"})
        try {
            return legacyState(read(candidate));
        } catch (const std::exception &e) {
            log(message(e));
        }
    throw Error("Не удалось прочитать копию старой версии. Настройки не изменены.");
}
void Storage::save(const State &s) const {
    s.validate();
    write(root + "/connection-state.json.recovery", s.json());
    write(root + "/connection-state.json", s.json());
}
void Storage::archive(const State &s, const QString &reason) const {
    write(root + "/history/" + QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss") + "-" +
              reason + "-" + QUuid::createUuid().toString(QUuid::Id128) + ".json",
          s.json());
}
std::optional<State> Storage::pending(const QString &guid) const {
    auto id = guidKey(guid);
    if (id.isEmpty())
        throw Error("Некорректный идентификатор адаптера");
    auto path = root + "/pending/" + QUuid(id).toString(QUuid::WithoutBraces) + ".json";
    if (!QFileInfo::exists(path))
        return {};
    auto s = legacyState(read(path));
    if (s.guid != id)
        throw Error("Адаптер не совпадает с сохранённой копией");
    return s;
}
void Storage::completePending(const QString &guid) const {
    auto id = guidKey(guid);
    if (id.isEmpty())
        throw Error("Некорректный идентификатор адаптера");
    auto path = root + "/pending/" + QUuid(id).toString(QUuid::WithoutBraces) + ".json";
    if (!QFileInfo::exists(path))
        return;
    auto target = root + "/history/" + QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss") +
                  "-pending-restored-" + QUuid::createUuid().toString(QUuid::Id128) + ".json";
    QDir().mkpath(QFileInfo(target).absolutePath());
    if (!QFile::rename(path, target))
        throw Error("Не удалось архивировать исходную копию адаптера");
}
} // namespace murik
