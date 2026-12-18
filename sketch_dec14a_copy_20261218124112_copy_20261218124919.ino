#include <Arduino.h>
#include <WiFi.h>
#include <WiFiMulti.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <string.h>

// ==================================================
// 1. WIFI CONFIGURATION
// ==================================================

WiFiMulti wifiMulti;

const char* WIFI_HOME_SSID = "TP-Link_A222";
const char* WIFI_HOME_PASS = "11111111890";

const char* WIFI_SCHOOL_SSID = "HUST-Student";
const char* WIFI_SCHOOL_PASS = "12345678";

// ==================================================
// 2. EMQX CONFIGURATION
// ==================================================

const char* MQTT_HOST =
  "k0b52afc.aka.us-east-1.emqxsl.com";

const int MQTT_PORT = 8883;

const char* MQTT_USER = "smartdevice_web";
const char* MQTT_PASS = "Leloc@2712";

const char* TOPIC_SET =
  "smartdevice/airpurifier/set";

const char* TOPIC_STATE =
  "smartdevice/airpurifier/state";

// ==================================================
// 3. CA CERTIFICATE
// ==================================================

// Dan noi dung PEM that vao day.
// Phai co BEGIN CERTIFICATE va END CERTIFICATE.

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

bool caReady = false;

// ==================================================
// 4. MQTT OBJECTS
// ==================================================

WiFiClientSecure espClient;
PubSubClient mqttClient(espClient);

// ==================================================
// 5. HARDWARE CONFIGURATION
// ==================================================

const int MQ_PIN = 34;
const int SERVO_PIN = 33;
const int RELAY_PIN = 26;
const int BUZZER_PIN = 25;

// ==================================================
// 6. SENSOR PARAMETERS
// ==================================================

const int ON_MV = 150;
const int OFF_MV = 105;

const unsigned long WARM_MS = 20000;
const unsigned long ON_MS = 2000;
const unsigned long OFF_MS = 3000;
const unsigned long SAMPLE_MS = 200;

// ==================================================
// 7. SYSTEM VARIABLES
// ==================================================

bool ventilation = false;
bool automaticMode = true;
bool warmed = false;
bool waiting = false;

unsigned long startAt;
unsigned long lastSample;
unsigned long since;
unsigned long lastReport;

unsigned long lastWifiCheck = 0;
unsigned long lastMqttAttempt = 0;
unsigned long lastStatePublish = 0;

const unsigned long WIFI_CHECK_MS = 1000;
const unsigned long MQTT_RETRY_MS = 5000;
const unsigned long STATE_REPORT_MS = 1000;

// ==================================================
// 8. CHECK CA CERTIFICATE
// ==================================================

bool checkCA() {

  bool hasBegin =
    strstr(root_ca, "-----BEGIN CERTIFICATE-----") != nullptr;

  bool hasEnd =
    strstr(root_ca, "-----END CERTIFICATE-----") != nullptr;

  bool isPlaceholder =
    strstr(root_ca, "DAN_NOI_DUNG_CA_CERTIFICATE") != nullptr;

  return hasBegin && hasEnd && !isPlaceholder;
}

// ==================================================
// 9. PUBLISH DEVICE STATE
// ==================================================

void publishState() {

  if (!mqttClient.connected()) {
    return;
  }

  const char* state = ventilation ? "ON" : "OFF";

  bool success = mqttClient.publish(
    TOPIC_STATE,
    state,
    true
  );

  if (success) {

    Serial.print("MQTT da gui trang thai: ");
    Serial.println(state);

    lastStatePublish = millis();

  }
  else {

    Serial.println("MQTT gui trang thai that bai");

  }
}

// ==================================================
// 10. DEVICE CONTROL
// ==================================================

void setVentilation(bool on) {

  bool changed = (ventilation != on);

  ventilation = on;
  waiting = false;

  // Relay
  digitalWrite(RELAY_PIN, on ? HIGH : LOW);

  // Buzzer
  digitalWrite(BUZZER_PIN, on ? HIGH : LOW);

  // Servo: Core 4.0.0
  const int angle = on ? 80 : 10;

  const unsigned long pulse =
    544UL + (1856UL * angle + 90UL) / 180UL;

  const unsigned long duty =
    (pulse * 16384UL + 10000UL) / 20000UL;

  ledcWrite(SERVO_PIN, duty);

  Serial.println(
    on ? "THIET BI BAT" : "THIET BI TAT"
  );

  if (changed) {
    publishState();
  }
}

// ==================================================
// 11. MQTT CALLBACK
// ==================================================

void mqttCallback(
  char* topic,
  byte* payload,
  unsigned int length
) {

  String received = "";

  for (unsigned int i = 0; i < length; i++) {
    received += (char)payload[i];
  }

  received.trim();

  Serial.print("MQTT Topic: ");
  Serial.println(topic);

  Serial.print("MQTT Payload: ");
  Serial.println(received);

  if (strcmp(topic, TOPIC_SET) == 0) {

    if (received == "ON") {

      automaticMode = false;
      setVentilation(true);
      publishState();

    }
    else if (received == "OFF") {

      automaticMode = false;
      setVentilation(false);
      publishState();

    }
    else {

      Serial.println("Lenh MQTT khong hop le");

    }
  }
}

// ==================================================
// 12. WIFI SETUP
// ==================================================

void setupWiFi() {

  WiFi.mode(WIFI_STA);

  wifiMulti.addAP(
    WIFI_HOME_SSID,
    WIFI_HOME_PASS
  );

  wifiMulti.addAP(
    WIFI_SCHOOL_SSID,
    WIFI_SCHOOL_PASS
  );

  Serial.println("Da khai bao cac mang Wi-Fi");
}

// ==================================================
// 13. MQTT CONNECTION
// ==================================================

void reconnectMQTT() {

  if (WiFi.status() != WL_CONNECTED) {
    return;
  }

  if (!caReady) {
    return;
  }

  if (mqttClient.connected()) {
    return;
  }

  unsigned long now = millis();

  if (now - lastMqttAttempt < MQTT_RETRY_MS) {
    return;
  }

  lastMqttAttempt = now;

  Serial.println("Dang ket noi EMQX...");

  String clientId =
    "ESP32-AirPurifier-" + WiFi.macAddress();

  clientId.replace(":", "");

  if (mqttClient.connect(
        clientId.c_str(),
        MQTT_USER,
        MQTT_PASS
      )) {

    Serial.println("DA KET NOI EMQX!");

    if (mqttClient.subscribe(TOPIC_SET)) {

      Serial.println("DA DANG KY TOPIC SET");

    }

    publishState();

  }
  else {

    Serial.print("MQTT loi: ");
    Serial.println(mqttClient.state());

  }
}

// ==================================================
// 14. SETUP
// ==================================================

void setup() {

  Serial.begin(115200);

  // Hardware
  pinMode(MQ_PIN, INPUT);
  pinMode(RELAY_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  // Servo API: ESP32 Core 4.0.0
  if (!ledcAttach(SERVO_PIN, 50, 14)) {

    Serial.println("LOI KHOI TAO SERVO!");

  }

  setVentilation(false);

  // Sensor timing
  startAt = millis();
  lastSample = startAt - SAMPLE_MS;
  lastReport = startAt - 1000UL;

  // Wi-Fi
  setupWiFi();

  // CA Certificate
  caReady = checkCA();

  if (caReady) {

    espClient.setCACert(root_ca);
    Serial.println("CA CERTIFICATE DA KHAI BAO");

  }
  else {

    Serial.println("CHUA CO CA CERTIFICATE PEM HOP LE");

  }

  // MQTT
  mqttClient.setServer(MQTT_HOST, MQTT_PORT);
  mqttClient.setCallback(mqttCallback);
  mqttClient.setBufferSize(256);
  mqttClient.setKeepAlive(30);
  mqttClient.setSocketTimeout(5);

  Serial.println("ESP32 EMQX SYSTEM STARTED");
  Serial.println("Gui 1 = BAT");
  Serial.println("Gui 0 = TAT");
  Serial.println("Gui A = TU DONG");
}

// ==================================================
// 15. MAIN LOOP
// ==================================================

void loop() {

  unsigned long now = millis();

  // 1. WIFI
  if (now - lastWifiCheck >= WIFI_CHECK_MS) {

    lastWifiCheck = now;

    wifiMulti.run();

    if (WiFi.status() == WL_CONNECTED) {

      reconnectMQTT();

    }

  }

  // 2. MQTT
  if (mqttClient.connected()) {

    mqttClient.loop();

  }

  // 3. SERIAL CONTROL
  while (Serial.available() > 0) {

    int c = Serial.read();

    if (c == '1') {

      automaticMode = false;
      setVentilation(true);

    }
    else if (c == '0') {

      automaticMode = false;
      setVentilation(false);

    }
    else if (c == 'a' || c == 'A') {

      automaticMode = true;
      waiting = false;

      Serial.println("CHUYEN SANG CHE DO TU DONG");

    }

  }

  // 4. PUBLISH STATE PERIODICALLY
  if (mqttClient.connected() &&
      now - lastStatePublish >= STATE_REPORT_MS) {

    publishState();

  }

  // 5. SENSOR SAMPLING
  if (now - lastSample < SAMPLE_MS) {

    delay(10);
    return;

  }

  lastSample = now;

  if (now - startAt >= WARM_MS) {

    warmed = true;

  }

  unsigned long sum = 0;

  for (int i = 0; i < 8; i++) {

    sum += analogReadMilliVolts(MQ_PIN);

  }

  int mv = (sum + 4) / 8;

  // 6. AUTOMATIC CONTROL
  bool change = ventilation
    ? mv <= OFF_MV
    : mv >= ON_MV;

  if (!automaticMode || !warmed || !change) {

    waiting = false;

  }
  else if (!waiting) {

    since = now;
    waiting = true;

  }
  else if (now - since >=
           (ventilation ? OFF_MS : ON_MS)) {

    setVentilation(!ventilation);

  }

  // 7. SERIAL REPORT
  if (now - lastReport >= 1000UL) {

    lastReport = now;

    if (!automaticMode) {

      Serial.print("THU TAY");

    }
    else if (!warmed) {

      Serial.print("LAM NONG ");

      Serial.print(
        (WARM_MS - (now - startAt) + 999UL) / 1000UL
      );

      Serial.print(" s");

    }
    else {

      Serial.print("AUTO");

    }

    Serial.print(" | D34 = ");
    Serial.print(mv);
    Serial.print(" mV | ");

    Serial.println(
      ventilation
        ? "Quat + coi BAT | 80 do"
        : "Quat + coi TAT | 10 do"
    );

  }
}