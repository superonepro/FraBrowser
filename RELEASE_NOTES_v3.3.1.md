# FraBrowser v3.3.1

## Correzione: UI moderna pulita, niente blob neri

La 3.3.0 sul campo era peggiore: ombre enormi nere a blob attorno a omnibox, logo, ricerca Nuova scheda e Customize, logo globo ridotto a due linee e icona di ricerca minuscola.

Causa trovata: **GDI+ non si avviava**. Lo startup usava `SuppressBackgroundThread=TRUE` senza `GdiplusStartupOutput`/`NotificationHook`, quindi `GdiplusStartup` falliva e tutto ricadeva nel GDI classico: l'alpha delle ombre veniva ignorata (ogni strato d'ombra = rounded-rect nero pieno, sempre più grande) e `DrawEllipse`/`DrawArc` non disegnavano niente (globo, cerchio ricerca e cronologia senza contorno).

Correzioni:

- **Startup GDI+ corretto** (input di default, status verificato e loggato in `log.txt` se fallisce): anti-aliasing e alpha veri su forme, icone e favicon.
- **Ombre sottili stile Chrome**: alone massimo ~10 px, caduta massima 3 px, alpha totale bassa con strati esterni quasi invisibili. Niente più blob attorno a omnibox, logo, ricerca, Customize, menu e pannelli.
- **Logo globo completo**: cerchio esterno, meridiano, equatore e paralleli con corde corrette, più grande nella tile.
- **Icone proporzionate**: ricerca Nuova scheda leggibile (cerchio ~2/3 del box + manico), globo/history/star/shield/toolbar leggermente più grandi e coerenti col pulsante.
- **Fallback sicuri**: se GDI+ un domani non partisse, le ombre spariscono invece di diventare nero pieno, il velo modale non copre tutto di nero e ellissi/archi vengono disegnati col GDI classico (icone mai vuote).
- Anello focus omnibox più delicato.

## Invariato

RAM bassa (UI nativa, WebView2 lazy solo per le pagine), velocità, tutte le funzioni, cookie/login dopo l'aggiornamento, cambio lingua (inglese di default), estensioni Chrome Web Store con ricerca, Shields, updater da GitHub con conferma: tutto come nella 3.3.0.

## Limiti onesti

- Eseguibile non firmato: Windows SmartScreen può avvisare (**Ulteriori informazioni → Esegui comunque**).
- Limiti estensioni invariati: niente auto-update, popup/badge/side-panel possono non avere un punto di accesso, non tutte le API `chrome.*`, firma CRX non verificata da FraBrowser.

## Download

`FraBrowser-Windows.zip` (2.617.167 byte): estrai e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `f9380173927723d1215e4144b094b280ed597d47410c10de92b3ffba02075998`
