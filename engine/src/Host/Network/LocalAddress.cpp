#include "Network/LocalAddress.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#endif
#include <cstdint>

#include <algorithm>

namespace Host::Network {

namespace {

// A private network's address (RFC 1918): what a guest on the same network types
bool isPrivate(uint32_t hostOrder) {
    return (hostOrder >> 24) == 10 || (hostOrder >> 16) == 0xC0A8 || (hostOrder >> 20) == 0xAC1;
}

}  // namespace

std::vector<std::string> localAddresses() {
    std::vector<std::pair<bool, std::string>> found;
    auto add = [&](const in_addr& address) {
        char text[INET_ADDRSTRLEN] = {};
        if (!inet_ntop(AF_INET, &address, text, sizeof text)) return;

        const std::pair<bool, std::string> item{!isPrivate(ntohl(address.s_addr)), text};
        if (std::find(found.begin(), found.end(), item) == found.end()) found.push_back(item);
    };

#ifdef _WIN32
    ULONG size = 15000;
    std::vector<unsigned char> buffer(size);
    auto* adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
    constexpr ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG status = GetAdaptersAddresses(AF_INET, flags, nullptr, adapters, &size);
    if (status == ERROR_BUFFER_OVERFLOW) {
        buffer.resize(size);
        adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
        status = GetAdaptersAddresses(AF_INET, flags, nullptr, adapters, &size);
    }
    if (status != NO_ERROR) return {};
    for (auto* adapter = adapters; adapter; adapter = adapter->Next) {
        if (adapter->OperStatus != IfOperStatusUp || adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        for (auto* entry = adapter->FirstUnicastAddress; entry; entry = entry->Next) {
            auto* addr = entry->Address.lpSockaddr;
            if (addr && addr->sa_family == AF_INET) add(reinterpret_cast<const sockaddr_in*>(addr)->sin_addr);
        }
    }
#else
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return {};

    for (const ifaddrs* entry = list; entry; entry = entry->ifa_next) {
        if (!entry->ifa_addr || entry->ifa_addr->sa_family != AF_INET) continue;
        if ((entry->ifa_flags & IFF_UP) == 0 || (entry->ifa_flags & IFF_LOOPBACK) != 0) continue;

        add(reinterpret_cast<const sockaddr_in*>(entry->ifa_addr)->sin_addr);
    }
    freeifaddrs(list);
#endif
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<std::string> result;
    for (const auto& item : found) result.push_back(item.second);

    return result;
}

}  // namespace Host::Network
