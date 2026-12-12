#pragma once

// LocalAddress: this machine's IPv4 addresses a guest on another machine could reach (docs/after-finishing/coop.md 12.25): the
// co-op lobby shows the first one with its port, for the host to read out or copy. The loopback is left out; a Tailscale
// address (100.x) is one of them when Tailscale is up. getifaddrs on POSIX, GetAdaptersAddresses on Windows. Ours.

#include <string>
#include <vector>

namespace Host::Network {

// The addresses, dotted, a private network's (192.168/10/172.16-31) first, then the others; empty when there is none
std::vector<std::string> localAddresses();

}  // namespace Host::Network
