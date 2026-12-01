// Prueba BMP280 - muestra los datos en el LCD I2C 16x2
// El LCD y el BMP comparten el bus I2C (mismos SDA/SCL), no hay drama.
#include <Wire.h>
#include <Adafruit_BMP280.h>
#include <LiquidCrystal_I2C.h>

Adafruit_BMP280 bmp;                 // I2C
LiquidCrystal_I2C lcd(0x27, 16, 2);  // si no anda, probá 0x3F

void setup() {
  Serial.begin(115200);
  // Saqué el while(!Serial): sin compu se quedaba trabado ahí

  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Prueba BMP280");
  Serial.println("Prueba BMP280");

  if (!bmp.begin(0x76)) {  // Dirección I2C típica: 0x76 o 0x77
    Serial.println("No se encontro el sensor BMP280. Revisa el cableado o la direccion I2C.");
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("BMP280 no encon.");
    lcd.setCursor(0, 1);
    lcd.print("Revisa cables");
    while (1) delay(10);
  }

  // Configuración opcional de muestreo
  bmp.setSampling(Adafruit_BMP280::MODE_NORMAL,
                  Adafruit_BMP280::SAMPLING_X2,
                  Adafruit_BMP280::SAMPLING_X16,
                  Adafruit_BMP280::FILTER_X16,
                  Adafruit_BMP280::STANDBY_MS_500);

  lcd.setCursor(0, 1);
  lcd.print("BMP280 OK");
  delay(1000);
}

void loop() {
  float temp    = bmp.readTemperature();
  float presion = bmp.readPressure() / 100.0F;   // hPa
  float altitud = bmp.readAltitude(1013.25);     // presión a nivel del mar en hPa

  // LCD: fila 1 temperatura, fila 2 presión y altitud
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("T: ");
  lcd.print(temp, 1);
  lcd.print((char)223);   // simbolo de grado en el LCD
  lcd.print("C");
  lcd.setCursor(0, 1);
  lcd.print(presion, 0);
  lcd.print("hPa ");
  lcd.print(altitud, 0);
  lcd.print("m");

  // Serial
  Serial.print("Temperatura: "); Serial.print(temp);    Serial.println(" C");
  Serial.print("Presion: ");     Serial.print(presion); Serial.println(" hPa");
  Serial.print("Altitud aprox: ");Serial.print(altitud);Serial.println(" m");
  Serial.println();

  delay(2000);
}
