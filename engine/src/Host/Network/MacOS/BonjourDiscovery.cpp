#include "Network/MacOS/BonjourDiscovery.h"

#include <arpa/inet.h>
#include <dns_sd.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>

#include <list>
#include <set>

namespace Host::Network {

// A lookup for a service the browser saw: its host and port first, then the host's IPv4 address
struct BonjourLookup {
    enum class Step { Resolving, NeedAddress, Addressing, Done };

    BonjourState* owner = nullptr;
    DNSServiceRef reference = nullptr;
    ServiceInfo info;
    std::string hostTarget;
    uint32_t interfaceIndex = 0;
    Step step = Step::Resolving;
};

struct BonjourState {
    DNSServiceRef registration = nullptr;
    DNSServiceRef browser = nullptr;
    std::string registerError;
    std::list<BonjourLookup> lookups;
    std::set<std::string> found;  // names reported as Found and not yet Lost
    std::vector<DiscoveryEvent> ready;

    BonjourLookup* lookupFor(const std::string& name) {
        for (BonjourLookup& lookup : lookups) {
            if (lookup.info.name == name && lookup.step != BonjourLookup::Step::Done) return &lookup;
        }
        return nullptr;
    }

    void stopLookups() {
        for (BonjourLookup& lookup : lookups) {
            if (lookup.reference != nullptr) DNSServiceRefDeallocate(lookup.reference);
        }
        lookups.clear();
    }
};

namespace {

void DNSSD_API registerCallback(DNSServiceRef, DNSServiceFlags, DNSServiceErrorType error, const char*, const char*,
                                const char*, void* context) {
    BonjourState* state = static_cast<BonjourState*>(context);
    if (error != kDNSServiceErr_NoError)
        state->registerError = "registration failed (code " + std::to_string(error) + ")";
}

void DNSSD_API addressCallback(DNSServiceRef, DNSServiceFlags flags, uint32_t, DNSServiceErrorType error, const char*,
                               const struct sockaddr* address, uint32_t, void* context) {
    BonjourLookup* lookup = static_cast<BonjourLookup*>(context);
    if (error != kDNSServiceErr_NoError || (flags & kDNSServiceFlagsAdd) == 0) return;
    if (address == nullptr || address->sa_family != AF_INET || lookup->step != BonjourLookup::Step::Addressing) return;
    char text[INET_ADDRSTRLEN] = {};
    const sockaddr_in* inet = reinterpret_cast<const sockaddr_in*>(address);
    if (inet_ntop(AF_INET, &inet->sin_addr, text, sizeof(text)) == nullptr) return;
    lookup->info.address = text;
    DiscoveryEvent event;
    event.type = DiscoveryEventType::Found;
    event.service = lookup->info;
    lookup->owner->found.insert(lookup->info.name);
    lookup->owner->ready.push_back(std::move(event));
    lookup->step = BonjourLookup::Step::Done;
}

void DNSSD_API resolveCallback(DNSServiceRef, DNSServiceFlags, uint32_t interfaceIndex, DNSServiceErrorType error,
                               const char*, const char* hostTarget, uint16_t port, uint16_t textLength,
                               const unsigned char* text, void* context) {
    BonjourLookup* lookup = static_cast<BonjourLookup*>(context);
    if (lookup->step != BonjourLookup::Step::Resolving) return;
    if (error != kDNSServiceErr_NoError || hostTarget == nullptr) {
        lookup->step = BonjourLookup::Step::Done;
        return;
    }
    lookup->info.port = ntohs(port);
    lookup->hostTarget = hostTarget;
    lookup->interfaceIndex = interfaceIndex;
    const uint16_t count = TXTRecordGetCount(textLength, text);
    for (uint16_t index = 0; index < count; ++index) {
        char key[256];
        uint8_t valueLength = 0;
        const void* value = nullptr;
        if (TXTRecordGetItemAtIndex(textLength, text, index, sizeof(key), key, &valueLength, &value) !=
            kDNSServiceErr_NoError) {
            continue;
        }
        lookup->info.text[key] = std::string(static_cast<const char*>(value), value == nullptr ? 0 : valueLength);
    }
    // the address lookup starts from poll(), not from inside this reference's own callback
    lookup->step = BonjourLookup::Step::NeedAddress;
}

void DNSSD_API browseCallback(DNSServiceRef, DNSServiceFlags flags, uint32_t interfaceIndex, DNSServiceErrorType error,
                              const char* serviceName, const char* type, const char* domain, void* context) {
    BonjourState* state = static_cast<BonjourState*>(context);
    if (error != kDNSServiceErr_NoError || serviceName == nullptr) return;
    const std::string name = serviceName;
    if (flags & kDNSServiceFlagsAdd) {
        // the same game can show up on several interfaces: one lookup is enough
        if (state->found.count(name) != 0 || state->lookupFor(name) != nullptr) return;
        state->lookups.emplace_back();
        BonjourLookup& lookup = state->lookups.back();
        lookup.owner = state;
        lookup.info.name = name;
        lookup.interfaceIndex = interfaceIndex;
        if (DNSServiceResolve(&lookup.reference, 0, interfaceIndex, serviceName, type, domain, resolveCallback,
                              &lookup) != kDNSServiceErr_NoError) {
            lookup.reference = nullptr;
            lookup.step = BonjourLookup::Step::Done;
        }
    } else {
        BonjourLookup* lookup = state->lookupFor(name);
        if (lookup != nullptr) lookup->step = BonjourLookup::Step::Done;
        if (state->found.erase(name) != 0) {
            DiscoveryEvent event;
            event.type = DiscoveryEventType::Lost;
            event.service.name = name;
            state->ready.push_back(std::move(event));
        }
    }
}

std::string failure(const char* what, DNSServiceErrorType error) {
    return std::string(what) + " failed (Bonjour error " + std::to_string(error) + ")";
}

}  // namespace

BonjourDiscovery::BonjourDiscovery() : state_(new BonjourState) {}

BonjourDiscovery::~BonjourDiscovery() {
    withdraw();
    stopBrowsing();
}

bool BonjourDiscovery::announce(const ServiceInfo& service, std::string* error) {
    if (service.name.empty() || service.port == 0) {
        if (error) *error = "a service needs a name and a port";
        return false;
    }
    if (discoveryTextBytes(service.text) > kMaxDiscoveryTextBytes) {
        if (error) *error = "the text record is too large";
        return false;
    }
    withdraw();
    TXTRecordRef record;
    TXTRecordCreate(&record, 0, nullptr);
    for (const auto& field : service.text) {
        if (field.first.empty() || field.first.find('=') != std::string::npos || field.second.size() > 255 ||
            TXTRecordSetValue(&record, field.first.c_str(), static_cast<uint8_t>(field.second.size()),
                              field.second.data()) != kDNSServiceErr_NoError) {
            TXTRecordDeallocate(&record);
            if (error) *error = "the text field '" + field.first + "' cannot be stored";
            return false;
        }
    }
    state_->registerError.clear();
    const DNSServiceErrorType result =
        DNSServiceRegister(&state_->registration, 0, kDNSServiceInterfaceIndexAny, service.name.c_str(),
                           kDiscoveryServiceType, nullptr, nullptr, htons(service.port), TXTRecordGetLength(&record),
                           TXTRecordGetBytesPtr(&record), registerCallback, state_.get());
    TXTRecordDeallocate(&record);
    if (result != kDNSServiceErr_NoError) {
        state_->registration = nullptr;
        if (error) *error = failure("DNSServiceRegister", result);
        return false;
    }
    return true;
}

void BonjourDiscovery::withdraw() {
    if (state_->registration != nullptr) DNSServiceRefDeallocate(state_->registration);
    state_->registration = nullptr;
}

bool BonjourDiscovery::browse(std::string* error) {
    if (state_->browser != nullptr) return true;
    const DNSServiceErrorType result = DNSServiceBrowse(&state_->browser, 0, kDNSServiceInterfaceIndexAny,
                                                        kDiscoveryServiceType, nullptr, browseCallback, state_.get());
    if (result != kDNSServiceErr_NoError) {
        state_->browser = nullptr;
        if (error) *error = failure("DNSServiceBrowse", result);
        return false;
    }
    return true;
}

void BonjourDiscovery::stopBrowsing() {
    if (state_->browser != nullptr) DNSServiceRefDeallocate(state_->browser);
    state_->browser = nullptr;
    state_->stopLookups();
    state_->found.clear();
    state_->ready.clear();
}

void BonjourDiscovery::poll(std::vector<DiscoveryEvent>& events) {
    // The lookups first: their callbacks never deallocate anything. The browser's callback may end a lookup, but only
    // by marking it done, so the references gathered here stay valid until the pass at the end.
    std::vector<DNSServiceRef> references;
    for (BonjourLookup& lookup : state_->lookups) {
        if (lookup.reference != nullptr && lookup.step != BonjourLookup::Step::Done)
            references.push_back(lookup.reference);
    }
    if (state_->browser != nullptr) references.push_back(state_->browser);
    if (state_->registration != nullptr) references.push_back(state_->registration);

    std::vector<pollfd> descriptors;
    for (DNSServiceRef reference : references) {
        pollfd entry = {};
        entry.fd = DNSServiceRefSockFD(reference);
        entry.events = POLLIN;
        descriptors.push_back(entry);
    }
    if (!descriptors.empty() && ::poll(descriptors.data(), static_cast<nfds_t>(descriptors.size()), 0) > 0) {
        for (size_t index = 0; index < descriptors.size(); ++index) {
            if (descriptors[index].revents & POLLIN) DNSServiceProcessResult(references[index]);
        }
    }

    // Moves lookups along, and drops the finished ones
    for (auto lookup = state_->lookups.begin(); lookup != state_->lookups.end();) {
        if (lookup->step == BonjourLookup::Step::NeedAddress) {
            DNSServiceRefDeallocate(lookup->reference);
            lookup->reference = nullptr;
            lookup->step = BonjourLookup::Step::Addressing;
            if (DNSServiceGetAddrInfo(&lookup->reference, 0, lookup->interfaceIndex, kDNSServiceProtocol_IPv4,
                                      lookup->hostTarget.c_str(), addressCallback,
                                      &*lookup) != kDNSServiceErr_NoError) {
                lookup->reference = nullptr;
                lookup->step = BonjourLookup::Step::Done;
            }
        }
        if (lookup->step == BonjourLookup::Step::Done) {
            if (lookup->reference != nullptr) DNSServiceRefDeallocate(lookup->reference);
            lookup = state_->lookups.erase(lookup);
        } else {
            ++lookup;
        }
    }
    for (DiscoveryEvent& event : state_->ready) events.push_back(std::move(event));
    state_->ready.clear();
}

}  // namespace Host::Network
