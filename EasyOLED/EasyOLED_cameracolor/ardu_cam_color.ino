/**
 * EasyOLED + cameracolor1 Köprü Demo — Final
 * 
 * cameracolor1 ColorMatcher palette (0-11, ileride 99'a genişleyebilir):
 *   0=Beyaz, 1=Gri, 2=Siyah, 3=Kırmızı, 4=Turuncu, 5=Sarı,
 *   6=Açık Yeşil, 7=Koyu Yeşil, 8=Açık Mavi, 9=Lacivert,
 *   10=Mor, 11=Kahverengi
 * 
 * Akış:
 *   PROVIDER_DATA:1,#XX → isim + hex bul → UPDATE,1,<isim> → ACK
 *                      → SETSTATE,2,color,<hex> → ACK
 * 
 * Bağlantı: HC-05 (veya ESP32 UART0), 9600 baud
 * EasyOLED Page 0:
 *   TEXT id=1  (üst) → renk adı
 *   RECT id=2  (alt) → renk dolgu
 * 
 * 
 */



#define ACK_TIMEOUT_MS 3000
#define PALETTE_SIZE 12

// Renk adları (UTF-8, palette birebir)
const char* colorNames[PALETTE_SIZE] = {
  "Beyaz",       // 0
  "Gri",         // 1
  "Siyah",       // 2
  "Kırmızı",     // 3
  "Turuncu",     // 4
  "Sarı",        // 5
  "Açık Yeşil",  // 6
  "Koyu Yeşil",  // 7
  "Açık Mavi",   // 8
  "Lacivert",    // 9
  "Mor",         // 10
  "Kahverengi"   // 11
};

// Renk hex (palette HSV → RGB dönüşümü)
const char* colorHex[PALETTE_SIZE] = {
  "#F2E6E6",  // 0  Beyaz       H=0   S=5   V=95
  "#807575",  // 1  Gri         H=0   S=8   V=50
  "#262222",  // 2  Siyah       H=0   S=10  V=15
  "#CC1F1F",  // 3  Kırmızı     H=0   S=85  V=80
  "#E06A1B",  // 4  Turuncu     H=24  S=88  V=88
  "#EBDA23",  // 5  Sarı        H=55  S=85  V=92
  "#4ED134",  // 6  Açık Yeşil  H=110 S=75  V=82
  "#125924",  // 7  Koyu Yeşil  H=135 S=80  V=35
  "#36A3D9",  // 8  Açık Mavi   H=200 S=75  V=85
  "#0B1747",  // 9  Lacivert    H=228 S=85  V=28
  "#7229A6",  // 10 Mor         H=275 S=75  V=65
  "#59351B"   // 11 Kahverengi  H=25  S=70  V=35
};

bool waitForAck(unsigned long timeoutMs) {
  unsigned long start = millis();
  while (millis() - start < timeoutMs) {
    if (Serial.available()) {
      String line = Serial.readStringUntil('\n');
      line.trim();
      if (line.startsWith("ACK_OK")) return true;
    }
  }
  return false;
}

int lastCode = -1;

void processProviderData(const String& line) {
  int hashIdx = line.indexOf('#');
  if (hashIdx < 0) return;

  int code = line.substring(hashIdx + 1).toInt();
  if (code < 0 || code >= PALETTE_SIZE) return;    // sadece 0-11
  if (code == lastCode) return;
  lastCode = code;

  // 1) Renk adı → TEXT id=1
  Serial.print("UPDATE,1,");
  Serial.println(colorNames[code]);
  if (!waitForAck(ACK_TIMEOUT_MS)) return;

  // 2) Renk hex → RECT id=2 (SETSTATE: color)
  Serial.print("SETSTATE,2,color,");
  Serial.println(colorHex[code]);
  waitForAck(ACK_TIMEOUT_MS);
}

void setup() {
  Serial.begin(9600);
  delay(1500);

  // Ekran yapısı
  Serial.println("CLEAR");
  delay(200);
  Serial.println("PAGE,0");
  delay(100);
  Serial.println("TEXT,1,Hazır,300,300,40,#FFFFFF,LEFT,1,1,TRANSPARENT,1.0,0,0,400,100,TRANSPARENT,2,10,10,,1.0,0,0");
  delay(100);
  Serial.println("RECT,2,300,600,400,200,1,#333333,2,20");
  delay(100);

  // Provider başlat
  Serial.println("PROVIDER_START,1,content://com.mikrobotik.cameracolor1.colorprovider/color,400,sequence,frame,,1,15000,0");
  delay(500);

  // Setup ACK'lerini temizle
  while (Serial.available()) Serial.read();
}

void loop() {

  if (!Serial.available()) return;

  String line = Serial.readStringUntil('\n');
  line.trim();
  if (line.length() == 0) return;

  if (line.startsWith("PROVIDER_DATA:")) {
    processProviderData(line);
  }
}
