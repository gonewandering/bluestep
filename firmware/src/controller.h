// The control task: owns all hardware, runs the state machines, executes commands.
#pragma once

#include <cstddef>

#include "settings.h"

namespace controller {

constexpr size_t kReplySize = 1536;  // the status JSON is the longest reply, about 900 bytes

// Creates the control task. Call after hal::initSafe() and the driver init functions.
void start(const settings::Settings& s);

// Runs one command line and writes its one-line reply (no newline). May be called from
// any task except the control task; blocks until the control task has answered.
void execute(const char* line, char* reply, size_t reply_size);

}  // namespace controller
