# FraBrowser 4.2.1 — Emergenza avvio + Material 3 Expressive

La 4.2.0 non si apriva sul Windows di Valerio: processo in background, poi crash. Il log reale è decisivo: finestra principale creata (shell opaca), poi `CRASH non gestito: codice=0xC00000FD` (stack overflow) prima di "controlli creati". L'indirizzo del crash, simbolizzato sul binario pubblicato, cade in `LayoutControls` (calcolo firma): rientro sincrono del layout via messaggi Win32 durante la creazione controlli, con la sola signature guard aggirabile da firme alternate.

## Correzioni avvio

- Guardie anti-ricorsione con profondità su `LayoutControls` e `NativeLayoutOverlay` (logica pura `native/layout_guard_logic.h` con test): il rientro sincrono non esegue, segna pending e l'esterno ripete al massimo 4 volte; oltre, layout differito in coda messaggi (`WM_APP_LAYOUT`).
- `WM_SIZE` rientrato durante un layout: niente layout sincrono ricorsivo, differito in coda.
- Stato overlay (geometria/visibilità/rettangoli) registrato prima delle chiamate sincrone `SetWindowPos`/`ShowWindow`/`SetWindowRgn`.
- Guardie di profondità paint su finestra principale, overlay ed EDIT placeholder; nessuna mutazione selezione o repaint ricorsivo dentro `WM_PAINT`.
- Log fase controlli dettagliato (palette, overlay/tooltip, EDIT/COMBOBOX, combo, DWM, prima/dopo layout) e stack trace come RVA nel crash filter: se non parte, il log indica il punto esatto.
- Processo residuo: mutex abbandonato dopo crash loggato e acquisito; finestra esistente ma mai visibile dopo 5 s segnalata come processo appeso (con PID) invece di ripristinata alla cieca. Dopo il crash il mutex si libera: nessun residuo che blocchi il riavvio, a parte l'eventuale finestra di segnalazione errori di Windows.

## Invariato

Material 3 Expressive UI, X ovunque, placeholder unico senza blocco azzurro, funzioni, dati, cookie, login, profili, estensioni, Shields, updater, Setup, icona Task Manager, default opaco, vero Liquid Glass solo opt-in con watchdog.

**Candidata**: avvio da verificare sul Windows vero di Valerio. Prima prova: si apre? Se no, mandare tutto `%LOCALAPPDATA%\FraBrowser\log.txt`. Poi: Material UI, X, placeholder/testo, animazioni, velocità, cookie/login/profili, estensioni Free Game Claimer (popup/toggle/riavvio).

## Download
- `FraBrowser-Setup.exe` — installer consigliato.
- `FraBrowser-Windows.zip` — portable.

SmartScreen può avvisare (exe non firmato): Ulteriori informazioni → Esegui comunque.
