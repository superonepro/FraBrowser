# FraBrowser 3.4.7

## Correzione: niente falso installer WebView2 alla ricerca

Sintomo: a ogni ricerca FraBrowser si bloccava. la finestra sembrava
chiudersi dicendo che doveva installare WebView2. poi si accorgeva
che il runtime era già installato e funzionava.

Causa: la prima creazione dell'environment WebView2 poteva fallire
temporaneamente (profilo/processo browser precedente ancora in
chiusura o opzioni diverse). Dopo tre tentativi il codice trattava
quel fallimento come runtime assente: nascondeva la finestra
principale e avviava comunque l'installer Microsoft. Durante quel
tempo il profilo si liberava. l'installer rilevava WebView2 già
presente e il tentativo successivo riusciva.

Correzione:

- Il runtime viene rilevato all'avvio e ricordato. **Se WebView2 è
  già presente. l'installer non parte mai** per un semplice
  fallimento temporaneo dell'environment.
- Retry brevi con UI viva (0.5 / 1 / 2 / 4 secondi) sempre sullo
  stesso profilo stabile. quindi cookie/login intatti; poi fallback
  senza options per sbloccare ricerca e pagine. Se quel fallback
  viene usato. le estensioni possono mancare in quella sessione e
  viene dichiarato in pannello/log.
- Diagnostica registro/file una sola volta. non a ogni tentativo.
- L'installer Microsoft parte solo se il runtime non viene davvero
  rilevato; in quel caso la finestra principale resta visibile.
  niente effetto “browser chiuso”.

## Invariato

Funzioni. profili. tema. account locale. estensioni/icone toolbar.
Shields. lingua. RAM. velocità UI. cookie/login e updater GitHub
con conferma: tutto come nella 3.4.6.

## Download

`FraBrowser-Windows.zip` (2.756.981 byte): estrai e apri
`FraBrowser.exe`. oppure aggiorna da
**Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `b5b41546b91925c7f3b822956f7800986490bab85a06a4379e92a2035574033c`

Eseguibile non firmato: Windows SmartScreen può avvisare
(**Ulteriori informazioni → Esegui comunque**).
