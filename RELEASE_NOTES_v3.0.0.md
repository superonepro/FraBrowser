# FraBrowser v3.0.0

## Novità: interfaccia interamente nativa Windows

La 2.1.5 misurava ancora **180,2 MB** con una Nuova scheda, perché anche l'interfaccia era una pagina WebView2. Nella 3.0.0 toolbar, schede, menu, pannelli Shields/cronologia/preferiti, Impostazioni, Nuova scheda, toast aggiornamenti e modali sono **UI nativa Win32/GDI** del processo principale.

- **Nessun controller WebView2 per l'interfaccia**: WebView2 resta solo per le pagine web.
- **Environment WebView2 lazy**: nasce alla prima navigazione web (o sessione/homepage all'avvio). Con la Nuova scheda iniziale non parte nessun processo `msedgewebview2`, quindi la RAM deve scendere nettamente rispetto ai 180,2 MB della 2.1.5. La misura vera resta Gestione attività sul PC.
- **Schede nella titlebar integrata stile Chrome**: stessa riga di minimizza/massimizza/chiudi, titlebar trascinabile, bordi ridimensionabili, niente riga titolo separata.
- **Velocità senza regressioni**: finestra nativa visibile subito, paint con doppio buffer, timer animazioni solo quando serve, favicon scaricate/decodificate fuori dal percorso di disegno, conteggi Shields ridisegnati al massimo circa 6 volte al secondo. Tempi di avvio/navigazione registrati nel log diagnostico.
- **Vero schermo intero OS** per i video: niente barra titolo FraBrowser e niente taskbar Windows; **Esc** esce e posizione, dimensioni e stato massimizzato vengono ripristinati.

## YouTube: mid-roll e frecce

- **Annunci durante il video (mid-roll)**: Shields rileva l'annuncio nel player, nasconde overlay con nome/foto/CTA dell'inserzionista senza nascondere il contenitore del pulsante Salta, clicca **Salta** appena è davvero disponibile (anche cercando l'etichetta Salta/Skip se YouTube cambia classi), tiene l'annuncio muto e accelerato finché non è skippabile e ripristina volume, mute e velocità originali a fine annuncio/pod.
- **Frecce volume/avanti/indietro**: non vengono mai intercettate dalla UI nativa. Solo `Ctrl+T/W/L/R/D` restano globali; dopo Invio nella barra indirizzi, cambio scheda, back/forward/reload o chiusura menu/pannelli il focus tastiera torna automaticamente alla pagina/player, così le scorciatoie YouTube funzionano dopo il click sul video.

## Tutte le funzioni restano

Schede con animazioni, barra indirizzi/ricerca, navigazione, favicon, cronologia, preferiti, menu, zoom, Nuova scheda con saluto/data/orologio/ricerca/scorciatoie/personalizza, Impostazioni complete (tema scuro grigio non blu/chiaro/sistema, zoom, motore, avvio, homepage, download, privacy, prestazioni), updater GitHub da Impostazioni con conferma prima di installare, Shields EasyList/EasyPrivacy con pannello/whitelist/modalità standard-aggressiva/fingerprint/HTTPS/cookie/YouTube, download, fullscreen e scorciatoie.

Dati esistenti compatibili: cronologia, preferiti, sessione, impostazioni, whitelist e totale bloccati restano in `%LOCALAPPDATA%\FraBrowser\frabrowser-data.json`; scorciatoie e preferenze Nuova scheda della vecchia UI vengono migrate una volta dal localStorage precedente (best effort).

Schede web inattive sospese dopo 60 secondi e scartate dopo 5 minuti con Risparmio memoria attivo; sessione lazy all'avvio; tornando a Nuova scheda il controller web viene chiuso per liberare RAM.

## Note oneste

- Non è uBlock Origin completo: niente scriptlet avanzati o filtri cosmetici specifici per sito.
- Gli annunci video YouTube sono first-party sullo stesso dominio del video vero (`googlevideo.com`): non possono sparire a livello rete senza rompere la riproduzione. Un annuncio non skippabile viene attraversato muto/accelerato, non eliminato istantaneamente.
- I cookie di terze parti non vengono inviati cross-site; WebView2 non permette di rimuovere l'header `Set-Cookie` dalle risposte.
- Modalità leggera (grafica software, niente processo GPU separato) resta attiva di default: se i video vanno a scatti, disattivarla in Impostazioni → Prestazioni e riavviare.
- Exe non firmato: SmartScreen può avvisare al primo avvio.

## Download

`FraBrowser-Windows.zip` (2.375.160 byte): estrai e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `0a4f5a98a5c086bc799fc8af4276ce4293affb7e6225099684f2a4ec5bd10160`
