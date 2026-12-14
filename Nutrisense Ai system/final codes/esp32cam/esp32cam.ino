#include <WiFi.h>
#include <WiFiClientSecure.h> 
#include <HTTPClient.h>      
#include "esp_camera.h"

// ================= CONFIGURATION =================
const char* ssid = "indrajith";         
const char* password = "1234567890";         

// Ngrok (AI Processing)
const char* ngrok_host = "noncivilized-dot-multinucleolated.ngrok-free.dev"; 
const int ngrok_port = 443; 

// Scale (Receiver) IP
const char* receiver_ip = "10.126.68.3";   
const int receiver_port = 80;

// ================= LOGIC VARIABLES =================
String currentLabel = "";       
int repetitionCount = 0;        
bool itemProcessed = false;  // <--- LOCK FLAG

// Camera Pins (AI Thinker Model)
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

void setup() {
  Serial.begin(115200);
  WiFi.begin(ssid, password);
  
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi Connected!");

  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sscb_sda = SIOD_GPIO_NUM;
  config.pin_sscb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size = FRAMESIZE_QVGA; 
  config.jpeg_quality = 20;           
  config.fb_count = 1;
  
  if(esp_camera_init(&config) != ESP_OK){
    Serial.println("Camera Init Failed");
    return;
  }
}

// 1. Function to check if Scale has weight (MODIFIED for 3 states)
// Returns: 1 (Weight Present), 0 (Empty), -1 (Network Error)
int checkScaleStatus() {
  if(WiFi.status() != WL_CONNECTED) return -1;

  HTTPClient http;
  String url = "http://" + String(receiver_ip) + ":" + String(receiver_port) + "/status";
  
  http.begin(url);
  int httpCode = http.GET();
  
  int status = -1; // Default to error
  if (httpCode == 200) {
    String payload = http.getString();
    // Assuming "1" in payload means weight is detected
    if (payload.indexOf("1") >= 0) {
      status = 1;
    } else {
      status = 0;
    }
  } else {
    Serial.println("Error reading scale. HTTP Code: " + String(httpCode));
  }
  
  http.end();
  return status;
}

// 2. Function to send final result to Scale
void sendToReceiver(String fruitLabel) {
  WiFiClient localClient;
  if (localClient.connect(receiver_ip, receiver_port)) {
    localClient.print(String("GET /update?label=") + fruitLabel + " HTTP/1.1\r\n" +
                      "Host: " + receiver_ip + "\r\n" +
                      "Connection: close\r\n\r\n");
    localClient.stop();
    Serial.println(" -> SENT TO SCALE: " + fruitLabel);
  }
}

void loop() {
  // === STEP 1: CHECK SCALE STATUS ===
  int scaleStatus = checkScaleStatus();

  if (scaleStatus == 1) { 
    // === WEIGHT PRESENT ===
    
    // === LOCK CHECK ===
    // If we already finished this item, DO NOT detect again.
    if (itemProcessed) {
      Serial.println("Item finished. Please remove weight.");
      delay(1000); 
      return; // Skip the rest of the loop
    }

    // === START DETECTION ===
    Serial.println("Weight Detected! Capturing...");
    
    camera_fb_t * fb = esp_camera_fb_get();
    if(!fb) {
      Serial.println("Camera capture failed");
      delay(1000);
      return;
    }

    WiFiClientSecure client;
    client.setInsecure(); 

    if (client.connect(ngrok_host, ngrok_port)) {
      String head = "--RandomBoundary\r\nContent-Disposition: form-data; name=\"imageFile\"; filename=\"capture.jpg\"\r\nContent-Type: image/jpeg\r\n\r\n";
      String tail = "\r\n--RandomBoundary--\r\n";
      uint32_t totalLen = fb->len + head.length() + tail.length();
    
      client.println("POST /upload HTTP/1.1");
      client.println("Host: " + String(ngrok_host));
      client.println("Content-Length: " + String(totalLen));
      client.println("Content-Type: multipart/form-data; boundary=RandomBoundary");
      client.println();
      client.print(head);
      
      uint8_t *fbBuf = fb->buf;
      size_t fbLen = fb->len;
      for (size_t n=0; n<fbLen; n=n+1024) {
        if (n+1024 < fbLen) client.write(fbBuf, 1024);
        else client.write(fbBuf, fbLen%1024);
        fbBuf += 1024;
      }   
      client.print(tail);
      
      // Read Response
      String rawLine = "";
      unsigned long timeout = millis();
      while (client.connected() && millis() - timeout < 5000) {
        if (client.available()) {
          String line = client.readStringUntil('\n');
          if (line == "\r") {
             rawLine = client.readStringUntil('\n'); 
             break;
          }
        }
      }
      client.stop();
      
      rawLine.trim();
      if (rawLine.length() > 0) {
        String cleanName = rawLine;
        int splitIndex = rawLine.indexOf(':');
        if (splitIndex > 0) cleanName = rawLine.substring(0, splitIndex);
        cleanName.trim();

        Serial.print("Detected: " + cleanName);

        // Verification Logic
        if (cleanName == currentLabel) {
           repetitionCount++; 
        } else {
           currentLabel = cleanName;
           repetitionCount = 1;
        }

        Serial.println(" [Count: " + String(repetitionCount) + "/3]");

        // === ACTION TRIGGER ===
        if (repetitionCount >= 3) {
           // 1. Send data
           sendToReceiver(cleanName);
           
           // 2. LOCK THE PROCESS
           itemProcessed = true; 
           Serial.println(">>> LOCKED: Waiting for weight removal.");
        }
      }
    } else {
      Serial.println("Failed to connect to Ngrok");
    }
    esp_camera_fb_return(fb);
    
  } else if (scaleStatus == 0) { 
    // === SCALE IS DEFINITIVELY EMPTY ===
    
    // If we were locked, unlock now because the weight is successfully removed
    if (itemProcessed || repetitionCount > 0) {
       Serial.println("Scale Empty. Resetting for new item.");
       repetitionCount = 0;
       currentLabel = "";
       itemProcessed = false; // <--- UNLOCK
    }
    delay(500); 

  } else {
    // === NETWORK ERROR (scaleStatus == -1) ===
    // Do nothing. Keep the lock state exactly as it is to prevent accidental unlocks.
    delay(500);
  }
}