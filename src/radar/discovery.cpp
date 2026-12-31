#include "client.hpp"
#ifdef HELM_AVAHI
#include <avahi-client/lookup.h>
#include <avahi-common/simple-watch.h>
#include <algorithm>

namespace helm::radar {
namespace {
struct Browse {
    std::vector<std::string> roots;
    unsigned pending{};
    bool complete{};
};
void resolved(AvahiServiceResolver *resolver, AvahiIfIndex, AvahiProtocol, AvahiResolverEvent event, const char *,
              const char *, const char *, const char *, const AvahiAddress *address, std::uint16_t port,
              AvahiStringList *, AvahiLookupResultFlags, void *context) {
    auto &b = *static_cast<Browse *>(context);
    if (event == AVAHI_RESOLVER_FOUND && address && port) {
        char ip[AVAHI_ADDRESS_STR_MAX]{};
        avahi_address_snprint(ip, sizeof(ip), address);
        std::string root = "http://" + std::string(ip) + ":" + std::to_string(port);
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
        avahi_service_resolver_new(avahi_service_browser_get_client(browser), index, protocol, name, type, domain,
                                   AVAHI_PROTO_INET, AvahiLookupFlags(0), resolved, context))
        ++b.pending;
}
} // namespace
std::vector<std::string> servers(const std::function<bool()> &cancelled) {
    Browse results;
    std::unique_ptr<AvahiSimplePoll, decltype(&avahi_simple_poll_free)> poll(avahi_simple_poll_new(),
                                                                             avahi_simple_poll_free);
    if (!poll) return {};
    std::unique_ptr<AvahiClient, decltype(&avahi_client_free)> client(
        avahi_client_new(avahi_simple_poll_get(poll.get()), AvahiClientFlags(0), nullptr, nullptr, nullptr),
        avahi_client_free);
    if (!client || !avahi_service_browser_new(client.get(), AVAHI_IF_UNSPEC, AVAHI_PROTO_INET, "_mayara-http._tcp",
                                              nullptr, AvahiLookupFlags(0), browse, &results))
        return {};
    const auto end = Clock::now() + 1500ms;
    while (!cancelled() && Clock::now() < end && (!results.complete || results.pending))
        if (avahi_simple_poll_iterate(poll.get(), 25) < 0) break;
    return results.roots;
}
} // namespace helm::radar
#endif
