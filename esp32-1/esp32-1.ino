//INCUBADORA NEONATAL - ESP32 #1 (Sensores + Actuadores)
#include <Wire.h>
#include <U8g2lib.h>
#include <DHT.h>
#include <MAX30105.h>
#include <heartRate.h>
#include <spo2_algorithm.h>
#include "BluetoothSerial.h"

//CONFIGURACIÓN DE PINES
#define PIN_DHT11       4
#define PIN_RELE_CALOR  25
#define PIN_RELE_VENTI  26
#define PIN_BUZZER      27

//Serial2 para comunicación con ESP32 #2
#define PIN_TX2  17
#define PIN_RX2  16

//Con cuantas muestras se llena el buffer del Max
const byte LONGITUD_BUFFER_SPO2 = 100;

//OLED y Max
U8G2_SH1106_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE, 22, 21);
DHT dht(PIN_DHT11, DHT11);
MAX30105 particleSensor;
BluetoothSerial Serial_BT;

//Inicialización de variables
float tempSuperficial = 0.0;
float tempAmbiente    = 0.0;
float humedad         = 0.0;
float spo2            = 0.0;
float frecCardiaca    = 0.0;
bool  spo2Valido      = false;
bool  fcValido        = false;
bool  calefactorON    = false;
bool  ventiladorON    = false;
bool  alarmaActiva    = false;
bool modoManualCalef  = false;
bool modoManualVenti  = false;


uint32_t irBuffer[LONGITUD_BUFFER_SPO2];
uint32_t redBuffer[LONGITUD_BUFFER_SPO2];
int32_t  spo2Raw;
int8_t   spo2ValidRaw;
int32_t  fcRaw;
int8_t   fcValidRaw;

unsigned long ultimaLectDHT      = 0;
unsigned long ultimaLectMax      = 0;
unsigned long ultimaActualizOLED = 0;
unsigned long ultimaBuzzer       = 0;
unsigned long ultimaImpresion    = 0;
unsigned long ultimaEnvioBT = 0;

//Definir los intervalos de lectura y acción en el loop
const unsigned long INTERVALO_DHT    = 2000;
const unsigned long INTERVALO_MAX    = 4000;
const unsigned long INTERVALO_OLED   = 1000;
const unsigned long INTERVALO_BUZZER = 100;
const unsigned long INTERVALO_BT = 2000;


void setup() {
  Serial.begin(115200);

  Serial2.begin(115200, SERIAL_8N1, PIN_RX2, PIN_TX2);
  Serial.println("=== INCUBADORA NEONATAL ESP32 1 ===");

  pinMode(PIN_RELE_CALOR, OUTPUT);
  pinMode(PIN_RELE_VENTI, OUTPUT);
  pinMode(PIN_BUZZER,     OUTPUT);

  apagarCalefactor();
  apagarVentilador();
  digitalWrite(PIN_BUZZER, LOW);

  Serial_BT.begin("Incubadora_Neo");
  Serial.println("Bluetooth iniciado — buscar 'Incubadora_Neo'");

  dht.begin();

  oled.begin();
  oled.clearBuffer();
  oled.sendBuffer();
  pantallaBienvenida();
  delay(2500);

  if (!particleSensor.begin(Wire, I2C_SPEED_FAST)) {
    Serial.println("ADVERTENCIA: MAX30102 no detectado.");
  } else {
    particleSensor.setup();
    particleSensor.setPulseAmplitudeRed(0x0A);
    particleSensor.setPulseAmplitudeIR(0x0A);
    particleSensor.setPulseAmplitudeGreen(0);
    particleSensor.enableDIETEMPRDY();
    Serial.println("MAX30102 inicializado OK");
  }
}


void loop() {
  unsigned long ahora = millis();
  recibirBluetooth();

  if (ahora - ultimaLectDHT >= INTERVALO_DHT) {
    ultimaLectDHT = ahora;
    leerDHT11();
  }
  if (ahora - ultimaLectMax >= INTERVALO_MAX) {
    ultimaLectMax = ahora;
    leerMAX30102();
  }
  controlarCalefactor();
  controlarVentilador();
  verificarAlarmas();
  if (alarmaActiva && (ahora - ultimaBuzzer >= INTERVALO_BUZZER)) {
    ultimaBuzzer = ahora;
    digitalWrite(PIN_BUZZER, !digitalRead(PIN_BUZZER));
  } else if (!alarmaActiva) {
    digitalWrite(PIN_BUZZER, LOW);
  }
  if (ahora - ultimaActualizOLED >= INTERVALO_OLED) {
    ultimaActualizOLED = ahora;
    actualizarOLED();
  }
  if (ahora - ultimaEnvioBT >= INTERVALO_BT) {
    ultimaEnvioBT = ahora;
    enviarDatosBluetooth();
  }
  if (ahora - ultimaImpresion >= 3000) {
    ultimaImpresion = ahora;
    imprimirSerial();   
  }
}

//Funciones sensores
void leerDHT11() {
  float h = dht.readHumidity();
  float t = dht.readTemperature();
  if (!isnan(h) && !isnan(t)) {
    humedad      = h;
    tempAmbiente = t;
  } else {
    Serial.println("ADVERTENCIA: Fallo lectura DHT11");
  }
}

void leerMAX30102() {
  float tempChip = particleSensor.readTemperature();
  if (tempChip > 0.0 && tempChip < 45.0) {
    tempSuperficial = tempChip + 1.0;  
    //El sensor tiene un termómetro interno para compensar la deriva del circuito óptico, por eso se le suma 1
  }
//Llenado del buffer con las 100 muestras
  for (byte i = 0; i < LONGITUD_BUFFER_SPO2; i++) {
    //El sensor muestrea a una frecuencia menor de la del microcontrolador
    while (!particleSensor.available()) particleSensor.check();
    redBuffer[i] = particleSensor.getRed();
    irBuffer[i]  = particleSensor.getIR();
    particleSensor.nextSample();
  }

  maxim_heart_rate_and_oxygen_saturation(
    irBuffer, LONGITUD_BUFFER_SPO2, redBuffer,
    &spo2Raw, &spo2ValidRaw, &fcRaw, &fcValidRaw
  );
//Se verifica que la señal es procesable y se pone el rango
  if (spo2ValidRaw == 1 && spo2Raw > 50 && spo2Raw <= 100) {
    spo2 = (float)spo2Raw; spo2Valido = true;
  } else { spo2Valido = false; }

  if (fcValidRaw == 1 && fcRaw > 20 && fcRaw < 250) {
    frecCardiaca = (float)fcRaw; fcValido = true;
  } else { fcValido = false; }
}

//Funciones actuadores
void encenderCalefactor() {
  if (calefactorON) return;
  calefactorON = true;
  apagarVentilador();
  digitalWrite(PIN_RELE_CALOR, HIGH);
  Serial.println(">>> CALEFACTOR: ON");
}

void apagarCalefactor() {
  if (!calefactorON) return;
  calefactorON = false;
  digitalWrite(PIN_RELE_CALOR, LOW);
}

void controlarCalefactor() {
  if (modoManualCalef) return;
  if (!calefactorON && tempSuperficial < 36.3)  encenderCalefactor();
  else if (calefactorON && tempSuperficial >= 37.2) apagarCalefactor();
  if (ventiladorON && calefactorON) apagarCalefactor();
}


void encenderVentilador() {
  if (ventiladorON) return;
  ventiladorON = true;
  apagarCalefactor();
  digitalWrite(PIN_RELE_VENTI, LOW);
  Serial.println(">>> VENTILADOR: ON");
}

void apagarVentilador() {
  if (!ventiladorON) return;
  ventiladorON = false;
  digitalWrite(PIN_RELE_VENTI, HIGH);
}

void controlarVentilador() {
  if (modoManualVenti) return;
  if (!ventiladorON && tempSuperficial > 37.6) encenderVentilador();
  else if (ventiladorON && tempSuperficial <= 37.0) apagarVentilador();
}

//Función alarma
void verificarAlarmas() {
  bool hayAlarma = false;
  if (tempSuperficial < 30.0 || tempSuperficial > 38.0) hayAlarma = true;
  if (tempAmbiente < 25.0    || tempAmbiente > 36.0)    hayAlarma = true;
  if (spo2Valido && spo2 < 90.0) hayAlarma = true;
  if (frecCardiaca < 60.0    || frecCardiaca > 160.0)    hayAlarma = true;

  alarmaActiva = hayAlarma;
}

//Pantalla OLED
void pantallaBienvenida() {
  oled.clearBuffer();
  oled.setFont(u8g2_font_6x10_tf);
  oled.drawStr(20, 12, "INCUBADORA");
  oled.drawStr(18, 26, "NEONATAL v1.0");
  oled.drawHLine(0, 32, 128);
  oled.drawStr(5,  46, "Iniciando sistema...");
  oled.drawStr(10, 60, "ESP32 + MAX30102");
  oled.sendBuffer();
}

void actualizarOLED() {
  char buf[24];
  oled.clearBuffer();
  oled.setFont(u8g2_font_6x10_tf);

  oled.drawStr(0, 10, "INCUBADORA");
  oled.drawStr(70, 10, alarmaActiva ? "*ALARMA*" : "[ OK ]");
  oled.drawHLine(0, 13, 128);

  oled.drawStr(0, 24, "Piel:");
  dtostrf(tempSuperficial, 4, 1, buf); strcat(buf, "C");
  oled.drawStr(34, 24, buf);

  oled.drawStr(70, 24, "Amb:");
  dtostrf(tempAmbiente, 4, 1, buf); strcat(buf, "C");
  oled.drawStr(96, 24, buf);

  oled.drawStr(0, 36, "Humedad:");
  dtostrf(humedad, 3, 0, buf); strcat(buf, " %");
  oled.drawStr(52, 36, buf);
  oled.drawHLine(0, 39, 128);

  oled.drawStr(0, 50, "FC:");
  if (fcValido) {
    sprintf(buf, "%d bpm", (int)frecCardiaca);
    oled.drawStr(20, 50, buf);
    oled.drawStr(92, 50, (frecCardiaca >= 70 && frecCardiaca <= 160) ? "[OK]" : "[!!]");
  } else {
    oled.drawStr(20, 50, "--- bpm");
  }

  oled.drawStr(0, 62, "SpO2:");
  if (spo2Valido) {
    sprintf(buf, "%d %%", (int)spo2);
    oled.drawStr(34, 62, buf);
    oled.drawStr(92, 62, spo2 >= 95.0 ? "[OK]" : (spo2 >= 90.0 ? "[BJ]" : "[!!]"));
  } else {
    oled.drawStr(34, 62, "--- %");
  }

  oled.sendBuffer();
}

//Recibir botones
void recibirBluetooth() {
  if (Serial_BT.available() > 0) {
    char dato = Serial_BT.read();
    switch (dato) {
      case 'A': modoManualCalef = true;  encenderCalefactor(); break;
      case 'B': modoManualCalef = true;  apagarCalefactor();   break;
      case 'C': modoManualVenti = true;  encenderVentilador(); break;
      case 'D': modoManualVenti = true;  apagarVentilador();   break;
      case 'E': modoManualCalef = false; break;
      case 'F': modoManualVenti = false; break;
    }
  }
}

//Mandar datos App 
void enviarDatosBluetooth() {
  char msg[80];
  char sPiel[6], sTamb[6], sHum[5], sFc[5], sSpo2[5];
  dtostrf(tempSuperficial, 4, 1, sPiel);
  dtostrf(tempAmbiente,    4, 1, sTamb);
  dtostrf(humedad,         3, 0, sHum);
  if (fcValido)   dtostrf(frecCardiaca, 3, 0, sFc);   else strcpy(sFc,   "---");
  if (spo2Valido) dtostrf(spo2,         3, 0, sSpo2); else strcpy(sSpo2, "---");

  sprintf(msg, "%s,%s,%s,%s,%s,%s,%s,%s*",
    sPiel, sTamb, sHum, sFc, sSpo2,
    calefactorON ? "ON" : "OFF",
    ventiladorON ? "ON" : "OFF",
    alarmaActiva ? "SI" : "NO"
  );
  Serial_BT.print(msg);
}

//Enviar a ESP #2 e imprimir
void printBoth(const char* str) {
  Serial.print(str);
  Serial2.print(str);
}

void imprimirSerial() {
  //Para verificar el funcionamiento en el monitor
  char linea[80];

  printBoth("------------------------------------\n");

  snprintf(linea, sizeof(linea), "T. Piel      (MAX30102): %.1f C\n", tempSuperficial);
  printBoth(linea);

  snprintf(linea, sizeof(linea), "T. Ambiente   (DHT11): %.2f C\n", tempAmbiente);
  printBoth(linea);

  snprintf(linea, sizeof(linea), "Humedad       (DHT11): %.1f %%\n", humedad);
  printBoth(linea);

  snprintf(linea, sizeof(linea), "SpO2         (MAX30102): %s%.0f %%\n",
           spo2Valido ? "" : "[no valido] ", spo2);
  printBoth(linea);

  snprintf(linea, sizeof(linea), "Frec.Cardiaca(MAX30102): %s%.0f bpm\n",
           fcValido ? "" : "[no valido] ", frecCardiaca);
  printBoth(linea);

  snprintf(linea, sizeof(linea), "Calefactor: %s | Ventilador: %s | Alarma: %s\n",
           calefactorON ? "ON" : "OFF",
           ventiladorON ? "ON" : "OFF",
           alarmaActiva ? "ACTIVA" : "---");
  printBoth(linea);

  printBoth("------------------------------------\n");