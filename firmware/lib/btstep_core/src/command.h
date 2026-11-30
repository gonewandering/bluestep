// The text command set shared by every transport (BLE, Wi-Fi, USB serial).
//
// One command per line, words separated by spaces, case-insensitive. Double quotes
// keep spaces inside a word (Wi-Fi names). See README.md for the list.
#pragma once

#include <cstdint>

namespace cmd {

enum class Type : uint8_t {
  Enable,    // enable            motor rail on, driver configured, holding
  Disable,   // disable           ramp to a stop, bridge and motor rail off
  Move,      // move <deg>        absolute position
  MoveRel,   // movr <deg>        relative to the present target
  Velocity,  // vel <rpm>         run at a signed speed
  Stop,      // stop              ramp to a stop, keep holding
  Status,    // status            one line of JSON
  Clear,     // clear             clear a latched fault and the warnings
  Out,       // out on|off        arm / disarm the chain OUT port
  Set,       // set <key> <value> change a setting (stored in flash)
  Get,       // get               list the settings
  Zero,      // zero              call the present position 0
  Sync,      // sync              reload the commanded position from the encoder
  Wifi,      // wifi <ssid> <password> | wifi off
  Pd,        // pd                PD source details from the CH224Q
  Reboot,    // reboot
  Help,      // help
};

struct Command {
  Type   type = Type::Help;
  double value = 0;       // Move / MoveRel: degrees. Velocity: rpm. Set: the value
  bool   on = false;      // Out: on / off. Wifi: false for "wifi off"
  char   key[16] = "";    // Set: key name, lower case
  char   text1[33] = "";  // Wifi: SSID
  char   text2[65] = "";  // Wifi: password
};

enum class Error : uint8_t {
  Ok, Empty, Unknown, MissingArg, ExtraArg, BadNumber, OutOfRange, TooLong,
};

constexpr double kMaxMove_deg = 5.0e6;   // units::kMaxPosition_deg
constexpr double kMaxVel_rpm  = 3000.0;  // upper bound of "set vmax"

Error parse(const char* line, Command& out);
const char* errorText(Error e);
extern const char kHelpText[];

}  // namespace cmd
