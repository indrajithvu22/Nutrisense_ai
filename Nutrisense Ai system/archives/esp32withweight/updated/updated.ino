#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "HX711.h"

// ================= CONFIGURATION =================
const char* ssid = "indrajith";     
const char* password = "1234567890";     

// ================= PINS =================
#define DOUT_PIN 18       // Load Cell Data
#define CLK_PIN 5         // Load Cell Clock
#define TARE_BUTTON 15    // Tare Button

// ================= OLED SETUP =================
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// ================= GLOBAL VARIABLES =================
WebServer server(80);
HX711 scale;

// Weight Variables
float calibration_factor = 416373.0; // <--- YOUR CALIBRATION VALUE
float weight_kg = 0.0;
float weight_g = 0.0;
const float WEIGHT_THRESHOLD = 5.0; // Grams to consider "Item Placed"

// Logic Variables
String detectedFruit = "Place Item"; 
String tempLabel = "";
int labelCount = 0;
bool isLocked = false; 

// --- [FIX] THESE WERE MISSING BEFORE ---
int buttonState = HIGH;
int lastButtonState = HIGH;
unsigned long lastDebounceTime = 0;
const unsigned long debounceDelay = 50;

// Timer for Display (Non-blocking)
unsigned long lastDisplayTime = 0;
const unsigned long displayInterval = 200; // Update screen every 200ms


// ================= SERVER HANDLER =================
void handleUpdate() {
  if (server.hasArg("label")) {
    String incomingLabel = server.arg("label");
    
    // Only process if NOT locked (looking for new object)
    if (!isLocked) {
      // Logic to confirm fruit 3 times
      if (incomingLabel == tempLabel) {
        labelCount++; 
      } else {
        tempLabel = incomingLabel; 
        labelCount = 1;
      }

      // 3 Times Verification Rule
      if (labelCount >= 3) {
        detectedFruit = tempLabel; // CONFIRMED!
        isLocked = true;           
        Serial.print(">>> CONFIRMED OBJECT: ");
        Serial.println(detectedFruit);
        
        // Update display immediately upon detection
        updateDisplay(); 
      }
    }
    server.send(200, "text/plain", "OK");
  } else {
    server.send(400, "text/plain", "Error");
  }
}

// ================= SETUP =================
void setup() {
  Serial.begin(115200);

  // 1. OLED Init
  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("SSD1306 allocation failed"));
    for(;;);
  }
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0,0);
  display.println("Starting...");
  display.display();
  
  // 2. Pins
  pinMode(TARE_BUTTON, INPUT_PULLUP);

  // 3. Load Cell
  scale.begin(DOUT_PIN, CLK_PIN);
  scale.set_scale(calibration_factor);
  scale.tare();

  // 4. WiFi
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected.");
  Serial.println(WiFi.localIP());

  // 5. Server Start
  server.on("/update", handleUpdate);
  server.begin();
}

// ================= LOOP =================
void loop() {
  server.handleClient(); // Check WiFi immediately

  // Read Weight (Fast - 1 reading only)
  if (scale.is_ready()) {
      float raw = scale.get_units(1); 
      if (raw < 0.001) raw = 0.0;
      weight_kg = raw;
      weight_g = weight_kg * 1000.0;
  }

  // --- AUTO RESET LOGIC ---
  // If object removed (weight near 0), unlock system
  if (weight_g < WEIGHT_THRESHOLD && isLocked) {
    isLocked = false;
    detectedFruit = "Place Item";
    labelCount = 0;
    tempLabel = "";
    updateDisplay(); // Update immediately
  }

  checkTareButton();
  
  // Update Display periodically (prevents slowing down WiFi)
  if (millis() - lastDisplayTime > displayInterval) {
      updateDisplay();
      lastDisplayTime = millis();
  }
  
  delay(10); // Small delay for stability
}

// ================= HELPER FUNCTIONS =================
void updateDisplay() {
  display.clearDisplay();

  // Status Bar
  display.setTextSize(1);
  display.setCursor(0, 0);
  if (isLocked) {
    display.print("Status: LOCKED");
  } else {
    display.print("Status: SCANNING...");
  }

  // Fruit Name
  display.setTextSize(2);
  display.setCursor(0, 15);
  display.print(detectedFruit);

  // Line
  display.drawLine(0, 35, 128, 35, SSD1306_WHITE);

  // Weight
  display.setCursor(0, 40);
  if (weight_g < 1000) {
    display.print(weight_g, 0); 
    display.setTextSize(1); display.print(" g");
  } else {
    display.print(weight_kg, 2); 
    display.setTextSize(1); display.print(" kg");
  }

  display.display();
}

void checkTareButton() {
  int reading = digitalRead(TARE_BUTTON);
  
  if (reading != lastButtonState) {
    lastDebounceTime = millis();
  }
  
  if ((millis() - lastDebounceTime) > debounceDelay) {
    if (reading != buttonState) {
      buttonState = reading;
      
      if (buttonState == LOW) { // Button Pressed
        scale.tare();
        detectedFruit = "Place Item"; 
        isLocked = false;
        
        display.clearDisplay();
        display.setCursor(30, 25);
        display.setTextSize(2);
        display.print("TARED!");
        display.display();
        delay(500);
      }
    }
  }
  lastButtonState = reading;
}