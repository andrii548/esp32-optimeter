#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WebServer.h>
#include <Preferences.h> 
#include <DNSServer.h>   
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"
#include "esp_camera.h"


String ssid = "";
String password = "";
String serverHost = ""; 
String userId = "1";        
String meterType = "water"; 

unsigned long lastCaptureTime = 0;
unsigned long timerDelay = 10000; 
camera_fb_t * fb = NULL;            
String lastServerResponse = "Waiting for first upload...";
bool LED_Flash_ON = true;
bool isSetupMode = false; 


WebServer server(80);
Preferences preferences;
DNSServer dnsServer;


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
#define FLASH_LED_PIN      4



void handleSetupRoot() {
  String html = "<html><head><meta name='viewport' content='width=device-width, initial-scale=1.0'>";
  html += "<style>body{font-family:Arial,sans-serif;margin:20px;background:#f2f2f2} .container{background:white;padding:20px;border-radius:8px;max-width:400px;margin:auto;box-shadow:0 2px 10px rgba(0,0,0,0.1)} input,select{width:100%;padding:10px;margin:5px 0;border:1px solid #ccc;border-radius:4px;box-sizing:border-box} button{width:100%;padding:12px;background:#4CAF50;color:white;border:none;border-radius:4px;cursor:pointer;font-size:16px} button:hover{background:#45a049} h2{text-align:center}</style>";
  html += "</head><body><div class='container'><h2>Optimeter-Setup</h2>";
  html += "<form action='/save' method='POST'>";
  
  html += "<label>WiFi SSID (Name):</label><input type='text' name='ssid' placeholder='WiFi Name' value='" + ssid + "'>";
  html += "<label>WiFi Password:</label><input type='text' name='pass' placeholder='Password' value='" + password + "'>"; 
  html += "<label>Meter Type:</label><select name='meter'><option value='water' " + String(meterType == "water" ? "selected" : "") + ">Water</option><option value='gas' " + String(meterType == "gas" ? "selected" : "") + ">Gas</option><option value='electricity' " + String(meterType == "electricity" ? "selected" : "") + ">Electricity</option></select>";
  
  html += "<br><br><button type='submit'>Save & Restart</button>";
  html += "</form></div></body></html>";
  
  server.send(200, "text/html", html);
}

void handleSave() {
  if (server.hasArg("ssid") && server.hasArg("pass")) {
    String s_ssid = server.arg("ssid");
    String s_pass = server.arg("pass");
    String s_meter = server.arg("meter");

   
    s_ssid.trim();
    s_pass.trim();
    s_meter.trim();


    Serial.println("\n--- Saving Configuration ---");
    Serial.println("SSID: [" + s_ssid + "]");
    Serial.println("Pass: [" + s_pass + "]");
    preferences.begin("cam-config", false);
    preferences.putString("ssid", s_ssid);
    preferences.putString("pass", s_pass);
    preferences.putString("meter", s_meter);
    preferences.end();

    String html = "<html><head><meta name='viewport' content='width=device-width, initial-scale=1.0'></head><body><h2 style='text-align:center; margin-top:50px;'>Settings Saved!</h2><p style='text-align:center;'>Restarting device...</p></body></html>";
    server.send(200, "text/html", html);
    
    delay(2000);
    ESP.restart();
  } else {
    server.send(400, "text/plain", "Error: Missing data fields.");
  }
}

void startSetupMode() {
  isSetupMode = true;
  WiFi.mode(WIFI_AP); 
  WiFi.softAP("Optimeter-Setup"); 
  
  Serial.println("\n[MODE] Starting AP Mode (Setup)");
  Serial.print("AP IP Address: ");
  Serial.println(WiFi.softAPIP());

  
  dnsServer.setErrorReplyCode(DNSReplyCode::NoError);
  dnsServer.start(53, "*", WiFi.softAPIP());

  server.on("/", handleSetupRoot);
  server.on("/save", handleSave);
  
  
  server.onNotFound([]() {
    server.sendHeader("Location", String("http://") + WiFi.softAPIP().toString(), true);
    server.send(302, "text/plain", "");
  });
  
  server.begin();
}



void handleRoot() {
  String html = "<html><head><meta name='viewport' content='width=device-width, initial-scale=1.0'>";
  html += "<style>body { font-family: Arial; text-align: center; margin: 20px; background: #f4f4f4; }";
  html += ".container { background: white; max-width: 600px; margin: auto; padding: 20px; border-radius: 10px; box-shadow: 0 0 10px rgba(0,0,0,0.1); }";
  html += "img { max-width: 100%; height: auto; border-radius: 5px; margin-top: 10px; }";
  html += ".box { background: #e8f0fe; border-left: 5px solid #2196F3; padding: 10px; margin-top: 20px; text-align: left; }";
  html += "button { background: #4CAF50; color: white; padding: 10px 20px; border: none; border-radius: 5px; cursor: pointer; margin-top: 15px; }";
  html += ".btn-reset { background: #f44336; margin-top: 30px; }</style>";
  html += "</head><body><div class='container'>";
  
  html += "<h2>Optimeter (" + meterType + ")</h2>";
  html += "<p>User ID: " + userId + "</p>";
  
  if (fb != NULL) {
    html += "<img src=\"/captured\" />";
    html += "<p style='color: gray; font-size: 12px;'>Size: " + String(fb->len) + " bytes</p>";
  } else {
    html += "<p>No image captured yet.</p>"; 
  }

  html += "<div class='box'><strong>Server Response:</strong><br><code>" + lastServerResponse + "</code></div>";
  
  html += "<br><button onclick=\"location.reload()\">Refresh Page</button>";
  html += "<br><form action='/reset' method='POST'><button class='btn-reset' type='submit'>Reset WiFi Settings</button></form>";
  
  html += "</div></body></html>";
  server.send(200, "text/html", html);
}

void handleCapturedImage() {
  if (fb == NULL) {
    server.send(404, "text/plain", "Image not found");
    return;
  }
  server.send_P(200, "image/jpeg", (const char *)fb->buf, fb->len);
}

void handleReset() {
  preferences.begin("cam-config", false);
  preferences.clear(); 
  preferences.end();
  server.send(200, "text/html", "<h1>Settings Cleared</h1><p>Restarting into Setup Mode...</p>");
  delay(1000);
  ESP.restart();
}

String sendPhoto() {
  
  if(fb != NULL) {
      esp_camera_fb_return(fb);
      fb = NULL;
  }

  if (LED_Flash_ON) {
      analogWrite(FLASH_LED_PIN, 127);
      delay(100);
  }
  
  fb = esp_camera_fb_get(); 
  analogWrite(FLASH_LED_PIN, 0); 

  if(!fb) {
    Serial.println("Camera capture failed");
    lastServerResponse = "Camera Hardware Error";
    return "Error";
  }
  
  Serial.println("Connecting to server: " + serverHost);
  WiFiClientSecure client;
  client.setInsecure(); 

  if (client.connect(serverHost.c_str(), 443)) {
    Serial.println("Connection successful!");
    
    String head = "--RandomBoundary\r\nContent-Disposition: form-data; name=\"file\"; filename=\"capture.jpg\"\r\nContent-Type: image/jpeg\r\n\r\n";
    String tail = "\r\n--RandomBoundary\r\nContent-Disposition: form-data; name=\"user_id\"\r\n\r\n" + userId + "\r\n--RandomBoundary\r\nContent-Disposition: form-data; name=\"meter_type\"\r\n\r\n" + meterType + "\r\n--RandomBoundary--\r\n";

    uint32_t imageLen = fb->len;
    uint32_t totalLen = imageLen + head.length() + tail.length();
  
    client.println("POST /upload-reading HTTP/1.1");
    client.println("Host:" + serverHost);
    client.println("Content-Length: " + String(totalLen));
    client.println("Content-Type: multipart/form-data; boundary=RandomBoundary");
    client.println();
    client.print(head);
  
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
    
   
    while (client.connected()) {
      String line = client.readStringUntil('\n');
      if (line == "\r") break;
    }
    

    String response = client.readStringUntil('\n');
    Serial.println("Server Response: " + response);
    
  
    lastServerResponse = response; 
    
    client.stop();
    return response;
  }
  else {
    Serial.println("Connection to server failed.");
    lastServerResponse = "Connection to server failed!";
    return "Error";
  }
}



void setup() {
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0); 
  Serial.begin(115200);
  pinMode(FLASH_LED_PIN, OUTPUT);

  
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

  if(psramFound()){
    config.frame_size = FRAMESIZE_UXGA;
    config.jpeg_quality = 10;
    config.fb_count = 2;
  } else {
    config.frame_size = FRAMESIZE_SVGA;
    config.jpeg_quality = 12;
    config.fb_count = 1;
  }
  esp_camera_init(&config);

 
  preferences.begin("cam-config", true); 
  ssid = preferences.getString("ssid", "");
  password = preferences.getString("pass", "");
  meterType = preferences.getString("meter", "water");
  preferences.end();

  Serial.println("--------------------------------");
  Serial.print("Loaded SSID: ["); Serial.print(ssid); Serial.println("]");
  Serial.println("--------------------------------");

 
  if (ssid == "" || ssid.length() < 2) {
    Serial.println("No saved WiFi config found.");
    startSetupMode();
  } else {
    Serial.println("[MODE] Attempting to connect to WiFi...");
    
    WiFi.mode(WIFI_STA);
    WiFi.disconnect(); 
    delay(100);
    
    WiFi.begin(ssid.c_str(), password.c_str());
    
    int retries = 0;
  
    while (WiFi.status() != WL_CONNECTED && retries < 40) { 
      delay(500);
      Serial.print(".");
      retries++;
    }

    if (WiFi.status() == WL_CONNECTED) {
      Serial.println("\nWiFi connected successfully!");
      Serial.print("IP Address: ");
      Serial.println(WiFi.localIP());
      
     
      server.on("/", handleRoot);
      server.on("/captured", handleCapturedImage);
      server.on("/reset", handleReset);
      server.begin();
      
      sendPhoto();
      lastCaptureTime = millis();
    } else {
      Serial.println("\n[ERROR] Connection failed after 20 seconds.");
      Serial.println("Falling back to AP Mode for reconfiguration.");
      startSetupMode();
    }
  }
}

void loop() {
  if (isSetupMode) {
    dnsServer.processNextRequest(); 
    server.handleClient();
  } else {
    server.handleClient();
    
 
    if ((millis() - lastCaptureTime) > timerDelay) {
      sendPhoto();
      lastCaptureTime = millis();
    }
  }
}
