#pragma once
#include "sd_log.h"
#include <strings.h>

// The console parser and service both run on loopTask. Only one command can
// be outstanding. Never access the card in the parser or from a radio task.
namespace SdConsole {
enum class Command : uint8_t { None, Status, Test, TestOff };
enum class Result : uint8_t { Idle, Waiting, Rejected, Passed, Failed };

inline Command parse(const char* line) {
    if (!strcasecmp(line, "SDSTATUS")) return Command::Status;
    if (!strcasecmp(line, "SDTEST")) return Command::Test;
    if (!strcasecmp(line, "SDTEST OFF")) return Command::TestOff;
    return Command::None;
}

struct Request {
    Command command = Command::None;
    uint32_t since = 0;
    bool waiting = false;
    bool pending() const { return command != Command::None; }
    bool submit(const char* line, uint32_t now) {
        const Command next = parse(line);
        if (next == Command::None) return false;
        if (pending()) {
            Serial.println("[sd-console] BUSY - command already pending");
            return true;
        }
        command = next;
        since = now;
        waiting = false;
        return true;
    }
    Result service(SdLog& card, uint32_t now, bool locked, bool busy) {
        if (!pending()) return Result::Idle;
        const bool test = command != Command::Status;
        const char* name = test ? "SDTEST" : "SDSTATUS";
        if (locked || busy || uint32_t(now - since) >= 15000u) {
            Serial.printf("%s %s\n", name, locked ? "LOCKED" : busy ?
                          "BUSY - finish the active task first" : "TIMEOUT - startup incomplete");
            command = Command::None;
            return Result::Rejected;
        }
        if (card.startupPending()) {
            if (!waiting) Serial.printf("%s WAIT - card startup, no taps needed\n",name);
            waiting = true;
            return Result::Waiting;
        }
        command = Command::None;
        char info[256];
        // Query the live volume and open its root, even if boot said "ready".
        // One failed boot mount is enough. No retry loop or automatic format.
        if (!card.describe(info, sizeof info)) {
            Serial.printf("%s FAIL - %s\n",name,info);
            return Result::Failed;
        }
        if (!test) {
            Serial.printf("SDSTATUS PASS - root readable. %s\n",info);
            return Result::Passed;
        }
        Serial.printf("[sd-console] %s\n",info);
        const bool ok = card.recoveryTest();
        Serial.printf("SDTEST %s - %s\n",ok ? "PASS" : "FAIL",card.recoveryStatus());
        return ok ? Result::Passed : Result::Failed;
    }
};

inline Request& request() { static Request instance; return instance; }
}
