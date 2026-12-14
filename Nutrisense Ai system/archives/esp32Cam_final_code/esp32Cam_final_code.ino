#include <WiFi.h>
#include <WiFiClientSecure.h> 
#include "esp_camera.h"

// ================= CONFIGURATION =================
const char* ssid = "indrajith";         
const char* password = "1234567890";         

// Ngrok (Colab)
const char* ngrok_host = "noncivilized-dot-multinucleolated.ngrok-free.dev"; 
const int ngrok_port = 443; 

// *** CHECK THIS IP MATCHES YOUR SCALE ***
const char* receiver_ip = "192.168.151.3";   
const int receiver_port = 80;

// Logic Variables
String currentLabel = "";       
String lastSentLabel = "";      
int repetitionCount = 0;        

// Camera Pins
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
  esp_camera_init(&config);
}

// === DEBUG STATUS CHECK ===
bool isWeightDetected() {
  WiFiClient client;
  client.setTimeout(2000); // Increased timeout for debugging
  
  Serial.print("Checking Scale at ");
  Serial.print(receiver_ip);
  Serial.print("... ");

  if (client.connect(receiver_ip, receiver_port)) {
    Serial.println("Connected!");
    
    // Send request
    client.print("GET /status HTTP/1.1\r\nHost: " + String(receiver_ip) + "\r\nConnection: close\r\n\r\n");
    
    // Read response
    while (client.connected() || client.available()) {
      if (client.available()) {
        String line = client.readStringUntil('\n');
        
        if (line.indexOf("READY") >= 0) {
           Serial.println("Response: READY (Weight Detected)");
           client.stop();
           return true; 
        }
        if (line.indexOf("WAIT") >= 0) {
           Serial.println("Response: WAIT (Scale says 0g)");
           client.stop();
           return false;
        }
      }
    }
    client.stop();
  } else {
    Serial.println("CONNECTION FAILED! (Check IP)");
  }
  return false; 
}

void sendToReceiver(String fruitLabel) {
  WiFiClient localClient;
  localClient.setTimeout(500); 
  
  if (localClient.connect(receiver_ip, receiver_port)) {
    localClient.print(String("GET /update?label=") + fruitLabel + " HTTP/1.1\r\n" +
                      "Host: " + receiver_ip + "\r\n" +
                      "Connection: close\r\n\r\n");
    localClient.stop();
    Serial.println(" -> SENT TO RECEIVER: " + fruitLabel);
  }
}

void loop() {
  // === CHECK WEIGHT ===
  if (!isWeightDetected()) {
    Serial.println(" -> Standby (No photo taken)");
    
    repetitionCount = 0;
    currentLabel = "";
    lastSentLabel = "";
    
    delay(2000); // Slow down loop to read debug messages
    return; 
  }

  Serial.println(">>> STARTING DETECTION <<<");

  // === CAPTURE & PROCESS ===
  camera_fb_t * fb = esp_camera_fb_get();
  if(!fb) {
    Serial.println("Camera capture failed");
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

      if (cleanName == currentLabel) {
         repetitionCount++; 
      } else {
         currentLabel = cleanName;
         repetitionCount = 1;
      }

      Serial.println(" [Count: " + String(repetitionCount) + "]");

      if (repetitionCount == 3) {
        if (cleanName != lastSentLabel) {
           Serial.println(" -> 3rd Time! Sending...");
           sendToReceiver(cleanName);
           lastSentLabel = cleanName; 
        } else {
           Serial.println(" -> (Ignored: Already sent)");
        }
      }
    }
  } 
  
  esp_camera_fb_return(fb);
  delay(200); 
}