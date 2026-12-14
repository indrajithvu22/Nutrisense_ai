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
const char* apiKey    = "AIzaSyD-zAgZSrwXrxWw6FG-8gPwa7UjeIaIxjk"; 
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
const float WEIGHT_THRESHOLD = 2.0; 

// Current State
String detectedFruit = "Place Item"; 
String ingredientList = "";          
Nutrition currentItemData = {0,0,0,0,0,0,0,0,0,0}; 

// Timers
unsigned long lastGlobalDebounce = 0;
unsigned long lastNavDebounce = 0;
const unsigned long debounceDelay = 250;

int displayPage = 0; // 0=Weight, 1-10=Nutrients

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
// 2. FETCH FROM GOOGLE SHEETS (FIXED)
// ==========================================
void fetchNutrition(String itemName) {
  if(WiFi.status() != WL_CONNECTED) return;
  
  // Show loading on OLED
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  centerText("Fetching...", 25, 2);
  display.setCursor(30, 45); display.setTextSize(1);
  display.print(itemName);
  display.display();

  WiFiClientSecure client;
  client.setInsecure(); // Ignore SSL certificate errors
  
  HTTPClient http;
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  
  String url = String(script_url) + "?item=" + itemName;
  
  if (http.begin(client, url)) {
      int httpCode = http.GET();
      
      if (httpCode == 200) {
        String payload = http.getString();
        
        // Use this line to debug if values still missing:
        Serial.println("JSON RECEIVED: " + payload); 
        
        JsonDocument doc;
        DeserializationError error = deserializeJson(doc, payload);

        if (!error) {
          // --- FIX START: Checking multiple keys for each nutrient ---
          // This ensures we catch the data whether Google sends "prot" or "protein"
          
          currentItemData.cal  = doc["cal"] | doc["calories"] | 0;
          currentItemData.prot = doc["prot"] | doc["protein"] | 0;
          currentItemData.carb = doc["carb"] | doc["carbohydrates"] | doc["carbs"] | 0;
          currentItemData.fat  = doc["fat"] | doc["total_fat"] | 0;
          currentItemData.fib  = doc["fib"] | doc["fiber"] | doc["dietary_fiber"] | 0;
          currentItemData.sug  = doc["sug"] | doc["sugar"] | doc["sugars"] | 0;
          currentItemData.vitc = doc["vitc"] | doc["vitamin_c"] | doc["vit_c"] | 0;
          currentItemData.vita = doc["vita"] | doc["vitamin_a"] | doc["vit_a"] | 0;
          currentItemData.calc = doc["calc"] | doc["calcium"] | 0;
          currentItemData.iron = doc["iron"] | doc["fe"] | 0;

          // --- FIX END ---
          
          Serial.println("Data updated for: " + itemName);
          Serial.print("Calories: "); Serial.println(currentItemData.cal);
          Serial.print("Protein: ");  Serial.println(currentItemData.prot);
          Serial.print("Carbs: ");    Serial.println(currentItemData.carb);
          
        } else {
          Serial.println("JSON Parse Error");
        }
      } else {
        Serial.println("HTTP Error: " + String(httpCode));
      }
      http.end();
  } else {
      Serial.println("Connection Failed");
  }
}

// ==========================================
// 3. SEND TO FIREBASE & AI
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

void askGemini(String user_prompt) {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  centerText("Cooking...", 25, 2);
  display.display();

  sendToFirebase("<div class='loading'>Chef AI is cooking...<br>Scanning " + detectedFruit + "</div>");
  
  WiFiClientSecure client; client.setInsecure(); client.setTimeout(30000); 
  HTTPClient https; https.setTimeout(30000);

  String url = "https://generativelanguage.googleapis.com/v1beta/models/gemini-2.5-flash-lite:generateContent?key=" + String(apiKey);
  
  if (https.begin(client, url)) {
    https.addHeader("Content-Type", "application/json");
    JsonDocument doc;
    doc["contents"][0]["parts"][0]["text"] = user_prompt;
    doc["safetySettings"][0]["category"] = "HARM_CATEGORY_DANGEROUS_CONTENT";
    doc["safetySettings"][0]["threshold"] = "BLOCK_ONLY_HIGH";

    String jsonPayload; serializeJson(doc, jsonPayload);
    int httpCode = https.POST(jsonPayload);

    if (httpCode == 200) {
      String response = https.getString();
      JsonDocument resDoc; deserializeJson(resDoc, response);
      String cleanAnswer = resDoc["candidates"][0]["content"]["parts"][0]["text"].as<String>();
      cleanAnswer.replace("```html", ""); cleanAnswer.replace("```", "");
      cleanAnswer.replace("\n", ""); cleanAnswer.replace("\"", "'"); 
      sendToFirebase(cleanAnswer);
      Serial.println("Recipe generated and sent.");
    } 
    https.end();
  }
}

// ==========================================
// 4. SERVER HANDLERS
// ==========================================
void handleUpdate() {
  if (server.hasArg("label")) {
    String incomingLabel = server.arg("label");
    Serial.println("CAM Detected: " + incomingLabel);

    if (incomingLabel != detectedFruit) {
       detectedFruit = incomingLabel; 
       fetchNutrition(detectedFruit); 
       
       if (ingredientList.length() > 0) ingredientList += ", ";
       ingredientList += detectedFruit;
       
       displayPage = 0; // Reset to weight page on new item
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
// 5. OLED DISPLAY
// ==========================================
void drawBigPage(String title, float value, String unit) {
  display.clearDisplay(); // Ensure screen is clear for new page
  
  // Header: Item Name
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print(detectedFruit); 
  display.drawLine(0, 10, 128, 10, SSD1306_WHITE);

  // Nutrient Title
  centerText(title, 15, 1);
  
  // Large Value (Calculated by weight)
  if (value >= 100) centerText(String(value, 0), 30, 3);
  else centerText(String(value, 1), 30, 3);

  // Unit
  centerText(unit, 55, 1);
  display.display();
}

void updateDisplay() {
  // If nothing is on scale, show Ready screen
  if (weight_g < WEIGHT_THRESHOLD) {
      display.clearDisplay();
      centerText("READY", 20, 2);
      centerText("Place Item", 45, 1);
      display.display();
      return;
  }

  // Calculate ratio based on weight
  // Data is per 100g. Factor = current_weight / 100.
  float factor = weight_g / 100.0;
  
  // Show pages based on Button Press
  switch(displayPage) {
    case 0: // MAIN WEIGHT PAGE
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

    // Nutrition Pages (Value * Factor)
    case 1: drawBigPage("CALORIES", currentItemData.cal * factor, "kcal"); break;
    case 2: drawBigPage("PROTEIN", currentItemData.prot * factor, "g"); break;
    case 3: drawBigPage("CARBS", currentItemData.carb * factor, "g"); break;
    case 4: drawBigPage("FAT", currentItemData.fat * factor, "g"); break;
    case 5: drawBigPage("FIBER", currentItemData.fib * factor, "g"); break;
    case 6: drawBigPage("SUGAR", currentItemData.sug * factor, "g"); break;
    case 7: drawBigPage("VIT C", currentItemData.vitc * factor, "mg"); break;
    case 8: drawBigPage("VIT A", currentItemData.vita * factor, "IU"); break;
    case 9: drawBigPage("CALCIUM", currentItemData.calc * factor, "mg"); break;
    case 10: drawBigPage("IRON", currentItemData.iron * factor, "mg"); break;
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
        displayPage = 0; // Reset to weight page
        
        display.clearDisplay();
        centerText("TARED!", 25, 2);
        display.display();
        delay(1000);
        lastGlobalDebounce = millis();
      }
  }

  // 3. Generate Recipe
  if (digitalRead(GEN_BUTTON) == LOW) {
      if ((millis() - lastGlobalDebounce) > debounceDelay) {
        if (ingredientList.length() > 0) {
           float factor = weight_g / 100.0;
           String finalPrompt = "Role: Nutritionist Chef. Ingredients: [" + ingredientList + "]. Task: Recipe in HTML.";
           askGemini(finalPrompt);
           ingredientList = ""; 
        }
        lastGlobalDebounce = millis();
      }
  }

  // 4. NEXT PAGE BUTTON (Pin 23)
  if (digitalRead(NEXT_BTN_PIN) == LOW) {
      if ((millis() - lastNavDebounce) > debounceDelay) {
         // Only switch pages if an item is actually detected/weighed
         if (weight_g > WEIGHT_THRESHOLD) {
             displayPage++;
             if (displayPage > 10) displayPage = 0; // Loop back to start
             Serial.println("Page: " + String(displayPage)); 
         } 
         lastNavDebounce = millis();
      }
  }

  updateDisplay(); 
  delay(10); 
}