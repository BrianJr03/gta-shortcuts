#include "ol_loader/pages.hpp"

#include <cerrno>

#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "ol_loader/list.hpp"
#include "ol_loader/saved.hpp"

namespace ol::loader {

namespace {

constexpr uint16_t slidersPort = 9897;
constexpr uint16_t replayPort = 9896;
constexpr uint16_t usualViceTunerPort = 6160;

std::string ownAddress() {
    ifaddrs *all = nullptr;
    std::string address;
    if (getifaddrs(&all) != 0) {
        return address;
    }
    for (const ifaddrs *one = all; one != nullptr && address.empty(); one = one->ifa_next) {
        if (one->ifa_addr == nullptr || one->ifa_addr->sa_family != AF_INET || (one->ifa_flags & IFF_LOOPBACK) != 0 ||
            (one->ifa_flags & IFF_UP) == 0) {
            continue;
        }
        const auto *const in = reinterpret_cast<const sockaddr_in *>(one->ifa_addr);
        char text[INET_ADDRSTRLEN] = {};
        if (in->sin_addr.s_addr != 0 && inet_ntop(AF_INET, &in->sin_addr, text, sizeof text) != nullptr) {
            address = text;
        }
    }
    freeifaddrs(all);
    return address;
}

void addRow(Note &note, std::string_view name, std::string_view value, bool isBelow) {
    NoteRow &row = note.rows[note.count++];
    row = {.below = isBelow};
    copyText(row.name, sizeof row.name, name.data(), name.size());
    copyText(row.buttons, sizeof row.buttons, value.data(), value.size());
}

} // namespace

uint16_t viceTunerPort(std::string_view config) {
    constexpr int32_t least = 1024; /* ViceTuner takes no other */
    constexpr int32_t most = 65535;
    const int32_t port = iniNumber(config, "web_port").value_or(0);
    return port >= least && port <= most ? static_cast<uint16_t>(port) : usualViceTunerPort;
}

bool isListening(uint16_t port) {
    constexpr int patience = 200; /* milliseconds, for a program that hangs; otherwise the answer is there at once */
    const int connection = socket(AF_INET, SOCK_STREAM, 0);
    if (connection < 0) {
        return false;
    }
    sockaddr_in there = {};
    there.sin_family = AF_INET;
    there.sin_port = htons(port);
    there.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bool isOpen = false;
    if (fcntl(connection, F_SETFL, O_NONBLOCK) == 0) {
        isOpen = connect(connection, reinterpret_cast<const sockaddr *>(&there), sizeof there) == 0;
        if (!isOpen && errno == EINPROGRESS) {
            pollfd ready = {.fd = connection, .events = POLLOUT, .revents = 0};
            int error = 0;
            socklen_t size = sizeof error;
            isOpen = poll(&ready, 1, patience) == 1 &&
                     getsockopt(connection, SOL_SOCKET, SO_ERROR, &error, &size) == 0 && error == 0;
        }
    }
    close(connection);
    return isOpen;
}

WebPages findPages(std::string_view viceTunerConfig) {
    const auto ifOpen = [](uint16_t port) { return isListening(port) ? port : uint16_t{0}; };
    return {.address = ownAddress(),
            .sliders = ifOpen(slidersPort),
            .replay = ifOpen(replayPort),
            .viceTuner = ifOpen(viceTunerPort(viceTunerConfig))};
}

void addPages(Note &note, std::string_view list, const WebPages &pages) {
    struct Page {
        std::string_view name;
        uint16_t port;
    };
    const Page all[] = {{"GTA Sliders", pages.sliders}, {"GTA Replay", pages.replay}, {"ViceTuner", pages.viceTuner}};
    if (!wantsPages(list)) {
        return;
    }
    bool hasTitle = false;
    for (const Page &page : all) {
        if (page.port == 0) {
            continue;
        }
        if (!hasTitle) {
            if (note.count + 2 > Note::mostRows) {
                return;
            }
            addRow(note, "Web pages", pages.address, false);
            hasTitle = true;
        }
        if (note.count < Note::mostRows) {
            addRow(note, page.name, "port " + std::to_string(page.port), true);
        }
    }
}

} // namespace ol::loader
