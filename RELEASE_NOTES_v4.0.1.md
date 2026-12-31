# FraBrowser 4.0.1 — Liquid Glass chiaro

Corregge il feedback reale sulla 4.0.0: testo messo male, poco
Liquid Glass e barra nera nella sidebar. Riferimento visivo
approvato: shell azzurro chiarissimo, sidebar sottile, card
bianche flottanti molto arrotondate, testo minimale allineato.
Nessun pannello ChatGPT/AI aggiunto.

## Tema chiaro (migrazione esplicita)
- Tema chiaro Liquid Glass applicato **una volta per profilo**
  (`liquidGlass401`), senza toccare dati/cookie/profili.
- Tema personalizzato esistente rispettato.
- Dopo la migrazione, la scelta in Impostazioni → Aspetto
  (chiaro/scuro/sistema) resta sempre dell'utente.

## Barra nera sparita (causa vera)
Il campo indirizzi EDIT aveva sfondo `#202124` mentre la pillola
glass sopra la sidebar appariva circa `#35363a`: rettangolo nero
con testo/placeholder invisibile. Ora lo sfondo EDIT è identico
alla banda centrale della pillola (`LiquidEditColor`), il focus
cambia solo il bordo e il placeholder è disegnato e leggibile.
Stesso trattamento per ricerca Nuova scheda e campi input.

## Testo allineato ovunque
Causa: Poppins ha metriche enormi (ascent/descent Windows
1.135/0.627 em, box riga GDI ~1.5–1.76 em); `DT_VCENTER`
centrava il box riga, non il corpo visibile dei glifi, e in
rect bassi il testo si spostava/tagliava. Ora centratura ottica
con metriche reali in sidebar, caption, schede, Nuova scheda,
Impostazioni, menu/pannelli/find/toast/modali; EDIT centrati
con altezza riga da metriche reali.

## Liquid Glass ovunque
Aurora azzurra/violetta/ciano/rosa/menta morbida dietro
superfici traslucide, highlight speculare superiore, bordo
luminoso sottile, rifrazione simulata con highlight offset,
ombre morbide, raggi ampi: sidebar (232/64 px), pulsanti,
indirizzi, schede attive/hover, card contenuto (raggio 20),
menu/pannelli/find/toast/modali, Nuova scheda, Impostazioni,
tooltip, schermata blocco. Split come due card glass separate.

## Nuova scheda stile riferimento
Ora grande, saluto/data, ricerca pillola bianca con pillola
motore, scorciatoie card bianche, widget reali: calendario del
mese corrente (oggi evidenziato) e timer focus 25 minuti con
Start/Pausa/Reset e toast a fine timer.

## Onestà sul vetro
DWM acrylic richiesto (attributo 38), ma il paint GDI è opaco:
il Liquid Glass è **simulato a strati traslucidi** sopra
l'aurora, non trasparenza vera sul desktop.

Funzioni/dati/cookie/profili/estensioni/Shields/updater/Setup
invariati, incluso il mapping ID profilo estensioni 3.5.14.

## Download
- `FraBrowser-Setup.exe` — installer per-utente consigliato.
- `FraBrowser-Windows.zip` — portable.

SmartScreen può avvisare (exe non firmato): Ulteriori
informazioni → Esegui comunque.
