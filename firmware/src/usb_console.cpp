#include "usb_console.h"

#include <cstdio>
#include <unistd.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "controller.h"

namespace usbconsole {

namespace {

constexpr size_t kLineMax = 200;

void task(void*) {
  static char line[kLineMax + 1];
  static char reply[controller::kReplySize];
  size_t len = 0;
  bool overflow = false;
  for (;;) {
    // Without a console driver installed, reads return at once when nothing is waiting.
    char buf[32];
    const int n = read(fileno(stdin), buf, sizeof(buf));
    if (n <= 0) {
      vTaskDelay(pdMS_TO_TICKS(20));
      continue;
    }
    for (int i = 0; i < n; ++i) {
      const char ch = buf[i];
      if (ch == '\r' || ch == '\n') {
        if (len == 0 && !overflow) continue;
        fputc('\n', stdout);
        if (overflow) {
          puts("err line too long");
        } else {
          line[len] = '\0';
          controller::execute(line, reply, sizeof(reply));
          puts(reply);
        }
        fflush(stdout);
        len = 0;
        overflow = false;
      } else if (ch == 0x08 || ch == 0x7F) {
        if (len) --len;
      } else if (len < kLineMax) {
        line[len++] = ch;
        fputc(ch, stdout);  // echo: serial monitors do not show what is typed
        fflush(stdout);
      } else {
        overflow = true;
      }
    }
  }
}

}  // namespace

void start() { xTaskCreate(task, "usb_cmd", 4096, nullptr, 3, nullptr); }

}  // namespace usbconsole
