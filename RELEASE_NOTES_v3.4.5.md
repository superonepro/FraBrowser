# FraBrowser 3.4.5

## Correzione: testo delle barre normale e visibile

Nella 3.4.4 il testo della **barra indirizzi sopra** poteva risultare
**microscopico in alto a sinistra** (e la ricerca centrale Nuova
scheda restava a rischio dello stesso difetto).

Cause corrette insieme:

- La 3.4.4 usava ancora `EM_SETRECTNP` per azzerare il rettangolo di
  formattazione dell'EDIT: su Windows reale quel rettangolo ha gia'
  prodotto testo invisibile in alto (3.4.3) e poi microscopico
  (3.4.4). **Rimosso del tutto**: l'EDIT resta semplice.
- **Font dedicato inequivocabile** per omnibox e ricerca Nuova
  scheda: Segoe UI **15px** scalato DPI (niente famiglia Variable.
  niente cache font generale). riapplicato a creazione. layout.
  focus e cambio DPI.
- **Striscia EDIT generosa e centrata** nella pillola (minimo 24px
  logici): il testo normale non viene schiacciato ne' tagliato.
- **Posizione reale verificata e riparata** a ogni layout e focus:
  se cache o batch `DeferWindowPos` lasciano il campo altrove
  (es. 10x10 in alto a sinistra dalla creazione). viene rimesso
  subito nella pillola. Un batch fallito ora applica i controlli
  gia' accodati invece di abbandonarli.
- Click su tutta la pillola. focus con retry anti-furto WebView2.
  digitazione e Invio (cerca/naviga. `Ctrl+L` incluso) invariati.

## Invariato

Profili multipli. tema personalizzato. account locale. estensioni
Chrome Web Store con ricerca. Shields. lingua (inglese di default).
RAM bassa. velocita' UI. cookie/login dopo l'aggiornamento e updater
da GitHub con conferma: tutto come nella 3.4.4.

## Limiti onesti

- Eseguibile non firmato: Windows SmartScreen puo' avvisare
  (**Ulteriori informazioni → Esegui comunque**).
- Account solo locale. nessun server cloud/recupero via email;
  limiti estensioni invariati (niente auto-update. popup/badge
  possono non avere un punto di accesso. non tutte le API `chrome.*`).

## Download

`FraBrowser-Windows.zip` (2.718.469 byte): estrai e apri
`FraBrowser.exe`. oppure aggiorna da
**Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `a4d9296c70b0f37ef384bda923cd0bd09862153b2c71706b02eb734ddc00f312`
