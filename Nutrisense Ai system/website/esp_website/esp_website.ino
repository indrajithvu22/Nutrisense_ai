#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>

// ================= USER CONFIGURATION ================= //
const char* ssid     = "KFON indrajith";      
const char* password = "1234567890"; 
const char* apiKey   = "AIzaSyCdzC9Vi5G8QOh_Hp5TkdvfL2ePk-RZ3AY"; 

// Hardware Config
const int BUTTON_PIN = 4; 

// --- STATIC IP CONFIGURATION (The "Permanent Address") ---
// We are forcing the IP to be .200 so it doesn't conflict with your phone
IPAddress local_IP(192, 168, 1, 200);
IPAddress gateway(192, 168, 1, 1);    // Most routers are 192.168.1.1
IPAddress subnet(255, 255, 255, 0);
IPAddress primaryDNS(8, 8, 8, 8);     // Google DNS
IPAddress secondaryDNS(8, 8, 4, 4);
// ====================================================== //

WebServer server(80);
String ingredientList = "";
String currentRecipe = "Waiting for ingredients...<br><span style='font-size:0.8em; opacity:0.7'>Type in Serial Monitor, then press Button.</span>";
unsigned long lastDebounceTime = 0;  
const unsigned long debounceDelay = 200; 

// ==========================================
// WEBPAGE (MOVING BACKGROUND)
// ==========================================
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta charset="UTF-8"> 
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>Smart Kitchen AI</title>
  <link href="https://fonts.googleapis.com/css2?family=Poppins:wght@300;400;600&family=Playfair+Display:wght@700&display=swap" rel="stylesheet">
  <style>
    /* 1. MOVING BACKGROUND */
    body {
      font-family: 'Poppins', sans-serif;
      margin: 0;
      min-height: 100vh;
      display: flex;
      align-items: center;
      justify-content: center;
      /* Elegant Color Shift */
      background: linear-gradient(-45deg, #ff9a9e, #fad0c4, #fad0c4, #a18cd1);
      background-size: 400% 400%;
      animation: gradientBG 15s ease infinite;
      color: #333;
    }

    @keyframes gradientBG {
      0% { background-position: 0% 50%; }
      50% { background-position: 100% 50%; }
      100% { background-position: 0% 50%; }
    }

    /* 2. MAIN CARD */
    .card {
      background: rgba(255, 255, 255, 0.90); 
      backdrop-filter: blur(15px);           
      -webkit-backdrop-filter: blur(15px);
      border-radius: 24px;
      padding: 30px;
      width: 90%;
      max-width: 600px;
      box-shadow: 0 10px 40px rgba(0,0,0,0.15);
      border: 1px solid rgba(255, 255, 255, 0.5);
      text-align: center;
      max-height: 90vh;
      display: flex;
      flex-direction: column;
    }

    /* 3. RECIPE FORMATTING */
    .recipe-content {
      margin-top: 10px;
      text-align: left;
      overflow-y: auto;
      padding-right: 10px;
      scrollbar-width: thin;
    }

    /* Typography */
    .recipe-content h2 {
      font-family: 'Playfair Display', serif;
      color: #d35400;
      font-size: 2rem;
      text-align: center;
      margin-bottom: 5px;
      margin-top: 0;
    }

    .desc {
      text-align: center;
      color: #666;
      font-style: italic;
      margin-bottom: 25px;
      font-size: 0.95rem;
    }

    .recipe-content h3 {
      background: #fdf2e9;
      color: #e67e22;
      padding: 8px 15px;
      border-radius: 20px;
      display: inline-block;
      margin-top: 20px;
      font-size: 1.1rem;
      border-left: 4px solid #e67e22;
    }

    /* Lists (No Bullets) */
    .recipe-content ul {
      list-style-type: none; 
      padding: 0;
      margin: 10px 0;
    }
    
    .recipe-content ul li {
      padding: 12px 15px;
      margin-bottom: 8px;
      background: #f8f9fa; 
      border-radius: 8px;
      border-left: 4px solid #ddd;
      display: block;
      font-size: 0.95rem;
    }

    .recipe-content ol {
      padding-left: 20px;
    }
    .recipe-content ol li {
      margin-bottom: 12px;
      line-height: 1.6;
    }

    /* Tip Box */
    .tip-box {
      margin-top: 30px;
      background: #fff8e1;
      border: 1px solid #ffe082;
      padding: 15px;
      border-radius: 12px;
      color: #795548;
      font-size: 0.95rem;
      display: flex;
      align-items: flex-start;
    }
    .tip-icon { font-size: 1.5rem; margin-right: 10px; }

    /* Loading Status */
    .loading-status {
      color: #888;
      font-style: italic;
      font-weight: 500;
      padding: 20px;
    }

  </style>
</head>
<body>

  <div class="card">
    <h1 style="border-bottom:none; margin-bottom:10px;">Chef AI</h1>
    
    <div id="recipe-text" class="recipe-content">
      Connecting to Kitchen Server...
    </div>
  </div>

  <script>
    let lastText = "";

    setInterval(function() {
      fetch('/getRecipe')
        .then(response => response.text())
        .then(data => {
          const textField = document.getElementById("recipe-text");
          
          if (data !== lastText) {
             textField.innerHTML = data;
             lastText = data;
          }
        })
        .catch(error => console.log(error));
    }, 1000); 
  </script>

</body>
</html>
)rawliteral";

// ==========================================
// C++ FUNCTIONS
// ==========================================

void handleRoot() {
  server.send(200, "text/html", index_html);
}

void handleGetRecipe() {
  server.send(200, "text/plain", currentRecipe);
}

void askGemini(String user_prompt) {
  // Simple static message while loading
  currentRecipe = "<div class='loading-status'>Generative AI is thinking...<br>(Please wait)</div>"; 
  
  WiFiClientSecure client;
  client.setInsecure(); 
  client.setTimeout(30000); 

  HTTPClient https;
  https.setTimeout(30000);

  String url = "https://generativelanguage.googleapis.com/v1beta/models/gemini-2.5-flash-lite:generateContent?key=" + String(apiKey);

  Serial.println("Sending request to Gemini...");
  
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
      JsonDocument resDoc;
      DeserializationError error = deserializeJson(resDoc, response);

      if (!error) {
        const char* answerText = resDoc["candidates"][0]["content"]["parts"][0]["text"];
        
        // --- CLEANUP: Remove ```html and ``` automatically ---
        String cleanAnswer = String(answerText);
        cleanAnswer.replace("```html", "");
        cleanAnswer.replace("```", "");
        
        Serial.println("\n--- RECIPE GENERATED ---");
        currentRecipe = cleanAnswer;
      } else {
        Serial.println("JSON Parsing Error");
        currentRecipe = "Error: Could not parse AI response.";
      }
    } else {
      Serial.printf("Error Code: %d\n", httpCode);
      currentRecipe = "Error: API connection failed (" + String(httpCode) + ")";
    }
    https.end();
  } else {
    currentRecipe = "Error: WiFi Connection Failed.";
  }
}

// ==========================================
// SETUP & LOOP
// ==========================================
void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP); 

  // --- CONFIGURING STATIC IP ---
  if (!WiFi.config(local_IP, gateway, subnet, primaryDNS, secondaryDNS)) {
    Serial.println("STA Failed to configure");
  }

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  
  Serial.println("\nConnected!");
  Serial.print("Use this URL for your QR Code: http://");
  Serial.println(WiFi.localIP()); 
  
  server.on("/", handleRoot);
  server.on("/getRecipe", handleGetRecipe);
  server.begin();
}

void loop() {
  server.handleClient();

  if (Serial.available()) {
    String newIngredient = Serial.readStringUntil('\n');
    newIngredient.trim(); 
    if (newIngredient.length() > 0) {
      if (ingredientList.length() > 0) ingredientList += ", ";
      ingredientList += newIngredient;
      Serial.println("Added: " + newIngredient);
    }
  }

  if (digitalRead(BUTTON_PIN) == LOW) {
    if ((millis() - lastDebounceTime) > debounceDelay) {
      if (ingredientList.length() > 0) {
        Serial.println("Sending to AI...");
        
        // --- PROMPT (Clean HTML, No Bullets, No Markdown) ---
        String finalPrompt = "Act as a professional Chef. Create a recipe using: " + ingredientList + 
                             ". \n\nIMPORTANT: Return raw HTML only. Do NOT use markdown code blocks (```html). " +
                             "Use these requirements:" +
                             "1. The Title should be in <h2> tags." +
                             "2. The Description should be in <p class='desc'> tags." +
                             "3. Use <h3>Ingredients</h3> followed by a <ul> list. " +
                             "   CRITICAL: Inside the <li> tags, write ONLY the text. Do NOT use bullet points (•), dashes, or numbering." +
                             "4. Use <h3>Instructions</h3> followed by an <ol> list." +
                             "5. Put the Chef's Secret Tip in a <div class='tip-box'><span class='tip-icon'>💡</span> ...tip text...</div>." +
                             "Keep it concise.";
        
        askGemini(finalPrompt);
        ingredientList = ""; 
      }
      lastDebounceTime = millis();
    }
  }
}