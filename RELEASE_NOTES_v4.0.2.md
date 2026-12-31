# FraBrowser 4.0.2 — testo centrato, hi-DPI nitido, Liquid Glass più arioso

Feedback reale sulla 4.0.1: testo troppo appiccicato sopra,
sensazione di incompletezza, richiesta di aumentare molto
risoluzione/DPI.

## Testo più basso e centrato davvero
- Baseline ottica abbassata (la 4.0.1 alzava ancora di 0.05em;
  ora +0.09em) in sidebar, schede, caption, Nuova scheda,
  Impostazioni, menu/pannelli/find/toast/modali.
- EDIT abbassati e banda input allineata esattamente alla striscia
  EDIT: niente testo alto nella pillola, niente barra nera.
- Font piccoli +1px, metriche Poppins reali, cache metriche
  invalidata al cambio DPI.

## Risoluzione / DPI
- Manifest PerMonitorV2 anche nell'exe principale (prima solo
  runtime; Setup lo aveva già), `gdiScaling=false`.
- Scala UI +8% sopra il DPI reale: geometria, font e icone
  vettoriali crescono insieme, hit e paint condividono la stessa
  scala, niente bitmap stretch.
- GDI+ alta qualità: smoothing, pixel offset, compositing e
  interpolazione HQ; favicon 18px bicubiche.
- Niente supersampling 2x totale, dichiarato: 4x pixel su aurora/
  gradienti, ClearType perso e rischio disallineamento cache su
  PC debole. Scelta sicura: scala generosa + AA HQ.

## Più completo e arioso
- Sidebar 248/72px, schede 44px, controlli 42–44px, card raggio
  24, etichetta Schede, ricerca Nuova scheda più grande,
  scorciatoie/widget più spaziati, stati glass coerenti.
- Tema chiaro Liquid Glass azzurro/bianco, nessun pannello
  ChatGPT/AI. Glass simulato a strati traslucidi sopra aurora,
  non trasparenza vera sul desktop (paint GDI opaco, DWM acrylic
  comunque richiesto).

Funzioni/dati/cookie/profili/estensioni/Shields/updater/Setup
invariati, incluso mapping ID profilo estensioni 3.5.14.

## Download
- `FraBrowser-Setup.exe` — installer per-utente consigliato.
- `FraBrowser-Windows.zip` — portable.

SmartScreen può avvisare (exe non firmato): Ulteriori
informazioni → Esegui comunque.
