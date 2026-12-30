// Kod powstal przy pomocy AI (Muse); testy na sprzecie i decyzje projektowe: FlyLokietek.
// ESP-01 (ESP8266) + matryce WS2812B-64 (8x8, 64 diody RGB), wersja v0.4.0.
// Obsluguje 1..6 paneli polaczonych w szereg: OUT poprzedniego panelu -> IN
// nastepnego. Zasilanie +5V/GND podlacz rownolegle do KAZDEGO panelu prosto
// z zasilacza (nie przez sciezki pierwszego panelu), masa wspolna z ESP-01.
// Dane do matrycy wysyla sprzetowe DMA (I2S na GPIO3), tak jak w projekcie
// ESP-01 Knight Rider - bit-banging przy wlaczonym Wi-Fi dawal zaklocenia.
//
// Podlaczenie:
//   Matryca IN  -> GPIO3 (RX) ESP-01, przez rezystor 330-470 om
//                  (GPIO3 nie jest pinem strapujacym, wiec matryca nie blokuje startu;
//                   przy wgrywaniu programu odlacz IN od RX!)
//   Matryca +5V -> zasilacz 5 V min. 2 A (NIE z pinu 3,3 V ESP-01)
//   Matryca GND -> GND zasilacza 5 V i GND ESP-01 (wspolna masa - obowiazkowo)
//   ESP-01 VCC  -> 3,3 V, EN (CH_PD) -> 3,3 V
//   Opcjonalny przycisk: GPIO0 -> przycisk -> GND (krotkie nacisniecie zmienia tryb,
//                  w trybie Napis zmienia tekst; dlugie >0,8 s zmienia tryb;
//                  przytrzymanie 5 s kasuje haslo Wi-Fi; nie trzymaj wcisnietego
//                  przy wlaczaniu zasilania)
// UWAGA na prad: 64 diody na pelnej bialej to ok. 3,8 A przy 5 V na panel.
// Jasnosci po uruchomieniu to zawsze 10/255, suwak konczy sie na 160/255,
// a przy kilku panelach wyjscie jest dodatkowo ograniczane do 160/liczba paneli.
// Kondensator 1000 uF na zasilaniu matrycy mile widziany.
//
// Tryb domyslny to TEST kolejnosci diod: bialy punkt przechodzi diody 0..63,
// potem swieca sie 4 rogi (0=czerwony, 7=zielony, 56=niebieski, 63=fioletowy),
// a na koniec paski po 8 diod w roznych kolorach. Po tym widac, czy matryca
// jest laczone "zygzakiem" (serpentine), czy wierszami w te sama strone.
//
// Konfiguracja bez przeprogramowywania: polacz sie z siecia Wi-Fi
// "FlyLokietek-Matrix64" i otworz http://192.168.4.1
// (tryb, jasnosc, predkosc, uklad diod, obrot; zapis w EEPROM).
// Niebieska dioda na module (GPIO1 w starym ESP-01, GPIO2 w ESP-01S) miga
// w rytm animacji. Serial jest wylaczony, bo GPIO1 i GPIO3 pracuja jako wyjscia.

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266HTTPUpdateServer.h>
#include <EEPROM.h>
#include <NeoPixelBus.h>

const char *FW_VERSION = "v0.4.0";
const uint16_t MAX_PANELS = 6;
const uint16_t MAX_LEDS = MAX_PANELS * 64;
const int PIN_LED_TX = 1;      // niebieska dioda starego ESP-01, LOW = wlaczona
const int PIN_LED_GPIO2 = 2;   // niebieska dioda ESP-01S, LOW = wlaczona
const int PIN_BUTTON = 0;      // opcjonalny przycisk do GND

// Tryby: 0 test, 1 tecza, 2 serce, 3 napis, 4 skan KITT, 5 demo (auto),
// 6 ikona YouTube, 7 ikona kurs w gore, 8 ikona kurs w dol, 9 pokaz ikon
const uint8_t NUM_MODES = 11;
const uint8_t NUM_ICONS = 3;
const char *MODE_NAMES[NUM_MODES] = {
  "Test kolejności diod",
  "Tęcza",
  "Serce",
  "Napis (tekst z panelu)",
  "Skan Knight Rider",
  "Demo (wszystkie po kolei)",
  "Ikona YouTube",
  "Ikona kurs w górę",
  "Ikona kurs w dół",
  "Pokaz ikon",
  "Efekt: ogień"
};

struct Settings {
  uint32_t magic;
  uint8_t mode;
  uint8_t brightness;  // 5..160
  uint8_t speed;       // 1..10
  uint8_t layout;      // 0 = zygzak (serpentine), 1 = wiersze w te sama strone
  uint8_t rotation;    // 0..3 (0/90/180/270 stopni)
  uint8_t panels;      // 1..6 paneli w szeregu (OUT -> IN)
  uint8_t arrangement; // 0 rzad, 1 kolumna, 2 siatka 2 kol., 3 siatka 3 kol.
  uint8_t iconIdx;     // wybrana ikona dla trybu 6
  uint8_t textColor;   // 0 = teczowy, 1..8 = jeden kolor napisu
  char text[33];       // tekst napisu (ASCII, wielkie litery)
  uint8_t textSmooth;  // sila plynnego przewijania napisu 0..100%
  uint8_t textSize;    // wysokosc czcionki napisu: 5 albo 8 (cala matryca)
  uint8_t smoothSet;   // znacznik 0xA5: plynosc juz ustawiona (migracja)
  char texts[3][49];   // trzy sloty tekstu napisu (UTF-8, polskie znaki)
  uint8_t textSlot;    // aktywny slot tekstu 0..2
  uint8_t textCycle;   // 0 = tylko wybrany tekst, 1 = przewijaj wszystkie
  uint8_t textsSet;    // znacznik 0xA5: sloty tekstu zainicjowane
  char wifiPass[64];   // haslo sieci Wi-Fi AP (puste = otwarta siec)
  uint8_t wifiSet;     // znacznik 0xA5: haslo zainicjowane
  uint8_t lang;        // jezyk panelu WWW: 0 = polski, 1 = English
  uint8_t langSet;     // znacznik 0xA5: jezyk zainicjowany
  uint8_t textSpeed;   // predkosc przewijania napisu, kolumn/s (1..20)
  uint8_t textPause;   // pauza na poczatku i koncu napisu, sekundy (0..5)
  uint8_t textSet2;    // znacznik 0xA5: predkosc/pauza zainicjowane
};
const uint32_t SETTINGS_MAGIC = 0x4D583636UL;  // "MX66" (zmiana = reset ustawien)
Settings cfg;

// Metoda DMA (I2S) zawsze uzywa GPIO3 (RX) i nie blokuje przerwan,
// wiec Wi-Fi nie zakloca transmisji do matrycy.
NeoPixelBus<NeoGrbFeature, NeoEsp8266DmaWs2812xMethod> strip(MAX_LEDS);
ESP8266WebServer server(80);
ESP8266HTTPUpdateServer httpUpdater;  // zdalne wgrywanie firmware: /update

RgbColor fb[MAX_LEDS];  // bufor logiczny calego zestawu paneli, indeks y*W+x

// Geometria zestawu: panele w kolejnosci lancucha, wierszami od lewej.
uint8_t panelCols() {
  switch (cfg.arrangement) {
    case 1: return 1;
    case 2: return cfg.panels < 2 ? cfg.panels : 2;
    case 3: return cfg.panels < 3 ? cfg.panels : 3;
    default: return cfg.panels;  // rzad
  }
}
uint8_t panelRows() { return (cfg.panels + panelCols() - 1) / panelCols(); }
uint8_t canvasW() { return panelCols() * 8; }
uint8_t canvasH() { return panelRows() * 8; }
uint16_t totalLeds() { return cfg.panels * 64; }

// Limit jasnosci zalezny od liczby paneli: najgorszy przypadek (wszystkie
// diody biale) zostaje na poziomie jednego panelu przy 160/255, ok. 2,4 A.
// Ustawienie suwaka zostaje zapamietane, limit dziala tylko na wyjsciu.
uint8_t effBrightness() {
  uint8_t cap = 160 / cfg.panels;
  return cfg.brightness < cap ? cfg.brightness : cap;
}

void setDefaults() {
  cfg.magic = SETTINGS_MAGIC;
  cfg.mode = 0;
  cfg.brightness = 48;
  cfg.speed = 5;
  cfg.layout = 1;  // wiersze w te sama strone - tak wyszlo ze zdjecia rogow 30.12.2026
  cfg.rotation = 0;
  cfg.panels = 1;
  cfg.arrangement = 0;
  cfg.iconIdx = 0;
  cfg.textColor = 0;
  cfg.textSmooth = 40;
  cfg.textSize = 5;
  cfg.smoothSet = 0xA5;
  strncpy(cfg.texts[0], "FLYLOKIETEK", sizeof(cfg.texts[0]));
  strncpy(cfg.texts[1], "TEKST 2", sizeof(cfg.texts[1]));
  strncpy(cfg.texts[2], "TEKST 3", sizeof(cfg.texts[2]));
  cfg.textSlot = 0;
  cfg.textCycle = 0;
  cfg.textsSet = 0xA5;
  cfg.wifiPass[0] = '\0';
  cfg.wifiSet = 0xA5;
  cfg.lang = 0;
  cfg.langSet = 0xA5;
  cfg.textSpeed = 7;
  cfg.textPause = 1;
  cfg.textSet2 = 0xA5;
  strncpy(cfg.text, "FLYLOKIETEK", sizeof(cfg.text));
}

void clampSettings() {
  if (cfg.mode >= NUM_MODES) cfg.mode = 0;
  if (cfg.brightness < 5) cfg.brightness = 5;
  if (cfg.brightness > 160) cfg.brightness = 160;
  if (cfg.speed < 1) cfg.speed = 1;
  if (cfg.speed > 10) cfg.speed = 10;
  if (cfg.layout > 1) cfg.layout = 0;
  if (cfg.rotation > 3) cfg.rotation = 0;
  if (cfg.panels < 1) cfg.panels = 1;
  if (cfg.panels > MAX_PANELS) cfg.panels = MAX_PANELS;
  if (cfg.arrangement > 3) cfg.arrangement = 0;
  if (cfg.iconIdx >= NUM_ICONS) cfg.iconIdx = 0;
  if (cfg.textColor > 8) cfg.textColor = 0;
  if (cfg.smoothSet != 0xA5) {  // stary zapis: plynosc byla wl/wyl
    cfg.textSmooth = 40;
    cfg.smoothSet = 0xA5;
  }
  if (cfg.textSmooth > 100) cfg.textSmooth = 40;
  if (cfg.textSize != 8) cfg.textSize = 5;
  cfg.text[sizeof(cfg.text) - 1] = '\0';
  for (uint8_t i = 0; cfg.text[i]; i++) {
    uint8_t b = cfg.text[i];
    if (b < 32 || b == 127) {  // smieci ze starego EEPROM (bajty UTF-8 >= 128 OK)
      strncpy(cfg.text, "FLYLOKIETEK", sizeof(cfg.text));
      break;
    }
  }
  for (uint8_t k = 0; k < 3; k++) {
    cfg.texts[k][sizeof(cfg.texts[k]) - 1] = '\0';
    for (uint8_t i = 0; cfg.texts[k][i]; i++) {
      uint8_t b = cfg.texts[k][i];
      if (b < 32 || b == 127) { cfg.texts[k][0] = '\0'; break; }
    }
  }
  if (cfg.textsSet != 0xA5) {  // migracja: stary pojedynczy tekst -> slot 1
    if (cfg.text[0]) strncpy(cfg.texts[0], cfg.text, sizeof(cfg.texts[0]));
    else strncpy(cfg.texts[0], "FLYLOKIETEK", sizeof(cfg.texts[0]));
    strncpy(cfg.texts[1], "TEKST 2", sizeof(cfg.texts[1]));
    strncpy(cfg.texts[2], "TEKST 3", sizeof(cfg.texts[2]));
    cfg.textSlot = 0;
    cfg.textCycle = 0;
    cfg.textsSet = 0xA5;
  }
  cfg.wifiPass[sizeof(cfg.wifiPass) - 1] = '\0';
  if (cfg.wifiSet != 0xA5) { cfg.wifiPass[0] = '\0'; cfg.wifiSet = 0xA5; }
  for (uint8_t i = 0; cfg.wifiPass[i]; i++)
    if (cfg.wifiPass[i] < 32 || cfg.wifiPass[i] > 126) { cfg.wifiPass[0] = '\0'; break; }
  if (strlen(cfg.wifiPass) > 0 && strlen(cfg.wifiPass) < 8) cfg.wifiPass[0] = '\0';
  if (cfg.langSet != 0xA5) { cfg.lang = 0; cfg.langSet = 0xA5; }
  if (cfg.lang > 1) cfg.lang = 0;
  if (cfg.textSet2 != 0xA5) { cfg.textSpeed = 7; cfg.textPause = 1; cfg.textSet2 = 0xA5; }
  if (cfg.textSpeed < 1 || cfg.textSpeed > 20) cfg.textSpeed = 7;
  if (cfg.textPause > 5) cfg.textPause = 1;
  if (cfg.textSlot > 2) cfg.textSlot = 0;
  if (cfg.textCycle > 1) cfg.textCycle = 0;
}

void saveSettings() {
  cfg.magic = SETTINGS_MAGIC;
  EEPROM.put(0, cfg);
  EEPROM.commit();
}

void loadSettings() {
  EEPROM.begin(512);
  EEPROM.get(0, cfg);
  if (cfg.magic != SETTINGS_MAGIC) {
    setDefaults();
    saveSettings();
  }
  clampSettings();
}

RgbColor scaled(RgbColor c, uint8_t level) {
  return RgbColor((c.R * level) / 255, (c.G * level) / 255, (c.B * level) / 255);
}

void setPx(int x, int y, RgbColor c) {
  if (x < 0 || x >= canvasW() || y < 0 || y >= canvasH()) return;
  fb[y * canvasW() + x] = c;
}

// Mapowanie logiczne (x,y) calego zestawu -> fizyczny indeks diody w lancuchu.
// Panel wybiera pozycja w siatce, wewnatrz panelu dziala obrot i uklad diod.
uint16_t mapIndex(int x, int y) {
  int panel = (y / 8) * panelCols() + (x / 8);
  int lx = x % 8, ly = y % 8;
  int px = lx, py = ly;
  switch (cfg.rotation) {
    case 1: px = 7 - ly; py = lx;     break;  // 90 stopni
    case 2: px = 7 - lx; py = 7 - ly; break;  // 180 stopni
    case 3: px = ly;     py = 7 - lx; break;  // 270 stopni
  }
  if (cfg.layout == 0 && (py & 1)) px = 7 - px;  // zygzak: co drugi wiersz odwrotnie
  return panel * 64 + py * 8 + px;
}

// Kazda klatke wysylamy dwa razy: na zdjeciu testu v0.1.0-test pierwsze
// ok. 18 diod mialo przeklamane kolory / nie swiecilo (gora serca zielono-
// cyjanowa, drugi wiersz ciemny, jedna dioda niebieska), a reszta byla OK.
// Drugie wyslanie tej samej klatki ma przykryc przeklamanie poczatku transmisji.
void showTwice() {
  if (strip.CanShow()) strip.Show();
  while (!strip.CanShow()) yield();
  strip.Show();
}

void showFb() {
  for (uint16_t i = 0; i < MAX_LEDS; i++) strip.SetPixelColor(i, RgbColor(0));
  for (int y = 0; y < canvasH(); y++)
    for (int x = 0; x < canvasW(); x++) {
      if ((y / 8) * panelCols() + (x / 8) >= cfg.panels) continue;  // pusty rog siatki
      strip.SetPixelColor(mapIndex(x, y), scaled(fb[y * canvasW() + x], effBrightness()));
    }
  showTwice();
}

void clearFb() {
  for (uint16_t i = 0; i < MAX_LEDS; i++) fb[i] = RgbColor(0);
}

// ---------- Tryb 0: test kolejnosci (indeksy fizyczne, bez mapowania) ----------
void renderTest(uint32_t now) {
  const uint16_t n = totalLeds();
  // Krok tak dobrany, zeby przejscie przez wszystkie diody trwalo ok. 6 s
  // niezaleznie od liczby paneli.
  uint32_t stepMs = (180 - cfg.speed * 16) * 64 / n;
  if (stepMs < 12) stepMs = 12;
  const uint32_t chaseMs = stepMs * n;
  const uint32_t phaseMs = 3000;
  uint32_t t = now % (chaseMs + 2 * phaseMs);
  const uint8_t br = effBrightness();

  for (uint16_t i = 0; i < MAX_LEDS; i++) strip.SetPixelColor(i, RgbColor(0));

  if (t < chaseMs) {
    uint16_t idx = t / stepMs;
    strip.SetPixelColor(idx, scaled(RgbColor(255, 255, 255), br));
    if (idx > 0) strip.SetPixelColor(idx - 1, scaled(RgbColor(60, 60, 60), br));
  } else if (t < chaseMs + phaseMs) {
    // Kazdy panel innym kolorem - widac kolejnosc paneli w lancuchu.
    const RgbColor cols[6] = {
      RgbColor(255, 0, 0), RgbColor(0, 255, 60), RgbColor(0, 80, 255),
      RgbColor(255, 200, 0), RgbColor(255, 0, 255), RgbColor(0, 220, 255)
    };
    for (uint16_t i = 0; i < n; i++)
      strip.SetPixelColor(i, scaled(cols[i / 64], br / 2));
  } else {
    // Rogi kazdego panelu wg indeksow fizycznych: 0, 7, 56, 63.
    for (uint8_t p = 0; p < cfg.panels; p++) {
      strip.SetPixelColor(p * 64 + 0,  scaled(RgbColor(255, 0, 0),   br));
      strip.SetPixelColor(p * 64 + 7,  scaled(RgbColor(0, 255, 0),   br));
      strip.SetPixelColor(p * 64 + 56, scaled(RgbColor(0, 80, 255),  br));
      strip.SetPixelColor(p * 64 + 63, scaled(RgbColor(255, 0, 255), br));
    }
  }
  showTwice();
}

// ---------- Tryb 1: tecza ----------
void renderRainbow(float t) {
  clearFb();
  for (int y = 0; y < canvasH(); y++)
    for (int x = 0; x < canvasW(); x++) {
      float hue = fmodf((x + y) / (float)(canvasW() + canvasH()) + t * 0.08f, 1.0f);
      setPx(x, y, RgbColor(HsbColor(hue, 1.0f, 1.0f)));
    }
  showFb();
}

// ---------- Tryb 2: serce ----------
void renderHeart(float t) {
  static const char *rows[8] = {
    ".XX..XX.", "XXXXXXXX", "XXXXXXXX", "XXXXXXXX",
    ".XXXXXX.", "..XXXX..", "...XX...", "........"
  };
  // Plywne pulsowanie sinusem jak w pierwszej wersji, ale z duzo wieksza
  // amplituda: jasnosc 28..100% (oryginalnie 62..100% - za slabo, a ostre
  // "lub-dub" z test3-test5 nie bylo plynne; uwaga Martina 30.12.2026).
  float wave = 0.5f + 0.5f * sinf(t * 4.6f);
  float pulse = 0.28f + 0.72f * wave * wave;
  clearFb();
  for (uint8_t p = 0; p < cfg.panels; p++) {
    int ox = (p % panelCols()) * 8, oy = (p / panelCols()) * 8;
    for (int y = 0; y < 8; y++)
      for (int x = 0; x < 8; x++)
        if (rows[y][x] == 'X')
          // Czysta czerwien: wczesniejsze (255,20,60) dawalo roz/fuksje.
          setPx(ox + x, oy + y, scaled(RgbColor(255, 0, 0), (uint8_t)(pulse * 255)));
  }
  showFb();
}

// ---------- Tryb 3: napis z panelu (font 3x5) ----------
struct Glyph { uint16_t c; uint8_t rows[5]; };  // c = kod Unicode
const Glyph FONT[] = {
  {'A',{0b010,0b101,0b111,0b101,0b101}}, {'B',{0b110,0b101,0b110,0b101,0b110}},
  {'C',{0b011,0b100,0b100,0b100,0b011}}, {'D',{0b110,0b101,0b101,0b101,0b110}},
  {'E',{0b111,0b100,0b110,0b100,0b111}}, {'F',{0b111,0b100,0b110,0b100,0b100}},
  {'G',{0b011,0b100,0b101,0b101,0b011}}, {'H',{0b101,0b101,0b111,0b101,0b101}},
  {'I',{0b111,0b010,0b010,0b010,0b111}}, {'J',{0b001,0b001,0b001,0b101,0b010}},
  {'K',{0b101,0b110,0b100,0b110,0b101}}, {'L',{0b100,0b100,0b100,0b100,0b111}},
  {'M',{0b101,0b111,0b101,0b101,0b101}}, {'N',{0b101,0b111,0b111,0b111,0b101}},
  {'O',{0b010,0b101,0b101,0b101,0b010}}, {'P',{0b110,0b101,0b110,0b100,0b100}},
  {'Q',{0b010,0b101,0b101,0b110,0b011}}, {'R',{0b110,0b101,0b110,0b101,0b101}},
  {'S',{0b011,0b100,0b010,0b001,0b110}}, {'T',{0b111,0b010,0b010,0b010,0b010}},
  {'U',{0b101,0b101,0b101,0b101,0b111}}, {'V',{0b101,0b101,0b101,0b101,0b010}},
  {'W',{0b101,0b101,0b101,0b111,0b101}}, {'X',{0b101,0b101,0b010,0b101,0b101}},
  {'Y',{0b101,0b101,0b010,0b010,0b010}}, {'Z',{0b111,0b001,0b010,0b100,0b111}},
  {'0',{0b111,0b101,0b101,0b101,0b111}}, {'1',{0b010,0b110,0b010,0b010,0b111}},
  {'2',{0b010,0b101,0b001,0b010,0b111}}, {'3',{0b110,0b001,0b010,0b001,0b110}},
  {'4',{0b101,0b101,0b111,0b001,0b001}}, {'5',{0b111,0b100,0b110,0b001,0b110}},
  {'6',{0b011,0b100,0b110,0b101,0b010}}, {'7',{0b111,0b001,0b010,0b010,0b010}},
  {'8',{0b010,0b101,0b010,0b101,0b010}}, {'9',{0b010,0b101,0b011,0b001,0b110}},
  {'!',{0b010,0b010,0b010,0b000,0b010}}, {'?',{0b110,0b001,0b010,0b000,0b010}},
  {'.',{0b000,0b000,0b000,0b000,0b010}}, {',',{0b000,0b000,0b000,0b010,0b100}},
  {'-',{0b000,0b000,0b111,0b000,0b000}}, {'+',{0b000,0b010,0b111,0b010,0b000}},
  {':',{0b000,0b010,0b000,0b010,0b000}}, {'/',{0b001,0b001,0b010,0b100,0b100}},
  {'%',{0b101,0b001,0b010,0b100,0b101}}, {'=',{0b000,0b111,0b000,0b111,0b000}},
  {'<',{0b001,0b010,0b100,0b010,0b001}}, {'>',{0b100,0b010,0b001,0b010,0b100}},
  {'(',{0b001,0b010,0b010,0b010,0b001}}, {')',{0b100,0b010,0b010,0b010,0b100}},
  {'*',{0b101,0b010,0b101,0b000,0b000}},
  {0x0104,{0b010,0b101,0b111,0b101,0b001}},  // Ą
  {0x0106,{0b001,0b011,0b100,0b100,0b011}},  // Ć
  {0x0118,{0b111,0b100,0b110,0b111,0b001}},  // Ę
  {0x0141,{0b100,0b100,0b110,0b100,0b111}},  // Ł
  {0x0143,{0b001,0b101,0b111,0b101,0b101}},  // Ń
  {0x00D3,{0b001,0b010,0b101,0b101,0b010}},  // Ó
  {0x015A,{0b001,0b011,0b100,0b001,0b110}},  // Ś
  {0x0179,{0b001,0b111,0b001,0b010,0b111}},  // Ź
  {0x017B,{0b010,0b111,0b001,0b010,0b111}},  // Ż
  {' ',{0,0,0,0,0}}
};
// Czcionka 5x8 na cala wysokosc matrycy w stylu HD44780 (cienkie kreski
// 1 px, jak w CGROM wyswietlacza znakowego; oryginal HD44780 ma znaki
// 5x7 + pusty wiersz kursora, tu rozciagniete na pelne 8 wierszy).
struct Glyph8 { uint16_t c; uint8_t rows[8]; };
const Glyph8 FONT8[] = {
  {'A',{0b01110,0b10001,0b10001,0b11111,0b10001,0b10001,0b10001,0b10001}},
  {'B',{0b11110,0b10001,0b10001,0b11110,0b10001,0b10001,0b10001,0b11110}},
  {'C',{0b01111,0b10000,0b10000,0b10000,0b10000,0b10000,0b10000,0b01111}},
  {'D',{0b11110,0b10001,0b10001,0b10001,0b10001,0b10001,0b10001,0b11110}},
  {'E',{0b11111,0b10000,0b10000,0b11110,0b10000,0b10000,0b10000,0b11111}},
  {'F',{0b11111,0b10000,0b10000,0b11110,0b10000,0b10000,0b10000,0b10000}},
  {'G',{0b01111,0b10000,0b10000,0b10111,0b10001,0b10001,0b10001,0b01110}},
  {'H',{0b10001,0b10001,0b10001,0b11111,0b10001,0b10001,0b10001,0b10001}},
  {'I',{0b01110,0b00100,0b00100,0b00100,0b00100,0b00100,0b00100,0b01110}},
  {'J',{0b00111,0b00010,0b00010,0b00010,0b00010,0b00010,0b10010,0b01100}},
  {'K',{0b10001,0b10010,0b10100,0b11000,0b10100,0b10010,0b10001,0b10001}},
  {'L',{0b10000,0b10000,0b10000,0b10000,0b10000,0b10000,0b10000,0b11111}},
  {'M',{0b10001,0b11011,0b10101,0b10101,0b10001,0b10001,0b10001,0b10001}},
  {'N',{0b10001,0b11001,0b10101,0b10011,0b10001,0b10001,0b10001,0b10001}},
  {'O',{0b01110,0b10001,0b10001,0b10001,0b10001,0b10001,0b10001,0b01110}},
  {'P',{0b11110,0b10001,0b10001,0b11110,0b10000,0b10000,0b10000,0b10000}},
  {'Q',{0b01110,0b10001,0b10001,0b10001,0b10101,0b10010,0b01101,0b00101}},
  {'R',{0b11110,0b10001,0b10001,0b11110,0b10100,0b10010,0b10001,0b10001}},
  {'S',{0b01111,0b10000,0b10000,0b01110,0b00001,0b00001,0b00001,0b11110}},
  {'T',{0b11111,0b00100,0b00100,0b00100,0b00100,0b00100,0b00100,0b00100}},
  {'U',{0b10001,0b10001,0b10001,0b10001,0b10001,0b10001,0b10001,0b01110}},
  {'V',{0b10001,0b10001,0b10001,0b10001,0b10001,0b10001,0b01010,0b00100}},
  {'W',{0b10001,0b10001,0b10001,0b10001,0b10101,0b10101,0b11011,0b10001}},
  {'X',{0b10001,0b10001,0b01010,0b00100,0b00100,0b01010,0b10001,0b10001}},
  {'Y',{0b10001,0b10001,0b01010,0b00100,0b00100,0b00100,0b00100,0b00100}},
  {'Z',{0b11111,0b00001,0b00010,0b00100,0b01000,0b10000,0b10000,0b11111}},
  {'0',{0b01110,0b10011,0b10101,0b11001,0b10001,0b10001,0b10001,0b01110}},
  {'1',{0b00100,0b01100,0b00100,0b00100,0b00100,0b00100,0b00100,0b01110}},
  {'2',{0b01110,0b10001,0b00001,0b00010,0b00100,0b01000,0b10000,0b11111}},
  {'3',{0b11110,0b00001,0b00001,0b01110,0b00001,0b00001,0b00001,0b11110}},
  {'4',{0b00010,0b00110,0b01010,0b10010,0b11111,0b00010,0b00010,0b00010}},
  {'5',{0b11111,0b10000,0b11110,0b00001,0b00001,0b00001,0b10001,0b01110}},
  {'6',{0b01110,0b10000,0b10000,0b11110,0b10001,0b10001,0b10001,0b01110}},
  {'7',{0b11111,0b00001,0b00010,0b00100,0b00100,0b00100,0b00100,0b00100}},
  {'8',{0b01110,0b10001,0b10001,0b01110,0b10001,0b10001,0b10001,0b01110}},
  {'9',{0b01110,0b10001,0b10001,0b10001,0b01111,0b00001,0b00001,0b01110}},
  {'!',{0b00100,0b00100,0b00100,0b00100,0b00100,0b00100,0b00000,0b00100}},
  {'?',{0b01110,0b10001,0b00001,0b00010,0b00100,0b00100,0b00000,0b00100}},
  {'.',{0b00000,0b00000,0b00000,0b00000,0b00000,0b00000,0b00000,0b00100}},
  {',',{0b00000,0b00000,0b00000,0b00000,0b00000,0b00100,0b00100,0b01000}},
  {'-',{0b00000,0b00000,0b00000,0b11111,0b00000,0b00000,0b00000,0b00000}},
  {'+',{0b00000,0b00100,0b00100,0b11111,0b00100,0b00100,0b00000,0b00000}},
  {'%',{0b11001,0b11010,0b00001,0b00010,0b00100,0b01000,0b10110,0b10011}},
  {'/',{0b00001,0b00001,0b00010,0b00010,0b00100,0b01000,0b10000,0b10000}},
  {':',{0b00000,0b00100,0b00100,0b00000,0b00000,0b00100,0b00100,0b00000}},
  {'(',{0b00010,0b00100,0b01000,0b01000,0b01000,0b01000,0b00100,0b00010}},
  {')',{0b01000,0b00100,0b00010,0b00010,0b00010,0b00010,0b00100,0b01000}},
  {'<',{0b00010,0b00100,0b01000,0b10000,0b01000,0b00100,0b00010,0b00000}},
  {'>',{0b01000,0b00100,0b00010,0b00001,0b00010,0b00100,0b01000,0b00000}},
  {'=',{0b00000,0b00000,0b11111,0b00000,0b11111,0b00000,0b00000,0b00000}},
  {'*',{0b00000,0b10101,0b01110,0b11111,0b01110,0b10101,0b00000,0b00000}},
  {0x0104,{0b01110,0b10001,0b10001,0b11111,0b10001,0b10001,0b10001,0b00011}},  // Ą
  {0x0106,{0b00010,0b00100,0b01111,0b10000,0b10000,0b10000,0b10000,0b01111}},  // Ć
  {0x0118,{0b11111,0b10000,0b10000,0b11110,0b10000,0b10000,0b11111,0b00001}},  // Ę
  {0x0141,{0b10000,0b10000,0b10000,0b01100,0b11000,0b10000,0b10000,0b11111}},  // Ł
  {0x0143,{0b00010,0b00100,0b10001,0b11001,0b10101,0b10011,0b10001,0b10001}},  // Ń
  {0x00D3,{0b00010,0b00100,0b01110,0b10001,0b10001,0b10001,0b10001,0b01110}},  // Ó
  {0x015A,{0b00010,0b00100,0b01111,0b10000,0b01110,0b00001,0b00001,0b11110}},  // Ś
  {0x0179,{0b00010,0b00100,0b11111,0b00001,0b00010,0b00100,0b01000,0b11111}},  // Ź
  {0x017B,{0b00100,0b00000,0b11111,0b00001,0b00010,0b00100,0b01000,0b11111}},  // Ż
  {'a',{0b00000,0b00000,0b01110,0b00001,0b01111,0b10001,0b10011,0b01101}},  // a
  {'b',{0b10000,0b10000,0b11110,0b10001,0b10001,0b10001,0b10001,0b11110}},  // b
  {'c',{0b00000,0b00000,0b01111,0b10000,0b10000,0b10000,0b10000,0b01111}},  // c
  {'d',{0b00001,0b00001,0b01111,0b10001,0b10001,0b10001,0b10001,0b01111}},  // d
  {'e',{0b00000,0b00000,0b01110,0b10001,0b11111,0b10000,0b10000,0b01110}},  // e
  {'f',{0b00110,0b01000,0b01000,0b11110,0b01000,0b01000,0b01000,0b01000}},  // f
  {'g',{0b00000,0b00000,0b01111,0b10001,0b10001,0b01111,0b00001,0b01110}},  // g
  {'h',{0b10000,0b10000,0b11110,0b10001,0b10001,0b10001,0b10001,0b10001}},  // h
  {'i',{0b00100,0b00000,0b01100,0b00100,0b00100,0b00100,0b00100,0b01110}},  // i
  {'j',{0b00010,0b00000,0b00110,0b00010,0b00010,0b00010,0b10010,0b01100}},  // j
  {'k',{0b10000,0b10000,0b10010,0b10100,0b11000,0b10100,0b10010,0b10001}},  // k
  {'l',{0b01100,0b00100,0b00100,0b00100,0b00100,0b00100,0b00100,0b01110}},  // l
  {'m',{0b00000,0b00000,0b11010,0b10101,0b10101,0b10101,0b10101,0b10101}},  // m
  {'n',{0b00000,0b00000,0b11110,0b10001,0b10001,0b10001,0b10001,0b10001}},  // n
  {'o',{0b00000,0b00000,0b01110,0b10001,0b10001,0b10001,0b10001,0b01110}},  // o
  {'p',{0b00000,0b00000,0b11110,0b10001,0b10001,0b11110,0b10000,0b10000}},  // p
  {'q',{0b00000,0b00000,0b01111,0b10001,0b10001,0b01111,0b00001,0b00001}},  // q
  {'r',{0b00000,0b00000,0b10110,0b11001,0b10000,0b10000,0b10000,0b10000}},  // r
  {'s',{0b00000,0b00000,0b01111,0b10000,0b01110,0b00001,0b00001,0b11110}},  // s
  {'t',{0b01000,0b01000,0b11110,0b01000,0b01000,0b01000,0b01001,0b00110}},  // t
  {'u',{0b00000,0b00000,0b10001,0b10001,0b10001,0b10001,0b10011,0b01101}},  // u
  {'v',{0b00000,0b00000,0b10001,0b10001,0b10001,0b10001,0b01010,0b00100}},  // v
  {'w',{0b00000,0b00000,0b10001,0b10001,0b10101,0b10101,0b11011,0b10001}},  // w
  {'x',{0b00000,0b00000,0b10001,0b01010,0b00100,0b01010,0b10001,0b10001}},  // x
  {'y',{0b00000,0b00000,0b10001,0b10001,0b10001,0b01111,0b00001,0b01110}},  // y
  {'z',{0b00000,0b00000,0b11111,0b00001,0b00010,0b00100,0b01000,0b11111}},  // z
  {0x0105,{0b00000,0b00000,0b01110,0b00001,0b01111,0b10001,0b10011,0b00011}},  // ą
  {0x0107,{0b00010,0b00100,0b01111,0b10000,0b10000,0b10000,0b10000,0b01111}},  // ć
  {0x0119,{0b00000,0b00000,0b01110,0b10001,0b11111,0b10000,0b01110,0b00001}},  // ę
  {0x0142,{0b01100,0b00100,0b00100,0b01100,0b11000,0b00100,0b00100,0b01110}},  // ł
  {0x0144,{0b00010,0b00100,0b11110,0b10001,0b10001,0b10001,0b10001,0b10001}},  // ń
  {0x00F3,{0b00010,0b00100,0b01110,0b10001,0b10001,0b10001,0b10001,0b01110}},  // ó
  {0x015B,{0b00010,0b00100,0b01111,0b10000,0b01110,0b00001,0b00001,0b11110}},  // ś
  {0x017A,{0b00010,0b00100,0b11111,0b00001,0b00010,0b00100,0b01000,0b11111}},  // ź
  {0x017C,{0b00100,0b00000,0b11111,0b00001,0b00010,0b00100,0b01000,0b11111}},  // ż
  {' ',{0b00000,0b00000,0b00000,0b00000,0b00000,0b00000,0b00000,0b00000}},
};
const uint8_t *glyph(uint16_t c) {
  // Mala czcionka 3x5 nie ma malych liter: pokaz jako wielkie.
  if (c >= 'a' && c <= 'z') c -= 32;
  switch (c) {
    case 0x0105: c = 0x0104; break;  // ą -> Ą
    case 0x0107: c = 0x0106; break;  // ć -> Ć
    case 0x0119: c = 0x0118; break;  // ę -> Ę
    case 0x0142: c = 0x0141; break;  // ł -> Ł
    case 0x0144: c = 0x0143; break;  // ń -> Ń
    case 0x00F3: c = 0x00D3; break;  // ó -> Ó
    case 0x015B: c = 0x015A; break;  // ś -> Ś
    case 0x017A: c = 0x0179; break;  // ź -> Ź
    case 0x017C: c = 0x017B; break;  // ż -> Ż
  }
  for (uint8_t i = 0; i < sizeof(FONT) / sizeof(FONT[0]); i++)
    if (FONT[i].c == c) return FONT[i].rows;
  return FONT[sizeof(FONT) / sizeof(FONT[0]) - 1].rows;  // spacja
}
const uint8_t *glyph8(uint16_t c) {
  for (uint8_t i = 0; i < sizeof(FONT8) / sizeof(FONT8[0]); i++)
    if (FONT8[i].c == c) return FONT8[i].rows;
  return FONT8[sizeof(FONT8) / sizeof(FONT8[0]) - 1].rows;  // spacja
}

// Kolory napisu: 0 = teczowy, 1..8 ponizsza lista.
const char *TEXT_COLOR_NAMES[9] = {
  "Tęczowy", "Czerwony", "Zielony", "Niebieski", "Żółty",
  "Cyjan", "Fioletowy", "Pomarańczowy", "Biały"
};
RgbColor textColorValue(uint8_t idx) {
  const RgbColor cols[8] = {
    RgbColor(255,0,0), RgbColor(0,255,60), RgbColor(0,80,255), RgbColor(255,200,0),
    RgbColor(0,220,255), RgbColor(180,0,255), RgbColor(255,90,0), RgbColor(255,255,255)
  };
  return cols[(idx - 1) & 7];
}

// Tekst z panelu: wielkosc liter zachowana (czcionka 8 ma male litery,
// mala czcionka 3x5 pokazuje je jako wielkie), polskie znaki w UTF-8.
void setText(uint8_t slot, const String &in) {
  uint8_t out = 0;
  for (uint16_t i = 0; i < in.length() && out < sizeof(cfg.texts[slot]) - 1; i++) {
    uint8_t c = in[i];
    if (c >= 0xC0 && i + 1 < in.length()) {  // UTF-8, polskie znaki
      uint16_t pair = (c << 8) | (uint8_t)in[i + 1];
      bool polish = false;
      switch (pair) {
        case 0xC484: case 0xC485:  // Ą ą
        case 0xC486: case 0xC487:  // Ć ć
        case 0xC498: case 0xC499:  // Ę ę
        case 0xC581: case 0xC582:  // Ł ł
        case 0xC583: case 0xC584:  // Ń ń
        case 0xC393: case 0xC3B3:  // Ó ó
        case 0xC59A: case 0xC59B:  // Ś ś
        case 0xC5B9: case 0xC5BA:  // Ź ź
        case 0xC5BB: case 0xC5BC:  // Ż ż
          polish = true; break;
      }
      if (polish && out < sizeof(cfg.texts[slot]) - 2) {
        cfg.texts[slot][out++] = c;
        cfg.texts[slot][out++] = in[i + 1];
      }
      i++;
      continue;
    }
    if (c >= 32 && c <= 126) cfg.texts[slot][out++] = c;
  }
  cfg.texts[slot][out] = '\0';
}

// Dekodowanie tekstu UTF-8 na kody Unicode (maks. 48 znakow).
uint8_t decodeText(const char *text, uint16_t *codes) {
  uint8_t n = 0;
  for (uint16_t i = 0; text[i] && n < 48; i++) {
    uint8_t c = text[i];
    if (c >= 0xC0 && text[i + 1]) {
      uint8_t c2 = text[i + 1];
      codes[n++] = ((c & 0x1F) << 6) | (c2 & 0x3F);
      i++;
    } else if (c < 0x80) {
      codes[n++] = c;
    }
  }
  return n;
}

// Czy kolumna tx napisu ma zapalony piksel w wierszu row?
// Czcionka 5: znak 3x5 co 4 kolumny; czcionka 8: znak 5x8 co 6 kolumn.
bool textColumnLit(const uint16_t *codes, int textW, int tx, int row) {
  if (tx < 0 || tx >= textW) return false;
  if (cfg.textSize == 8) {
    int col = tx % 6;
    if (col == 5) return false;
    return glyph8(codes[tx / 6])[row] & (1 << (4 - col));
  }
  int col = tx % 4;
  if (col == 3) return false;
  return glyph(codes[tx / 4])[row] & (1 << (2 - col));
}

void renderText(float t) {
  // Wybor tekstu: tylko aktywny slot albo wszystkie trzy po kolei
  // (kazdy przewija sie raz do konca, potem nastepny).
  uint8_t slot = cfg.textSlot;
  float localT = t;
  if (cfg.textCycle) {
    float periods[3];
    float total = 0;
    for (uint8_t k = 0; k < 3; k++) {
      uint16_t tmp[48];
      uint8_t n = decodeText(cfg.texts[k], tmp);
      periods[k] = n ? (n * ((cfg.textSize == 8) ? 6 : 4) + canvasW()) / 7.0f : 0;
      total += periods[k];
    }
    if (total > 0) {
      float tt = fmodf(t, total);
      for (uint8_t k = 0; k < 3; k++) {
        if (periods[k] > 0 && tt < periods[k]) { slot = k; localT = tt; break; }
        tt -= periods[k];
      }
    }
  }
  const char *text = cfg.texts[slot][0] ? cfg.texts[slot] : "FLYLOKIETEK";
  uint16_t codes[48];
  uint8_t numChars = decodeText(text, codes);
  const int charW = (cfg.textSize == 8) ? 6 : 4;
  const int glyphH = (cfg.textSize == 8) ? 8 : 5;
  const int textW = numChars * charW;
  int yOff = (canvasH() - glyphH) / 2;
  // Sila plynnego przejscia 0..100%: 0 = skokowo co kolumne,
  // 100% = pelna interpolacja (litery sie rozplywaja), srodek = kompromis.
  float strength = cfg.textSmooth / 100.0f;
  float offset = fmodf(localT * 7.0f, (float)(textW + canvasW()));
  clearFb();
  for (int sx = 0; sx < canvasW(); sx++) {
    float pos = sx + offset - canvasW();
    int i0 = (int)floorf(pos);
    float frac = pos - i0;
    int nearest = (frac < 0.5f) ? i0 : i0 + 1;
    for (int row = 0; row < glyphH; row++) {
      float smooth = 0;
      if (textColumnLit(codes, textW, i0, row)) smooth += 1.0f - frac;
      if (textColumnLit(codes, textW, i0 + 1, row)) smooth += frac;
      float step = textColumnLit(codes, textW, nearest, row) ? 1.0f : 0.0f;
      float v = (1.0f - strength) * step + strength * smooth;
      if (v <= 0.01f) continue;
      RgbColor c;
      if (cfg.textColor == 0) {
        float hue = fmodf(pos / 48.0f + localT * 0.05f, 1.0f);
        if (hue < 0) hue += 1.0f;
        c = RgbColor(HsbColor(hue, 1.0f, 1.0f));
      } else {
        c = textColorValue(cfg.textColor);
      }
      setPx(sx, yOff + row, scaled(c, (uint8_t)(v * 255)));
    }
  }
  showFb();
}

// ---------- Tryb 4: skan Knight Rider (pionowy pasek) ----------
void renderScan(float t) {
  bool vertical = canvasH() > canvasW();      // kolumna paneli: pasek jedzie w dol
  int span = vertical ? canvasH() : canvasW();
  float ph = fmodf(t * 0.55f, 2.0f);
  float pos = (ph < 1.0f ? ph : 2.0f - ph) * (span - 1);
  clearFb();
  for (int i = 0; i < span; i++) {
    float d = fabsf(i - pos);
    uint8_t v = (uint8_t)(255.0f * expf(-d * d * 0.9f));
    RgbColor c = scaled(RgbColor(255, 0, 0), v);
    if (vertical) { for (int x = 0; x < canvasW(); x++) setPx(x, i, c); }
    else          { for (int y = 0; y < canvasH(); y++) setPx(i, y, c); }
  }
  showFb();
}

// ---------- Tryby 6/7: zestaw ikon 8x8 ----------
// Ikony powtarzaja sie na kazdym panelu. Wyzwalanie z zewnatrz (przyszly
// pilot, Home Assistant, skrypt): GET /icon?i=0..2, /mode?m=0..9,
// /trend?dir=up albo /trend?dir=down - dzialaja od razu, bez zapisu EEPROM.
// Zostaja tylko ikony czytelne na 8x8 (decyzja Martina 30.12.2026 po
// tescie na sprzecie: usmiech, lapka, dzwonek, gwiazdka, Instagram
// i TikTok usuniete).
const char *ICON_NAMES[NUM_ICONS] = {
  "YouTube", "Kurs w górę", "Kurs w dół"
};
const char *ICONS[NUM_ICONS][8] = {
  {"........",".RRRRRR.","RRRWRRRR","RRRWWRRR","RRRWWWRR","RRRWWRRR","RRRWRRRR",".RRRRRR."},  // YouTube
  {"...GG...","..GGGG..",".GGGGGG.","GGGGGGGG","...GG...","...GG...","...GG...","...GG..."},  // w gore
  {"...RR...","...RR...","...RR...","...RR...","RRRRRRRR",".RRRRRR.","..RRRR..","...RR..."}   // w dol
};

RgbColor iconColor(char c) {
  switch (c) {
    case 'Y': return RgbColor(255, 200, 0);
    case 'O': return RgbColor(247, 147, 26);
    case 'R': return RgbColor(255, 0, 0);
    case 'W': return RgbColor(255, 255, 255);
    case 'G': return RgbColor(0, 220, 60);
    case 'B': return RgbColor(0, 90, 255);
    case 'C': return RgbColor(0, 220, 255);
    case 'P': return RgbColor(255, 0, 140);
    case 'S': return RgbColor(255, 180, 120);
    case 'K': return RgbColor(20, 20, 20);
    default:  return RgbColor(0);
  }
}

void renderIcon(float t, uint8_t idx) {
  if (idx >= NUM_ICONS) idx = 0;
  // Delikatny ruch zalezny od ikony.
  int dx = 0, dy = 0;
  uint8_t level = 255;
  switch (idx) {
    case 1: dy = -((int)(t * 2.5f) % 3); break;                      // strzalka w gore
    case 2: dy = ((int)(t * 2.5f) % 3); break;                       // strzalka w dol
  }
  clearFb();
  for (uint8_t p = 0; p < cfg.panels; p++) {
    int ox = (p % panelCols()) * 8, oy = (p / panelCols()) * 8;
    for (int y = 0; y < 8; y++)
      for (int x = 0; x < 8; x++) {
        char c = ICONS[idx][y][x];
        if (c != '.') setPx(ox + x + dx, oy + y + dy, scaled(iconColor(c), level));
      }
  }
  showFb();
}


// ---------- Efekty (tryby 10-14), na calej powierzchni zestawu ----------
uint8_t fxHeat[48][48];
uint8_t fxLastMode = 255;
int fxLastW = 0, fxLastH = 0;
float fxLastStep = 0;

bool fxReset(uint8_t mode, int w, int h) {
  if (fxLastMode == mode && fxLastW == w && fxLastH == h) return false;
  fxLastMode = mode; fxLastW = w; fxLastH = h; fxLastStep = 0;
  memset(fxHeat, 0, sizeof(fxHeat));
  return true;
}

RgbColor firePalette(uint8_t v) {
  // Ciemna czerwien u gory plomieni, czerwien w srodku, pomarancz
  // tylko przy podstawie. Bez zoltego i bieli.
  if (v < 60)  return RgbColor(v * 2, 0, 0);
  if (v < 120) return RgbColor(120 + v, v / 4, 0);
  return RgbColor(255, 30 + (v - 120), 0);
}

void renderFire(float t) {
  int w = canvasW(), h = canvasH();
  fxReset(10, w, h);
  if (t - fxLastStep > 0.045f) {  // krok symulacji ok. 22/s
    fxLastStep = t;
    for (int x = 0; x < w; x++)
      fxHeat[x][h - 1] = 112 + random(74);
    for (int y = 0; y < h - 1; y++)
      for (int x = 0; x < w; x++) {
        int sum = fxHeat[x][y + 1] * 2 +
                  fxHeat[(x + w - 1) % w][y + 1] + fxHeat[(x + 1) % w][y + 1];
        int v = sum / 4 - random(21 + (h - y) * 6);
        fxHeat[x][y] = v < 0 ? 0 : v;
      }
  }
  clearFb();
  for (int x = 0; x < w; x++)
    for (int y = 0; y < h; y++)
      if (fxHeat[x][y] > 15) setPx(x, y, firePalette(fxHeat[x][y]));
  showFb();
}





void render(uint32_t now) {
  uint8_t mode = cfg.mode;
  if (mode == 5) {                              // demo co 8 s
    const uint8_t demoModes[6] = {1, 2, 3, 4, 9, 10};
    mode = demoModes[(now / 8000) % 6];
  }
  float t = now / 1000.0f * (0.4f + cfg.speed * 0.12f);  // predkosc 5 = tempo 1.0
  switch (mode) {
    case 0: renderTest(now);   break;
    case 1: renderRainbow(t);  break;
    case 2: renderHeart(t);    break;
    case 3: renderText(t);     break;
    case 4: renderScan(t);     break;
    case 6: case 7: case 8: renderIcon(t, mode - 6); break;
    case 9: renderIcon(t, (now / 2000) % NUM_ICONS); break;  // pokaz co 2 s
    case 10: renderFire(t);  break;
  }
  // Dioda na module miga w rytm animacji (LOW = wlaczona). Celowo bez
  // analogWrite: programowe PWM chodzi na przerwaniach timera i moglo
  // zaklocac transmisje DMA do matrycy (test v0.1.0-test2).
  bool ledOn;
  if (mode == 2) {  // serce: dioda swieci w szczycie pulsowania
    ledOn = sinf(t * 4.6f) > 0.3f;
  } else {
    ledOn = sinf(t * 4.2f) > 0;
  }
  digitalWrite(PIN_LED_TX, ledOn ? LOW : HIGH);
  digitalWrite(PIN_LED_GPIO2, ledOn ? LOW : HIGH);
}

// ---------- Panel WWW ----------
const char *MODE_NAMES_EN[NUM_MODES] = {
  "LED order test", "Rainbow", "Heart", "Text (from panel)",
  "Knight Rider scan", "Demo (all in turn)", "YouTube icon",
  "Price up icon", "Price down icon", "Icon show",
  "Effect: fire"
};
const char *TEXT_COLOR_NAMES_EN[9] = {
  "Rainbow", "Red", "Green", "Blue", "Yellow",
  "Cyan", "Purple", "Orange", "White"
};
// Tlumaczenie etykiety panelu: polski / English (cfg.lang).
const char *tr(const char *pl, const char *en) { return cfg.lang ? en : pl; }

String pageHtml() {
  String h;
  h.reserve(5600);
  h += F("<!DOCTYPE html><html lang='");
  h += cfg.lang ? "en" : "pl";
  h += F("'><head><meta charset='utf-8'>"
         "<meta name='viewport' content='width=device-width,initial-scale=1'>"
         "<title>WS2812B-64 ESP-01</title><style>"
         "body{font-family:sans-serif;background:#111;color:#eee;margin:20px}"
         "h1{font-size:20px;color:#6cf}label{display:block;margin:16px 0 4px}"
         "input[type=range]{width:100%;height:36px}select{width:100%;height:40px;font-size:16px}"
         "input[type=text],input[type=password]{width:100%;height:44px;font-size:18px;box-sizing:border-box}"
         ".v{color:#9df;font-weight:bold}"
         "button{width:100%;height:52px;font-size:18px;border:0;border-radius:8px;margin-top:14px}"
         "#save{background:#06c;color:#fff}#restart{background:#333;color:#eee}"
         "#msg{min-height:22px;color:#8f8}</style></head><body>");
  h += "<h1>" + String(tr("Matryca WS2812B-64 (8×8)", "WS2812B-64 matrix (8×8)")) + "</h1>";
  h += "<label>" + String(tr("Język panelu", "Panel language")) + "</label><select id='lang'>";
  h += String("<option value='0'") + (!cfg.lang ? " selected" : "") + ">Polski</option>";
  h += String("<option value='1'") + (cfg.lang ? " selected" : "") + ">English</option>";
  h += F("</select>");
  h += "<label>" + String(tr("Liczba paneli w szeregu (OUT → IN)", "Number of panels in chain (OUT → IN)")) + "</label><select id='p'>";
  for (uint8_t i = 1; i <= MAX_PANELS; i++) {
    h += "<option value='" + String(i) + "'";
    if (i == cfg.panels) h += " selected";
    h += ">" + String(i) + (i == 1 ? tr(" panel", " panel") : tr(" panele", " panels")) + "</option>";
  }
  h += "</select><label>" + String(tr("Układ paneli", "Panel arrangement")) + "</label><select id='a'>";
  const char *arrs[4] = {tr("Rząd (obok siebie)", "Row (side by side)"),
                         tr("Kolumna (jeden pod drugim)", "Column (stacked)"),
                         tr("Siatka 2 kolumny", "Grid, 2 columns"),
                         tr("Siatka 3 kolumny", "Grid, 3 columns")};
  for (uint8_t i = 0; i < 4; i++) {
    h += "<option value='" + String(i) + "'";
    if (i == cfg.arrangement) h += " selected";
    h += ">" + String(arrs[i]) + "</option>";
  }
  h += "</select><label>" + String(tr("Tryb", "Mode")) + "</label><select id='m'>";
  for (uint8_t i = 0; i < NUM_MODES; i++) {
    h += "<option value='" + String(i) + "'";
    if (i == cfg.mode) h += " selected";
    h += ">" + String(cfg.lang ? MODE_NAMES_EN[i] : MODE_NAMES[i]) + "</option>";
  }
  h += F("</select>");
  for (uint8_t k = 0; k < 3; k++) {
    h += "<label>" + String(tr("Tekst ", "Text ")) + String(k + 1) +
         String(tr(" (tryb Napis, maks. 48 znaków)", " (Text mode, max 48 chars)")) + "</label>"
         "<input type='text' id='txt" + String(k + 1) + "' maxlength='48' value='" + String(cfg.texts[k]) + "'>";
  }
  h += "<label>" + String(tr("Aktywny tekst", "Active text")) + "</label><select id='slot'>";
  for (uint8_t k = 0; k < 3; k++)
    h += String("<option value='") + k + "'" + (cfg.textSlot == k ? " selected" : "") + ">" +
         String(tr("Tekst ", "Text ")) + String(k + 1) + "</option>";
  h += "</select><label>" + String(tr("Pokazywanie tekstów", "Text display")) + "</label><select id='cyc'>";
  h += String("<option value='0'") + (!cfg.textCycle ? " selected" : "") + ">" +
       String(tr("Tylko aktywny tekst", "Active text only")) + "</option>";
  h += String("<option value='1'") + (cfg.textCycle ? " selected" : "") + ">" +
       String(tr("Przewijaj wszystkie 3 po kolei", "Scroll all 3 in turn")) + "</option>";
  h += "</select><label>" + String(tr("Kolor napisu", "Text color")) + "</label><select id='tc'>";
  for (uint8_t i = 0; i < 9; i++) {
    h += "<option value='" + String(i) + "'";
    if (i == cfg.textColor) h += " selected";
    h += ">" + String(cfg.lang ? TEXT_COLOR_NAMES_EN[i] : TEXT_COLOR_NAMES[i]) + "</option>";
  }
  h += F("</select>");
  h += "<label>" + String(tr("Płynność przejścia napisu", "Text scroll smoothness")) +
       ": <span class='v' id='tsv'>" + String(cfg.textSmooth) + "</span>%</label>"
       "<input type='range' id='ts' min='0' max='100' step='5' value='" + String(cfg.textSmooth) + "'>";
  h += "<label>" + String(tr("Rozmiar czcionki napisu", "Text font size")) + "</label><select id='tz'>";
  h += String("<option value='5'") + (cfg.textSize == 5 ? " selected" : "") + ">" +
       String(tr("5 (mała, 3×5)", "5 (small, 3×5)")) + "</option>";
  h += String("<option value='8'") + (cfg.textSize == 8 ? " selected" : "") + ">" +
       String(tr("8 (cała matryca, styl HD44780)", "8 (full matrix, HD44780 style)")) + "</option>";
  h += F("</select>");
  h += "<label>" + String(tr("Jasność", "Brightness")) + ": <span class='v' id='bv'>" +
       String(cfg.brightness) + "</span> / 160</label>"
       "<input type='range' id='b' min='5' max='160' value='" + String(cfg.brightness) + "'>";
  h += "<label>" + String(tr("Prędkość", "Speed")) + ": <span class='v' id='sv'>" +
       String(cfg.speed) + "</span></label>"
       "<input type='range' id='s' min='1' max='10' value='" + String(cfg.speed) + "'>";
  h += "<label>" + String(tr("Układ diod (gdy napis wygląda źle, zmień)",
                              "LED layout (change if text looks wrong)")) + "</label><select id='l'>";
  h += String("<option value='0'") + (cfg.layout == 0 ? " selected" : "") + ">" +
       String(tr("Zygzak (serpentine)", "Zigzag (serpentine)")) + "</option>";
  h += String("<option value='1'") + (cfg.layout == 1 ? " selected" : "") + ">" +
       String(tr("Wiersze w tę samą stronę", "Rows in same direction")) + "</option>";
  h += "</select><label>" + String(tr("Obrót matrycy", "Matrix rotation")) + "</label><select id='r'>";
  const char *rots[4] = {"0°", "90°", "180°", "270°"};
  for (uint8_t i = 0; i < 4; i++) {
    h += "<option value='" + String(i) + "'";
    if (i == cfg.rotation) h += " selected";
    h += ">" + String(rots[i]) + "</option>";
  }
  h += F("</select>");
  h += "<label>" + String(tr("Hasło Wi-Fi matrycy (min. 8 znaków; puste pole = bez zmian; obecnie: ",
                              "Matrix Wi-Fi password (min 8 chars; empty = unchanged; now: ")) +
       String(strlen(cfg.wifiPass) >= 8 ? tr("ustawione", "set") : tr("brak - otwarta sieć", "none - open network")) +
       ")</label><input type='password' id='wp' maxlength='63' autocomplete='new-password' placeholder='" +
       String(tr("nowe hasło Wi-Fi", "new Wi-Fi password")) + "'>";
  h += "<label><input type='checkbox' id='wpclear' style='width:auto'> " +
       String(tr("Usuń hasło Wi-Fi (otwarta sieć)", "Remove Wi-Fi password (open network)")) + "</label>";
  h += "<p style='color:#888'>" +
       String(tr("Hasło zapisuje klawisz Zapisz, a działa po restarcie modułu. "
                 "Zapomniane hasło kasuje przytrzymanie przycisku GPIO0 przez 5 sekund.",
                 "The Save button stores the password; it works after restarting the module. "
                 "Hold the GPIO0 button for 5 seconds to clear a forgotten password.")) + "</p>";
  h += "<button id='save'>" + String(tr("Zapisz", "Save")) + "</button>";
  h += "<button id='restart'>Restart</button><p id='msg'></p>";
  h += "<p style='color:#888'>" +
       String(tr("Zmiany działają od razu jako podgląd. Klawisz Zapisz utrwala ustawienia, "
                 "żeby przetrwały restart. Uwaga: 64 diody na pełnej białej pobierają ok. 3,8 A "
                 "przy 5 V na panel, dlatego przy większej liczbie paneli jasność jest automatycznie "
                 "ograniczana (160 / liczba paneli). Zasilanie +5 V i GND podłącz równolegle do "
                 "każdego panelu prosto z zasilacza, a dane prowadź szeregowo OUT → IN.",
                 "Changes apply immediately as a preview. The Save button stores settings so they "
                 "survive a restart. Note: 64 LEDs at full white draw about 3.8 A at 5 V per panel, "
                 "so brightness is limited automatically with more panels (160 / panel count). "
                 "Connect +5 V and GND in parallel to every panel straight from the power supply, "
                 "and run data in series OUT → IN.")) + "</p>";
  h += "<p><a href='/update' style='color:#6cf'>" +
       String(tr("Aktualizacja firmware (OTA)", "Firmware update (OTA)")) + "</a></p>";
  h += "<p style='color:#666'>Firmware " + String(FW_VERSION) + " · FlyLokietek</p><script>";
  h += "function q(){return 'lang='+lang.value+'&m='+m.value+'&b='+b.value+'&s='+s.value+'&l='+l.value+'&r='+r.value+'&p='+p.value+'&a='+a.value+'&tc='+tc.value+'&ts='+ts.value+'&tz='+tz.value+'&txt1='+encodeURIComponent(txt1.value)+'&txt2='+encodeURIComponent(txt2.value)+'&txt3='+encodeURIComponent(txt3.value)+'&slot='+slot.value+'&cyc='+cyc.value}";
  h += "function labels(){bv.textContent=b.value;sv.textContent=s.value;tsv.textContent=ts.value}";
  h += "['m','b','s','l','r','p','a','tc','ts','tz','txt1','txt2','txt3','slot','cyc'].forEach(function(id){document.getElementById(id).addEventListener('change',";
  h += "function(){labels();msg.textContent='" + String(tr("Podgląd - nie zapisano", "Preview - not saved")) + "';fetch('/preview?'+q())})});";
  h += "lang.addEventListener('change',function(){fetch('/preview?'+q()).then(function(){location.reload()})});";
  h += "save.onclick=function(){if(wp.value&&wp.value.length<8){msg.textContent='" +
       String(tr("Hasło Wi-Fi musi mieć min. 8 znaków", "Wi-Fi password must be at least 8 characters")) + "';return}";
  h += "fetch('/save?'+q()+'&wp='+encodeURIComponent(wp.value)+'&wpclear='+(wpclear.checked?1:0))";
  h += ".then(function(){msg.textContent='" +
       String(tr("Zapisano OK - hasło Wi-Fi zadziała po restarcie",
                 "Saved OK - Wi-Fi password works after restart")) +
       "';wp.value='';wpclear.checked=false})};";
  h += "restart.onclick=function(){if(confirm('" +
       String(tr("Restartować moduł?", "Restart the module?")) + "')){";
  h += "msg.textContent='" +
       String(tr("Restart... połącz się ponownie za kilka sekund",
                 "Restarting... reconnect in a few seconds")) + "';fetch('/restart')}};";
  h += F("</script></body></html>");
  return h;
}

uint32_t restartAtMs = 0;

void readArgs(bool forSave) {
  if (server.hasArg("m")) cfg.mode = server.arg("m").toInt();
  if (server.hasArg("b")) cfg.brightness = server.arg("b").toInt();
  if (server.hasArg("s")) cfg.speed = server.arg("s").toInt();
  if (server.hasArg("l")) cfg.layout = server.arg("l").toInt();
  if (server.hasArg("r")) cfg.rotation = server.arg("r").toInt();
  if (server.hasArg("p")) cfg.panels = server.arg("p").toInt();
  if (server.hasArg("a")) cfg.arrangement = server.arg("a").toInt();
  if (server.hasArg("i")) cfg.iconIdx = server.arg("i").toInt();
  if (server.hasArg("tc")) cfg.textColor = server.arg("tc").toInt();
  if (server.hasArg("ts")) cfg.textSmooth = server.arg("ts").toInt();
  if (server.hasArg("tz")) cfg.textSize = server.arg("tz").toInt();
  if (server.hasArg("txt1")) setText(0, server.arg("txt1"));
  if (server.hasArg("txt2")) setText(1, server.arg("txt2"));
  if (server.hasArg("txt3")) setText(2, server.arg("txt3"));
  if (server.hasArg("slot")) cfg.textSlot = server.arg("slot").toInt();
  if (server.hasArg("cyc")) cfg.textCycle = server.arg("cyc").toInt();
  if (server.hasArg("lang")) cfg.lang = server.arg("lang").toInt();
  if (forSave) {
    if (server.hasArg("wpclear") && server.arg("wpclear") == "1") {
      cfg.wifiPass[0] = '\0';
    } else if (server.hasArg("wp")) {
      String p = server.arg("wp");
      if (p.length() >= 8 && p.length() <= 63) {
        bool ok = true;
        for (uint16_t i = 0; i < p.length(); i++)
          if (p[i] < 32 || p[i] > 126) ok = false;
        if (ok) strncpy(cfg.wifiPass, p.c_str(), sizeof(cfg.wifiPass));
      }
    }
  }
  clampSettings();
}

void handlePreview() { readArgs(false); server.send(200, "text/plain", "OK"); }

// Wyzwalanie z zewnatrz (pilot / Home Assistant / skrypt w przyszlosci):
// dziala od razu w RAM, bez zapisu do EEPROM.
void handleIcon() {
  if (server.hasArg("i")) cfg.iconIdx = server.arg("i").toInt();
  clampSettings();
  cfg.mode = 6 + cfg.iconIdx;
  server.send(200, "text/plain", String("Ikona: ") + ICON_NAMES[cfg.iconIdx]);
}
void handleMode() {
  if (server.hasArg("m")) cfg.mode = server.arg("m").toInt();
  clampSettings();
  server.send(200, "text/plain", String("Tryb: ") + MODE_NAMES[cfg.mode]);
}
void handleText() {
  if (server.hasArg("slot")) {
    int v = server.arg("slot").toInt();
    if (v >= 1 && v <= 3) cfg.textSlot = v - 1;
  }
  cfg.textCycle = 0;
  cfg.mode = 3;  // tryb Napis
  clampSettings();
  server.send(200, "text/plain", "OK");
}
void handleTrend() {
  cfg.iconIdx = (server.arg("dir") == "down") ? 2 : 1;
  cfg.mode = 6 + cfg.iconIdx;
  server.send(200, "text/plain", String("Trend: ") + ICON_NAMES[cfg.iconIdx]);
}
void handleSave()    { readArgs(true); saveSettings(); server.send(200, "text/plain", "OK"); }
void handleRestart() { server.send(200, "text/plain", "OK"); restartAtMs = millis() + 500; }

// Wlasna strona OTA z duzymi klawiszami pod telefon (styl jak w kostce
// pogodowej); samo wgrywanie obsluguje biblioteczny ESP8266HTTPUpdateServer.
void handleUpdatePage() {
  String h;
  h.reserve(2000);
  h += F("<!DOCTYPE html><html lang='");
  h += cfg.lang ? "en" : "pl";
  h += F("'><head><meta charset='utf-8'>"
         "<meta name='viewport' content='width=device-width,initial-scale=1'>"
         "<title>OTA</title><style>"
         "body{font-family:sans-serif;background:#fff;color:#000;margin:24px}"
         "h1{font-size:30px;margin:10px 0 26px}"
         ".btn{display:block;width:100%;box-sizing:border-box;padding:30px 10px;"
         "font-size:28px;text-align:center;background:#e9e9e9;color:#000;"
         "border:2px solid #888;border-radius:8px;margin:0 0 22px;cursor:pointer}"
         "input[type=file]{display:none}"
         "input[type=submit]{-webkit-appearance:none;appearance:none}"
         "#fname{font-size:18px;color:#444;min-height:24px;margin:-8px 0 18px;word-break:break-all}"
         "p{color:#555;font-size:17px;line-height:1.5}"
         "a.btn{text-decoration:none}</style></head><body>");
  h += "<h1>" + String(tr("Aktualizacja firmware", "Firmware update")) + "</h1>";
  h += F("<form method='POST' action='/update' enctype='multipart/form-data'>"
         "<label class='btn' for='f'>");
  h += tr("Wybierz plik", "Choose file");
  h += F("</label><input type='file' id='f' name='update' accept='.bin'>"
         "<div id='fname'></div>");
  h += "<input class='btn' type='submit' value='" +
       String(tr("Wgraj firmware", "Upload firmware")) + "'></form>";
  h += "<p>" + String(tr("Obecna wersja: ", "Current version: ")) + FW_VERSION + ". " +
       String(tr("Nie odłączaj zasilania podczas wgrywania; moduł sam się zrestartuje.",
                 "Do not disconnect power during the update; the module restarts by itself.")) + "</p>";
  h += "<a class='btn' href='/'>" + String(tr("Wróć do panelu", "Back to panel")) + "</a>";
  h += F("<script>f.onchange=function(){fname.textContent=f.files[0]?f.files[0].name:''}</script>"
         "</body></html>");
  server.send(200, "text/html", h);
}

void setup() {
  loadSettings();
  cfg.brightness = 10;  // po uruchomieniu zawsze jasnosc 10 (decyzja Martina)

  pinMode(PIN_LED_TX, OUTPUT);
  pinMode(PIN_LED_GPIO2, OUTPUT);
  digitalWrite(PIN_LED_TX, HIGH);
  digitalWrite(PIN_LED_GPIO2, HIGH);
  pinMode(PIN_BUTTON, INPUT_PULLUP);

  strip.Begin();
  strip.ClearTo(RgbColor(0));
  strip.Show();

  WiFi.mode(WIFI_AP);
  WiFi.setOutputPower(15);       // mniejsza moc = mniejsze skoki poboru pradu
  if (strlen(cfg.wifiPass) >= 8) WiFi.softAP("FlyLokietek-Matrix64", cfg.wifiPass);
  else WiFi.softAP("FlyLokietek-Matrix64");  // puste haslo = otwarta siec
  server.on("/", []() { server.send(200, "text/html", pageHtml()); });
  server.on("/preview", handlePreview);
  server.on("/save", handleSave);
  server.on("/restart", handleRestart);
  server.on("/icon", handleIcon);
  server.on("/mode", handleMode);
  server.on("/trend", handleTrend);
  server.on("/text", handleText);
  server.on("/update", HTTP_GET, handleUpdatePage);  // duze klawisze pod telefon
  httpUpdater.setup(&server, "/update");  // OTA: biblioteczny mechanizm wgrywania
  server.begin();
}

void loop() {
  if (restartAtMs && millis() >= restartAtMs) ESP.restart();
  server.handleClient();

  // Opcjonalny przycisk na GPIO0:
  // krotkie nacisniecie = nastepny tryb, a w trybie Napis = nastepny tekst;
  // dlugie nacisniecie (>0,8 s) = zawsze nastepny tryb.
  static bool btnPrev = HIGH;
  static uint32_t btnChangeMs = 0;
  static uint32_t btnPressMs = 0;
  bool btn = digitalRead(PIN_BUTTON);
  static bool btnCleared = false;
  if (btn == LOW && btnPressMs && !btnCleared && millis() - btnPressMs > 5000) {
    btnCleared = true;  // ratunek: zapomniane haslo Wi-Fi
    cfg.wifiPass[0] = '\0';
    saveSettings();
    restartAtMs = millis() + 500;
  }
  if (btn == HIGH) btnCleared = false;
  if (btn != btnPrev && millis() - btnChangeMs > 40) {
    btnChangeMs = millis();
    btnPrev = btn;
    if (btn == LOW) {
      btnPressMs = millis();
    } else {
      if (millis() - btnPressMs > 800) {
        cfg.mode = (cfg.mode + 1) % NUM_MODES;
      } else if (cfg.mode == 3) {
        cfg.textSlot = (cfg.textSlot + 1) % 3;
        cfg.textCycle = 0;
      } else {
        cfg.mode = (cfg.mode + 1) % NUM_MODES;
      }
      saveSettings();
    }
  }

  static uint32_t lastFrameMs = 0;
  uint32_t now = millis();
  if (now - lastFrameMs >= 33) {   // ok. 30 klatek/s
    lastFrameMs = now;
    render(now);
  }
}
