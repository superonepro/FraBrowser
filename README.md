# FraBrowser

Browser per Windows leggero, costruito sul motore **Microsoft Edge WebView2** già presente in Windows 11: niente Chromium incluso, un solo exe.

## Download

Scarica `FraBrowser-Windows.zip` dall'ultima release, estrai tutto in una cartella e apri `FraBrowser.exe`.

Se il runtime WebView2 manca, FraBrowser lo scarica e lo installa da solo al primo avvio (serve la connessione). Se Windows SmartScreen avvisa: **Ulteriori informazioni → Esegui comunque**.

## Funzioni

- Schede multiple con animazioni, barra indirizzi con ricerca
- UI in stile Chrome, tema scuro grigio (non blu) e tema chiaro
- Nuova scheda con saluto, ricerca centrale e scorciatoie personalizzabili
- Cronologia e preferiti
- Impostazioni complete: tema, zoom, motore di ricerca, avvio, homepage, download, privacy, prestazioni
- **Shields**: adblocker in stile Brave con liste EasyList/EasyPrivacy, contatori, whitelist per sito, cosmetic filtering, blocco fingerprinting di base, upgrade HTTPS e blocco invio cookie di terze parti
- Risparmio memoria: scarto delle schede inattive dopo 5 minuti
- **Aggiornamenti integrati**: da Impostazioni → Informazioni e aggiornamenti, FraBrowser controlla le release GitHub, scarica e installa le nuove versioni e si riavvia da solo. Controllo automatico all'avvio opzionale; non installa mai senza conferma.

Scorciatoie: `Ctrl+T` nuova scheda, `Ctrl+W` chiudi, `Ctrl+L` barra indirizzi, `Ctrl+R` ricarica, `Ctrl+D` preferito.

## Note oneste

- Non è uBlock Origin completo: niente scriptlet avanzati.
- I cookie di terze parti non vengono inviati ai siti esterni; WebView2 non permette di rimuovere l'header `Set-Cookie` dalle risposte, quindi un tracker potrebbe ancora salvarne uno, ma non lo riceverà indietro.
- L'exe non è firmato digitalmente, quindi SmartScreen può avvisare al primo avvio.

## Sorgenti

Il backend nativo Win32 + WebView2 è in `native/` (C++ in un solo file, UI HTML incorporata). La build di sviluppo usa zig per cross-compilare da Linux e richiede l'SDK WebView2 e l'Evergreen Bootstrapper Microsoft in locale, non inclusi nel repo.
