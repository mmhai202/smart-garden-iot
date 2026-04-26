# Smart Garden

## Introduction

Smart Garden is a small ESP32-based monitoring and automation project for plant care.  
It reads temperature, humidity, light intensity, and soil moisture, then controls a water pump and a fan.  
Sensor data and device states are synchronized with Firebase and displayed on a simple web dashboard.
![Demo](./images/demo.jpg)

## Architecture

- `src/main.cpp`: ESP32 firmware for sensors, LCD output, pump/fan control, Wi-Fi, time API, and Firebase communication.
- `web/web.html`: Web dashboard for live sensor data, control buttons, charts, and watering history.
- `web/styles.css`: Styling for the dashboard UI.
- `platformio.ini`: PlatformIO configuration and library dependencies.

### System Flow

1. The ESP32 reads sensors and updates the LCD.
2. The firmware sends sensor data and state changes to Firebase.
3. The web dashboard reads Firebase in real time to display data and control the system.
4. Pump and fan actions can be triggered manually or automatically based on configured logic.
