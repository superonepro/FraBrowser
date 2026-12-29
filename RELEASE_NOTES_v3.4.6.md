# FraBrowser 3.4.6

## Correzione: estensioni che si installano davvero (niente loop riavvio)

Sintomo: clic su **Installa**, FraBrowser chiedeva di riavviare, dopo
il riavvio non succedeva nulla e la gestione estensioni non vedeva
niente. Ripetendo, chiedeva di nuovo il riavvio: loop.

Cause corrette insieme:

- **Loop da Nuova scheda**: l'environment WebView2 nasce pigro alla
  prima pagina web. Da Nuova scheda non esiste ancora, quindi il flag
  "estensioni attive nel motore" era falso e ogni Installa chiedeva il
  riavvio; dopo il riavvio, di nuovo Nuova scheda senza environment:
  loop infinito. Ora environment non ancora nato = pronto (nascera'
  con le opzioni giuste) e l'installazione parte subito, anche da
  Nuova scheda/Impostazioni.
- **Richiesta persa al riavvio**: se un riavvio serve davvero
  (estensioni spente o motore partito senza), la richiesta viene
  salvata in `Extensions\pending-install.json` e dopo il riavvio
  l'installazione **riparte da sola** (devi solo confermare i
  permessi). Vale per ricerca, link/ID, pagina Web Store, aggiorna e
  cartella unpacked.
- **Estensioni attive di default** per i nuovi profili.
- **Retry environment con options**: se il processo browser precedente
  (senza estensioni) e' ancora vivo sullo stesso profilo, la creazione
  con opzioni diverse fallisce finche' non muore. Prima il fallback
  immediato senza options si attaccava al vecchio environment senza
  estensioni e il riavvio non serviva a niente. Ora si riprova con le
  options giuste piu' volte; il fallback senza options e' solo ultima
  spiaggia e viene dichiarato in pannello e log, senza loop.
- **Diagnostica visibile**: il pannello Estensioni mostra sempre lo
  stato vero (impostazione, motore, profilo, installate, pendente,
  versione WebView2) con pulsanti **Apri log** e **Copia
  diagnostica**. Log dettagliato a ogni tentativo environment,
  blocco installazione, lista profilo e popup.

## Novita': icone estensioni in toolbar

- **Icone in barra sopra**: le estensioni attive compaiono in toolbar
  con la loro icona vera (dal manifest), punto di stato e tooltip col
  nome. In automatico le prime attive; con **Fissa/Stacca** nel
  pannello scegli tu quali tenere (scelta salvata per profilo, nuove
  installazioni pinnate subito). Su finestre strette le icone si
  riducono e restano nell'overflow.
- **Pulsante overflow (puzzle)**: apre la gestione estensioni con
  tutte le installate, pin, attiva/disattiva, aggiorna e rimuovi.
- **Click sull'icona**: apre il **popup** dell'estensione in una
  finestra dedicata sullo stesso profilo
  (`chrome-extension://<id>/<popup>`), oppure la **pagina opzioni**
  in una scheda se non c'e' popup. Click anche sulla riga nel
  pannello. Se WebView2 non carica il popup, viene detto chiaramente
  in pannello/toast/log.
- Icone visibili anche all'avvio da Nuova scheda, lette dai metadata
  su disco senza avviare WebView2 (RAM Nuova scheda invariata); la
  lista vera del profilo le aggiorna appena il motore esiste.
  Metadata vecchi senza icona/popup vengono completati leggendo il
  manifest su disco.

## Limiti onesti

- **Badge numerici**: WebView2 non espone API per badge/popup delle
  estensioni, quindi niente conteggi finti: solo icona, punto di
  stato e tooltip. Alcuni popup possono non caricarsi in WebView2 o
  usare API `chrome.*` non supportate; native messaging non viene
  installato; niente auto-update delle estensioni.
- Eseguibile non firmato: Windows SmartScreen puo' avvisare
  (**Ulteriori informazioni → Esegui comunque**).
- Account solo locale, nessun server cloud/recupero via email.

## Invariato

Profili multipli, tema personalizzato, account locale, ricerca
estensioni Chrome Web Store, Shields, lingua (inglese di default),
RAM bassa, velocita' UI, cookie/login dopo l'aggiornamento e updater
da GitHub con conferma: tutto come nella 3.4.5.

## Download

`FraBrowser-Windows.zip` (2.756.077 byte): estrai e apri
`FraBrowser.exe`, oppure aggiorna da
**Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `db0216fd702a01c977be39835f8e7f3f561f62821206656cd0da8ce31221828e`
