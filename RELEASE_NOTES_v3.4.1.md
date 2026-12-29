# FraBrowser 3.4.1

## Correzione: pannelli mai sovrapposti

La 3.4.0 poteva mostrare **Estensioni e Shields disegnati insieme**,
con testo tagliato e campi neri vuoti.

Causa: i pannelli hanno la stessa geometria, quindi al cambio diretto
Shields → Estensioni l'area da ridisegnare risultava "uguale" e i
pixel del pannello precedente restavano sullo schermo; in piu' menu e
pannello potevano coesistere e i controlli nativi del pannello
precedente (combo Shields, campi Estensioni) non venivano nascosti
in sincrono.

Correzioni:

- **Un solo elemento alla volta**: aprire menu, Estensioni, Shields o
  un altro pannello chiude subito gli altri (niente animazione di
  chiusura disegnata sopra il pannello nuovo); Personalizza e menu
  scheda inclusi.
- **Cambio diretto pannello → pannello** con repaint completo e
  sincrono dell'area pannello (ombra inclusa): nessun pixel del
  pannello precedente sopravvive.
- Invalidazione consapevole di **quale** pannello e' mostrato e
  dell'avanzamento animazione, non solo della geometria.
- **Controlli nativi** del pannello precedente nascosti subito e in
  sincrono; la cache di posizionamento non puo' piu' lasciare visibile
  un controllo che dovrebbe essere nascosto.
- **Campi di testo leggibili**: sfondo input non piu' quasi nero
  (anche con tema personalizzato), placeholder/testo ridisegnati alla
  comparsa del campo.
- Clip delle liste (cronologia, preferiti, download, profili,
  estensioni) corretto con SaveDC/RestoreDC: non cancella piu' il
  clip dell'area sporca.

## Invariato

Profili multipli, tema personalizzato, account locale, estensioni
Chrome Web Store con ricerca, Shields, lingua (inglese di default),
RAM bassa, velocita' UI, cookie/login dopo l'aggiornamento e updater
da GitHub con conferma: tutto come nella 3.4.0.

## Limiti onesti

- Eseguibile non firmato: Windows SmartScreen puo' avvisare
  (**Ulteriori informazioni → Esegui comunque**).
- Account solo locale, nessun server cloud/recupero via email;
  limiti estensioni invariati (niente auto-update, popup/badge
  possono non avere un punto di accesso, non tutte le API `chrome.*`).

## Download

`FraBrowser-Windows.zip` (2.716.989 byte): estrai e apri
`FraBrowser.exe`, oppure aggiorna da
**Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `c17eb846974a765ad02f5e63733331ec8b033bf52dafae2e0390892dc937c3fe`
