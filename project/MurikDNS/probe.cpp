#include "core.h"
#include <QtNetwork>
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <algorithm>

namespace murik {
QByteArray dnsQuery(quint16 id, const QString &host) {
    auto h = host;
    while (h.endsWith('.'))
        h.chop(1);
    if (h.isEmpty() || h.size() > 253)
        throw Error("Некорректное DNS-имя");
    QByteArray query(12, 0);
    query[0] = char(id >> 8);
    query[1] = char(id & 255);
    query[2] = 1;
    query[5] = 1;
    for (const auto &label : h.split('.')) {
        auto bytes = label.toLatin1();
        if (bytes.isEmpty() || bytes.size() > 63 || QString::fromLatin1(bytes) != label ||
            !QRegularExpression("^[A-Za-z0-9_-]+$").match(label).hasMatch())
            throw Error("Некорректное DNS-имя");
        query.append(char(bytes.size()));
        query.append(bytes);
    }
    query.append(QByteArray::fromHex("0000010001"));
    return query;
}
static int u16(const QByteArray &b, qsizetype at) {
    if (at < 0 || at + 2 > b.size())
        throw Error("Короткий DNS-пакет");
    return (quint8(b[at]) << 8) | quint8(b[at + 1]);
}
static QString readName(const QByteArray &b, qsizetype &offset) {
    qsizetype cursor = offset, end = -1;
    int expanded = 1;
    QSet<qsizetype> seen;
    QStringList parts;
    for (int label = 0; label < 128; label++) {
        if (cursor < 0 || cursor >= b.size() || seen.contains(cursor))
            break;
        seen.insert(cursor);
        int length = quint8(b[cursor++]);
        if (length == 0) {
            offset = end < 0 ? cursor : end;
            return parts.join('.');
        }
        if ((length & 0xc0) == 0xc0) {
            if (cursor >= b.size())
                break;
            if (end < 0)
                end = cursor + 1;
            cursor = ((length & 63) << 8) | quint8(b[cursor]);
            continue;
        }
        if (length > 63 || cursor + length > b.size() || (expanded += length + 1) > 255)
            break;
        parts << QString::fromLatin1(b.constData() + cursor, length);
        cursor += length;
    }
    throw Error("Повреждённое DNS-имя");
}
QStringList dnsReply(const QByteArray &b, quint16 id, const QString &host) {
    if (b.size() < 12 || b.size() > 65535 || u16(b, 0) != id || (quint8(b[2]) & 128) == 0 ||
        (quint8(b[2]) & 0x78) != 0)
        throw Error("Некорректный ответ DNS");
    if ((quint8(b[2]) & 2) || (quint8(b[3]) & 15))
        throw Error("DNS вернул ошибку или неполный ответ");
    if (u16(b, 4) != 1)
        throw Error("Некорректный DNS-вопрос");
    qsizetype at = 12;
    QString expected = host;
    while (expected.endsWith('.'))
        expected.chop(1);
    if (readName(b, at).compare(expected, Qt::CaseInsensitive) != 0 || u16(b, at) != 1 ||
        u16(b, at + 2) != 1)
        throw Error("DNS вернул ответ на другой вопрос");
    at += 4;
    QStringList ips;
    int count = u16(b, 6);
    for (int i = 0; i < count; i++) {
        readName(b, at);
        int type = u16(b, at), klass = u16(b, at + 2), length = u16(b, at + 8);
        at += 10;
        if (at + length > b.size())
            throw Error("Короткие DNS-данные");
        if (type == 1 && klass == 1 && length == 4)
            ips << QString::number(quint8(b[at])) + '.' + QString::number(quint8(b[at + 1])) + '.' +
                       QString::number(quint8(b[at + 2])) + '.' +
                       QString::number(quint8(b[at + 3]));
        at += length;
    }
    ips.removeDuplicates();
    if (ips.isEmpty())
        throw Error("DNS не вернул IPv4-адрес " + host);
    return ips;
}
HttpResult pinnedHttp(const QString &ip, const QUrl &url, const QByteArray &body,
                      const QString &accept, int maximum, const Cancel &cancel, qint64 deadline) {
    checkCancel(cancel);
    if (!ipv4(ip) || url.scheme() != "https" || url.host().isEmpty() || maximum < 1)
        throw Error("Некорректный HTTPS-запрос");
    if (clockMs() >= deadline)
        throw Error("Тайм-аут HTTPS");
    QNetworkAccessManager manager;
    manager.setProxy(QNetworkProxy::NoProxy);
    QUrl pinned = url;
    pinned.setHost(ip);
    QNetworkRequest request(pinned);
    request.setPeerVerifyName(url.host());
    request.setRawHeader("Host", url.host().toUtf8());
    request.setRawHeader("User-Agent", "MurikDNS/3.0.0");
    request.setRawHeader("Accept", accept.toLatin1());
    request.setRawHeader("Accept-Encoding", "identity");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    request.setTransferTimeout(
        static_cast<int>(std::clamp<qint64>(deadline - clockMs(), 1, 30000)));
    auto ssl = QSslConfiguration::defaultConfiguration();
    ssl.setProtocol(QSsl::TlsV1_2OrLater);
    ssl.setPeerVerifyMode(QSslSocket::VerifyPeer);
    request.setSslConfiguration(ssl);
    if (!body.isEmpty())
        request.setHeader(QNetworkRequest::ContentTypeHeader, "application/dns-message");
    QNetworkReply *reply = body.isEmpty() ? manager.get(request) : manager.post(request, body);
    reply->setReadBufferSize(4096);
    QEventLoop loop;
    QTimer timer;
    timer.setInterval(20);
    bool tooLarge = false, timedOut = false;
    QByteArray received;
    auto consume = [&]() {
        while (reply->bytesAvailable() > 0) {
            auto chunk = reply->read(std::min<qint64>(4096, maximum - received.size() + 1));
            if (chunk.isEmpty())
                break;
            if (received.size() + chunk.size() > maximum) {
                tooLarge = true;
                reply->abort();
                return;
            }
            received.append(chunk);
        }
    };
    QObject::connect(reply, &QIODevice::readyRead, &loop, consume);
    QObject::connect(reply, &QNetworkReply::metaDataChanged, &loop, [&]() {
        bool ok = false;
        auto length = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong(&ok);
        if (ok && length > maximum) {
            tooLarge = true;
            reply->abort();
        }
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, [&]() {
        if ((cancel && cancel->load()) || clockMs() >= deadline) {
            timedOut = clockMs() >= deadline;
            reply->abort();
        }
    });
    timer.start();
    if (!reply->isFinished())
        loop.exec();
    timer.stop();
    consume();
    checkCancel(cancel);
    if (tooLarge)
        throw Error("Слишком большой ответ HTTPS");
    if (timedOut)
        throw Error("Тайм-аут HTTPS");
    if (reply->error() != QNetworkReply::NoError)
        throw Error(reply->errorString());
    return {reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), received,
            reply->header(QNetworkRequest::ContentTypeHeader)
                .toString()
                .section(';', 0, 0)
                .trimmed()
                .toLower()};
}
ProbeReply NativeProbe::check(const Profile &profile, bool doh, bool https, const QString &host,
                              const Cancel &cancel, qint64 deadline) {
    ProbeReply result;
    QStringList errors;
    for (const auto &ip : profile.addresses) {
        checkCancel(cancel);
        if (clockMs() >= deadline)
            break;
        try {
            quint16 id = static_cast<quint16>(QRandomGenerator::global()->generate());
            auto query = dnsQuery(id, host);
            QByteArray reply;
            auto begin = clockMs();
            if (doh) {
                auto response = pinnedHttp(ip, QUrl(profile.doh), query, "application/dns-message",
                                           65535, cancel, deadline);
                if (response.status != 200 || response.contentType != "application/dns-message")
                    throw Error("Неподходящий ответ DoH (HTTP " + QString::number(response.status) +
                                ")");
                reply = response.body;
            } else {
                QUdpSocket socket;
                socket.connectToHost(QHostAddress(ip), 53);
                if (socket.write(query) != query.size())
                    throw Error("Не удалось отправить DNS");
                while (!socket.hasPendingDatagrams()) {
                    checkCancel(cancel);
                    if (clockMs() >= deadline)
                        throw Error("Тайм-аут DNS");
                    socket.waitForReadyRead(20);
                }
                auto size = socket.pendingDatagramSize();
                if (size < 12 || size > 65535)
                    throw Error("Некорректная длина DNS");
                reply.resize(size);
                if (socket.readDatagram(reply.data(), reply.size()) != size)
                    throw Error("Неполный DNS-ответ");
            }
            result.answers = dnsReply(reply, id, host);
            result.server = ip;
            result.dnsOk = true;
            result.dnsMs = static_cast<double>(clockMs() - begin);
            if (!https)
                return result;
            for (const auto &address : result.answers.mid(0, 2)) {
                try {
                    begin = clockMs();
                    auto response = pinnedHttp(address, QUrl("https://" + host + "/cdn-cgi/trace"),
                                               {}, "text/plain", 16384, cancel, deadline);
                    auto text = QString::fromUtf8(response.body);
                    auto source = QRegularExpression("(?:^|\\n)ip=([^\\r\\n]+)").match(text);
                    auto country =
                        QRegularExpression("(?:^|\\n)loc=([A-Z]{2})(?:\\r?\\n|$)").match(text);
                    QHostAddress sourceIp(source.captured(1));
                    if (response.status != 200 || !source.hasMatch() || sourceIp.isNull() ||
                        !country.hasMatch())
                        throw Error("Вместо диагностики получена другая страница");
                    result.httpOk = true;
                    result.httpsMs = static_cast<double>(clockMs() - begin);
                    return result;
                } catch (const Canceled &) {
                    throw;
                } catch (const std::exception &e) {
                    errors << message(e);
                }
            }
        } catch (const Canceled &) {
            throw;
        } catch (const std::exception &e) {
            errors << message(e);
        }
    }
    checkCancel(cancel);
    result.error = errors.isEmpty() ? "Тайм-аут" : errors.join("; ");
    return result;
}
std::optional<double> pingIp(const QString &ip) {
    QHostAddress address(ip);
    if (address.protocol() != QAbstractSocket::IPv4Protocol)
        return {};
    HANDLE handle = IcmpCreateFile();
    if (handle == INVALID_HANDLE_VALUE)
        return {};
    char data[] = "MurikDNS";
    QByteArray buffer(sizeof(ICMP_ECHO_REPLY) + sizeof(data) + 16, 0);
    auto count = IcmpSendEcho(handle, htonl(address.toIPv4Address()), data, sizeof(data), nullptr,
                              buffer.data(), static_cast<DWORD>(buffer.size()), 800);
    std::optional<double> result;
    if (count) {
        auto *reply = reinterpret_cast<ICMP_ECHO_REPLY *>(buffer.data());
        if (reply->Status == IP_SUCCESS)
            result = static_cast<double>(reply->RoundTripTime);
    }
    IcmpCloseHandle(handle);
    return result;
}
} // namespace murik
