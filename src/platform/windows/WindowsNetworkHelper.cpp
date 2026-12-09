#include "WindowsNetworkHelper.h"
#include <winsock2.h>
#include <iphlpapi.h>
#include <stdio.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <vector>
#include <QLoggingCategory>
#include <QHostAddress>

Q_DECLARE_LOGGING_CATEGORY(lcNetwork)

NetworkHelper &NetworkHelper::instance()
{
    static NetworkHelper *_instance = nullptr;
    if (!_instance) {
        _instance = new WindowsNetworkHelper();
    }
    return *_instance;
}

WindowsNetworkHelper::WindowsNetworkHelper() : NetworkHelper{} { }

QStringList WindowsNetworkHelper::nameservers() const
{
    // start with 64k
    ULONG bufferSize = 65536;
    std::vector<char> buffer;
    IP_ADAPTER_ADDRESSES *addresses = nullptr;

    ULONG result = ERROR_BUFFER_OVERFLOW;
    for (int i = 0; i < 3 && result == ERROR_BUFFER_OVERFLOW; i++) {
        buffer.resize(bufferSize);
        addresses = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());

        result = GetAdaptersAddresses(AF_UNSPEC,
                                      GAA_FLAG_SKIP_UNICAST | GAA_FLAG_SKIP_ANYCAST
                                              | GAA_FLAG_SKIP_MULTICAST
                                              | GAA_FLAG_SKIP_FRIENDLY_NAME,
                                      nullptr, addresses, &bufferSize);
    }

    if (result != NO_ERROR) {
        qCCritical(lcNetwork) << "GetAdaptersAddresses failed with code" << result;
        return {};
    }

    // Deprecated site-local addresses to be ignored
    static const QList<QHostAddress> placeholderServers = {
        QHostAddress(QStringLiteral("fec0:0:0:ffff::1")),
        QHostAddress(QStringLiteral("fec0:0:0:ffff::2")),
        QHostAddress(QStringLiteral("fec0:0:0:ffff::3")),
    };

    QStringList ipv4Servers;
    QStringList ipv6Servers;

    for (auto *adapter = addresses; adapter; adapter = adapter->Next) {
        if (adapter->OperStatus != IfOperStatusUp || adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK) {
            continue;
        }

        for (auto *dnsServer = adapter->FirstDnsServerAddress; dnsServer;
             dnsServer = dnsServer->Next) {
            QHostAddress address(dnsServer->Address.lpSockaddr);
            address.setScopeId({});

            if (address.isNull() || placeholderServers.contains(address)) {
                continue;
            }

            if (address.protocol() == QAbstractSocket::IPv4Protocol) {
                ipv4Servers.push_back(address.toString());
            } else if (!address.isLinkLocal()) {
                ipv6Servers.push_back(address.toString());
            }
        }
    }

    // Prefer IPv4 DNS over IPv6
    QStringList servers = ipv4Servers + ipv6Servers;
    servers.removeDuplicates();

    return servers;
}
