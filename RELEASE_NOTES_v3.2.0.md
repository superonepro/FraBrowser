# FraBrowser v3.2.0

## Estensioni dal Chrome Web Store

Ora le estensioni si installano anche dal **Chrome Web Store**, oltre che da cartella unpacked con `manifest.json`.

Come funziona:

- **Menu → Estensioni**: incolla il link di una pagina del Chrome Web Store (anche vecchio formato `chrome.google.com/webstore/detail/...`) o l'ID di 32 caratteri e premi **Installa** (o Invio nel campo).
- Su una pagina dettaglio del Web Store il pannello mostra anche **Installa da questa pagina** (pulsante nativo FraBrowser: nessuna iniezione nella pagina, nessun bridge esposto ai siti). Al primo arrivo su una pagina del Web Store un avviso indica dove si trova il pulsante.
- FraBrowser scarica il **CRX ufficiale da Google** (`clients2.google.com`, solo HTTPS, redirect seguiti a mano e ammessi solo su host Google: `*.google.com`, `*.googleusercontent.com`, `*.gvt1.com`), con limite di 100 MB.
- Prima di installare verifica: header CRX2/CRX3, ID dichiarato nel CRX e chiave nel manifest (devono coincidere con l'ID richiesto), `manifest.json` alla radice (nome anche da `_locales`, versione, Manifest V2/V3), percorsi zip sicuri (niente `..`/zip-slip, assoluti, duplicati, symlink, nomi riservati Windows), limiti su file/dimensione totale (300 MB estratti) e rifiuto di eseguibili nativi nel pacchetto (`.exe`, `.dll`, script di sistema...).
- **Conferma con permessi**: nome, versione, ID, fonte, permessi richiesti, accesso ai siti (inclusi i `matches` dei content script), permessi facoltativi dichiarati e — in aggiornamento — i nuovi permessi rispetto alla versione installata. Niente si installa senza il tuo Sì (predefinito: No).
- Installazione in cartella versionata locale `%LOCALAPPDATA%\FraBrowser\Extensions\<id>\<versione>`, registrata nel profilo WebView2 con `AddBrowserExtension`; metadata locale in `Extensions\installed.json` (fonte, versione, cartella, profilo, permessi).
- Dal pannello: **Attiva/Disattiva**, **Aggiorna** (solo Web Store: riscarica, confronta la versione, niente downgrade, stessa versione = già aggiornata) e **Rimuovi** (rimozione dal profilo e poi cancellazione della cartella gestita; le cartelle unpacked dell'utente non vengono mai cancellate).
- Aggiornamento sicuro: la nuova versione va in una **cartella nuova** e viene registrata con lo stesso ID (nel profilo resta l'ultima aggiunta); la vecchia cartella si cancella solo dopo la registrazione riuscita, con rollback alla versione precedente se la registrazione fallisce. Lo stato disattivato viene mantenuto dopo l'aggiornamento.
- Se le estensioni sono spente (o l'impostazione è cambiata senza riavvio), FraBrowser propone di attivarle e riavviare subito. Serve una pagina web aperta (profilo WebView2 attivo); in incognito non si installa/gestisce. Le estensioni sono per profilo (principale / Profilo 2 separati).
- Interfaccia tradotta in tutte e 6 le lingue (EN default, IT/ES/FR/DE/PT), inclusi conferma permessi ed errori.

## Limiti onesti

- **Niente aggiornamenti automatici**: premi **Aggiorna** nel pannello quando vuoi controllare.
- WebView2 registra **cartelle unpacked locali** e **non copia** il contenuto nel profilo: non modificare a mano le cartelle in `Extensions\`, potrebbe far rimuovere l'estensione dal profilo.
- **Pulsante/badge/popup/side-panel/pagina opzioni** dell'estensione possono non avere un punto di accesso in FraBrowser (l'API WebView2 non offre una toolbar estensioni): le estensioni che vivono solo di popup possono risultare inutilizzabili anche se installate e attive.
- **Non tutte le API `chrome.*`** sono supportate da WebView2; gli host di **native messaging** non vengono installati; login/sync del Web Store non esistono in FraBrowser. Alcune estensioni possono non installarsi o non funzionare: l'errore viene mostrato con il codice HRESULT.
- La **firma CRX non viene verificata** da FraBrowser: l'integrità viene da HTTPS Google, dal confronto dell'ID e dalla tua conferma sui permessi. Il Web Store non garantisce che un'estensione sia sicura.
- Cookie/login, RAM, velocità UI, menu/pannelli, dropdown Impostazioni, lingua, Shields e updater con conferma invariati rispetto alla 3.1.2.

## Download

`FraBrowser-Windows.zip` (2.588.151 byte): estrai e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `8780eb1ae5a744afa8bab61f37ae5c31b2be260dac3180002d9adc96c59785e1`
