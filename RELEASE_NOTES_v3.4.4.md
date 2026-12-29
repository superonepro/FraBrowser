# FraBrowser 3.4.4

## Correzione: testo delle barre centrato davvero

Nella 3.4.3 il testo della **barra indirizzi sopra** e della
**ricerca centrale Nuova scheda** era talmente in alto da non
vedersi.

Causa: la 3.4.3 centrava con `EM_SETRECTNP`. ma su Windows reale
il rettangolo di formattazione non centra verticalmente un EDIT
single-line.

Correzioni:

- **EDIT alto una riga. centrato nella pillola**: testo. caret e
  placeholder centrati verticalmente e visibili in omnibox e
  ricerca Nuova scheda (e negli altri campi).
- **Click su tutta la pillola** resta: gli hit genitore
  `focus-address` / `focus-ntsearch` coprono l'intera pillola e
  danno focus al campo. con retry anti-furto focus WebView2.
- Offset `EM_SETRECTNP` della 3.4.3 azzerato.
- Digitazione e Invio (cerca/naviga) invariati. `Ctrl+L` incluso.

## Invariato

Profili multipli. tema personalizzato. account locale. estensioni
Chrome Web Store con ricerca. Shields. lingua (inglese di default).
RAM bassa. velocita' UI. cookie/login dopo l'aggiornamento e updater
da GitHub con conferma: tutto come nella 3.4.3.

## Limiti onesti

- Eseguibile non firmato: Windows SmartScreen puo' avvisare
  (**Ulteriori informazioni → Esegui comunque**).
- Account solo locale. nessun server cloud/recupero via email;
  limiti estensioni invariati (niente auto-update. popup/badge
  possono non avere un punto di accesso. non tutte le API `chrome.*`).

## Download

`FraBrowser-Windows.zip` (2.718.401 byte): estrai e apri
`FraBrowser.exe`. oppure aggiorna da
**Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `d004a7e00489e0d98a341d7e051619c3af7787898839ca090e936c1208bbf243`
