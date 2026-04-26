#include <Arduino.h>
#include <string.h>
#include "DHT.h"
#include <LiquidCrystal_I2C.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <Arduino_JSON.h>
#include <FirebaseESP32.h>

/* Peripheral initialization */
#define DHTPIN  25 // DHT sensor pin
#define DHTTYPE DHT11
DHT dht(DHTPIN, DHTTYPE);
uint8_t temperature = 0;
uint8_t humidity = 0;
const uint8_t lightSensorPin = 32; // Light sensor pin
uint8_t lightLevel = 0;
const uint8_t soilMoisturePin = 33; // Soil moisture sensor pin
uint8_t soilMoisture = 0;

const uint8_t pumpPin = 19;
const uint8_t fanPin = 18;
const uint8_t pumpButtonPin = 27;
const uint8_t fanButtonPin = 26;
uint8_t pumpState = 0;
uint8_t fanState = 0;
uint8_t autoFanState = 0;
uint8_t currentPumpState = 0;
uint8_t currentFanState = 0;
uint8_t scheduleState = 0;
uint8_t scheduleIntervalSeconds = 0;
bool timerInitialized = 0;

/* LCD setup */
uint8_t lcdColumns = 16;
uint8_t lcdRows = 2;
LiquidCrystal_I2C lcd(0x27, lcdColumns, lcdRows);
byte tempIcon[8] = {0b01110,0b01010,0b01010,0b01110,0b01110,0b01110,0b01110,0b01110};
byte humidityIcon[8] = {0b00100,0b00100,0b01010,0b01010,0b10001,0b10001,0b01110,0b00000};
byte lightIcon[8] = {0b00000,0b00100,0b10101,0b01110,0b10101,0b00100,0b00000,0b00000};
byte soilMoistureIcon[8] = {0b00100,0b00100,0b01110,0b01110,0b11111,0b11111,0b01110,0b00000};
byte degreeC[8] = {0b01110,0b01010,0b01110,0b00000,0b00000,0b00000,0b00000,0b00000};

void printLCD(int temperatureValue, int humidityValue, int lightValue, int soilMoistureValue) {
    lcd.setCursor(0, 0); 
    lcd.write(byte(0));
    lcd.print(" ");
    lcd.print(temperatureValue);
    lcd.write(byte(4));
    lcd.print("C");

    lcd.setCursor(0, 1);
    lcd.write(byte(1));
    lcd.print(" ");
    lcd.print(humidityValue);
    lcd.print(" %");

    lcd.setCursor(10, 0);
    lcd.write(byte(2));
    lcd.print("   ");
    lcd.setCursor(12, 0);
    lcd.print(lightValue);
    lcd.setCursor(15, 0);
    lcd.print("%");

    lcd.setCursor(10, 1);
    lcd.write(byte(3));
    lcd.print("   ");
    lcd.setCursor(12, 1);
    lcd.print(soilMoistureValue);
    lcd.setCursor(15, 1);
    lcd.print("%");
}

void setupLCD() {
    lcd.init(); // Start the LCD
    lcd.backlight();
    lcd.clear();
    lcd.createChar(0, tempIcon);
    lcd.createChar(1, humidityIcon);
    lcd.createChar(2, lightIcon);
    lcd.createChar(3, soilMoistureIcon);
    lcd.createChar(4, degreeC);
}

/* Timer setup */
hw_timer_t* timer0 = NULL; // Timer instance
void IRAM_ATTR onTimer0() { // Timer interrupt handler
    currentPumpState = HIGH;
}

/* Wi-Fi setup */
const char* ssid = "Hai";
const char* password = "11112222";
void setupWifi() {
    Serial.printf("Connecting...");
    WiFi.begin(ssid, password);
    while(WiFi.status() != WL_CONNECTED) {
        Serial.printf(".");
        delay(500);
    };
    Serial.println("WiFi connected");
    Serial.print("IP address: ");
    Serial.println(WiFi.localIP());
}

/* Time API handling */
String timeUrl = "http://worldtimeapi.org/api/timezone/Asia/Ho_Chi_Minh";
String timeJsonBuffer;
String httpGETRequest(String url) { // Send a GET request to the API
    HTTPClient http;
    http.begin(url);
    int responseCode = http.GET();
    String responseBody = "{}";
    if(responseCode > 0) responseBody = http.getString();
    http.end();
    return responseBody;
}
String previousApiTimestamp;
String readTimeApi() {
    int retryCount = 0;            // Retry counter
    const int maxRetries = 10;     // Retry limit
    while (retryCount < maxRetries) {
        // Send a GET request to the API.
        timeJsonBuffer = httpGETRequest(timeUrl);
        // Skip empty or invalid JSON responses.
        if (timeJsonBuffer == "{}" || timeJsonBuffer.length() == 0) {
            retryCount++;
            continue;
        }
        // Parse the JSON response.
        JSONVar timeJson = JSON.parse(timeJsonBuffer);
        // Ensure the response contains the `datetime` field.
        if (JSON.typeof(timeJson) == "undefined" || !timeJson.hasOwnProperty("datetime")) {
            retryCount++;
            continue;
        }
        // Extract the `datetime` value.
        String datetime = timeJson["datetime"];
        // Keep the timestamp in `YYYY-MM-DDTHH:MM:SS` format.
        if (datetime.length() >= 19) {
            datetime = datetime.substring(0, 19); // Keep only the required timestamp precision.
            previousApiTimestamp = datetime;
            Serial.println(datetime);
            return datetime;
        }
        // Increment the counter and retry.
        retryCount++;
    }
    // Fall back to the previous value after exhausting all retries.
    Serial.println("Failed to retrieve valid datetime after maximum retries.");
    return previousApiTimestamp;
}

/* Firebase setup and handlers */
#define FIREBASE_HOST "smart-garden-5caaa-default-rtdb.firebaseio.com/"
#define FIREBASE_AUTH "50P4sp9NtgwwOUwJZYlKvxFgGPJHzS3ebKjP3J1B"

FirebaseData firebaseData; // Primary Firebase client
FirebaseData firebaseStream; // Firebase stream client
FirebaseJson json;
FirebaseJsonArray sensorDataHistory;
FirebaseJsonArray wateringHistory;
FirebaseJsonData result;

void streamCallback(StreamData data) { // Stream callback for Firebase state updates
    String path = data.dataPath();
    int value = data.intData();
    if (path == "/bomState") {
        currentPumpState = value;
        Serial.printf("pump_state_firebase: ");
        Serial.println(currentPumpState);
    } else if (path == "/fanState") {
        currentFanState = value;
        Serial.printf("fan_state_firebase: ");
        Serial.println(currentFanState);
    } else if (path == "/setState") {
        scheduleState = value;
        Serial.printf("schedule_state_firebase: ");
        Serial.println(scheduleState);
        if (Firebase.getInt(firebaseData, "/setValue")) {
            scheduleIntervalSeconds = firebaseData.to<int>();
            Serial.printf("schedule_interval_firebase: ");
            Serial.println(scheduleIntervalSeconds);
        }
    }
}

// Callback when the stream times out or fails.
void streamTimeoutCallback(bool timeout) {
    if (timeout) Serial.println("Stream timeout, trying to reconnect...");
}

void initFirebase() {
    Firebase.begin(FIREBASE_HOST, FIREBASE_AUTH);
    Firebase.reconnectWiFi(true);
    Firebase.RTDB.getArray(&firebaseData, "/sensor_data", &sensorDataHistory);
    Firebase.RTDB.getArray(&firebaseData, "/watering_history", &wateringHistory);
    Serial.println("Firebase connected");

    // Start streaming state updates from Firebase.
    if (Firebase.beginStream(firebaseStream, "/state")) {
        Firebase.setStreamCallback(firebaseStream, streamCallback, streamTimeoutCallback);
        Serial.println("Stream started successfully");
    } else Serial.println("Failed to start stream");
}

void saveSensorData(int temperatureValue, int humidityValue, int lightValue, int soilMoistureValue, String timestamp) {
    // Create the new sensor snapshot.
    FirebaseJson newData;
    newData.set("t", temperatureValue);
    newData.set("h", humidityValue);
    newData.set("as", lightValue);
    newData.set("ad", soilMoistureValue);
    newData.set("time", timestamp);

    // Append the snapshot to the history array.
    sensorDataHistory.add(newData);
    if (sensorDataHistory.size() > 20) sensorDataHistory.remove(0);
 
    // Push the updated history to Firebase.
    Firebase.RTDB.setArray(&firebaseData, "/sensor_data", &sensorDataHistory); 
}

void saveWateringHistory(String timestamp) {
    // Create a new watering log entry.
    FirebaseJson newData;
    newData.set("time", timestamp);

    // Append the entry to the watering history.
    wateringHistory.add(newData);
    if (wateringHistory.size() > 20) wateringHistory.remove(0);
 
    // Push the updated history to Firebase.
    Firebase.RTDB.setArray(&firebaseData, "/watering_history", &wateringHistory); 
}

uint8_t fanButtonPressCount = 0;
/* Interrupt handlers */
void IRAM_ATTR handleFanButtonInterrupt() {
    fanButtonPressCount++;
}

void IRAM_ATTR handlePumpButtonInterrupt() {
    currentPumpState = HIGH;
}

void setup() {
    Serial.begin(115200);
    dht.begin();
    setupLCD();
    pinMode(pumpPin, OUTPUT);
    pinMode(fanPin, OUTPUT);
    pinMode(pumpButtonPin, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(pumpButtonPin), handlePumpButtonInterrupt, FALLING);
    pinMode(fanButtonPin, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(fanButtonPin), handleFanButtonInterrupt, FALLING);
    setupWifi();
    initFirebase();
}

unsigned long previousSensorReadMs = 0;
const long sensorReadIntervalMs = 2000;

unsigned long previousDataSaveMs = 0;
const long dataSaveIntervalMs = 60000;

unsigned long pumpStartMs = 0;
const long pumpRunDurationMs = 1000;

void loop() {
    // Check the fan button state.
    if (fanButtonPressCount > 0) {
        currentFanState = !currentFanState;
        fanButtonPressCount = 0;
    }

    if(pumpState != currentPumpState) {
        pumpState = currentPumpState;
        Serial.printf("pump_state_esp: ");
        Serial.println(pumpState);
        pumpStartMs = millis();
        Firebase.setInt(firebaseData, "/state/bomState", pumpState);
    }

    // Check the fan state.
    if(fanState != currentFanState) {
        fanState = currentFanState;
        Serial.printf("fanstate_esp: ");
        Serial.println(fanState);
        digitalWrite(fanPin, fanState);
        Firebase.setInt(firebaseData, "/state/fanState", fanState);
    }

    // Trigger the pump automatically when the soil is dry.
    if(lightLevel > 0 && soilMoisture < 10 && currentPumpState == LOW) {
        currentPumpState = HIGH;
        pumpStartMs = millis();
        Serial.println("Low soil moisture detected");
    }

    if(currentPumpState == HIGH) { // Keep the pump on for the configured duration.
        unsigned long currentPumpMs = millis();
        digitalWrite(pumpPin, HIGH);
        if(currentPumpMs - pumpStartMs >= pumpRunDurationMs) {
            digitalWrite(pumpPin, LOW);
            currentPumpState = LOW;
            lcd.clear();
            String time = readTimeApi();
            saveWateringHistory(time);
        }
    }

    // Run the fan automatically based on sensor readings.
    if(((temperature >= 30) || (humidity >= 75)) && autoFanState == LOW && currentFanState == LOW) {
        autoFanState = HIGH;
        digitalWrite(fanPin, HIGH);
        Firebase.setInt(firebaseData, "/state/fanAuto", autoFanState);
        Serial.println("Turn fan on");
    } else if((temperature < 30 && humidity < 75) && autoFanState == HIGH && currentFanState == LOW) {
        autoFanState = LOW;
        digitalWrite(fanPin, LOW);
        Firebase.setInt(firebaseData, "/state/fanAuto", autoFanState);
        Serial.println("Turn fan off");
    }

    // Read sensors once every `sensorReadIntervalMs`.
    unsigned long currentSensorReadMs = millis();
    if(currentSensorReadMs - previousSensorReadMs >= sensorReadIntervalMs) {
        int temperatureReading = dht.readTemperature();
        int humidityReading = dht.readHumidity();
        if (temperatureReading > 0 && temperatureReading < 100) temperature = temperatureReading;
        if (humidityReading > 0 && humidityReading < 100) humidity = humidityReading;
        lightLevel = 100 - (float)analogRead(lightSensorPin)/4095*100;
        soilMoisture = 100 - (float)analogRead(soilMoisturePin)/4095*100;
        Firebase.setInt(firebaseData, "/sensor/t", temperature);
        Firebase.setInt(firebaseData, "/sensor/h", humidity);
        Firebase.setInt(firebaseData, "/sensor/as", lightLevel);
        Firebase.setInt(firebaseData, "/sensor/ad", soilMoisture);
        printLCD(temperature, humidity, lightLevel, soilMoisture);
        previousSensorReadMs = currentSensorReadMs;
    }

    // Save sensor history once every `dataSaveIntervalMs`.
    unsigned long currentDataSaveMs = millis();
    if(currentDataSaveMs - previousDataSaveMs >= dataSaveIntervalMs) {
        Serial.printf("saved data: ");
        String time = readTimeApi();
        saveSensorData(temperature, humidity, lightLevel, soilMoisture, time);
        previousDataSaveMs = currentDataSaveMs;
    }

    // Handle the automatic watering schedule.
    if(scheduleState == HIGH) {
        // Initialize the timer once when scheduling is enabled.
        if(timerInitialized == 0) {
            long timerInterval = scheduleIntervalSeconds * 1000000; // Interrupt interval in microseconds.
            timer0 = timerBegin(0, 80, true); // Timer 0, prescaler 80 (1 MHz), count up.
            timerAttachInterrupt(timer0, &onTimer0, true); // Register the callback.
            timerAlarmWrite(timer0, timerInterval, true); // Configure the interrupt interval in auto-reload mode.
            timerAlarmEnable(timer0); // Enable the timer.
            timerInitialized = 1;
        }
    } else if(scheduleState == LOW && timerInitialized == 1) {
        timerAlarmDisable(timer0); // Disable the timer.
        timerStop(timer0);         // Stop the timer counter.
        timerWrite(timer0, 0);     // Reset the timer counter.
        timerDetachInterrupt(timer0);
        timerEnd(timer0);
        timerInitialized = 0;
    }
}
