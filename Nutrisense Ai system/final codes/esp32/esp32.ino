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

// --- API KEYS ---
const char* apiKey    = "AIzaSyBe9o5SrDuLOfV0yhrjKXoJsQqOuoLdQIw"; 
const char* db_url    = "https://nutrisense-ai-9014d-default-rtdb.asia-southeast1.firebasedatabase.app"; 
const char* db_secret = "W2cdXdq19zgPYj4t4roV7YMy1hvqjvrIevanWGkw"; 

// --- GOOGLE SCRIPT URL ---
const char* script_url = "https://script.google.com/macros/s/AKfycbxviPOkv7PCGhRO1WzNDP4FDXmv4Yd9makwGpPUzj___3wyLUONsbSgVJjrr5x_absS/exec"; 

// ================= PINS =================
#define DOUT_PIN 18       
#define CLK_PIN 5         
#define TARE_BUTTON 15    
#define GEN_BUTTON 4      
#define NEXT_BTN_PIN 23   

// ================= OLED SETUP =================
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_ADDR 0x3C
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// ================= DATA STRUCTURES =================
struct Nutrition {
  float cal;  float prot; float carb; float fat;
  float fib;  float sug;  float vitc; float vita;
  float calc; float iron;
};

// ================= GLOBAL OBJECTS =================
WebServer server(80);
HX711 scale;

// ================= VARIABLES =================
float calibration_factor = 416373.0; 
float weight_kg = 0.0;
float weight_g = 0.0;
const float WEIGHT_THRESHOLD = 10.0; 

// Current State
String detectedFruit = "Place Item"; 
String ingredientList = "";          
String lastIngredients = ""; // BACKUP for remixing
Nutrition currentItemData = {0,0,0,0,0,0,0,0,0,0}; 

// Timers
unsigned long lastGlobalDebounce = 0;
unsigned long lastNavDebounce = 0;
unsigned long lastRemixCheck = 0; // Timer for checking website
const unsigned long debounceDelay = 250;

int displayPage = 0; 

// ==========================================
// 1. HELPER: CENTER TEXT FUNCTION
// ==========================================
void centerText(String text, int y, int size) {
  int16_t x1, y1;
  uint16_t w, h;
  display.setTextSize(size);
  display.getTextBounds(text, 0, 0, &x1, &y1, &w, &h);
  int x = (SCREEN_WIDTH - w) / 2;
  display.setCursor(x, y);
  display.print(text);
}

// ==========================================
// 2. FETCH FROM GOOGLE SHEETS
// ==========================================
void fetchNutrition(String itemName) {
  if(WiFi.status() != WL_CONNECTED) return;
  
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  centerText("Fetching...", 25, 2);
  display.setCursor(30, 45); display.setTextSize(1);
  display.print(itemName);
  display.display();

  WiFiClientSecure client;
  client.setInsecure(); 
  
  HTTPClient http;
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(15000); 
  
  String url = String(script_url) + "?item=" + itemName;
  
  if (http.begin(client, url)) {
      int httpCode = http.GET();
      if (httpCode == 200) {
        String payload = http.getString();
        JsonDocument doc;
        DeserializationError error = deserializeJson(doc, payload);

        if (!error) {
          currentItemData.cal  = doc["cal"].as<float>();
          currentItemData.prot = doc["prot"].as<float>();
          currentItemData.carb = doc["carb"].as<float>();
          currentItemData.fat  = doc["fat"].as<float>();
          currentItemData.fib  = doc["fib"].as<float>();
          currentItemData.sug  = doc["sug"].as<float>();
          currentItemData.vitc = doc["vitc"].as<float>();
          currentItemData.vita = doc["vita"].as<float>();
          currentItemData.calc = doc["calc"].as<float>();
          currentItemData.iron = doc["iron"].as<float>();
          Serial.println("Data updated for: " + itemName);
        }
      } 
      http.end();
  }
}

// ==========================================
// 3. FIREBASE HELPERS
// ==========================================
void sendToFirebase(String htmlContent) {
  if(WiFi.status() != WL_CONNECTED) return;
  WiFiClientSecure client; client.setInsecure();
  HTTPClient http;
  String url = String(db_url) + "/recipe/html.json?auth=" + String(db_secret);
  http.begin(client, url);
  http.PUT(String("\"") + htmlContent + String("\""));
  http.end();
}

// Check if user typed something in the "prompt" box on website
String readPromptFromFirebase() {
  if(WiFi.status() != WL_CONNECTED) return "";
  WiFiClientSecure client; client.setInsecure();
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

// Clear the prompt after we use it so we don't loop
void clearPrompt() {
  if(WiFi.status() != WL_CONNECTED) return;
  WiFiClientSecure client; client.setInsecure();
  HTTPClient http;
  String url = String(db_url) + "/recipe/prompt.json?auth=" + String(db_secret);
  http.begin(client, url);
  http.PUT("\"\""); 
  http.end();
}

// ==========================================
// 4. ASK GEMINI (MEMORY OPTIMIZED)
// ==========================================
void askGemini(String user_prompt) {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  centerText("Cooking...", 25, 2);
  display.display();

  Serial.println("--- AI Request Started ---");

  // Notify Website
  sendToFirebase("<div class='loading'>Chef AI is cooking...<br>Ingredients: " + ingredientList + "</div>");
  
  WiFiClientSecure client; 
  client.setInsecure(); 
  client.setTimeout(40000); 
  
  HTTPClient https; 
  https.setTimeout(40000);

  // Using 1.5 Flash (Most Reliable)
  String url = "https://generativelanguage.googleapis.com/v1beta/models/gemini-2.5-flash-lite:generateContent?key=" + String(apiKey);
  
  if (https.begin(client, url)) {
    https.addHeader("Content-Type", "application/json");

    JsonDocument doc;
    // Add strict rules to prompt to save memory
    String optimizedPrompt = user_prompt + " Keep it short (under 200 words). Return HTML only. No markdown.";
    
    doc["contents"][0]["parts"][0]["text"] = optimizedPrompt;
    doc["safetySettings"][0]["category"] = "HARM_CATEGORY_DANGEROUS_CONTENT";
    doc["safetySettings"][0]["threshold"] = "BLOCK_ONLY_HIGH";

    String jsonPayload; serializeJson(doc, jsonPayload);
    
    Serial.println("Sending to Google...");
    int httpCode = https.POST(jsonPayload);

    if (httpCode == 200) {
      Serial.println("Response received! Parsing...");
      String response = https.getString();
      
      // Filter JSON to save memory
      JsonDocument filter;
      filter["candidates"][0]["content"]["parts"][0]["text"] = true;
      
      JsonDocument resDoc; 
      DeserializationError error = deserializeJson(resDoc, response, DeserializationOption::Filter(filter));
      
      if (!error) {
        String cleanAnswer = resDoc["candidates"][0]["content"]["parts"][0]["text"].as<String>();
        
        cleanAnswer.replace("```html", ""); 
        cleanAnswer.replace("```", "");
        cleanAnswer.replace("\n", ""); 
        cleanAnswer.replace("\"", "'"); 
        
        Serial.println("Sending Recipe to Firebase...");
        sendToFirebase(cleanAnswer);
        Serial.println("Success!");
        
        display.clearDisplay();
        centerText("DONE!", 25, 2);
        display.display();
        
      } else {
        Serial.print("JSON Error: "); Serial.println(error.c_str());
        sendToFirebase("<h3>Error: Recipe too complex for device memory.</h3>");
      }
    } else {
      Serial.print("API Error: "); Serial.println(httpCode);
      sendToFirebase("<h3>Error: API Code " + String(httpCode) + "</h3>");
    }
    https.end();
  } else {
    Serial.println("Connection Failed");
    sendToFirebase("<h3>Error: Connection failed.</h3>");
  }
}

// ==========================================
// 5. SERVER HANDLERS
// ==========================================
void handleUpdate() {
  if (server.hasArg("label")) {
    String incomingLabel = server.arg("label");
    
    if (incomingLabel != detectedFruit) {
       detectedFruit = incomingLabel; 
       fetchNutrition(detectedFruit); 
       displayPage = 0; 
    }

    if (weight_g > WEIGHT_THRESHOLD) { 
       if (ingredientList.indexOf(detectedFruit) == -1) {
          if (ingredientList.length() > 0) ingredientList += ", ";
          ingredientList += detectedFruit + ":" + String(weight_g, 0) + "g";
          
          Serial.println("Added: " + ingredientList);
          display.clearDisplay();
          centerText("ADDED!", 20, 2);
          centerText(detectedFruit, 45, 1);
          display.display();
          delay(500); 
       }
    }
    server.send(200, "text/plain", "OK");
  } else {
    server.send(400, "text/plain", "Error");
  }
}

void handleStatus() {
  if (weight_g > WEIGHT_THRESHOLD) server.send(200, "text/plain", "1"); 
  else server.send(200, "text/plain", "0");
}

// ==========================================
// 6. OLED DISPLAY
// ==========================================
void drawBigPage(String title, float value, String unit) {
  display.clearDisplay(); 
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print(detectedFruit); 
  display.drawLine(0, 10, 128, 10, SSD1306_WHITE);
  centerText(title, 15, 1);
  
  if (value >= 100) centerText(String(value, 0), 30, 3);
  else centerText(String(value, 1), 30, 3);

  centerText(unit, 55, 1);
  display.display();
}

void updateDisplay() {
  if (weight_g < WEIGHT_THRESHOLD) {
      display.clearDisplay();
      centerText("READY", 20, 2);
      centerText("Place Item", 45, 1);
      display.display();
      return;
  }

  float factor = weight_g / 100.0;
  
  switch(displayPage) {
    case 0: 
      display.clearDisplay();
      display.setTextSize(1);
      display.setCursor(0,0);
      display.print(detectedFruit);
      display.drawLine(0, 10, 128, 10, SSD1306_WHITE);
      centerText("WEIGHT", 15, 1);
      centerText(String(weight_g, 0), 30, 3);
      centerText("GRAMS", 55, 1);
      display.display();
      break;
    // ... Nutrition pages ...
    case 1: drawBigPage("CALORIES", currentItemData.cal * factor, "kcal"); break;
    case 2: drawBigPage("PROTEIN", currentItemData.prot * factor, "g"); break;
    case 3: drawBigPage("CARBS", currentItemData.carb * factor, "g"); break;
    case 4: drawBigPage("FAT", currentItemData.fat * factor, "g"); break;
  }
}

// ==========================================
// SETUP
// ==========================================
void setup() {
  Serial.begin(115200);
  pinMode(TARE_BUTTON, INPUT_PULLUP);
  pinMode(GEN_BUTTON, INPUT_PULLUP);
  pinMode(NEXT_BTN_PIN, INPUT_PULLUP);
  
  Wire.begin(21, 22);

  if(!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    Serial.println(F("SSD1306 failed"));
    for(;;); 
  }
  
  display.clearDisplay();
  centerText("NutriSense", 20, 2);
  centerText("Starting...", 45, 1);
  display.display();

  scale.begin(DOUT_PIN, CLK_PIN);
  scale.set_scale(calibration_factor);
  scale.tare();

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) delay(500);

  Serial.println("\nSystem Online.");
  Serial.println(WiFi.localIP());
  
  // Clear any old prompt on startup
  clearPrompt();

  server.on("/update", handleUpdate);
  server.on("/status", handleStatus);
  server.begin();
  
  sendToFirebase("System Ready.");
}

// ==========================================
// LOOP
// ==========================================
void loop() {
  server.handleClient(); 

  // 1. Read Weight
  if (scale.is_ready()) {
      float raw = scale.get_units(1); 
      if (raw < 0.001) raw = 0.0;
      weight_kg = raw;
      weight_g = weight_kg * 1000.0;
  }

  // 2. Tare
  if (digitalRead(TARE_BUTTON) == LOW) {
      if ((millis() - lastGlobalDebounce) > debounceDelay) {
        scale.tare();
        detectedFruit = "Place Item";
        currentItemData = {0,0,0,0,0,0,0,0,0,0};
        
        // Clear ingredients BUT keep lastIngredients (backup) 
        // in case user wants to remix the previous recipe even after taring
        ingredientList = ""; 
        
        displayPage = 0; 
        
        display.clearDisplay();
        centerText("RESET!", 25, 2);
        display.display();
        delay(1000);
        lastGlobalDebounce = millis();
      }
  }

  // 3. Generate Recipe (Button Press)
  if (digitalRead(GEN_BUTTON) == LOW) {
      if ((millis() - lastGlobalDebounce) > debounceDelay) {
        if (ingredientList.length() > 0) {
           Serial.println("Gen Recipe: " + ingredientList);
           
           // SAVE to backup for remixing
           lastIngredients = ingredientList;

           String finalPrompt = "Role: Nutritionist Chef. Create a healthy recipe using: [" + ingredientList + "].";
           askGemini(finalPrompt);
        } else {
           display.clearDisplay();
           centerText("No Items!", 25, 2);
           display.display();
           delay(1000);
        }
        lastGlobalDebounce = millis();
      }
  }

  // 4. CHECK FOR REMIX (Website Request)
  if (millis() - lastRemixCheck > 5000) { // Check every 5 seconds
     lastRemixCheck = millis();
     
     // Only check if we are not busy
     String remixRequest = readPromptFromFirebase();
     
     if (remixRequest.length() > 1) {
        Serial.println("Website Request: " + remixRequest);
        clearPrompt(); // Delete request so we don't repeat it

        if (lastIngredients.length() > 0) {
           // Display 'Remixing' on OLED
           display.clearDisplay();
           centerText("REMIXING...", 25, 2);
           display.display();
           
           String remixPrompt = "Role: Chef. Ingredients: [" + lastIngredients + "]. User Request: " + remixRequest + ". Rewrite the recipe accordingly.";
           askGemini(remixPrompt);
        } else {
           sendToFirebase("<h3>Error: No ingredients scanned yet! Scan items first.</h3>");
        }
     }
  }

  // 5. NEXT PAGE
  if (digitalRead(NEXT_BTN_PIN) == LOW) {
      if ((millis() - lastNavDebounce) > debounceDelay) {
         if (weight_g > WEIGHT_THRESHOLD) {
             displayPage++;
             if (displayPage > 4) displayPage = 0; // Shortened loop for brevity
         } 
         lastNavDebounce = millis();
      }
  }

  updateDisplay(); 
  delay(10); 
}