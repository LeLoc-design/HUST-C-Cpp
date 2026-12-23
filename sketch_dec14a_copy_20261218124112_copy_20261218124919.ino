#include <Arduino.h>
#include <WiFi.h>
#include <WiFiMulti.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <string.h>

// =================================================
// 1. HARDWARE CONFIGURATION
// =================================================

const int MQ_PIN = 34;
const int SERVO_PIN = 33;
const int RELAY_PIN = 26;
const int BUZZER_PIN = 25;

// =================================================
// 2. WIFI CONFIGURATION
// =================================================

WiFiMulti wifiMulti;

// Thay bằng thông tin Wi-Fi của bạn
const char* WIFI_HOME_SSID = "TP-Link_A222";
const char* WIFI_HOME_PASS = "11111111890";

const char* WIFI_SCHOOL_SSID = "HUST-Student";
const char* WIFI_SCHOOL_PASS = "12345678";

// =================================================
// 3. EMQX MQTT CONFIGURATION
// =================================================

const char* MQTT_HOST =
  "k0b52afc.aka.us-east-1.emqxsl.com";

const int MQTT_PORT = 8883;

// Dùng tài khoản ESP32 đã tạo trên EMQX
const char* MQTT_USERNAME = "smartdevice_web";
const char* MQTT_PASSWORD = "Leloc@2712";

const char* TOPIC_SET =
  "smartdevice/airpurifier/set";

const char* TOPIC_STATE =
  "smartdevice/airpurifier/state";

// =================================================
// 4. CA CERTIFICATE
// =================================================

// Dán TOÀN BỘ chứng chỉ CA PEM thật vào đây.
// Không dán URL. Không giữ dòng PASTE_CA_CERTIFICATE.

const char* root_ca = R"EOF(
-----BEGIN CERTIFICATE-----
MIIDjjCCAnagAwIBAgIQAzrx5qcRqaC7KGSxHQn65TANBgkqhkiG9w0BAQsFADBh
MQswCQYDVQQGEwJVUzEVMBMGA1UEChMMRGlnaUNlcnQgSW5jMRkwFwYDVQQLExB3
d3cuZGlnaWNlcnQuY29tMSAwHgYDVQQDExdEaWdpQ2VydCBHbG9iYWwgUm9vdCBH
MjAeFw0xMzA4MDExMjAwMDBaFw0zODAxMTUxMjAwMDBaMGExCzAJBgNVBAYTAlVT
MRUwEwYDVQQKEwxEaWdpQ2VydCBJbmMxGTAXBgNVBAsTEHd3dy5kaWdpY2VydC5j
b20xIDAeBgNVBAMTF0RpZ2lDZXJ0IEdsb2JhbCBSb290IEcyMIIBIjANBgkqhkiG
9w0BAQEFAAOCAQ8AMIIBCgKCAQEAuzfNNNx7a8myaJCtSnX/RrohCgiN9RlUyfuI
2/Ou8jqJkTx65qsGGmvPrC3oXgkkRLpimn7Wo6h+4FR1IAWsULecYxpsMNzaHxmx
1x7e/dfgy5SDN67sH0NO3Xss0r0upS/kqbitOtSZpLYl6ZtrAGCSYP9PIUkY92eQ
q2EGnI/yuum06ZIya7XzV+hdG82MHauVBJVJ8zUtluNJbd134/tJS7SsVQepj5Wz
tCO7TG1F8PapspUwtP1MVYwnSlcUfIKdzXOS0xZKBgyMUNGPHgm+F6HmIcr9g+UQ
vIOlCsRnKPZzFBQ9RnbDhxSJITRNrw9FDKZJobq7nMWxM4MphQIDAQABo0IwQDAP
BgNVHRMBAf8EBTADAQH/MA4GA1UdDwEB/wQEAwIBhjAdBgNVHQ4EFgQUTiJUIBiV
5uNu5g/6+rkS7QYXjzkwDQYJKoZIhvcNAQELBQADggEBAGBnKJRvDkhj6zHd6mcY
1Yl9PMWLSn/pvtsrF9+wX3N3KjITOYFnQoQj8kVnNeyIv/iPsGEMNKSuIEyExtv4
NeF22d+mQrvHRAiGfzZ0JFrabA0UWTW98kndth/Jsw1HKj2ZL7tcu7XUIOGZX1NG
Fdtom/DzMNU+MeKNhJ7jitralj41E6Vf8PlwUHBHQRFXGU7Aj64GxJUTFy8bJZ91
8rGOmaFvE7FBcf6IKshPECBV1/MUReXgRPTqh5Uykw7+U0b6LJ3/iyK5S9kJRaTe
pLiaWN0bfVKfjllDiIGknibVb63dDcY3fe0Dkhvld1927jyNxF1WW6LZZm6zNTfl
MrY=
-----END CERTIFICATE-----
)EOF";

// =================================================
// 5. MQTT CLIENT
// =================================================

WiFiClientSecure espClient;
PubSubClient mqttClient(espClient);

unsigned long lastWifiAttempt = 0;
unsigned long lastMqttAttempt = 0;

const unsigned long WIFI_INTERVAL = 2000;
const unsigned long MQTT_INTERVAL = 5000;

// =================================================
// 6. SENSOR AND DEVICE SETTINGS
// =================================================

const int ON_MV = 150;
const int OFF_MV = 105;

const unsigned long WARM_MS = 20000;
const unsigned long ON_MS = 2000;
const unsigned long OFF_MS = 3000;
const unsigned long SAMPLE_MS = 200;

const unsigned long BUZZER_ON_MS = 500;
const unsigned long BUZZER_PERIOD_MS = 20000;

bool ventilation = false;
bool automaticMode = true;
bool warmed = false;
bool waiting = false;
bool buzzerOn = false;

unsigned long startAt = 0;
unsigned long lastSample = 0;
unsigned long since = 0;
unsigned long lastReport = 0;
unsigned long buzzerCycleStart = 0;

// =================================================
// 7. SERVO CONTROL - ESP32 CORE 4.0.0
// =================================================

void setServo(bool on) {
  // Giữ xung servo theo bản code mới của bạn
  const unsigned long pulse = on ? 1700UL : 1300UL;

  const uint32_t duty =
    (pulse * 16384UL + 10000UL) / 20000UL;

  ledcWrite(SERVO_PIN, duty);
}

// =================================================
// 8. MQTT STATE PUBLISH
// =================================================

void publishState() {
  if (!mqttClient.connected()) {
    return;
  }

  const char* state = ventilation ? "ON" : "OFF";

  bool ok = mqttClient.publish(
    TOPIC_STATE,
    state,
    true
  );

  if (ok) {
    Serial.print("MQTT STATE: ");
    Serial.println(state);
  } else {
    Serial.println("MQTT: Publish state failed");
  }
}

// =================================================
// 9. BUZZER CONTROL
// =================================================

void setBuzzer(bool on) {
  buzzerOn = on;
  digitalWrite(BUZZER_PIN, on ? HIGH : LOW);
}

void updateBuzzer(unsigned long now) {
  if (!ventilation) {
    return;
  }

  unsigned long elapsed = now - buzzerCycleStart;

  if (elapsed >= BUZZER_PERIOD_MS) {
    elapsed %= BUZZER_PERIOD_MS;
    buzzerCycleStart = now - elapsed;
  }

  const bool shouldBeOn =
    elapsed < BUZZER_ON_MS;

  if (shouldBeOn != buzzerOn) {
    setBuzzer(shouldBeOn);
  }
}

// =================================================
// 10. DEVICE CONTROL
// =================================================

void setVentilation(bool on) {
  const bool changed = ventilation != on;

  if (on && !ventilation) {
    buzzerCycleStart = millis();
    setBuzzer(true);
  } else if (!on) {
    setBuzzer(false);
  }

  ventilation = on;
  waiting = false;

  digitalWrite(RELAY_PIN, on ? HIGH : LOW);

  setServo(on);

  Serial.print("DEVICE: ");
  Serial.println(on ? "ON" : "OFF");

  if (changed) {
    publishState();
  }
}

// =================================================
// 11. MQTT MESSAGE CALLBACK
// =================================================

void mqttCallback(
  char* topic,
  byte* payload,
  unsigned int length
) {
  String message;

  for (unsigned int i = 0; i < length; i++) {
    message += (char)payload[i];
  }

  message.trim();

  Serial.print("MQTT TOPIC: ");
  Serial.println(topic);

  Serial.print("MQTT COMMAND: ");
  Serial.println(message);

  if (strcmp(topic, TOPIC_SET) != 0) {
    return;
  }

  if (message == "ON") {
    automaticMode = false;
    setVentilation(true);
  } else if (message == "OFF") {
    automaticMode = false;
    setVentilation(false);
  } else {
    Serial.println("MQTT: Unknown command");
  }
}

// =================================================
// 12. WIFI CONNECTION
// =================================================

void setupWiFi() {
  wifiMulti.addAP(
    WIFI_HOME_SSID,
    WIFI_HOME_PASS
  );

  wifiMulti.addAP(
    WIFI_SCHOOL_SSID,
    WIFI_SCHOOL_PASS
  );

  Serial.println("WIFI: Connecting...");
}

void updateWiFi() {
  if (WiFi.status() == WL_CONNECTED) {
    return;
  }

  unsigned long now = millis();

  if (now - lastWifiAttempt < WIFI_INTERVAL) {
    return;
  }

  lastWifiAttempt = now;

  Serial.println("WIFI: Trying available networks...");

  if (wifiMulti.run() == WL_CONNECTED) {
    Serial.println("WIFI: CONNECTED");

    Serial.print("WIFI IP: ");
    Serial.println(WiFi.localIP());

    Serial.print("WIFI SSID: ");
    Serial.println(WiFi.SSID());
  }
}

// =================================================
// 13. MQTT CONNECTION
// =================================================

void setupMQTT() {
  espClient.setCACert(root_ca);

  mqttClient.setServer(
    MQTT_HOST,
    MQTT_PORT
  );

  mqttClient.setCallback(mqttCallback);
  mqttClient.setKeepAlive(30);
  mqttClient.setSocketTimeout(5);
  mqttClient.setBufferSize(256);
}

void updateMQTT() {
  if (WiFi.status() != WL_CONNECTED) {
    return;
  }

  if (mqttClient.connected()) {
    return;
  }

  unsigned long now = millis();

  if (now - lastMqttAttempt < MQTT_INTERVAL) {
    return;
  }

  lastMqttAttempt = now;

  Serial.println("MQTT: Connecting to EMQX...");

  String clientId =
    "ESP32_AIR_PURIFIER_" +
    String((uint32_t)(ESP.getEfuseMac()), HEX);

  if (mqttClient.connect(
    clientId.c_str(),
    MQTT_USERNAME,
    MQTT_PASSWORD
  )) {
    Serial.println("MQTT: CONNECTED TO EMQX");

    if (mqttClient.subscribe(TOPIC_SET, 0)) {
      Serial.println("MQTT: SUBSCRIBED SET TOPIC");
    } else {
      Serial.println("MQTT: SUBSCRIBE FAILED");
    }

    // Gửi trạng thái hiện tại khi kết nối lại
    publishState();

  } else {
    Serial.print("MQTT: CONNECTION FAILED, STATE = ");
    Serial.println(mqttClient.state());
  }
}

// =================================================
// 14. SETUP
// =================================================

void setup() {
  Serial.begin(115200);

  pinMode(MQ_PIN, INPUT);
  pinMode(RELAY_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  digitalWrite(RELAY_PIN, LOW);
  setBuzzer(false);

  // ESP32 Arduino Core 4.0.0 LEDC API
  if (!ledcAttach(SERVO_PIN, 50, 14)) {
    Serial.println("SERVO: LEDC ATTACH FAILED");
  }

  setServo(false);

  startAt = millis();
  lastSample = startAt - SAMPLE_MS;
  lastReport = startAt - 1000UL;

  setupWiFi();
  setupMQTT();

  Serial.println("--------------------------------");
  Serial.println("SMART DEVICE - ESP32 MQTT");
  Serial.println("--------------------------------");

  Serial.println(
    "D34: ON >= 150mV / 2s, OFF <= 105mV / 3s"
  );

  Serial.println(
    "Buzzer: 0.5s ON / 19.5s OFF"
  );

  Serial.println(
    "Serial: 1=ON, 0=OFF, A=AUTO"
  );

  Serial.println("--------------------------------");
}

// =================================================
// 15. MAIN LOOP
// =================================================

void loop() {

  // MQTT phải được xử lý liên tục
  if (mqttClient.connected()) {
    mqttClient.loop();
  }

  // Cập nhật Wi-Fi và MQTT
  updateWiFi();
  updateMQTT();

  // Điều khiển thử qua Serial
  while (Serial.available() > 0) {
    int c = Serial.read();

    if (c == '1') {
      automaticMode = false;
      setVentilation(true);
    } else if (c == '0') {
      automaticMode = false;
      setVentilation(false);
    } else if (c == 'a' || c == 'A') {
      automaticMode = true;
      waiting = false;

      Serial.println("MODE: AUTOMATIC");
    }
  }

  unsigned long now = millis();

  updateBuzzer(now);

  if (now - lastSample < SAMPLE_MS) {
    delay(10);
    return;
  }

  lastSample = now;

  if (now - startAt >= WARM_MS) {
    warmed = true;
  }

  // Read MQ135
  unsigned long sum = 0;

  for (int i = 0; i < 8; i++) {
    sum += analogReadMilliVolts(MQ_PIN);
  }

  int mv = (sum + 4) / 8;

  // Automatic control
  bool change =
    ventilation ? mv <= OFF_MV : mv >= ON_MV;

  if (!automaticMode || !warmed || !change) {
    waiting = false;

  } else if (!waiting) {
    since = now;
    waiting = true;

  } else if (
    now - since >=
    (ventilation ? OFF_MS : ON_MS)
  ) {
    setVentilation(!ventilation);
  }

  // Serial reporting
  if (now - lastReport >= 1000UL) {
    lastReport = now;

    if (!automaticMode) {
      Serial.print("MANUAL");
    } else if (!warmed) {
      Serial.print("WARMING ");

      Serial.print(
        (WARM_MS - (now - startAt) + 999UL) / 1000UL
      );

      Serial.print(" s");
    } else {
      Serial.print("AUTO");
    }

    Serial.print(" | D34 = ");
    Serial.print(mv);
    Serial.print(" mV");

    Serial.print(" | FAN ");
    Serial.print(ventilation ? "ON" : "OFF");

    Serial.print(" | BUZZER ");
    Serial.println(buzzerOn ? "ON" : "OFF");
  }
}