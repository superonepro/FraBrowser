# FraBrowser

Browser per Windows leggero, costruito sul motore **Microsoft Edge WebView2** già presente in Windows 11: niente Chromium incluso, un solo exe.

## Download

Consigliato: scarica `FraBrowser-Setup.exe` dall'ultima release e segui il wizard (cartella automatica `%LOCALAPPDATA%\Programs\FraBrowser`, collegamenti Start/Desktop, avvio al termine, disinstallazione da Impostazioni di Windows; installazione per-utente, niente admin, aggiornamenti senza perdere dati/cookie).

Portable: scarica `FraBrowser-Windows.zip`, estrai tutto in una cartella e apri `FraBrowser.exe`.

Se il runtime WebView2 manca, FraBrowser lo scarica e lo installa da solo alla prima pagina web (serve la connessione). Se Windows SmartScreen avvisa: **Ulteriori informazioni → Esegui comunque**.

## Funzioni

- Interfaccia interamente nativa Windows moderna (Win32/GDI+ con anti-aliasing, icone vettoriali, ombre morbide, Segoe UI Variable; 3.3.1): WebView2 solo per le pagine web, environment lazy alla prima navigazione
- Schede multiple con animazioni nella titlebar integrata stile Chrome, stessa riga dei pulsanti finestra; barra indirizzi con ricerca
- Tema scuro grigio (non blu), tema chiaro e sistema; vero schermo intero OS per i video (Esc esce, finestra ripristinata)
- Nuova scheda con saluto, ricerca centrale e scorciatoie personalizzabili
- Cronologia e preferiti
- Impostazioni complete: lingua (English di default, Italiano, Español, Français, Deutsch, Português), tema, zoom, motore di ricerca, avvio, homepage, download, privacy, prestazioni
- **UI Chrome moderna** (3.5.0): palette scura neutra non blu `#202124/#35363a/#292a2d`, schede con spalle concave fuse nella toolbar, omnibox piatta 32px/raggio 16, menu raggio 8, Nuova scheda piatta con ricerca pillola e scorciatoie circolari, Impostazioni a card raggio 12, icone vettoriali AA DPI. Funzioni, profili, cookie, estensioni, Shields, Setup, updater, animazioni e RAM bassa invariati.
- **Cartella Setup automatica** (3.4.12): niente scelta percorso/Sfoglia; Setup installa automaticamente in `%LOCALAPPDATA%\Programs\FraBrowser`, mostra il percorso solo come informazione e lascia scegliere Start/Desktop/avvia al termine.
- **Bottoni Setup custom sempre visibili** (3.4.11): Avanti/Indietro/Annulla e checkbox disegnati dal parent (arancione/grigio, testo bianco, hover/pressed/focus), hit-test mouse e Tab/Invio/Spazio/Esc; niente BUTTON nativi mimetizzati dal tema scuro.
- **Bottoni Setup visibili davvero** (3.4.10): fix `WS_CLIPCHILDREN` (il paint del genitore copriva i controlli), footer ancorato sopra il separatore senza minimo fisso, redraw forzato bottoni; verificato in simulazione massimizzato 1920×1080 e DPI 96/120/144/192.
- **Setup nitido, bottoni sempre visibili** (3.4.9): Setup DPI-aware PerMonitorV2 (manifest + runtime), niente finestra sfocata a scalatura Windows >100%, font/icona alta risoluzione ridisegnati al DPI reale anche cambiando monitor; layout responsive con Avanti/Installa/Fine, Indietro e Annulla sempre nel footer visibile, finestra ridimensionabile e testo non tagliato. Corregge il Setup 3.4.8 con bottoni fuori/clippati e qualità bassissima.
- **Setup wizard + collegamenti senza .exe** (3.4.8): `FraBrowser-Setup.exe` moderno con cartella automatica per-utente, niente admin, collegamenti Start/Desktop chiamati FraBrowser con icona corretta, avvio al termine e disinstallazione da Impostazioni di Windows; aggiornamento senza perdere dati/cookie. Anche la portable crea/aggiorna gli stessi collegamenti a ogni avvio senza doppioni, disattivabili in Impostazioni → Informazioni e aggiornamenti.
- **Niente falso installer WebView2** (3.4.7): se il runtime è già presente, un environment lento/occupato alla prima ricerca non avvia più l’installer Microsoft e non nasconde la finestra; retry brevi sullo stesso profilo/cookie con UI viva, installer solo se il runtime non viene davvero rilevato.
- **Shields**: adblocker in stile Brave con liste EasyList/EasyPrivacy, contatori, whitelist per sito, cosmetic filtering, blocco fingerprinting di base, upgrade HTTPS, blocco invio cookie di terze parti e gestione annunci YouTube pre/mid-roll (overlay nascosto, Salta automatico, mute/accelerazione e ripristino volume)
- Risparmio memoria: scarto delle schede inattive dopo 5 minuti
- **Estensioni installabili + icone toolbar** (3.4.6): fix loop riavvio (da Nuova scheda Installa non chiede piu' il riavvio a vuoto: environment non ancora nato = pronto; se un riavvio serve davvero la richiesta viene salvata e l'installazione riparte da sola dopo, solo conferma permessi), estensioni attive di default, retry environment con options invece di agganciarsi al vecchio processo senza estensioni, diagnostica visibile nel pannello (Apri log / Copia diagnostica). Icone estensioni in toolbar con icona vera dal manifest, pin Fissa/Stacca per profilo, overflow puzzle, click = popup in finestra dedicata o pagina opzioni; badge numerici non esposti da WebView2, niente conteggi finti.
- **Testo barre normale e visibile** (3.4.5): omnibox e ricerca centrale Nuova scheda con font Segoe UI 15px dedicato, striscia EDIT centrata generosa, niente `EM_SETRECTNP` (3.4.4: testo microscopico in alto a sinistra), posizione reale del campo verificata/riparata a ogni layout e focus, click su tutta la pillola e Invio invariati. Profili/tema/account/RAM/velocita/cookie invariati.
- **Testo barre centrato davvero** (3.4.4): omnibox e ricerca centrale Nuova scheda con testo/caret/placeholder centrati verticalmente (EDIT una riga centrato nella pillola; EM_SETRECTNP della 3.4.3 non centrava su Windows reale), click su tutta la pillola, focus/Invio invariati. Profili/tema/account/RAM/velocita/cookie invariati.
- **Niente rettangolo fantasma sotto il menu** (3.4.2): il tick finale dell'animazione di apertura espone e ridipinge tutta l'area di menu/pannelli/toast/Personalizza, regione overlay e invalidazioni con margine pieno per l'ombra, aree appena esposte invalidate subito al cambio regione. Bordo/ombra non piu' tagliati, niente pixel vecchi sotto il menu. Profili/tema/account/RAM/velocita/cookie invariati.
- **Pannelli mai sovrapposti** (3.4.1): un solo pannello/menu alla volta, cambio diretto Shields/Estensioni con repaint completo e controlli nativi del pannello precedente nascosti in sincrono; campi di testo piu leggibili e clip liste corretto. Profili/tema/account/RAM/velocita/cookie invariati.
- **Profili, tema e account locale** (3.4.0): profili nominati con avatar/colore e cookie/login/dati separati, migrazione del profilo principale senza perdere cookie, tema personalizzato per profilo (colori, sfondo Nuova scheda, accento, raggi, densita, anteprima live), account locale con password hash PBKDF2, blocco profilo e codice di recupero. Nessun server cloud e nessun recupero via email; il blocco non cifra i file WebView2. Export/import profilo senza cookie/login/password.
- **Input e Impostazioni** (3.4.0): testo/caret/placeholder centrati verticalmente in tutti i campi; Impostazioni ottimizzate con layout in cache, paint solo righe visibili/area sporca, niente ombre costose e controlli in batch.
- **Estensioni senza fail silenzioso** (3.4.0): installazione anche da Nuova scheda/Impostazioni, feedback preparazione/download/successo/errore sempre visibile e log dettagliato; toast OK sempre cliccabile sopra Personalizza, senza flicker.
- **UI moderna pulita** (3.3.1): anti-aliasing GDI+ su forme/icone, favicon bicubic, Segoe UI Variable, tema scuro neutro non blu, ombre sottili stile Chrome, logo globo completo, icone proporzionate, hover/animazioni fluide, DPI per-monitor v2. Corregge la 3.3.0 (GDI+ non avviato: ombre blob neri e ellissi assenti). RAM/funzioni/cookie/lingua/estensioni invariati.
- **Ricerca estensioni** (3.2.1): nel pannello Estensioni, campo di ricerca Chrome Web Store con risultati (icona/nome/descrizione/valutazione/utenti quando disponibili dalla pagina ufficiale), installazione dal risultato con conferma permessi, pulsante Pagina e schede Risultati/Installate. Google non offre un'API pubblica di ricerca: FraBrowser legge i dati incorporati nella pagina di ricerca ufficiale e, se il formato cambia, lo dichiara e offre il fallback alla ricerca nel Web Store.
- **Estensioni Chrome Web Store** (3.2.0): da menu → Estensioni incolla il link di una pagina del Web Store o l'ID, oppure su una pagina del Web Store usa "Installa da questa pagina". FraBrowser scarica il CRX ufficiale da Google (solo HTTPS, redirect solo su host Google), verifica ID/manifest/percorsi del pacchetto, mostra permessi e accesso ai siti e installa solo dopo la tua conferma in una cartella versionata locale. Aggiornamento manuale (pulsante Aggiorna, niente auto-update), attiva/disattiva/rimuovi dal pannello; restano le cartelle unpacked con `manifest.json`. Serve attivare le estensioni in Impostazioni e riavviare; dalla 3.4.0 non serve una pagina web aperta per installare.
- **Aggiornamenti integrati**: da Impostazioni → Informazioni e aggiornamenti, FraBrowser controlla le release GitHub, scarica e installa le nuove versioni e si riavvia da solo. Controllo automatico all'avvio opzionale; non installa mai senza conferma.

Scorciatoie globali: `Ctrl+T` nuova scheda, `Ctrl+W` chiudi, `Ctrl+L` barra indirizzi, `Ctrl+R` ricarica, `Ctrl+D` preferito, `Ctrl+Shift+M` profili e account. Frecce e scorciatoie dei siti restano alla pagina/player.

## Note oneste

- Non è uBlock Origin completo: niente scriptlet avanzati.
- Estensioni: WebView2 registra cartelle unpacked locali e non copia il contenuto nel profilo; non tutte le API `chrome.*` sono supportate, il badge numerico non e' esposto da WebView2 (niente conteggi finti) e alcuni popup/side-panel possono non caricarsi, gli host di native messaging non vengono installati e alcune estensioni possono non funzionare. La firma CRX non viene verificata da FraBrowser: integrità da HTTPS Google, confronto dell'ID e conferma dei permessi.
- I cookie di terze parti non vengono inviati ai siti esterni; WebView2 non permette di rimuovere l'header `Set-Cookie` dalle risposte, quindi un tracker potrebbe ancora salvarne uno, ma non lo riceverà indietro.
- Account locale: nessun cloud/recupero email; senza password e codice di recupero non si recupera da FraBrowser e il blocco non cifra i file WebView2 sul disco.
- L'exe non è firmato digitalmente, quindi SmartScreen può avvisare al primo avvio.

## Sorgenti

L'app nativa Win32 + WebView2 è in `native/` (`main.cpp` backend WebView2/Shields/updater/collegamenti, `native_ui.inc` interfaccia Win32/GDI+, `setup.cpp` wizard di installazione/disinstallazione, `shortcut_logic.h` logica condivisa collegamenti, `i18n.inc` dizionario lingue, `update_zip.h` ZIP/CRX per updater ed estensioni, `shields.js` script Shields incorporato). La build di sviluppo usa zig per cross-compilare da Linux e richiede l'SDK WebView2 e l'Evergreen Bootstrapper Microsoft in locale, non inclusi nel repo.
