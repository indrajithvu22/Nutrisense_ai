#include <WiFi.h>
#include <WebServer.h>

// --- CONFIGURATION ---
const char* ssid = "KFON indrajith";        // <--- CHANGE THIS
const char* password = "1234567890"; // <--- CHANGE THIS

WebServer server(80);

// This function runs when the Python script sends a label
void handleUpdate() {
  if (server.hasArg("label")) {
    String fruit = server.arg("label");
    
    // Print the result clearly
    Serial.println("-------------------------");
    Serial.print("DETECTED: ");
    Serial.println(fruit);
    Serial.println("-------------------------");

    // Example: Turn on an LED if it's an Apple
    // if (fruit == "Apple") { digitalWrite(2, HIGH); } 
    // else { digitalWrite(2, LOW); }
    
    server.send(200, "text/plain", "OK");
  } else {
    server.send(400, "text/plain", "Error: No label received");
  }
}

void setup() {
  Serial.begin(115200);
  
  // Connect to WiFi
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  
  Serial.println("");
  Serial.println("WiFi connected.");
  
  // --- IMPORTANT STEP ---
  // This prints the IP address you need for your Python script!
  Serial.print("Receiver IP Address: ");
  Serial.println(WiFi.localIP()); 

  // Start the server
  server.on("/update", handleUpdate);
  server.begin();
  Serial.println("Server started. Waiting for fruit data...");
}

void loop() {
  server.handleClient();
}