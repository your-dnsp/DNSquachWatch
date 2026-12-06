// SquachWatch-CYD — typing a WiFi password on the board.
//
// Its own keyboard rather than the payphone's QWERTY board, because that one
// is uppercase-only with a handful of punctuation keys -- right for a name or
// a message, wrong for a password, which is case-sensitive and usually has
// symbols in it. This one has SHIFT and a symbols page with every printable
// ASCII mark. It types on RELEASE with the same jump filter the payphone
// uses, because a resistive panel's last samples as the finger lifts are junk.
//
// The text is hidden by default (the last character shows briefly) with a
// SHOW toggle, and uiWifiPassClear() wipes the buffer once it has been used.
#pragma once
#include <TFT_eSPI.h>
#include <stdint.h>

enum class WifiPassTouch  : uint8_t { DOWN, MOVE, UP };
enum class WifiPassResult : uint8_t { NONE, OK, BACK };

void           uiWifiTextInit(TFT_eSPI& t, const char* title, const char* initial);
void           uiWifiPassInit(TFT_eSPI& t, const char* ssid);
// Cleared band buffers require a complete paint on every draw pass.
void           uiWifiPassTick(TFT_eSPI& t, uint32_t now, bool repaint = false);
void           uiWifiPassTouch(int x, int y, uint32_t now, WifiPassTouch phase);
// A character from a physical keyboard: '\b' deletes, '\n' is OK.
void           uiWifiPassKey(char c, uint32_t now);
WifiPassResult uiWifiPassResult();
const char*    uiWifiPassText();
const char*    uiWifiPassSsid();
void           uiWifiPassClear();

void uiWifiPassRedrawAll();

void uiWifiPassInitText(TFT_eSPI&,const char*,const char*,const char*,uint8_t,bool);
