# FraBrowser v3.0.2

## Novità: meno RAM sulle pagine web

La 3.0.1 ha risolto la Nuova scheda: **10,7 MB**, niente lampeggio, massimizza e chiusura schede funzionanti. Ma la home di YouTube, senza video, misurava **529,0 MB con 9 processi**: il peso non è la UI nativa, è WebView2 con renderer, site isolation, utility, raster software e cache.

- **Modalità leggera più seria** (attiva di default, Impostazioni → Prestazioni): massimo **2 renderer**, niente renderer di riserva, prerender, speculation rules, NoStatePrefetch e network prediction; audio non out-of-process; cache disco **16 MB**, cache media **8 MB**, heap JS **192 MB**, low-end device mode, DNS prefetch disattivato.
- **GPU software completa** in modalità leggera: niente processo GPU separato, niente compositing/rasterizzazione GPU né decode/encode video accelerati, 2 thread raster. Con modalità leggera spenta e accelerazione hardware attiva resta la GPU separata, con memoria GPU limitata a 96 MB.
- **Target memoria WebView2 basso anche sulla scheda attiva** quando Risparmio memoria o Modalità leggera sono attivi; schede inattive sempre sospese dopo 60 secondi e scartate dopo 5 minuti.
- **Liste Shields compatte**: circa 103.497 domini EasyList/EasyPrivacy in un unico blob ordinato con offset e ricerca binaria, invece di una stringa allocata per dominio in `unordered_set` nel processo nativo.
- **Shields YouTube più leggero**: niente più clone e scansione completa del DOM a ogni mutazione della home; collasso box annunci solo sui nodi aggiunti, con controlli limitati. Header/logo/ricerca/profilo, blocco annunci, skip pre/mid-roll e frecce volume/seek mantenuti.
- Richieste Shields: host pagina in cache per scheda e notifiche conteggio bloccati limitate a 4 al secondo, niente lavoro ripetuto per ogni immagine/segmento.
- Favicon: cache massimo 48 icone, download massimo 256 KB.
- Autofill generale e salvataggio password WebView2 disattivati: FraBrowser non ha una UI per gestirli.

**Site isolation non disattivata.** Ridurrebbe ancora i renderer, ma indebolirebbe la sicurezza tra siti: non è un prezzo nascosto da pagare per il numero in Gestione attività.

## Stima onesta

Obiettivo: scendere nettamente sotto i 529,0 MB sulla home YouTube e ridurre i processi. YouTube resta una pagina pesante e WebView2 ha un pavimento reale: **nessun valore MB promesso**, la misura decisiva è Gestione attività sul PC dopo l'aggiornamento. Se scroll o video vanno a scatti in modalità leggera, disattivala in Impostazioni → Prestazioni e riavvia: torna il profilo normale con 4 renderer e GPU separata.

Tutte le funzioni restano: schede nella titlebar stile Chrome, barra indirizzi/ricerca, cronologia, preferiti, Nuova scheda, Impostazioni complete, updater GitHub con conferma, Shields EasyList/EasyPrivacy con pannello/whitelist/modalità/fingerprint/HTTPS/cookie/YouTube, download, zoom, fullscreen vero, scorciatoie Ctrl+T/W/L/R/D e frecce libere per pagina/player.

## Download

`FraBrowser-Windows.zip` (2.385.436 byte): estrai e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `613cf0c5559d854a3c810a152758cdb1c8193aefa09dd10166d36f15e9a8818f`
