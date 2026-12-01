// Prueba pote (simula el MQ-2) - muestra los datos en el LCD I2C 16x2
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

LiquidCrystal_I2C lcd(0x27, 16, 2);  // si no anda, probá 0x3F

const int pinGas = 4; // Pin analógico - simula el MQ-2

void setup() {
  Serial.begin(115200);
  analogReadResolution(12); // 0-4095

  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Prueba pote/gas");
  delay(1000);
  lcd.clear();
}

void loop() {
  int lecturaRaw = analogRead(pinGas);

  // Mapeamos de 0-4095 a 0-100%
  int gasPorcentaje = map(lecturaRaw, 0, 4095, 0, 100);

  // LCD
  lcd.setCursor(0, 0);
  lcd.print("Raw: ");
  lcd.print(lecturaRaw);
  lcd.print("      ");
  lcd.setCursor(0, 1);
  lcd.print("Gas: ");
  lcd.print(gasPorcentaje);
  lcd.print("%      ");

  // Serial
  Serial.print("Raw: ");
  Serial.print(lecturaRaw);
  Serial.print("  |  Gas: ");
  Serial.print(gasPorcentaje);
  Serial.println("%");

  delay(500);
}
