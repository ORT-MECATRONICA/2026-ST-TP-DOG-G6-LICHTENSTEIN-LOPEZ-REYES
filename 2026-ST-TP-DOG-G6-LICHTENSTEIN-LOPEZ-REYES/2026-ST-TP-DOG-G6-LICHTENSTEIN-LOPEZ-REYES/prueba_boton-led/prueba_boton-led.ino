// Borrado total de la flash externa W25Q32 - muestra el progreso en el LCD I2C 16x2
#include <SPI.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

LiquidCrystal_I2C lcd(0x27, 16, 2);  // si no anda, probá 0x3F

// ============================================================
// PINES
// ============================================================

#define CS_PIN    7
#define MOSI_PIN  6
#define MISO_PIN  5
#define SCK_PIN   4

// ============================================================
// MEMORIA
// ============================================================

#define FLASH_SIZE_BYTES (4UL * 1024UL * 1024UL)
#define SECTOR_SIZE      4096UL

SPISettings flashSPI(1000000, MSBFIRST, SPI_MODE0);

// ============================================================
// FUNCIONES FLASH
// ============================================================

byte readStatus() {
  SPI.beginTransaction(flashSPI);
  digitalWrite(CS_PIN, LOW);
  SPI.transfer(0x05);
  byte estado = SPI.transfer(0x00);
  digitalWrite(CS_PIN, HIGH);
  SPI.endTransaction();
  return estado;
}

void waitBusy() {
  while (readStatus() & 0x01) {
    delay(1);
  }
}

void writeEnable() {
  SPI.beginTransaction(flashSPI);
  digitalWrite(CS_PIN, LOW);
  SPI.transfer(0x06);
  digitalWrite(CS_PIN, HIGH);
  SPI.endTransaction();
}

void eraseSector(uint32_t direccion) {
  writeEnable();

  SPI.beginTransaction(flashSPI);
  digitalWrite(CS_PIN, LOW);
  SPI.transfer(0x20);
  SPI.transfer((direccion >> 16) & 0xFF);
  SPI.transfer((direccion >> 8) & 0xFF);
  SPI.transfer(direccion & 0xFF);
  digitalWrite(CS_PIN, HIGH);
  SPI.endTransaction();

  waitBusy();
}

// ============================================================
// SETUP
// ============================================================

void setup() {
  Serial.begin(115200);
  delay(1000);

  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Borrando W25Q32");

  Serial.println();
  Serial.println("================================");
  Serial.println("BORRADO TOTAL W25Q32");
  Serial.println("================================");

  SPI.begin(SCK_PIN, MISO_PIN, MOSI_PIN, CS_PIN);
  pinMode(CS_PIN, OUTPUT);
  digitalWrite(CS_PIN, HIGH);

  uint32_t direccion = 0;
  uint32_t totalSectores = FLASH_SIZE_BYTES / SECTOR_SIZE;

  for (uint32_t sector = 0; sector < totalSectores; sector++) {
    eraseSector(direccion);
    direccion += SECTOR_SIZE;

    Serial.print("Sector ");
    Serial.print(sector + 1);
    Serial.print(" / ");
    Serial.println(totalSectores);

    // Actualizo el LCD cada 16 sectores para no frenar el borrado
    if ((sector + 1) % 16 == 0 || sector + 1 == totalSectores) {
      lcd.setCursor(0, 1);
      lcd.print(sector + 1);
      lcd.print("/");
      lcd.print(totalSectores);
      lcd.print(" ");
      lcd.print((sector + 1) * 100 / totalSectores);
      lcd.print("%   ");
    }
  }

  Serial.println();
  Serial.println("================================");
  Serial.println("MEMORIA COMPLETAMENTE BORRADA");
  Serial.println("================================");

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Memoria borrada");
  lcd.setCursor(0, 1);
  lcd.print("OK!");
}

void loop() {
}
