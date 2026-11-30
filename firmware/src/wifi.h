// Wi-Fi station and a small HTTP server: the second transport for the command set.
//
//   GET  /status   the status JSON
//   POST /cmd      body = one command line, reply = its answer as text
//
// Wi-Fi stays off until a network has been stored with the "wifi" command (over BLE or
// USB). There is no authentication: anyone on the network can command the motor.
#pragma once

#include <cstddef>

namespace wifi {

// Sets up the stack; connects if a network is stored. NVS must be initialised.
void start(const char* hostname);
// Stores the network in flash and connects.
bool setCredentials(const char* ssid, const char* password);
// Disconnects, switches the radio's Wi-Fi side off and erases the stored network.
void forget();
// Both only queue the work for the Wi-Fi task and return at once, so the control task
// never waits for the Wi-Fi driver. They end in a flash write, which stalls both cores
// for milliseconds: the controller calls them only while the motor is not moving.
bool configured();
// Dotted address, or an empty string when not connected.
void ip(char* out, size_t size);

}  // namespace wifi
