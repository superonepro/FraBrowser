# FraBrowser 4.1.0 — vero Liquid Glass, niente testo duplicato

Feedback reale sulla 4.0.2: placeholder ricerca duplicato/ghost e
richiesta di un vero Liquid Glass, con renderer rifatto.

## Testo duplicato corretto alla causa

`EM_SETCUEBANNER` con `wParam=FALSE` non rimuove il placeholder
nativo: significa “mostralo solo quando il campo non ha focus”.
FraBrowser disegnava anche il proprio placeholder, quindi i due
testi si sovrapponevano sfalsati. Ora address e ricerca Nuova
scheda hanno cue banner vuoto e un solo placeholder nostro,
centrato otticamente con la stessa baseline del testo EDIT.
`RefreshComboItems` non reimposta più il cue nativo su quei campi.

## Vero Liquid Glass (renderer alpha reale)

- Probe D3D11/DXGI/DirectComposition prima di creare la finestra.
- Se disponibile: finestra principale e overlay
  `WS_EX_NOREDIRECTIONBITMAP`, swapchain composition con alpha
  premultiplied, frame DWM esteso a tutta la client area e backdrop
  acrylic di sistema.
- Sidebar, caption e gap attorno alla card mostrano davvero il
  desktop dietro, sfocato dal DWM acrylic.
- Overlay DirectComposition sotto EDIT/combo e sopra la pagina:
  menu, pannelli, find, toast e modali sono traslucidi veri sopra
  il contenuto; fuori dai pannelli alpha 0.
- Alpha mask parallela al paint: superfici glass traslucide,
  testo/icone/bordi opachi, highlight speculare e bordo luminoso.
- Tema chiaro azzurro/bianco, testo centrato, hi-DPI, layout
  completo; nessun pannello ChatGPT/AI.

## Limiti onesti

- Blur del desktop: vero, da DWM acrylic (Windows 11 22H2+ per il
  backdrop di sistema; altrove resta trasparenza alpha reale).
- Pannelli sopra la pagina: traslucenza vera, ma senza blur della
  pagina sotto (niente backdrop sampling WinRT in questo renderer).
- Rifrazione: highlight/bordo speculare e riflesso offset, non uno
  shader che distorce il backdrop.
- EDIT e combo nativi restano opachi e si fondono col colore
  centrale della pillola glass; niente barra nera.
- Fallback: senza D3D11/DirectComposition la finestra nasce opaca
  classica, senza duplicati e senza finestra invisibile.

Funzioni/dati/cookie/profili/estensioni/Shields/updater/Setup
invariati, incluso mapping ID profilo estensioni 3.5.14.

## Download

- `FraBrowser-Setup.exe` — installer per-utente consigliato.
- `FraBrowser-Windows.zip` — portable.

SmartScreen può avvisare (exe non firmato): Ulteriori
informazioni → Esegui comunque.
