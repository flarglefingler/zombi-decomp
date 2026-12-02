#include "Network/LocalAddress.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>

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
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return {};

    for (const ifaddrs* entry = list; entry; entry = entry->ifa_next) {
        if (!entry->ifa_addr || entry->ifa_addr->sa_family != AF_INET) continue;
        if ((entry->ifa_flags & IFF_UP) == 0 || (entry->ifa_flags & IFF_LOOPBACK) != 0) continue;

        const in_addr address = reinterpret_cast<const sockaddr_in*>(entry->ifa_addr)->sin_addr;
        char text[INET_ADDRSTRLEN] = {};
        if (!inet_ntop(AF_INET, &address, text, sizeof text)) continue;

        const std::pair<bool, std::string> item{!isPrivate(ntohl(address.s_addr)), text};
        if (std::find(found.begin(), found.end(), item) == found.end()) found.push_back(item);
    }

    freeifaddrs(list);
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<std::string> result;
    for (const auto& item : found) result.push_back(item.second);

    return result;
}

}  // namespace Host::Network
