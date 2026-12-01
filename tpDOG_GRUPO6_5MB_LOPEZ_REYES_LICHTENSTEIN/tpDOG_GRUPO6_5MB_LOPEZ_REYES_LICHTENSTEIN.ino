// Grupo 6 - REYES LICHTENSTEIN LOPEZ
// TP Integrador IOT DOG  -  v2.1 (01/12): pines nuevos de la PCB
//   Cambios v2.1: LCD del menu se refresca solo al apretar un boton (no se pierden pulsaciones de OK),
//                 debug de botones por Serial, optoacoplador en GPIO23 (segun el esquematico)
//
// Librerías necesarias (Library Manager):
//   UniversalTelegramBot (witnessmenow), ArduinoJson, Adafruit BMP280 (+ Adafruit Unified Sensor),
//   LiquidCrystal I2C (Frank de Brabander), ld2410 (ncmreynolds), Adafruit INA219 (+ Adafruit BusIO)
// Librerías para MQTT (se instalan desde el repo de la materia, tp integrador):
//   AsyncMqttClient ("libreria para mqtt") y AsyncTCP (mqtt/Async_TCP.zip)
//   La ArduinoJson-6.x del repo sirve también para UniversalTelegramBot
//
// Estructura (un bloque por tab del docs):
//   BLOQUE 1: definiciones      BLOQUE 6: botones, menú y EEPROM
//   BLOQUE 2: setup y loop      BLOQUE 7: máquina de estados (tarea FSM)
//   BLOQUE 3: sensores y hora   BLOQUE 8: Telegram (tarea Telegram)
//   BLOQUE 4: ambiente y LED    BLOQUE 9: MQTT (tarea MQTT)
//   BLOQUE 5: LCD

// ############################################################
// BLOQUE 1: DEFINICIONES
// ############################################################

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>
#include <ArduinoJson.h>
#include <Adafruit_BMP280.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <Preferences.h>
#include <Adafruit_INA219.h>
#include <ld2410.h>
#include <time.h>
#include "AsyncMqttClient.h"

// ===================== PINES (según la PCB) =====================
#define PIN_LDR       35   // ADC1
#define PIN_GAS       4    // poti simulando el MQ-2. OJO: es ADC2, con WiFi prendido NO lee (ver leerSensores)
#define PIN_OPTO      23   // salida del PC817 (en el esquematico va a IO23; el GPIO5 "OUT" es la salida del radar)

#define PIN_RADAR_RX  17   // UART2, RX del ESP32 -> TX del HLK-LD2410 (si no anda, intercambiar con TX)
#define PIN_RADAR_TX  16   // UART2, TX del ESP32 -> RX del HLK-LD2410

#define PIN_LED1      12   // LED 1: ambiente NORMAL
#define PIN_LED2      14   // LED 2: ALERTA (fijo) / PELIGRO (parpadea)
#define PIN_RELE      13

// Dos buses I2C separados:
#define PIN_LCD_SDA   18   // I2C de 5V: display  -> Wire
#define PIN_LCD_SCL   19
#define PIN_SENS_SDA  21   // I2C de 3.3V: BMP280 e INA219 -> Wire1
#define PIN_SENS_SCL  22

// Pulsadores: pulsado = LOW (pull-up interno)
#define PIN_SW1       26   // pulsador 1: MENU
#define PIN_SW2       27   // pulsador 2: ARRIBA (+)
#define PIN_SW3       32   // pulsador 3: ABAJO (-)
#define PIN_SW4       14   // pulsador 4: OK
#define PIN_SW5       25   // pulsador 5: ATRAS

// ===================== WIFI =====================
const char* ssid = "MECA-IoT-V2";
const char* password = "IoT$2026";

// ===================== HORA (NTP) =====================
#define NTP_SERVER_1  "pool.ntp.org"
#define NTP_SERVER_2  "time.nist.gov"

// ===================== TELEGRAM =====================
#define BOT_TOKEN "8961614742:AAGbzkURelvMEPaz-07_cYa3em8MAabRFPc"
#define CHAT_ID   "8824795860"

WiFiClientSecure clienteSeguro;
UniversalTelegramBot bot(BOT_TOKEN, clienteSeguro);

// ===================== MQTT =====================
// Basado en Mqtt_2026_basico del profe (AsyncMqttClient + cola de datos). Se usa en el BLOQUE 9.
#define MQTT_HOST     IPAddress(192, 168, 10, 151)   // cambiar por la IP del broker de meca o del hall del 4
#define MQTT_PORT     1884
#define MQTT_USERNAME "esp32"
#define MQTT_PASSWORD "mirko15"
#define MQTT_PUB      "/esp32/datos_sensores"

// Número de dispositivo = número de grupo: 5A -> 11x, 5B -> 12x, 5C -> 13x (x = número de grupo)
const uint8_t name_device = 126;   // 5B grupo 6

AsyncMqttClient mqttClient;
TimerHandle_t mqttReconnectTimer;
TimerHandle_t wifiReconnectTimer;
char mqtt_payload[150];

// Un dato de la cola: lo que se manda en cada mensaje MQTT (formato del profe)
typedef struct {
  long time;      // timestamp (epoch)
  float T1;       // temperatura en grados
  float P1;       // presión (hPa, del BMP280)
  float luz;      // luz 0-99
  float G1;       // gas 0-99
  float cor;      // corriente (en A)
  bool pre;       // presencia (radar): 1 hay, 0 no hay
  bool oct;       // optoacoplador: 1 activo, 0 inactivo
  bool Alarma;    // 1 si el ambiente está en ALERTA o PELIGRO
} estructura;

// Cola circular: guarda los datos hasta que se puedan mandar (por si se cae el WiFi o el broker)
const int valor_max_struct = 1000;
estructura datos_struct[valor_max_struct];
estructura aux2;
int indice_entra = 0;
int indice_saca = 0;
bool flag_vacio = 1;

// ===================== SENSORES / OBJETOS =====================
Adafruit_BMP280 bmp(&Wire1);         // BMP280 en el bus de 3.3V (dirección 0x76, o 0x77)
LiquidCrystal_I2C lcd(0x27, 16, 2);  // dirección típica 0x27, cambiar a 0x3F si no arranca (usa Wire = bus de 5V)
ld2410 radar;
Adafruit_INA219 ina219;              // dirección 0x40 por defecto (se le pasa Wire1 en el begin)

// ===================== EEPROM (Preferences) =====================
Preferences prefs;

// ===================== ESTRUCTURA DE CONFIGURACIÓN =====================
// Todo lo que se guarda/carga de la EEPROM
struct ConfigSistema {
  int offsetGMT        = -3;     // Argentina por defecto
  int umbralTemp       = 30;     // °C
  int umbralLuz        = 90;     // %
  int umbralGas        = 60;     // %
  int umbralCorriente  = 1000;   // mA (alerta si supera)
  int umbralBateria    = 110;    // décimas de volt: 110 = 11.0 V (alerta si baja de esto)
  unsigned long intervaloMQTT = 10000; // ms
};
ConfigSistema config;

// ===================== ESTRUCTURA DE LECTURAS =====================
struct EstadoSensores {
  float temperatura = 0;
  float presion = 0;       // hPa
  int luzPorcentaje = 0;
  int gasPorcentaje = 0;
  bool optoActivo = false;
  bool presenciaDetectada = false;
  float corriente_mA = 0;
  float bateriaV = 0;
};
EstadoSensores lecturas;

// ===================== ENUMS =====================
// Nivel de alerta del ambiente (LED / relé / avisos)
enum EstadoAmbiente { NORMAL, ALERTA, PELIGRO };

// Máquina de estados del sistema (pantallas / menú)
typedef enum {
  INICIO,
  PANTALLA_PRINCIPAL,
  MENU_LISTA,
  MENU_EDITAR
} EstadoSistema;

// ===================== BOTONES =====================
// Cada botón tiene un número (así se pueden leer todos con un for)
#define B_MENU        0
#define B_ARRIBA      1
#define B_ABAJO       2
#define B_OK          3
#define B_ATRAS       4
#define CANT_BOTONES  5

// Pin de cada botón, en el mismo orden de arriba (0, 1, 2, 3, 4)
const int PIN_BOTON[CANT_BOTONES] = { PIN_SW1, PIN_SW2, PIN_SW3, PIN_SW4, PIN_SW5 };

// ===================== ÍTEMS DEL MENÚ =====================
// Cada ítem del menú tiene un número
#define ITEM_GMT        0
#define ITEM_TEMP       1
#define ITEM_LUZ        2
#define ITEM_GAS        3
#define ITEM_CORRIENTE  4
#define ITEM_BATERIA    5
#define ITEM_MQTT       6
#define CANT_ITEMS      7

// Datos de un ítem: cómo se llama, entre qué valores se puede poner y de a cuánto cambia
struct ItemMenu {
  const char* nombre;
  int minimo;
  int maximo;
  int paso;       // lo que suma o resta cada vez que apretás ARRIBA / ABAJO
};

// Una fila por ítem, en el orden de los números de arriba
ItemMenu items[CANT_ITEMS] = {
  //  nombre            mínimo  máximo  paso
  { "Offset GMT",         -12,     14,    1 },   // horas
  { "Umbral Temp",          0,     60,    1 },   // °C
  { "Umbral Luz",           0,    100,    5 },   // %
  { "Umbral Gas",           0,    100,    5 },   // %
  { "Umbral Corr.",         0,   3200,   50 },   // mA
  { "Umbral Bater.",       80,    140,    1 },   // décimas de volt (110 = 11.0 V)
  { "Interv. MQTT",         5,    600,    5 }    // segundos
};

// ===================== VARIABLES GLOBALES =====================
// Sensores
unsigned long ultimaLecturaSensores = 0;
const unsigned long INTERVALO_LECTURA_SENSORES = 2000; // ms
bool ina219OK = false;
bool bmpOK = false;

// Ambiente
EstadoAmbiente estadoAmbiente = NORMAL;
unsigned long ultimoParpadeoLED = 0;
bool ledEncendido = false;

// FSM / menú
EstadoSistema estadoSistema = INICIO;
int itemMenu = 0;
int valorEdicion = 0;
const unsigned long TIMEOUT_MENU_MS = 30000;  // sin tocar nada vuelve a la pantalla principal

// Botones (antirrebote + repetición al mantener ARRIBA/ABAJO)
const unsigned long ANTIREBOTE_MS = 30;
const unsigned long REPETICION_INICIAL_MS = 600;
const unsigned long REPETICION_MS = 150;
bool botonCrudo[CANT_BOTONES];
bool botonEstable[CANT_BOTONES];
bool botonEvento[CANT_BOTONES];
unsigned long botonTCambio[CANT_BOTONES];
unsigned long botonProxRepeticion[CANT_BOTONES];
unsigned long ultimaActividadBoton = 0;

// LCD
unsigned long ultimaActualizacionLCD = 0;
const unsigned long INTERVALO_LCD = 250; // ms

// Telegram: la FSM avisa a la tarea de Telegram cuando cambia el nivel del ambiente
const unsigned long INTERVALO_TELEGRAM = 1000;
volatile bool notificacionPendiente = false;
volatile EstadoAmbiente estadoANotificar = NORMAL;

// MQTT: se manda cada config.intervaloMQTT y se lee/encola cada el doble (igual que el código del profe:
// se manda el doble de seguido de lo que se lee, así si falla un envío la cola se vacía igual)
unsigned long ultimoEnvioMQTT = 0;
unsigned long ultimoEncoladoMQTT = 0;

// FreeRTOS
TaskHandle_t tareaFSMHandle;
TaskHandle_t tareaTelegramHandle;
TaskHandle_t tareaMQTTHandle;

// ===================== PROTOTIPOS =====================
// bloque 3
void leerSensores();
int mapearPorcentaje(int lecturaADC);
void configurarHora();
String horaCompleta();
String horaCorta();
// bloque 4
int contarSensoresFueraDeUmbral();
void actualizarEstadoAmbiente();
void controlarIndicadores(EstadoAmbiente estado);
// bloque 5
void lcdLinea(uint8_t fila, const char* texto);
const char* textoEstado(EstadoAmbiente e);
void actualizarLCD();
// bloque 6
void leerBotones();
String textoValor(int item, int v);
int leerItem(int item);
void escribirItem(int item, int v);
void cargarConfig();
void guardarConfig();
// bloque 7
void cicloFSM();
void tareaFSM(void *pvParameters);
// bloque 8
String resumenLecturas();
String resumenConfig();
void notificarCambioEstado(EstadoAmbiente estado);
void manejarMensaje(String texto, String chat_id);
void cicloTelegram();
void tareaTelegram(void *pvParameters);
// bloque 9
void setupmqtt();
void connectToWifi();
void connectToMqtt();
void WiFiEvent(WiFiEvent_t event);
void onMqttConnect(bool sessionPresent);
void onMqttDisconnect(AsyncMqttClientDisconnectReason reason);
void onMqttPublish(uint16_t packetId);
void fun_entra();
void fun_saca();
void fun_envio_mqtt();
void cicloMQTT();
void tareaMQTT(void *pvParameters);

// ############################################################
// BLOQUE 2: SETUP Y LOOP
// ############################################################

void setup() {
  Serial.begin(115200);

  pinMode(PIN_LED1, OUTPUT);
  pinMode(PIN_LED2, OUTPUT);
  pinMode(PIN_RELE, OUTPUT);
  digitalWrite(PIN_LED1, LOW);
  digitalWrite(PIN_LED2, LOW);
  digitalWrite(PIN_RELE, LOW);
  pinMode(PIN_OPTO, INPUT_PULLUP);
  analogReadResolution(12);

  for (int i = 0; i < CANT_BOTONES; i++) {
    // GPIO 34-39 no tienen pull-up interno: en esos pines el pull-up va en la PCB
    pinMode(PIN_BOTON[i], PIN_BOTON[i] >= 34 ? INPUT : INPUT_PULLUP);
  }

  // I2C: Wire (5V) para el LCD y Wire1 (3.3V) para los sensores.
  // Wire.begin con los pines va SIEMPRE antes de lcd.init(), así el LCD queda en 18/19.
  Wire.begin(PIN_LCD_SDA, PIN_LCD_SCL);
  Wire1.begin(PIN_SENS_SDA, PIN_SENS_SCL);

  lcd.init();
  lcd.backlight();
  lcdLinea(0, "IOT DOG");
  lcdLinea(1, "Iniciando...");

  // Radar de presencia (UART2)
  Serial2.begin(256000, SERIAL_8N1, PIN_RADAR_RX, PIN_RADAR_TX);
  radar.begin(Serial2);

  // Temperatura y presión (BMP280)
  bmpOK = bmp.begin(0x76);              // si no lo encuentra, probar 0x77
  if (!bmpOK) Serial.println("BMP280 no encontrado: temperatura y presion sin datos");

  // Sensor de corriente / tensión de batería
  ina219OK = ina219.begin(&Wire1);
  if (!ina219OK) Serial.println("INA219 no encontrado: corriente y bateria sin datos");

  cargarConfig();

  // WiFi fijo por ahora (después WiFiManager). Si no conecta en 15 s sigue igual:
  // el equipo funciona local (sensores, LCD, menú). La reconexión del WiFi y del broker
  // la manejan los timers de MQTT (BLOQUE 9), que reintentan solos cada 2 s.
  WiFi.mode(WIFI_STA);
  lcdLinea(1, "Conectando WiFi");
  setupmqtt();   // arma MQTT y llama a WiFi.begin(); cuando hay IP se conecta solo al broker
  Serial.print("Conectando WiFi");
  unsigned long inicioWiFi = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - inicioWiFi < 15000) {
    delay(500);
    Serial.print(".");
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi conectado, IP: " + WiFi.localIP().toString());
  } else {
    Serial.println("\nSin WiFi por ahora, sigo en modo local");
  }

  configurarHora();
  clienteSeguro.setCACert(TELEGRAM_CERTIFICATE_ROOT);

  lcdLinea(1, "Sistema listo");

  // Tarea de la FSM (sensores + menú + LCD) en core 0, Telegram y MQTT en core 1
  xTaskCreatePinnedToCore(tareaFSM, "FSM", 10000, NULL, 1, &tareaFSMHandle, 0);
  delay(500);
  xTaskCreatePinnedToCore(tareaTelegram, "Telegram", 16384, NULL, 1, &tareaTelegramHandle, 1);
  delay(500);
  xTaskCreatePinnedToCore(tareaMQTT, "MQTT", 8192, NULL, 1, &tareaMQTTHandle, 1);
  delay(500);
}

void loop() {
  // vacío a propósito: todo corre en las tareas de FreeRTOS
  vTaskDelay(1000 / portTICK_PERIOD_MS);
}

// ############################################################
// BLOQUE 3: SENSORES Y HORA
// ############################################################

void leerSensores() {
  // ---- Temperatura y presión (BMP280) ----
  if (bmpOK) {
    lecturas.temperatura = bmp.readTemperature();
    lecturas.presion = bmp.readPressure() / 100.0F;   // Pa -> hPa
  }

  // ---- Luz (LDR) y gas ----
  lecturas.luzPorcentaje = mapearPorcentaje(analogRead(PIN_LDR));
  // OJO: PIN_GAS (GPIO4) es ADC2. Mientras el WiFi está prendido el ESP32 no deja leer el ADC2,
  // así que acá el gas puede dar 0 o cualquier cosa. Se arregla pasando el pote a un pin ADC1 (32-39).
  lecturas.gasPorcentaje = mapearPorcentaje(analogRead(PIN_GAS));

  // ---- Optoacoplador (PC817: con 12V en la bornera el pin queda en LOW) ----
  lecturas.optoActivo = (digitalRead(PIN_OPTO) == LOW);

  // ---- Radar de presencia ----
  lecturas.presenciaDetectada = radar.presenceDetected();

  // ---- Corriente y tensión de batería (INA219) ----
  if (ina219OK) {
    lecturas.corriente_mA = ina219.getCurrent_mA();
    lecturas.bateriaV = ina219.getBusVoltage_V();
  }

  // Debug por Serial
  Serial.println("---- Lecturas " + horaCompleta() + " ----");
  Serial.print("Temp: ");       Serial.print(lecturas.temperatura);   Serial.println(" C");
  Serial.print("Presion: ");    Serial.print(lecturas.presion);       Serial.println(" hPa");
  Serial.print("Luz: ");        Serial.print(lecturas.luzPorcentaje); Serial.println(" %");
  Serial.print("Gas: ");        Serial.print(lecturas.gasPorcentaje); Serial.println(" %");
  Serial.print("Corriente: ");  Serial.print(lecturas.corriente_mA);  Serial.println(" mA");
  Serial.print("Bateria: ");    Serial.print(lecturas.bateriaV);      Serial.println(" V");
  Serial.print("Opto: ");       Serial.println(lecturas.optoActivo ? "activo" : "inactivo");
  Serial.print("Presencia: ");  Serial.println(lecturas.presenciaDetectada ? "si" : "no");
}

int mapearPorcentaje(int lecturaADC) {
  // ESP32 ADC de 12 bits: 0-4095
  // Si el sensor queda invertido (a más luz/gas, menos voltaje), cambiar por:
  // return map(lecturaADC, 0, 4095, 100, 0);
  return map(lecturaADC, 0, 4095, 0, 100);
}

// Pone en hora el ESP32 por NTP usando el offset GMT de la config.
// Se llama en el setup y cada vez que se cambia el offset desde el menú.
void configurarHora() {
  configTime(config.offsetGMT * 3600, 0, NTP_SERVER_1, NTP_SERVER_2);
}

// "dd/mm/aaaa hh:mm:ss" o "sin hora" si todavía no sincronizó
String horaCompleta() {
  struct tm t;
  if (!getLocalTime(&t, 0)) return "sin hora";
  char buf[24];
  strftime(buf, sizeof(buf), "%d/%m/%Y %H:%M:%S", &t);
  return String(buf);
}

// "hh:mm" o "--:--" si todavía no sincronizó
String horaCorta() {
  struct tm t;
  if (!getLocalTime(&t, 0)) return "--:--";
  char buf[8];
  strftime(buf, sizeof(buf), "%H:%M", &t);
  return String(buf);
}

// ############################################################
// BLOQUE 4: AMBIENTE (UMBRALES, LED Y RELÉ)
// ############################################################

// Cuenta cuántos sensores están fuera de su umbral
int contarSensoresFueraDeUmbral() {
  int n = 0;
  if (lecturas.temperatura   > config.umbralTemp)    n++;
  if (lecturas.luzPorcentaje > config.umbralLuz)     n++;
  if (lecturas.gasPorcentaje > config.umbralGas)     n++;
  if (ina219OK) {
    if (lecturas.corriente_mA > config.umbralCorriente) n++;
    // Batería baja. Se ignora si marca ~0 V (equipo alimentado solo por USB, sin los 12 V)
    if (lecturas.bateriaV > 1.0 && lecturas.bateriaV < config.umbralBateria / 10.0) n++;
  }
  return n;
}

// Transiciones del nivel del ambiente: NORMAL <-> ALERTA <-> PELIGRO
void actualizarEstadoAmbiente() {
  int n = contarSensoresFueraDeUmbral();
  EstadoAmbiente siguiente = estadoAmbiente;

  switch (estadoAmbiente) {
    case NORMAL:
      if (n >= 2) siguiente = PELIGRO;
      else if (n == 1) siguiente = ALERTA;
      break;
    case ALERTA:
      if (n >= 2) siguiente = PELIGRO;
      else if (n == 0) siguiente = NORMAL;
      break;
    case PELIGRO:
      if (n == 0) siguiente = NORMAL;
      else if (n == 1) siguiente = ALERTA;
      break;
  }

  if (siguiente != estadoAmbiente) {
    estadoAmbiente = siguiente;
    estadoANotificar = siguiente;     // la tarea de Telegram avisa (una sola vez por cambio)
    notificacionPendiente = true;
  }
}

// LEDs (patrón según estado) y relé
void controlarIndicadores(EstadoAmbiente estado) {
  switch (estado) {
    case NORMAL:
      digitalWrite(PIN_LED1, HIGH);  // LED 1 prendido = todo bien
      digitalWrite(PIN_LED2, LOW);
      digitalWrite(PIN_RELE, LOW);
      break;

    case ALERTA:
      digitalWrite(PIN_LED1, LOW);
      digitalWrite(PIN_LED2, HIGH);  // LED 2 fijo
      digitalWrite(PIN_RELE, LOW);
      break;

    case PELIGRO:
      digitalWrite(PIN_LED1, LOW);
      // LED 2 parpadeo rápido, no bloqueante
      if (millis() - ultimoParpadeoLED >= 300) {
        ledEncendido = !ledEncendido;
        digitalWrite(PIN_LED2, ledEncendido);
        ultimoParpadeoLED = millis();
      }
      digitalWrite(PIN_RELE, HIGH);
      break;
  }
}

// ############################################################
// BLOQUE 5: LCD (16x2)
// ############################################################

// Escribe una línea completa de 16 caracteres (rellena con espacios, así no hace falta lcd.clear()
// y la pantalla no parpadea)
void lcdLinea(uint8_t fila, const char* texto) {
  char buf[17];
  snprintf(buf, sizeof(buf), "%-16.16s", texto);
  lcd.setCursor(0, fila);
  lcd.print(buf);
}

const char* textoEstado(EstadoAmbiente e) {
  switch (e) {
    case NORMAL:  return "OK";
    case ALERTA:  return "ALERTA";
    case PELIGRO: return "PELIGRO";
  }
  return "?";
}

void actualizarLCD() {
  if (estadoSistema == INICIO) return;
  if (millis() - ultimaActualizacionLCD < INTERVALO_LCD) return;
  ultimaActualizacionLCD = millis();

  char l1[40];
  char l2[40];

  switch (estadoSistema) {
    case PANTALLA_PRINCIPAL:
      // Alterna cada 3 s entre dos pantallas
      if ((millis() / 3000) % 2 == 0) {
        snprintf(l1, sizeof(l1), "%-8s%4.1f%cC", textoEstado(estadoAmbiente), lecturas.temperatura, 223);
        snprintf(l2, sizeof(l2), "L%d G%d %dhP", lecturas.luzPorcentaje, lecturas.gasPorcentaje, (int)lecturas.presion);
      } else {
        if (ina219OK) {
          snprintf(l1, sizeof(l1), "I:%4dmA B:%4.1fV", (int)lecturas.corriente_mA, lecturas.bateriaV);
        } else {
          snprintf(l1, sizeof(l1), "I:N/D   B:N/D");
        }
        snprintf(l2, sizeof(l2), "P:%s O:%s %s",
                 lecturas.presenciaDetectada ? "SI" : "NO",
                 lecturas.optoActivo ? "ON" : "OFF",
                 horaCorta().c_str());
      }
      break;

    case MENU_LISTA:
      snprintf(l1, sizeof(l1), "> %s", items[itemMenu].nombre);
      snprintf(l2, sizeof(l2), "%s (%d/%d)", textoValor(itemMenu, leerItem(itemMenu)).c_str(), itemMenu + 1, CANT_ITEMS);
      break;

    case MENU_EDITAR:
      snprintf(l1, sizeof(l1), "* %s", items[itemMenu].nombre);
      snprintf(l2, sizeof(l2), "Nuevo: %s", textoValor(itemMenu, valorEdicion).c_str());
      break;

    default:
      return;
  }

  lcdLinea(0, l1);
  lcdLinea(1, l2);
}

// ############################################################
// BLOQUE 6: BOTONES, MENÚ Y EEPROM
// ############################################################

// Lee los 5 pulsadores con antirrebote y genera un evento por cada pulsación
// (ARRIBA y ABAJO repiten si se mantienen apretados)
void leerBotones() {
  unsigned long ahora = millis();

  for (int i = 0; i < CANT_BOTONES; i++) {
    botonEvento[i] = false;

    bool crudo = (digitalRead(PIN_BOTON[i]) == LOW);   // pulsado = LOW
    if (crudo != botonCrudo[i]) {
      botonCrudo[i] = crudo;
      botonTCambio[i] = ahora;
    }

    if ((ahora - botonTCambio[i]) >= ANTIREBOTE_MS && crudo != botonEstable[i]) {
      botonEstable[i] = crudo;
      if (crudo) {
        botonEvento[i] = true;
        botonProxRepeticion[i] = ahora + REPETICION_INICIAL_MS;
      }
    }

    if (botonEstable[i] && (i == B_ARRIBA || i == B_ABAJO) && ahora >= botonProxRepeticion[i]) {
      botonEvento[i] = true;
      botonProxRepeticion[i] = ahora + REPETICION_MS;
    }

    if (botonEvento[i]) ultimaActividadBoton = ahora;
    // Debug: muestra qué botón se apretó (0 MENU, 1 ARRIBA, 2 ABAJO, 3 OK, 4 ATRAS)
    if (botonEvento[i]) Serial.printf("Boton %d (GPIO %d)\n", i, PIN_BOTON[i]);
  }
}

// Valor de un ítem como texto, con su unidad
String textoValor(int item, int v) {
  switch (item) {
    case ITEM_GMT:       return "GMT" + String(v >= 0 ? "+" : "") + String(v);
    case ITEM_TEMP:      return String(v) + " C";
    case ITEM_LUZ:
    case ITEM_GAS:       return String(v) + " %";
    case ITEM_CORRIENTE: return String(v) + " mA";
    case ITEM_BATERIA:   return String(v / 10.0, 1) + " V";
    case ITEM_MQTT:      return String(v) + " s";
  }
  return "";
}

int leerItem(int item) {
  switch (item) {
    case ITEM_GMT:       return config.offsetGMT;
    case ITEM_TEMP:      return config.umbralTemp;
    case ITEM_LUZ:       return config.umbralLuz;
    case ITEM_GAS:       return config.umbralGas;
    case ITEM_CORRIENTE: return config.umbralCorriente;
    case ITEM_BATERIA:   return config.umbralBateria;
    case ITEM_MQTT:      return (int)(config.intervaloMQTT / 1000);   // el menú lo muestra en segundos
  }
  return 0;
}

void escribirItem(int item, int v) {
  switch (item) {
    case ITEM_GMT:       config.offsetGMT = v;       break;
    case ITEM_TEMP:      config.umbralTemp = v;      break;
    case ITEM_LUZ:       config.umbralLuz = v;       break;
    case ITEM_GAS:       config.umbralGas = v;       break;
    case ITEM_CORRIENTE: config.umbralCorriente = v; break;
    case ITEM_BATERIA:   config.umbralBateria = v;   break;
    case ITEM_MQTT:      config.intervaloMQTT = (unsigned long)v * 1000UL; break;
  }
}

// Carga la config guardada (o deja los valores por defecto si es la primera vez)
void cargarConfig() {
  prefs.begin("config", false);
  config.offsetGMT       = prefs.getInt("offsetGMT", config.offsetGMT);
  config.umbralTemp      = prefs.getInt("umbralTemp", config.umbralTemp);
  config.umbralLuz       = prefs.getInt("umbralLuz", config.umbralLuz);
  config.umbralGas       = prefs.getInt("umbralGas", config.umbralGas);
  config.umbralCorriente = prefs.getInt("umbralCorr", config.umbralCorriente);
  config.umbralBateria   = prefs.getInt("umbralBat", config.umbralBateria);
  config.intervaloMQTT   = prefs.getULong("intervMQTT", config.intervaloMQTT);

  Serial.println("Config cargada de EEPROM:");
  Serial.print("  Offset GMT: ");      Serial.println(config.offsetGMT);
  Serial.print("  Umbral temp: ");     Serial.println(config.umbralTemp);
  Serial.print("  Umbral luz: ");      Serial.println(config.umbralLuz);
  Serial.print("  Umbral gas: ");      Serial.println(config.umbralGas);
  Serial.print("  Umbral corriente: "); Serial.println(config.umbralCorriente);
  Serial.print("  Umbral bateria: ");  Serial.println(config.umbralBateria);
}

// Guarda toda la config en la EEPROM (flash NVS del ESP32)
void guardarConfig() {
  prefs.putInt("offsetGMT", config.offsetGMT);
  prefs.putInt("umbralTemp", config.umbralTemp);
  prefs.putInt("umbralLuz", config.umbralLuz);
  prefs.putInt("umbralGas", config.umbralGas);
  prefs.putInt("umbralCorr", config.umbralCorriente);
  prefs.putInt("umbralBat", config.umbralBateria);
  prefs.putULong("intervMQTT", config.intervaloMQTT);
  Serial.println("Config guardada en EEPROM");
}

// ############################################################
// BLOQUE 7: MÁQUINA DE ESTADOS (tarea FSM, core 0)
// ############################################################
// Estados:  INICIO -> PANTALLA_PRINCIPAL <-> MENU_LISTA <-> MENU_EDITAR
//   PANTALLA_PRINCIPAL --[MENU]--> MENU_LISTA
//   MENU_LISTA   --[ARRIBA/ABAJO]--> cambia de ítem
//   MENU_LISTA   --[OK]-->  MENU_EDITAR     --[ATRAS/MENU]--> PANTALLA_PRINCIPAL
//   MENU_EDITAR  --[ARRIBA/ABAJO]--> cambia el valor
//   MENU_EDITAR  --[OK]--> guarda en EEPROM y vuelve a MENU_LISTA
//   MENU_EDITAR  --[ATRAS]--> cancela y vuelve a MENU_LISTA
//   MENU_*       --[30 s sin tocar nada]--> PANTALLA_PRINCIPAL
// Los sensores, los LEDs/relé y las alertas siguen funcionando en todos los estados.

void cicloFSM() {
  radar.read();      // hay que llamarlo seguido, no solo cuando toca leer
  leerBotones();
  bool huboEvento = false;
  for (int i = 0; i < CANT_BOTONES; i++) if (botonEvento[i]) huboEvento = true;

  // Lectura de sensores + evaluación del ambiente (en cualquier estado)
  if (millis() - ultimaLecturaSensores >= INTERVALO_LECTURA_SENSORES) {
    leerSensores();
    actualizarEstadoAmbiente();
    ultimaLecturaSensores = millis();
  }
  controlarIndicadores(estadoAmbiente);   // se llama seguido para que el parpadeo no se trabe

  switch (estadoSistema) {
    case INICIO:
      leerSensores();
      actualizarEstadoAmbiente();
      ultimaLecturaSensores = millis();
      estadoSistema = PANTALLA_PRINCIPAL;
      break;

    case PANTALLA_PRINCIPAL:
      if (botonEvento[B_MENU]) {
        itemMenu = 0;
        estadoSistema = MENU_LISTA;
        ultimaActualizacionLCD = 0;
      }
      break;

    case MENU_LISTA:
      if (botonEvento[B_ARRIBA]) itemMenu = (itemMenu + CANT_ITEMS - 1) % CANT_ITEMS;
      if (botonEvento[B_ABAJO])  itemMenu = (itemMenu + 1) % CANT_ITEMS;
      if (botonEvento[B_OK]) {
        valorEdicion = leerItem(itemMenu);
        estadoSistema = MENU_EDITAR;
      }
      if (botonEvento[B_ATRAS] || botonEvento[B_MENU]) {
        estadoSistema = PANTALLA_PRINCIPAL;
      }
      if (huboEvento) ultimaActualizacionLCD = 0;   // refresca solo si se apretó algo
      break;

    case MENU_EDITAR:
      if (botonEvento[B_ARRIBA]) {
        valorEdicion = constrain(valorEdicion + items[itemMenu].paso, items[itemMenu].minimo, items[itemMenu].maximo);
      }
      if (botonEvento[B_ABAJO]) {
        valorEdicion = constrain(valorEdicion - items[itemMenu].paso, items[itemMenu].minimo, items[itemMenu].maximo);
      }
      if (botonEvento[B_OK]) {
        escribirItem(itemMenu, valorEdicion);
        guardarConfig();
        if (itemMenu == ITEM_GMT) configurarHora();   // aplica el nuevo offset
        actualizarEstadoAmbiente();                   // re-evalúa con el umbral nuevo
        estadoSistema = MENU_LISTA;
      }
      if (botonEvento[B_ATRAS]) {
        estadoSistema = MENU_LISTA;                   // cancela, no guarda
      }
      if (botonEvento[B_MENU]) {
        estadoSistema = PANTALLA_PRINCIPAL;
      }
      if (huboEvento) ultimaActualizacionLCD = 0;   // refresca solo si se apretó algo
      break;
  }

  // Salir solo del menú si pasó mucho tiempo sin tocar botones
  if (estadoSistema != PANTALLA_PRINCIPAL && estadoSistema != INICIO &&
      millis() - ultimaActividadBoton > TIMEOUT_MENU_MS) {
    estadoSistema = PANTALLA_PRINCIPAL;
  }

  actualizarLCD();
}

void tareaFSM(void *pvParameters) {
  for (;;) {
    cicloFSM();
    vTaskDelay(10 / portTICK_PERIOD_MS);
  }
}

// ############################################################
// BLOQUE 8: TELEGRAM (tarea Telegram, core 1)
// ############################################################

String resumenLecturas() {
  EstadoSensores s = lecturas;   // copia, así no cambia mientras armamos el mensaje
  String r = "Hora: " + horaCompleta() + "\n";
  r += "Temp: " + String(s.temperatura, 1) + " C\n";
  r += "Presion: " + String(s.presion, 0) + " hPa\n";
  r += "Luz: " + String(s.luzPorcentaje) + " %\n";
  r += "Gas: " + String(s.gasPorcentaje) + " %\n";
  if (ina219OK) {
    r += "Corriente: " + String(s.corriente_mA, 0) + " mA\n";
    r += "Bateria: " + String(s.bateriaV, 1) + " V\n";
  } else {
    r += "Corriente y bateria: sin datos\n";
  }
  r += "Opto: " + String(s.optoActivo ? "activo" : "inactivo") + "\n";
  r += "Presencia: " + String(s.presenciaDetectada ? "si" : "no");
  return r;
}

String resumenConfig() {
  String r = "Configuracion actual:\n";
  for (int i = 0; i < CANT_ITEMS; i++) {
    r += String(items[i].nombre) + ": " + textoValor(i, leerItem(i)) + "\n";
  }
  return r;
}

// Manda un mensaje a Telegram solo cuando cambia el nivel del ambiente
void notificarCambioEstado(EstadoAmbiente estado) {
  String mensaje;
  switch (estado) {
    case NORMAL:
      mensaje = "Todo en orden, valores dentro de los umbrales.\n" + resumenLecturas();
      break;
    case ALERTA:
      mensaje = "ALERTA: un sensor supero su umbral.\n" + resumenLecturas();
      break;
    case PELIGRO:
      mensaje = "PELIGRO: varios sensores superaron su umbral a la vez.\n" + resumenLecturas();
      break;
  }
  bot.sendMessage(CHAT_ID, mensaje, "");
}

// Comandos que se le pueden mandar al bot
void manejarMensaje(String texto, String chat_id) {
  Serial.println(texto);

  if (texto == "/start") {
    bot.sendMessage(chat_id,
      "Hola, soy IOT DOG.\nComandos disponibles:\n/estado - lecturas y nivel actual\n/temp - temperatura\n/config - umbrales guardados", "");
  }
  else if (texto == "/estado") {
    bot.sendMessage(chat_id, "Estado: " + String(textoEstado(estadoAmbiente)) + "\n" + resumenLecturas(), "");
  }
  else if (texto == "/temp") {
    bot.sendMessage(chat_id, "Temperatura actual: " + String(lecturas.temperatura, 2) + " C", "");
  }
  else if (texto == "/config") {
    bot.sendMessage(chat_id, resumenConfig(), "");
  }
  else {
    bot.sendMessage(chat_id, "Comando no reconocido. Usa /start para ver los comandos.", "");
  }
}

void cicloTelegram() {
  static unsigned long ultimoBot = 0;
  static bool avisoInicioEnviado = false;

  // Sin WiFi no hace nada. La reconexión la hace el timer wifiReconnectTimer (BLOQUE 9)
  if (WiFi.status() != WL_CONNECTED) return;

  if (!avisoInicioEnviado) {
    bot.sendMessage(CHAT_ID, "IOT DOG iniciado correctamente", "");
    avisoInicioEnviado = true;
  }

  // Aviso por cambio de nivel (lo marca la FSM)
  if (notificacionPendiente) {
    EstadoAmbiente estado = estadoANotificar;
    notificacionPendiente = false;
    notificarCambioEstado(estado);
  }

  // Mensajes nuevos
  if (millis() - ultimoBot > INTERVALO_TELEGRAM) {
    int nuevosMensajes = bot.getUpdates(bot.last_message_received + 1);
    while (nuevosMensajes) {
      for (int i = 0; i < nuevosMensajes; i++) {
        manejarMensaje(bot.messages[i].text, bot.messages[i].chat_id);
      }
      nuevosMensajes = bot.getUpdates(bot.last_message_received + 1);
    }
    ultimoBot = millis();
  }
  // El envío por MQTT va en su propia tarea (BLOQUE 9), así no se traba cuando Telegram tarda
}

void tareaTelegram(void *pvParameters) {
  for (;;) {
    cicloTelegram();
    vTaskDelay(10 / portTICK_PERIOD_MS);
  }
}

// ############################################################
// BLOQUE 9: MQTT (tarea MQTT, core 1)
// ############################################################
// Basado en Mqtt_2026_basico del profe. Cada config.intervaloMQTT * 2 se guarda una lectura
// en la cola (con la hora) y cada config.intervaloMQTT se manda un dato de la cola al broker.
// Si no hay WiFi o broker, los datos quedan guardados en la cola y se mandan cuando vuelve.
//
// Mensaje (formato del profe, separado por &):
//   dispositivo&hora&temp&presion&luz&gas&corriente&presencia opto&alarma
//   (presencia y opto van pegados, sin & en el medio, igual que en el código del profe)

void setupmqtt() {
  mqttReconnectTimer = xTimerCreate("mqttTimer", pdMS_TO_TICKS(2000), pdFALSE, (void*)0, reinterpret_cast<TimerCallbackFunction_t>(connectToMqtt));
  wifiReconnectTimer = xTimerCreate("wifiTimer", pdMS_TO_TICKS(2000), pdFALSE, (void*)0, reinterpret_cast<TimerCallbackFunction_t>(connectToWifi));
  WiFi.onEvent(WiFiEvent);
  mqttClient.onConnect(onMqttConnect);
  mqttClient.onDisconnect(onMqttDisconnect);
  mqttClient.onPublish(onMqttPublish);
  mqttClient.setServer(MQTT_HOST, MQTT_PORT);
  mqttClient.setCredentials(MQTT_USERNAME, MQTT_PASSWORD);
  connectToWifi();
}

void connectToWifi() {
  Serial.println("Connecting to Wi-Fi...");
  WiFi.begin(ssid, password);
}

void connectToMqtt() {
  Serial.println("Connecting to MQTT...");
  mqttClient.connect();
}

void WiFiEvent(WiFiEvent_t event) {
  Serial.printf("[WiFi-event] event: %d\n", event);
  switch (event) {
    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
      Serial.println("WiFi connected");
      Serial.println("IP address: ");
      Serial.println(WiFi.localIP());
      connectToMqtt();
      break;
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
      Serial.println("WiFi lost connection");
      xTimerStop(mqttReconnectTimer, 0);   // no reconectar al broker mientras se reconecta el WiFi
      xTimerStart(wifiReconnectTimer, 0);
      break;
    default:
      break;
  }
}

////////////////NO TOCAR FUNCIONES MQTT///////////////////////////////////
void onMqttConnect(bool sessionPresent) {
  Serial.println("Connected to MQTT.");
  Serial.print("Session present: ");
  Serial.println(sessionPresent);
}

////////////////NO TOCAR FUNCIONES MQTT///////////////////////////////////
void onMqttDisconnect(AsyncMqttClientDisconnectReason reason) {
  Serial.println("Disconnected from MQTT.");
  if (WiFi.isConnected()) {
    xTimerStart(mqttReconnectTimer, 0);
  }
}

////////////////NO TOCAR FUNCIONES MQTT///////////////////////////////////
void onMqttPublish(uint16_t packetId) {
  Serial.print("Publish acknowledged.");
  Serial.print(" packetId: ");
  Serial.println(packetId);
}

// Guarda en la cola las lecturas actuales (las actualiza la FSM, BLOQUE 3) con la hora
void fun_entra() {
  long timestamp = time(NULL);
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo, 0)) {
    Serial.println("MQTT: todavia no hay hora (NTP), no guardo el dato");
    return;
  }

  EstadoSensores s = lecturas;   // copia, así no cambia mientras la guardamos

  datos_struct[indice_entra].time   = timestamp;
  datos_struct[indice_entra].T1     = s.temperatura;
  datos_struct[indice_entra].P1     = s.presion;              // hPa
  datos_struct[indice_entra].luz    = s.luzPorcentaje;
  datos_struct[indice_entra].G1     = s.gasPorcentaje;
  datos_struct[indice_entra].cor    = s.corriente_mA / 1000.0; // mA -> A
  datos_struct[indice_entra].pre    = s.presenciaDetectada;
  datos_struct[indice_entra].oct    = s.optoActivo;
  datos_struct[indice_entra].Alarma = (estadoAmbiente != NORMAL);

  indice_entra++;
  if (indice_entra >= valor_max_struct) indice_entra = 0;   // cola circular
  Serial.print("MQTT: dato guardado en la cola (" + horaCompleta() + "), ientra: ");
  Serial.println(indice_entra);
}

// Saca el dato más viejo de la cola y lo deja en aux2 (flag_vacio = 1 si no había nada)
void fun_saca() {
  if (indice_saca != indice_entra) {
    aux2 = datos_struct[indice_saca];
    flag_vacio = 0;

    indice_saca++;
    if (indice_saca >= valor_max_struct) indice_saca = 0;
    Serial.print("MQTT: saco valores de la cola, isaca: ");
    Serial.println(indice_saca);
  } else {
    flag_vacio = 1;   // no hay datos
  }
}

// Manda un dato de la cola al broker (solo si hay conexión, si no queda guardado)
void fun_envio_mqtt() {
  if (!mqttClient.connected()) {
    Serial.println("MQTT: sin conexion al broker, los datos quedan en la cola");
    return;
  }

  fun_saca();   // veo si hay valores nuevos
  if (flag_vacio == 0) {
    // genero el string a enviar (mismo formato que el código del profe)
    snprintf(mqtt_payload, sizeof(mqtt_payload), "%u&%ld&%.2f&%.2f&%.2f&%.2f&%.2f&%u%u&%u",
             name_device, aux2.time, aux2.T1, aux2.P1, aux2.luz, aux2.G1, aux2.cor,
             aux2.pre, aux2.oct, aux2.Alarma);
    aux2 = estructura();   // limpio valores

    Serial.print("Publish message: ");
    Serial.println(mqtt_payload);
    mqttClient.publish(MQTT_PUB, 1, true, mqtt_payload);
  } else {
    Serial.println("MQTT: no hay valores nuevos");
  }
}

void cicloMQTT() {
  unsigned long ahora = millis();

  if (ahora - ultimoEnvioMQTT >= config.intervaloMQTT) {
    ultimoEnvioMQTT = ahora;
    fun_envio_mqtt();
  }
  if (ahora - ultimoEncoladoMQTT >= config.intervaloMQTT * 2) {
    ultimoEncoladoMQTT = ahora;
    fun_entra();
  }
}

void tareaMQTT(void *pvParameters) {
  for (;;) {
    cicloMQTT();
    vTaskDelay(50 / portTICK_PERIOD_MS);
  }
}
