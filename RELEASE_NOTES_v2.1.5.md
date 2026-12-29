# FraBrowser v2.1.5

## Novità: meno RAM, davvero

La 2.1.4 misurava **185,5 MB** con una Nuova scheda: peggio dei 160,7 MB della 2.1.0. La GPU in-process aumentava il working set invece di ridurlo, quindi è stata rimossa e l'architettura è cambiata:

- **Nuova scheda dentro la UI principale**: nessun secondo controller WebView2 finché non navighi verso un sito vero. Prima UI e Nuova scheda erano due renderer separati.
- **Modalità leggera attiva di default** (Impostazioni → Prestazioni): grafica software, niente processo GPU separato (da solo pesava ~65 MB). Se i video vanno a scatti, disattivala e riavvia: torna la GPU separata normale.
- **Schede di sessione lazy**: all'avvio con "Continua da dove avevi lasciato" si crea solo la scheda attiva; le altre nascono quando le apri.
- **Schede inattive sospese dopo 60 secondi** (TrySuspend WebView2, stato conservato) e scartate dopo 5 minuti come prima.
- Niente favicon esterne sulla Nuova scheda: solo iniziali, zero richieste di rete.

Obiettivo: scendere nettamente sotto i 160,7 MB della 2.1.0 con una Nuova scheda. La misura vera la fa Gestione attività sul tuo PC: se la modalità leggera rende i video lenti, è disattivabile.

## Novità: Shields contro i pre-roll YouTube

Su YouTube si vedevano ancora annuncio pre-roll "Sponsorizzato" in riproduzione e box sponsorizzato laterale, nonostante i tracker bloccati.

- **Skip automatico**: appena il pulsante "Salta annuncio" è disponibile, Shields lo clicca.
- **Annuncio non skippabile**: muto e accelerato (16x, salto vicino alla fine) finché finisce; volume e velocità originali vengono ripristinati sul video vero.
- **Box sponsorizzati laterali/companion nascosti**, insieme a overlay e banner promozionali YouTube.
- **Endpoint statistiche annuncio bloccati** (`/api/stats/ads`, `/pagead/`, `/ptracking`).

Limite onesto: gli annunci video YouTube sono first-party sullo stesso dominio del video vero (`googlevideo.com`), quindi non possono sparire a livello rete senza rompere la riproduzione. Skip/mute/velocità agiscono sul player: un annuncio non skippabile viene attraversato muto e veloce, non eliminato istantaneamente. Header, logo, ricerca e profilo restano intatti.

Corretto anche il pannello Shields con testo tagliato a sinistra: la regione overlay veniva misurata a metà animazione di ingresso e risultava troppo stretta. Ora margini più ampi, rimisura a transizione finita e regione nativa allargata per ombre/arrotondamenti DPI: menu e pannelli interamente visibili.

## Download

`FraBrowser-Windows.zip` (2,2 MB): estrai e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `7122ff62e6f937fb577bbb8947fc054add22ebaf676508b9d055095b555558a2`
