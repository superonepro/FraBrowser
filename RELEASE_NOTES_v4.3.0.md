# FraBrowser 4.3.0 — VERA Material 3 Expressive

Valerio ha confermato che la 4.2.2 si apre, ma la Material Expressive era troppo timida. La 4.3.0 rifà visivamente l'interfaccia in modo evidente e coerente, non solo palette.

## Redesign

- Forme espressive M3: squircle/superellissi, pill, archi tonali interni, badge scallop, linee wavy discrete e blob organici.
- Superfici tonali primary/secondary/tertiary container derivate dall'accento, state layer hover/pressed evidenti.
- Sidebar/navigation rail più larga (276px espansa, 84px compatta), rail tonale con blob organici, profilo scallop, wordmark più forte.
- Schede attive grandi 56px in primary container, indicatore pill morphing, favicon in contenitore squircle, chiusura chiara.
- Address/search pill con leading/trailing tonali squircle; banda EDIT opaca identica, placeholder unico.
- FAB Nuova scheda primario evidente con badge scallop e scorciatoia.
- Nuova scheda hero: forme organiche, arco orologio grande, ricerca pill con leading/trailing, scorciatoie squircle tonali alternate, widget calendario/focus tonali con wavy.
- Menu, pannelli, modali, find, toast, menu scheda, Personalizza e Impostazioni: card tonali grandi raggi, header espressivi, X ovunque.
- Impostazioni: nav pill morphing, card tonali alternate, titoli sezione con badge/wavy, switch M3 con check, checkbox squircle, slider raggi con track/thumb scallop.
- Tipografia con gerarchia più forte e centratura ottica, icone vettoriali.
- Animazioni spring visibili hover/press/entrance/sidebar/overlay; reduced motion rispettato; dirty rect/cache sfondo mantenuti.

## Invariato

Guardie avvio 4.2.1 (layout anti-ricorsione) e 4.2.2 (subclass EDIT/COMBOBOX anti-rientro + refresh differito) preservate integralmente. Funzioni, dati, cookie, login, profili, estensioni, Shields, updater, Setup, icona Task Manager, default opaco, vero Liquid Glass solo opt-in con watchdog e performance invariati.

**Candidata**: avvio e UI da verificare sul Windows vero di Valerio. Prima prova: si apre? Poi Material evidente, X ovunque, placeholder/testo, animazioni/velocità, cookie/login/profili, estensioni Free Game Claimer (popup/toggle/riavvio).

## Download
- `FraBrowser-Setup.exe` — installer consigliato.
- `FraBrowser-Windows.zip` — portable.

SmartScreen può avvisare (exe non firmato): Ulteriori informazioni → Esegui comunque.
