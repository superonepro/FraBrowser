## Novità v4.0.0 — rivoluzione UI stile Zen

FraBrowser cambia faccia: niente più toolbar orizzontale stile Chrome, ora è una shell con sidebar verticale glass e contenuto flottante.

### Nuova interfaccia

- **Sidebar verticale sinistra glass**: profilo, navigazione (indietro/avanti/ricarica/home), barra indirizzi con opzioni sito e stella, preferiti verticali, schede verticali con favicon/titolo/chiusura, pulsante Nuova scheda, estensioni, Shields, cronologia, preferiti, download e menu in fondo.
- **Schede verticali** con scroll a rotella, scrollbar sottile, scheda attiva sempre portata in vista, gruppi colorati, indicatori fissata/muto/incognito/profilo e animazioni esistenti ruotate in verticale.
- **Sidebar compatta** solo icone: pulsante in alto a sinistra oppure Impostazioni → Aspetto → Sidebar compatta. Automatica su finestre strette; il pulsante ricerca e Ctrl+L espandono la sidebar e mettono a fuoco la barra indirizzi.
- **Contenuto web flottante**: margini, angoli arrotondati veri (regione arrotondata sul container WebView2), bordo e ombra a strati. Split view e schermo intero restano.
- **Pulsanti finestra integrati** nella striscia sopra la card, con titolo scheda, drag, resize, snap layout e azione al rilascio invariati.
- **Pannelli, menu, Trova in pagina, toast, Personalizza e modali glass** coerenti con la sidebar; pannelli flottanti dentro la card.
- Popup estensioni ancorato a destra della sidebar, mai fuori schermo.

### Vetro: cosa è vero e cosa è simulato

FraBrowser richiede a Windows il backdrop acrylic DWM (attributo 38). Però il paint GDI/GDI+ della chrome è opaco, quindi l'effetto vetro visibile è **simulato a strati traslucidi** (gradienti alpha, highlight, bagliore accent) sopra la palette del tema: non è trasparenza vera sul desktop. Dichiarato perché "trasparente" finto senza dirlo sarebbe una bugia.

### Invariato

Tutte le funzioni, dati, cookie/login, profili, tema personalizzato, account locale, estensioni (incluso il mapping ID profilo 3.5.14 per Free Game Claimer), Shields, updater, Setup e collegamenti. La geometria della shell è una fonte unica (`native/zen_layout_logic.h`, con test) per paint, hit-test, controlli, overlay e bounds WebView2.

Nessun test Windows reale dal lato build: prova aggiornamento, sidebar estesa/compatta, scroll schede, caption/drag/resize/snap, split, fullscreen, pannelli/menu e popup Free Game Claimer.

## Download

- `FraBrowser-Setup.exe` — installer consigliato
- `FraBrowser-Windows.zip` — portable

Exe non firmato: SmartScreen → **Ulteriori informazioni → Esegui comunque**.
