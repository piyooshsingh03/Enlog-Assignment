#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <PubSubClient.h>
#include <time.h>
#include "60ghzfalldetection.h"
// Led for connection verification via server
#define LED_PIN 2   

//Radar object
FallDetection_60GHz radar = FallDetection_60GHz(&Serial1);
bool radarConnected = false;
//Server setup 
WebServer server(80);
Preferences prefs;
WiFiClient espClient;
PubSubClient mqttClient(espClient);

// Your MQTT broker (you can use test.mosquitto.org or HiveMQ)
const char* mqtt_server = "broker.hivemq.com";
const int mqtt_port = 1883;
const char* mqtt_topic = "esp32/occupancy";

//Wifi Name and password
String ssid = "";
String password = "";
unsigned long realtime=0;
unsigned long oldtime=0;
int saveIndex = 0;  // track number of saved timestamps

  time_t now;

bool occupancy = false;  // example variable for occupancy state
// ---------- HTML Page ----------
const char* htmlPage = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta charset="UTF-8">
  <title>ESP32 WiFi Config + LED Control</title>
  <style>
    body { font-family: Arial; background:#f3f3f3; text-align:center; margin-top:60px; }
    form, div { background:white; display:inline-block; padding:25px; border-radius:10px; box-shadow:0 0 10px #999; }
    input[type=text], input[type=password] { width:200px; padding:8px; margin:5px; border-radius:5px; border:1px solid #ccc; }
    input[type=submit], button { padding:8px 20px; border:none; border-radius:5px; background:#4CAF50; color:white; font-weight:bold; cursor:pointer; margin:5px; }
  </style>
</head>
<body>
  <h2>WiFi Config + LED Control</h2>
  <form action="/save" method="POST">
    <label>SSID:</label><br>
    <input type="text" name="ssid" placeholder="WiFi SSID"><br><br>
    <label>Password:</label><br>
    <input type="password" name="password" placeholder="WiFi Password"><br><br>
    <input type="submit" value="Save & Connect">
  </form>
  <br><br>
  <div>
    <h3>LED Control</h3>
    <button onclick="fetch('/led/on')">Turn ON</button>
    <button onclick="fetch('/led/off')">Turn OFF</button>
    <button onclick="fetch('/led/blink')">Blink</button>
  </div>
</body>
</html>
)rawliteral";

// ---------- Save/Load WiFi ----------
void saveCredentials(const String& newSsid, const String& newPassword) {
  prefs.begin("wifi", false);
  prefs.putString("ssid", newSsid);
  prefs.putString("password", newPassword);
  prefs.end();
}

bool loadCredentials() {                //Load wifi input data 
  prefs.begin("wifi", true);
  ssid = prefs.getString("ssid", "");
  password = prefs.getString("password", "");
  prefs.end();
  return (ssid != "" && password != "");
}

// ---------- Handlers for web page----------
void handleRoot() {
  server.send(200, "text/html", htmlPage);
}

void handleSave() {
  if (server.hasArg("ssid") && server.hasArg("password")) {
    String newSsid = server.arg("ssid");
    String newPass = server.arg("password");
    saveCredentials(newSsid, newPass);
    server.send(200, "text/html", "<h3>Saved! Rebooting...</h3>");
    delay(2000);
    ESP.restart();
  } else {
    server.send(400, "text/plain", "Missing SSID or password");
  }
}

void handleLedOn() {
  digitalWrite(LED_PIN, HIGH);
  server.send(200, "text/plain", "LED ON");
}

void handleLedOff() {
  digitalWrite(LED_PIN, LOW);
  server.send(200, "text/plain", "LED OFF");
}

void handleLedBlink() {
  for (int i = 0; i < 3; i++) {
    digitalWrite(LED_PIN, HIGH);
    delay(300);
    digitalWrite(LED_PIN, LOW);
    delay(300);
  }
  server.send(200, "text/plain", "LED Blinked");
}


// ---------- MQTT ----------
void reconnectMQTT() {
  while (!mqttClient.connected()) {
    Serial.print("Connecting to MQTT...");
    if (mqttClient.connect("ESP32Client")) {
      Serial.println("connected!");
    } else {
      Serial.print("failed, rc=");
      Serial.print(mqttClient.state());
      Serial.println(" retrying in 5s");
      delay(5000);
    }
  }
}
//saved radar data with time stamp
void saveRadarDataWithTime(const String& data, time_t timestamp) {
  prefs.begin("radar_data", false);
  int index = prefs.getInt("index", 0);

  String key = "r" + String(index);
  String value = String(timestamp) + "," + data;

  prefs.putString(key.c_str(), value);
  prefs.putInt("index", index + 1);
  prefs.end();

  Serial.printf("Saved radar data %d → %s\n", index, value.c_str());
}

// ---------- Setup ----------
void setup() {
  Serial.begin(115200);
  Serial1.begin(115200, SERIAL_8N1, 17, 18);  // RX=17, TX=18 (adjust if needed)
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  Serial.println("\n--- ESP32 WiFi Config Portal ---");

   // Initialize time (using NTP)
  configTime(19800, 0, "pool.ntp.org"); // 19800 = UTC+5:30 for IST          create unix time
  delay(2000);
  if (loadCredentials()) {
    Serial.printf("Connecting to saved WiFi: %s\n", ssid.c_str());
    WiFi.begin(ssid.c_str(), password.c_str());
    if (WiFi.waitForConnectResult() == WL_CONNECTED) {
      Serial.println("Connected to WiFi!");
      Serial.print("IP Address: ");
      Serial.println(WiFi.localIP());
    } else {
      Serial.println(" Failed to connect. Starting AP mode...");
      WiFi.mode(WIFI_AP);
      WiFi.softAP("ESP_Config_AP", "12345678");
      Serial.print("AP IP: ");
      Serial.println(WiFi.softAPIP());
    }
  } else {
    Serial.println("No saved WiFi credentials. Starting AP mode...");
    WiFi.mode(WIFI_AP);
    WiFi.softAP("ESP_Config_AP", "12345678");
    Serial.print("AP IP: ");
    Serial.println(WiFi.softAPIP());
  }

  // Routes
  server.on("/", handleRoot);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/led/on", handleLedOn);
  server.on("/led/off", handleLedOff);
  server.on("/led/blink", handleLedBlink);

  server.begin();
  // Get UNIX time
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo)) {
    Serial.println("❌ Failed to obtain time");
    return;
  }
  
  unsigned long startTime = millis();
  while (millis() - startTime < 3000) {  // wait 3 seconds for data
    if (Serial1.available()) {
      radarConnected = true;
      break;
    }
  }

  if (radarConnected) {
    Serial.println("Radar connected and sending data!");
  } else {
    Serial.println("No radar data detected. Check wiring and power.");
  }
    prefs.begin("timestamps", false);
  saveIndex = prefs.getInt("index", 0);
  Serial.println("Time synchronized successfully!");
  Serial.println("Web server started!");
   mqttClient.setServer(mqtt_server, mqtt_port);    //MQTT server setup
  reconnectMQTT();
  oldtime=millis();
}

// ---------- Loop ----------
void loop() {
  server.handleClient();
  time(&now);  // Get current time as UNIX timestamp
  mqttClient.loop();
  radar.recvRadarBytes();           //Receive radar data and start processing
radar.showData();                 //Serial port prints a set of received data frames
if(millis()-oldtime>30000)   
{

  Serial.print("Current UNIX Time: ");
  Serial.println(now);
  // Convert to readable date/time
  struct tm *timeinfo = localtime(&now);
  //Convert time in indian time zone
  Serial.printf("Local Time: %02d-%02d-%04d %02d:%02d:%02d\n",timeinfo->tm_mday,timeinfo->tm_mon + 1,timeinfo->tm_year + 1900,timeinfo->tm_hour,timeinfo->tm_min,timeinfo->tm_sec);

if (!mqttClient.connected()) reconnectMQTT();
    
if (radar.sensor_report != 0x00) {
  String data = "";

  switch (radar.sensor_report) {
    case NOFALL:      data = "No Fall"; break;
    case FALL:        data = "Fall Detected"; break;
    case NORESIDENT:  data = "No Resident"; break;
    case RESIDENCY:   data = "Resident Detected"; break;
    default:          data = "Unknown"; break;
  }
  saveRadarDataWithTime(data, now);   // Save in NVS
}
 oldtime=millis();
 String payload = "{";
 payload += "\"unix_time\":" + String(now) + ",";
 payload += "\"occupancy\":" + String(occupancy ? "true" : "false");
 payload += "}";

Serial.println("Publishing to MQTT:");
Serial.println(payload);
mqttClient.publish(mqtt_topic, payload.c_str());

}
}
