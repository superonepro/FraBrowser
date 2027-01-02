#!/usr/bin/env python3
"""Build FraBrowser 4.0.0 UI Zen-like nativa Win32/GDI+ AA + WebView2 pagine: genera embedded.h, compila con zig, crea zip."""
import base64, os, subprocess, sys, zipfile, shutil

ROOT = os.path.expanduser('~/workspace/frabrowser')
NATIVE = os.path.join(ROOT, 'native')
CAND = os.path.expanduser('~/workspace/your_files')
ZIG = os.path.expanduser('~/workspace/tools/zig/zig')
OUT_ZIP = os.path.join(CAND, 'FraBrowser-Windows.zip')
DIST = os.path.join(ROOT, 'dist', 'FraBrowser')

def embed(name, path):
    data = open(path, 'rb').read()
    lines = [f'static const unsigned char {name}[] = {{']
    for i in range(0, len(data), 20):
        lines.append(','.join(str(b) for b in data[i:i+20]) + ',')
    lines.append('};')
    lines.append(f'static const size_t {name}Size = {len(data)};')
    return '\n'.join(lines), len(data)

def ensure_font_assets():
    # Nel repo (snapshot UTF-8) i font viaggiano in .b64; in locale
    # vengono decodificati una volta in assets/*.ttf.
    for rel in ('frabrowser.ico', 'assets/FraBrowser-logo.png'):
        target = os.path.join(NATIVE, rel)
        if not os.path.exists(target) and os.path.exists(target + '.b64'):
            os.makedirs(os.path.dirname(target), exist_ok=True)
            with open(target + '.b64', 'rb') as f:
                data = base64.b64decode(f.read())
            with open(target, 'wb') as f:
                f.write(data)
    for name in ('Poppins-Regular', 'Poppins-Medium'):
        ttf = os.path.join(NATIVE, 'assets', name + '.ttf')
        b64 = ttf + '.b64'
        if not os.path.exists(ttf) and os.path.exists(b64):
            os.makedirs(os.path.dirname(ttf), exist_ok=True)
            with open(b64, 'rb') as f:
                data = base64.b64decode(f.read())
            with open(ttf, 'wb') as f:
                f.write(data)

def main():
    ensure_font_assets()
    parts = ['#pragma once', '#include <cstddef>']
    total = {}
    for name, path in [
        ('kLoaderDll', os.path.join(ROOT, 'webview2/sdk/build/native/x64/WebView2Loader.dll')),
        ('kShieldsJs', os.path.join(NATIVE, 'shields.js')),
        ('kBootstrapperExe', os.path.join(NATIVE, 'assets/MicrosoftEdgeWebview2Setup.exe')),
        ('kPoppinsRegular', os.path.join(NATIVE, 'assets/Poppins-Regular.ttf')),
        ('kPoppinsMedium', os.path.join(NATIVE, 'assets/Poppins-Medium.ttf')),
    ]:
        code, size = embed(name, path)
        parts.append(code)
        total[name] = size
    with open(os.path.join(NATIVE, 'embedded.h'), 'w') as f:
        f.write('\n'.join(parts) + '\n')
    print('embedded:', total)

    if os.path.isdir(DIST):
        shutil.rmtree(DIST)
    os.makedirs(DIST)
    exe = os.path.join(DIST, 'FraBrowser.exe')
    cmd = [ZIG, 'c++', '-target', 'x86_64-windows-gnu', '-O2', '-std=c++17',
           '-I', NATIVE,
           '-I', os.path.join(ROOT, 'webview2/sdk/build/native/include'),
           os.path.join(NATIVE, 'main.cpp'),
           os.path.join(NATIVE, 'frabrowser.rc'),
           '-o', exe,
           '-lole32', '-luuid', '-lshell32', '-luser32', '-ladvapi32', '-lwinhttp', '-lgdi32', '-lcomctl32', '-lcomdlg32', '-lgdiplus', '-ldwmapi', '-ld3d11', '-ldxgi', '-ldcomp', '-lshlwapi', '-lmsimg32', '-luxtheme', '-lbcrypt',
           '-mwindows', '-static-libgcc', '-static-libstdc++', '-s']
    print(' '.join(cmd))
    r = subprocess.run(cmd, cwd=NATIVE, capture_output=True, text=True)
    sys.stdout.write(r.stdout)
    sys.stderr.write(r.stderr)
    if r.returncode != 0:
        print('BUILD FAILED', r.returncode)
        return 1
    print('exe bytes:', os.path.getsize(exe))

    leggimi = r"""FraBrowser 4.3.3 VERA Material 3 Expressive (candidata: avvio/UI da verificare sul Windows vero)

1. Estrai tutto lo zip in una cartella.
2. Apri FraBrowser.exe (exe singolo, niente Chromium incluso: usa il motore
   Edge/WebView2 gia presente in Windows 11; se manca, FraBrowser lo
   scarica e lo installa da solo alla prima pagina web).
3. Se Windows SmartScreen avvisa: Ulteriori informazioni > Esegui comunque.
   Oppure aggiorna da Impostazioni > Informazioni e aggiornamenti.

Novita 4.3.3: fix Nuova scheda sopra la pagina. Cercando dalla Nuova scheda, titolo e indirizzo diventavano Google ma restava visibile la Nuova scheda: card nativa e card web hanno lo stesso rettangolo e la cache overlay confrontava solo la geometria, quindi la regione piena non diventava mai soli ritagli angolari. Ora la signature overlay include tipo di ogni rettangolo (nativa/web/pannello/menu/modale, anche split) e raggio: cambio tipo ricostruisce regione e invalida. Funzioni/dati/cookie/profili/estensioni/Shields/updater/Setup/icona invariati. Candidata da provare sul Windows vero, non pubblicata.
Novita 4.3.2: menu voci cliccabili (EDIT sfondo nascosti sotto overlay, hit allineato slide, log click), sidebar compatta 84px controlli centrati 48-56px senza overlap/Search tagliato, niente rettangolo fantasma dopo chiusura menu, combo Settings Material tonali, Preview spaziata. Angoli pagina/card curvi in tutti e 4 gli angoli: maschere overlay sopra WebView2 nei ritagli fuori dal rounded-rect di ogni card (anche split), sfondo shell aurora e bordo curvo completo, click passanti agli angoli, regione container aggiornata anche a bounds invariati se raggio/fullscreen cambiano, barra caricamento Material interamente sopra la card con track tonale (niente strisciolina blu sul bordo). Material/spaziatura/menu immediati/X/guardie avvio/funzioni/dati/cookie/profili/estensioni/Shields/updater/Setup/icona/default opaco/vero glass opt-in invariati. Candidata finche Valerio verifica i 4 angoli sul Windows vero.
Novita 4.3.1: spaziatura Material Expressive con respiro (sidebar 292/88, padding/gap maggiori, schede 58+12, scorciatoie Nuova scheda con gap reali, menu/pannelli/Impostazioni piu ariosi) e apertura menu/pannelli immediata: niente UpdateWindow sincrono, primo frame visibile, animazioni 140/180ms, niente LayoutControls per menu, paint rapido senza arco/ombra/velo pesante durante animazione, mouse-up con invalidazione mirata, log Perf apertura menu/pannello. Forme/colori/X/guardie avvio/funzioni/dati/cookie/profili/estensioni/Shields/updater/Setup/icona/default opaco/vero glass opt-in invariati. Candidata finche Valerio prova spaziatura e menu sul Windows vero.
Novita 4.2.2: EMERGENZA AVVIO. Log reale 4.2.1: stack overflow dopo EDIT/COMBOBOX creati, unico frame app EditSubclassProc dopo DefSubclassProc (RVA 0x113200): il controllo nativo rimanda un messaggio sincrono allo stesso EDIT e la subclass rientra in loop. Guardia anti-rientro per (controllo,messaggio) su EDIT e COMBOBOX con bypass alla proc originale della classe e log del messaggio, RefreshComboItems/SyncCombos differiti in coda messaggi dopo ShowWindow invece che sincroni in creazione controlli, log sottofasi refresh e stack crash completo 24 frame. Material Expressive/X/placeholder/funzioni/dati/cookie/login/profili/estensioni/Shields/updater/Setup/icona/default opaco/vero glass opt-in invariati. Candidata finche Valerio la apre sul Windows vero: se non parte, mandare tutto il log.
Novita 4.2.1: EMERGENZA AVVIO. Log reale 4.2.0: stack overflow 0xC00000FD dopo finestra principale creata, prima dei controlli creati; indirizzo simbolizzato in LayoutControls. Guardie anti-ricorsione con profondita e layout differito su LayoutControls/NativeLayoutOverlay/WM_SIZE/paint, stato overlay registrato prima delle chiamate sincrone Win32, niente mutazioni/repaint ricorsivi in WM_PAINT, log fase controlli dettagliato e stack trace RVA nel crash filter, processo residuo con finestra mai visibile segnalato invece di ripristinato alla cieca, mutex abbandonato dopo crash loggato. Material Expressive/X/placeholder/funzioni/dati/cookie/login/profili/estensioni/Shields/updater/Setup/icona/default opaco/vero glass opt-in invariati. Candidata finche Valerio la apre sul Windows vero: se non parte, mandare tutto il log.
Novita 4.2.0: Material 3 Expressive UI su tutta l'interfaccia: superfici tonali chiare azzurro/bianco derivate dall'accento, sidebar Zen/navigation rail Material, schede pill con primary container evidente, barra indirizzi e ricerca pill, Nuova scheda espressiva (ora, ricerca, scorciatoie tonali, widget), menu/pannelli/modali/find/toast/menu scheda/Personalizza/Impostazioni con forme squircle/pill e X ovunque, icone vettoriali, animazioni spring visibili e fluide, hover/press, reduced motion rispettato. Include le difese avvio della candidata 4.1.6 (niente EM_SETSEL in WM_PAINT, niente repaint a ogni mouse sul campo vuoto, istanza singola senza finestra non esce in silenzio, log avvio per fasi): avvio NON ancora confermato sul Windows vero, log decisivo se non si apre. Default opaco, vero glass solo opt-in watchdog, funzioni/dati/cookie/login/profili/estensioni/Shields/updater/Setup/icona invariati.
Novita 4.1.6 candidata (integrata): fix difensivo avvio (niente EM_SETSEL dentro WM_PAINT, niente repaint a ogni movimento mouse sul campo vuoto, istanza singola senza finestra non esce piu in silenzio) + log di avvio per fasi in %LOCALAPPDATA%\FraBrowser\log.txt. X, animazioni, profili/cookie/login/estensioni/Shields invariati. NON ancora provata sul Windows vero.
Novita 4.1.5: barra indirizzi senza grande rettangolo azzurro sul placeholder: selezione residua dopo Ctrl+L/Nuova scheda collassata quando il campo e vuoto, placeholder intero leggibile, testo digitato visibile, selezione intenzionale URL normale. X di chiusura Liquid Glass visibile e funzionante (hit 36px) su menu, pannelli (Shields/sito/cronologia/preferiti/download/estensioni/profili), modali, find, toast, menu scheda e Personalizza, con animazione chiusura; Esc e click fuori restano. Animazioni/perf/icona/default opaco/vero glass opt-in watchdog/funzioni/dati/cookie/estensioni invariati.
Novita 4.1.4: animazioni visibili davvero. Menu/pannelli/find/tab-menu/toast/modali/personalizza ora si muovono nel paint con slide+fade 160-280ms (prima cambiava solo la clip overlay: su Nuova scheda comparivano istantanei), sidebar compatta/espansa slide, entrance Nuova scheda/Impostazioni con stagger scorciatoie/widget, hover pulsanti/schede con crescita/lift, indicatore scheda attiva, tab nuova/chiusa e loading invariati. Dirty rect mirati, cache aurora, reduced motion rispettato, icona/default opaco/vero glass opt-in watchdog/funzioni/dati/cookie/estensioni invariati.
Novita 4.1.3: performance e animazioni fluide. Aurora statica in cache bitmap, GDI+ bilanciato (niente HighQuality su ogni forma), fast-path glass per pulsanti/schede, ombre a 2 strati, niente repaint chrome intera per hover/KickAnim, tick animazione mirato a schede/caption, frame pacing ~60fps con delta clampato. Resa testo/striscia ripristinata pre-4.1.2 (niente tracking extra, banda EDIT arrotondata fusa), icona Task Manager corretta mantenuta. Default opaco visibile, vero glass opt-in watchdog, funzioni/dati/cookie/estensioni invariati.
Novita 4.1.1: EMERGENZA finestra grigia/vuota 4.1.0 corretta.
- Log reale: Probe/Attach DComp ok, paint/click/updater vivi, ma UI
  invisibile sopra acrylic grigio. Causa architetturale: shell
  non-topmost + target DComp su overlay child, figli HWND a tutto
  client che clippano/coprono la visual tree; fallback BitBlt su
  finestra NOREDIRECTION invisibile.
- Ora default = shell opaca funzionante (Liquid Glass simulato
  chiaro), mai finestra vuota. Vero glass solo opt-in esplicito
  --true-glass / FRABROWSER_TRUE_GLASS=1 finche' frame reale non
  verificato: un target topmost su finestra principale, visual
  shell+overlay, fori alpha per pagina WebView2 ed EDIT/combo,
  statistiche alpha/frame nel log, watchdog a 1,8 s con cattura
  locale sidebar (mai salvata): frame assente/grigio uniforme o
  present fallita = relaunch automatico opaco --no-true-glass,
  dati/cookie/profili preservati. Attach fallito: relaunch prima
  di mostrare la finestra.
- Ghost placeholder 4.1.0 resta corretto. Funzioni/dati/cookie/
  profili/estensioni/Shields/updater/Setup invariati.
Novita 4.1.0: VERO Liquid Glass + niente testo duplicato.
- Ghost placeholder corretto alla causa: EM_SETCUEBANNER FALSE non
  rimuoveva il cue nativo (lo mostrava senza focus) e si sommava al
  placeholder nostro sfalsato. Ora cue vuoto su indirizzi/ricerca,
  un solo placeholder centrato.
- Renderer alpha reale: probe D3D11/DirectComposition prima della
  finestra; se ok finestre WS_EX_NOREDIRECTIONBITMAP, swapchain
  composition premultiplied alpha, frame DWM esteso e backdrop
  acrylic: sidebar/caption/gap mostrano desktop sfocato vero.
  Overlay DComp sotto EDIT/combo e sopra pagina: menu/pannelli/
  find/toast/modali traslucidi veri sopra il contenuto.
- Limiti onesti: blur desktop vero da DWM acrylic; pannelli sopra
  pagina traslucidi ma senza blur della pagina (niente backdrop
  sampling WinRT), rifrazione = highlight/bordo speculare, non
  shader di distorsione. EDIT/combo nativi restano opachi.
- Fallback: senza D3D11/DComp finestra opaca classica, niente
  barra nera/duplicati. Funzioni/dati/cookie/profili/estensioni/
  Shields/updater/Setup invariati.
Novita 4.0.2: testo piu basso/centrato, risoluzione/DPI nitida,
interfaccia piu ariosa e completa.
- Testo: baseline ottica abbassata in sidebar, schede, indirizzi,
  caption, Nuova scheda, Impostazioni, menu/pannelli/find/toast/
  modali ed EDIT; niente testo appiccicato sopra.
- DPI: manifest PerMonitorV2 anche nell'exe (prima solo runtime),
  scala UI +8% sopra DPI reale, font piccoli +1px, GDI+ AA/pixel
  offset/compositing/interpolazione alta qualita, favicon 18px
  bicubiche. Niente supersampling 2x totale: 4x pixel su aurora e
  gradienti e ClearType perso su PC debole; scelta dichiarata.
- Layout piu arioso: sidebar 248/72, schede 44px, controlli 42-44px,
  card raggio 24, ricerca Nuova scheda piu grande, scorciatoie e
  widget piu spaziati, etichetta Schede, stati glass coerenti.
- Tema chiaro Liquid Glass, funzioni/dati/cookie/profili/
  estensioni/Shields/updater/Setup invariati. Glass simulato,
  non trasparenza desktop vera; nessun pannello ChatGPT.
Novita 4.0.1: Liquid Glass chiaro azzurro/bianco (riferimento
approvato) + testo allineato + barra nera sparita.
- Tema chiaro applicato una volta per profilo (migrazione
  esplicita, dati/cookie intatti; tema personalizzato rispettato).
  Dopo, la scelta tema in Impostazioni resta sempre tua.
- Barra nera nella sidebar corretta alla causa: il campo
  indirizzi EDIT aveva sfondo diverso dalla pillola glass e
  appariva come rettangolo nero. Ora sfondo EDIT identico alla
  banda centrale della pillola, focus cambia solo il bordo,
  placeholder disegnato e leggibile.
- Testo allineato ovunque: centratura ottica con metriche
  Poppins reali (prima il box riga GDI 1.5-1.76em spostava/
  tagliava il testo in sidebar, caption, Nuova scheda,
  Impostazioni, menu/pannelli/find/toast/modali).
- Liquid Glass ovunque: aurora azzurra/violetta/ciano morbida
  dietro superfici traslucide, highlight speculare superiore,
  bordo luminoso, rifrazione simulata con highlight offset,
  ombre morbide, raggi ampi. Sidebar piu sottile (232/64 px),
  card contenuto raggio 20, split come due card glass.
- Nuova scheda stile riferimento: ora grande, data, ricerca
  pillola con motore, scorciatoie card bianche, widget reali
  calendario mese corrente e timer focus 25 minuti
  (Start/Pausa/Reset, toast a fine timer).
- Onesto sul vetro: DWM acrylic richiesto, ma paint GDI opaco:
  Liquid Glass simulato a strati traslucidi, non trasparenza
  vera sul desktop. Nessun pannello AI/ChatGPT aggiunto.
Novita 4.0.0: rivoluzione UI stile Zen.
- Sidebar verticale sinistra glass: schede verticali con scroll,
  navigazione e barra indirizzi nella sidebar, preferiti verticali,
  estensioni/Shields/cronologia/download/menu in fondo.
- Sidebar compatta solo icone (pulsante in alto o Impostazioni >
  Aspetto > Sidebar compatta), automatica su finestre strette.
- Contenuto web flottante: margini, angoli arrotondati veri
  (regione container), bordo e ombra; pulsanti finestra integrati
  nella striscia sopra la card, drag/resize/snap invariati.
- Pannelli/menu/find/toast/modali glass coerenti, animazioni uguali.
- Onesto sul vetro: DWM acrylic richiesto (attributo 38), ma il
  paint GDI e' opaco, quindi l'effetto glass e' simulato a strati
  traslucidi sopra la palette, non trasparenza vera sul desktop.
- Tutte le funzioni/dati/cookie/profili/estensioni/Shields/updater
  invariati, incluso il mapping ID profilo estensioni 3.5.14.
Novita 3.5.14: ID profilo estensioni mappato davvero.
- WebView2/AddBrowserExtension unpacked senza manifest key assegna
  ID da percorso cartella, diverso da ID Web Store: Free Game
  Claimer mndg... nel profilo e mhian... Ora FraBrowser calcola
  ID-da-percorso (SHA256 UTF-16LE), matcha metadata->profilo,
  salva profileId e usa chrome-extension://profileId/popup.html.
- Fallback nome esatto univoco, auto-riparazione solo se davvero
  assente, metadata repair senza snapshot stale, niente fallback
  profilo principale per profili nominati.
Novita 3.5.13: estensioni/popup/stato riparati + nuovo logo.
- Manifest riletto sempre: popup/opzioni/icona da action,
  browser_action o page_action (MV3/MV2), percorsi normalizzati;
  metadata vecchi riparati e salvati.
- Stato verificato nel profilo non piu sovrascritto da metadata-only
  (bug "installata ma non nel profilo attivo" dopo Add riuscito).
- Toggle/popup da stato non verificato: preparazione profilo,
  lista vera e azione riprovata da sola, niente loop "premi di nuovo".
- Scelta Attiva/Disattiva persistente (desiredEnabled): se WebView2
  disattiva da solo un'estensione desiderata attiva, FraBrowser la
  riattiva una volta per sessione; disattivazione esplicita rispettata.
- Nuovo logo FraBrowser in exe, Setup, collegamenti e taskbar.
Novita 3.5.12: piu' veloce davvero (niente "100x": misure oneste).
- Dal log reale: avvio caldo finestra visibile 152 ms, paint chrome
  ~11 ms, primo paint overlay 78,6 ms. Colli trovati nel codice:
  repaint chrome intera a ogni tick animazione, sfondo Nuova scheda
  ricopiato tutto sotto menu/pannelli, fill a tutto contenuto,
  compositing GDI+ HighQuality su GPU software, allocazioni stringa
  su ogni richiesta web (Shields), prewarm a 1,2 s.
- Ora: chrome ridipinta solo se si muove lei (schede/spinner/pop),
  paint mirati sul dirty rect (hover 42x42 invece di 1280x86 px),
  sfondo Nuova scheda solo area sporca, logo/saluto/ricerca/
  scorciatoie fuori area saltati, ombre con uno strato in meno,
  matching host senza allocazioni (benchmark logico 2,3x),
  prewarm environment a 400 ms, niente enumerazione font a vuoto.
- Funzioni, RAM, cookie/login, estensioni e Shields invariati.
Novita 3.5.11: updater anti-cache e repaint pulito.
- Controllo release con cache-bust univoco, header no-cache e
  WINHTTP_FLAG_REFRESH: niente latest stale dopo una pubblicazione.
- Se redirect latest manca o dice versione <= attuale, controllo
  incrociato pagina release no-cache e tag numerico piu alto.
- Impostazioni: pulsante aggiornamenti cancellato opaco e
  ridisegnato senza alpha hover; niente testo vecchio in ghost.
Novita 3.5.10: niente crash aprendo il menu Estensioni.
- Causa: da Nuova scheda il refresh lista rientrava in se stesso
  all'infinito tramite il profilo temporaneo (stack overflow),
  proprio ora che il motore parte con le estensioni.
- Ora il refresh usa direttamente il profilo temporaneo pronto e
  un guard blocca eventuali rientri ricorsivi; log di apertura.
Novita 3.5.9: EnvOptions corrette, estensioni davvero attive.
- Log reale: options sempre E_INVALIDARG immediato, nullptr ok.
  Causa: TargetCompatibleBrowserVersion vuota allocata dal getter;
  SDK ufficiale inizializza sempre una versione valida e per le
  proprieta non impostate restituisce nullptr, mai stringa vuota.
- EnvOptions complete Options..Options8 come SDK, target = runtime
  rilevato, unset=nullptr, schemi custom conservati.
- Ladder immediata: options complete (RAM) -> options minime
  (estensioni, niente argomenti) -> nullptr. Niente 5 retry
  identici/8 s. Processo precedente vero: retry stesso modo.
- Crash installazione/click: job finiti una sola volta, eccezioni
  thread/UI loggate, HRESULT sincroni AddBrowserExtension gestiti,
  handler controller fresco nel fallback, Huffman/CRC/varint sicuri,
  log id click/input prima dell'azione.
Novita 3.5.8: diagnosi processo precedente (superata dalla 3.5.9).
- Causa trovata: se un processo WebView2 precedente sullo stesso
  profilo era nato senza estensioni (fallback o vecchia versione),
  la creazione environment con AreBrowserExtensionsEnabled=TRUE
  fallisce (ERROR_INVALID_STATE) e il vecchio fallback dopo pochi
  secondi si agganciava proprio a quel processo senza estensioni:
  sessione degradata, installazione impossibile, loop riavvii.
- Ora con estensioni attive si riprova CON options finche' il
  processo precedente non si chiude (fino a ~45 s, UI viva e
  messaggio nel pannello Estensioni); fallback senza options solo
  a budget esaurito o per errori diversi.
- Migrazione una tantum: un "extensions":false salvato dalle
  versioni vecchie (vecchio default) viene riattivato una volta;
  dopo, il toggle in Impostazioni torna a comandare.
- Diagnostica pannello con tentativi motore, fallback ed eventuale
  HRESULT; stato estensioni del motore registrato dal tentativo
  realmente riuscito.
Novita 3.5.7: opzioni sito stile Chrome.
- Pulsante tune/lucchetto a sinistra nella barra indirizzi: pannello
  con connessione HTTPS/HTTP, cookie reali del sito (conteggio ed
  eliminazione con conferma, solo quel sito), permessi Fotocamera,
  Microfono, Notifiche e Posizione (Chiedi/Consenti/Blocca) salvati
  per origine nel profilo WebView2, Shields per il sito e accesso
  alle impostazioni privacy.
- Permessi via ICoreWebView2Profile4 se il runtime li supporta;
  altrimenti il pannello lo dichiara e resta il prompt del sito.
Novita 3.5.6: prima pagina molto piu rapida (prewarm WebView2).
- Il motore WebView2 si precarica in background circa 1,2 s dopo
  l'apertura, oppure appena tocchi barra indirizzi/ricerca: la prima
  navigazione non aspetta piu lo spawn del processo motore.
  Solo environment, nessun renderer/pagina nascosta.
- Tradeoff RAM onesto: a Nuova scheda ferma il processo motore resta
  vivo e usa decine di MB in piu rispetto alla sola UI nativa
  (~5 MB). Disattivabile in Impostazioni > Prestazioni > Precarica
  motore per tornare al lazy totale.
- Avvio UI piu leggero: collegamenti/registrazione predefinito in
  background dopo la finestra, liste Shields dopo il prewarm,
  controllo aggiornamenti a 20 s, log con handle persistente e
  timestamp al millisecondo.
- Cache disco piu capiente (leggera 64 MB, normale 128 MB) e niente
  scarto aggressivo cache: siti gia visitati ripartono dalla cache.
- Log Perf con durate vere: environment richiesta->pronto,
  controller, navigazione completata.
Novita 3.5.5: report bug dalla homepage.
- Pulsante Segnala bug in basso a sinistra nella Nuova scheda:
  pannello tipo/titolo/descrizione, versione FraBrowser/Windows/
  WebView2 incluse automaticamente.
- Invia via email apre il tuo client con report precompilato verso
  musefra@muse.ai (privato, niente GitHub pubblico); FraBrowser non
  invia nulla da solo, premi tu Invia. Alternative: Copia report e
  Salva locale in %LOCALAPPDATA%\FraBrowser\reports.
- Log tecnico escluso di default: incluso solo se spunti la casella
  (ultima parte, percorsi utente redatti).
Novita 3.5.4: updater senza GitHub API (niente HTTP 403 da limite API).
- Controllo via redirect releases/latest e download diretto asset zip;
  fallback pagina release e Setup. Messaggi chiari se rete/asset mancano.
Novita 3.5.3: browser predefinito.
- FraBrowser si registra in Windows (solo utente, niente admin) per
  http, https e file .html/.htm: Setup e ogni avvio aggiornano la
  registrazione col percorso exe corrente.
- Impostazioni > Informazioni e aggiornamenti > Browser
  predefinito: stato rilevato (predefinito / parziale / no) e
  pulsante Imposta predefinito che apre la pagina Windows di
  FraBrowser. Windows chiede la conferma finale li': nessun'app puo'
  impostarsi da sola senza il tuo ok.
- Link cliccati in altre app e file HTML aperti da Esplora file si
  aprono in una nuova scheda, anche se FraBrowser e' gia' aperto.
- Disinstallazione: registrazione rimossa pulita.
Novita 3.5.2: schede con respiro, Impostazioni senza sovrapposizioni,
font geometrico incorporato.
- Schede piu alte/larghe: strip 44px con 8px sopra la scheda
  (niente piu tab contro il soffitto), larghezza max 248px.
- Impostazioni: colonna 760px, sidebar solo sopra 1080px, righe
  piu alte (64-88px) e descrizioni separate dalle etichette:
  niente testi sovrapposti anche con descrizioni su due righe.
- Font: BuilderSans e' licenziato da Roblox solo per contenuti
  Roblox, quindi non e' incorporabile legalmente in FraBrowser.
  Fallback dichiarato e incorporato nell'exe: Poppins Regular/
  Medium (SIL Open Font License 1.1, vedi LICENSE-Poppins.txt),
  registrato in memoria per il solo processo; se fallisce,
  fallback Segoe UI.
Novita 3.5.1: proporzioni Chrome e Impostazioni rifatte.
- Chrome compatto: schede 36px, toolbar 42px, omnibox 30px.
- Impostazioni stile Chrome con sidebar cliccabile.
- Niente striscia nera nella ricerca centrale.
Novita 3.5.0: UI rifatta in stile Chrome moderno.
- Palette Chrome scura neutra non blu (#202124/#35363a/#292a2d),
  schede con spalle concave fuse nella toolbar, omnibox piatta
  32px raggio 16, menu raggio 8, Nuova scheda piatta con ricerca
  pillola e scorciatoie circolari, Impostazioni card raggio 12.
- Icone vettoriali AA DPI, animazioni e tutte le funzioni,
  profili, cookie, estensioni, Shields, Setup e updater invariati.
Novita 3.4.12: cartella Setup automatica.
- Niente scelta percorso/Sfoglia: Setup installa automaticamente in
  %LOCALAPPDATA%\Programs\FraBrowser e mostra il percorso solo come
  informazione. Restano opzioni Start/Desktop/avvia al termine.
- Bottoni/checkbox custom sempre visibili, dati/cookie invariati.
- Setup DPI-aware PerMonitorV2 (manifest + runtime): niente piu
  finestra sfocata/bitmap-stretch a scalatura Windows >100%, font
  Segoe UI e icona alta risoluzione ridisegnati al DPI reale,
  anche spostando la finestra su un altro monitor.
- Layout responsive ancorato alla finestra: Avanti/Installa/Fine,
  Indietro e Annulla sempre visibili in basso, finestra
  ridimensionabile con dimensione minima, testo di benvenuto non
  piu tagliato. Prima i bottoni potevano finire fuori/clippati.
- Funzioni, dati, cookie e collegamenti invariati.
Novita 3.4.8: Setup wizard + collegamenti senza .exe.
- Nuovo FraBrowser-Setup.exe: wizard moderno, cartella automatica
  per-utente, niente admin, collegamenti Start/Desktop,
  avvio al termine e disinstallazione da Impostazioni di Windows.
  Aggiornamento senza perdere dati/cookie/impostazioni.
- Collegamento chiamato FraBrowser (mai FraBrowser.exe) in Start e
  sul Desktop, aggiornato a ogni avvio senza doppioni; disattivabile
  in Impostazioni > Informazioni e aggiornamenti.
- La versione portable in zip resta disponibile.
Novita 3.4.7: niente falso installer WebView2 alla ricerca.
- Se il runtime WebView2 e' gia' presente, FraBrowser non avvia piu'
  l'installer Microsoft e non nasconde la finestra quando la prima
  creazione environment fallisce (profilo/processo precedente ancora
  in chiusura). Retry brevi con UI viva sullo stesso profilo/cookie,
  poi fallback senza options per sbloccare ricerca e pagine.
- Installer solo se il runtime non viene davvero rilevato.
Novita 3.4.6: estensioni che si installano davvero + icone toolbar.
- Fix loop riavvio: da Nuova scheda il motore WebView2 non e' ancora
  partito, quindi Installa non chiede piu' il riavvio a vuoto.
  Estensioni attive di default; se un riavvio serve davvero, la
  richiesta viene salvata e l'installazione riparte da sola dopo.
- Retry environment con options (il vecchio processo browser senza
  estensioni non blocca piu' quello nuovo), diagnostica visibile
  nel pannello Estensioni con Apri log / Copia diagnostica.
- Icone estensioni in toolbar con pin (Fissa/Stacca nel pannello),
  pulsante overflow puzzle, click = popup in finestra dedicata o
  pagina opzioni. Badge numerici: WebView2 non li espone, niente
  conteggi finti (solo punto di stato e tooltip col nome).
Novita 3.4.5: testo barre normale e visibile.
- Barra indirizzi sopra e ricerca centrale Nuova scheda: font
  Segoe UI 15px dedicato, striscia EDIT centrata e generosa,
  niente EM_SETRECTNP (nella 3.4.4 il testo poteva risultare
  microscopico in alto a sinistra). Posizione reale del campo
  verificata e riparata a ogni layout/focus; click su tutta la
  pillola, focus, digitazione e Invio invariati.
Novita 3.4.4: testo barre centrato davvero.
- Barra indirizzi sopra e ricerca centrale Nuova scheda: testo,
  caret e placeholder centrati verticalmente e visibili. La 3.4.3
  usava EM_SETRECTNP, che su Windows reale non centra un EDIT
  single-line: testo talmente in alto da non vedersi. Ora EDIT alto
  una riga centrato nella pillola, click su tutta la pillola via
  hit genitore, focus/Invio invariati.
Novita 3.4.3: barre di ricerca funzionanti.
- Barra indirizzi sopra e ricerca centrale Nuova scheda: click su
  tutta la pillola, focus verificato con retry, digitazione e Invio
  per cercare/navigare. Prima l'EDIT era una striscia centrale e il
  click poteva cadere sul genitore; focus verificato con retry.
- Hit ricerca Nuova scheda deterministico dalla geometria, niente
  focus alla cornice prima del campo (WebView2 poteva rubarlo).
- Centratura, profili, tema, account, RAM, velocita e cookie/login
  invariati.
Novita 3.4.2: niente rettangolo fantasma sotto il menu.
- Il tick finale dell'animazione di apertura ora espone e ridipinge
  tutta l'area del menu (prima bordo/ombra/fondo potevano restare
  tagliati con i pixel vecchi sotto, es. bagliore Nuova scheda).
- Regione overlay e invalidazioni con margine pieno per l'ombra
  (menu/pannelli/toast/Personalizza), aree appena esposte
  invalidate subito al cambio regione.
- Profili, tema personalizzato, account locale, RAM, velocita e
  cookie/login invariati.
Novita 3.4.1: pannelli mai sovrapposti.
- Un solo pannello alla volta: aprire menu/Estensioni/Shields chiude
  subito gli altri, cambio diretto con repaint completo del pannello
  (prima Shields ed Estensioni potevano restare disegnati insieme,
  con testo tagliato). Controlli nativi del pannello precedente
  (combo Shields, campi Estensioni) nascosti in sincrono.
- Campi di testo piu leggibili (sfondo non quasi nero, placeholder
  ridisegnato alla comparsa), clip liste corretto.
- Profili, tema personalizzato, account locale, RAM, velocita e
  cookie/login invariati.
Novita 3.4.0: profili, tema personalizzato, account locale.
- Testo/caret/placeholder centrati verticalmente in tutti i campi:
  ricerca Nuova scheda, barra indirizzi, estensioni, Impostazioni,
  Trova in pagina e finestre modali.
- Impostazioni ottimizzate: niente ombre costose, layout in cache,
  repaint solo area sporca/colonna e controlli posizionati in batch.
- Piu profili nominati con avatar/colore (pulsante profilo o
  Ctrl+Shift+M): crea, cambia, modifica ed elimina. Cookie/login,
  cronologia, preferiti, sessione, impostazioni, tema, Shields,
  scorciatoie ed estensioni separati per profilo. Il profilo
  principale esistente e i suoi cookie/login vengono migrati senza
  spostare la cartella WebView2; un eventuale Profilo 2 diventa un
  profilo vero.
- Tema personalizzato per profilo: preset, colori sfondo/superficie/
  testo/accento, colori e sfondo Nuova scheda (gradiente, tinta
  unita, bagliori, punti, minimo), raggi angoli, densita e anteprima
  live in Impostazioni.
- Account locale FraBrowser per profilo: nome utente/password con
  hash PBKDF2-HMAC-SHA256 salato (600.000 iterazioni), blocco/sblocco
  profilo, cambio password e codice di recupero mostrato una volta
  (salvato solo come hash). Onesto: nessun server cloud, quindi
  niente recupero via email; senza password e codice l'account
  locale non si recupera da FraBrowser. Il blocco non cifra i file
  WebView2 sul disco.
- Export/import profilo JSON: dati e tema, senza cookie/login e
  senza hash password/codice. L'export completo dei dati include
  invece gli hash degli account locali: conservalo in privato.
- Estensioni: installazione anche da Nuova scheda/Impostazioni senza
  pagina web aperta, feedback sempre visibile per preparazione,
  download, successo ed errore, log dettagliato. Toast OK sempre
  cliccabile e sopra Personalizza, senza flicker dietro.
Novita 3.3.1: UI moderna pulita, niente blob.
- Corretta la 3.3.0: GDI+ non si avviava (SuppressBackgroundThread
  senza hook), quindi alpha ignorata = ombre blob neri enormi e
  ellissi assenti (logo globo ridotto a due linee). Ora startup
  GDI+ corretto e verificato, ombre sottili stile Chrome, logo
  globo completo, icone proporzionate (ricerca Nuova scheda
  leggibile), fallback GDI mai nero pieno e icone mai vuote.
- Anti-aliasing, tema scuro neutro non blu, RAM, velocita',
  funzioni, cookie/login, lingua ed estensioni invariati.
Novita 3.2.1: ricerca estensioni nel pannello.
- Menu > Estensioni: campo Cerca nel Chrome Web Store con risultati
  (icona, nome, descrizione, valutazione e utenti quando la pagina
  ufficiale li espone), tocca un risultato per installarlo con la
  conferma permessi 3.2.0, pulsante Pagina per la scheda store e
  schede Risultati/Installate. Google non offre un'API pubblica di
  ricerca: FraBrowser legge la pagina di ricerca ufficiale; se il
  formato cambia, lo dice e offre Apri ricerca nel Web Store.
Novita 3.2.0: estensioni dal Chrome Web Store.
- Menu > Estensioni: incolla il link di una pagina del Chrome Web
  Store o l'ID (32 caratteri) e premi Installa; su una pagina del
  Web Store compare anche "Installa da questa pagina". FraBrowser
  scarica il CRX ufficiale da Google (solo HTTPS), verifica ID e
  manifest, mostra permessi e accesso ai siti e installa solo dopo
  la tua conferma. Aggiorna/Rimuovi/Attiva/Disattiva dal pannello;
  restano anche le cartelle con manifest.json.
- Serve attivare le estensioni in Impostazioni e riavviare. Dalla
  3.4.0 non serve piu una pagina web aperta per installare. Limiti onesti: niente aggiornamenti automatici
  (premi Aggiorna), il pulsante/popup dell'estensione puo' non avere
  un punto di accesso in FraBrowser/WebView2, non tutte le API
  Chrome sono supportate e alcune estensioni possono non funzionare.
Novita 3.1.2: dropdown Impostazioni funzionanti.
- Lingua, Tema, Colore accento, Zoom, Motore di ricerca, DNS sicuro
  e modalita Shields: la lista si apre, la scelta si applica subito
  e resta salvata. Prima l'altezza combo includeva la lista e la
  lista nasceva alta circa zero.
Novita 3.1.1: cambio lingua, inglese di default.
- Impostazioni > Aspetto > Lingua: English (default nuovi utenti),
  Italiano, Espanol, Francais, Deutsch, Portugues. Scelta salvata,
  interfaccia tradotta subito; chi aggiorna dalla 3.1.0 resta in
  italiano finche non cambia (dati e cookie intatti).
Novita 3.1.0: un botto di funzioni.
- Schede: duplica, chiudi altre/a destra, riapri chiusa (Ctrl+Shift+T),
  fissa, silenzia, gruppi a colori, split view, incognito (Ctrl+Shift+N),
  menu tasto destro sulla scheda.
- Pagina: trova (Ctrl+F), stampa (Ctrl+P), salva PDF (Ctrl+S), salva HTML,
  screenshot, modalita lettura, traduci, video PiP, copia indirizzo, sorgente.
- Gestore download (Ctrl+J) con pausa/riprendi/annulla/apri.
- Barra dei preferiti (Ctrl+Shift+B), temi accento, forza tema scuro siti.
- Motore di ricerca personalizzato, DNS sicuro (Cloudflare/Google/Quad9),
  prevenzione tracciamento avanzata, autofill e salvataggio password.
- Estensioni da cartella con manifest.json (attiva in Impostazioni,
  riavvio richiesto). Dal 3.2.1 anche Chrome Web Store.
- Esporta/importa dati per sincronizzare senza account.
- Scorciatoie: Ctrl+Tab, Ctrl+1..8, Ctrl+J/H/F/P/S, F11, F12.
Cookie/login, updater, RAM e velocita UI come 3.0.7.
"""
    with open(os.path.join(DIST, 'LEGGIMI.txt'), 'w') as f:
        f.write(leggimi)
    shutil.copyfile(os.path.join(NATIVE, 'assets', 'LICENSE-Poppins.txt'),
                    os.path.join(DIST, 'LICENSE-Poppins.txt'))

    os.makedirs(os.path.dirname(OUT_ZIP), exist_ok=True)
    with zipfile.ZipFile(OUT_ZIP, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        z.write(exe, 'FraBrowser/FraBrowser.exe')
        z.write(os.path.join(DIST, 'LEGGIMI.txt'), 'FraBrowser/LEGGIMI.txt')
        z.write(os.path.join(DIST, 'LICENSE-Poppins.txt'),
                'FraBrowser/LICENSE-Poppins.txt')
    print('zip bytes:', os.path.getsize(OUT_ZIP))

    # Setup wizard con payload incorporato (exe + LEGGIMI appena creati).
    payload_parts = ['#pragma once', '#include <cstddef>']
    for name, path in [
        ('kFraBrowserExe', exe),
        ('kLeggimiTxt', os.path.join(DIST, 'LEGGIMI.txt')),
    ]:
        code, size = embed(name, path)
        payload_parts.append(code)
        print('setup payload', name, size)
    with open(os.path.join(NATIVE, 'setup_payload.h'), 'w') as f:
        f.write('\n'.join(payload_parts) + '\n')
    setup_exe = os.path.join(CAND, 'FraBrowser-Setup.exe')
    os.makedirs(os.path.dirname(setup_exe), exist_ok=True)
    cmd = [ZIG, 'c++', '-target', 'x86_64-windows-gnu', '-O2', '-std=c++17',
           '-I', NATIVE,
           os.path.join(NATIVE, 'setup.cpp'),
           os.path.join(NATIVE, 'setup.rc'),
           '-o', setup_exe,
           '-lole32', '-luuid', '-lshell32', '-luser32', '-ladvapi32',
           '-lgdi32', '-lcomctl32',
           '-mwindows', '-static-libgcc', '-static-libstdc++', '-s']
    print(' '.join(cmd))
    r = subprocess.run(cmd, cwd=NATIVE, capture_output=True, text=True)
    sys.stdout.write(r.stdout)
    sys.stderr.write(r.stderr)
    if r.returncode != 0:
        print('SETUP BUILD FAILED', r.returncode)
        return 1
    print('setup bytes:', os.path.getsize(setup_exe))
    with zipfile.ZipFile(OUT_ZIP) as z:
        bad = z.testzip()
        print('zip test:', 'OK' if bad is None else bad)
        for i in z.infolist():
            print(' ', i.filename, i.file_size)
    return 0

if __name__ == '__main__':
    sys.exit(main())
