# FraBrowser 3.4.2

## Correzione: niente rettangolo fantasma sotto il menu

La 3.4.1 poteva mostrare un **rettangolo grigio fantasma** nella
parte bassa sinistra del menu (sotto le voci, a sinistra dei
controlli Zoom), con bordo e ombra del menu tagliati: dentro si
vedevano i pixel vecchi di sotto, ad esempio il bagliore della
Nuova scheda.

Cause trovate, tre insieme:

- Il **tick finale dell'animazione di apertura** (quando il menu
  arriva a completamente aperto) non faceva layout ne'
  invalidazione: la regione overlay restava alla reveal del tick
  precedente e la fascia finale del menu non veniva mai esposta
  ne' ridipinta.
- La **regione overlay** aveva un margine di soli 8 px attorno a
  menu/pannelli/toast/Personalizza, ma l'ombra arriva a circa
  13 px (pannello: 18 px a sinistra): ombra e bordo venivano
  tagliati dalla regione stessa.
- Un'invalidazione fatta mentre l'area era **fuori dalla regione**
  (reveal in corso) viene scartata da Windows: l'area esposta dopo
  mostrava i pixel vecchi dell'overlay finche' qualcos'altro non
  la invalidava per caso.

Correzioni:

- Anche il tick che **completa l'apertura** di menu, pannello,
  Personalizza, modale e toast fa layout e invalidazione completi.
- **Margine pieno per l'ombra** nella regione overlay (16 px,
  pannello 20 px a sinistra) e nelle invalidazioni delle
  animazioni (20 px).
- Al cambio regione, le **aree appena esposte vengono invalidate
  subito**: nessun pixel vecchio sopravvive sotto il menu.

## Invariato

Profili multipli, tema personalizzato, account locale, estensioni
Chrome Web Store con ricerca, Shields, lingua (inglese di default),
RAM bassa, velocita' UI, cookie/login dopo l'aggiornamento e updater
da GitHub con conferma: tutto come nella 3.4.1.

## Limiti onesti

- Eseguibile non firmato: Windows SmartScreen puo' avvisare
  (**Ulteriori informazioni → Esegui comunque**).
- Account solo locale, nessun server cloud/recupero via email;
  limiti estensioni invariati (niente auto-update, popup/badge
  possono non avere un punto di accesso, non tutte le API `chrome.*`).

## Download

`FraBrowser-Windows.zip` (2.717.219 byte): estrai e apri
`FraBrowser.exe`, oppure aggiorna da
**Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `d941eec3c6fe6e6e0f6b198c4661d7a92576499925b92ae3237138f37a1354bf`
