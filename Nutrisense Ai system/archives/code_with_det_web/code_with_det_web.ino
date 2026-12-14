#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "HX711.h"

// ================= USER CONFIGURATION =================
const char* ssid     = "indrajith";      
const char* password = "1234567890"; 

// --- GEMINI & FIREBASE KEYS ---
const char* apiKey    = "AIzaSyD-zAgZSrwXrxWw6FG-8gPwa7UjeIaIxjk"; 
const char* db_url    = "https://nutrisense-ai-9014d-default-rtdb.asia-southeast1.firebasedatabase.app"; 
const char* db_secret = "W2cdXdq19zgPYj4t4roV7YMy1hvqjvrIevanWGkw"; 

// ================= PINS =================
// Scale Pins
#define DOUT_PIN 18       
#define CLK_PIN 5         

// Buttons
#define TARE_BUTTON 15    // Button to Zero the scale
#define GEN_BUTTON 4      // Button to Send to AI

// ================= OLED SETUP =================
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// ================= GLOBAL OBJECTS =================
WebServer server(80);
HX711 scale;

// ================= VARIABLES =================
// Weight
float calibration_factor = 416373.0; // <--- YOUR CALIBRATION VALUE
float weight_kg = 0.0;
float weight_g = 0.0;
const float WEIGHT_THRESHOLD = 5.0; 

// Recipe Logic
String detectedFruit = "Place Item"; 
String ingredientList = "";          // Accumulates items: "Tomato, Onion..."
String lastIngredients = "";         // Backup for remixing
bool isItemOnScale = false; 

// Button Debouncing
unsigned long lastDebounceTime = 0;
const unsigned long debounceDelay = 200;
int lastGenButtonState = HIGH;
int lastTareButtonState = HIGH;

// Display Timer
unsigned long lastDisplayTime = 0;
const unsigned long displayInterval = 200; 

// ==========================================
// FIREBASE & AI HELPER FUNCTIONS
// ==========================================

// 1. Send HTML to Firebase
void sendToFirebase(String htmlContent) {
  if(WiFi.status() != WL_CONNECTED) return;
  
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(5000); 
  
  String url = String(db_url) + "/recipe/html.json?auth=" + String(db_secret);
  http.begin(client, url);
  http.addHeader("Content-Type", "application/json");
  
  // Send data enclosed in quotes
  int httpResponseCode = http.PUT(String("\"") + htmlContent + String("\""));
  
  if (httpResponseCode > 0) {
    Serial.print("Firebase Updated: "); Serial.println(httpResponseCode);
  } else {
    Serial.print("Firebase Error: "); Serial.println(http.errorToString(httpResponseCode));
  }
  http.end();
}

// 2. Read Remix Prompt from Firebase
String readPromptFromFirebase() {
  if(WiFi.status() != WL_CONNECTED) return "";
  
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(3000); 
  
  String url = String(db_url) + "/recipe/prompt.json?auth=" + String(db_secret);
  http.begin(client, url);
  
  int httpCode = http.GET();
  String payload = "";
  
  if (httpCode == 200) {
    payload = http.getString();
    payload.trim(); 
    payload.replace("\"", ""); 
    if(payload == "null") payload = "";
  }
  http.end();
  return payload;
}

// 3. Clear Remix Prompt
void clearPrompt() {
  if(WiFi.status() != WL_CONNECTED) return;
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(3000);
  String url = String(db_url) + "/recipe/prompt.json?auth=" + String(db_secret);
  http.begin(client, url);
  http.PUT("\"\""); 
  http.end();
}

// 4. Call Gemini AI
void askGemini(String user_prompt) {
  Serial.println("Contacting Chef AI...");
  
  // Show loading on OLED
  display.clearDisplay();
  display.setCursor(0, 20);
  display.setTextSize(2);
  display.print("Cooking...");
  display.display();

  sendToFirebase("<div class='loading-status'><b>Chef AI is cooking...</b><br>Using: " + lastIngredients + "</div>");
  
  WiFiClientSecure client;
  client.setInsecure(); 
  client.setTimeout(30000); 
  
  HTTPClient https;
  https.setTimeout(30000);

  String url = "https://generativelanguage.googleapis.com/v1beta/models/gemini-2.5-flash-lite:generateContent?key=" + String(apiKey);
  
  if (https.begin(client, url)) {
    https.addHeader("Content-Type", "application/json");
    JsonDocument doc;
    
    doc["contents"][0]["parts"][0]["text"] = user_prompt;
    doc["safetySettings"][0]["category"] = "HARM_CATEGORY_DANGEROUS_CONTENT";
    doc["safetySettings"][0]["threshold"] = "BLOCK_ONLY_HIGH";

    String jsonPayload;
    serializeJson(doc, jsonPayload);
    
    int httpCode = https.POST(jsonPayload);

    if (httpCode == 200) {
      String response = https.getString();
      JsonDocument resDoc;
      deserializeJson(resDoc, response);
      
      const char* answerText = resDoc["candidates"][0]["content"]["parts"][0]["text"];
      String cleanAnswer = String(answerText);
      
      // Cleanup
      cleanAnswer.replace("```html", "");
      cleanAnswer.replace("```", "");
      cleanAnswer.replace("\n", ""); 
      cleanAnswer.replace("\"", "'"); 
      
      Serial.println("Recipe Received! sending to App...");
      sendToFirebase(cleanAnswer);
    } else {
      Serial.print("AI Error: "); Serial.println(httpCode);
      sendToFirebase("<div class='loading-status'>Chef AI failed. Try again.</div>");
    }
    https.end();
  }
}

// ==========================================
// SERVER HANDLER (The Bridge)
// ==========================================
void handleUpdate() {
  if (server.hasArg("label")) {
    String incomingLabel = server.arg("label");
    
    // Logic: If the camera sees a NEW item
    if (incomingLabel != detectedFruit) {
       Serial.print(">>> DETECTED: "); Serial.println(incomingLabel);
       
       detectedFruit = incomingLabel; 
       isItemOnScale = true;          
       
       // --- MERGE LOGIC: Add to Ingredient List ---
       if (ingredientList.length() > 0) ingredientList += ", ";
       ingredientList += incomingLabel;
       
       Serial.print("Current List: "); Serial.println(ingredientList);
       
       updateDisplay(); 
    } 
    server.send(200, "text/plain", "OK");
  } else {
    server.send(400, "text/plain", "Error");
  }
}

// ==========================================
// OLED DISPLAY
// ==========================================
void updateDisplay() {
  display.clearDisplay();

  // TOP: Current Detected Item
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print("Item: ");
  display.setCursor(35, 0); 
  display.print(detectedFruit);

  // MIDDLE LINE
  display.drawLine(0, 15, 128, 15, SSD1306_WHITE);

  // MIDDLE: Current List Count
  display.setCursor(0, 20);
  display.setTextSize(1);
  // Simple way to count items by commas
  int count = 0;
  if(ingredientList.length() > 0) {
    count = 1;
    for(int i=0; i<ingredientList.length(); i++) {
        if(ingredientList.charAt(i) == ',') count++;
    }
  }
  display.print("List Count: "); display.print(count);

  // BOTTOM: Weight
  display.setCursor(0, 40);
  display.setTextSize(2); 
  if (weight_g < 1000) {
    display.print(weight_g, 0); display.print(" g");
  } else {
    display.print(weight_kg, 2); display.print(" kg");
  }

  display.display();
}

// ==========================================
// SETUP
// ==========================================
void setup() {
  Serial.begin(115200);

  // Init Pins
  pinMode(TARE_BUTTON, INPUT_PULLUP);
  pinMode(GEN_BUTTON, INPUT_PULLUP);

  // Init OLED
  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("SSD1306 allocation failed"));
    for(;;);
  }
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0,0);
  display.println("Connecting WiFi...");
  display.display();

  // Init Scale
  scale.begin(DOUT_PIN, CLK_PIN);
  scale.set_scale(calibration_factor);
  scale.tare();

  // Init WiFi
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500); Serial.print(".");
  }
  Serial.println("\nWiFi Connected!");
  Serial.print("IP Address: "); Serial.println(WiFi.localIP());

  // Show IP on Screen
  display.clearDisplay();
  display.setCursor(0,0);
  display.println("WiFi OK!");
  display.println(WiFi.localIP());
  display.display();
  delay(2000);

  // Init Server
  server.on("/update", handleUpdate);
  server.begin();

  // Clear Old Data
  clearPrompt();
  sendToFirebase("System Ready. Scan Ingredients.");
}

// ==========================================
// LOOP
// ==========================================
void loop() {
  // 1. Listen for Camera Updates
  server.handleClient(); 

  // 2. Read Weight
  if (scale.is_ready()) {
      float raw = scale.get_units(1); 
      if (raw < 0.001) raw = 0.0;
      weight_kg = raw;
      weight_g = weight_kg * 1000.0;
  }

  // 3. Auto Reset Display (Only label, not list)
  if (weight_g < WEIGHT_THRESHOLD && isItemOnScale) {
    isItemOnScale = false;
    detectedFruit = "Place Item";
    updateDisplay(); 
  }

  // 4. CHECK TARE BUTTON
  int tareReading = digitalRead(TARE_BUTTON);
  if (tareReading == LOW && lastTareButtonState == HIGH) {
     if ((millis() - lastDebounceTime) > debounceDelay) {
        scale.tare();
        detectedFruit = "Place Item";
        // Note: Taring does NOT clear the recipe list, just the scale
        updateDisplay();
        lastDebounceTime = millis();
     }
  }
  lastTareButtonState = tareReading;

  // 5. CHECK GENERATE BUTTON (Send to Gemini)
  int genReading = digitalRead(GEN_BUTTON);
  if (genReading == LOW && lastGenButtonState == HIGH) {
     if ((millis() - lastDebounceTime) > debounceDelay) {
        if (ingredientList.length() > 0) {
           lastIngredients = ingredientList;
           Serial.println("Generating Recipe for: " + lastIngredients);
           
           String finalPrompt = "Role: Expert Gourmet Chef. \n"
                             "Task: Create a DETAILED recipe using: [" + lastIngredients + "].\n"
                             "STRICT OUTPUT RULES:\n"
                             "1. Return ONLY raw HTML (starting with <h2>).\n"
                             "2. Include: Prep time, Cooking time, Servings.\n"
                             "Structure: <h2>Title</h2> <p class='desc'>...</p> <h3>Ingredients</h3> ... <h3>Instructions</h3> ...";
        
           askGemini(finalPrompt);
           
           // Clear list after sending
           ingredientList = ""; 
           updateDisplay();
        } else {
           Serial.println("List is empty! Scan items first.");
        }
        lastDebounceTime = millis();
     }
  }
  lastGenButtonState = genReading;

  // 6. CHECK FIREBASE REMIX (Every 5 seconds)
  static unsigned long lastCheck = 0;
  if (millis() - lastCheck > 5000) { 
    lastCheck = millis();
    if (WiFi.status() == WL_CONNECTED) {
       String remixRequest = readPromptFromFirebase();
       if (remixRequest.length() > 1) { 
          Serial.println("[Remix] Request: " + remixRequest);
          clearPrompt();
          if (lastIngredients.length() > 0) {
             String remixPrompt = "Role: Expert Chef. Context: Pantry has [" + lastIngredients + "]. User Request: '" + remixRequest + "'. Output: ONLY HTML.";
             askGemini(remixPrompt);
          } else {
             sendToFirebase("Scan ingredients first!");
          }
       }
    }
  }

  // 7. Refresh Display
  if (millis() - lastDisplayTime > displayInterval) {
      updateDisplay();
      lastDisplayTime = millis();
  }
  delay(10); 
}