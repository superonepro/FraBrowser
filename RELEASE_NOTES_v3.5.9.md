## Novità v3.5.9

### EnvOptions corrette: estensioni davvero attive + crash installazione

- **Causa vera dal log**: creazione environment con options sempre `E_INVALIDARG (0x80070057)` immediato, `options=nullptr` funzionante. Non era un processo precedente.
- **Bug**: il getter `TargetCompatibleBrowserVersion` restituiva una **stringa vuota allocata**. L'SDK ufficiale (`WebView2EnvironmentOptions.h`) inizializza sempre una versione valida e per le proprietà non impostate restituisce `nullptr`, mai `""`.
- **Fix EnvOptions SDK-corretti**: interfacce `Options`…`Options8`, target = runtime WebView2 rilevato (mai versione SDK futura), unset = `nullptr`, stringhe vuote normalizzate, BOOL normalizzati, registrazioni schemi custom conservate con AddRef.
- **Ladder immediata**: options complete con argomenti RAM → options minime (estensioni attive, niente `AdditionalBrowserArguments`) → `nullptr`. `E_INVALIDARG` degrada in ~100 ms, niente 5 retry identici e ~8 s di attesa. Processo precedente vero (`ERROR_INVALID_STATE` ecc.): retry stesso modo con estensioni fino a ~45 s. Log con modo e target version per tentativo.
- **Crash installazione da link / click overlay**: job estensione finiti una sola volta (guard atomico), ownership chiara tra download/conferma/estrazione/Add, eccezioni thread worker e click UI catturate e loggate con id azione/input prima dell'esecuzione, HRESULT sincroni di `AddBrowserExtension` gestiti (prima callback mai arrivata = busy per sempre), handler controller fresco nel fallback profilo (niente doppia callback/container distrutto), Huffman incompleto rifiutato senza lettura `symbols[]` fuori range, CRC table constexpr thread-safe, varint protobuf/base64 senza overflow.
- Test puri aggiornati: ladder env, link reale Free Game Claimer, Huffman incompleto, varint overflow; tutti i test `native/tests/*` verdi con ASan/UBSan.

Prova consigliata: aggiorna, riapri e controlla nel log `modo=options complete (RAM)` + `TargetCompatibleBrowserVersion: 159...` senza `0x80070057`; poi Estensioni → incolla il link Free Game Claimer → Installa → conferma permessi → Installate/toolbar, anche dopo riavvio. Se degrada a `options minime`, le estensioni devono comunque partire e il log dice che gli argomenti RAM sono stati isolati.

## Download

- `FraBrowser-Setup.exe` — installer consigliato (cartella automatica, niente admin, dati/cookie conservati)
- `FraBrowser-Windows.zip` — versione portable

Exe non firmato: se SmartScreen avvisa, **Ulteriori informazioni → Esegui comunque**.
