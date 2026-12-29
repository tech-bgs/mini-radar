// 과자 지키는 레이더 — M5StickS3 + LD2450
// 센서를 읽어서 스틱 화면에 작은 레이더를 그리고, 가까울수록 빨리 삑삑거리고, 와이파이로 맥북에 보낸다.
// 앞 버튼(A) = 소리 켜기/끄기,  옆 버튼(B) = 연습 신호 켜기/끄기 (센서 없이 시험할 때)
// 스틱만 쓸 때는 이대로 넣으면 된다. 맥 화면에도 띄우려면 wifi_secrets.example.h 를 wifi_secrets.h 로 복사해서 채운다.
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <M5Unified.h>
#include <WiFi.h>
#include "ld2450.h"
#include "screen.h"
#if __has_include("wifi_secrets.h")
#include "wifi_secrets.h"
#define USE_WIFI 1
#else
#define USE_WIFI 0  // 와이파이 정보가 없으면 스틱 혼자 돈다
#define WIFI_NAME ""
#define WIFI_PASS ""
#define MAC_NAME ""
#endif

// 맥 주소는 숫자가 자꾸 바뀌므로 이름(MAC_NAME)으로 찾는다
static const int MAC_PORT = 3005;

static const int SENSOR_RX = 10;      // 센서 TX 가 들어오는 곳 (4칸 단자의 하얀 선, G10). 스틱에서 센서로 보내는 선은 안 쓴다
static const int RIGHT_SIGN = 1;      // 실제 센서에서 왼쪽/오른쪽이 반대로 나오면 -1
static const uint8_t VOLUME = 150;    // 배터리에서는 191(75%) 아래로
static const uint32_t SENSOR_LOST_MS = 2000;

enum Net { NO_WIFI, NO_MAC, MAC_FOUND, SENDING, NO_ANSWER };
static volatile Net net = NO_WIFI;
static QueueHandle_t outbox;  // 가장 최근 신호 하나만 담는다

static M5Canvas canvas(&M5.Display);
static LD2450 sensor;
static Frame frame;
static uint32_t frameAt = 0;
static bool haveFrame = false, practice = false, muted = false;
static uint32_t beeps = 0, bytesIn = 0;  // 기록용

// ---- 맥에 남기는 기록. 자리가 없으면(맥이 안 읽고 있으면) 그냥 버린다.
// 주의: Serial.setTxTimeoutMs(0) 을 쓰면 맥이 기록을 읽다 그만둘 때 스틱이 통째로 멈춘다
static void note(const char* fmt, ...) {
  char s[400];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(s, sizeof(s), fmt, ap);
  va_end(ap);
  if (n >= (int)sizeof(s)) n = sizeof(s) - 1;
  if (n > 0 && Serial.availableForWrite() > n) Serial.write((const uint8_t*)s, n);
}

// ---- 맥북으로 보내기. 느려도 화면과 소리가 안 멈추게 따로 돈다
static bool sendFrame(const IPAddress& mac, const Frame& f) {
  String url = "http://" + mac.toString() + ":" + MAC_PORT + "/radar?t=";
  for (int i = 0; i < f.count; i++) {
    if (i) url += ';';
    url += String(f.t[i].x) + "," + f.t[i].y + "," + f.t[i].v;
  }
  HTTPClient http;
  http.setConnectTimeout(800);
  http.setTimeout(800);
  if (!http.begin(url)) return false;
  int code = http.GET();
  http.end();
  return code == 200;
}

static void netTask(void*) {
  IPAddress mac;
  bool found = false, mdnsOn = false;
  int fails = 0;
  uint32_t lastTry = millis();
  Frame f;
  for (;;) {
    bool fresh = xQueueReceive(outbox, &f, pdMS_TO_TICKS(200)) == pdTRUE;
    if (WiFi.status() != WL_CONNECTED) {
      net = NO_WIFI;
      found = false;
      if (millis() - lastTry > 10000) {
        lastTry = millis();
        WiFi.reconnect();
      }
      continue;
    }
    if (!found) {
      net = NO_MAC;
      if (!mdnsOn) mdnsOn = MDNS.begin("radar-stick");
      mac = MDNS.queryHost(MAC_NAME, 1500);
      found = (uint32_t)mac != 0;
      fails = 0;
      if (found) {
        net = MAC_FOUND;
        note("[레이더] 맥북 찾음 %s\n", mac.toString().c_str());
      }
      continue;  // 찾는 동안 묵은 신호는 버리고 새 신호부터 보낸다
    }
    if (!fresh) {
      if (net == SENDING) net = MAC_FOUND;
      continue;
    }
    if (sendFrame(mac, f)) {
      net = SENDING;
      fails = 0;
    } else {
      net = NO_ANSWER;
      if (++fails >= 10) found = false;  // 주소가 바뀌었을 수 있으니 다시 찾기
    }
  }
}

// ---- 신호
static void gotFrame() {
  frameAt = millis();
  haveFrame = true;
  xQueueOverwrite(outbox, &frame);
}

static void readSensor() {
  Frame f;
  while (Serial1.available()) {
    bytesIn++;
    if (!sensor.feed(Serial1.read(), f) || practice) continue;
    for (int i = 0; i < f.count; i++) f.t[i].x *= RIGHT_SIGN;
    frame = f;
    gotFrame();
  }
}

static void fakeSensor() {  // 한 사람이 좌우로 흔들리며 다가왔다 멀어진다
  static uint32_t last = 0;
  if (millis() - last < 100) return;
  last = millis();
  float s = millis() / 1000.0f;
  float before = frame.count ? frame.t[0].dist() : 0;
  frame.count = 1;
  frame.t[0] = {(int)(1500 * sinf(s * 0.7f)), (int)(3000 + 2300 * cosf(s * 0.35f)), 0};
  if (before > 0) frame.t[0].v = (int)((frame.t[0].dist() - before) * 1000);  // 0.1초에 움직인 m -> cm/s
  gotFrame();
}

static void beep() {  // 맥북 화면과 같은 규칙: 가까울수록 빠르고 높게
  static uint32_t next = 0;
  const Target* t = haveFrame ? frame.nearest() : nullptr;
  if (!t || muted || (int32_t)(millis() - next) < 0) return;
  float d = fminf(RANGE_M, t->dist());
  if (M5.Speaker.tone(700 + (RANGE_M - d) * 110, 70)) beeps++;
  next = millis() + 120 + d / RANGE_M * 1000;
}

static void draw() {
  View v;
  v.frame = haveFrame ? &frame : nullptr;
  v.practice = practice;
  v.muted = muted;
  v.now = millis();
  drawRadar(canvas, v);
  canvas.pushSprite(0, 0);
}

void setup() {
  auto cfg = M5.config();
  cfg.serial_baudrate = 0;  // 아래에서 직접 켠다
  cfg.output_power = true;  // 위쪽 구멍으로 센서에 5V 를 내보낸다
  M5.begin(cfg);
  Serial.setTxBufferSize(2048);
  Serial.begin(115200);
  Serial.setTxTimeoutMs(1);  // 0 은 안 됨 (위 note 설명)
  M5.Display.setRotation(0);  // 세로. 충전 구멍이 아래
  M5.Display.setBrightness(160);
  M5.Speaker.setVolume(VOLUME);
  canvas.createSprite(M5.Display.width(), M5.Display.height());

  Serial1.setRxBufferSize(1024);
  Serial1.begin(256000, SERIAL_8N1, SENSOR_RX, -1);

  outbox = xQueueCreate(1, sizeof(Frame));
  if (USE_WIFI) {
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.begin(WIFI_NAME, WIFI_PASS);
    xTaskCreatePinnedToCore(netTask, "net", 8192, nullptr, 1, nullptr, 0);
  }
  note("[레이더] 켜진 이유 %d (9 = 전압이 뚝 떨어짐)\n", (int)esp_reset_reason());
  note("[레이더] 준비 끝. 앞 버튼 = 소리, 옆 버튼 = 연습 신호\n");
}

void loop() {
  M5.update();
  if (M5.BtnA.wasPressed()) muted = !muted;
  bool toggle = M5.BtnB.wasPressed();
  if (Serial.available()) {  // 맥에서 시험할 때
    char c = Serial.read();
    if (c == 'p') toggle = true;
    if (c == 'x') {  // 센서 전원을 3초 껐다 켜기
      M5.Power.setExtOutput(false);
      delay(500);
      while (Serial1.available()) Serial1.read();
      delay(2500);
      note("[시험] 전원 끈 동안 센서글자 %d\n", (int)Serial1.available());
      M5.Power.setExtOutput(true);
      note("[시험] 센서 전원 켬\n");
    }
  }
  if (toggle) {
    practice = !practice;
    haveFrame = false;
    frame.count = 0;
  }

  readSensor();
  if (practice) fakeSensor();
  if (haveFrame && millis() - frameAt > SENSOR_LOST_MS) haveFrame = false;
  beep();
  draw();

  static uint32_t lastLog = 0;  // 민감도 맞출 때 볼 기록
  if (millis() - lastLog > 1000) {
    lastLog = millis();
    char people[80] = "";
    for (int i = 0, n = 0; haveFrame && i < frame.count; i++)
      n += snprintf(people + n, sizeof(people) - n, " (%d,%d,%d)", frame.t[i].x, frame.t[i].y, frame.t[i].v);
    note("[레이더] %lu초, 배터리 %d%% %dmV, USB %dmV, %s, 센서글자 %lu, 삑 %lu%s, 맥북 상태 %d, %d명%s\n", millis() / 1000,
         (int)M5.Power.getBatteryLevel(), (int)M5.Power.getBatteryVoltage(), (int)M5.Power.getVBUSVoltage(),
         practice ? "연습" : haveFrame ? "센서" : "센서 없음", bytesIn, beeps, muted ? "(소리 끔)" : "", (int)net,
         haveFrame ? frame.count : 0, people);
  }
  delay(5);
}
