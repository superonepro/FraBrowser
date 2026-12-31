# FraBrowser 4.1.1 — emergenza finestra grigia corretta

La 4.1.0 su Windows reale restava grigia/vuota: log con Probe e
Attach DirectComposition OK, paint/click/updater vivi, ma UI
invisibile sopra acrylic grigio.

## Causa e correzione

- Architettura 4.1.0: shell DirectComposition non-topmost più
  target su overlay child; i figli HWND a tutto client
  clippavano/coprivano la visual tree. Il fallback BitBlt su
  finestra `WS_EX_NOREDIRECTIONBITMAP` è invisibile per
  costruzione: mai più usato come recovery.
- **Default 4.1.1: shell opaca funzionante** (Liquid Glass chiaro
  simulato), mai finestra vuota.
- Vero glass solo opt-in esplicito `--true-glass` o
  `FRABROWSER_TRUE_GLASS=1`, finché un frame reale non è
  verificato: un solo target topmost sulla finestra principale,
  visual shell+overlay, fori alpha per pagina WebView2 ed
  EDIT/combo nativi, `GdiFlush` prima di leggere i bit DIB,
  statistiche alpha/frame nel log.
- Watchdog a 1,8 s: frame assente, present fallita, alpha bassa o
  sidebar grigia uniforme (cattura locale mai salvata) =
  relaunch automatico opaco `--no-true-glass`, dati/cookie/
  profili preservati. Attach fallito: relaunch prima di mostrare
  la finestra.

Ghost placeholder corretto in 4.1.0 resta. Funzioni/dati/cookie/
profili/estensioni/Shields/updater/Setup invariati.

## Download

- `FraBrowser-Setup.exe` — installer per-utente consigliato.
- `FraBrowser-Windows.zip` — portable.

SmartScreen può avvisare (exe non firmato): Ulteriori
informazioni → Esegui comunque.
