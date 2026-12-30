## Novità v3.5.10

### Niente crash aprendo il menu Estensioni

- **Causa dal log**: motore con estensioni attivo, click `menu-extensions`, controller profilo temporaneo pronto, poi crash senza altri log.
- Da Nuova scheda, il callback del profilo temporaneo richiamava `RefreshExtensions`, che non vedeva quel profilo in `CurrentExtContext` e rientrava in `WithExtProfile`; callback sincrono infinito → **stack overflow**.
- **Fix**: il refresh usa direttamente il profilo temporaneo pronto dello stesso profilo utente; guard anti-ricorsione con log; logica pura in `native/ext_refresh_logic.h` con test.
- Lifetime lista: il callback `GetBrowserExtensions` trattiene il profilo COM fino a enumerazione finita; conteggio cappato, log richiesta/callback/HRESULT sincrono e apertura pannello da menu/puzzle.
- Paint pannello: altezza contenuto cappata contro overflow con liste enormi/corrotte.

Prova: aggiorna, apri menu → Estensioni da Nuova scheda: pannello visibile, log con apertura, richiesta e callback lista; poi installa Free Game Claimer dal link.

## Download

- `FraBrowser-Setup.exe` — installer consigliato (cartella automatica, niente admin, dati/cookie conservati)
- `FraBrowser-Windows.zip` — versione portable

Exe non firmato: se SmartScreen avvisa, **Ulteriori informazioni → Esegui comunque**.
