#include <Arduino.h>
#include <math.h>

// ==========================================
// 1. ZAMANLAMA VE PIN TANIMLARI (UNO)
// ==========================================
const unsigned long MEASURE_INTERVAL_MS = 500;
const unsigned long ACK_TIMEOUT_MS = 500;

const int PIN_REF_1K   = 7;   // 1k referans direnci beslemesi
const int PIN_REF_10K  = 8;   // 10k referans direnci beslemesi
const int PIN_REF_100K = 9;   // 100k referans direnci beslemesi

const int PIN_V_50V    = 2;   // 50V kademesi MOSFET Gate (91k alt direnç)
const int PIN_V_25V    = 3;   // 25V kademesi MOSFET Gate (200k alt direnç)
const int PIN_V_10V    = 4;   // 10V kademesi MOSFET Gate (820k alt direnç)

const int PIN_BUZZ     = 6;   // Buzzer (+)
const int PIN_ADC_R    = A0;  // Direnç / diyot ADC girişi
const int PIN_ADC_V    = A1;  // Gerilim bölücü orta ucu
const int PIN_ADC_A5   = A2;  // 5A şönt girişi (0.22 ohm)
const int PIN_ADC_MA1  = A3;  // 999mA (1A) şönt girişi (2.2 ohm)

// ==========================================
// 2. KALİBRASYON SABİTLERİ
// ==========================================
const float V_REF         = 5.00f;
const float V_DIV_RATIO   = 2.824f;
const float V_CAL_SCALE   = 1.000f;
const float V_OFFSET_CORR = 0.00f;
const float V_ZERO_THRESH = 0.09f;

// DCV Autorange eşikleri ve her kademeye özel bölücü katsayıları
const float V_MAX_LIMIT_50V = 48.0f; // 48V üstü -> UL
const float V_THRESH_25V    = 24.0f; // 24V altı -> 25V kademesi
const float V_THRESH_10V    = 9.6f;  // 9.6V altı -> 10V kademesi
const float V_THRESH_5V     = 4.8f;  // 4.8V ve altı -> 5V kademesi

// Her kademe için kendi katsayısı
const float RATIO_50V = 11.160f;
const float RATIO_25V = 6.303f;
const float RATIO_10V = 3.453f;
const float RATIO_5V  = 2.907f;

// OHM Autorange kademe sınırları
const float VP_MAX_LIMIT  = 2.44f;   // 2.44V üstü -> bir üst referans direncine geç
const float R_VAL_1K      = 1000.0f;
const float R_VAL_10K     = 10000.0f;
const float R_VAL_100K    = 100000.0f;

// Amper / mA şönt sabitleri
const float SHUNT_5A_OHM   = 0.22f;  // 5A kademesi şönt direnci (ohm)
const float SHUNT_1A_OHM   = 2.20f;  // 999mA kademesi şönt direnci (ohm)
const float I_ZERO_THRESH  = 0.015f; // 15mA altı gürültü sıfırlama eşiği
const float A5_MAX_LIMIT   = 5.00f;  // 5.00A üstü -> UL
const float MA1_MAX_LIMIT  = 999.0f; // 999mA üstü -> UL

// ==========================================
// 3. DURUM DEĞİŞKENLERİ
// ==========================================
String currentStage = "OFF";
bool yellowToggle = false;
bool isBeeping = false;
bool isHandlingButton = false;
float lastStableRx = -1.0f;
unsigned long lastMeasureMs = 0;
String rxBuffer = "";

void handleButton(const String& btnRaw);

// ==========================================
// 4. YARDIMCI VE SERİ PORT AYRIŞTIRMA
// ==========================================
String limit5(const String& val) {
  if (val.length() > 5) {
    return val.substring(0, 5);
  }
  return val;
}

bool extractAndHandleButton(const String& upperText) {
  for (int i = 17; i >= 1; i--) {
    String target = "H" + String(i);
    int pos = 0;
    while ((pos = upperText.indexOf(target, pos)) != -1) {
      int afterIdx = pos + target.length();
      if (afterIdx >= (int)upperText.length() || !isDigit(upperText.charAt(afterIdx))) {
        handleButton(target);
        return true;
      }
      pos = afterIdx;
    }
  }
  return false;
}

bool processChunkForAckAndButton(const String& rawChunk) {
  String upper = rawChunk;
  upper.trim();
  upper.toUpperCase();
  if (upper.length() == 0) return false;

  bool ackFound = false;

  if (upper.indexOf("HIT:") != -1) {
    extractAndHandleButton(upper);
  }

  if (upper.indexOf("ACK_OK") != -1 || upper.indexOf("ACK OK") != -1) {
    ackFound = true;
  }

  return ackFound;
}

void pollSerialIdle() {
  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (rxBuffer.length() > 0) {
        processChunkForAckAndButton(rxBuffer);
        rxBuffer = "";
      }
      continue;
    }
    rxBuffer += c;
    if (rxBuffer.endsWith("ACK_OK") || rxBuffer.endsWith("ACK OK") || rxBuffer.length() > 64) {
      processChunkForAckAndButton(rxBuffer);
      rxBuffer = "";
    }
  }
}

void waitForSingleAck() {
  unsigned long waitStart = millis();
  bool gotAck = false;

  while (!gotAck && (millis() - waitStart < ACK_TIMEOUT_MS)) {
    while (Serial.available() > 0) {
      char c = (char)Serial.read();

      if (c == '\n' || c == '\r') {
        if (rxBuffer.length() > 0) {
          if (processChunkForAckAndButton(rxBuffer)) {
            gotAck = true;
          }
          rxBuffer = "";
        }
      } else {
        rxBuffer += c;
        if (rxBuffer.endsWith("ACK_OK") || rxBuffer.endsWith("ACK OK") || rxBuffer.length() > 64) {
          if (processChunkForAckAndButton(rxBuffer)) {
            gotAck = true;
          }
          rxBuffer = "";
        }
      }

      if (gotAck) {
        break;
      }
    }
  }
}

// ==========================================
// 5. EASYOLED KOMUT GÖNDERİCİLERİ
// ==========================================
void setDrumRotation(int deg) {
  Serial.print("IMAGE,9,558,1310,430,430,pngmulti3.png,100,1.0,TRANSPARENT,TRANSPARENT,0,");
  Serial.print(deg);
  Serial.println(",-1,-1,0,1.0,1,0,60,1");
  waitForSingleAck();
}

void updateText(int id, const String& textVal) {
  Serial.print("UPDATE,");
  Serial.print(id);
  Serial.print(",");
  Serial.println(textVal);
  waitForSingleAck();
}

void updateYellowStatusText() {
  updateText(8, yellowToggle ? "Sel:ON" : "Sel:OFF");
}

void updatePolarityText() {
  if (currentStage == "OFF") {
    updateText(4, "--");
    return;
  }
  if (currentStage == "ACV") {
    updateText(6, "AC");
  } else if (currentStage == "DCV" || currentStage == "A" || currentStage == "MA") {
    updateText(6, "DC");
  } else if (currentStage == "OHM" || currentStage == "CAP" || currentStage == "TEMP") {
    updateText(6, yellowToggle ? "DC" : "--");
  } else {
    updateText(6, yellowToggle ? "AC" : "DC");
  }
}

void setBuzzer(bool state) {
  if (state && !isBeeping) {
    tone(PIN_BUZZ, 2500);
    isBeeping = true;
  } else if (!state && isBeeping) {
    noTone(PIN_BUZZ);
    digitalWrite(PIN_BUZZ, LOW);
    isBeeping = false;
  }
}

// Tüm OHM referans pinlerini yüksek empedans (Hi-Z) konumuna alır
void setAllOhmRefHiZ() {
  pinMode(PIN_REF_1K, INPUT);
  digitalWrite(PIN_REF_1K, LOW);

  pinMode(PIN_REF_10K, INPUT);
  digitalWrite(PIN_REF_10K, LOW);

  pinMode(PIN_REF_100K, INPUT);
  digitalWrite(PIN_REF_100K, LOW);
}

// Yalnızca seçilen referans pinini HIGH yapar, diğer ikisini yüksek empedansta tutar
void activateOhmRefPin(int activePin) {
  setAllOhmRefHiZ();
  if (activePin == PIN_REF_1K || activePin == PIN_REF_10K || activePin == PIN_REF_100K) {
    pinMode(activePin, OUTPUT);
    digitalWrite(activePin, HIGH);
  }
  delay(3);
}

// Yalnızca diyot modu için: Pin 8 ve 9 kesin Hi-Z, yalnızca Pin 7 aktif
void setDiodeModePin7Only() {
  pinMode(PIN_REF_10K, INPUT);
  digitalWrite(PIN_REF_10K, LOW);

  pinMode(PIN_REF_100K, INPUT);
  digitalWrite(PIN_REF_100K, LOW);

  pinMode(PIN_REF_1K, OUTPUT);
  digitalWrite(PIN_REF_1K, HIGH);
  delay(3);
}

// DCV kademesi için MOSFET gate pinlerini ayarlar (50, 25, 10 veya 5)
void setVoltRangePins(int rangeMode) {
  digitalWrite(PIN_V_50V, LOW);
  digitalWrite(PIN_V_25V, LOW);
  digitalWrite(PIN_V_10V, LOW);

  if (rangeMode == 50) {
    digitalWrite(PIN_V_50V, HIGH);
  } else if (rangeMode == 25) {
    digitalWrite(PIN_V_25V, HIGH);
  } else if (rangeMode == 10) {
    digitalWrite(PIN_V_10V, HIGH);
  }
  delay(3);
}

void configureRefPinForStage() {
  setBuzzer(false);
  lastStableRx = -1.0f;
  setAllOhmRefHiZ();
  setVoltRangePins(5);
}

float readVoltInputLikeRef() {
  int vDeger = analogRead(PIN_ADC_V);
  float voltCikis = (vDeger * V_REF) / 1023.0f;
  float voltGiris = voltCikis * V_DIV_RATIO * V_CAL_SCALE + V_OFFSET_CORR;
  if (voltGiris < V_ZERO_THRESH) {
    voltGiris = 0.0f;
  }
  return voltGiris;
}

float readAveragedVoltage(int pin) {
  analogRead(pin); // Kanal değişimi sonrası ilk okumayı at
  long sum = 0;
  const int samples = 64;
  for (int i = 0; i < samples; i++) {
    sum += analogRead(pin);
    delayMicroseconds(150);
  }
  float avgRaw = sum / (float)samples;
  return (avgRaw * V_REF) / 1023.0f;
}

float roundUp2Dec(float val) {
  if (val <= 0.0f) return 0.0f;
  return ceilf(val * 100.0f) / 100.0f;
}

// Top-down DCV autorange: 50V -> 25V -> 10V -> 5V (48V üstünde -1.0f ile UL döner)
float readAutoRangeDCVoltage() {
  setVoltRangePins(50);
  float vPin = readAveragedVoltage(PIN_ADC_V);
  float vCalc = vPin * RATIO_50V * V_CAL_SCALE + V_OFFSET_CORR;

  if (vCalc > V_MAX_LIMIT_50V) {
    return -1.0f;
  }

  if (vCalc <= V_THRESH_5V) {
    setVoltRangePins(5);
    float vPin5 = readAveragedVoltage(PIN_ADC_V);
    vCalc = vPin5 * RATIO_5V * V_CAL_SCALE + V_OFFSET_CORR;
  } else if (vCalc <= V_THRESH_10V) {
    setVoltRangePins(10);
    float vPin10 = readAveragedVoltage(PIN_ADC_V);
    vCalc = vPin10 * RATIO_10V * V_CAL_SCALE + V_OFFSET_CORR;
  } else if (vCalc <= V_THRESH_25V) {
    setVoltRangePins(25);
    float vPin25 = readAveragedVoltage(PIN_ADC_V);
    vCalc = vPin25 * RATIO_25V * V_CAL_SCALE + V_OFFSET_CORR;
  }

  if (vCalc < V_ZERO_THRESH) {
    vCalc = 0.0f;
  }
  return vCalc;
}

// ==========================================
// 6. BUTON İŞLEYİCİ (H1 - H17)
// ==========================================
void applyStage(const String& nextStage, int drumDeg, bool resetDisplay = false) {
  bool stageChanged = (currentStage != nextStage);
  currentStage = nextStage;
  if (stageChanged) {
    setDrumRotation(drumDeg);
  }
  configureRefPinForStage();
  updatePolarityText();
  if (resetDisplay) {
    updateText(3, "---");
    updateText(4, "");
  }
}

void handleButton(const String& btnRaw) {
  if (isHandlingButton) {
    return;
  }
  isHandlingButton = true;

  String b = btnRaw;
  b.trim();
  b.toUpperCase();

  if (b == "H1" || b == "H2" || b == "H3" || b == "H5" || b == "H6" || b == "H7") {
    isHandlingButton = false;
    return;
  }

  if (b == "H4") {
    yellowToggle = !yellowToggle;
    if (currentStage == "OHM") {
      if (yellowToggle) {
        setDiodeModePin7Only();
      } else {
        setAllOhmRefHiZ();
      }
    }
    updateYellowStatusText();
    updatePolarityText();
    isHandlingButton = false;
    return;
  }

  if (b == "H8")  { applyStage("OFF",  155, true);  isHandlingButton = false; return; }
  if (b == "H9")  { applyStage("ACV",  175, false); isHandlingButton = false; return; }
  if (b == "H10") { applyStage("DCV",  200, false); isHandlingButton = false; return; }
  if (b == "H11") { applyStage("MV",   225, false); isHandlingButton = false; return; }
  if (b == "H12") { applyStage("OHM",  250, false); isHandlingButton = false; return; }
  if (b == "H13") { applyStage("CAP",  275, false); isHandlingButton = false; return; }
  if (b == "H14") { applyStage("A",    295, false); isHandlingButton = false; return; }
  if (b == "H15") { applyStage("MA",   320, false); isHandlingButton = false; return; }
  if (b == "H16") { applyStage("UH",   342, false); isHandlingButton = false; return; }
  if (b == "H17") { applyStage("TEMP", 360, true);  isHandlingButton = false; return; }

  isHandlingButton = false;
}

// ==========================================
// 7. ÖLÇÜM VE EKRAN GÜNCELLEME
// ==========================================
void performMeasurement() {
  if (currentStage == "OFF" || currentStage == "TEMP") {
    setBuzzer(false);
    return;
  }

  if (currentStage == "DCV") {
    setBuzzer(false);
    float vr = readAutoRangeDCVoltage();
    if (vr < 0.0f) {
      updateText(3, "UL");
      updateText(4, "");
    } else {
      updateText(3, limit5(String(vr, 2)));
      updateText(4, "V");
    }
    return;
  }

  if (currentStage == "ACV") {
    setBuzzer(false);
    float vr = readVoltInputLikeRef();
    updateText(3, limit5(String(vr, 2)));
    updateText(4, "V");
    return;
  }

  if (currentStage == "MV") {
    setBuzzer(false);
    float vr = readVoltInputLikeRef();
    float mv = (vr < 0.05f) ? 0.0f : (vr * 1000.0f);
    updateText(3, limit5(String(mv, 1)));
    updateText(4, "mV");
    return;
  }

  if (currentStage == "OHM") {
    // Sarı buton aktifse: yalnızca Pin 7 (1k) aktif, Pin 8 ve Pin 9 kesin Hi-Z
    if (yellowToggle) {
      setBuzzer(false);
      setDiodeModePin7Only();
      float vpDiode = readAveragedVoltage(PIN_ADC_R);
      if (vpDiode >= 4.95f) {
        updateText(3, "OL");
        updateText(4, "");
      } else {
        float vd = (vpDiode < 0.03f) ? 0.000f : vpDiode;
        updateText(3, limit5(String(vd, 3)));
        updateText(4, "V");
      }
      return;
    }

    // Autorange sırası: 1K (Pin 7) -> 10K (Pin 8) -> 100K (Pin 9)
    const int refPins[3]   = { PIN_REF_1K, PIN_REF_10K, PIN_REF_100K };
    const float refOhms[3] = { R_VAL_1K,   R_VAL_10K,   R_VAL_100K };

    bool validRangeFound = false;
    float selectedVp = 0.0f;
    float selectedRRef = R_VAL_1K;

    for (int idx = 0; idx < 3; idx++) {
      activateOhmRefPin(refPins[idx]);
      float vpRaw = readAveragedVoltage(PIN_ADC_R);
      float vpRounded = roundUp2Dec(vpRaw);

      if (vpRounded <= VP_MAX_LIMIT && (V_REF - vpRounded) > 0.01f) {
        selectedVp = vpRounded;
        selectedRRef = refOhms[idx];
        validRangeFound = true;
        break;
      }
    }

    if (!validRangeFound) {
      setBuzzer(false);
      updateText(3, "OL");
      updateText(4, "");
      lastStableRx = -1.0f;
      return;
    }

    float rx = selectedRRef * (selectedVp / (V_REF - selectedVp));
    if (rx < 2.0f) rx = 0.0f;

    setBuzzer(rx < 50.0f);

    if (lastStableRx < 0.0f || fabsf(rx - lastStableRx) > (lastStableRx * 0.03f + 3.0f)) {
      lastStableRx = rx;
    } else {
      rx = lastStableRx;
    }

    if (rx < 1000.0f) {
      updateText(3, limit5(String((int)roundf(rx))));
      updateText(4, "Ω");
    } else if (rx < 1000000.0f) {
      updateText(3, limit5(String(rx / 1000.0f, 2)));
      updateText(4, "kΩ");
    } else {
      updateText(3, limit5(String(rx / 1000000.0f, 2)));
      updateText(4, "MΩ");
    }
    return;
  }

  if (currentStage == "A") {
    setBuzzer(false);
    float vShunt = readAveragedVoltage(PIN_ADC_A5);
    float amps = vShunt / SHUNT_5A_OHM;
    if (amps < I_ZERO_THRESH) amps = 0.0f;

    if (amps > A5_MAX_LIMIT) {
      updateText(3, "UL");
      updateText(4, "");
    } else {
      updateText(3, limit5(String(amps, 2)));
      updateText(4, "A");
    }
    return;
  }

  if (currentStage == "MA") {
    setBuzzer(false);
    float vShunt = readAveragedVoltage(PIN_ADC_MA1);
    float milliamps = (vShunt / SHUNT_1A_OHM) * 1000.0f;
    if (milliamps < 2.0f) milliamps = 0.0f;

    if (milliamps > MA1_MAX_LIMIT) {
      updateText(3, "UL");
      updateText(4, "");
    } else {
      updateText(3, limit5(String((int)roundf(milliamps))));
      updateText(4, "mA");
    }
    return;
  }

  setBuzzer(false);
  updateText(3, "0.00");
  if (currentStage == "CAP") updateText(4, "nF");
  else if (currentStage == "UH") updateText(4, "uH");
}

void setup() {
  Serial.begin(9600);
  pinMode(PIN_ADC_R, INPUT);
  pinMode(PIN_ADC_V, INPUT);
  pinMode(PIN_ADC_A5, INPUT);
  pinMode(PIN_ADC_MA1, INPUT);

  pinMode(PIN_V_50V, OUTPUT);
  pinMode(PIN_V_25V, OUTPUT);
  pinMode(PIN_V_10V, OUTPUT);
  setVoltRangePins(5);
  setAllOhmRefHiZ();

  pinMode(PIN_BUZZ, OUTPUT);
  digitalWrite(PIN_BUZZ, LOW);

  setDrumRotation(155);
  updateYellowStatusText();
  updatePolarityText();
  updateText(3, "---");
  updateText(4, "");
}

void loop() {
  pollSerialIdle();

  unsigned long now = millis();
  if (now - lastMeasureMs >= MEASURE_INTERVAL_MS) {
    lastMeasureMs = now;
    performMeasurement();
  }
}
