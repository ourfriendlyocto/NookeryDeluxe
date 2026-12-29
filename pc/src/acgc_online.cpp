#include "acgc/online.hpp"

#include "acgc/game_text.hpp"
#include "acgc/ui/localization.hpp"
#include "pc_online.h"
#include "pc_platform.h"

#include <borealis/log.hpp>
#include <borealis/net.hpp>

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <memory>
#include <random>
#include <span>
#include <string_view>
#include <vector>

#if defined(_WIN32)
/* Otherwise Windows turns min and max into macros, which breaks std::min */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <WinSock2.h>
#include <WS2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace acgc::online {
namespace {

namespace net = borealis::net;

constexpr borealis::Log Log{ "acgc::online" };

static_assert(std::endian::native == std::endian::little, "messages are sent as they are in memory");

constexpr uint32_t kMagic = 0x564B4F4E; /* "NOKV" */
/* Raise whenever a message or pc_online_state changes. Both sides must match. */
constexpr uint16_t kVersion = 1;

constexpr size_t kMaxTownSize = 1024 * 1024;
constexpr size_t kMaxSmallMessage = 1024;
constexpr size_t kMaxQueuedStates = 32 * 1024;

constexpr Uint64 kStateIntervalMs = 33;
constexpr Uint64 kPingIntervalMs = 2000;
constexpr Uint64 kSilenceLimitMs = 30000;
constexpr Uint64 kHelloLimitMs = 10000;
constexpr Uint64 kWrongCodeWaitMs = 2000;
constexpr Uint64 kNoticeMs = 7000;

enum class Message : uint8_t {
    Hello,
    Refuse,
    Town,
    State,
    Design,
    Chat,
    Ping,
    Bye,
};

enum class Refusal : uint8_t {
    Busy,
    Version,
    Code,
    SameTown,
    NotReady,
    Count,
};

struct Header {
    uint32_t size;
    uint8_t type;
    uint8_t pad[3];
};
static_assert(sizeof(Header) == 8);

struct Hello {
    uint32_t magic;
    uint16_t version;
    uint16_t landId;
    char code[kCodeLength];
    uint8_t name[PC_ONLINE_NAME_LEN];
    uint8_t pad[2];
};
static_assert(sizeof(Hello) == 24);

struct TownInfo {
    uint16_t landId;
    uint8_t hostName[PC_ONLINE_NAME_LEN];
    uint8_t townName[PC_ONLINE_NAME_LEN];
    uint8_t pad[2];
};
static_assert(sizeof(TownInfo) == 20);

struct Notice {
    std::array<u8, PC_ONLINE_NOTICE_LEN + PC_ONLINE_NAME_LEN + 2> text{};
    int length = 0;
    Uint64 until = 0;
};

struct Peer {
    net::SocketId socket = 0;
    std::vector<std::byte> inbox;
    Uint64 connectedAt = 0;
    Uint64 heardAt = 0;
    Uint64 sentAt = 0;
};

std::unique_ptr<net::Context> sNet;
Phase sPhase = Phase::Off;
std::string sError;
net::SocketId sListener = 0;
Peer sPeer;
std::string sCode;
std::string sJoinCode;
int sGateLand = 0;
int sTownLand = 0;
bool sArrived = false;
Uint64 sWrongCodeUntil = 0;

std::array<u8, PC_ONLINE_NAME_LEN> sPeerName{};
std::array<u8, PC_ONLINE_NAME_LEN> sTownName{};

pc_online_state sLocal{};
pc_online_design sLocalDesign{};
bool sLocalNew = false;
bool sDesignNew = false;
bool sDesignSet = false;
Uint64 sStateSentAt = 0;

std::deque<Notice> sNotices;

std::string to_utf8(std::span<const u8> name) {
    size_t length = name.size();
    while (length > 0 && (name[length - 1] == ' ' || name[length - 1] == 0)) {
        --length;
    }
    std::string result;
    for (size_t i = 0; i < length; ++i) {
        const auto letter = text::encode(name[i]);
        result += letter.empty() ? std::string_view{ "?" } : letter;
    }
    return result;
}

std::vector<u8> to_game_text(std::string_view text, size_t limit) {
    std::vector<u8> result;
    while (!text.empty() && result.size() < limit) {
        size_t consumed = 0;
        const int code = text::decode(text, consumed);
        text.remove_prefix(std::clamp<size_t>(consumed, 1, text.size()));
        /* No text codes or line breaks. */
        if (code >= 0 && code <= 0xFF && code != 0x7F && code != 0xCD) {
            result.push_back(static_cast<u8>(code));
        }
    }
    return result;
}

void add_notice(std::span<const u8> text) {
    Notice notice;
    notice.length = static_cast<int>((std::min)(text.size(), notice.text.size()));
    std::copy_n(text.begin(), notice.length, notice.text.begin());
    notice.until = SDL_GetTicks() + kNoticeMs;
    sNotices.push_back(notice);
    while (sNotices.size() > PC_ONLINE_NOTICE_NUM) {
        sNotices.pop_front();
    }
}

void add_notice(const std::string& text) {
    add_notice(to_game_text(text, PC_ONLINE_NOTICE_LEN));
}

bool town_path(const char* name, std::string* path) {
    char buffer[1024];
    if (!pc_platform_user_path("save/online", buffer, sizeof(buffer))) {
        return false;
    }
    std::error_code error;
    const std::u8string folder(reinterpret_cast<const char8_t*>(buffer));
    std::filesystem::create_directories(std::filesystem::path(folder), error);
    *path = std::string(buffer) + "/" + name;
    return true;
}

std::filesystem::path as_path(const std::string& path) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(path.c_str())));
}

/* The save code keeps backups beside a town, and would fall back to those of an earlier visit. */
void remove_town(const std::string& path) {
    for (const char* suffix : { "", ".bak1", ".bak2", ".bak3", ".temp", ".write", ".write.temp", ".tmp" }) {
        std::error_code error;
        std::filesystem::remove(as_path(path + suffix), error);
    }
}

FILE* open_file(const std::string& path, bool write) {
#if defined(_WIN32)
    return _wfopen(as_path(path).c_str(), write ? L"wb" : L"rb");
#else
    return std::fopen(path.c_str(), write ? "wb" : "rb");
#endif
}

bool send_to(net::SocketId socket, Message type, std::span<const std::byte> first,
             std::span<const std::byte> second = {}) {
    std::vector<std::byte> bytes(sizeof(Header) + first.size() + second.size());
    const Header header{ static_cast<uint32_t>(first.size() + second.size()), static_cast<uint8_t>(type), {} };
    std::memcpy(bytes.data(), &header, sizeof(header));
    std::copy(first.begin(), first.end(), bytes.begin() + sizeof(header));
    std::copy(second.begin(), second.end(), bytes.begin() + static_cast<std::ptrdiff_t>(sizeof(header) + first.size()));
    if (sNet->send(socket, bytes) != net::SendResult::Ok) {
        return false;
    }
    if (socket == sPeer.socket) {
        sPeer.sentAt = SDL_GetTicks();
    }
    return true;
}

template <typename T>
std::span<const std::byte> bytes_of(const T& value) {
    return std::as_bytes(std::span{ &value, 1 });
}

template <typename T>
bool read_as(std::span<const std::byte> bytes, T* out) {
    if (bytes.size() != sizeof(T)) {
        return false;
    }
    std::memcpy(out, bytes.data(), sizeof(T));
    return true;
}

net::StreamOptions stream_options() {
    net::StreamOptions options;
    options.maxSendQueueBytes = 2 * kMaxTownSize;
    return options;
}

bool start_network() {
    if (sNet == nullptr && net::available()) {
        sNet = std::make_unique<net::Context>();
    }
    return sNet != nullptr;
}

void drop_peer(bool goodbye) {
    if (sPeer.socket != 0 && sNet != nullptr) {
        if (goodbye) {
            send_to(sPeer.socket, Message::Bye, {});
        }
        sNet->close(sPeer.socket);
    }
    sPeer = {};
    sLocalNew = false;
    sDesignSet = false;
    pc_online_peer_reset();
}

void fail(const char* key) {
    Log.warn("Visit failed: {}", key);
    drop_peer(false);
    sError = key;
    sPhase = Phase::Failed;
}

void refuse(net::SocketId socket, Refusal reason) {
    send_to(socket, Message::Refuse, bytes_of(reason));
    sNet->close(socket);
}

bool is_connected() {
    return sPhase == Phase::Hosting || sPhase == Phase::TownReady || sPhase == Phase::Visiting;
}

void connection_ended() {
    const std::string name = peer_name();
    const Phase phase = sPhase;

    switch (phase) {
        case Phase::Hosting:
            drop_peer(false);
            sPhase = Phase::GateOpen;
            add_notice(ui::localization::format("online.notice.left", name));
            break;
        case Phase::Joining:
            fail("online.error.connection");
            break;
        case Phase::TownReady:
        case Phase::Visiting:
            /* The copy of the town stays playable, and the train goes home as usual. */
            drop_peer(false);
            sPhase = Phase::Off;
            add_notice(ui::localization::format("online.notice.lost", name));
            break;
        case Phase::GateOpen:
            drop_peer(false);
            break;
        default:
            drop_peer(false);
            break;
    }
}

/* Host: someone at the gate. */
void receive_hello(std::span<const std::byte> bytes) {
    Hello hello{};
    const net::SocketId socket = sPeer.socket;

    if (!read_as(bytes, &hello) || hello.magic != kMagic) {
        drop_peer(false);
        return;
    }

    const auto turn_away = [socket](Refusal reason) {
        refuse(socket, reason);
        sPeer = {};
    };
    if (hello.version != kVersion) {
        return turn_away(Refusal::Version);
    }
    if (std::string_view{ hello.code, kCodeLength } != sCode) {
        Log.warn("Someone tried to visit with a wrong code");
        sWrongCodeUntil = SDL_GetTicks() + kWrongCodeWaitMs;
        return turn_away(Refusal::Code);
    }
    if (hello.landId == sGateLand) {
        return turn_away(Refusal::SameTown);
    }

    std::string path;
    if (!town_path("sent.gci", &path)) {
        return turn_away(Refusal::NotReady);
    }
    remove_town(path);
    std::vector<std::byte> town;
    if (pc_card_export_town(path.c_str()) != 0) {
        if (FILE* file = open_file(path, false)) {
            town.resize(kMaxTownSize + 1);
            town.resize(std::fread(town.data(), 1, town.size(), file));
            std::fclose(file);
        }
    }
    remove_town(path);
    if (town.empty() || town.size() > kMaxTownSize) {
        return turn_away(Refusal::NotReady);
    }

    TownInfo info{};
    info.landId = static_cast<uint16_t>(sGateLand);
    pc_online_local_name(info.hostName, sizeof(info.hostName));
    pc_online_town_name(info.townName, sizeof(info.townName));
    if (!send_to(socket, Message::Town, bytes_of(info), town)) {
        drop_peer(false);
        return;
    }

    std::copy_n(hello.name, sPeerName.size(), sPeerName.begin());
    pc_online_peer_reset();
    sPhase = Phase::Hosting;
    Log.info("{} is coming to visit", peer_name());
    add_notice(ui::localization::format("online.notice.coming", peer_name()));
}

/* Visitor: the town to go to. */
void receive_town(std::span<const std::byte> bytes) {
    TownInfo info{};
    std::string path;

    if (bytes.size() <= sizeof(info)) {
        return fail("online.error.town");
    }
    std::memcpy(&info, bytes.data(), sizeof(info));
    bytes = bytes.subspan(sizeof(info));

    if (!town_path("friend.gci", &path)) {
        return fail("online.error.town");
    }
    remove_town(path);
    bool written = false;
    if (FILE* file = open_file(path, true)) {
        written = std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
        written = std::fclose(file) == 0 && written;
    }
    if (!written || pc_card_b_select_path(path.c_str()) == 0) {
        remove_town(path);
        return fail("online.error.town");
    }

    std::copy_n(info.hostName, sPeerName.size(), sPeerName.begin());
    std::copy_n(info.townName, sTownName.size(), sTownName.begin());
    sTownLand = info.landId;
    sArrived = false;
    pc_online_peer_reset();
    sPhase = Phase::TownReady;
    Log.info("Received {}'s town", peer_name());
}

void receive(Message type, std::span<const std::byte> bytes) {
    switch (type) {
        case Message::Hello:
            if (sPhase == Phase::GateOpen) {
                receive_hello(bytes);
            }
            break;
        case Message::Refuse:
            if (sPhase == Phase::Joining && bytes.size() == 1) {
                static constexpr std::array<const char*, static_cast<size_t>(Refusal::Count)> kKeys{
                    "online.error.busy", "online.error.version", "online.error.code", "online.error.same_town",
                    "online.error.not_ready",
                };
                const auto reason = static_cast<size_t>(bytes[0]);
                fail(reason < kKeys.size() ? kKeys[reason] : "online.error.connection");
            }
            break;
        case Message::Town:
            if (sPhase == Phase::Joining) {
                receive_town(bytes);
            }
            break;
        case Message::State:
            if (pc_online_state state; is_connected() && read_as(bytes, &state)) {
                pc_online_peer_state(&state);
            }
            break;
        case Message::Design:
            if (pc_online_design design; is_connected() && read_as(bytes, &design)) {
                pc_online_peer_design(&design);
            }
            break;
        case Message::Chat:
            if (is_connected() && !bytes.empty() && bytes.size() <= PC_ONLINE_NOTICE_LEN) {
                std::vector<u8> line = to_game_text(peer_name() + ": ", PC_ONLINE_NAME_LEN + 2);
                for (const std::byte letter : bytes) {
                    const auto code = static_cast<u8>(letter);
                    line.push_back(code == 0x7F || code == 0xCD ? ' ' : code);
                }
                add_notice(line);
            }
            break;
        case Message::Bye:
            connection_ended();
            break;
        case Message::Ping:
            break;
    }
}

/* Cuts the stream back into messages. */
void receive_bytes(std::span<const std::byte> bytes) {
    const net::SocketId socket = sPeer.socket;

    sPeer.heardAt = SDL_GetTicks();
    sPeer.inbox.insert(sPeer.inbox.end(), bytes.begin(), bytes.end());

    size_t start = 0;
    while (sPeer.socket == socket && sPeer.inbox.size() - start >= sizeof(Header)) {
        Header header{};
        std::memcpy(&header, sPeer.inbox.data() + start, sizeof(header));
        const bool town = header.type == static_cast<uint8_t>(Message::Town) && sPhase == Phase::Joining;
        if (header.type > static_cast<uint8_t>(Message::Bye) ||
            header.size > (town ? kMaxTownSize + sizeof(TownInfo) : kMaxSmallMessage)) {
            Log.warn("Closing the connection: unexpected message ({}, {} bytes)", header.type, header.size);
            connection_ended();
            return;
        }
        if (sPeer.inbox.size() - start - sizeof(Header) < header.size) {
            break;
        }

        const auto from = sPeer.inbox.begin() + static_cast<std::ptrdiff_t>(start + sizeof(Header));
        const std::vector<std::byte> body(from, from + static_cast<std::ptrdiff_t>(header.size));
        start += sizeof(Header) + header.size;
        receive(static_cast<Message>(header.type), body);
    }

    if (sPeer.socket == socket) {
        sPeer.inbox.erase(sPeer.inbox.begin(), sPeer.inbox.begin() + static_cast<std::ptrdiff_t>(start));
    }
}

void say_hello() {
    Hello hello{};
    hello.magic = kMagic;
    hello.version = kVersion;
    hello.landId = static_cast<uint16_t>(pc_card_home_land_id());
    std::memcpy(hello.code, sJoinCode.data(), (std::min<size_t>)(sJoinCode.size(), kCodeLength));
    pc_online_local_name(hello.name, sizeof(hello.name));
    send_to(sPeer.socket, Message::Hello, bytes_of(hello));
}

void handle_event(const net::Event& event) {
    switch (event.kind) {
        case net::Event::Kind::Accepted:
            if (event.id != sListener) {
                sNet->close(event.accepted);
            } else if (sPeer.socket != 0 || sPhase != Phase::GateOpen || SDL_GetTicks() < sWrongCodeUntil) {
                refuse(event.accepted, Refusal::Busy);
            } else {
                sPeer = {};
                sPeer.socket = event.accepted;
                sPeer.connectedAt = sPeer.heardAt = SDL_GetTicks();
            }
            break;
        case net::Event::Kind::Connected:
            if (event.id == sPeer.socket && sPhase == Phase::Joining) {
                sPeer.connectedAt = sPeer.heardAt = SDL_GetTicks();
                say_hello();
            }
            break;
        case net::Event::Kind::StreamData:
            if (event.id == sPeer.socket && sPeer.socket != 0) {
                receive_bytes(event.data);
            }
            break;
        case net::Event::Kind::Closed:
            if (event.id == sListener && sListener != 0) {
                Log.warn("The gate closed: {}", event.message);
                sListener = 0;
                close();
            } else if (event.id == sPeer.socket && sPeer.socket != 0) {
                sPeer.socket = 0;
                if (sPhase == Phase::Joining) {
                    fail(event.error == net::Error::Resolve || event.error == net::Error::InvalidEndpoint
                             ? "online.error.address"
                             : "online.error.connection");
                } else {
                    connection_ended();
                }
            }
            break;
        default:
            break;
    }
}

void check_places() {
    const int home = pc_card_home_land_id();

    if (sListener != 0 && home != sGateLand) {
        Log.info("The host left town; closing the gate");
        close();
        return;
    }
    if (sPhase == Phase::TownReady && home == 0) {
        sPhase = Phase::Visiting;
    }
    if (sPhase == Phase::Visiting) {
        /* Away from home until the train has gone both ways. */
        sArrived = sArrived || home == 0;
        if (sArrived && home != 0) {
            close();
        }
    }
}

void check_time() {
    const Uint64 now = SDL_GetTicks();

    if (sPeer.socket == 0) {
        return;
    }
    if (sPhase == Phase::GateOpen && now - sPeer.connectedAt > kHelloLimitMs) {
        drop_peer(false);
    } else if (sPeer.heardAt != 0 && now - sPeer.heardAt > kSilenceLimitMs) {
        Log.warn("Nothing heard from {} for a while", peer_name());
        connection_ended();
    }
}

void send_player() {
    const Uint64 now = SDL_GetTicks();

    if (!is_connected() || sPeer.socket == 0) {
        return;
    }
    if (sLocalNew && now - sStateSentAt >= kStateIntervalMs) {
        const auto stats = sNet->stats(sPeer.socket);
        /* On a slow line, skip moments rather than fall behind. */
        if (stats && stats->queuedSendBytes < kMaxQueuedStates) {
            if (sDesignNew && send_to(sPeer.socket, Message::Design, bytes_of(sLocalDesign))) {
                sDesignNew = false;
            }
            sLocal.time = static_cast<u32>(now);
            send_to(sPeer.socket, Message::State, bytes_of(sLocal));
            sLocalNew = false;
            sStateSentAt = now;
        }
    }
    if (sPeer.socket != 0 && now - sPeer.sentAt >= kPingIntervalMs) {
        send_to(sPeer.socket, Message::Ping, {});
    }
}

std::string make_code() {
    /* Nothing that reads like something else. */
    static constexpr std::string_view kLetters = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";
    std::random_device random;
    std::uniform_int_distribution<size_t> pick(0, kLetters.size() - 1);
    std::string code;
    for (int i = 0; i < kCodeLength; ++i) {
        code += kLetters[pick(random)];
    }
    return code;
}

std::string trimmed(const std::string& text) {
    const auto space = [](unsigned char c) { return std::isspace(c) != 0; };
    const auto first = std::find_if_not(text.begin(), text.end(), space);
    const auto last = std::find_if_not(text.rbegin(), text.rend(), space).base();
    return first < last ? std::string(first, last) : std::string{};
}

} // namespace

Phase phase() {
    return sPhase;
}

const std::string& error_key() {
    return sError;
}

const std::string& gate_code() {
    return sCode;
}

std::string peer_name() {
    const std::string name = to_utf8(sPeerName);
    return name.empty() ? "?" : name;
}

std::string town_name() {
    const std::string name = to_utf8(sTownName);
    return name.empty() ? "?" : name;
}

std::string local_address() {
    if (!start_network()) {
        return {};
    }

    /* Asks the system which address it would use for the internet. Nothing is sent. */
    std::string result;
    const auto probe = ::socket(AF_INET, SOCK_DGRAM, 0);
#if defined(_WIN32)
    if (probe == INVALID_SOCKET) {
        return {};
    }
#else
    if (probe < 0) {
        return {};
    }
#endif
    sockaddr_in remote{};
    remote.sin_family = AF_INET;
    remote.sin_port = htons(53);
    remote.sin_addr.s_addr = htonl(0x08080808);
    sockaddr_in local{};
    socklen_t length = sizeof(local);
    char text[INET_ADDRSTRLEN]{};
    if (::connect(probe, reinterpret_cast<const sockaddr*>(&remote), sizeof(remote)) == 0 &&
        ::getsockname(probe, reinterpret_cast<sockaddr*>(&local), &length) == 0 &&
        ::inet_ntop(AF_INET, &local.sin_addr, text, sizeof(text)) != nullptr) {
        result = text;
    }
#if defined(_WIN32)
    ::closesocket(probe);
#else
    ::close(probe);
#endif
    return result;
}

bool open_gate() {
    close();
    sError.clear();

    const int land = pc_card_home_land_id();
    if (land == 0 || !start_network()) {
        sError = "online.error.not_ready";
        return false;
    }

    net::ListenOptions options;
    options.accepted = stream_options();
    options.backlog = 4;
    const std::string endpoint = "tcp://0.0.0.0:" + std::to_string(kPort);
    auto result = sNet->listen(endpoint, options);
    if (result.id == 0 && result.error == net::Error::AddressInUse) {
        /* Perhaps by our own last gate, which closes in the background. Starting over waits for that. */
        sNet.reset();
        start_network();
        result = sNet->listen(endpoint, options);
    }
    if (result.id == 0) {
        Log.error("Could not open port {}: {}", kPort, result.message);
        sError = "online.error.port";
        return false;
    }

    sListener = result.id;
    sGateLand = land;
    sCode = make_code();
    sWrongCodeUntil = 0;
    sPhase = Phase::GateOpen;
    Log.info("Gate open on port {}", kPort);
    return true;
}

void join(const std::string& address, const std::string& code) {
    close();
    sError.clear();
    if (pc_card_home_land_id() == 0 || !start_network()) {
        return fail("online.error.not_ready");
    }

    sJoinCode = trimmed(code);
    std::ranges::transform(sJoinCode, sJoinCode.begin(), [](unsigned char c) { return std::toupper(c); });

    const std::string target = trimmed(address);
    auto endpoint = net::parse_endpoint("tcp://" + target);
    if (!endpoint) {
        endpoint = net::parse_endpoint("tcp://" + target + ":" + std::to_string(kPort));
    }
    if (target.empty() || !endpoint) {
        return fail("online.error.address");
    }

    sPeer = {};
    sPeer.socket = sNet->connect(net::format_endpoint(*endpoint), stream_options());
    if (sPeer.socket == 0) {
        return fail("online.error.address");
    }
    sPhase = Phase::Joining;
}

void close() {
    drop_peer(is_connected());
    if (sListener != 0 && sNet != nullptr) {
        sNet->close(sListener);
    }
    sListener = 0;
    sGateLand = 0;
    sTownLand = 0;
    sArrived = false;
    sCode.clear();
    sPhase = Phase::Off;
}

void send_chat(const std::string& text) {
    const std::vector<u8> line = to_game_text(trimmed(text), PC_ONLINE_NOTICE_LEN);
    if (line.empty() || !is_connected() || sPeer.socket == 0) {
        return;
    }
    if (send_to(sPeer.socket, Message::Chat, std::as_bytes(std::span{ line }))) {
        std::array<u8, PC_ONLINE_NAME_LEN> name{};
        pc_online_local_name(name.data(), static_cast<int>(name.size()));
        std::vector<u8> own = to_game_text(to_utf8(name) + ": ", PC_ONLINE_NAME_LEN + 2);
        own.insert(own.end(), line.begin(), line.end());
        add_notice(own);
    }
}

void update() {
    const Uint64 now = SDL_GetTicks();
    while (!sNotices.empty() && sNotices.front().until <= now) {
        sNotices.pop_front();
    }

    if (sNet == nullptr) {
        return;
    }
    net::Event event;
    while (sNet->poll(event)) {
        handle_event(event);
    }
    if (sPhase == Phase::Off || sPhase == Phase::Failed) {
        return;
    }
    check_places();
    check_time();
    send_player();
}

void shutdown() {
    close();
    sNet.reset();
}

} // namespace acgc::online

extern "C" int pc_online_connected(void) {
    return acgc::online::is_connected() ? 1 : 0;
}

extern "C" u32 pc_online_clock(void) {
    return static_cast<u32>(SDL_GetTicks());
}

extern "C" void pc_online_publish(const pc_online_state* state, const pc_online_design* design) {
    using namespace acgc::online;
    if (design != nullptr && (!sDesignSet || std::memcmp(&sLocalDesign, design, sizeof(*design)) != 0)) {
        sLocalDesign = *design;
        sDesignSet = true;
        sDesignNew = true;
    }
    sLocal = *state;
    sLocalNew = true;
}

extern "C" int pc_online_notice(int index, const u8** text, int* length) {
    using namespace acgc::online;
    if (index < 0 || index >= static_cast<int>(sNotices.size())) {
        return 0;
    }
    *text = sNotices[static_cast<size_t>(index)].text.data();
    *length = sNotices[static_cast<size_t>(index)].length;
    return 1;
}
