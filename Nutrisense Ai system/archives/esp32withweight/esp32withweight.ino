#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "HX711.h"

// --- WIFI CONFIGURATION ---
const char* ssid = "KFON indrajith";     // <--- CHECK THIS
const char* password = "1234567890";     // <--- CHECK THIS

// --- PIN DEFINITIONS ---
#define DOUT_PIN 18       // HX711 Data
#define CLK_PIN 5        // HX711 Clock
#define TARE_BUTTON 15   // Tare Button

// --- OLED SETTINGS ---
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// --- GLOBAL VARIABLES ---
WebServer server(80);
HX711 scale;

// Weight Variables
float calibration_factor = 416373.0; // <--- YOUR CALIBRATION VALUE
float weight_kg = 0.0;
float weight_g = 0.0;

// Fruit Variable
String detectedFruit = "Waiting..."; // Default text

// Tare Button Logic
int buttonState = HIGH;
int lastButtonState = HIGH;
unsigned long lastDebounceTime = 0;
const unsigned long debounceDelay = 50;


// --- SERVER FUNCTION (Runs when Python sends data) ---
void handleUpdate() {
  if (server.hasArg("label")) {
    detectedFruit = server.arg("label"); // Update global variable
    
    Serial.println("-------------------------");
    Serial.print("NEW FRUIT RECEIVED: ");
    Serial.println(detectedFruit);
    Serial.println("-------------------------");
    
    server.send(200, "text/plain", "OK");
  } else {
    server.send(400, "text/plain", "Error: No label");
  }
}

void setup() {
  Serial.begin(115200);

  // 1. Setup OLED
  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("SSD1306 allocation failed"));
    for(;;);
  }
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(10, 20);
  display.println(F("Starting System..."));
  display.display();

  // 2. Setup Tare Button
  pinMode(TARE_BUTTON, INPUT_PULLUP);

  // 3. Setup HX711 Load Cell
  scale.begin(DOUT_PIN, CLK_PIN);
  scale.set_scale(calibration_factor);
  scale.tare(); // Reset scale to 0

  // 4. Setup WiFi
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected.");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP()); // <--- COPY THIS IP FOR PYTHON

  // 5. Start Server
  server.on("/update", handleUpdate);
  server.begin();
}

void loop() {
  // 1. Handle Web Server Requests
  server.handleClient();

  // 2. Read Weight
  weight_kg = scale.get_units(2); // Average of 2 readings for speed
  if(weight_kg < 0.001) weight_kg = 0.0; // Filter tiny noise
  weight_g = weight_kg * 1000.0;

  // 3. Check Tare Button
  checkTareButton();

  // 4. Update OLED Display
  updateDisplay();
  
  // Small delay to prevent flickering, but keep it short for WiFi responsiveness
  delay(50); 
}

void updateDisplay() {
  display.clearDisplay();

  // --- TOP SECTION: FRUIT NAME ---
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print("Item:");
  
  display.setTextSize(2); // Larger font for fruit name
  display.setCursor(0, 12);
  display.print(detectedFruit);

  // --- LINE SEPARATOR ---
  display.drawLine(0, 32, 128, 32, SSD1306_WHITE);

  // --- BOTTOM SECTION: WEIGHT ---
  display.setTextSize(1);
  display.setCursor(0, 36);
  display.print("Weight:");

  display.setTextSize(2); // Large font for numbers
  display.setCursor(0, 48);
  
  if (weight_g < 1000) {
    display.print(weight_g, 0); // Display grams (no decimals)
    display.setTextSize(1);
    display.print(" g");
  } else {
    display.print(weight_kg, 2); // Display kg (2 decimals)
    display.setTextSize(1);
    display.print(" kg");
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
        // TARE ACTION
        Serial.println("Taring Scale...");
        scale.tare();
        display.clearDisplay();
        display.setTextSize(2);
        display.setCursor(30, 25);
        display.print("TARED!");
        display.display();
        delay(500); 
      }
    }
  }
  lastButtonState = reading;
}