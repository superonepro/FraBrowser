# FraBrowser 3.4.9

## Setup nitido. bottoni sempre visibili

Corregge il Setup 3.4.8 visto da Valerio: mancava un modo per
proseguire (bottoni fuori/clippati) e la qualità era bassissima.

- **DPI-aware PerMonitorV2** (manifest incorporato + attivazione a
  runtime): niente più finestra sfocata da bitmap-stretch Windows a
  scalatura >100%. Font Segoe UI. controlli e icona alta risoluzione
  (fino a 256 px nel .ico) vengono ridisegnati al DPI reale. anche
  spostando la finestra su un monitor con scalatura diversa
  (`WM_DPICHANGED`).
- **Layout responsive ancorato alla finestra**: Avanti/Installa/Fine.
  Indietro e Annulla stanno sempre nel footer visibile in basso. a
  qualsiasi DPI e dimensione. Finestra ridimensionabile con
  dimensione minima; campo percorso. Sfoglia. opzioni e barra di
  avanzamento si riadattano alla larghezza.
- Testo di benvenuto non più tagliato (area più alta. larghezza
  reale della finestra).
- Funzioni. installazione per-utente. collegamenti Start/Desktop
  senza .exe. disinstallazione. dati/cookie/impostazioni: invariati.

## Download

- `FraBrowser-Setup.exe` (4.290.048 byte): consigliato.
- `FraBrowser-Windows.zip` (2.764.085 byte): portable. estrai e apri
  `FraBrowser.exe`. oppure aggiorna da
  **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 Setup: `ef4af906ff7aa0432cfea9a6f29e3cb135495a6f8b5eb41994c36fb7790fe39c`
SHA-256 zip: `3ec78ca1c20836ee27479114b96f4a14a3d4bd3bee099d8146a3a41b3632f022`

Eseguibili non firmati: Windows SmartScreen può avvisare
(**Ulteriori informazioni → Esegui comunque**).
