#include "startup.h"
#include "body.h"
#include "eyes_closed.h"
#include "eyes_open.h"
#include "eyes_dizzy.h"
#include "leaves_drooping.h"
#include "leaves_upright.h"
#include "leaves_dry.h"
#include "effect_humid.h"
#include "effect_sleep.h"
#include "effect_thirsty.h"
#include "effect_wet.h"
#include "effect_cold.h"
#include "effect_hot.h"
#include "ui_heart_1.h"
#include "ui_hearts_2.h"
#include "ui_hearts_3.h"
#include "opening_cutscene.h"

// Display
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// OLED dimensions
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

// No reset pin (-1) for this OLED module
#define OLED_RESET -1

#define SCREEN_ADDRESS 0x3C

Adafruit_SSD1306 display(
  SCREEN_WIDTH,
  SCREEN_HEIGHT,
  &Wire,
  OLED_RESET);

// BITMAP COMPOSITING
#define BITMAP_SIZE 1024

// RAM buffer containing the combined character.
uint8_t compositeBitmap[BITMAP_SIZE];

// Clear the composite buffer.
void clearComposite() {
  memset(compositeBitmap, 0, BITMAP_SIZE);
}

// Add one animation layer to the composite buffer.
void addLayer(const uint8_t* bitmap) {
  if (bitmap == nullptr) return;

  for (uint16_t i = 0; i < BITMAP_SIZE; i++) {
    compositeBitmap[i] |= pgm_read_byte(&bitmap[i]);
  }
}

// Send the completed image to the OLED.
void renderComposite(bool invert) {
  display.clearDisplay();

  display.drawBitmap(
    0, 0,
    compositeBitmap,
    128, 64,
    SSD1306_WHITE);

  display.invertDisplay(invert);
  display.display();
}

// DHt11 temperature and humidity sensor
#include "DHT.h"
#define DHTPIN 4
#define DHTTYPE DHT11
DHT dht(DHTPIN, DHTTYPE);

#define MOISTURE_PIN 35

#define LDR_PIN 27

// SENSOR DATA

struct SensorData {
  float temperature;
  float humidity;

  int moistureRaw;
  int moisturePercentage;

  int lightState;
};

SensorData sensors;

bool sensorDataValid = false;

unsigned long lastSensorRead = 0;
unsigned long lastFrameUpdate = 0;

const unsigned long SENSOR_INTERVAL = 5000;
const unsigned long FRAME_INTERVAL = 300;
const unsigned long FRAME_COUNT = 8;

uint8_t currentFrame = 0;

int hp = 3;
bool tooHot = false, tooCold = false, tooDry = false, tooWet = false, tooHumid = false;

void readSensors() {
  sensors.temperature = dht.readTemperature();
  sensors.humidity = dht.readHumidity();

  sensors.moistureRaw = analogRead(MOISTURE_PIN);

  const int waterValue = 1100;
  const int airValue = 3300;

  sensors.moisturePercentage = map(
    sensors.moistureRaw,
    waterValue,
    airValue,
    100,
    0);

  sensors.moisturePercentage = constrain(
    sensors.moisturePercentage, 0, 100);

  sensors.lightState = digitalRead(LDR_PIN);

  sensorDataValid = !isnan(sensors.temperature)
                    && !isnan(sensors.humidity);

  // Serial monitoring
  Serial.println("\n--- TERRARIUM READINGS ---");

  hp = 3;
  tooHot = false, tooCold = false, tooDry = false, tooWet = false, tooHumid = false;

  Serial.print("Temperature: ");
  if (isnan(sensors.temperature))
    Serial.println("ERROR");
  else {
    Serial.print(sensors.temperature);
    Serial.println(" C");
  
    if (sensors.temperature > 32.0) {
      tooHot = true;
      hp--;
    }
    else if (sensors.temperature < 12) {
      tooCold = true;
      hp--;
    }
  }

  Serial.print("Humidity: ");
  if (isnan(sensors.humidity)) 
    Serial.println("ERROR");
  else {
    Serial.print(sensors.humidity);
    Serial.println(" %");

    if (sensors.humidity > 99.0) {
      tooHumid = true;
      hp--;
    }
  }

  Serial.print("Soil raw: ");
  Serial.println(sensors.moistureRaw);

  Serial.print("Soil moisture: ");
  Serial.print(sensors.moisturePercentage);
  Serial.println("%");

  if (sensors.moisturePercentage > 70) {
    tooWet = true;
    hp--;
  }
  
  if (!tooWet && (sensors.moisturePercentage < 20 || sensors.humidity < 30)) {
    tooDry = true;
    hp--;
  }

  Serial.print("Grow light: ");
  Serial.println(sensors.lightState == HIGH ? "OFF" : "ON");
}


// CHARACTER RENDERING
void drawCharacter(uint8_t frame) {
  clearComposite();

  // Add each layer in drawing order.
  addLayer(Body::getFrame(frame));

    // 1. Choose one Leaf state
  if (tooCold || tooDry) {
    addLayer(LeavesDry::getFrame(frame));
  } 
  else if (tooHot || tooHumid || tooWet || sensors.lightState == HIGH) {
    addLayer(LeavesDrooping::getFrame(frame));
  } 
  else {
    addLayer(LeavesUpright::getFrame(frame));
  }

  // Choose one Eye state
  bool isStressed = (tooHot || tooCold || tooHumid || tooDry || tooWet);

  if (sensors.lightState == HIGH) {
    addLayer(EyesClosed::getFrame(frame));
  } 
  else if (isStressed) {
    addLayer(EyesDizzy::getFrame(frame));
  } 
  else {
    addLayer(EyesOpen::getFrame(frame));
  }

  // add status effects 
  if (sensors.lightState == HIGH) {
    addLayer(Sleep::getFrame(frame));
  }
  if (tooHot) {
    addLayer(Hot::getFrame(frame));
  } else if (tooCold) {
    addLayer(Cold::getFrame(frame));
  }
  if (tooHumid) {
    addLayer(Humid::getFrame(frame));
  }
  if (tooWet) {
    addLayer(Wet::getFrame(frame));
  } else if (tooDry) {
    addLayer(Thirsty::getFrame(frame));
  }

  if (hp == 3) 
    addLayer(Hearts_3::getFrame(frame));
  else if (hp == 2)
    addLayer(Hearts_2::getFrame(frame));
  else
    addLayer(Heart_1::getFrame(frame));
  
  bool invert = true;
  if (sensors.lightState == HIGH) // dark mode if light is off
    invert = false;

  renderComposite(invert);
}

#include <WiFi.h>
#include <ThingSpeak.h>

WiFiClient client;

unsigned long channelID = 0;
const char* writeAPIKey = "";

const char* WIFI_SSID = "";
const char* WIFI_PASSWORD = "";

void uploadToThingSpeak() {

    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("WiFi unavailable. Skipping upload.");
        return;
    }

    ThingSpeak.setField(1, sensors.temperature);
    ThingSpeak.setField(2, sensors.humidity);
    ThingSpeak.setField(3, sensors.moisturePercentage);

    // 1 = grow light ON, 0 = grow light OFF
    ThingSpeak.setField(4, sensors.lightState == 0 ? 1 : 0);

    int response = ThingSpeak.writeFields(channelID, writeAPIKey);

    if (response == 200) {
        Serial.println("ThingSpeak upload successful!");
    } else {
        Serial.print("ThingSpeak upload failed. HTTP error: ");
        Serial.println(response);
    }
}

unsigned long lastUpload = 0;
const unsigned long UPLOAD_INTERVAL = 30000;

void setup() {
  Serial.begin(115200);

  // Initialize DHT11
  dht.begin();

  // Initialize I2C
  Wire.begin(21, 22);

  // ESP32 ADC resolution
  analogReadResolution(12);

  // Initialize OLED
  if (!display.begin(
        SSD1306_SWITCHCAPVCC,
        SCREEN_ADDRESS)) {
    Serial.println("OLED initialization failed!");
    while (true)
      ;
  }

  Serial.println("OLED initialized!");

  // Set text appearance
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

    
  Serial.print("Attempting to connect to WiFi");

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long startAttempt = millis();
  const unsigned long WIFI_TIMEOUT = 1; // 15 seconds

  while (WiFi.status() != WL_CONNECTED && millis() - startAttempt < WIFI_TIMEOUT) {
      delay(500);
      Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED) {
      Serial.println("\nWiFi connected!");
      Serial.print("IP Address: ");
      Serial.println(WiFi.localIP());

      ThingSpeak.begin(client);
  } else {
      Serial.println("\nWiFi connection failed. Continuing without WiFi.");
  }

  Startup::play();
  OpeningCutscene::play();
}

void loop() {
  unsigned long now = millis();

  // Update sensors periodically.
  if (now - lastSensorRead >= SENSOR_INTERVAL) {

    lastSensorRead = now;

    readSensors();
  }

  // Advance animation independently.
  if (now - lastFrameUpdate >= FRAME_INTERVAL) {
    lastFrameUpdate = now;

    drawCharacter(currentFrame);

    currentFrame = (currentFrame + 1) % FRAME_COUNT;
  }

  if (millis() - lastUpload >= UPLOAD_INTERVAL) {
    lastUpload = millis();
    uploadToThingSpeak();
  }
}
