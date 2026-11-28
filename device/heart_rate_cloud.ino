// Reads the heart rate sensor, shows BPM and the pulse wave on the OLED,
// and sends the BPM to the cloud (Supabase) every 5 seconds over Wi-Fi.

#include <WiFi.h>              // connects the ESP32 to Wi-Fi
#include <WiFiClientSecure.h>  // lets it talk to secure (https) websites
#include <HTTPClient.h>        // sends web requests
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ---- FILL IN THESE TWO LINES ----
const char* WIFI_NAME     = "YOUR_WIFI_NAME";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";
// ---------------------------------

// Your Supabase project (already filled in)
const char* SUPABASE_URL = "https://vepvcvqityohebcyltxn.supabase.co";
const char* SUPABASE_KEY = "sb_publishable_W13UvZIlNyqJkmPBTdiLdg_4S1mUsCo";

const int SENSOR_PIN = 32;          // sensor's green wire
Adafruit_SSD1306 display(128, 64, &Wire, -1);

float baseline = 0;                 // slow average: the signal's resting level
float smooth = 0;                   // lightly smoothed signal
float envelope = 0;                 // how big the pulse wave has been recently
bool armed = true;                  // true = ready to count the next beat

unsigned long lastSampleTime = 0;
unsigned long lastBeatTime = 0;

const int BEATS_TO_AVERAGE = 5;
int recentBpm[BEATS_TO_AVERAGE];
int beatCount = 0;

// "volatile" = shared between the heartbeat code and the cloud worker
volatile int bpm = 0;               // 0 means "no reading yet"
volatile int cloudReply = 0;        // last answer from the cloud; 201 = saved

float wave[128];                    // last 128 samples for the graph
int sampleNumber = 0;

// ---------- Cloud worker ----------
// Runs on the ESP32's second processor core, so sending data
// never pauses the heartbeat counting.
void cloudWorker(void* unused) {
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(5000));              // wait 5 seconds
    if (WiFi.status() != WL_CONNECTED) continue;  // no Wi-Fi yet, try again later
    int value = bpm;
    if (value == 0) continue;                     // no heart rate to send

    WiFiClientSecure client;
    client.setInsecure();                         // skip certificate checking (fine for testing)

    HTTPClient http;
    http.begin(client, String(SUPABASE_URL) + "/rest/v1/readings");
    http.addHeader("Content-Type", "application/json");  // we are sending JSON
    http.addHeader("apikey", SUPABASE_KEY);              // identifies your project
    http.addHeader("Prefer", "return=minimal");          // no need to send the row back
    cloudReply = http.POST("{\"bpm\":" + String(value) + "}");
    http.end();

    Serial.print("Sent ");
    Serial.print(value);
    Serial.print(" BPM, cloud reply: ");
    Serial.println(cloudReply);
  }
}

// Reads the pin 16 times and averages, which cancels out electrical noise
float readSensor() {
  long total = 0;
  for (int i = 0; i < 16; i++) total += analogRead(SENSOR_PIN);
  return total / 16.0;
}

void drawScreen() {
  display.clearDisplay();

  // Top left: the heart rate
  display.setTextSize(2);
  display.setCursor(0, 0);
  if (bpm > 0) {
    display.print(bpm);
    display.print(" BPM");
  } else {
    display.print("Reading");
  }

  // Top right, first line: size of the wave
  display.setTextSize(1);
  display.setCursor(98, 0);
  display.print((int)envelope);

  // Top right, second line: Wi-Fi and cloud status
  display.setCursor(98, 9);
  if (WiFi.status() != WL_CONNECTED) display.print("WiFi?");   // not connected
  else if (cloudReply == 0)          display.print("wait");    // connected, nothing sent yet
  else if (cloudReply == 201)        display.print("sent");    // saved in the cloud
  else                               display.print(cloudReply); // an error code

  // Bottom: the live wave
  float scale = envelope;
  if (scale < 8) scale = 8;
  for (int x = 0; x < 128; x++) {
    float v = wave[(sampleNumber + x) % 128];
    int y = 42 - (int)(v / scale * 20);
    y = constrain(y, 20, 63);
    display.drawPixel(x, y, SSD1306_WHITE);
  }
  display.display();
}

void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);
  Wire.setClock(400000);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("OLED not found");
    while (true) {}
  }
  display.setTextColor(SSD1306_WHITE);

  smooth = readSensor();
  baseline = smooth;

  WiFi.begin(WIFI_NAME, WIFI_PASSWORD);   // start connecting in the background

  // Start the cloud worker on processor core 0 (the main code runs on core 1)
  xTaskCreatePinnedToCore(cloudWorker, "cloud", 12288, NULL, 1, NULL, 0);
}

void loop() {
  unsigned long now = millis();
  if (now - lastSampleTime < 20) return;   // one sample every 20 ms
  lastSampleTime = now;

  float raw = readSensor();
  smooth += 0.3 * (raw - smooth);
  baseline += 0.02 * (smooth - baseline);
  float pulse = smooth - baseline;         // just the heartbeat part of the signal

  envelope *= 0.99;
  if (fabs(pulse) > envelope) envelope = fabs(pulse);

  wave[sampleNumber % 128] = pulse;
  sampleNumber++;

  // A beat = the wave rising above half of its recent size
  float threshold = envelope * 0.5;
  if (armed && envelope > 8 && pulse > threshold) {
    armed = false;
    unsigned long gap = now - lastBeatTime;
    if (gap > 300) {                       // faster than 200 BPM is noise
      if (gap < 1500) {                    // slower than 40 BPM is a missed beat
        recentBpm[beatCount % BEATS_TO_AVERAGE] = 60000 / gap;
        beatCount++;
        int n = beatCount < BEATS_TO_AVERAGE ? beatCount : BEATS_TO_AVERAGE;
        int total = 0;
        for (int i = 0; i < n; i++) total += recentBpm[i];
        bpm = total / n;
      }
      lastBeatTime = now;
    }
  }
  if (pulse < 0) armed = true;

  // No beat for 3 seconds: clear the number so nothing stale is shown or sent
  if (now - lastBeatTime > 3000) {
    bpm = 0;
    beatCount = 0;
  }

  if (sampleNumber % 3 == 0) drawScreen();
}
