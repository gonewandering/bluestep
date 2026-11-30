// BLE transport: the command set over the Nordic UART Service, so any BLE serial
// terminal (nRF Connect, Bluefruit, Web Bluetooth terminals) can be used.
//
//   Service 6E400001-B5A3-F393-E0A9-E50E24DCCA9E
//   RX      6E400002-...  write            one command per line; the newline may be left
//                                          out, the command then runs after 0.3 s of silence
//   TX      6E400003-...  notify           the reply, "\n" terminated
//
// There is no pairing: anyone in radio range can command the motor.
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Runs one command line and writes the reply (no newline) into reply.
typedef void (*ble_line_handler_t)(const char* line, char* reply, size_t reply_size);

// Starts NimBLE and advertising. NVS must be initialised. reply_size is the size of the
// buffer handed to the handler.
void ble_transport_start(const char* device_name, ble_line_handler_t handler, size_t reply_size);

#ifdef __cplusplus
}
#endif
