## Novità v3.5.8

### Estensioni installabili davvero: motore con estensioni

- **Causa trovata**: se un processo WebView2 precedente sullo stesso profilo era nato senza estensioni (fallback di una sessione precedente o vecchia versione), la creazione dell'environment con `AreBrowserExtensionsEnabled=TRUE` fallisce con `ERROR_INVALID_STATE` (comportamento documentato da Microsoft per options diverse su environment già in esecuzione). Il vecchio fallback dopo ~7,5 s si agganciava proprio a quel processo senza estensioni: sessione degradata, installazione impossibile ("motore partito senza estensioni") e loop di riavvii.
- **Fix**: con le estensioni attive, FraBrowser riprova **con options** finché il processo precedente non si chiude (budget ~45 s, UI viva, messaggio nel pannello Estensioni). Fallback senza options solo a budget esaurito, per errori diversi dal processo precedente, o se le estensioni sono spente dall'utente.
- **Migrazione una tantum**: un `"extensions":false` salvato dalle versioni vecchie (vecchio default, risalvato a ogni salvataggio dati) viene riattivato una volta sola; dopo, il toggle in Impostazioni torna a comandare.
- **Diagnostica visibile**: pannello Estensioni con tentativi motore, eventuale fallback ed HRESULT; log con `AreBrowserExtensionsEnabled=TRUE/FALSE` per tentativo e stato registrato dal tentativo realmente riuscito.
- Chiusura pulita di controller profilo estensioni e popup prima del reset environment, così il processo motore non resta appeso tra una sessione e l'altra.
- Logica retry pura in `native/env_logic.h` con test; test CRX/manifest aggiornati.

Prova consigliata: aggiorna, apri Estensioni e installa Free Game Claimer (`mndghaafpgiinfecbbbcppppiblmjepk`): conferma permessi, poi deve comparire in Installate e in toolbar, anche dopo riavvio.

## Download

- `FraBrowser-Setup.exe` — installer consigliato (cartella automatica, niente admin, dati/cookie conservati)
- `FraBrowser-Windows.zip` — versione portable

Exe non firmato: se SmartScreen avvisa, **Ulteriori informazioni → Esegui comunque**.
