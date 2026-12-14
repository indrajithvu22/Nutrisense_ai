#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>

// ================= USER CONFIGURATION ================= //
const char* ssid     = "KFON indrajith";     
const char* password = "1234567890"; 
const char* apiKey   = "AIzaSyCdzC9Vi5G8QOh_Hp5TkdvfL2ePk-RZ3AY"; // PASTE NEW KEY HERE

// Hardware Config
const int BUTTON_PIN = 4; 
// ====================================================== //

String ingredientList = "";
unsigned long lastDebounceTime = 0;  
unsigned long debounceDelay = 50;    

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP); 

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    Serial.print(".");
    delay(500);
  }
  Serial.println("\nConnected! IP: " + WiFi.localIP().toString());

  Serial.println("==================================================");
  Serial.println(" RECIPE GENERATOR READY");
  Serial.println(" 1. Type ingredients & Press Enter");
  Serial.println(" 2. Press BUTTON to generate recipe.");
  Serial.println("==================================================");
}

void loop() {
  // 1. Listen for Serial Input
  if (Serial.available()) {
    String newIngredient = Serial.readStringUntil('\n');
    newIngredient.trim(); 
    
    if (newIngredient.length() > 0) {
      if (ingredientList.length() > 0) {
        ingredientList += ", ";
      }
      ingredientList += newIngredient;
      Serial.print("Added. Current List: [ ");
      Serial.print(ingredientList);
      Serial.println(" ]");
    }
  }

  // 2. Listen for Button Press
  if (digitalRead(BUTTON_PIN) == LOW) {
    if ((millis() - lastDebounceTime) > debounceDelay) {
      
      if (ingredientList.length() > 0) {
        Serial.println("\nButton Pressed! Wait for Recipe....");
        
        // --- CHANGED SECTION: BETTER PROMPT ENGINEERING ---
        String finalPrompt = "Create a recipe using: " + ingredientList + 
                             ". RULES: " +
                             "1. Give 4 clear steps. Include details like texture (e.g. 'until golden') or heat level. " +
                             "2. Do NOT write long paragraphs. Keep sentences short. " +
                             "3. Format as: 'Title', 'Steps', 'Chef's Tip'. " +
                             "4. Total response must be under 150 words.";
        
        askGemini(finalPrompt);
        
        ingredientList = ""; 
        Serial.println("\nList cleared. Ready for new ingredients!");
      } else {
        Serial.println("List is empty! Add ingredients first.");
      }
      lastDebounceTime = millis();
    }
  }
}

void askGemini(String user_prompt) {
  WiFiClientSecure client;
  client.setInsecure(); 
  client.setTimeout(30000); 

  HTTPClient https;
  https.setTimeout(30000);

  // Using Flash Lite for speed
  String url = "https://generativelanguage.googleapis.com/v1beta/models/gemini-2.5-flash-lite:generateContent?key=" + String(apiKey);

  if (https.begin(client, url)) {
    https.addHeader("Content-Type", "application/json");

    JsonDocument doc;
    JsonObject contents = doc["contents"].add<JsonObject>();
    JsonObject parts = contents["parts"].add<JsonObject>();
    parts["text"] = user_prompt;

    String jsonPayload;
    serializeJson(doc, jsonPayload);

    int httpCode = https.POST(jsonPayload);

    if (httpCode == 200) {
      String response = https.getString();
      
      // Filter response
      JsonDocument filter;
      filter["candidates"][0]["content"]["parts"][0]["text"] = true;
      
      JsonDocument resDoc;
      DeserializationError error = deserializeJson(resDoc, response, DeserializationOption::Filter(filter));

      if (!error) {
        const char* answer = resDoc["candidates"][0]["content"]["parts"][0]["text"];
        Serial.println("\n---------------- RECIPE ----------------");
        Serial.println(answer);
        Serial.println("----------------------------------------\n");
      } else {
        Serial.println("JSON Parsing Error");
      }
    } else {
      Serial.printf("Error Code: %d\n", httpCode);
      Serial.println(https.getString());
    }
    https.end();
  } else {
    Serial.println("Connection failed!");
  }
}