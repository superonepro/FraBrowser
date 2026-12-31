# FraBrowser 4.1.5 — niente blocco azzurro, X ovunque

Feedback reale sulla 4.1.4: nella barra indirizzi sidebar si vedeva “Sear” e poi un grande rettangolo azzurro che copriva placeholder/testo. Valerio ha anche chiesto una X di chiusura a ogni elemento.

## Rettangolo azzurro corretto

- Causa: selezione EDIT residua. Ctrl+L selezionava l’URL; passando a Nuova scheda il testo veniva svuotato ma il range di selezione restava, e Windows lo dipingeva come blocco azzurro sopra il placeholder disegnato da FraBrowser.
- Ora testo vuoto = selezione sempre collassata a caret 0: svuotamento programmato, focus/Ctrl+L, click, digitazione/cancellazione e paint del placeholder.
- Placeholder intero leggibile, testo digitato visibile.
- Ctrl+L con URL reale continua a selezionare tutto intenzionalmente, con evidenziazione normale.

## X di chiusura ovunque

- X Liquid Glass visibile, hit area 36 px, hover coerente.
- Presente e funzionante su menu principale, pannelli Shields/sito/cronologia/preferiti/download/estensioni/profili, modali, find, toast, menu scheda e Personalizza.
- Chiusura con le animazioni esistenti; Esc e click fuori restano attivi.
- Header/menu riorganizzati senza sovrapposizioni con pulsanti e titoli esistenti.

Animazioni, performance, icona Task Manager, default opaco visibile, vero Liquid Glass opt-in con watchdog, funzioni/dati/cookie/profili/estensioni/Shields/updater/Setup invariati.

## Download
- `FraBrowser-Setup.exe` — installer consigliato.
- `FraBrowser-Windows.zip` — portable.

SmartScreen può avvisare (exe non firmato): Ulteriori informazioni → Esegui comunque.
