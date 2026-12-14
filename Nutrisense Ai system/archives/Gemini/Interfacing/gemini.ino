#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>

// ================= USER CONFIGURATION ================= //
const char* ssid     = "KFON indrajith";     
const char* password = "1234567890"; // Put your real password back!
const char* apiKey   = "AIzaSyCdzC9Vi5G8QOh_Hp5TkdvfL2ePk-RZ3AY";       // Put your real API Key back!

// COMMAND: Asking a simple question
String prompt = "nutritional values of Apple in 100g ";
// ====================================================== //

void setup() {
  Serial.begin(115200);
  
  // 1. Connect to WiFi
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    Serial.print(".");
    delay(500);
  }
  Serial.println("\nConnected! IP: " + WiFi.localIP().toString());

  // 2. Send request
  askGemini(prompt);
}

void loop() {
  // Empty loop
}

void askGemini(String user_prompt) {
  WiFiClientSecure client;
  client.setInsecure(); // Skip SSL verification
  
  // *** CRITICAL FIX 1: Increase Timeout to 30 seconds ***
  // This prevents Error -11 when the model takes time to "think"
  client.setTimeout(30000); 

  HTTPClient https;
  // Increase HTTPClient timeout as well (in milliseconds)
  https.setTimeout(30000);

  // *** CRITICAL FIX 2: Use 'gemini-2.5-flash-lite' ***
  // This model is faster and less likely to timeout on ESP32
  String url = "https://generativelanguage.googleapis.com/v1beta/models/gemini-2.5-flash-lite:generateContent?key=" + String(apiKey);

  Serial.println("Sending request to Gemini 2.5 Flash Lite...");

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
      
      // Parse response
      JsonDocument filter;
      filter["candidates"][0]["content"]["parts"][0]["text"] = true;
      
      JsonDocument resDoc;
      DeserializationError error = deserializeJson(resDoc, response, DeserializationOption::Filter(filter));

      if (!error) {
        const char* answer = resDoc["candidates"][0]["content"]["parts"][0]["text"];
        Serial.println("---------------------------------------");
        Serial.println("GEMINI SAYS:");
        Serial.println(answer);
        Serial.println("---------------------------------------");
      } else {
        Serial.println("JSON Parsing Error");
        Serial.println(response);
      }
    } else {
      Serial.printf("Error Code: %d\n", httpCode);
      Serial.println("Server Response: " + https.getString());
    }
    https.end();
  } else {
    Serial.println("Connection failed!");
  }
}