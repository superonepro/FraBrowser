# FraBrowser v3.2.1

## Novità: ricerca estensioni nel pannello

Ora nel pannello **Menu → Estensioni** puoi cercare direttamente nel Chrome Web Store, senza prima aprire il sito e copiare il link:

- **Campo "Cerca nel Chrome Web Store"** con pulsante **Cerca** (o Invio): scrivi ad esempio `ad blocker` e compaiono i risultati nel pannello.
- Ogni risultato mostra **icona, nome, descrizione, valutazione con numero di voti e utenti**, quando la pagina ufficiale del Web Store li espone.
- **Tocca un risultato** (o il pulsante **Installa**) per installarlo con lo stesso flusso sicuro della 3.2.0: download del CRX ufficiale da Google, verifica ID/manifest e **conferma con i permessi** prima di installare. Se è già installata, il pulsante diventa **Aggiorna**.
- Pulsante **Pagina** per aprire la scheda ufficiale dell'estensione nel Web Store.
- Schede **Risultati / Installate** per passare dalla ricerca alle estensioni già presenti, con attiva/disattiva/aggiorna/rimuovi come prima.
- Restano il campo link/ID, "Installa da questa pagina" e l'aggiunta da cartella con `manifest.json`.
- Interfaccia tradotta in tutte e 6 le lingue (EN default, IT/ES/FR/DE/PT); nomi e descrizioni dei risultati restano come li pubblica Google.

## Come funziona la ricerca (dichiarato)

Google **non offre un'API pubblica** di ricerca del Chrome Web Store. FraBrowser legge la **pagina di ricerca ufficiale** (`chromewebstore.google.com/search/...`, solo HTTPS su host Google, limite 4 MB, una richiesta per ricerca avviata da te) e i dati strutturati che la pagina stessa incorpora.

È un parsing per natura fragile: se Google cambia formato, la ricerca lo dice chiaramente e compare **"Apri ricerca nel Web Store"**, che apre la ricerca ufficiale in una scheda; da lì installi con "Installa da questa pagina" come nella 3.2.0. Nessun servizio terzo e nessuna chiave API.

## Limiti onesti

- Valutazione/utenti/icona possono mancare su alcuni risultati se la pagina ufficiale non li espone in forma leggibile.
- Limiti estensioni invariati: niente aggiornamenti automatici, pulsante/badge/popup/side-panel possono non avere un punto di accesso in FraBrowser/WebView2, non tutte le API `chrome.*` sono supportate, firma CRX non verificata da FraBrowser (integrità da HTTPS Google + confronto ID + conferma permessi).
- Cookie/login, RAM, velocità UI, menu/pannelli, dropdown Impostazioni, lingua e updater con conferma invariati rispetto alla 3.2.0.

## Download

`FraBrowser-Windows.zip` (2.606.631 byte): estrai e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `25d952953d2619623d50d874d94427e3abc6e6e817d3d9291ca119f4706cff95`
