// 스틱 화면 그리기 (세로 135 x 240. 앞 버튼이 화면 아래)
#pragma once
#include <M5GFX.h>
#include "ld2450.h"

static const float RANGE_M = 6.0f;  // 화면 끝 = 6미터 (맥북 화면과 같음)

struct View {
  const Frame* frame;  // 신호가 없으면 nullptr
  bool practice;       // 연습 신호일 때만 위에 표시 (진짜와 헷갈리지 않게)
  bool muted;
  uint32_t now;
};

// 맥북 화면과 같은 기준: 12도 안쪽은 정면
static const char* sideName(const Target& t) {
  float a = atan2f(t.x, t.y) * 57.2958f;
  return a < -12 ? "왼쪽" : a > 12 ? "오른쪽" : "정면";
}

// 위로 갈수록 조금씩 넓어지는 긴 레이더.
// 센서가 보는 좌우 60도를 화면에서는 16도로 좁혀 그린다. 거리는 위아래 길이 그대로.
static const float APEX_X = 67, APEX_Y = 243, R_NEAR = 70, R_FAR = 232;  // 꼭짓점은 화면 밖 아래
static const float SEE = 60, SHOW = 16;
struct Dot { int x, y; };
static Dot place(float deg, float meters) {
  float a = (deg < -SEE ? -SEE : deg > SEE ? SEE : deg) * SHOW / SEE * 0.0174533f;
  float r = R_NEAR + (meters > RANGE_M ? RANGE_M : meters) / RANGE_M * (R_FAR - R_NEAR);
  return {(int)lroundf(APEX_X + sinf(a) * r), (int)lroundf(APEX_Y - cosf(a) * r)};
}
static void ringLine(lgfx::LovyanGFX& d, float meters, uint16_t color) {
  for (int a = -60; a < 60; a += 15) {
    Dot p = place(a, meters), q = place(a + 15, meters);
    d.drawLine(p.x, p.y, q.x, q.y, color);
  }
}

static void drawRadar(lgfx::LovyanGFX& d, const View& v) {
  const uint16_t BG = d.color565(4, 10, 9), LINE = d.color565(44, 106, 92), WAVE = d.color565(110, 215, 190),
                 TRACE = d.color565(159, 245, 216), DIM = d.color565(132, 171, 159);
  d.fillScreen(BG);

  for (int a = -60; a <= 60; a += 30) {
    Dot p = place(a, 0), q = place(a, RANGE_M);
    d.drawLine(p.x, p.y, q.x, q.y, LINE);
  }
  ringLine(d, 0, LINE);
  d.setFont(&fonts::Font0);
  d.setTextDatum(middle_center);
  d.setTextColor(TRACE, BG);
  for (int i = 1; i <= 4; i++) {
    float m = i * 1.5f;
    ringLine(d, m, LINE);
    char s[8];
    snprintf(s, sizeof(s), "%.1fm", m);
    Dot p = place(15, m);
    if (i < 4) d.drawString(s, p.x + 4, p.y + 1);
  }
  if (v.frame) {  // 센서가 살아 있을 때만 물결이 올라간다
    float m = (v.now % 1800) / 1800.0f * RANGE_M;
    for (int i = 0; i < 5; i++)
      if (m - i * 0.13f > 0) ringLine(d, m - i * 0.13f, i < 2 ? WAVE : LINE);
  }

  d.setFont(&fonts::efontKR_12);
  if (v.practice) {
    d.setTextDatum(top_left);
    d.setTextColor(TFT_YELLOW);
    d.drawString("연습", 3, 2);
  }
  if (v.muted) {
    d.setTextDatum(top_right);
    d.setTextColor(DIM);
    d.drawString("소리 끔", 133, 2);
  }

  const Target* near = v.frame ? v.frame->nearest() : nullptr;
  for (int i = 0; v.frame && i < v.frame->count; i++) {
    const Target& t = v.frame->t[i];
    Dot p = place(atan2f(t.x, t.y) * 57.2958f, t.dist());
    int x = p.x, y = p.y;
    if (&t == near) {
      d.fillCircle(x, y, 7, TFT_WHITE);
      d.drawCircle(x, y, 10, TRACE);
    } else {
      d.fillCircle(x, y, 5, TRACE);
    }
  }
  d.setTextDatum(middle_center);
  if (near) {
    char s[12];
    snprintf(s, sizeof(s), "%.1fm", near->dist());
    d.setTextColor(DIM);
    d.setFont(&fonts::efontKR_16);
    d.drawString(sideName(*near), 67, 188);
    d.setTextColor(TFT_WHITE);
    d.setFont(&fonts::efontKR_24_b);
    d.setTextSize(2);
    d.drawString(s, 67, 217);
    d.setTextSize(1);
  } else {
    d.setTextColor(v.frame ? DIM : (uint16_t)TFT_RED);
    d.setFont(&fonts::efontKR_16);
    d.drawString(v.frame ? "아무도 없음" : "센서 없음", 67, 208);
  }
}
