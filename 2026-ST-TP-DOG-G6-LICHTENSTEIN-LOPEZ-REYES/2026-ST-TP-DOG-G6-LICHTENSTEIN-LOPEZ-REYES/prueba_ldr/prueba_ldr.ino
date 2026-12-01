// Prueba de LDR - muestra los datos en el LCD I2C 16x2
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

LiquidCrystal_I2C lcd(0x27, 16, 2);  // si no anda, probá 0x3F

const int pinLDR = 34;  // Pin ADC del ESP32 (32-39 son ideales, no usan wifi)

void setup() {
  Serial.begin(115200);

  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Prueba LDR");
  delay(1000);
  lcd.clear();
}

void loop() {
  int lecturaCruda = analogRead(pinLDR);           // 0 a 4095 en ESP32
  int luzPorcentaje = map(lecturaCruda, 0, 4095, 0, 100);

  // LCD
  lcd.setCursor(0, 0);
  lcd.print("Cruda: ");
  lcd.print(lecturaCruda);
  lcd.print("     ");        // borra digitos viejos
  lcd.setCursor(0, 1);
  lcd.print("Luz: ");
  lcd.print(luzPorcentaje);
  lcd.print("%     ");

  // Serial (por si igual está enchufada a la compu)
  Serial.print("Lectura cruda: ");
  Serial.print(lecturaCruda);
  Serial.print(" | Luz: ");
  Serial.print(luzPorcentaje);
  Serial.println("%");

  delay(500);
}
