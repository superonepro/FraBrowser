# FraBrowser 4.2.2 — Emergenza avvio + Material 3 Expressive

La 4.2.1 non si apriva sul Windows di Valerio. Log reale decisivo: finestra, palette, overlay/tooltip, EDIT e COMBOBOX creati (27 controlli), poi stack overflow `0xC00000FD` prima di "voci combo aggiornate". Stack simbolizzato sull'exe pubblicato esatto: frame 0 = crash handler, unico frame app = `EditSubclassProc` subito dopo la chiamata a `DefSubclassProc` (RVA `0x113200`, coda con controllo messaggi WM_SETFOCUS/WM_KEYDOWN/WM_CHAR/mouse ed EM_GETSEL). Il controllo nativo rimanda un messaggio sincrono allo stesso EDIT e la subclass rientra in loop fino a esaurire lo stack.

## Correzioni avvio

- Guardia anti-rientro per (controllo, messaggio) su EDIT e COMBOBOX: oltre profondità 2 la subclass viene bypassata e viene chiamata la proc originale della classe (`CallOriginalClassProc`), niente `DefSubclassProc`, niente ciclo. Il primo rientro viene loggato con messaggio e id controllo.
- `RefreshComboItems`/`SyncCombos` non girano più sincroni dentro `NativeCreateControls` (la finestra del crash 4.2.1): differiti in coda messaggi (`WM_APP_REFRESH_CONTROLS`), eseguiti dopo `ShowWindow` a finestra viva. Fino ad allora combo/cue sono quelli di creazione, identici in italiano.
- Log sottofasi refresh (inizio, combo ricaricati, cue aggiornati, fine, differito inizio/fine) e stack trace crash completo a 24 frame.

## Invariato

Material 3 Expressive UI, X ovunque, placeholder unico senza blocco azzurro, guardie layout 4.2.1, funzioni, dati, cookie, login, profili, estensioni, Shields, updater, Setup, icona Task Manager, default opaco, vero Liquid Glass solo opt-in con watchdog.

**Candidata**: avvio da verificare sul Windows vero di Valerio. Prima prova: si apre? Se no, mandare tutto `%LOCALAPPDATA%\FraBrowser\log.txt`. Poi: Material UI, X, placeholder/testo, animazioni, velocità, cookie/login/profili, estensioni Free Game Claimer (popup/toggle/riavvio).

## Download
- `FraBrowser-Setup.exe` — installer consigliato.
- `FraBrowser-Windows.zip` — portable.

SmartScreen può avvisare (exe non firmato): Ulteriori informazioni → Esegui comunque.
