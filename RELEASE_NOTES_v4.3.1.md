# FraBrowser 4.3.1 — Spaziatura Material + menu immediati

Valerio conferma che la 4.3.0 è vera Material Expressive, ma tutto appiccicato e il menu si apre dopo 2-3 secondi. La 4.3.1 corregge entrambe le cose.

## Spaziatura

- Sidebar 292/88, padding laterale maggiore, sezioni header/nav/address/New Tab/schede/bottom con gap coerenti.
- Schede 58px con 12px di gap, preferiti 44px, FAB Nuova scheda 62px, utility/estensioni con hit area e gap maggiori.
- Nuova scheda: ricerca più larga/alta, scorciatoie con gap reali tra tile, widget più separati.
- Menu 640px, pannelli 420px, righe menu/pannelli/Impostazioni più alte e inset laterali maggiori; densità comfortable con respiro reale.

## Menu/pannelli immediati

- Niente `UpdateWindow` sincrono all'apertura menu/pannello.
- Primo frame già visibile, animazioni menu 140ms e pannelli 180ms, spring mantenuto.
- Niente `LayoutControls` a ogni tick per menu/toast/tabmenu.
- Durante animazione paint rapido: niente arco tonale interno, ombra morbida o velo alpha pesante su tutta la superficie.
- Mouse-up invalida solo il controllo premuto, non main+overlay interi.
- Log `Perf: apertura menu/pannello ... ms` per misurare click→apertura completa sul Windows vero.

## Invariato

Forme/colori Material Expressive, X ovunque, guardie avvio 4.2.1/4.2.2, funzioni, dati, cookie, login, profili, estensioni, Shields, updater, Setup, icona, default opaco, vero Liquid Glass solo opt-in.

**Candidata**: prova sul Windows vero: menu si apre subito? Spaziatura non più appiccicata? Se menu ancora lento, mandare log con righe Perf apertura.

## Download
- `FraBrowser-Setup.exe` — installer consigliato.
- `FraBrowser-Windows.zip` — portable.

SmartScreen può avvisare (exe non firmato): Ulteriori informazioni → Esegui comunque.
