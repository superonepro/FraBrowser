# FraBrowser 3.4.0

## Profili, tema personalizzato e account locale

- **Profili multipli** con nome, avatar e colore: crea, cambia,
  modifica ed elimina dal pulsante profilo in toolbar, dal menu o con
  `Ctrl+Shift+M`.
- Cookie/login, cronologia, preferiti, sessione, schede fissate,
  impostazioni, tema, whitelist Shields, scorciatoie Nuova scheda ed
  estensioni sono separati per profilo.
- Il profilo principale esistente viene migrato senza spostare la
  cartella WebView2: cookie e login restano. Un eventuale vecchio
  "Profilo 2" diventa un profilo completo con i suoi cookie.
- **Tema personalizzato per profilo**: preset, colori di sfondo,
  superficie, testo e accento, colori e stile sfondo Nuova scheda
  (gradiente, tinta unita, bagliori, punti, minimo), raggi degli
  angoli, densita (compatta/comoda/spaziosa) e anteprima live.
- **Account locale FraBrowser** per profilo: nome utente e password
  salvati solo come hash PBKDF2-HMAC-SHA256 salato (600.000
  iterazioni), blocco/sblocco profilo, cambio password, rimozione
  account e codice di recupero mostrato una volta e salvato solo
  come hash.
- Export/import profilo JSON con dati e tema. Cookie/login e hash
  password/codice sono esclusi dall'export profilo.

### Limiti onesti account

FraBrowser non ha un server cloud: l'account e solo locale su questo
PC. Non esiste recupero via email; se perdi password e codice di
recupero, l'account locale non puo essere recuperato da FraBrowser.
Il blocco profilo impedisce l'uso normale del browser, ma non cifra i
file WebView2 sul disco. L'export completo dei dati include gli hash
degli account locali: conservalo in privato.

## Correzioni

- Testo, caret e placeholder centrati verticalmente in tutti i
  campi: ricerca Nuova scheda, barra indirizzi, ricerca/link
  estensioni, Impostazioni, Trova in pagina e modali.
- **Impostazioni molto piu veloci**: niente ombre GDI+ costose nelle
  card, layout con cache e indice, paint solo delle righe visibili e
  dell'area sporca, controlli posizionati in batch con
  `DeferWindowPos`, scroll proporzionale/touchpad senza repaint se
  nulla cambia e hit ricostruiti dopo lo scroll.
- **Estensioni senza fail silenzioso**: installazione possibile anche
  da Nuova scheda/Impostazioni senza pagina web aperta (profilo
  WebView2 temporaneo), stato preparazione/download/successo/errore
  sempre visibile nel pannello e nel log, toast per esiti importanti.
- **Toast sempre cliccabile**: OK/Dopo/Vedi hanno hit-test
  deterministico sopra pannelli, menu e Personalizza; il corpo del
  toast ingoia il click. Personalizza non resta aperto dietro il
  toast e le aree statiche non vengono ridipinte a ogni tick, niente
  flicker.

UI moderna, RAM, velocita, funzioni e cookie esistenti mantenuti.
