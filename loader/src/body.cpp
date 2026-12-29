#include "ol_loader/body.hpp"

#include <algorithm>
#include <charconv>
#include <cstring>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "ol_loader/log.hpp"

namespace ol::loader {

namespace {

constexpr uint16_t port = 9897;

/* Takes the part up to the next separator off a text. */
std::string_view next(std::string_view &text, char separator) {
    const size_t end = text.find(separator);
    const std::string_view part = text.substr(0, end);
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    return part;
}

bool readNumber(std::string_view text, int32_t least, int32_t most, int32_t &out) {
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
    return error == std::errc() && end == text.data() + text.size() && out >= least && out <= most;
}

template <typename T, size_t size>
bool readNumbers(std::string_view text, int32_t count, int32_t least, int32_t most, T (&out)[size]) {
    for (int32_t i = 0; i < count; i++) {
        int32_t number = 0;
        if (!readNumber(next(text, ' '), least, most, number)) {
            return false;
        }
        out[i] = static_cast<T>(number);
    }
    return text.empty();
}

/* The parts of a line are separated with tabs. */
bool readLine(std::string_view line, BodyState &state) {
    constexpr int32_t least = -100;
    constexpr int32_t most = 150;
    const std::string_view kind = next(line, '\t');
    int32_t who = 0;
    if (kind == "state") {
        return readNumber(next(line, '\t'), 0, 1, state.isOn) && readNumber(next(line, '\t'), -1, 1, state.playing) &&
               readNumber(next(line, '\t'), 0, 1, state.showsOwn) && readNumber(next(line, '\t'), 0, 1, state.keeps);
    }
    if (kind == "text") {
        copyText(state.text, sizeof state.text, line.data(), line.size());
        return true;
    }
    if (kind == "group") {
        if (state.groupCount >= BodyState::mostGroups) {
            return false;
        }
        copyText(state.groups[state.groupCount++], sizeof state.groups[0], line.data(), line.size());
        return true;
    }
    if (kind == "control") {
        int32_t group = 0;
        int32_t lowest = 0;
        if (state.controlCount >= BodyState::mostControls || !readNumber(next(line, '\t'), 0, state.groupCount - 1, group) ||
            !readNumber(next(line, '\t'), least, 0, lowest)) {
            return false;
        }
        BodyState::Control &control = state.controls[state.controlCount++];
        control.group = static_cast<int16_t>(group);
        control.least = static_cast<int16_t>(lowest);
        copyText(control.name, sizeof control.name, line.data(), line.size());
        return true;
    }
    if (kind == "own-most") {
        return readNumber(line, 0, BodyState::mostPresets, state.mostOwn);
    }
    if (kind == "preset" || kind == "own") { /* the built-in ones are called by their place */
        int32_t id = state.presetCount;
        const bool isOwn = kind == "own";
        if (state.presetCount >= BodyState::mostPresets || !readNumber(next(line, '\t'), 0, 1, who) ||
            (isOwn && !readNumber(next(line, '\t'), 0, 1'000'000'000, id))) {
            return false;
        }
        BodyState::Preset &preset = state.presets[state.presetCount++];
        const std::string_view name = next(line, '\t');
        preset.who = who;
        preset.id = id;
        preset.isOwn = isOwn ? 1 : 0;
        copyText(preset.name, sizeof preset.name, name.data(), name.size());
        return readNumbers(line, state.controlCount, least, most, preset.sliders);
    }
    if (kind == "sliders") {
        return readNumber(next(line, '\t'), 0, 1, who) && readNumbers(line, state.controlCount, least, most, state.sliders[who]);
    }
    if (kind == "have") {
        return readNumber(next(line, '\t'), 0, 1, who) && readNumbers(line, state.controlCount, -1, 1, state.have[who]);
    }
    return true; /* of a newer version */
}

/* What GTA Sliders answers, without the head. Nothing when it isn't there. */
std::optional<std::string> ask(const char *method, const std::string &path) {
    constexpr size_t most = 0x10000;
    const int connection = socket(AF_INET, SOCK_STREAM, 0);
    if (connection < 0) {
        return std::nullopt;
    }
    const timeval limit = {.tv_sec = 2, .tv_usec = 0};
    setsockopt(connection, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    setsockopt(connection, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
    sockaddr_in there = {};
    there.sin_family = AF_INET;
    there.sin_port = htons(port);
    there.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const std::string request =
        std::string(method) + ' ' + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\nX-Body-Sliders: 1\r\n\r\n";
    std::string answer;
    if (connect(connection, reinterpret_cast<const sockaddr *>(&there), sizeof there) == 0 &&
        send(connection, request.data(), request.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(request.size())) {
        char part[4096];
        ssize_t size = 0;
        while (answer.size() < most && (size = recv(connection, part, sizeof part, 0)) > 0) {
            answer.append(part, static_cast<size_t>(size));
        }
    }
    close(connection);
    const size_t head = answer.find("\r\n\r\n");
    if (!answer.starts_with("HTTP/1.1 200") || head == std::string::npos) {
        return std::nullopt;
    }
    return answer.substr(head + 4);
}

} // namespace

std::optional<BodyState> readBody(std::string_view text) {
    BodyState state = {};
    if (next(text, '\n') != "Body Sliders menu 1") {
        return std::nullopt;
    }
    while (!text.empty()) {
        const std::string_view line = next(text, '\n');
        if (line == "end") {
            return state;
        }
        if (!readLine(line, state)) {
            return std::nullopt;
        }
    }
    return std::nullopt; /* cut off */
}

std::string pathOf(BodyAsk what, const int32_t (&numbers)[3]) {
    const auto number = [&](int32_t i) { return '/' + std::to_string(numbers[i]); };
    switch (what) {
    case BodyAsk::Set:
        return "/set" + number(0) + number(1) + number(2);
    case BodyAsk::Preset:
        return "/preset" + number(0) + number(1);
    case BodyAsk::Save:
        return "/save" + number(0) + '/'; /* without a name GTA Sliders picks one */
    case BodyAsk::Reset:
        return "/reset" + number(0);
    case BodyAsk::Reapply:
        return "/reapply";
    case BodyAsk::ShowOwn:
        return "/own";
    case BodyAsk::Keep:
        return numbers[0] != 0 ? "/keep/on" : "/keep/off";
    default:
        return "";
    }
}

/* Forced: also when it is the same. The menu goes by what it asked for until then. */
void BodyLink::refresh(bool isForced) {
    const std::optional<std::string> answer = ask("GET", "/menu");
    const BodyState now = (answer ? readBody(*answer) : std::nullopt).value_or(BodyState{});
    if (!isForced && std::memcmp(&now, &given_, sizeof now) == 0) {
        return;
    }
    if (now.isOn != given_.isOn) {
        log("body menu: ", now.isOn != 0 ? "on" : answer ? "off" : "off, GTA Sliders is not running");
    }
    given_ = now;
    block_.setBody(now);
}

void BodyLink::poll(uint64_t milliseconds) {
    constexpr uint64_t pause = 1000;
    BodyRequest &request = block_.bodyRequest;
    const uint32_t asked = __atomic_load_n(&request.asked, __ATOMIC_ACQUIRE);
    const bool isAsked = asked != done_;
    bool isLost = false;
    if (isAsked) {
        const std::string path = pathOf(request.what, {request.numbers[0], request.numbers[1], request.numbers[2]});
        isLost = !path.empty() && !ask("POST", path);
        if (isLost) {
            log("body menu: no answer to ", path);
        }
        done_ = asked;
        /* While a slider moves, every step has the next one behind it: the state can wait. */
        if (request.what != BodyAsk::Set) {
            usleep(150'000); /* until it is on the body */
        }
    }
    if (isLost || (isAsked && request.what != BodyAsk::Set) || milliseconds >= nextRefresh_) {
        refresh(isLost);
        nextRefresh_ = milliseconds + pause;
    }
    if (isAsked) {
        __atomic_store_n(&request.answered, asked, __ATOMIC_RELEASE);
    }
}

} // namespace ol::loader
