#pragma once

#include <cstdint>
#include <string>

namespace acgc::online {

/* Forwarded on the host's router when friends aren't on the same network. */
constexpr uint16_t kPort = 34463;
constexpr int kCodeLength = 6;

enum class Phase {
    Off,
    /* The host's side */
    GateOpen,
    Hosting,
    /* The visitor's side */
    Joining,
    TownReady,
    Visiting,
    /* Joining didn't work out. error_key() says why, as a localization key. */
    Failed,
};

Phase phase();
const std::string& error_key();

/* Lets one friend in. Returns false and sets error_key() if the port can't be used. */
bool open_gate();
const std::string& gate_code();
/* This computer's address on its own network, or empty. */
std::string local_address();

/* address is a host name or IP address, with a port if it isn't the usual one. */
void join(const std::string& address, const std::string& code);

void close();

/* The friend's town name, or their own name, as UTF-8. */
std::string town_name();
std::string peer_name();

/* Up to PC_ONLINE_NOTICE_LEN letters. */
void send_chat(const std::string& text);

/* Every frame, also while a menu pauses the game. */
void update();
void shutdown();

} // namespace acgc::online
