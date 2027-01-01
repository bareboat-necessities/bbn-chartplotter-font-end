/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "discovery.hpp"
#include <chrono>
#include <cstdint>
#include <memory>
#ifdef HELM_AVAHI
#include <avahi-client/lookup.h>
#include <avahi-common/simple-watch.h>
#include <algorithm>

namespace helm::network {
using namespace std::chrono_literals;
namespace {
struct Browse {
    std::vector<std::string> roots;
    unsigned pending{};
    bool complete{};
};
void resolved(AvahiServiceResolver *resolver, AvahiIfIndex, AvahiProtocol, AvahiResolverEvent event,
              const char *, const char *, const char *, const char *, const AvahiAddress *address,
              std::uint16_t port, AvahiStringList *, AvahiLookupResultFlags, void *context) {
    auto &b = *static_cast<Browse *>(context);
    if (event == AVAHI_RESOLVER_FOUND && address && port) {
        char ip[AVAHI_ADDRESS_STR_MAX]{};
        avahi_address_snprint(ip, sizeof(ip), address);
        std::string root = std::string(ip) + ":" + std::to_string(port);
        if (std::ranges::find(b.roots, root) == b.roots.end()) b.roots.push_back(root);
    }
    --b.pending;
    avahi_service_resolver_free(resolver);
}
void browse(AvahiServiceBrowser *browser, AvahiIfIndex index, AvahiProtocol protocol, AvahiBrowserEvent event,
            const char *name, const char *type, const char *domain, AvahiLookupResultFlags, void *context) {
    auto &b = *static_cast<Browse *>(context);
    if (event == AVAHI_BROWSER_ALL_FOR_NOW || event == AVAHI_BROWSER_FAILURE) b.complete = true;
    if (event == AVAHI_BROWSER_NEW && b.pending + b.roots.size() < 16 &&
        avahi_service_resolver_new(avahi_service_browser_get_client(browser), index, protocol, name, type,
                                   domain, AVAHI_PROTO_INET, AvahiLookupFlags(0), resolved, context))
        ++b.pending;
}
} // namespace
std::vector<std::string> discover(const char *type, const std::function<bool()> &cancelled) {
    Browse results;
    std::unique_ptr<AvahiSimplePoll, decltype(&avahi_simple_poll_free)> poll(avahi_simple_poll_new(),
                                                                             avahi_simple_poll_free);
    if (!poll) return {};
    std::unique_ptr<AvahiClient, decltype(&avahi_client_free)> client(
        avahi_client_new(avahi_simple_poll_get(poll.get()), AvahiClientFlags(0), nullptr, nullptr, nullptr),
        avahi_client_free);
    if (!client || !avahi_service_browser_new(client.get(), AVAHI_IF_UNSPEC, AVAHI_PROTO_INET, type, nullptr,
                                              AvahiLookupFlags(0), browse, &results))
        return {};
    const auto end = std::chrono::steady_clock::now() + 1500ms;
    while (!cancelled() && std::chrono::steady_clock::now() < end && (!results.complete || results.pending))
        if (avahi_simple_poll_iterate(poll.get(), 25) < 0) break;
    return results.roots;
}
} // namespace helm::network
#endif
#if defined(_WIN32)
#include <winsock2.h>
#include <windows.h>
#include <windns.h>
#include <algorithm>

namespace helm::network {
namespace {
struct Answers {
    PDNS_RECORD first{};
    Answers(const wchar_t *name, WORD type) {
        DnsQuery_W(name, type, DNS_QUERY_MULTICAST_ONLY, nullptr, &first, nullptr);
    }
    ~Answers() { DnsRecordListFree(first, DnsFreeRecordList); }
};
} // namespace
std::vector<std::string> discover(const char *type, const std::function<bool()> &cancelled) {
    std::vector<std::string> result;
    std::wstring query(type, type + std::char_traits<char>::length(type));
    Answers names((query + L".local").c_str(), DNS_TYPE_PTR);
    for (auto p = names.first; p && !cancelled() && result.size() < 16; p = p->pNext) {
        if (p->wType != DNS_TYPE_PTR) continue;
        Answers srv(p->Data.PTR.pNameHost, DNS_TYPE_SRV);
        for (auto s = srv.first; s && !cancelled(); s = s->pNext) {
            if (s->wType != DNS_TYPE_SRV || !s->Data.SRV.wPort) continue;
            Answers hosts(s->Data.SRV.pNameTarget, DNS_TYPE_A);
            for (auto a = hosts.first; a; a = a->pNext) {
                if (a->wType != DNS_TYPE_A) continue;
                auto ip = reinterpret_cast<const unsigned char *>(&a->Data.A.IpAddress);
                auto address = std::to_string(ip[0]) + "." + std::to_string(ip[1]) + "." +
                               std::to_string(ip[2]) + "." + std::to_string(ip[3]) + ":" +
                               std::to_string(s->Data.SRV.wPort);
                if (std::ranges::find(result, address) == result.end()) result.push_back(address);
            }
        }
    }
    return result;
}
} // namespace helm::network
#elif !defined(HELM_AVAHI)
namespace helm::network {
std::vector<std::string> discover(const char *, const std::function<bool()> &) {
    return {};
}
} // namespace helm::network
#endif
