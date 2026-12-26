#pragma once
#include <cstdint>

namespace nuubos {
// Reads NUUBOS_RA_BEZEL; false = no bezel in this session.
bool bezelInit();
// The bezel of a W x H screen around the picture at (ox, oy), size sw x sh,
// into W * H RGBA pixels; the picture's own pixels are left as they are.
void bezelRender(uint8_t *out, int W, int H, float ox, float oy, float sw, float sh);
}
