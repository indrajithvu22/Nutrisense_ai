#include <WiFi.h>
#include <WiFiClientSecure.h> // Required for ngrok (HTTPS)
#include "esp_camera.h"

// ================= CONFIGURATION =================
const char* ssid = "indrajith";
const char* password = "1234567890";

// 1. NGROK SETTINGS (From your Colab output)
// If your URL is: https://funny-cat.ngrok-free.app
// Then host is: "funny-cat.ngrok-free.app" (NO http://, NO /)
const char* ngrok_host = "noncivilized-dot-multinucleolated.ngrok-free.dev"; 
const int ngrok_port = 443; // HTTPS uses port 443

// 2. RECEIVER ESP32 SETTINGS (The 2nd Board)
const char* receiver_ip = "192.168.151.3"; // <--- CHANGE to your 2nd ESP32 IP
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
  WiFi.begin(ssid, password);
  
  Serial.print("Connecting to WiFi");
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

  // IMPORTANT: Use lower resolution for HTTPS/SSL stability
  if(psramFound()){
    config.frame_size = FRAMESIZE_CIF; // 400x296
    config.jpeg_quality = 12;
    config.fb_count = 1;
  } else {
    config.frame_size = FRAMESIZE_QVGA;
    config.jpeg_quality = 12;
    config.fb_count = 1;
  }
  
  esp_camera_init(&config);
}

void sendToReceiver(String fruitLabel) {
  WiFiClient localClient;
  if (localClient.connect(receiver_ip, receiver_port)) {
    // Send standard HTTP request to the 2nd ESP32
    localClient.print(String("GET /update?label=") + fruitLabel + " HTTP/1.1\r\n" +
                      "Host: " + receiver_ip + "\r\n" +
                      "Connection: close\r\n\r\n");
    localClient.stop();
    Serial.println(" -> Sent to Receiver ESP32");
  } else {
    Serial.println(" -> Failed to connect to Receiver ESP32");
  }
}

void loop() {
  camera_fb_t * fb = esp_camera_fb_get();
  if(!fb) {
    Serial.println("Camera capture failed");
    delay(1000);
    return;
  }

  // Use WiFiClientSecure for Ngrok (HTTPS)
  WiFiClientSecure client;
  client.setInsecure(); // Skip certificate check (CRITICAL for ESP32)

  Serial.println("Connecting to Colab Server...");
  
  if (client.connect(ngrok_host, ngrok_port)) {
    Serial.println("Connected! Sending Image...");
    
    String head = "--RandomBoundary\r\nContent-Disposition: form-data; name=\"imageFile\"; filename=\"capture.jpg\"\r\nContent-Type: image/jpeg\r\n\r\n";
    String tail = "\r\n--RandomBoundary--\r\n";
    uint32_t totalLen = fb->len + head.length() + tail.length();
  
    // Send HTTP POST headers
    client.println("POST /upload HTTP/1.1");
    client.println("Host: " + String(ngrok_host));
    client.println("Content-Length: " + String(totalLen));
    client.println("Content-Type: multipart/form-data; boundary=RandomBoundary");
    client.println();
    client.print(head);
    
    // Send Image Data in chunks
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
    
    // Read the response (The Fruit Name)
    String fruitName = "";
    while (client.connected()) {
      String line = client.readStringUntil('\n');
      if (line == "\r") { // Headers finished
        fruitName = client.readStringUntil('\n'); // Read body
        break;
      }
    }
    client.stop();
    
    // Clean up the response string
    fruitName.trim(); 
    
    if (fruitName.length() > 0) {
      Serial.print("DETECTED FRUIT: ");
      Serial.println(fruitName);
      
      // Send the result to the other ESP32
      sendToReceiver(fruitName);
    }

  } else {
    Serial.println("Connection to Colab failed.");
  }
  
  esp_camera_fb_return(fb);
  delay(5000); // Wait 5 seconds before next scan
}