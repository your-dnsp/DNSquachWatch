#pragma once
#include <stdint.h>
namespace CardContent {
constexpr uint8_t guideCount=74;
struct Guide { char title[48]; char body[192]; };
bool verifyRequired(); // stream hashes of required guide/language and v1.11 extended-text assets, one handle
void reset();
void guide(uint8_t page,bool mounted,Guide& view);
}
