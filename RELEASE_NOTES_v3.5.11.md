## Novità v3.5.11

### Updater anti-cache: niente latest stale

- **Problema**: dopo la pubblicazione di v3.5.10, l'updater diceva ancora `GitHub latest v3.5.9`.
- Controllo `releases/latest` con **cache-bust univoco** a ogni tentativo, header `Cache-Control: no-cache, no-store, max-age=0` + `Pragma: no-cache` e flag WinHTTP `WINHTTP_FLAG_REFRESH` (reload, niente cache WinHTTP).
- **Controllo incrociato**: se il redirect manca oppure dice una versione ≤ attuale, FraBrowser legge anche la pagina release con cache-bust/no-cache e prende il tag numerico più alto. Un redirect stale non nasconde più la release nuova.
- Anche HEAD e download di zip/Setup sono cache-bust/no-cache; logica pura in `native/updater_logic.h` con test dedicato.

### Repaint pulito stato aggiornamenti

- In Impostazioni il pulsante viene cancellato **opaco** e ridisegnato senza alpha hover; allo stato updater repaint completo immediato.
- Niente più testo `Controllo…` in ghost sovrapposto a `Controlla aggiornamenti`; spazio testo stato responsive quando compare anche `Scarica e installa`.

Prova: installa/aggiorna a 3.5.11 (da Setup se l'updater vecchio è stale), poi Impostazioni → Controlla aggiornamenti: deve dire latest v3.5.11, label pulita senza sovrapposizioni, cookie/login intatti.

## Download

- `FraBrowser-Setup.exe` — installer consigliato (cartella automatica, niente admin, dati/cookie conservati)
- `FraBrowser-Windows.zip` — versione portable

Exe non firmato: se SmartScreen avvisa, **Ulteriori informazioni → Esegui comunque**.
