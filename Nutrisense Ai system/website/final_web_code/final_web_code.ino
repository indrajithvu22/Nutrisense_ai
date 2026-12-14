#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>

// ================= USER CONFIGURATION ================= //
const char* ssid     = "indrajith";      
const char* password = "1234567890"; 
const char* apiKey   = "AIzaSyD-zAgZSrwXrxWw6FG-8gPwa7UjeIaIxjk"; 

// --- FIREBASE CONFIGURATION ---
const char* db_url    = "https://nutrisense-ai-9014d-default-rtdb.asia-southeast1.firebasedatabase.app"; 
const char* db_secret = "W2cdXdq19zgPYj4t4roV7YMy1hvqjvrIevanWGkw"; 

const int BUTTON_PIN = 4; 

String ingredientList = "";
String lastIngredients = ""; 

unsigned long lastDebounceTime = 0;  
const unsigned long debounceDelay = 200; 
int lastButtonState = HIGH; 

// ==========================================
// FIREBASE HELPER FUNCTIONS
// ==========================================
void sendToFirebase(String htmlContent) {
  if(WiFi.status() != WL_CONNECTED) return;
  
  WiFiClientSecure client;
  client.setInsecure();
  
  HTTPClient http;
  // Use a reasonable timeout for sending data
  http.setTimeout(5000); 
  
  String url = String(db_url) + "/recipe/html.json?auth=" + String(db_secret);
  
  http.begin(client, url);
  http.addHeader("Content-Type", "application/json");
  
  // We send the HTML string directly (enclosed in quotes)
  int httpResponseCode = http.PUT(String("\"") + htmlContent + String("\""));
  
  if (httpResponseCode > 0) {
    Serial.print("Firebase Update: "); Serial.println(httpResponseCode);
  } else {
    Serial.print("Firebase Error: "); Serial.println(http.errorToString(httpResponseCode));
  }
  http.end();
}

String readPromptFromFirebase() {
  if(WiFi.status() != WL_CONNECTED) return "";
  
  WiFiClientSecure client;
  client.setInsecure();
  
  HTTPClient http;
  // IMPORTANT: Short timeout for checking prompt to prevent "Stuck" loop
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

// ==========================================
// GEMINI AI FUNCTION
// ==========================================
void askGemini(String user_prompt) {
  Serial.println("Contacting Chef AI...");
  sendToFirebase("<div class='loading-status'><b>Chef AI is cooking...</b><br>Analyzing ingredients...</div>");
  
  WiFiClientSecure client;
  client.setInsecure(); 
  // Keep AI timeout long (30s) because generation takes time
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
      
      // Cleanup for JSON safety
      cleanAnswer.replace("```html", "");
      cleanAnswer.replace("```", "");
      cleanAnswer.replace("\n", ""); 
      cleanAnswer.replace("\"", "'"); 
      
      Serial.println("Recipe Received! sending to App...");
      sendToFirebase(cleanAnswer);
    } else {
      Serial.print("AI Error: ");
      Serial.println(httpCode);
      sendToFirebase("<div class='loading-status'>Chef AI is busy. Please try again.</div>");
    }
    https.end();
  } else {
    Serial.println("Connection failed");
  }
}

// ==========================================
// SETUP & LOOP
// ==========================================
void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP); 
  
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println("\nConnected!");
  
  clearPrompt();
  sendToFirebase("System Online. Ready to scan.");
}

void loop() {
  // 1. LISTEN FOR INGREDIENTS
  if (Serial.available()) {
    String newIngredient = Serial.readStringUntil('\n');
    newIngredient.trim(); 
    if (newIngredient.length() > 0) {
      if (ingredientList.length() > 0) ingredientList += ", ";
      ingredientList += newIngredient;
      Serial.println("[Input] Added: " + newIngredient);
    }
  }

  // 2. PHYSICAL BUTTON
  int reading = digitalRead(BUTTON_PIN);
  if (reading == LOW && lastButtonState == HIGH) {
    if ((millis() - lastDebounceTime) > debounceDelay) {
      if (ingredientList.length() > 0) {
        lastIngredients = ingredientList; 
        Serial.println("[Button] Starting Recipe Generation...");
        
        // --- DETAILED PROMPT ---
        String finalPrompt = "Role: Expert Gourmet Chef. \n"
                             "Task: Create a DETAILED, delicious recipe using: [" + lastIngredients + "].\n"
                             "STRICT OUTPUT RULES:\n"
                             "1. Return ONLY raw HTML (starting with <h2>).\n"
                             "2. Include: Prep time, Cooking time, and Servings.\n"
                             "3. Description should be appetizing and detailed.\n"
                             "4. Instructions must be step-by-step and clear.\n"
                             "5. ADD A 'CHEF'S TIP' section at the end.\n"
                             "Structure: <h2>Title</h2> <p class='desc'>Rich Description...</p> <p><b>⏱ Time:</b> 20 mins | <b>👥 Serves:</b> 2</p> <h3>Ingredients</h3> <ul>...</ul> <h3>Instructions</h3> <ol>...</ol> <div class='tip-box'><b>💡 Chef's Tip:</b> ...</div>";
        
        askGemini(finalPrompt);
        ingredientList = ""; 
      } else {
        Serial.println("[Error] No ingredients scanned yet!");
      }
      lastDebounceTime = millis();
    }
  }
  lastButtonState = reading; 

  // 3. REMIX LOGIC (Optimized to prevent locking)
  static unsigned long lastCheck = 0;
  // CHANGED: Check every 5 seconds instead of 2 seconds to reduce lag
  if (millis() - lastCheck > 5000) { 
    lastCheck = millis();
    
    // Only check if we are not currently doing something else
    if (WiFi.status() == WL_CONNECTED) {
       String remixRequest = readPromptFromFirebase();
       
       if (remixRequest.length() > 1) { 
         Serial.println("[Remix] New request: " + remixRequest);
         clearPrompt();
  
         if (lastIngredients.length() > 0) {
           String remixPrompt = "Role: Expert Chef. \n" 
                                "Context: Pantry has [" + lastIngredients + "]. \n" 
                                "User Request: '" + remixRequest + "'. \n" 
                                "Instructions: Rewrite the recipe based on the request. Make it detailed.\n" 
                                "Output: Return ONLY raw HTML. Start with <h2>.";
           askGemini(remixPrompt);
         } else {
            sendToFirebase("Please scan ingredients first!");
         }
       }
    }
  }
  
  // Small delay to prevent CPU overheating
  delay(10); 
}