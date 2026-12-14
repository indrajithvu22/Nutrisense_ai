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
const float WEIGHT_THRESHOLD = 5.0; 

// Logic Variables
String detectedFruit = "Place Item"; 
bool isItemOnScale = false; 

// Button Debounce
int buttonState = HIGH;
int lastButtonState = HIGH;
unsigned long lastDebounceTime = 0;
const unsigned long debounceDelay = 50;

// Timer for Display
unsigned long lastDisplayTime = 0;
const unsigned long displayInterval = 200; 

// ================= SERVER HANDLER =================
void handleUpdate() {
  if (server.hasArg("label")) {
    String incomingLabel = server.arg("label");
    
    // Only update if it is a NEW label
    if (incomingLabel != detectedFruit) {
       Serial.print(">>> NEW ITEM RECEIVED: ");
       Serial.println(incomingLabel);
       
       detectedFruit = incomingLabel; 
       isItemOnScale = true;          
       updateDisplay(); 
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
  Serial.print("Receiver IP: ");
  Serial.println(WiFi.localIP());

  // 5. Server Start
  server.on("/update", handleUpdate);
  server.begin();
}

// ================= LOOP =================
void loop() {
  server.handleClient(); 

  // Read Weight
  if (scale.is_ready()) {
      float raw = scale.get_units(1); 
      if (raw < 0.001) raw = 0.0;
      weight_kg = raw;
      weight_g = weight_kg * 1000.0;
  }

  // --- AUTO RESET LOGIC ---
  if (weight_g < WEIGHT_THRESHOLD && isItemOnScale) {
    isItemOnScale = false;
    detectedFruit = "Place Item";
    updateDisplay(); 
  }

  checkTareButton();
  
  if (millis() - lastDisplayTime > displayInterval) {
      updateDisplay();
      lastDisplayTime = millis();
  }
  delay(10); 
}

// ================= HELPER FUNCTIONS =================
void updateDisplay() {
  display.clearDisplay();

  // --- SECTION 1: ITEM NAME (SMALL TOP) ---
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print("Item: ");
  
  // Make the detected item bold/highlighted if needed, or just standard size 1
  display.setCursor(35, 0); 
  display.print(detectedFruit);

  // Draw a line to separate
  display.drawLine(0, 15, 128, 15, SSD1306_WHITE);

  // --- SECTION 2: WEIGHT (LARGE BOTTOM) ---
  display.setCursor(0, 25);
  
  // Use Size 3 for the Number (Very Big)
  display.setTextSize(3); 
  
  if (weight_g < 1000) {
    display.print(weight_g, 0); // No decimals for grams
    
    // Smaller unit "g" next to the big number
    display.setTextSize(1);
    display.setCursor(display.getCursorX() + 5, 35); // Move slightly right and down
    display.print("g");
  } else {
    display.print(weight_kg, 2); // 2 decimals for kg
    
    // Smaller unit "kg" next to the big number
    display.setTextSize(1);
    display.setCursor(display.getCursorX() + 5, 35);
    display.print("kg");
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
      if (buttonState == LOW) { 
        scale.tare();
        detectedFruit = "Place Item"; 
        isItemOnScale = false;
        display.clearDisplay();
        display.setCursor(10, 25);
        display.setTextSize(2);
        display.print("TARED!");
        display.display();
        delay(500);
      }
    }
  }
  lastButtonState = reading;
}