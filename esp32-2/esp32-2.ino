//INCUBADORA NEONATAL - ESP32 #2 (Receptor + Bluetooth papás)
#include "BluetoothSerial.h"

#define PIN_RX2_RECEPTOR  16
#define PIN_TX2_RECEPTOR  17
#define PIN_BUZZER        26  

BluetoothSerial Serial_BT;

//Buffer para armar líneas completas recibidas por Serial2
String lineaEntrante = "";


//Últimos valores 
String sPiel  = "---";
String sTamb  = "---";
String sHum   = "---";
String sFc    = "---";
String sSpo2  = "---";
String sCalef = "OFF";
String sVenti = "OFF";
String sAlarm = "NO";

// Control de envío bluetooth
unsigned long ultimaEnvioBT     = 0;
const unsigned long INTERVALO_BT = 2000;

void setup() {
  Serial.begin(115200);
  Serial2.begin(115200, SERIAL_8N1, PIN_RX2_RECEPTOR, PIN_TX2_RECEPTOR);

  pinMode(PIN_BUZZER, OUTPUT);        
  digitalWrite(PIN_BUZZER, LOW);      

  Serial_BT.begin("Incubadora_Neo_2");

  Serial.println("=== ESP32 #2 - RECEPTOR + BLUETOOTH ===");
  Serial.println("Bluetooth: buscar 'Incubadora_Neo_2'");
  Serial.println("Comandos aceptados: ALARM_ON | ALARM_OFF"); 
  Serial.println("Esperando datos de ESP32 #1...\n");
}

void loop() {
  unsigned long ahora = millis();
  recibirBluetooth();
  //Leer Serial2 y mostrarlo
  while (Serial2.available() > 0) {
    char c = Serial2.read();
    Serial.write(c);
    if (c == '\n') {
      lineaEntrante.trim();
      if (lineaEntrante.length() > 0) {
        convertirLinea(lineaEntrante);
      }
      lineaEntrante = "";
    } else if (c != '\r') {
      lineaEntrante += c;
    }
  }
  //Enviar datos por bluetooth
  if (ahora - ultimaEnvioBT >= INTERVALO_BT) {
    ultimaEnvioBT = ahora;
    enviarBluetooth();
  }
}

void encenderAlarma() {
  digitalWrite(PIN_BUZZER, HIGH);
}

void apagarAlarma() {
  digitalWrite(PIN_BUZZER, LOW);
}

void recibirBluetooth() {
  if (Serial_BT.available() > 0) {
    char dato = Serial_BT.read();
    switch (dato) {
      case 'A': encenderAlarma(); break;
      case 'B': apagarAlarma();   break;
    }
  }
}

void convertirLinea(String linea) {

  if (linea.startsWith("T. Piel")) {
    int idx = linea.indexOf(':');
    if (idx != -1) {
      String valor = linea.substring(idx + 1);
      valor.trim();
      valor.replace(" C", "");
      valor.trim();
      sPiel = valor;
    }
  }
  else if (linea.startsWith("T. Ambiente")) {
    int idx = linea.indexOf(':');
    if (idx != -1) {
      String valor = linea.substring(idx + 1);
      valor.trim();
      valor.replace(" C", "");
      valor.trim();
      sTamb = valor;
    }
  }
  else if (linea.startsWith("Humedad")) {
    int idx = linea.indexOf(':');
    if (idx != -1) {
      String valor = linea.substring(idx + 1);
      valor.trim();
      valor.replace(" %", "");
      valor.replace("%", "");
      valor.trim();
      sHum = valor;
    }
  }
  else if (linea.startsWith("SpO2")) {
    int idx = linea.indexOf(':');
    if (idx != -1) {
      String valor = linea.substring(idx + 1);
      valor.trim();
      if (valor.indexOf("no valido") != -1) {
        sSpo2 = "---";
      } else {
        valor.replace(" %", "");
        valor.replace("%", "");
        valor.trim();
        sSpo2 = valor;
      }
    }
  }
  else if (linea.startsWith("Frec.Cardiaca")) {
    int idx = linea.indexOf(':');
    if (idx != -1) {
      String valor = linea.substring(idx + 1);
      valor.trim();
      if (valor.indexOf("no valido") != -1) {
        sFc = "---";
      } else {
        valor.replace(" bpm", "");
        valor.replace("bpm", "");
        valor.trim();
        sFc = valor;
      }
    }
  }
  else if (linea.startsWith("Calefactor")) {
    int i1 = linea.indexOf(':');
    int i2 = linea.indexOf('|');
    if (i1 != -1 && i2 != -1) {
      String v = linea.substring(i1 + 1, i2);
      v.trim();
      sCalef = v;
    }
    int i3 = linea.indexOf(':', i2);
    int i4 = linea.indexOf('|', i2 + 1);
    if (i3 != -1 && i4 != -1) {
      String v = linea.substring(i3 + 1, i4);
      v.trim();
      sVenti = v;
    }
    int i5 = linea.lastIndexOf(':');
    if (i5 != -1) {
      String v = linea.substring(i5 + 1);
      v.trim();
      sAlarm = (v == "ACTIVA") ? "SI" : "NO";
    }
  }
}

void enviarBluetooth() {
  if (!Serial_BT.hasClient()) return;

  String msg = sPiel  + "," +
               sTamb  + "," +
               sHum   + "," +
               sFc    + "," +
               sSpo2  + "," +
               sCalef + "," +
               sVenti + "," +
               sAlarm + "*";

  Serial_BT.print(msg);

  Serial.print("BT enviado: ");
  Serial.println(msg);
}