## Novità v3.5.13

### Estensioni, popup e stato riparati + nuovo logo

Dal log reale: Free Game Claimer v4.4.2 installata (`AddBrowserExtension` ok, lista profilo 4 voci), ma l'interfaccia diceva “non nel profilo attivo”; toggle in loop “Preparazione profilo / premi di nuovo” e popup con lo stesso errore.

- **Stato profilo non più perso**: un refresh da Nuova scheda/pannello chiuso sovrascriveva lo stato verificato nel profilo con soli metadata (`inProfile=false`, nessun oggetto estensione). Ora lo stato verificato viene conservato e fuso coi metadata; callback lista stale/di altro profilo ignorate; ID normalizzati e log per-estensione (attiva/metadata/popup).
- **Toggle e popup senza loop**: da stato non verificato FraBrowser prepara il profilo, legge la lista vera e **riprova l'azione da solo**. Niente più “premi di nuovo”.
- **Popup dal manifest reale**: `manifest.json` riletto sempre, popup/opzioni/icona da `action` (MV3), `browser_action`/`page_action` (MV2), percorsi normalizzati (`/popup.html`, `./popup.html`, backslash); metadata vecchi riparati e salvati. Prima, con icona presente ma popup vuoto/stale, la rilettura veniva saltata e il click diceva “nessun popup”.
- **Stato desiderato persistente**: la scelta Attiva/Disattiva viene salvata (`desiredEnabled` in `installed.json`). Se WebView2 disattiva da solo un'estensione desiderata attiva, FraBrowser la riattiva una volta per sessione; la disattivazione esplicita viene rispettata.
- **Nuovo logo** FraBrowser in exe, Setup, collegamenti Start/Desktop e taskbar.

Cookie/login, profili, Shields, RAM e velocità invariati. Nessun test Windows reale dal lato build: la prova è sul tuo PC.

Prova: aggiorna a 3.5.13, apri Estensioni (Free Game Claimer deve risultare nel profilo), click icona toolbar → popup; disattiva/riattiva dal pannello e riavvia: stato e popup devono restare. Log: `%LOCALAPPDATA%\FraBrowser\log.txt` (righe `Estensioni: profilo/manifest/azione pendente`).

## Download

- `FraBrowser-Setup.exe` — installer consigliato (cartella automatica, niente admin, dati/cookie conservati)
- `FraBrowser-Windows.zip` — versione portable

Exe non firmato: se SmartScreen avvisa, **Ulteriori informazioni → Esegui comunque**.
