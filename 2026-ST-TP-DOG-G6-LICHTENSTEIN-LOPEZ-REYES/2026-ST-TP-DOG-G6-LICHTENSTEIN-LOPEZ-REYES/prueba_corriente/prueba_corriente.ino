// Prueba INA219 - muestra los datos en el LCD I2C 16x2
// Como son 4 valores y el LCD tiene 2 filas, alterna entre 2 pantallas.
#include <Wire.h>
#include <Adafruit_INA219.h>
#include <LiquidCrystal_I2C.h>

Adafruit_INA219 ina219;
LiquidCrystal_I2C lcd(0x27, 16, 2);  // si no anda, probá 0x3F

bool pantalla = false;  // false = V bus / corriente, true = potencia / V carga

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("Arrancando...");

  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Prueba INA219");

  if (!ina219.begin()) {
    Serial.println("No se encontro el INA219. Revisa el cableado I2C.");
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("INA219 no encon.");
    lcd.setCursor(0, 1);
    lcd.print("Revisa cables");
    while (1) delay(10);
  }

  Serial.println("INA219 conectado, iniciando lectura...");
  lcd.setCursor(0, 1);
  lcd.print("INA219 OK");
  delay(1000);
}

void loop() {
  float voltajeBus   = ina219.getBusVoltage_V();
  float corriente_mA = ina219.getCurrent_mA();
  float potencia_mW  = ina219.getPower_mW();
  float voltajeShunt = ina219.getShuntVoltage_mV();
  float voltajeCarga = voltajeBus + (voltajeShunt / 1000);

  // LCD (alterna cada 1 s)
  lcd.clear();
  if (!pantalla) {
    lcd.setCursor(0, 0);
    lcd.print("Vbus: ");
    lcd.print(voltajeBus, 2);
    lcd.print(" V");
    lcd.setCursor(0, 1);
    lcd.print("I: ");
    lcd.print(corriente_mA, 1);
    lcd.print(" mA");
  } else {
    lcd.setCursor(0, 0);
    lcd.print("P: ");
    lcd.print(potencia_mW, 1);
    lcd.print(" mW");
    lcd.setCursor(0, 1);
    lcd.print("Vcarga: ");
    lcd.print(voltajeCarga, 2);
    lcd.print(" V");
  }
  pantalla = !pantalla;

  // Serial
  Serial.print("Voltaje bus: ");   Serial.print(voltajeBus);   Serial.println(" V");
  Serial.print("Corriente: ");     Serial.print(corriente_mA); Serial.println(" mA");
  Serial.print("Potencia: ");      Serial.print(potencia_mW);  Serial.println(" mW");
  Serial.print("Voltaje carga: "); Serial.print(voltajeCarga); Serial.println(" V");
  Serial.println();

  delay(1000);
}
