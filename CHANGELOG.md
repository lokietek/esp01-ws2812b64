# Changelog

## v0.4.0 — 2026-12-30
- Nowy tryb: efekt ognia na całej powierzchni zestawu paneli (też w Demo)
- Płomienie głównie czerwone, z pomarańczem tylko przy podstawie

## v0.3.0 — 2026-12-30
- Małe litery a–z i polskie ąćęłńóśźż w czcionce 8 (z wydłużeniami i ogonkami)
- Tekst z panelu zachowuje wielkość liter; mała czcionka 3×5 pokazuje małe jako wielkie

## v0.2.0 — 2026-12-30
- Aktualizacja firmware przez OTA: strona `/update` z dużymi klawiszami pod telefon
  (styl strony OTA kostki pogodowej), klawisz powrotu do panelu, link w panelu PL/EN
- Mechanizm wgrywania biblioteczny (ESP8266HTTPUpdateServer)

## v0.1.0 — 2026-12-30
Pierwsze publiczne wydanie. Przetestowane na sprzęcie z 1, 2 i 6 panelami.

- 1–6 paneli WS2812B-64 (8×8) w szeregu: rząd, kolumna, siatka 2 lub 3 kolumny
- Sprzętowe DMA (I2S na GPIO3) — stabilna transmisja przy włączonym Wi-Fi
- Tryby: test kolejności diod, tęcza, pulsujące serce, napis, skan Knight Rider,
  demo, ikony YouTube / kurs w górę / kurs w dół, pokaz ikon
- 3 teksty napisu do 48 znaków, polskie znaki ĄĆĘŁŃÓŚŹŻ
- Czcionka mała 3×5 albo duża 5×8 w stylu HD44780 (cała wysokość matrycy)
- Płynne przewijanie podpikselowe z regulacją siły 0–100%
- Kolor napisu: tęczowy albo jeden z 8 kolorów
- Pokazywanie jednego tekstu albo wszystkich trzech po kolei
- Panel WWW (AP FlyLokietek-Matrix64, 192.168.4.1) po polsku i angielsku
- Hasło Wi-Fi ustawiane z panelu; kasowanie przytrzymaniem przycisku 5 s
- Jasność po uruchomieniu zawsze 10/255; automatyczny limit 160/liczba paneli
- Przycisk GPIO0: krótko = tryb (w Napisie: następny tekst), długo = tryb
- Ukryte endpointy wyzwalania: /mode, /icon, /trend, /text (na przyszłego pilota)
- Ustawienia zapisywane w EEPROM
