# FraBrowser v3.0.6

## Correzioni: barra indirizzi senza rettangolo nero, pulsanti finestra senza click-through

Nella 3.0.5 la barra degli indirizzi mostrava un lungo rettangolo nero dentro la pillola grigia. Inoltre il pulsante X della titlebar chiudeva la finestra già al mouse-down: rilasciando il click, l'app sotto riceveva il resto del click e poteva chiudersi a sua volta.

Cause e correzioni:

- **Barra indirizzi**: l'EDIT figlio si ridipingeva subito al focus con il colore focus quasi nero, mentre la pillola disegnata dalla finestra principale restava grigia in coda paint. Ora sfondo focus neutro della stessa famiglia della pillola, stesso colore per EDIT e pillola in focus e fuori focus, repaint sincronizzato di entrambi al cambio focus, bordo focus neutro visibile e nessun bordo nativo del controllo. Colori EDIT aggiornati anche a cambio tema e DPI.
- **Pulsanti minimizza/massimizza/chiudi**: nessuna azione al mouse-down. FraBrowser cattura il mouse e agisce solo al mouse-up sopra lo stesso pulsante; trascinare fuori annulla, trascinare di nuovo dentro e rilasciare attiva. Il mouse-up viene consumato da FraBrowser, quindi niente click-through all'app sotto. Perdita cattura o annullamento sistema: nessuna azione.
- Menu/pannelli istantanei, RAM, velocità e updater della 3.0.5 invariati.

## Download

`FraBrowser-Windows.zip` (2.399.601 byte): estrai e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `9cbc2d345d4a23de3627a936abc6a7841843bd0333383e608456829b968b1be0`
