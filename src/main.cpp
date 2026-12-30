#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <WiFiManager.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <ESPmDNS.h>

// --- Clock Pin Definitions ---
const int segmentPins[8] = {13, 12, 14, 27, 26, 25, 33, 32};
const int digitPins[4]   = {19, 18, 5, 17};

const int BTN_WEATHER    = 4;   // Button 1: Weather
const int BTN_TIMER      = 16;  // Button 2: Timer
const int BTN_STOP       = 21;  // Button 3: Stop / Silence
const int BUZZER_PIN     = 2;

// --- OpenWeatherMap Configuration ---
const String apiKey   = "YOUR_OWM_API_KEY";
const String city     = "City_Name"; // Replace with your city name
const String country  = "Country_name"; // Replace with your country code

// Common Anode Patterns (0 = ON, 1 = OFF; bits 0..6 = a..g, bit 7 = dp)
const byte digitPatterns[10] = {
  0b11000000, // 0
  0b11111001, // 1
  0b10100100, // 2
  0b10110000, // 3
  0b10011001, // 4
  0b10010010, // 5
  0b10000010, // 6
  0b11111000, // 7
  0b10000000, // 8
  0b10010000  // 9
};

// Custom Character Patterns (Common Anode: 0 = ON, 1 = OFF)
const byte charC      = 0b11000110; // 'C'
const byte charE      = 0b10000110; // 'E'
const byte charH      = 0b10001001; // 'H'
const byte charL      = 0b11000111; // 'L'
const byte charO      = 0b11000000; // 'O'
const byte charN      = 0b11001000; // 'n'
const byte charS      = 0b10010010; // 'S'
const byte charY      = 0b10010001; // 'Y'
const byte charDegree = 0b10011100; // Degree symbol

WebServer server(80);

// --- System Variables ---
volatile int hours = 12, minutes = 0, seconds = 0;
volatile int currentTemp = 0;
bool hasTempData = false;

const int NUM_ALARMS = 3;
int alarmHours[NUM_ALARMS]    = {7, 12, 20};
int alarmMinutes[NUM_ALARMS]  = {0, 0, 0};
bool alarmEnabled[NUM_ALARMS] = {false, false, false};
volatile bool alarmRinging = false;

volatile unsigned long timerEndTime = 0;
volatile bool timerActive = false;
volatile bool timerBeeping = false;

enum DisplayMode { MODE_CLOCK, MODE_TEMP, MODE_TIMER };
volatile DisplayMode currentMode = MODE_CLOCK;
unsigned long tempDisplayStartTime = 0;
unsigned long temporaryClockStartTime = 0;
bool temporaryClockActive = false;

unsigned long lastTimeUpdate = 0;
unsigned long lastWeatherUpdate = 0;

bool lastStateWeather = HIGH;
bool lastStateTimer   = HIGH;
bool lastStateStop    = HIGH;

portMUX_TYPE frameMux = portMUX_INITIALIZER_UNLOCKED;
byte framePatterns[4] = {0xFF, 0xFF, 0xFF, 0xFF};

void setFramePatterns(byte p0, byte p1, byte p2, byte p3) {
  portENTER_CRITICAL(&frameMux);
  framePatterns[0] = p0;
  framePatterns[1] = p1;
  framePatterns[2] = p2;
  framePatterns[3] = p3;
  portEXIT_CRITICAL(&frameMux);
}

void writeSingleDigitHardware(int digitIndex, byte pattern) {
  for (int i = 0; i < 4; i++) digitalWrite(digitPins[i], LOW);
  for (int i = 0; i < 8; i++) {
    digitalWrite(segmentPins[i], ((pattern >> i) & 0x01) ? HIGH : LOW);
  }
  digitalWrite(digitPins[digitIndex], HIGH);
  delayMicroseconds(2000);
  digitalWrite(digitPins[digitIndex], LOW);
}

void displayTask(void *pvParameters) {
  while (true) {
    byte localPat[4];
    portENTER_CRITICAL(&frameMux);
    for (int i = 0; i < 4; i++) localPat[i] = framePatterns[i];
    portEXIT_CRITICAL(&frameMux);

    for (int d = 0; d < 4; d++) {
      writeSingleDigitHardware(d, localPat[d]);
    }
    vTaskDelay(pdMS_TO_TICKS(2));
  }
}

void displayWord(byte p1, byte p2, byte p3, byte p4, int durationMs) {
  setFramePatterns(p1, p2, p3, p4);
  delay(durationMs);
}

byte makeDigitByte(int number, bool showDot) {
  if (number < 0) number = 0;
  if (number > 9) number = number % 10;
  byte pattern = digitPatterns[number];
  if (showDot) pattern &= 0b01111111;
  return pattern;
}

void handleRoot() {
  if (!server.authenticate("ADMIN", "CHANGE_ME")) {
    return server.requestAuthentication();
  }

  if (server.hasArg("setManualTime")) {
    hours = server.arg("manualH").toInt();
    minutes = server.arg("manualM").toInt();
    seconds = 0;
  }

  if (server.hasArg("h0")) {
    for (int i = 0; i < NUM_ALARMS; i++) {
      String hArg  = "h" + String(i);
      String mArg  = "m" + String(i);
      String enArg = "en" + String(i);

      if (server.hasArg(hArg) && server.hasArg(mArg)) {
        alarmHours[i]   = server.arg(hArg).toInt();
        alarmMinutes[i] = server.arg(mArg).toInt();
        alarmEnabled[i] = server.hasArg(enArg);
      }
    }
  }

  String html = "<html><head><title>ESP32 Clock Portal</title></head><body>";
  html += "<h2>ESP32 Clock & Multi-Alarm Control</h2><hr>";
  html += "<form action='/' method='POST'>";

  html += "<h3>Manual Time (Offline Fallback)</h3>";
  html += "Time: <input type='number' name='manualH' min='0' max='23' value='" + String(hours) + "'> : ";
  html += "<input type='number' name='manualM' min='0' max='59' value='" + String(minutes) + "'> ";
  html += "<input type='submit' name='setManualTime' value='Set Time'><br><hr>";

  html += "<h3>Alarms Configuration</h3>";
  for (int i = 0; i < NUM_ALARMS; i++) {
    html += "<b>Alarm " + String(i + 1) + ":</b> ";
    html += "<input type='number' name='h" + String(i) + "' min='0' max='23' value='" + String(alarmHours[i]) + "'> : ";
    html += "<input type='number' name='m" + String(i) + "' min='0' max='59' value='" + String(alarmMinutes[i]) + "'> ";
    html += "<input type='checkbox' name='en" + String(i) + "' " + String(alarmEnabled[i] ? "checked" : "") + "> Enable<br><br>";
  }

  html += "<input type='submit' value='Save All Settings'>";
  html += "</form></body></html>";

  server.send(200, "text/html", html);
}

void fetchWeather() {
  if (WiFi.status() == WL_CONNECTED) {
    HTTPClient http;
    String url = "http://api.openweathermap.org/data/2.5/weather?q=" + city + "," + country + "&appid=" + apiKey + "&units=metric";
    http.begin(url);
    int httpCode = http.GET();
    if (httpCode == 200) {
      JsonDocument doc;
      deserializeJson(doc, http.getString());
      currentTemp = doc["main"]["temp"];
      hasTempData = true;
    }
    http.end();
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);

  for (int i = 0; i < 8; i++) pinMode(segmentPins[i], OUTPUT);
  for (int i = 0; i < 4; i++) {
    pinMode(digitPins[i], OUTPUT);
    digitalWrite(digitPins[i], LOW);
  }

  pinMode(BTN_WEATHER, INPUT_PULLUP);
  pinMode(BTN_TIMER, INPUT_PULLUP);
  pinMode(BTN_STOP, INPUT_PULLUP);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  xTaskCreatePinnedToCore(displayTask, "DisplayTask", 2048, NULL, 1, NULL, 1);

  // Boot Animation Step 1: HELLO
  displayWord(charH, charE, charL, charL, 1000);

  // Boot Animation Step 2: CONN
  displayWord(charC, charO, charN, charN, 500);

  // WiFiManager: Tries saved Wi-Fi, opens AP portal ("ESP32-Clock-Setup") if failed/missing
  WiFiManager wm;
  wm.setConfigPortalTimeout(180);
  wm.autoConnect("ESP32-Clock-Setup", "Clock1234");// Start WiFiManager portal if not connected

  Serial.print("Connected! IP address: http://");
  Serial.println(WiFi.localIP());

  // Boot Animation Step 3: SYNC
  displayWord(charS, charY, charN, charC, 1000);
  configTime(21600, 0, "pool.ntp.org");

  // Start mDNS service so you can access via http://clock.local

  if (MDNS.begin("clock")) {
    Serial.println("mDNS responder started: http://clock.local");
  }

  server.on("/", handleRoot);
  server.begin();
  fetchWeather();
}

void loop() {
  server.handleClient();
  unsigned long currentMillis = millis();

  bool currWeather = digitalRead(BTN_WEATHER);
  bool currTimer   = digitalRead(BTN_TIMER);
  bool currStop    = digitalRead(BTN_STOP);

  // 1. Weather Button Action
  if (lastStateWeather == HIGH && currWeather == LOW) {
    currentMode = MODE_TEMP;
    tempDisplayStartTime = currentMillis;
    temporaryClockActive = false;
  }

  // 2. Timer Button Action
  if (lastStateTimer == HIGH && currTimer == LOW) {
    if (!timerActive) {
      timerActive = true;
      timerEndTime = currentMillis + 600000;
    } else {
      timerEndTime += 600000;
    }
    currentMode = MODE_TIMER;
    temporaryClockActive = false;
  }

  // 3. Stop / Silence Button Action (GPIO 21)
  if (lastStateStop == HIGH && currStop == LOW) {
    alarmRinging = false;
    timerBeeping = false;
    timerActive = false;
    noTone(BUZZER_PIN);
    digitalWrite(BUZZER_PIN, LOW);
    currentMode = MODE_CLOCK;
    temporaryClockActive = false;
  }

  lastStateWeather = currWeather;
  lastStateTimer   = currTimer;
  lastStateStop    = currStop;

  // Mode Auto-Reset (Temp to Clock after 5s)
  if (currentMode == MODE_TEMP && (currentMillis - tempDisplayStartTime > 5000)) {
    currentMode = MODE_CLOCK;
  }

  // Temporary Clock view after stopping alarm/timer -> return to Timer tab after 5s
  if (temporaryClockActive && (currentMillis - temporaryClockStartTime > 5000)) {
    temporaryClockActive = false;
    if (timerActive) {
      currentMode = MODE_TIMER;
    }
  }

  // Time Update (NTP with 1-second software fallback if internet is offline)
  if (currentMillis - lastTimeUpdate > 1000) {
    struct tm timeinfo;
    if (getLocalTime(&timeinfo)) {
      hours = timeinfo.tm_hour;
      minutes = timeinfo.tm_min;
      seconds = timeinfo.tm_sec;
    } else {      // Fallback local clock increment when offline
      seconds++;
      if (seconds >= 60) {
        seconds = 0;
        minutes++;
        if (minutes >= 60) {
          minutes = 0;
          hours = (hours + 1) % 24;
        }
      }
    }

    // Check all alarms
    for (int i = 0; i < NUM_ALARMS; i++) {
      if (alarmEnabled[i] && hours == alarmHours[i] && minutes == alarmMinutes[i] && seconds == 0) {
        alarmRinging = true;
      }
    }

    lastTimeUpdate = currentMillis;
  }

  // Periodic Weather Update (Every 30 Minutes)
  if (currentMillis - lastWeatherUpdate > 1800000) {
    fetchWeather();
    lastWeatherUpdate = currentMillis;
  }

  // Check Timer Completion
  if (timerActive && !timerBeeping) {
    if (currentMillis >= timerEndTime) {
      timerBeeping = true;
    }
  }

  if (alarmRinging || timerBeeping) {
    if ((currentMillis / 250) % 2 == 0) {
      tone(BUZZER_PIN, 1000);
    } else {
      noTone(BUZZER_PIN);
    }
  } else {
    noTone(BUZZER_PIN);
    digitalWrite(BUZZER_PIN, LOW);
  }

  // Display Multiplexing
  if (currentMode == MODE_CLOCK) {
    int h = hours;
    int m = minutes;
    bool blinkDot = (seconds % 2 == 0);
    setFramePatterns(
      makeDigitByte(h / 10, false),
      makeDigitByte(h % 10, blinkDot),
      makeDigitByte(m / 10, false),
      makeDigitByte(m % 10, false)
    );
  } else if (currentMode == MODE_TEMP) {
    int t = currentTemp;
    setFramePatterns(
      makeDigitByte(t / 10, false),
      makeDigitByte(t % 10, false),
      charDegree,
      charC
    );
  } else if (currentMode == MODE_TIMER) {
    long remainingSec = ((long)timerEndTime - (long)currentMillis) / 1000;
    if (remainingSec < 0) remainingSec = 0;
    int tMin = remainingSec / 60;
    int tSec = remainingSec % 60;
    setFramePatterns(
      makeDigitByte(tMin / 10, false),
      makeDigitByte(tMin % 10, true),
      makeDigitByte(tSec / 10, false),
      makeDigitByte(tSec % 10, false)
    );
  }
}