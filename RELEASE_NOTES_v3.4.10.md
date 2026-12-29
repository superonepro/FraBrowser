# FraBrowser 3.4.10

## Correzione: bottoni Setup visibili davvero

Nella 3.4.9, anche a schermo intero, si vedeva il separatore del
footer ma Avanti/Annulla restavano assenti.

Causa: la finestra Setup non aveva `WS_CLIPCHILDREN`, quindi il
paint del genitore riempiva tutto il client e copriva i controlli
figli appena disegnati. In più un minimo fisso nel calcolo del
footer poteva spingerlo fuori a DPI alti.

Correzione:

- `WS_CLIPCHILDREN`: il paint del genitore non copre più bottoni,
  campi e checkbox.
- Footer ancorato sopra il separatore, senza minimo fisso:
  Avanti/Installa/Fine, Indietro e Annulla restano dentro la
  finestra a qualsiasi dimensione e DPI (verificato in simulazione
  1920×1080 massimizzato e altre dimensioni, DPI 96/120/144/192).
- Redraw forzato dei bottoni a ogni layout/cambio pagina.

Funzioni, dati, cookie e collegamenti invariati.

## Download

`FraBrowser-Setup.exe` (4.290.560 byte) oppure portable
`FraBrowser-Windows.zip` (2.764.204 byte). Aggiornamento anche da
**Impostazioni → Informazioni e aggiornamenti**.

SHA-256 Setup: `7f2ccaa5d98be436b47b8221ded5fd7bdb33e7dae66a1abf54efe38584a7a198`
SHA-256 zip: `7478db74f19a65765b54a9301bad6c90aa647779b167f65a080228f50e68872b`

Eseguibile non firmato: Windows SmartScreen può avvisare
(**Ulteriori informazioni → Esegui comunque**).
