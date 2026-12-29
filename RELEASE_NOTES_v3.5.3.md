# FraBrowser 3.5.3

## Novità

- **Browser predefinito**: FraBrowser si registra in Windows (solo
  per-utente HKCU, niente admin) come candidato per **http, https e
  file .html/.htm** — ProgId `FraBrowserHTML`, Capabilities
  (FileAssociations/URLAssociations/MIMEAssociations),
  `RegisteredApplications`, `StartMenuInternet`, OpenWithProgids e
  App Paths. Setup registra in installazione e rimuove tutto in
  disinstallazione; anche la portable aggiorna la registrazione a
  ogni avvio col percorso exe corrente.
- **Impostazioni → Informazioni e aggiornamenti → Browser
  predefinito**: stato rilevato da UserChoice Windows (predefinito /
  parziale / non predefinito, aggiornato da solo al ritorno) e
  pulsante **Imposta predefinito** che apre la pagina Windows di
  FraBrowser (`ms-settings:defaultapps?registeredAppUser=FraBrowser`).
  Onesto: Windows non lascia a nessuna app impostarsi da sola senza
  la conferma dell'utente in quella pagina — niente trucchi
  sull'hash UserChoice.
- **Link e file esterni si aprono davvero**: URL http/https e file
  .html/.htm passati da Windows si aprono in una nuova scheda, anche
  se FraBrowser è già aperto (seconda istanza inoltra alla finestra
  esistente via WM_COPYDATA). Prima l'argomento veniva ignorato.

Funzioni, profili, cookie/login, estensioni, Shields, Setup con
cartella automatica e updater invariati.

## Download

- `FraBrowser-Setup.exe` (4.675.584 byte): wizard con cartella
  automatica, collegamenti Start/Desktop, registrazione browser
  predefinito, disinstallazione.
  SHA-256: `12c527683c438ee7799f1d4da67346186550d17435d70796ef7444485d3f6757`
- `FraBrowser-Windows.zip` (2.924.714 byte): portable.
  SHA-256: `f2d8caa5f04229b346db698ad5b39e6c021f4320610ea417823d6cd2879952a0`

Exe non firmato: SmartScreen può avvisare
(**Ulteriori informazioni → Esegui comunque**).
