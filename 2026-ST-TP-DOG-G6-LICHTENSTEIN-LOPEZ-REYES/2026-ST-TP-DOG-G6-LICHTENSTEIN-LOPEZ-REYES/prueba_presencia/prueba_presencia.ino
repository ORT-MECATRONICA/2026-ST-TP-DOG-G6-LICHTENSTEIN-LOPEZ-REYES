// Prueba radar HLK-LD2410 - muestra los datos en el LCD I2C 16x2
#include <ld2410.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

ld2410 radar;
LiquidCrystal_I2C lcd(0x27, 16, 2);  // si no anda, probá 0x3F

// UART2 del ESP32
#define RADAR_RX 16  // va al TX del sensor
#define RADAR_TX 17  // va al RX del sensor

unsigned long ultimoRefresco = 0;

void setup() {
  Serial.begin(115200);
  Serial2.begin(256000, SERIAL_8N1, RADAR_RX, RADAR_TX);

  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Prueba LD2410");

  lcd.setCursor(0, 1);
  if (radar.begin(Serial2)) {
    Serial.println("Radar HLK-LD2410 conectado");
    lcd.print("Radar OK");
  } else {
    Serial.println("No se pudo conectar al radar");
    lcd.print("Radar no conecta");
  }
  delay(1500);
  lcd.clear();
}

void loop() {
  // El radar manda datos todo el tiempo: hay que leerlo seguido,
  // por eso en vez de delay(500) uso millis() para refrescar el LCD.
  radar.read();

  if (millis() - ultimoRefresco >= 500) {
    ultimoRefresco = millis();

    lcd.setCursor(0, 0);
    if (radar.presenceDetected()) {
      int dist = radar.detectionDistance();

      lcd.print("PRESENCIA!      ");
      lcd.setCursor(0, 1);
      lcd.print("Dist: ");
      lcd.print(dist);
      lcd.print(" cm      ");

      Serial.print("Presencia detectada. Distancia: ");
      Serial.print(dist);
      Serial.println(" cm");
    } else {
      lcd.print("Sin presencia   ");
      lcd.setCursor(0, 1);
      lcd.print("                ");

      Serial.println("Sin presencia");
    }
  }
}
