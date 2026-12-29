# FraBrowser 3.5.4

## Novità

- **Updater senza GitHub API**: corretto `Update check failed: HTTP 403
  (GitHub API limit or access denied)`. Il controllo non usa più
  `api.github.com` (limite anonimo): legge il redirect di
  `releases/latest` verso `releases/tag/vX.Y.Z` (solo header
  Location, HEAD poi GET).
- **Download diretto asset**: `releases/download/<tag>/FraBrowser-Windows.zip`
  per l'aggiornamento in-place con conferma, backup dati e profilo
  WebView2/cookie preservati come prima.
- **Fallback**: se il redirect non si legge, pagina HTML delle
  release; se lo zip manca nella release, scarica e avvia
  `FraBrowser-Setup.exe` (wizard, dati/cookie intatti).
- **Messaggi chiari**: in caso di errore indica causa e link
  `github.com/superonepro/FraBrowser/releases` invece del solo codice.

Funzioni, profili, cookie/login, estensioni, Shields, browser
predefinito e Setup con cartella automatica invariati.

## Download

- `FraBrowser-Setup.exe` (4.680.704 byte): wizard con cartella
  automatica, collegamenti Start/Desktop, registrazione browser
  predefinito, disinstallazione.
  SHA-256: `5d5d0e342b4ce6028a89300ff7bf553935fa3059f39a26aedc70eb2a8ab31e69`
- `FraBrowser-Windows.zip` (2.926.872 byte): portable.
  SHA-256: `0979e6dc948e7de3eaf3ad52f5717016b892ba9fbb20f95a5abb3f5cb37273c5`

Exe non firmato: SmartScreen può avvisare
(**Ulteriori informazioni → Esegui comunque**).
