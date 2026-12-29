# FraBrowser v3.0.7

## Correzione: gli aggiornamenti non cancellano più cookie e login

Con gli aggiornamenti precedenti i cookie sembravano sparire tutti. L'updater non li cancellava davvero: sostituiva solo `FraBrowser.exe`, ma al riavvio il nuovo processo partiva dopo un'attesa fissa di 1,2 secondi mentre il vecchio stava ancora chiudendo WebView2. Se il profilo era ancora occupato, la creazione dell'environment falliva e il fallback passava a una cartella profilo alternativa vuota (`WebView2-alt`): niente cookie, niente login, come se fossero stati cancellati.

Correzioni:

- **Profilo stabile unico**: cookie, login e dati WebView2 vivono sempre in `%LOCALAPPDATA%\FraBrowser\WebView2`, indipendenti da dove sta l'exe, dalla cartella in cui estrai lo zip e dalla versione. Spostare o aggiornare l'exe non cambia profilo.
- **Niente più profilo alternativo**: rimossa la cartella `WebView2-alt` come fallback. Se l'environment fallisce (profilo occupato, argomenti, runtime), FraBrowser aspetta e riprova sempre sullo stesso profilo; l'updater e l'avvio non chiamano mai la cancellazione cookie/cache, che resta solo il pulsante manuale in Impostazioni → Privacy.
- **Riavvio sequenziale vero**: dopo un update il nuovo processo aspetta la chiusura effettiva del precedente (fino a 30 secondi) prima di aprire il profilo, così i cookie vengono scaricati su disco dal vecchio processo senza contesa. Istanza singola sul profilo: un secondo avvio porta in primo piano la finestra esistente invece di contendersi cookie e sessioni.
- **Backup e rollback**: prima di sostituire l'exe, l'updater copia i dati in `%LOCALAPPDATA%\FraBrowser\backup\frabrowser-data-before-v<versione>.json` e registra percorso profilo e dimensione cookie in `update-backup.json`; se il backup fallisce, l'aggiornamento viene annullato. Il vecchio exe `.old` resta come rollback finché la nuova versione non ha avviato WebView2 con successo, e se `frabrowser-data.json` mancasse dopo un update viene ripristinato dall'ultimo backup.
- **Recupero cookie esistenti**: se il profilo stabile risulta vuoto ma un profilo alternativo o legacy (`WebView2-alt`, roaming, accanto all'exe) contiene cookie veri, viene promosso a profilo stabile senza cancellare nulla; l'eventuale profilo vuoto viene conservato in una cartella `WebView2-backup-<data>`. Se il profilo stabile ha già i cookie, non viene toccato niente.

Menu/pannelli istantanei, RAM, velocità, Shields e updater GitHub con conferma invariati.

## Download

`FraBrowser-Windows.zip` (2.410.262 byte): estrai e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**. Cookie e login restano anche aggiornando a mano dallo zip, in qualsiasi cartella.

SHA-256 zip: `778d7cd5f142bc486563ce0c6d17f438c5bd0284e303941ef1c84052486a644c`
