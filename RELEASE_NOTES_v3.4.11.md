# FraBrowser 3.4.11

## Correzione: bottoni Setup custom sempre visibili

Anche nella 3.4.10 i bottoni nativi del Setup restavano invisibili:
con tema scuro, `WM_CTLCOLORBTN` e brush dello sfondo li
mimetizzavano nel fondo della finestra.

Ora Avanti/Installa/Fine, Indietro, Annulla, Sfoglia e le checkbox
sono disegnati direttamente dal parent: pulsante principale
arancione, secondari grigi, testo bianco, hover/pressed/focus
visibili. Hit-test mouse completo e tastiera Tab/Invio/Spazio/Esc.
Nessun controllo `BUTTON` nativo nel wizard.

Funzioni, dati, cookie e collegamenti invariati.

## Download

`FraBrowser-Setup.exe` (4.294.144 byte) oppure portable
`FraBrowser-Windows.zip` (2.764.247 byte).

SHA-256 Setup: `1242515d0535cea26f976bef089f5de5900a1ebbf5010d3d9b08bda7ad21d1bc`
SHA-256 zip: `f7ba754ee50e07217c618c83afee86d88e09525cac4c8ec5d0d874304292fb6e`

Eseguibile non firmato: Windows SmartScreen può avvisare
(**Ulteriori informazioni → Esegui comunque**).
