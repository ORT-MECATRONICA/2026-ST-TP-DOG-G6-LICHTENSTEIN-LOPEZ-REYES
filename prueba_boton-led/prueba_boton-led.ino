#include <SPI.h>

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

// ------------------------------------------------------------

void waitBusy() {

  while (readStatus() & 0x01) {
    delay(1);
  }
}

// ------------------------------------------------------------

void writeEnable() {

  SPI.beginTransaction(flashSPI);

  digitalWrite(CS_PIN, LOW);

  SPI.transfer(0x06);

  digitalWrite(CS_PIN, HIGH);

  SPI.endTransaction();
}

// ------------------------------------------------------------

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

  Serial.println();
  Serial.println("================================");
  Serial.println("BORRADO TOTAL W25Q32");
  Serial.println("================================");

  SPI.begin(
    SCK_PIN,
    MISO_PIN,
    MOSI_PIN,
    CS_PIN
  );

  pinMode(CS_PIN, OUTPUT);

  digitalWrite(CS_PIN, HIGH);

  uint32_t direccion = 0;

  uint32_t totalSectores =
    FLASH_SIZE_BYTES / SECTOR_SIZE;

  for (
    uint32_t sector = 0;
    sector < totalSectores;
    sector++
  ) {

    eraseSector(direccion);

    direccion += SECTOR_SIZE;

    Serial.print("Sector ");
    Serial.print(sector + 1);
    Serial.print(" / ");
    Serial.println(totalSectores);
  }

  Serial.println();
  Serial.println("================================");
  Serial.println("MEMORIA COMPLETAMENTE BORRADA");
  Serial.println("================================");
}

void loop() {
}