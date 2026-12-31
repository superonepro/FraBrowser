## Novità v3.5.14

### ID profilo estensioni mappato davvero

Log decisivo 3.5.13: profilo WebView2 contiene `mhianjeflangjicmklkhoopocebnkdgb`, metadata Free Game Claimer `mndghaafpgiinfecbbbcppppiblmjepk`, popup `popup.html`, attiva/desiderata. Causa: `AddBrowserExtension` unpacked senza manifest `key` assegna ID Chromium da percorso cartella, diverso da ID Web Store.

- Calcolo ID-da-percorso: SHA256 percorso assoluto UTF-16LE, primi 16 byte mappati a-p. Verificato sul percorso reale: `...\\Extensions\\mndg...\\4.4.2` → `mhianjeflangjicmklkhoopocebnkdgb`.
- Match metadata→profilo per ID Web Store, `profileId` salvato, ID-da-percorso, fallback nome esatto univoco.
- `profileId` persistente in `installed.json`; popup/opzioni `chrome-extension://profileId/popup.html`; toggle su oggetto WebView2 reale; UI/pin/ricerca restano su ID Web Store stabile.
- Auto-riparazione ri-Add solo se davvero assente dal profilo; metadata repair ricarica prima di salvare; niente fallback profilo principale per profili nominati.

Cookie/login, profili, Shields, RAM e velocità invariati. Nessun test Windows reale dal lato build.

Prova: aggiorna a 3.5.14, apri Estensioni: Free Game Claimer nel profilo/attiva, click toolbar → popup; disattiva/riattiva e riavvia. Log righe `match metadata`, `profilo id=mhian...`, `manifest popup=popup.html`.

## Download

- `FraBrowser-Setup.exe` — installer consigliato
- `FraBrowser-Windows.zip` — portable

Exe non firmato: SmartScreen → **Ulteriori informazioni → Esegui comunque**.
