# FraBrowser v3.0.1

## Correzioni: niente lampeggio, massimizza funzionante, avvio rapido

La 3.0.0 con UI nativa lampeggiava di continuo, massimizzare la finestra dalla titlebar integrata era inaffidabile e l'avvio era lento. Cause trovate nel codice e corrette:

- **Lampeggio**: la finestra principale ridisegnava tutta la client area (contenuto incluso) a ogni tick di animazione, hover e mouse-move, sopra overlay, controlli e pagina WebView, che poi ridisegnavano a loro volta. Ora `WS_CLIPCHILDREN`, niente `CS_HREDRAW/CS_VREDRAW`, `WM_ERASEBKGND` senza erase, invalidazioni mirate (solo chrome, solo contenuto, solo rect hover vecchio/nuovo), doppio buffer persistente con BitBlt del solo rect sporco, sfondo Nuova scheda (gradiente+punti) in cache bitmap, controlli e regione overlay riposizionati solo se cambiano davvero, spinner di caricamento a 15fps invece di paint chrome a 60fps per tutto il caricamento.
- **Massimizza/ripristina/drag/resize**: pulsanti minimizza/massimizza/chiudi nella titlebar integrata gestiti esplicitamente, doppio click sulla titlebar massimizza/ripristina, finestra massimizzata sull'area di lavoro del monitor (taskbar libera, snap layout Windows 11 sul pulsante massimizza mantenuto).
- **Avvio**: finestra visibile prima dei lavori pesanti; liste Shields cache (~100k domini) caricate su thread separato dopo l'avvio (fino ad allora valgono i domini incorporati, poi le liste complete subentrano da sole); GDI+ caricato solo alla prima favicon; prima scheda a larghezza piena senza animazione di ingresso; tempi di avvio registrati nel log diagnostico (`Perf: ...`).
- **Nuova scheda**: data/ora non più coperta dalla barra di ricerca.
- **Schermo intero video YouTube**: funziona anche partendo da finestra massimizzata (prima Windows clampava la finestra all'area di lavoro), Esc esce e ripristina posizione, dimensioni e stato massimizzato.

Tutte le funzioni della 3.0.0 restano: schede con animazioni nella titlebar stile Chrome, barra indirizzi/ricerca, cronologia, preferiti, Nuova scheda con saluto/scorciatoie/personalizza, Impostazioni complete, updater GitHub da Impostazioni, Shields EasyList/EasyPrivacy con pannello/whitelist/modalità/fingerprint/HTTPS/cookie e annunci YouTube pre/mid-roll, download, zoom, scorciatoie Ctrl+T/W/L/R/D e frecce libere per la pagina/player.

## Download

`FraBrowser-Windows.zip`: estrai e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `273944d4464889045ec8108388ab41ed4a8c6aec7489c9631a60d2470200612e` (2.380.260 byte)
