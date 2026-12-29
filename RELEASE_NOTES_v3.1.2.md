# FraBrowser v3.1.2

## Correzione: dropdown Impostazioni funzionanti

Nella 3.1.1 i menu a tendina delle Impostazioni non si aprivano: Lingua, Tema, Colore accento, Zoom, Motore di ricerca, DNS sicuro e modalità Shields.

Causa: il layout impostava l'altezza di ogni combo nativa a 34 px. Per una combo Win32 `CBS_DROPDOWNLIST`, però, l'altezza della finestra include sia il campo chiuso sia la lista aperta: la lista nasceva alta circa zero e il click non mostrava le voci.

Correzioni:

- **Lista vera per tutti i dropdown**: al click, con F4 o Alt+freccia, la combo viene temporaneamente allargata all'altezza campo + voci (max 8 righe visibili, scroll oltre), poi torna esattamente al campo chiuso quando la lista si chiude o perde il focus. Il layout non la schiaccia più mentre è aperta.
- **Scelte applicate subito e salvate**: lingua (interfaccia tradotta all'istante), tema, colore accento, zoom pagine, motore di ricerca, DNS sicuro (vale dal riavvio, come segnalato) e modalità Shields Standard/Aggressivo, anche dal pannello Shields. La scrittura delle impostazioni parte subito dopo la scelta, senza aspettare il debounce.
- **Focus e colori coerenti**: campo e lista con i colori del tema scuro/chiaro, voci alte 28 px scalate col DPI, larghezza lista almeno 220 px, navigazione da tastiera con Tab, frecce, F4 e Alt+freccia.
- Cookie/login, RAM, velocità UI, menu/pannelli, Shields e updater con conferma invariati rispetto alla 3.1.1.

## Download

`FraBrowser-Windows.zip` (2.499.582 byte): estrai e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `0ca27ff2fa20952d8977f635516ca69f25572a693531d81db806f107c0b48816`
