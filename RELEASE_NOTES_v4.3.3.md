# FraBrowser 4.3.3 — Nuova scheda sopra la pagina

Valerio ha segnalato: cercando `frabrowser` dalla Nuova scheda, titolo e indirizzo diventano Google ma resta visibile la Nuova scheda sopra la pagina.

## Correzione

- Causa: card nativa Nuova scheda e card web hanno lo stesso rettangolo; la cache overlay confrontava solo i RECT, quindi il cambio NewTab→Web risultava invariato e la regione overlay piena restava sopra WebView2 invece di diventare soli ritagli angolari.
- Signature overlay ora include il tipo esplicito di ogni rettangolo (nativa, card web, pannello, menu, menu scheda, find, Personalizza, toast, modale) e il raggio card.
- Regione costruita dal tipo, mai dedotta dall'uguaglianza geometrica: copre anche split e modali/pannelli coincidenti con la card.
- Cambio tipo ricostruisce la regione e invalida le aree esposte.

## Invariato

Material 3 Expressive, angoli curvi, menu/compatta/ghost 4.3.2, funzioni, dati, cookie, login, profili, estensioni, Shields, updater, Setup, icona, default opaco, vero Liquid Glass solo opt-in.

**Pubblicata come Latest su richiesta esplicita di Valerio prima della prova Windows reale**: prova sul Windows vero cercando dalla Nuova scheda, poi split/menu/modale/angoli/cookie/estensioni.
