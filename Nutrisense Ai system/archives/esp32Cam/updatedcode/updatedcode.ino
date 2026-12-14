#include <WiFi.h>
#include <WiFiClientSecure.h> 
#include "esp_camera.h"

// ================= CONFIGURATION =================
const char* ssid = "indrajith";         
const char* password = "1234567890";         

// NGROK SETTINGS (Your specific URL)
// Host must NOT have "https://" or "/"
const char* ngrok_host = "noncivilized-dot-multinucleolated.ngrok-free.dev"; 
const int ngrok_port = 443; 

// RECEIVER ESP32 SETTINGS (The Weighing Scale)
// *** IMPORTANT: CHECK THIS IP ON YOUR RECEIVER SERIAL MONITOR ***
const char* receiver_ip = "192.168.151.3";   
const int receiver_port = 80;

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
  
  // Connect WiFi
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi Connected!");

  // Camera Config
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

  // --- SPEED OPTIMIZATION ---
  config.frame_size = FRAMESIZE_QVGA; // 320x240 (Fastest Upload)
  config.jpeg_quality = 20;           // Lower quality = Smaller file
  config.fb_count = 1;

  esp_camera_init(&config);
}

void sendToReceiver(String fruitLabel) {
  WiFiClient localClient;
  // Set timeout to 500ms so camera doesn't freeze if scale is busy
  localClient.setTimeout(500); 
  
  if (localClient.connect(receiver_ip, receiver_port)) {
    localClient.print(String("GET /update?label=") + fruitLabel + " HTTP/1.1\r\n" +
                      "Host: " + receiver_ip + "\r\n" +
                      "Connection: close\r\n\r\n");
    localClient.stop();
    Serial.println(" -> Sent to Receiver");
  } else {
    Serial.println(" -> Receiver Busy or Offline");
  }
}

void loop() {
  camera_fb_t * fb = esp_camera_fb_get();
  if(!fb) {
    Serial.println("Camera capture failed");
    return;
  }

  WiFiClientSecure client;
  client.setInsecure(); // Skip SSL check (Crucial for speed)

  if (client.connect(ngrok_host, ngrok_port)) {
    
    String head = "--RandomBoundary\r\nContent-Disposition: form-data; name=\"imageFile\"; filename=\"capture.jpg\"\r\nContent-Type: image/jpeg\r\n\r\n";
    String tail = "\r\n--RandomBoundary--\r\n";
    uint32_t totalLen = fb->len + head.length() + tail.length();
  
    // Send Header
    client.println("POST /upload HTTP/1.1");
    client.println("Host: " + String(ngrok_host));
    client.println("Content-Length: " + String(totalLen));
    client.println("Content-Type: multipart/form-data; boundary=RandomBoundary");
    client.println();
    client.print(head);
    
    // Send Image Data
    uint8_t *fbBuf = fb->buf;
    size_t fbLen = fb->len;
    for (size_t n=0; n<fbLen; n=n+1024) {
      if (n+1024 < fbLen) {
        client.write(fbBuf, 1024);
        fbBuf += 1024;
      } else if (fbLen%1024>0) {
        size_t remainder = fbLen%1024;
        client.write(fbBuf, remainder);
      }
    }   
    client.print(tail);
    
    // Read Response (Fast Mode)
    // We grab just the fruit name and disconnect immediately
    String fruitName = "";
    unsigned long timeout = millis();
    while (client.connected() && millis() - timeout < 5000) {
      if (client.available()) {
        String line = client.readStringUntil('\n');
        if (line == "\r") {
           // The next line is the body (Fruit Name)
           fruitName = client.readStringUntil('\n'); 
           break;
        }
      }
    }
    client.stop();
    
    fruitName.trim();
    if (fruitName.length() > 0) {
      Serial.print("DETECTED: ");
      Serial.println(fruitName);
      sendToReceiver(fruitName);
    }
  } 
  
  esp_camera_fb_return(fb);
  
  // Minimal delay (200ms) to allow WiFi stack to breathe
  delay(200); 
}