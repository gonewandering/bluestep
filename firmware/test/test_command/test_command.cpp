// The text command parser shared by BLE, Wi-Fi and USB serial.
#include <unity.h>

#include <cstring>
#include <string>

#include "command.h"

using cmd::Command;
using cmd::Error;
using cmd::Type;

void setUp() {}
void tearDown() {}

static Command ok(const char* line) {
  Command c;
  const Error e = cmd::parse(line, c);
  TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(Error::Ok), static_cast<int>(e), line);
  return c;
}

static Error err(const char* line) {
  Command c;
  return cmd::parse(line, c);
}

static void test_core_commands() {
  TEST_ASSERT_TRUE(ok("enable").type == Type::Enable);
  TEST_ASSERT_TRUE(ok("disable").type == Type::Disable);
  TEST_ASSERT_TRUE(ok("stop").type == Type::Stop);
  TEST_ASSERT_TRUE(ok("status").type == Type::Status);
  TEST_ASSERT_TRUE(ok("clear").type == Type::Clear);
  TEST_ASSERT_TRUE(ok("zero").type == Type::Zero);
  TEST_ASSERT_TRUE(ok("sync").type == Type::Sync);
  TEST_ASSERT_TRUE(ok("get").type == Type::Get);
  TEST_ASSERT_TRUE(ok("pd").type == Type::Pd);
  TEST_ASSERT_TRUE(ok("reboot").type == Type::Reboot);
  TEST_ASSERT_TRUE(ok("help").type == Type::Help);
  TEST_ASSERT_TRUE(ok("?").type == Type::Help);
}

static void test_whitespace_and_case() {
  TEST_ASSERT_TRUE(ok("  ENABLE \r\n").type == Type::Enable);
  TEST_ASSERT_TRUE(ok("\tStop\n").type == Type::Stop);
  const Command c = ok("  Move\t  90  ");
  TEST_ASSERT_TRUE(c.type == Type::Move);
  TEST_ASSERT_EQUAL_DOUBLE(90.0, c.value);
}

static void test_motion_arguments() {
  TEST_ASSERT_EQUAL_DOUBLE(-720.5, ok("move -720.5").value);
  TEST_ASSERT_EQUAL_DOUBLE(1500.0, ok("move 1.5e3").value);
  Command c = ok("movr 10");
  TEST_ASSERT_TRUE(c.type == Type::MoveRel);
  TEST_ASSERT_EQUAL_DOUBLE(10.0, c.value);
  c = ok("vel -120");
  TEST_ASSERT_TRUE(c.type == Type::Velocity);
  TEST_ASSERT_EQUAL_DOUBLE(-120.0, c.value);
  TEST_ASSERT_EQUAL_DOUBLE(0.0, ok("vel 0").value);
  TEST_ASSERT_EQUAL_DOUBLE(3000.0, ok("vel 3000").value);
}

static void test_bad_input_is_rejected() {
  TEST_ASSERT_TRUE(err("") == Error::Empty);
  TEST_ASSERT_TRUE(err("   \r\n") == Error::Empty);
  TEST_ASSERT_TRUE(err(nullptr) == Error::Empty);
  TEST_ASSERT_TRUE(err("bogus") == Error::Unknown);
  TEST_ASSERT_TRUE(err("enabled") == Error::Unknown);
  TEST_ASSERT_TRUE(err("move") == Error::MissingArg);
  TEST_ASSERT_TRUE(err("vel") == Error::MissingArg);
  TEST_ASSERT_TRUE(err("set current") == Error::MissingArg);
  TEST_ASSERT_TRUE(err("move 1 2") == Error::ExtraArg);
  TEST_ASSERT_TRUE(err("status now") == Error::ExtraArg);
  TEST_ASSERT_TRUE(err("enable 1") == Error::ExtraArg);
  TEST_ASSERT_TRUE(err("a b c d e") == Error::ExtraArg);
  TEST_ASSERT_TRUE(err("move abc") == Error::BadNumber);
  TEST_ASSERT_TRUE(err("move 12x") == Error::BadNumber);
  TEST_ASSERT_TRUE(err("move nan") == Error::BadNumber);
  TEST_ASSERT_TRUE(err("vel inf") == Error::BadNumber);
  TEST_ASSERT_TRUE(err("move \"\"") == Error::BadNumber);
  // Limits: a move the position register could not hold, a speed above any setting.
  TEST_ASSERT_TRUE(err("move 1e9") == Error::OutOfRange);
  TEST_ASSERT_TRUE(err("move -5000001") == Error::OutOfRange);
  TEST_ASSERT_TRUE(err("vel 3001") == Error::OutOfRange);
  TEST_ASSERT_TRUE(err("vel -1e6") == Error::OutOfRange);
}

static void test_out_port() {
  TEST_ASSERT_TRUE(ok("out on").on);
  TEST_ASSERT_FALSE(ok("out OFF").on);
  TEST_ASSERT_TRUE(ok("out on").type == Type::Out);
  TEST_ASSERT_TRUE(err("out") == Error::MissingArg);
  TEST_ASSERT_TRUE(err("out maybe") == Error::BadNumber);
  TEST_ASSERT_TRUE(err("out 1") == Error::BadNumber);  // must be spelled out
}

static void test_set() {
  const Command c = ok("set Current 900");
  TEST_ASSERT_TRUE(c.type == Type::Set);
  TEST_ASSERT_EQUAL_STRING("current", c.key);
  TEST_ASSERT_EQUAL_DOUBLE(900.0, c.value);
  TEST_ASSERT_EQUAL_DOUBLE(-1.0, ok("set encdir -1").value);
  TEST_ASSERT_TRUE(err("set current lots") == Error::BadNumber);
  TEST_ASSERT_TRUE(err("set averyveryverylongkeyname 1") == Error::TooLong);
}

static void test_wifi() {
  Command c = ok("wifi off");
  TEST_ASSERT_TRUE(c.type == Type::Wifi);
  TEST_ASSERT_FALSE(c.on);

  c = ok("wifi workshop hunter22");
  TEST_ASSERT_TRUE(c.on);
  TEST_ASSERT_EQUAL_STRING("workshop", c.text1);
  TEST_ASSERT_EQUAL_STRING("hunter22", c.text2);

  // Quotes keep spaces; case is preserved in names and passwords.
  c = ok("wifi \"My Net\" \"Pass Word 1\"");
  TEST_ASSERT_EQUAL_STRING("My Net", c.text1);
  TEST_ASSERT_EQUAL_STRING("Pass Word 1", c.text2);
  c = ok("wifi open-net \"\"");  // open network
  TEST_ASSERT_EQUAL_STRING("", c.text2);

  TEST_ASSERT_TRUE(err("wifi") == Error::MissingArg);
  TEST_ASSERT_TRUE(err("wifi justssid") == Error::MissingArg);
  TEST_ASSERT_TRUE(err("wifi \"\" pw") == Error::MissingArg);

  // 32-character SSID and 64-character password are the Wi-Fi limits.
  const std::string ssid32(32, 's'), ssid33(33, 's'), pw64(64, 'p'), pw65(65, 'p');
  c = ok(("wifi " + ssid32 + " " + pw64).c_str());
  TEST_ASSERT_EQUAL(32, std::strlen(c.text1));
  TEST_ASSERT_EQUAL(64, std::strlen(c.text2));
  TEST_ASSERT_TRUE(err(("wifi " + ssid33 + " pw").c_str()) == Error::TooLong);
  TEST_ASSERT_TRUE(err(("wifi net " + pw65).c_str()) == Error::TooLong);
}

static void test_long_garbage_is_safe() {
  const std::string junk(5000, 'x');
  TEST_ASSERT_TRUE(err(junk.c_str()) == Error::TooLong);
  std::string many;
  for (int i = 0; i < 500; ++i) many += "a ";
  TEST_ASSERT_TRUE(err(many.c_str()) == Error::ExtraArg);
  TEST_ASSERT_TRUE(err("\"unterminated quote") == Error::Unknown);
  // A failed parse never leaves a half-filled command behind.
  Command c;
  cmd::parse("wifi name pw", c);
  cmd::parse("move abc", c);
  TEST_ASSERT_EQUAL_STRING("", c.text1);
}

static void test_texts() {
  TEST_ASSERT_NOT_NULL(std::strstr(cmd::kHelpText, "enable"));
  TEST_ASSERT_NOT_NULL(std::strstr(cmd::kHelpText, "status"));
  for (int e = 0; e <= static_cast<int>(Error::TooLong); ++e)
    TEST_ASSERT_TRUE(std::strlen(cmd::errorText(static_cast<Error>(e))) > 1);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_core_commands);
  RUN_TEST(test_whitespace_and_case);
  RUN_TEST(test_motion_arguments);
  RUN_TEST(test_bad_input_is_rejected);
  RUN_TEST(test_out_port);
  RUN_TEST(test_set);
  RUN_TEST(test_wifi);
  RUN_TEST(test_long_garbage_is_safe);
  RUN_TEST(test_texts);
  return UNITY_END();
}
