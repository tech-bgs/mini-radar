// LD2450 센서가 보내는 신호 해석 (256000 8N1, 1초에 약 10번)
// 한 묶음 30바이트: AA FF 03 00 | 사람 8바이트 x 3 | 55 CC
// 사람 8바이트: x, y, 속도, 해상도 (각 2바이트, 낮은 바이트 먼저). 맨 위 비트가 1이면 +, 0이면 -
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

struct Target {
  int x, y, v;  // 밀리미터, 밀리미터, cm/s
  float dist() const { return sqrtf((float)x * x + (float)y * y) / 1000.0f; }
};

struct Frame {
  int count = 0;
  Target t[3];
  // 가장 가까운 사람. 아무도 없으면 nullptr
  const Target* nearest() const {
    const Target* best = nullptr;
    for (int i = 0; i < count; i++)
      if (!best || t[i].dist() < best->dist()) best = &t[i];
    return best;
  }
};

class LD2450 {
 public:
  // 바이트를 하나씩 넣는다. 한 묶음이 완성되면 true, 결과는 out 에
  bool feed(uint8_t b, Frame& out) {
    memmove(buf_, buf_ + 1, sizeof(buf_) - 1);
    buf_[29] = b;
    static const uint8_t HEAD[4] = {0xAA, 0xFF, 0x03, 0x00};
    if (b != 0xCC || buf_[28] != 0x55 || memcmp(buf_, HEAD, 4) != 0) return false;
    out.count = 0;
    for (int i = 0; i < 3; i++) {
      const uint8_t* p = buf_ + 4 + i * 8;
      uint16_t x = p[0] | p[1] << 8, y = p[2] | p[3] << 8, v = p[4] | p[5] << 8;
      if (x == 0 && y == 0) continue;  // 빈 자리
      out.t[out.count++] = {num(x), num(y), num(v)};
    }
    memset(buf_, 0, sizeof(buf_));
    return true;
  }

 private:
  static int num(uint16_t r) { return (r & 0x8000) ? (r & 0x7FFF) : -(int)r; }
  uint8_t buf_[30] = {0};
};
