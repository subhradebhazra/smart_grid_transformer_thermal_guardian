#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DHT.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <WiFi.h>
#include <PubSubClient.h> // Added: Required for MQTT

// Assigning the PINS
#define DHT_PIN 4
#define DS18B20_PIN 15
#define RELAY_PIN 23
#define POT_PIN 34       // Potentiometer 1: Controls the Load (Orange Wire)
#define PF_PIN 35        // Potentiometer 2: Controls the Power Factor (Green Wire)

// DHT sensor to control temperature and humidity manually
#define DHTTYPE DHT22
DHT dht(DHT_PIN, DHTTYPE);

// DS18B20
OneWire oneWire(DS18B20_PIN);
DallasTemperature ds18b20(&oneWire);

// LCD for observing real time values
LiquidCrystal_I2C lcd(0x27, 16, 2);

const char* ssid = "Wokwi-GUEST";
const char* password = "";
const char* mqtt_server = "broker.hivemq.com";
const char* topic = "wokwi/iot_sensor/temp_humid";

WiFiClient espClient;
PubSubClient client(espClient);

void setup() {
  Serial.begin(115200);
  
  // Relay to get the LOAD on transformer
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);  // Start OFF
  
  // starting the sensors
  dht.begin();
  ds18b20.begin();
  
  // LCD to see real time values
  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("System Ready!");
  delay(1000);

  // Wifi Config
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected");

  client.setServer(mqtt_server, 1883);
}

void reconnect() {
  while (!client.connected()) {
    Serial.print("Connecting to MQTT...");
    String clientId = "ESP32Client-" + String(random(0xffff), HEX);
    if (client.connect(clientId.c_str())) {
      Serial.println(" Connected!");
    } else {
      Serial.print(" Failed, rc=");
      Serial.print(client.state());
      delay(2000);
    }
  }
}

void loop() {
  // Reading DHT22
  float humidity = dht.readHumidity();
  float tempDHT = dht.readTemperature();
  
  // Reading DS18B20
  ds18b20.requestTemperatures();
  float tempDS = ds18b20.getTempCByIndex(0);
  
  // --- NEW: KVA LOAD MATH ---
  // Reading Potentiometer 1 (Simulating the Load)
  int potValue = analogRead(POT_PIN);
  // Map the 0-4095 raw value to a 0 to 200 kVA range
  float load_kVA = ((float)potValue / 4095.0) * 200.0;
  
  // Reading Potentiometer 2 (Simulating Power Factor)
  int pfRawValue = analogRead(PF_PIN);
  // Map the 0-4095 raw value to a Power Factor between 0.50 (Inefficient) and 1.00 (Perfect)
  float powerFactor = 0.50 + ((float)pfRawValue / 4095.0) * 0.50;
  
  // --- UPDATED LOGIC GATE ---
  // 1. Check if the transformer is in distress:
  // Heat > 50C, Load > 150 kVA (which is 75% of 200 kVA), OR Bad PF < 0.85
  bool isEmergency = (tempDHT > 50.0) || (tempDS > 50.0) || (load_kVA > 150.0) || (powerFactor < 0.85);
  
  // 2. Gate the response: Only turn ON if there is an emergency AND humidity is safe (< 75%)
  bool relayOn = isEmergency && (humidity < 75.0);
  
  digitalWrite(RELAY_PIN, relayOn ? HIGH : LOW);
  
  // Handle sensor read errors
  if (isnan(humidity) || isnan(tempDHT)) {
    humidity = 0;
    tempDHT = 0;
  }
  if (tempDS == -127.0) {
    tempDS = 0;
  }
  
  // Output as JSON to Serial
  String json = "{";
  json += "\"temp_dht\":" + String(tempDHT, 2) + ",";
  json += "\"temp_ds\":" + String(tempDS, 2) + ",";
  json += "\"humidity\":" + String(humidity, 2) + ",";
  json += "\"load_kva\":" + String(load_kVA, 1) + ",";
  json += "\"pf\":" + String(powerFactor, 2) + ",";
  json += "\"relay\":" + String(relayOn ? 1 : 0);
  json += "}";
  
  Serial.println(json);
  
  // Update 16x2 LCD
  lcd.clear();
  
  // Top Row: Shows Temperature and Power Factor
  lcd.setCursor(0, 0);
  lcd.print("T:" + String(tempDHT, 1) + "C PF:" + String(powerFactor, 2)); 
  
  // Bottom Row: Shows Relay Status and Load in kVA (abbreviated 'Pump' to 'P' to fit the screen)
  lcd.setCursor(0, 1);
  lcd.print("P:" + String(relayOn ? "ON " : "OFF") + " L:" + String((int)load_kVA) + "kVA");

  // Wifi Client Transfer
  if (!client.connected()) {
    reconnect();
  }
  client.loop();

  // --- ADDED: Send payload over MQTT ---
  client.publish(topic, json.c_str());

  delay(500);  // Receive update every 1 second
}