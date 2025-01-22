#include <Arduino.h>
#include <BluetoothSerial.h>

BluetoothSerial SerialBT;
int LED_PIN=2;
void bluetoothInterrupt() {
  // Code to be executed when Bluetooth data is received
  if (SerialBT.available() > 0) {
    byte data = SerialBT.read(); 
    // Process the received data here
    // ...

    // Example: Toggle an LED
    digitalWrite(LED_PIN, !digitalRead(LED_PIN)); 
  }
}

void setup() {
  Serial.begin(115200);
  SerialBT.begin("ESP32-BT-Slave"); 

  // Attach the interrupt handler
  SerialBT.attachOnDataReceived(bluetoothInterrupt); 

  Serial.println("The device started, now you can pair it with Bluetooth!");
}

void loop() {
  Serial.println("Motor running");
  // Serial.println("running");
  // Main loop continues to run while the interrupt handles incoming Bluetooth data
}