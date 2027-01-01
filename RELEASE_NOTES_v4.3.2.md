# FraBrowser 4.3.2 — Angoli curvi + menu/compatta/ghost

Valerio ha segnalato con screenshot l'angolo della pagina/card non curvo: precisazione, angoli curvi in tutti e 4 gli angoli della pagina.

## Correzione

- Maschere overlay sempre sopra WebView2 nei ritagli fuori dal rounded-rect di ogni card: tutti e 4 gli angoli curvi, anche in split view (entrambe le card).
- Nei ritagli viene dipinto lo sfondo shell aurora con bordo curvo completo, coerente Material; niente bordi squadrati.
- Click sugli angoli passanti alla pagina (maschere solo visive).
- Regione arrotondata del container WebView2 aggiornata anche a bounds invariati se raggio/fullscreen cambiano; fullscreen resta senza regione/maschere.
- Barra caricamento Material spostata interamente sopra la card con track tonale: niente strisciolina blu sporgente sul bordo/angolo.

- Menu: EDIT nativi di sfondo nascosti sotto qualunque superficie overlay (coprivano Save page e rubavano click), hit-test allineato alla slide visibile, log click/no-hit; tutte le voci verificate id/handler.
- Sidebar compatta 84px: controlli centrati 48-56px, icone proporzionate, regione overlay/controlli sincronizzati a ogni frame slide (niente pagina sovrapposta, niente Search tagliato).
- Chiusura menu: dirty overlay sempre ripulito con aurora prima del contenuto, niente rettangolo fantasma/clipping Nuova scheda.
- Settings: combo ridisegnate Material tonali (squircle, testo, chevron, lista tonale) restando COMBOBOX veri; Preview con spazio sottotitolo e ricerca intera.

## Invariato

Material 3 Expressive, spaziatura, menu immediati, X ovunque, guardie avvio 4.2.1/4.2.2, funzioni, dati, cookie, login, profili, estensioni, Shields, updater, Setup, icona, default opaco, vero Liquid Glass solo opt-in con watchdog, performance dirty-rect/cache.

**Candidata**: prova sul Windows vero: tutti e 4 gli angoli curvi, voci menu cliccabili, compatta senza overlap/Search tagliato, niente ghost dopo chiusura, combo Settings Material, Preview intera? Anche split/fullscreen. Poi Material/spaziatura/menu immediati/X/cookie/login/profili/estensioni.

## Download
- `FraBrowser-Setup.exe` — installer consigliato.
- `FraBrowser-Windows.zip` — portable.

SmartScreen puo avvisare (exe non firmato): Ulteriori informazioni → Esegui comunque.
