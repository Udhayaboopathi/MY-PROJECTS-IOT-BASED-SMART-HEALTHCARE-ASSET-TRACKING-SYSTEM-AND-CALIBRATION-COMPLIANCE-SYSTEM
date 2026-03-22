/*
╔═══════════════════════════════════════════════════════════════════════════╗
║                   ESP32 RFID AUTHENTICATION MODULE                       ║
║        Smart Hospital Tool Tracking System - ENHANCED VERSION             ║
║                 (With WiFi Auto-Reconnect & Advanced Features)           ║
╚═══════════════════════════════════════════════════════════════════════════╝

REQUIRED LIBRARIES:
- MFRC522 by GithubCommunity
- ArduinoJson by Benoit Blanchon
- WiFi (built-in)
- HTTPClient (built-in)

PIN CONFIGURATION:
- RC522 RST  → GPIO4
- RC522 SPI_CS → GPIO5
- RC522 MOSI → GPIO23
- RC522 MISO → GPIO19
- RC522 SCK  → GPIO18
- LED Status → GPIO2
- Buzzer     → GPIO25

BOARD: ESP32 Dev Module
SPEED: 921600 baud

ENHANCEMENTS:
✓ WiFi auto-reconnect with retry logic
✓ Advanced LED patterns (pulse, blink)
✓ Buzzer music notes
✓ Timeout handling
✓ RFID error handling
✓ Serial console commands

*/

#include <SPI.h>
#include <MFRC522.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

// ==================== PIN CONFIGURATION ====================
#define RST_PIN         4    // RC522 Reset
#define SS_PIN          5    // RC522 Chip Select
#define LED_PIN         2    // Status LED
#define BUZZER_PIN      25   // Audio Buzzer

// SPI Pins (Fixed in ESP32)
// MOSI: GPIO23
// MISO: GPIO19
// SCK:  GPIO18

// ==================== RFID & SPI ====================
MFRC522 mfrc522(SS_PIN, RST_PIN);

// ==================== WiFi Configuration ====================
const char* ssid = "YOUR_WIFI_SSID";           // Change this!
const char* password = "YOUR_WIFI_PASSWORD";   // Change this!

// ==================== Backend Server Configuration ====================
const char* serverIP = "192.168.1.100";        // Change to your backend IP
const int serverPort = 5000;
const char* apiEndpoint = "/api/rfid/authenticate";
const char* apiKey = "rfid_secret_key";

String serverURL = "";

// ==================== VARIABLES ====================
unsigned long lastRFIDCheck = 0;
const unsigned long RFID_CHECK_INTERVAL = 500; // ms between RFID checks
String lastUID = "";                            // To prevent duplicate reads

// WiFi Auto-Reconnect
unsigned long lastWiFiAttempt = 0;
const unsigned long WIFI_RETRY_INTERVAL = 5000; // 5 seconds
int wifiFailureCount = 0;
const int MAX_WIFI_FAILURES = 10;

// ==================== LED & BUZZER PATTERNS ====================

enum Status { IDLE, READING, SUCCESS, ERROR, WAITING };

enum BuzzerPattern {
  BEEP_SHORT = 0,    // Valid card
  BEEP_LONG = 1,     // Invalid
  BEEP_DOUBLE = 2,   // Duplicate
  BEEP_TRIPLE = 3,   // Confirm
  BEEP_ERROR = 4     // Error
};

enum LEDPattern {
  LED_OFF = 0,
  LED_SOLID = 1,
  LED_SLOW_BLINK = 2,
  LED_FAST_BLINK = 3,
  LED_PULSE = 4,
  LED_ALERT = 5
};

// ==================== LED EFFECTS ====================
void setLED(LEDPattern pattern) {
  static unsigned long lastUpdate = 0;
  static boolean state = LOW;
  unsigned long now = millis();

  if (now - lastUpdate < 50) return; // Update every 50ms
  lastUpdate = now;

  switch(pattern) {
    case LED_OFF:
      digitalWrite(LED_PIN, LOW);
      break;

    case LED_SOLID:
      digitalWrite(LED_PIN, HIGH);
      break;

    case LED_SLOW_BLINK:
      if ((now / 1000) % 2 == 0) {
        digitalWrite(LED_PIN, HIGH);
      } else {
        digitalWrite(LED_PIN, LOW);
      }
      break;

    case LED_FAST_BLINK:
      if ((now / 200) % 2 == 0) {
        digitalWrite(LED_PIN, HIGH);
      } else {
        digitalWrite(LED_PIN, LOW);
      }
      break;

    case LED_PULSE: {
      int brightness = (sin(now / 1000.0) + 1) * 127;
      analogWrite(LED_PIN, brightness);
      break;
    }

    case LED_ALERT:
      if ((now / 100) % 4 < 2) {
        digitalWrite(LED_PIN, HIGH);
      } else {
        digitalWrite(LED_PIN, LOW);
      }
      break;
  }
}

// ==================== BUZZER SOUNDS ====================

// Musical notes (frequencies in Hz)
enum Note {
  TONE_C = 262,
  TONE_D = 294,
  TONE_E = 330,
  TONE_F = 349,
  TONE_G = 392,
  TONE_A = 440,
  TONE_B = 494,
  TONE_C_HIGH = 523
};

void playTone(int frequency, int duration) {
  for (long i = 0; i < duration * 1000L; i += (1000000L / frequency / 2)) {
    digitalWrite(BUZZER_PIN, HIGH);
    delayMicroseconds(1000000L / frequency / 2);
    digitalWrite(BUZZER_PIN, LOW);
    delayMicroseconds(1000000L / frequency / 2);
  }
}

void buzz(BuzzerPattern pattern) {
  switch(pattern) {
    case BEEP_SHORT:
      // Single beep (valid)
      digitalWrite(BUZZER_PIN, HIGH);
      delay(100);
      digitalWrite(BUZZER_PIN, LOW);
      break;

    case BEEP_LONG:
      // Long beep (invalid)
      digitalWrite(BUZZER_PIN, HIGH);
      delay(500);
      digitalWrite(BUZZER_PIN, LOW);
      break;

    case BEEP_DOUBLE:
      // Double beep (duplicate)
      for(int i = 0; i < 2; i++) {
        digitalWrite(BUZZER_PIN, HIGH);
        delay(150);
        digitalWrite(BUZZER_PIN, LOW);
        delay(100);
      }
      break;

    case BEEP_TRIPLE:
      // Triple beep (confirm)
      for(int i = 0; i < 3; i++) {
        digitalWrite(BUZZER_PIN, HIGH);
        delay(100);
        digitalWrite(BUZZER_PIN, LOW);
        delay(100);
      }
      break;

    case BEEP_ERROR:
      // Error melody
      playTone(TONE_C, 200);
      playTone(TONE_C, 200);
      break;
  }
}

void playSuccessMelody() {
  playTone(TONE_E, 100);
  playTone(TONE_G, 100);
  playTone(TONE_C_HIGH, 200);
}

// ==================== WiFi MANAGEMENT ====================
class WiFiManager {
  unsigned long lastAttempt = 0;
  unsigned long retryInterval = 5000;

public:
  bool handleConnection() {
    if (WiFi.status() == WL_CONNECTED) {
      wifiFailureCount = 0; // Reset counter on successful connection
      return true;
    }

    if (millis() - lastAttempt >= retryInterval) {
      lastAttempt = millis();
      Serial.println("🔄 Attempting WiFi reconnect...");
      WiFi.reconnect();
      wifiFailureCount++;

      if (wifiFailureCount > MAX_WIFI_FAILURES) {
        Serial.println("⚠️ WiFi connection failed multiple times!");
        setLED(LED_ALERT);
        buzz(BEEP_ERROR);
      }
    }
    return false;
  }

  int getSignalStrength() {
    return WiFi.RSSI(); // -30 = Excellent, -90 = Poor
  }

  void printStatus() {
    Serial.println("\n=== WiFi Status ===");
    Serial.print("Status: ");
    Serial.println(WiFi.status() == WL_CONNECTED ? "Connected" : "Disconnected");
    Serial.print("SSID: ");
    Serial.println(WiFi.SSID());
    Serial.print("IP: ");
    Serial.println(WiFi.localIP());
    Serial.print("Signal Strength: ");
    Serial.print(WiFi.RSSI());
    Serial.println(" dBm");
  }
};

WiFiManager wifiMgr;

// ==================== SETUP ====================
void setup() {
  Serial.begin(115200);
  delay(1000);
  
  Serial.println("\n\n╔═════════════════════════════════════════╗");
  Serial.println("║  ESP32 RFID Authentication System       ║");
  Serial.println("║  Smart Hospital Tool Tracking - ENHANCED║");
  Serial.println("╚═════════════════════════════════════════╝\n");

  // Pin configuration
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  digitalWrite(BUZZER_PIN, LOW);

  // SPI initialization
  SPI.begin();

  // RC522 initialization
  mfrc522.PCD_Init();
  Serial.println("✓ RC522 RFID Module Initialized");
  mfrc522.PCD_DumpVersionToSerial();

  // WiFi connection
  connectToWiFi();

  // Setup server URL
  serverURL = "http://" + String(serverIP) + ":" + serverPort + apiEndpoint;

  Serial.println("\n✓ System Ready!");
  Serial.println("🔴 Waiting for RFID card...\n");

  buzz(BEEP_SHORT);
}

// ==================== WiFi CONNECTION ====================
void connectToWiFi() {
  Serial.print("📡 Connecting to WiFi: ");
  Serial.println(ssid);

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 20) {
    delay(500);
    Serial.print(".");
    attempts++;
  }

  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("✓ WiFi Connected! IP: ");
    Serial.println(WiFi.localIP());
    setLED(LED_SOLID);
    buzz(BEEP_SHORT);
  } else {
    Serial.println("✗ WiFi Connection Failed!");
    Serial.println("  Check SSID and Password");
    setLED(LED_ALERT);
    buzz(BEEP_LONG);
  }
}

// ==================== RFID READING ====================
String readRFID() {
  if (!mfrc522.PICC_IsNewCardPresent()) {
    return "";
  }

  if (!mfrc522.PICC_ReadCardSerial()) {
    return "";
  }

  String uidString = "";
  for (byte i = 0; i < mfrc522.uid.size; i++) {
    if (mfrc522.uid.uidByte[i] < 16) {
      uidString += "0";
    }
    uidString += String(mfrc522.uid.uidByte[i], HEX);
    uidString.toUpperCase();
  }

  mfrc522.PICC_HaltA();
  mfrc522.PCD_StopCrypto1();

  return uidString;
}

// ==================== API COMMUNICATION ====================
void sendRFIDtoServer(String uid) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("✗ WiFi disconnected. Reconnecting...");
    wifiMgr.handleConnection();
    return;
  }

  HTTPClient http;
  http.setTimeout(5000); // 5 second timeout
  http.begin(serverURL);
  http.addHeader("Content-Type", "application/json");

  StaticJsonDocument<100> jsonDoc;
  jsonDoc["rfid_uid"] = uid;

  String payload;
  serializeJson(jsonDoc, payload);

  Serial.print("📤 Sending: ");
  Serial.println(uid);

  setLED(LED_FAST_BLINK);

  int httpResponseCode = http.POST(payload);

  Serial.print("📊 Response: ");
  Serial.println(httpResponseCode);

  if (httpResponseCode == 200) {
    Serial.println("✓ Authorization Success!");
    setLED(LED_SOLID);
    playSuccessMelody();
    delay(1000);

    // Parse response
    String response = http.getString();
    StaticJsonDocument<200> responseDoc;
    deserializeJson(responseDoc, response);

    if (responseDoc["success"]) {
      String staffName = responseDoc["staff"]["name"];
      Serial.println("👤 Staff: " + staffName);
      Serial.println("\n✓ Authentication Success!\n");
    }
  }
  else if (httpResponseCode == 401) {
    Serial.println("✗ Authorization Failed - Invalid Card");
    setLED(LED_ALERT);
    buzz(BEEP_LONG);
  }
  else if (httpResponseCode == -1) {
    Serial.println("✗ Connection Timeout (5 seconds)");
    Serial.println("  Check backend server status");
    setLED(LED_ALERT);
    buzz(BEEP_ERROR);
  }
  else {
    Serial.print("✗ Server Error: ");
    Serial.println(httpResponseCode);
    setLED(LED_ALERT);
    buzz(BEEP_ERROR);
  }

  http.end();
  setLED(LED_OFF);
}

// ==================== SERIAL CONSOLE COMMANDS ====================
void handleSerialInput() {
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    cmd.toLowerCase();

    if (cmd == "status") {
      wifiMgr.printStatus();
      Serial.print("Heap Memory: ");
      Serial.println(ESP.getFreeHeap());

    } else if (cmd == "reboot") {
      Serial.println("🔄 Rebooting...");
      delay(1000);
      ESP.restart();

    } else if (cmd == "led") {
      setLED(LED_PULSE);
      Serial.println("💡 LED Pulse Mode Enabled");

    } else if (cmd == "reconnect") {
      Serial.println("🔄 Reconnecting WiFi...");
      WiFi.disconnect();
      delay(1000);
      connectToWiFi();

    } else if (cmd == "test") {
      Serial.println("🧪 Testing buzzer...");
      playSuccessMelody();
      Serial.println("✓ Buzzer test complete");

    } else if (cmd == "help") {
      Serial.println("\n📚 Available Commands:");
      Serial.println("  status   - Show WiFi and system status");
      Serial.println("  reboot   - Restart ESP32");
      Serial.println("  led      - Test LED pulse mode");
      Serial.println("  reconnect- Reconnect WiFi");
      Serial.println("  test     - Test buzzer");
      Serial.println("  help     - Show this menu\n");

    } else if (cmd != "") {
      Serial.println("❓ Unknown command. Type 'help' for available commands.");
    }
  }
}

// ==================== MAIN LOOP ====================
void loop() {
  // Handle WiFi auto-reconnect
  if (!wifiMgr.handleConnection()) {
    setLED(LED_PULSE);
  }

  // Handle serial commands
  handleSerialInput();

  // Read RFID card periodically
  if (millis() - lastRFIDCheck >= RFID_CHECK_INTERVAL) {
    lastRFIDCheck = millis();

    String uid = readRFID();

    if (uid.length() > 0) {
      Serial.println("\n🔴 Card Detected!");
      Serial.print("   UID: ");
      Serial.println(uid);

      // Check for duplicate read
      if (uid == lastUID) {
        Serial.println("⚠️  Duplicate card detected!");
        buzz(BEEP_DOUBLE);
        buzz(BEEP_DOUBLE);
      } else {
        lastUID = uid;

        // Send to server
        sendRFIDtoServer(uid);

        // Prevent multiple reads for 2 seconds
        delay(2000);
        lastUID = "";

        Serial.println("\n🔴 Waiting for next card...\n");
      }
    } else {
      setLED(LED_OFF);
    }
  }

  delay(10);
}

/*
╔═══════════════════════════════════════════════════════════════════════════╗
║                         TROUBLESHOOTING                                   ║
╠═══════════════════════════════════════════════════════════════════════════╣
║ Problem: No card detected                                                 ║
║ Solution: - Check RC522 wiring (RST, SPI pins)                            ║
║          - Verify 3.3V power on RC522                                     ║
║          - Try different RFID card/tag                                    ║
║                                                                           ║
║ Problem: WiFi won't connect                                               ║
║ Solution: - Verify SSID and PASSWORD (case-sensitive)                     ║
║          - Check WiFi signal strength (> -70 dBm)                         ║
║          - Type 'status' in serial monitor to debug                       ║
║                                                                           ║
║ Problem: Server connection timeout                                        ║
║ Solution: - Verify backend server IP (serverIP variable)                  ║
║          - Check backend is running: npm run dev                          ║
║          - Both ESP32 and PC must be on same WiFi network                 ║
║          - Check firewall allows port 5000                                ║
║                                                                           ║
║ Problem: Authentication always fails                                      ║
║ Solution: - Verify RFID UID in database matches                           ║
║          - Check backend database connection                              ║
║          - Type 'test' in serial monitor to verify buzzer                 ║
╚═══════════════════════════════════════════════════════════════════════════╝
*/
