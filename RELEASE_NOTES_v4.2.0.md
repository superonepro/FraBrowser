# FraBrowser 4.2.0 — Material 3 Expressive UI

Valerio ha chiesto Material Expressive: redesign coerente di tutta l’interfaccia, integrando le difese di avvio della candidata 4.1.6.

## Material 3 Expressive

- Superfici tonali chiare azzurro/bianco, palette derivata dall’accento: primary/secondary/tertiary container, surface container, outline variant.
- Sidebar Zen mantenuta come navigation rail Material; schede pill con attiva in primary container ben evidente.
- Barra indirizzi e ricerca Nuova scheda pill; Nuova scheda espressiva con ora/data, ricerca, scorciatoie tonali squircle e widget calendario/focus.
- Menu, pannelli, modali, find, toast, menu scheda, Personalizza e Impostazioni con forme squircle/pill, state layer, hover/press e X di chiusura ovunque.
- Icone vettoriali vere, tipografia leggibile centrata, animazioni spring visibili ma fluide, reduced motion rispettato.
- Niente blocco azzurro, placeholder duplicato, striscia bianca o testo appiccicato: superficie input tonale opaca identica tra pillola ed EDIT nativo.

## Avvio: candidata, non fix confermato

La 4.1.5 pubblicata non si apriva sul Windows di Valerio. La 4.2.0 integra le difese della candidata 4.1.6: niente mutazione selezione dentro WM_PAINT, niente repaint a ogni movimento mouse sul campo vuoto, istanza singola senza finestra che non esce più in silenzio e log di avvio fase per fase in `%LOCALAPPDATA%\FraBrowser\log.txt`. Se non si apre, l’ultima riga “Fase avvio” indica il punto esatto: mandare il log.

Default opaco visibile, vero Liquid Glass solo opt-in con watchdog, funzioni/dati/cookie/login/profili/estensioni/Shields/updater/Setup/icona Task Manager invariati. Cache sfondo e dirty rect mirati preservati.

## Download
- `FraBrowser-Setup.exe` — installer consigliato.
- `FraBrowser-Windows.zip` — portable.

SmartScreen può avvisare (exe non firmato): Ulteriori informazioni → Esegui comunque.
