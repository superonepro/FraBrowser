# FraBrowser v3.0.3

## Novità: interfaccia nativa veloce, click e menu istantanei

La 3.0.2 aveva RAM ottima — **Nuova scheda 5,4 MB**, YouTube **156,0 MB** contro Brave **602,3 MB** — ma l'interfaccia nativa era molto lenta: click lenti e menu che si aprivano dopo circa **10 secondi**.

Cause trovate nel codice:

- **Invalidazioni totali a raffica**: ogni notifica badge Shields (YouTube ne genera di continuo), ogni evento scheda (titolo/url/favicon/loading) e ogni tick di animazione invalidavano chrome e overlay interi. Paint completi di Nuova scheda/Impostazioni a 60 fps su CPU debole con GPU software: la coda paint/input restava indietro e il click sul menu veniva servito dopo secondi.
- **Oggetti GDI creati e distrutti a ogni primitiva**: brush/pen nuovi per ogni rettangolo, cerchio, linea e icona, centinaia per paint.
- **Salvataggio dati sincrono** sul thread UI (JSON + scrittura file atomica) innescato da badge ed eventi frequenti.
- Lavoro ripetuto: `GetDpiForWindow` a ogni calcolo `S()`, layout Impostazioni ricostruito a ogni paint/layout, hit-test ricostruiti con allocazioni stringhe a ogni frame, favicon con DC creato a ogni disegno.

Correzioni:

- **Menu e pannelli istantanei**: visibili subito al click, con paint sincrono della sola loro area; niente attesa in coda dietro paint/eventi WebView2.
- **Paint solo sulle aree sporche**: hover, badge, spinner, menu e pannelli ridisegnano solo il loro rettangolo; Nuova scheda/Impostazioni sotto non vengono ridipinte intere. Hit-test riusati nei paint parziali.
- **Cache brush/pen/font/DPI/motion**, favicon con DC persistente, layout Impostazioni e controlli con signature-cache, lista pannelli solo righe visibili, data/scorciatoie Nuova scheda in cache.
- **Badge Shields max 2 fps**, senza animazioni/invalidazioni totali a ogni richiesta bloccata; eventi scheda invalidano solo la chrome.
- **Salvataggio dati asincrono** con debounce: scrittura file su thread separato (sincrono solo a chiusura/riavvio/update).
- **Log Perf**: operazioni UI lente (>8 ms: click, menu, pannelli, paint, salvataggio) registrate in `%LOCALAPPDATA%\FraBrowser\log.txt`, max una riga al secondo.

RAM e funzioni invariate: modalità leggera, Shields EasyList/EasyPrivacy con skip annunci YouTube, updater GitHub con conferma, schede nella titlebar stile Chrome, fullscreen vero, frecce volume/seek libere per il player, cronologia/preferiti/Impostazioni/Nuova scheda completi.

## Download

`FraBrowser-Windows.zip` (2.390.875 byte): estrai e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `ada28c6b274e4dbb93c109d4aff6832b3928fe84c0ea87a200660cb50e540c6d`
