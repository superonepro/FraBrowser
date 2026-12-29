# FraBrowser 3.4.3

## Correzione: barre di ricerca funzionanti

La 3.4.2 poteva rendere inutilizzabili **entrambe** le barre di
ricerca: quella sopra (indirizzi) e quella centrale della Nuova
scheda.

Cause corrette insieme:

- Per centrare il testo, l'EDIT Win32 era stato rimpicciolito a una
  striscia centrale alta una riga dentro la pillola. I click sopra o
  sotto la striscia cadevano sulla finestra genitore invece che sul
  campo, quindi focus, digitazione e Invio sembravano morti.
- La ricerca centrale esisteva solo negli hit ricostruiti da un paint
  completo dell'overlay: un paint parziale poteva lasciarla senza
  area cliccabile.
- Al click, la cornice/overlay prendeva il focus prima del campo;
  con una pagina web attiva WebView2 poteva riprendersi il focus in
  modo asincrono subito dopo.

Correzioni:

- **EDIT a tutta altezza** della pillola per barra indirizzi, ricerca
  Nuova scheda e tutti gli altri campi: click ovunque nella pillola.
  Testo, caret e placeholder restano centrati verticalmente tramite
  il rettangolo di formattazione Win32 (`EM_SETRECTNP`), riapplicato
  dopo layout batch, resize e DPI.
- **Hit deterministico** della ricerca Nuova scheda dalla geometria,
  indipendente dal paint parziale/completo.
- **Focus verificato con retry**: layout forzato, campo abilitato,
  visibile e sopra gli altri controlli, selezione corretta (tutto
  nella barra indirizzi, fine testo nella ricerca centrale) e un
  retry in coda contro il furto focus asincrono di WebView2.
  Niente focus alla cornice prima di un campo di testo.
- **Digitazione e Invio** in entrambe le barre: Invio cerca con il
  motore scelto o naviga all'indirizzo, con spazi iniziali/finali
  ignorati; campo vuoto resta focalizzato senza navigare a vuoto.
  `Ctrl+L` usa lo stesso percorso di focus verificato.
- Campi modali profilo/account ancora focalizzabili anche con
  profilo bloccato.

## Invariato

Centratura verticale del testo, profili multipli, tema
personalizzato, account locale, estensioni Chrome Web Store con
ricerca, Shields, lingua (inglese di default), RAM bassa, velocita'
UI, cookie/login dopo l'aggiornamento e updater da GitHub con
conferma: tutto come nella 3.4.2.

## Limiti onesti

- Eseguibile non firmato: Windows SmartScreen puo' avvisare
  (**Ulteriori informazioni → Esegui comunque**).
- Account solo locale, nessun server cloud/recupero via email;
  limiti estensioni invariati (niente auto-update, popup/badge
  possono non avere un punto di accesso, non tutte le API `chrome.*`).

## Download

`FraBrowser-Windows.zip` (2.717.988 byte): estrai e apri
`FraBrowser.exe`, oppure aggiorna da
**Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `e44d6cbb4d803bd6c476c2ca5a6fe1ab441e768d90fd4f2927e9b1436dba6fd1`
