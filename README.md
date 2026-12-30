# ESP-01 + matryca WS2812B-64

Kod powstał przy pomocy AI (Muse); testy na sprzęcie i decyzje projektowe: FlyLokietek.

Jeden moduł ESP-01 (ESP8266) steruje 1–6 panelami LED WS2812B-64 (8×8, 64 diody RGB)
połączonymi w szereg — do 384 diod, np. wyświetlacz 48×8. Konfiguracja przez panel WWW
we własnej sieci Wi-Fi, po polsku i angielsku.

🎬 Film: [ESP-01 + 6× matryca WS2812B 8×8 | 384 diody LED, wyświetlacz 48×8](https://youtu.be/6jUlQl4avSY) (kanał DiyESP)

![Czcionka 5×8 w stylu HD44780](images/font8-preview.svg)

## Możliwości

- 1–6 paneli: rząd, kolumna, siatka 2 lub 3 kolumny; obrót 0/90/180/270°
- Tryby: test kolejności diod, tęcza, pulsujące serce, napis, skan Knight Rider,
  demo, ikony YouTube / kurs w górę / kurs w dół, pokaz ikon
- 3 teksty napisu do 48 znaków, z polskimi znakami **ĄĆĘŁŃÓŚŹŻ** i małymi literami a–z, ąćęłńóśźż (czcionka 8; mała 3×5 pokazuje małe jako wielkie)
- Czcionka mała 3×5 albo duża 5×8 w stylu HD44780 (cała wysokość matrycy)
- Płynne przewijanie podpikselowe z regulacją siły 0–100%
- Kolor napisu: tęczowy albo jeden z 8 kolorów
- Jeden aktywny tekst albo wszystkie trzy po kolei
- Panel WWW po polsku i angielsku, hasło Wi-Fi ustawiane z panelu
- Jasność po uruchomieniu zawsze 10/255; automatyczny limit wyjścia 160/liczba paneli
- Ustawienia zapisywane w EEPROM
- Aktualizacja firmware przez OTA (strona `/update` z dużymi klawiszami)

![Polskie znaki](images/polish-preview.svg)

## Podłączenie

| Matryca | Podłączenie |
|---|---|
| IN | GPIO3 (RX) ESP-01, przez rezystor 330–470 Ω |
| +5 V | zasilacz 5 V (nie z pinu 3,3 V ESP-01) |
| GND | GND zasilacza i GND ESP-01 (wspólna masa) |

- ESP-01: VCC i EN na 3,3 V.
- Kilka paneli: dane szeregowo **OUT poprzedniego → IN następnego**, ale zasilanie
  +5 V/GND **równolegle do każdego panelu** prosto z zasilacza.
- Przy wgrywaniu programu odłącz IN matrycy od RX.
- Opcjonalny przycisk GPIO0 → GND: krótkie naciśnięcie zmienia tryb (w trybie Napis
  zmienia tekst), długie (>0,8 s) zmienia tryb, przytrzymanie 5 s kasuje hasło Wi-Fi.
  Nie trzymaj przycisku przy włączaniu zasilania.
- **Prąd:** 64 diody na pełnej białej to ok. 3,8 A przy 5 V na panel. Dlatego jasność
  startowa jest niska, a firmware ogranicza wyjście zależnie od liczby paneli.
  Kondensator 1000 µF na zasilaniu matrycy mile widziany.

## Użycie

1. Wgraj firmware `ESP01-WS2812B64-v0.3.0-1MB.bin` web flasherem pod adres **0x0**
   (albo skompiluj `esp01-ws2812b64.ino` w Arduino: Generic ESP8266 Module,
   Flash 1 MB, DOUT, 26 MHz, biblioteka NeoPixelBus 2.7.5).
2. Połącz się z siecią Wi-Fi **FlyLokietek-Matrix64** (domyślnie otwarta).
3. Otwórz panel: **http://192.168.4.1** — zmiany działają od razu jako podgląd,
   klawisz **Zapisz** utrwala je w EEPROM.
4. Hasło Wi-Fi ustawisz w panelu (min. 8 znaków); działa po restarcie modułu.
5. Kolejne wersje firmware wgrasz zdalnie: panel → **Aktualizacja firmware (OTA)**
   albo http://192.168.4.1/update — wybierz plik `.bin`, naciśnij **Wgraj firmware**
   i nie odłączaj zasilania; moduł sam się zrestartuje, ustawienia zostają.

Dane do matrycy wysyła sprzętowe DMA (I2S na GPIO3) — programowy bit-banging przy
włączonym Wi-Fi dawał szarpany ruch i zakłócenia.

Ukryte endpointy wyzwalania z zewnątrz (działają od razu, bez zapisu EEPROM):
`/mode?m=0..9`, `/icon?i=0..2`, `/trend?dir=up|down`, `/text?slot=1..3`.

## Licencja

MIT — patrz [LICENSE](LICENSE).

---

# ESP-01 + WS2812B-64 matrix (English)

Code created with the help of AI (Muse); hardware testing and design decisions: FlyLokietek.

One ESP-01 (ESP8266) module drives 1–6 WS2812B-64 LED panels (8×8, 64 RGB LEDs)
chained in series — up to 384 LEDs, e.g. a 48×8 display. Configured through a web
panel on its own Wi-Fi network, in Polish and English.

🎬 Video: [ESP-01 + 6× WS2812B 8×8 matrix | 384 LEDs, 48×8 display](https://youtu.be/6jUlQl4avSY) (DiyESP channel)

## Features

- 1–6 panels: row, column, 2- or 3-column grid; rotation 0/90/180/270°
- Modes: LED order test, rainbow, pulsing heart, scrolling text, Knight Rider scan,
  demo, YouTube / price up / price down icons, icon show
- 3 text slots up to 48 characters, with Polish characters **ĄĆĘŁŃÓŚŹŻ** and lowercase a–z, ąćęłńóśźż (font 8; small 3×5 shows lowercase as uppercase)
- Small 3×5 font or large 5×8 HD44780-style font (full matrix height)
- Subpixel-smooth scrolling with adjustable strength 0–100%
- Text color: rainbow or one of 8 colors
- One active text or all three in turn
- Web panel in Polish and English, Wi-Fi password set from the panel
- Brightness always 10/255 at startup; automatic output limit 160/panel count
- Settings stored in EEPROM
- OTA firmware update (`/update` page with big buttons)

## Wiring

| Matrix | Connection |
|---|---|
| IN | ESP-01 GPIO3 (RX), through a 330–470 Ω resistor |
| +5 V | 5 V power supply (not from the ESP-01 3.3 V pin) |
| GND | Power supply GND and ESP-01 GND (common ground) |

- ESP-01: VCC and EN to 3.3 V.
- Multiple panels: data in series **OUT → IN**, but +5 V/GND **in parallel to every
  panel** straight from the power supply.
- Disconnect matrix IN from RX while flashing.
- Optional GPIO0 button to GND: short press changes mode (in Text mode: next text),
  long press (>0.8 s) changes mode, holding 5 s clears the Wi-Fi password.
  Do not hold it while powering on.
- **Current:** 64 LEDs at full white draw about 3.8 A at 5 V per panel, hence the low
  startup brightness and the per-panel-count output limit. A 1000 µF capacitor on the
  matrix supply is welcome.

## Usage

1. Flash `ESP01-WS2812B64-v0.3.0-1MB.bin` with a web flasher at address **0x0**
   (or build `esp01-ws2812b64.ino` in Arduino: Generic ESP8266 Module, 1 MB flash,
   DOUT, 26 MHz, NeoPixelBus 2.7.5 library).
2. Join the **FlyLokietek-Matrix64** Wi-Fi network (open by default).
3. Open the panel at **http://192.168.4.1** — changes preview immediately,
   **Save** stores them in EEPROM.
4. Set a Wi-Fi password in the panel (min 8 characters); it applies after a restart.
5. Later firmware versions update over the air: panel → **Firmware update (OTA)**
   or http://192.168.4.1/update — choose a `.bin` file, tap **Upload firmware**
   and do not disconnect power; the module restarts by itself, settings are kept.

Matrix data uses hardware DMA (I2S on GPIO3) — software bit-banging with Wi-Fi on
caused jerky motion and glitches.

Hidden external trigger endpoints (immediate, no EEPROM write):
`/mode?m=0..9`, `/icon?i=0..2`, `/trend?dir=up|down`, `/text?slot=1..3`.

## License

MIT — see [LICENSE](LICENSE).
