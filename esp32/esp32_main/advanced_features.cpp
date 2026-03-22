#include <Arduino.h>
#include <WiFi.h>
#include <MFRC522.h>
#include <math.h>
#include <ArduinoOTA.h>
#include <SPIFFS.h>

// Set to 1 only when DHT sensor library is installed and wiring is in use.
#define USE_DHT_SENSOR 0
#if USE_DHT_SENSOR
#include <DHT.h>
#endif

extern MFRC522 mfrc522;

constexpr uint8_t ADV_LED_PIN = 27;
constexpr uint8_t ADV_BUZZER_PIN = 25;

class AdvancedWiFiManager {
  unsigned long lastAttempt = 0;
  const unsigned long RETRY_INTERVAL = 5000; // 5 seconds

public:
  bool handleConnection() {
    if (WiFi.status() == WL_CONNECTED) {
      return true;
    }

    if (millis() - lastAttempt >= RETRY_INTERVAL) {
      lastAttempt = millis();
      WiFi.reconnect();
      Serial.println("Attempting WiFi reconnect...");
    }
    return false;
  }

  int getSignalStrength() {
    return WiFi.RSSI(); // -30 = Excellent, -90 = Poor
  }
};

AdvancedWiFiManager advWifiMgr;

// ==================== ADVANCED LED PATTERNS ====================

struct LEDEffects {
  enum Pattern {
    OFF,
    SOLID_ON,
    SLOW_BLINK,
    FAST_BLINK,
    PULSE,
    ALERT_FLASH,
    RAINBOW // requires RGB LED
  };

  static void display(Pattern pattern, unsigned long _now) {
    static unsigned long lastUpdate = 0;
    static bool state = LOW;

    if (_now - lastUpdate < 50) return; // Update every 50ms
    lastUpdate = _now;

    switch (pattern) {
      case OFF:
        digitalWrite(ADV_LED_PIN, LOW);
        break;

      case SOLID_ON:
        digitalWrite(ADV_LED_PIN, HIGH);
        break;

      case SLOW_BLINK:
        if ((_now / 1000) % 2 == 0) {
          digitalWrite(ADV_LED_PIN, HIGH);
        } else {
          digitalWrite(ADV_LED_PIN, LOW);
        }
        break;

      case FAST_BLINK:
        if ((_now / 200) % 2 == 0) {
          digitalWrite(ADV_LED_PIN, HIGH);
        } else {
          digitalWrite(ADV_LED_PIN, LOW);
        }
        break;

      case PULSE: {
        int brightness = (sin(_now / 1000.0) + 1) * 127;
        analogWrite(ADV_LED_PIN, brightness);
        break;
      }

      case ALERT_FLASH:
        if ((_now / 100) % 4 < 2) {
          digitalWrite(ADV_LED_PIN, HIGH);
        } else {
          digitalWrite(ADV_LED_PIN, LOW);
        }
        break;
    }
  }
};

// ==================== BUZZER PATTERNS WITH MUSIC ====================

struct BuzzerSounds {
  // Define musical notes
  enum Note {
    C = 262,
    D = 294,
    E = 330,
    F = 349,
    G = 392,
    A = 440,
    B = 494,
    C_HIGH = 523
  };

  static void playNote(int frequency, int duration) {
    for (long i = 0; i < duration * 1000L; i += (1000000L / frequency / 2)) {
      digitalWrite(ADV_BUZZER_PIN, HIGH);
      delayMicroseconds(1000000L / frequency / 2);
      digitalWrite(ADV_BUZZER_PIN, LOW);
      delayMicroseconds(1000000L / frequency / 2);
    }
  }

  static void playMelody() {
    // Success melody
    playNote(E, 100);
    playNote(G, 100);
    playNote(C_HIGH, 200);
  }

  static void playError() {
    // Error sound
    playNote(C, 200);
    playNote(C, 200);
  }
};

// ==================== TEMPERATURE & HUMIDITY MONITORING ====================

#define DHT_PIN 13
#define DHT_TYPE DHT22

#if USE_DHT_SENSOR
DHT dht(DHT_PIN, DHT_TYPE);
#endif

struct EnvironmentMonitor {
  float lastTemp = 0;
  float lastHumidity = 0;
  unsigned long lastRead = 0;
  const unsigned long READ_INTERVAL = 10000; // 10 seconds

  bool readSensor() {
#if !USE_DHT_SENSOR
    return false;
#else
    if (millis() - lastRead < READ_INTERVAL) {
      return false;
    }

    lastRead = millis();
    float h = dht.readHumidity();
    float t = dht.readTemperature();

    if (!isnan(h) && !isnan(t)) {
      lastHumidity = h;
      lastTemp = t;

      Serial.print("Temperature: ");
      Serial.print(t);
      Serial.print(" °C, Humidity: ");
      Serial.print(h);
      Serial.println(" %");

      return true;
    }
    return false;
#endif
  }

  void checkAlerts() {
    if (lastTemp > 40) {
      Serial.println("⚠️ HIGH TEMPERATURE ALERT!");
    }
    if (lastHumidity > 80) {
      Serial.println("⚠️ HIGH HUMIDITY ALERT!");
    }
  }
};

EnvironmentMonitor envMonitor;

// ==================== OTA (OVER-THE-AIR) FIRMWARE UPDATE ====================

void setupOTA() {
  ArduinoOTA.onStart([]() {
    Serial.println("OTA Update Starting...");
    digitalWrite(ADV_LED_PIN, HIGH);
  });

  ArduinoOTA.onEnd([]() {
    Serial.println("\nOTA Complete!");
    digitalWrite(ADV_LED_PIN, LOW);
  });

  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    Serial.printf("OTA Progress: %u%%\r", (progress / (total / 100)));
  });

  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("OTA Error[%u]: ", error);
    if (error == OTA_AUTH_ERROR) Serial.println("Auth Failed");
    else if (error == OTA_BEGIN_ERROR) Serial.println("Begin Failed");
    else if (error == OTA_CONNECT_ERROR) Serial.println("Connect Failed");
    else if (error == OTA_RECEIVE_ERROR) Serial.println("Receive Failed");
    else if (error == OTA_END_ERROR) Serial.println("End Failed");
  });

  ArduinoOTA.begin();
}

// ==================== REQUEST TIMEOUT HANDLER ====================

class HTTPRequest {
  unsigned long startTime = 0;
  const unsigned long TIMEOUT_MS = 5000; // 5 seconds

public:
  bool isTimedOut() {
    return (millis() - startTime) > TIMEOUT_MS;
  }

  void resetTimeout() {
    startTime = millis();
  }
};

// ==================== RFID ERROR HANDLING ====================

enum RFIDError {
  RFID_OK,
  RFID_TIMEOUT,
  RFID_CRC_ERROR,
  RFID_NO_CARD,
  RFID_CARD_CHANGED
};

class RFIDReader {
  String lastUID = "";
  unsigned long cardDetectedTime = 0;
  const unsigned long CARD_HOLD_TIME = 2000; // Must hold card for 2 seconds

public:
  RFIDError read(String& uid) {
    if (!mfrc522.PICC_IsNewCardPresent()) {
      return RFID_NO_CARD;
    }

    if (!mfrc522.PICC_ReadCardSerial()) {
      return RFID_CRC_ERROR;
    }

    // Build UID string
    String uidString = "";
    for (byte i = 0; i < mfrc522.uid.size; i++) {
      if (mfrc522.uid.uidByte[i] < 16) {
        uidString += "0";
      }
      uidString += String(mfrc522.uid.uidByte[i], HEX);
    }
    uidString.toUpperCase();

    if (uidString != lastUID) {
      lastUID = uidString;
      cardDetectedTime = millis();
      uid = uidString;
      return RFID_CARD_CHANGED;
    }

    // Check if card held for long enough
    if ((millis() - cardDetectedTime) >= CARD_HOLD_TIME) {
      uid = uidString;
      mfrc522.PICC_HaltA();
      mfrc522.PCD_StopCrypto1();
      return RFID_OK;
    }

    return RFID_OK;
  }

  void reset() {
    mfrc522.PICC_HaltA();
    mfrc522.PCD_StopCrypto1();
    lastUID = "";
  }
};

RFIDReader rfidReader;

// ==================== DATA LOGGING TO SPIFFS ====================

class DataLogger {
  const char* logFile = "/rfid_log.txt";
  unsigned long lastEntry = 0;
  const unsigned long LOG_INTERVAL = 1000;

public:
  bool init() {
    if (!SPIFFS.begin(true)) {
      Serial.println("SPIFFS initialization failed!");
      return false;
    }
    return true;
  }

  void logRFIDRead(String uid, bool success) {
    if (millis() - lastEntry < LOG_INTERVAL) return;
    lastEntry = millis();

    if (!SPIFFS.exists(logFile)) {
      File f = SPIFFS.open(logFile, "w");
      f.println("timestamp,uid,status");
      f.close();
    }

    File f = SPIFFS.open(logFile, "a");
    if (f) {
      f.print(millis());
      f.print(",");
      f.print(uid);
      f.print(",");
      f.println(success ? "SUCCESS" : "FAILED");
      f.close();
      Serial.println("✓ Logged to SPIFFS");
    }
  }

  void printLog() {
    if (!SPIFFS.exists(logFile)) {
      Serial.println("Log file not found");
      return;
    }

    File f = SPIFFS.open(logFile, "r");
    if (f) {
      while (f.available()) {
        Serial.write(f.read());
      }
      f.close();
    }
  }

  void clearLog() {
    if (SPIFFS.exists(logFile)) {
      SPIFFS.remove(logFile);
      Serial.println("Log cleared");
    }
  }
};

DataLogger logger;

// ==================== EXAMPLE USAGE IN MAIN LOOP ====================

/*
void setup_extended() {
  // Setup OTA
  setupOTA();

  // Setup sensors
  dht.begin();

  // Setup logging
  logger.init();

  // Setup RFID reader
  rfidReader.reset();
}

void loop_extended() {
  // Handle OTA
  ArduinoOTA.handle();

  // Handle WiFi
  advWifiMgr.handleConnection();

  // Read environment
  envMonitor.readSensor();
  envMonitor.checkAlerts();

  // Read RFID with error handling
  String uid;
  RFIDError error = rfidReader.read(uid);

  if (error == RFID_OK || error == RFID_CARD_CHANGED) {
    logger.logRFIDRead(uid, true);
    sendRFIDtoServer(uid);
    LEDEffects::display(LEDEffects::ALERT_FLASH, millis());
    BuzzerSounds::playMelody();
  } else if (error == RFID_CRC_ERROR) {
    Serial.println("CRC Error on card");
    logger.logRFIDRead("UNKNOWN", false);
  }

  // Display status
  LEDEffects::display(LEDEffects::PULSE, millis());
}
*/

// ==================== CONSOLE COMMANDS FOR DEBUGGING ====================

void handleAdvancedSerialInput() {
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();

    if (cmd == "status") {
      Serial.println("=== STATUS ===");
      Serial.print("WiFi: ");
      Serial.println(WiFi.status() == WL_CONNECTED ? "Connected" : "Disconnected");
      Serial.print("Signal: ");
      Serial.println(advWifiMgr.getSignalStrength());
      Serial.print("Heap: ");
      Serial.println(ESP.getFreeHeap());

    } else if (cmd == "log") {
      logger.printLog();

    } else if (cmd == "clear") {
      logger.clearLog();

    } else if (cmd == "reboot") {
      Serial.println("Rebooting...");
      ESP.restart();

    } else if (cmd == "help") {
      Serial.println("Commands: status, log, clear, reboot, help");
    }
  }
}

// ==================== NOTES ====================
/*
These advanced features can be added optionally to enhance the system:

1. OTA Updates: Update firmware without USB cable
2. Temperature Monitoring: Alert if room too hot (storage)
3. Data Logging: Keep local backup of RFID reads
4. Better Error Handling: Handle network failures gracefully
5. WiFi Manager: Auto-reconnect on disconnection
6. Musical Feedback: Nicer beep patterns
7. Environmental Monitoring: DHT22 for hospital conditions

Choose which features your deployment needs and integrate accordingly.
*/
