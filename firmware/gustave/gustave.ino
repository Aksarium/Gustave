#include <Wire.h>
#include <Adafruit_PWMServoDriver.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <ESPmDNS.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WebServer.h>

#include "secrets.h" // BOT_TOKEN and OLLAMA_HOST, see secrets.example.h
#define OLLAMA_MODEL "llama3.2" // change if you use a different model

WiFiClientSecure client;
UniversalTelegramBot bot(BOT_TOKEN, client);
WebServer server(80);

Adafruit_PWMServoDriver pwm = Adafruit_PWMServoDriver();

#define THUMB1_CH  0
#define THUMB1_OPEN  600
#define THUMB1_CLOSE 300

#define INDEX_CH   1
#define INDEX_OPEN  400
#define INDEX_CLOSE 105

#define MIDDLE_CH   2
#define MIDDLE_OPEN  490
#define MIDDLE_CLOSE 80

#define RING_CH   3
#define RING_OPEN  495
#define RING_CLOSE 135

#define PINKY_CH   4
#define PINKY_OPEN  490
#define PINKY_CLOSE 100

static int OPEN_VALS[] = {THUMB1_OPEN, INDEX_OPEN, MIDDLE_OPEN, RING_OPEN, PINKY_OPEN}; // non-const for live adj
static int CLOSE_VALS[] = {THUMB1_CLOSE, INDEX_CLOSE, MIDDLE_CLOSE, RING_CLOSE, PINKY_CLOSE};
static const char* NAMES[] = {"THUMB1", "INDEX", "MIDDLE", "RING", "PINKY"};
static const char* FINGER_NAMES[] = {"THUMB", "INDEX", "MIDDLE", "RING", "PINKY"};

unsigned long lastBotCheck = 0;
unsigned long lastMoveTime = 0;
String adminChat = "";
bool busy = false;
int rpsPick = -1;
String knownChats[10];
String knownNames[10];
int knownCount = 0;
unsigned long spamTimers[10] = {0};

int servoPos[5] = {THUMB1_OPEN, INDEX_OPEN, MIDDLE_OPEN, RING_OPEN, PINKY_OPEN};
int moveSpeed = 100; // percent, 100 = instant
int adjustFinger = -1;
String adjustChat = "";

// Stream overlay state
String lastDonor = "";
float lastAmount = 0;
String lastGesture = "";
unsigned long lastGestureTime = 0;

// Autonomous AI mode
bool autonomous = false;
unsigned long lastAutoMove = 0;
const unsigned long AUTO_INTERVAL = 25000;

// Snap-on-demand
bool snapRequested = false;

// Telegram toggle (disable when using camera)
bool telegramEnabled = true;

void moveTo(int ch, int target) {
  int cur = servoPos[ch];
  if (moveSpeed >= 100 || cur == target) {
    pwm.setPWM(ch, 0, target); servoPos[ch] = target; delay(15);
    return;
  }
  int steps = map(moveSpeed, 1, 99, 40, 2);
  int stepDelay = map(moveSpeed, 1, 99, 25, 4);
  int dir = (target > cur) ? 1 : -1;
  int dist = abs(target - cur);
  int step = dist / steps;
  if (step < 1) step = 1;
  for (int i = 0; i < steps && cur != target; i++) {
    cur += dir * step;
    if ((dir > 0 && cur > target) || (dir < 0 && cur < target)) cur = target;
    pwm.setPWM(ch, 0, cur); servoPos[ch] = cur;
    delay(stepDelay);
  }
  if (cur != target) { pwm.setPWM(ch, 0, target); servoPos[ch] = target; delay(15); }
}

void doClose(int ch) { moveTo(ch, CLOSE_VALS[ch]); }
void doOpen(int ch)  { moveTo(ch, OPEN_VALS[ch]); }
void closeAll() { for (int i = 0; i < 5; i++) doClose(i); }
void openAll()  { for (int i = 0; i < 5; i++) doOpen(i); }

void doTwitches() {
  int n = 10;
  for (int i = 0; i < n; i++) {
    int ch = random(5);
    int cur = servoPos[ch];
    int delta = random(50, 120);
    if (random(2) == 0) delta = -delta;
    int target = constrain(cur + delta, min(OPEN_VALS[ch], CLOSE_VALS[ch]), max(OPEN_VALS[ch], CLOSE_VALS[ch]));
    pwm.setPWM(ch, 0, target); servoPos[ch] = target; delay(random(80, 150));
    pwm.setPWM(ch, 0, cur); servoPos[ch] = cur; delay(random(40, 80));
  }
}

void grip(int pct) {
  pct = constrain(pct, 0, 100);
  for (int i = 0; i < 5; i++) {
    int pos = map(pct, 0, 100, OPEN_VALS[i], CLOSE_VALS[i]);
    moveTo(i, pos);
  }
  lastMoveTime = millis();
  lastAutoMove = millis();
}

void doPulse() {
  for (int r = 0; r < 5; r++) {
    grip(70); delay(600);
    grip(20); delay(400);
  }
  openAll();
  lastAutoMove = millis();
}

void autoMove() {
  String prompt = "Reply ONE letter: C=fist, O=open all, F=middle finger, P=point, R=rock, V=peace(thumb+index+middle up), W=wave. Be creative, pick randomly, don't repeat. Reply just the letter.";
  HTTPClient http;
  http.begin(OLLAMA_HOST);
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(10000);
  String body = "{\"model\":\"" + String(OLLAMA_MODEL)
    + "\",\"system\":\"You control a robot hand on a stream. Vary your choices naturally.\""
    + ",\"prompt\":\"" + escapeJson(prompt) + "\",\"stream\":false}";
  int code = http.POST(body);
  if (code == 200) {
    String raw = http.getString();
    int s = raw.indexOf("\"response\":\"");
    if (s > 0) {
      s += 12;
      int e = raw.indexOf("\"", s);
      String reply = raw.substring(s, e);
      reply.trim();
      reply.toUpperCase();
      if (reply.length() == 1 && strchr("COFRPVW", reply[0])) {
        laggedRun(reply[0]);
        lastMoveTime = millis();
        Serial.print("Auto: "); Serial.println(reply);
      }
    }
  }
  http.end();
}

void laggedRun(char cmd) {
  doTwitches(); delay(random(200, 400));
  runCmd(cmd); delay(200);
  lastAutoMove = millis();
}

void doWave() {
  for (int i = 0; i < 3; i++) {
    openAll(); delay(200);
    doClose(1); delay(200);
    doOpen(1); doClose(2); delay(200);
    doOpen(2); doClose(3); delay(200);
    doOpen(3); doClose(4); delay(200);
    doOpen(4); delay(200);
  }
}

void runCmd(char c) {
  switch (toupper(c)) {
    case 'C': closeAll(); break;
    case 'O': openAll(); break;
    case 'R': for (int i = 0; i < 5; i++) (i == 0 || i == 1 || i == 4) ? doOpen(i) : doClose(i); break;  // rock (thumb+index+pinky)
    case 'F': for (int i = 0; i < 5; i++) (i == 2) ? doOpen(i) : doClose(i); break;  // bird (middle only)
    case 'P': for (int i = 0; i < 5; i++) (i == 1) ? doOpen(i) : doClose(i); break;  // point
    case 'V': for (int i = 0; i < 5; i++) (i <= 2) ? doOpen(i) : doClose(i); break;  // peace (thumb+index+middle up)
    //case 'T': for (int i = 0; i < 5; i++) (i == 0) ? doOpen(i) : doClose(i); break;  // thumbs up
    case 'W': doWave(); break;  // wave
  }
  lastMoveTime = millis();
}

String escapeJson(const String& s) {
  String out = s;
  out.replace("\\", "\\\\");
  out.replace("\"", "\\\"");
  out.replace("\n", "\\n");
  out.replace("\r", "\\r");
  out.replace("\t", "\\t");
  return out;
}

String askOllama(const String& text) {
  HTTPClient http;
  http.begin(OLLAMA_HOST);
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(30000);

  String body = "{\"model\":\"" + String(OLLAMA_MODEL)
    + "\",\"system\":\"You control a robot hand. Reply ONE letter: C=fist, O=open all, F=middle finger, P=point(index up), R=rock(index+pinky up), V=peace(index+middle up), T=thumbs up, W=wave. Do not explain.\""
    + ",\"prompt\":\"" + escapeJson(text) + "\",\"stream\":false}";

  Serial.print("Ollama sending: "); Serial.println(text);
  int code = http.POST(body);
  Serial.print("Ollama HTTP: "); Serial.println(code);

  String reply = "";
  if (code == 200) {
    String raw = http.getString();
    int s = raw.indexOf("\"response\":\"");
    if (s > 0) {
      s += 12;
      int e = raw.indexOf("\"", s);
      reply = raw.substring(s, e);
      reply.trim();
      reply.toUpperCase();
    }
  }
  http.end();
  Serial.print("Ollama reply: "); Serial.println(reply);
  return reply;
}

String mainKeyboard() {
  return "[[\"👊 Fist\",\"🖐 Open\",\"🖕 Bird\"],[\"☝️ Point\",\"🤘 Rock\",\"✌️ Peace\"],[\"🔧 Finger\",\"✊ Grip\",\"🔁 Pulse\"],[\"🌊 Wave\",\"🎮 RPS\",\"⚙️ Speed\",\"🧠 Auto\"]]";
}

String gripKeyboard() {
  return "[[\"✊ 25%\",\"✊ 50%\",\"✊ 75%\",\"✊ 100%\"],[\"🔙 Back\"]]";
}

void sendMenu(String chat) {
  bot.sendMessageWithReplyKeyboard(chat, "Choose:", "", mainKeyboard(), true, false, false);
}

String adjSelKeyboard() {
  return "[[\"📌 Thumb\",\"📌 Index\",\"📌 Middle\"],[\"📌 Ring\",\"📌 Pinky\"],[\"🔙 Back\"]]";
}
String adjValKeyboard(int f) {
  String s = "Value: O=" + String(OPEN_VALS[f]) + " C=" + String(CLOSE_VALS[f]);
  return "[[\"➕ +100\",\"➕ +50\"],[\"➕ +10\",\"➕ +5\"],[\"➖ -5\",\"➖ -10\"],[\"➖ -50\",\"➖ -100\"],[\"🔙 Back\"]]";
}

String speedKeyboard() {
  return "[[\"🐢 30%\",\"🐇 70%\",\"⚡ 100%\"],[\"➕ +10\",\"➖ -10\"],[\"🔙 Back\"]]";
}

void addChat(String chat, String name) {
  for (int i = 0; i < knownCount; i++) if (knownChats[i] == chat) return;
  if (knownCount >= 10) return;
  knownChats[knownCount] = chat;
  knownNames[knownCount++] = name;
  Preferences prefs;
  prefs.begin("hand", false);
  prefs.putInt("count", knownCount);
  prefs.putString(("c" + String(knownCount - 1)).c_str(), chat);
  prefs.putString(("n" + String(knownCount - 1)).c_str(), name);
  prefs.end();
}

bool isSpam(String chat) {
  for (int i = 0; i < knownCount; i++) {
    if (knownChats[i] == chat && millis() - spamTimers[i] < 3000) return true;
  }
  return false;
}

void markMoved(String chat) {
  for (int i = 0; i < knownCount; i++) {
    if (knownChats[i] == chat) { spamTimers[i] = millis(); return; }
  }
}

void notifyAll(String msg) {
  for (int i = 0; i < knownCount; i++) { bot.sendMessage(knownChats[i], msg); delay(100); }
}

void logGesture(String name) {
  lastGesture = name;
  lastGestureTime = millis();
  if (server.hasArg("name")) lastDonor = server.arg("name");
  if (server.hasArg("amount")) lastAmount = server.arg("amount").toFloat();
}



void handleWave() {
  
  runCmd('W'); lastMoveTime = millis(); logGesture("Wave");
  server.send(200, "text/plain", "Wave");
}

void handleFist() {
  runCmd('C'); lastMoveTime = millis(); logGesture("Fist");
  server.send(200, "text/plain", "Fist");
}

void handleOpen() {
  openAll(); lastMoveTime = millis(); logGesture("Open");
  server.send(200, "text/plain", "Open");
}

void handleBird() {
  runCmd('F'); lastMoveTime = millis(); logGesture("Bird");
  server.send(200, "text/plain", "Bird");
}

void handlePoint() {
  runCmd('P'); lastMoveTime = millis(); logGesture("Point");
  server.send(200, "text/plain", "Point");
}

void handleRock() {
  runCmd('R'); lastMoveTime = millis(); logGesture("Rock");
  server.send(200, "text/plain", "Rock");
}

void handlePeace() {
  runCmd('V'); lastMoveTime = millis(); logGesture("Peace");
  server.send(200, "text/plain", "Peace");
}

void handlePose() {
  String b = server.arg("b");
  if (b.length() != 5) { server.send(400, "text/plain", "Need b=5bit"); return; }
  static const int chs[] = {0, 1, 2, 3, 4};
  for (int fi = 0; fi < 5; fi++) {
    if (b[fi] == '1') {
      pwm.setPWM(chs[fi], 0, OPEN_VALS[chs[fi]]);
      servoPos[chs[fi]] = OPEN_VALS[chs[fi]];
    } else {
      pwm.setPWM(chs[fi], 0, CLOSE_VALS[chs[fi]]);
      servoPos[chs[fi]] = CLOSE_VALS[chs[fi]];
    }
  }
  lastMoveTime = millis(); logGesture("Pose " + b);
  server.send(200, "text/plain", "Pose " + b);
}

void handlePulse() {
  doPulse(); lastMoveTime = millis(); logGesture("Pulse");
  server.send(200, "text/plain", "Pulse");
}

void handleFinger() {
  int idx = server.arg("idx").toInt();
  int pct = server.arg("pct").toInt();
  if (idx < 1 || idx > 4) { server.send(400, "text/plain", "Bad idx"); return; }
  pct = constrain(pct, 0, 100);
  int pos = map(pct, 0, 100, OPEN_VALS[idx], CLOSE_VALS[idx]);
  moveTo(idx, pos);
  lastMoveTime = millis();
  server.send(200, "text/plain", "Finger " + String(idx) + " " + String(pct) + "%");
}

void handleMirror() {
  static const int chs[] = {0, 1, 2, 3, 4};
  static const char* args[] = {"t", "i", "m", "r", "p"};
  for (int fi = 0; fi < 5; fi++) {
    if (server.hasArg(args[fi])) {
      int pct = constrain(server.arg(args[fi]).toInt(), 0, 100);
      int pos = map(pct, 0, 100, OPEN_VALS[chs[fi]], CLOSE_VALS[chs[fi]]);
      pwm.setPWM(chs[fi], 0, pos);
      servoPos[chs[fi]] = pos;
    }
  }
  lastMoveTime = millis();
  server.send(200, "text/plain", "Mirror OK");
}

void handleGrip() {
  int pct = server.arg("pct").toInt();
  if (pct < 1) pct = 50;
  grip(pct); lastMoveTime = millis(); logGesture("Grip " + String(pct) + "%");
  server.send(200, "text/plain", "Grip " + String(pct) + "%");
}

void handleLog() {
  if (server.hasArg("msg") && adminChat != "") {
    bot.sendMessage(adminChat, "📷 " + server.arg("msg"));
  }
  server.send(200, "text/plain", "OK");
}

void handleSnap() {
  snapRequested = true;
  server.send(200, "text/plain", adminChat);
}

void handleNeedSnap() {
  server.send(200, "text/plain", snapRequested ? "1" : "0");
}

void handleSnapDone() {
  snapRequested = false;
  server.send(200, "text/plain", "OK");
}

void handleGetAdmin() {
  server.send(200, "text/plain", adminChat);
}

void handleAuto() {
  autonomous = !autonomous;
  if (autonomous) lastAutoMove = millis();
  server.send(200, "text/plain", autonomous ? "Auto ON" : "Auto OFF");
}

void handleTelegramToggle() {
  telegramEnabled = !telegramEnabled;
  server.send(200, "text/plain", telegramEnabled ? "Telegram ON" : "Telegram OFF");
}

void handleRPS() {
  openAll(); delay(600);
  doOpen(1); delay(450); doClose(1);
  doOpen(2); delay(450); doClose(2);
  doOpen(3); delay(450); doClose(3);
  doOpen(4); delay(450); doClose(4);
  delay(400);
  rpsPick = random(3);
  if (rpsPick == 0) { runCmd('C'); server.send(200, "text/plain", "0"); }
  else if (rpsPick == 1) { runCmd('O'); server.send(200, "text/plain", "1"); }
  else { runCmd('V'); server.send(200, "text/plain", "2"); }
  lastMoveTime = millis();
}

void handleRPSChoice() {
  server.send(200, "text/plain", String(rpsPick));
}

void handleStatus() {
  String json = "{\"gesture\":\"" + lastGesture + "\",\"donor\":\"" + lastDonor + "\",\"amount\":" + String(lastAmount, 2) + ",\"time\":" + String(lastGestureTime) + ",\"auto\":" + (autonomous ? "true" : "false") + "}";
  server.send(200, "application/json", json);
}

void handleOverlay() {
  String page = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<style>
*{margin:0;padding:0;box-sizing:border-box}
body{font-family:'Segoe UI',Arial,sans-serif;background:transparent;overflow:hidden;width:100vw;height:100vh;display:flex;align-items:center;justify-content:center}
#card{background:rgba(0,0,0,.65);border-radius:24px;padding:40px 60px;text-align:center;backdrop-filter:blur(8px);border:1px solid rgba(255,255,255,.1);transition:opacity .4s;min-width:400px}
#emoji{font-size:96px;line-height:1;margin-bottom:8px;transition:transform .3s}
#gesture{font-size:48px;font-weight:700;color:#fff;text-shadow:0 2px 12px rgba(0,0,0,.5);margin-bottom:4px}
#sub{font-size:20px;color:rgba(255,255,255,.6);min-height:28px}
#donor{font-size:28px;font-weight:600;color:#ffd700;margin-top:8px}
#amt{font-size:18px;color:rgba(255,215,0,.7)}
.fade{opacity:0!important}
</style>
</head>
<body>
<div id="card">
<div id="emoji">🤖</div>
<div id="gesture">Waiting...</div>
<div id="sub">Donate to trigger a gesture!</div>
<div id="donor"></div>
<div id="amt"></div>
</div>
<script>
const emojis={Fist:"👊",Open:"🖐",Bird:"🖕",Point:"☝️",Rock:"🤘",Peace:"✌️",Wave:"🌊",Pulse:"🔁",Grip:"✊"};
let lastT=0;
setInterval(async()=>{
  try{
    let r=await fetch('/status');
    let d=await r.json();
    if(d.time!=lastT){
      lastT=d.time;
      let e=document.getElementById('emoji');
      let g=document.getElementById('gesture');
      let s=document.getElementById('sub');
      let dn=document.getElementById('donor');
      let a=document.getElementById('amt');
      e.textContent=emojis[d.gesture.split(' ')[0]]||'🤖';
      g.textContent=d.gesture||'Waiting...';
      if(d.donor){dn.textContent=d.donor;a.textContent='$'+d.amount.toFixed(2);s.textContent=''}
      else{dn.textContent='';a.textContent='';s.textContent='Donate to trigger a gesture!'}
    }
  }catch(e){}
},1000);
</script>
</body>
</html>
)rawliteral";
  server.send(200, "text/html", page);
}

void handleTelegram() {
  int num = bot.getUpdates(bot.last_message_received + 1);
  if (num > 0) { Serial.print("Telegram msgs: "); Serial.println(num); }
  while (num--) {
    String raw = bot.messages[num].text;
    String chat = bot.messages[num].chat_id;
    String name = bot.messages[num].from_name;
    String from_id = bot.messages[num].from_id;
    Serial.print("From "); Serial.print(name); Serial.print(" ("); Serial.print(from_id); Serial.print("): "); Serial.println(raw);

    if (raw == "/admin") {
      adminChat = chat;
      bot.sendMessage(chat, "You are now admin");
      sendMenu(chat);
      busy = false; continue;
    }

    if (adminChat == "") {
      if (name.indexOf("Nick") >= 0) { adminChat = chat; bot.sendMessage(chat, "👑 Welcome back"); }
      else { bot.sendMessage(chat, "🟢 Hand online"); }
    }

    if (raw == "") continue;

    addChat(chat, name);

    if (chat != adminChat && isSpam(chat)) {
      bot.sendMessage(chat, "⏳ Too fast!");
      continue;
    }

    if (busy && raw != "/admin" && raw != "/start" && raw != "/menu") {
      bot.sendMessage(chat, "⏳ Hand busy, try again");
      continue;
    }
    busy = true;

    // Adjust mode: must intercept before speed/gesture buttons
    if (adjustChat == chat && adjustFinger >= 0) {
      int f = adjustFinger;
      if (raw == "+100" || raw == "➕ +100") { CLOSE_VALS[f] += 100; doClose(f); busy = false; bot.sendMessageWithReplyKeyboard(chat, String(FINGER_NAMES[f]) + ":  O=" + String(OPEN_VALS[f]) + "  C=" + String(CLOSE_VALS[f]), "", adjValKeyboard(f), true, false, false); continue; }
      if (raw == "+50" || raw == "➕ +50") { CLOSE_VALS[f] += 50; doClose(f); busy = false; bot.sendMessageWithReplyKeyboard(chat, String(FINGER_NAMES[f]) + ":  O=" + String(OPEN_VALS[f]) + "  C=" + String(CLOSE_VALS[f]), "", adjValKeyboard(f), true, false, false); continue; }
      if (raw == "+10" || raw == "➕ +10") { CLOSE_VALS[f] += 10; doClose(f); busy = false; bot.sendMessageWithReplyKeyboard(chat, String(FINGER_NAMES[f]) + ":  O=" + String(OPEN_VALS[f]) + "  C=" + String(CLOSE_VALS[f]), "", adjValKeyboard(f), true, false, false); continue; }
      if (raw == "+5" || raw == "➕ +5") { CLOSE_VALS[f] += 5; doClose(f); busy = false; bot.sendMessageWithReplyKeyboard(chat, String(FINGER_NAMES[f]) + ":  O=" + String(OPEN_VALS[f]) + "  C=" + String(CLOSE_VALS[f]), "", adjValKeyboard(f), true, false, false); continue; }
      if (raw == "-5" || raw == "➖ -5") { CLOSE_VALS[f] -= 5; doClose(f); busy = false; bot.sendMessageWithReplyKeyboard(chat, String(FINGER_NAMES[f]) + ":  O=" + String(OPEN_VALS[f]) + "  C=" + String(CLOSE_VALS[f]), "", adjValKeyboard(f), true, false, false); continue; }
      if (raw == "-10" || raw == "➖ -10") { CLOSE_VALS[f] -= 10; doClose(f); busy = false; bot.sendMessageWithReplyKeyboard(chat, String(FINGER_NAMES[f]) + ":  O=" + String(OPEN_VALS[f]) + "  C=" + String(CLOSE_VALS[f]), "", adjValKeyboard(f), true, false, false); continue; }
      if (raw == "-50" || raw == "➖ -50") { CLOSE_VALS[f] -= 50; doClose(f); busy = false; bot.sendMessageWithReplyKeyboard(chat, String(FINGER_NAMES[f]) + ":  O=" + String(OPEN_VALS[f]) + "  C=" + String(CLOSE_VALS[f]), "", adjValKeyboard(f), true, false, false); continue; }
      if (raw == "-100" || raw == "➖ -100") { CLOSE_VALS[f] -= 100; doClose(f); busy = false; bot.sendMessageWithReplyKeyboard(chat, String(FINGER_NAMES[f]) + ":  O=" + String(OPEN_VALS[f]) + "  C=" + String(CLOSE_VALS[f]), "", adjValKeyboard(f), true, false, false); continue; }
    }

    // Menu / Start
    if (raw == "/start" || raw == "/menu") {
      busy = false;
      sendMenu(chat);
      continue;
    }

    // Back
    if (raw == "🔙 Back") {
      if (adjustChat == chat && adjustFinger >= 0) { adjustFinger = -1; busy = false; bot.sendMessageWithReplyKeyboard(chat, "Select finger:", "", adjSelKeyboard(), true, false, false); continue; }
      if (adjustChat == chat) { adjustChat = ""; }
      busy = false; sendMenu(chat);
      continue;
    }

    // Finger sub-menu
    if (raw == "🔧 Finger") {
      String kb = "[[\"👍 Thumb O\",\"👍 Thumb C\"],[\"☝️ Index O\",\"☝️ Index C\"],[\"🖕 Middle O\",\"🖕 Middle C\"],[\"💍 Ring O\",\"💍 Ring C\"],[\"🤙 Pinky O\",\"🤙 Pinky C\"],[\"🔙 Back\"]]";
      busy = false; bot.sendMessageWithReplyKeyboard(chat, "Finger: O=open  C=close", "", kb, true, false, false);
      continue;
    }

    // Wave
    if (raw == "🌊 Wave" || raw == "/wave" || raw == "WAVE") {
      laggedRun('W'); lastMoveTime = millis(); markMoved(chat);
      busy = false; bot.sendMessage(chat, "🌊 Wave");
      if (adminChat != "" && chat != adminChat) bot.sendMessage(adminChat, name + " waved");
      continue;
    }

    // Speed menu
    if (raw == "⚙️ Speed" || raw == "/speed" || raw == "SPEED") {
      busy = false;
      bot.sendMessageWithReplyKeyboard(chat, "Speed: " + String(moveSpeed) + "%", "", speedKeyboard(), true, false, false);
      continue;
    }

    // Speed preset buttons
    if (raw == "🐢 30%" || raw == "30%") { moveSpeed = 30; busy = false; bot.sendMessageWithReplyKeyboard(chat, "Speed set to 30%", "", speedKeyboard(), true, false, false); continue; }
    if (raw == "🐇 70%" || raw == "70%") { moveSpeed = 70; busy = false; bot.sendMessageWithReplyKeyboard(chat, "Speed set to 70%", "", speedKeyboard(), true, false, false); continue; }
    if (raw == "⚡ 100%" || raw == "100%") { moveSpeed = 100; busy = false; bot.sendMessageWithReplyKeyboard(chat, "Speed set to 100%", "", speedKeyboard(), true, false, false); continue; }

    // Speed fine adjustment
    if (raw == "➕ +10") { moveSpeed = min(100, moveSpeed + 10); busy = false; bot.sendMessageWithReplyKeyboard(chat, "Speed set to " + String(moveSpeed) + "%", "", speedKeyboard(), true, false, false); continue; }
    if (raw == "➖ -10") { moveSpeed = max(1, moveSpeed - 10); busy = false; bot.sendMessageWithReplyKeyboard(chat, "Speed set to " + String(moveSpeed) + "%", "", speedKeyboard(), true, false, false); continue; }

    // Grip sub-menu
    if (raw == "✊ Grip" || raw == "/grip" || raw == "GRIP") {
      busy = false;
      bot.sendMessageWithReplyKeyboard(chat, "Grip level:", "", gripKeyboard(), true, false, false);
      continue;
    }

    // Grip level buttons
    if (raw == "✊ 25%") { grip(25); lastMoveTime = millis(); markMoved(chat); busy = false; bot.sendMessage(chat, "Grip 25%"); continue; }
    if (raw == "✊ 50%") { grip(50); lastMoveTime = millis(); markMoved(chat); busy = false; bot.sendMessage(chat, "Grip 50%"); continue; }
    if (raw == "✊ 75%") { grip(75); lastMoveTime = millis(); markMoved(chat); busy = false; bot.sendMessage(chat, "Grip 75%"); continue; }
    if (raw == "✊ 100%") { grip(100); lastMoveTime = millis(); markMoved(chat); busy = false; bot.sendMessage(chat, "Grip 100%"); continue; }

    // Pulse
    if (raw == "🔁 Pulse" || raw == "/pulse" || raw == "PULSE") {
      doPulse(); lastMoveTime = millis(); markMoved(chat);
      busy = false; bot.sendMessage(chat, "🔁 Pulse");
      if (adminChat != "" && chat != adminChat) bot.sendMessage(adminChat, name + " pulsed");
      continue;
    }

    // Autonomous AI toggle
    if (raw == "🧠 Auto") {
      autonomous = !autonomous;
      busy = false;
      if (autonomous) { lastAutoMove = millis(); bot.sendMessage(chat, "🧠 AI auto-mode ON"); }
      else { bot.sendMessage(chat, "🧠 AI auto-mode OFF"); }
      continue;
    }

    String upper = raw;
    upper.toUpperCase();

    // Speed control text commands
    if (upper.startsWith("SPEED ") || upper.startsWith("SP ")) {
      String s = upper.substring(upper.lastIndexOf(' ') + 1);
      int v = s.toInt();
      if (v < 1) v = 1;
      if (v > 100) v = 100;
      moveSpeed = v;
      busy = false;
      bot.sendMessage(chat, "Speed set to " + String(v) + "%");
      continue;
    }

    // RPS game
    if (raw == "🎮 RPS" || raw == "RPS" || raw == "/rps") {
      openAll(); delay(600);
      bot.sendMessage(chat, "4..."); doOpen(1); delay(450); doClose(1); lastMoveTime = millis();
      bot.sendMessage(chat, "3..."); doOpen(2); delay(450); doClose(2); lastMoveTime = millis();
      bot.sendMessage(chat, "2..."); doOpen(3); delay(450); doClose(3); lastMoveTime = millis();
      bot.sendMessage(chat, "1..."); doOpen(4); delay(450); doClose(4); lastMoveTime = millis();
      delay(400);
      int pick = random(3);
      if (pick == 0) { runCmd('C'); bot.sendMessage(chat, "Rock 🪨"); }
      else if (pick == 1) { runCmd('O'); bot.sendMessage(chat, "Paper 📄"); }
      else { for (int i = 0; i < 5; i++) (i == 0 || i == 1 || i == 2) ? doOpen(i) : doClose(i); bot.sendMessage(chat, "Scissors ✂️"); lastMoveTime = millis(); }
      markMoved(chat);
      if (adminChat != "" && chat != adminChat) {
        bot.sendMessage(adminChat, name + " played RPS");
      }
      busy = false; continue;
    }

    // Admin commands
    if (chat == adminChat) {
      // Adjust mode: select finger
      bool adjSel = false;
      for (int f = 0; f < 5 && !adjSel; f++) {
        if (upper.startsWith("📌") && upper.indexOf(FINGER_NAMES[f]) >= 0) {
          adjustFinger = f; adjustChat = chat; adjSel = true; busy = false;
          bot.sendMessageWithReplyKeyboard(chat, String(FINGER_NAMES[f]) + ":  O=" + String(OPEN_VALS[f]) + "  C=" + String(CLOSE_VALS[f]), "", adjValKeyboard(f), true, false, false);
        }
      }
      if (adjSel) continue;
      // Enter adjust mode
      if (upper == "/ADJUST" || upper == "ADJUST") {
        adjustFinger = -1; adjustChat = chat; busy = false;
        bot.sendMessageWithReplyKeyboard(chat, "Select finger:", "", adjSelKeyboard(), true, false, false);
        continue;
      }

      if (upper == "SNAP" || upper == "/SNAP") {
        snapRequested = true;
        bot.sendMessage(chat, "📸 Taking snapshot...");
        busy = false; continue;
      }

      if (upper == "/USERS" || upper == "USERS") {
        String msg = "Users (" + String(knownCount) + "):\n";
        for (int i = 0; i < knownCount; i++) msg += knownNames[i] + " (" + knownChats[i] + ")\n";
        busy = false; bot.sendMessage(chat, msg);
        continue;
      }
      if (upper.startsWith("HELP") || upper.startsWith("HI")) {
        String h = "👋 Gestures:\nC Fist  O Open  F Bird  P Point  R Rock  V Peace  T Thumb  W Wave\n\n⚙️ Speed:\nspeed 30  speed 70  speed 100\n\n👑 Admin:\nusers - list all\nadjust - button-based adjustment\nclose index 80 - set close value\nopen index 400 - set open value\nmove index 200 - test any position\nreverse index - swap open/close";
        busy = false; bot.sendMessage(chat, h);
        continue;
      }
      bool adminDone = false;
      String adminCmd = upper;
      for (int f = 0; f < 5 && !adminDone; f++) {
        String fn = String(FINGER_NAMES[f]);
        if (adminCmd.startsWith("CLOSE " + fn + " ") || adminCmd.startsWith("CLOSE " + String(f) + " ")) {
          int v = adminCmd.substring(adminCmd.lastIndexOf(' ') + 1).toInt();
          if (v > 0 && v < 4096) { CLOSE_VALS[f] = v; pwm.setPWM(f, 0, v); servoPos[f] = v; bot.sendMessage(chat, fn + " CLOSE=" + String(v)); }
          adminDone = true; busy = false; lastMoveTime = millis(); break;
        }
        if (adminCmd.startsWith("OPEN " + fn + " ") || adminCmd.startsWith("OPEN " + String(f) + " ")) {
          int v = adminCmd.substring(adminCmd.lastIndexOf(' ') + 1).toInt();
          if (v > 0 && v < 4096) { OPEN_VALS[f] = v; pwm.setPWM(f, 0, v); servoPos[f] = v; bot.sendMessage(chat, fn + " OPEN=" + String(v)); }
          adminDone = true; busy = false; lastMoveTime = millis(); break;
        }
        if (adminCmd == "REVERSE " + fn || adminCmd == "REVERSE " + String(f)) {
          int tmp = OPEN_VALS[f]; OPEN_VALS[f] = CLOSE_VALS[f]; CLOSE_VALS[f] = tmp;
          doOpen(f); bot.sendMessage(chat, fn + " reversed. OPEN=" + String(OPEN_VALS[f]) + " CLOSE=" + String(CLOSE_VALS[f]));
          adminDone = true; busy = false; lastMoveTime = millis(); break;
        }
        if (adminCmd.startsWith("MOVE " + fn + " ") || adminCmd.startsWith("MOVE " + String(f) + " ")) {
          int v = adminCmd.substring(adminCmd.lastIndexOf(' ') + 1).toInt();
          if (v > 0 && v < 4096) { pwm.setPWM(f, 0, v); servoPos[f] = v; bot.sendMessage(chat, fn + " = " + String(v)); }
          adminDone = true; busy = false; lastMoveTime = millis(); break;
        }
      }
      if (adminDone) continue;
    }

    char cmd = 0;
    bool usedAi = false;

    // Individual finger control
    for (int f = 0; f < 5; f++) {
      if (upper.indexOf(FINGER_NAMES[f]) >= 0) {
        char last = raw.charAt(raw.length() - 1);
        if (last == 'C' || last == 'c' || upper.indexOf("CLOSE") >= 0) {
          doClose(f); lastMoveTime = millis(); markMoved(chat); bot.sendMessage(chat, String(FINGER_NAMES[f]) + " close"); cmd = 1; break;
        }
        if (last == 'O' || last == 'o' || upper.indexOf("OPEN") >= 0) {
          doOpen(f); lastMoveTime = millis(); markMoved(chat); bot.sendMessage(chat, String(FINGER_NAMES[f]) + " open"); cmd = 1; break;
        }
      }
    }
    if (cmd) { busy = false; continue; }

    if (upper.indexOf("FIST") >= 0 || upper == "C" || upper.indexOf("CLOSE") >= 0) cmd = 'C';
    else if (upper.indexOf("OPEN") >= 0 || upper == "O") cmd = 'O';
    else if (upper == "R" || upper.indexOf("ROCK") >= 0 || upper.indexOf("🤘") >= 0) cmd = 'R';
    else if (upper.indexOf("BIRD") >= 0) cmd = 'F';
    else if (upper.indexOf("POINT") >= 0) cmd = 'P';
    else if (upper.indexOf("PEACE") >= 0 || upper.indexOf("VICTORY") >= 0) cmd = 'V';
    else if (upper == "W" || upper.indexOf("WAVE") >= 0) cmd = 'W';
    else if (upper.indexOf("HELP") >= 0 || upper.indexOf("HI") >= 0) {
      busy = false; sendMenu(chat);
      continue;
    } else {
      usedAi = true;
      bot.sendMessage(chat, "Asking AI...");
      String ai = askOllama(raw);
      if (ai.length() == 1 && strchr("COFRPVW", ai[0])) {
        cmd = ai[0];
      } else {
        bot.sendMessage(chat, "AI didn't understand. Try: HELP");
        busy = false; sendMenu(chat);
        continue;
      }
    }

    if (cmd) {
      laggedRun(cmd); lastAutoMove = millis(); markMoved(chat);
      bot.sendMessage(chat, String("Done"));
      if (adminChat != "" && chat != adminChat) {
        String msg = name + " (ID:" + from_id + "): " + raw + " -> " + cmd;
        bot.sendMessage(adminChat, msg);
      }
    }
    busy = false;
  }
}

void handleSerial() {
  static int ch = -1;
  if (!Serial.available()) return;

  char c = toupper(Serial.read());
  if (c == '\n' || c == '\r') { ch = -1; return; }
  if (c >= '0' && c <= '4') { ch = c - '0'; return; }
  if (c == '+' && ch >= 0) { CLOSE_VALS[ch] += 10; doClose(ch); Serial.print(NAMES[ch]); Serial.print(" CLOSE="); Serial.println(CLOSE_VALS[ch]); ch = -1; return; }
  if (c == '-' && ch >= 0) { CLOSE_VALS[ch] -= 10; doClose(ch); Serial.print(NAMES[ch]); Serial.print(" CLOSE="); Serial.println(CLOSE_VALS[ch]); ch = -1; return; }
  if (c == '=' && ch >= 0) { int v = Serial.parseInt(); if (v > 0) { pwm.setPWM(ch, 0, v); servoPos[ch] = v; Serial.print(NAMES[ch]); Serial.print(" = "); Serial.println(v); } ch = -1; return; }
  if (c == 'C') { if (ch >= 0) { doClose(ch); Serial.print(NAMES[ch]); Serial.println(" 90"); } else { closeAll(); Serial.println("ALL 90"); } ch = -1; return; }
  if (c == 'O') { if (ch >= 0) { doOpen(ch); Serial.print(NAMES[ch]); Serial.println(" 0"); } else { openAll(); Serial.println("ALL 0"); } ch = -1; return; }
  if (c == 'F') { ch = -1; runCmd('F'); Serial.println("BIRD"); return; }
  if (c == 'P') { ch = -1; runCmd('P'); Serial.println("POINT"); return; }
  if (c == 'V') { ch = -1; runCmd('V'); Serial.println("PEACE"); return; }
  if (c == 'T') { ch = -1; runCmd('T'); Serial.println("THUMB"); return; }
  if (c == 'R') { ch = -1; runCmd('R'); Serial.println("ROCK"); return; }
  if (c == 'W') { ch = -1; runCmd('W'); Serial.println("WAVE"); return; }
  if (c == '?') { ch = -1; for (int i = 0; i < 5; i++) { Serial.print(NAMES[i]); Serial.print(" O="); Serial.print(OPEN_VALS[i]); Serial.print(" C="); Serial.println(CLOSE_VALS[i]); } return; }
  ch = -1;
}

void setup() {
  Serial.begin(115200);

  Preferences prefs;
  prefs.begin("hand", true);
  knownCount = prefs.getInt("count", 0);
  if (knownCount > 10) knownCount = 10;
  for (int i = 0; i < knownCount; i++) {
    knownChats[i] = prefs.getString(("c" + String(i)).c_str(), "");
    knownNames[i] = prefs.getString(("n" + String(i)).c_str(), "");
    spamTimers[i] = 0;
  }
  prefs.end();

  WiFiManager wm;
  wm.setTimeout(120);
  bool connected = wm.autoConnect("Gustave-AP");
  if (connected) {
    Serial.print("Connected, IP: "); Serial.println(WiFi.localIP());
    if (!MDNS.begin("gustave")) { Serial.println("mDNS failed"); }
  } else {
    Serial.println("WiFi failed, rebooting...");
    ESP.restart();
  }

  client.setInsecure();
  client.setTimeout(3000);

  server.on("/wave", handleWave);
  server.on("/fist", handleFist);
  server.on("/open", handleOpen);
  server.on("/bird", handleBird);
  server.on("/point", handlePoint);
  server.on("/rock", handleRock);
  server.on("/peace", handlePeace);
  server.on("/pose", handlePose);
  server.on("/pulse", handlePulse);
  server.on("/finger", handleFinger);
  server.on("/mirror", handleMirror);
  server.on("/grip", handleGrip);
  server.on("/status", handleStatus);
  server.on("/overlay", handleOverlay);
  server.on("/log", handleLog);
  server.on("/snap", handleSnap);
  server.on("/needsnap", handleNeedSnap);
  server.on("/snapdone", handleSnapDone);
  server.on("/getadmin", handleGetAdmin);
  server.on("/auto", handleAuto);
  server.on("/telegram", handleTelegramToggle);
  server.on("/rps", handleRPS);
  server.on("/rpschoice", handleRPSChoice);
  server.begin();
  Serial.print("HTTP server at http://"); Serial.println(WiFi.localIP());

  // Flush old messages sent while offline
  int n = bot.getUpdates(bot.last_message_received + 1);
  if (n > 0) bot.last_message_received = bot.messages[n - 1].update_id;

  Wire.begin(21, 48);
  pwm.begin();
  pwm.setPWMFreq(50);
  openAll();
  lastMoveTime = millis();

  randomSeed(analogRead(0));
  Serial.println("Ready");
  Serial.print("Known users: "); Serial.println(knownCount);
  notifyAll("🟢 Hand online");
}

void loop() {
  server.handleClient();
  handleSerial();
  if (telegramEnabled && millis() - lastBotCheck > 1000) {
    lastBotCheck = millis();
    handleTelegram();
  }
  if (lastMoveTime > 0 && millis() - lastMoveTime > 60000) {
    openAll();
    lastMoveTime = millis();
  }
  if (autonomous && millis() - lastAutoMove > AUTO_INTERVAL) {
    lastAutoMove = millis();
    autoMove();
  }
}
