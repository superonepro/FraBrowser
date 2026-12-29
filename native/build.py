#!/usr/bin/env python3
"""Build FraBrowser 2.1.0 nativo WebView2: genera embedded.h, compila con zig, crea zip."""
import os, subprocess, sys, zipfile, shutil

ROOT = os.path.expanduser('~/workspace/frabrowser')
NATIVE = os.path.join(ROOT, 'native')
ZIG = os.path.expanduser('~/workspace/tools/zig/zig')
OUT_ZIP = os.path.expanduser('~/workspace/your_files/FraBrowser-Windows.zip')
DIST = os.path.join(ROOT, 'dist-native', 'FraBrowser')

def embed(name, path):
    data = open(path, 'rb').read()
    lines = [f'static const unsigned char {name}[] = {{']
    for i in range(0, len(data), 20):
        lines.append(','.join(str(b) for b in data[i:i+20]) + ',')
    lines.append('};')
    lines.append(f'static const size_t {name}Size = {len(data)};')
    return '\n'.join(lines), len(data)

def main():
    parts = ['#pragma once', '#include <cstddef>']
    total = {}
    for name, path in [
        ('kLoaderDll', os.path.join(ROOT, 'webview2/sdk/build/native/x64/WebView2Loader.dll')),
        ('kIndexHtml', os.path.join(NATIVE, 'ui/index.html')),
        ('kNewtabHtml', os.path.join(NATIVE, 'ui/newtab.html')),
        ('kShieldsJs', os.path.join(NATIVE, 'shields.js')),
        ('kBootstrapperExe', os.path.join(NATIVE, 'assets/MicrosoftEdgeWebview2Setup.exe')),
    ]:
        code, size = embed(name, path)
        parts.append(code)
        total[name] = size
    with open(os.path.join(NATIVE, 'embedded.h'), 'w') as f:
        f.write('\n'.join(parts) + '\n')
    print('embedded:', total)

    if os.path.isdir(DIST):
        shutil.rmtree(os.path.dirname(DIST))
    os.makedirs(DIST)
    exe = os.path.join(DIST, 'FraBrowser.exe')
    cmd = [ZIG, 'c++', '-target', 'x86_64-windows-gnu', '-O2', '-std=c++17',
           '-I', NATIVE,
           '-I', os.path.join(ROOT, 'webview2/sdk/build/native/include'),
           os.path.join(NATIVE, 'main.cpp'),
           os.path.join(NATIVE, 'frabrowser.rc'),
           '-o', exe,
           '-lole32', '-lshell32', '-luser32', '-ladvapi32', '-lwinhttp', '-lgdi32', '-lcomctl32',
           '-mwindows', '-static-libgcc', '-static-libstdc++', '-s']
    print(' '.join(cmd))
    r = subprocess.run(cmd, cwd=NATIVE, capture_output=True, text=True)
    sys.stdout.write(r.stdout)
    sys.stderr.write(r.stderr)
    if r.returncode != 0:
        print('BUILD FAILED', r.returncode)
        return 1
    print('exe bytes:', os.path.getsize(exe))

    leggimi = """FraBrowser 2.1.0 (WebView2)

1. Estrai tutto lo zip in una cartella.
2. Apri FraBrowser.exe (exe singolo, niente Chromium incluso: usa il motore
   Edge/WebView2 gia presente in Windows 11; se manca, FraBrowser lo
   scarica e lo installa da solo al primo avvio, con una finestra di
   progresso: serve solo la connessione).
3. Se Windows SmartScreen avvisa: Ulteriori informazioni > Esegui comunque.

Novita 2.1.0: aggiornamenti integrati da GitHub. In Impostazioni >
Informazioni e aggiornamenti puoi controllare, scaricare e installare
le nuove versioni senza scaricare zip a mano: FraBrowser controlla le
release pubbliche github.com/superonepro/FraBrowser, scarica
FraBrowser-Windows.zip, sostituisce l'exe in sicurezza (backup .old
rimosso al riavvio successivo) e si riavvia da solo. Controllo
automatico all'avvio opzionale e disattivabile; non installa mai
senza la tua conferma.
Novita 2.0.4: corretto contenuto schede invisibile (navigazione ok ma
pagina non mostrata, Nuova scheda compresa): UI e ogni scheda hanno ora
un contenitore HWND separato, con z-order esplicito del contenuto attivo
sopra la UI, bounds sotto la toolbar con fallback e log eventi
scheda/bridge in %LOCALAPPDATA%\\FraBrowser\\log.txt.
Novita 2.0.3: corretto avvio WebView2 che falliva con E_INVALIDARG
(0x80070057) anche con runtime presente: l'environment ora si crea
nella forma semplice documentata, senza opzioni COM fatte a mano.
Novita 2.0.2: avvio WebView2 robusto. FraBrowser prova prima a creare
davvero l'environment (niente piu gate sul solo rilevamento versione),
con retry su cartella dati alternativa; se serve installa il runtime con
bootstrapper silent, poi visibile, poi con richiesta amministratore.
Se qualcosa fallisce, l'errore mostra codice e percorso del log:
%LOCALAPPDATA%\\FraBrowser\\log.txt (mandalo a Muse per la diagnosi).
Novita 2.0.1: installazione automatica del runtime WebView2 se manca.
Novita 2.0.0: riscritto senza Electron, sul motore WebView2 di sistema.
Molto piu leggero: con una Nuova scheda dovrebbe stare indicativamente
sui 60-100 MB di RAM invece dei ~166 MB della versione Electron.
Dati, cronologia, preferiti e impostazioni della versione precedente
vengono importati automaticamente al primo avvio.

Tutte le funzioni restano: schede con animazioni, barra indirizzi con
ricerca, cronologia, preferiti, Nuova scheda con saluto e scorciatoie
personalizzabili, Impostazioni (tema, zoom, motore di ricerca, avvio,
homepage, download, privacy, prestazioni) e Shields adblocker stile
Brave con liste EasyList/EasyPrivacy, contatori, whitelist, cosmetic
filtering, fingerprinting base, upgrade HTTPS e blocco invio cookie di
terze parti. Scarto schede inattive dopo 5 minuti (Risparmio memoria).

Scorciatoie: Ctrl+T nuova scheda, Ctrl+W chiudi, Ctrl+L barra indirizzi,
Ctrl+R ricarica, Ctrl+D preferito.

Nota onesta: non e uBlock Origin completo (niente scriptlet avanzati).
I cookie di terze parti non vengono inviati ai siti esterni; WebView2
non permette di rimuovere l'header Set-Cookie dalle risposte, quindi un
tracker potrebbe ancora salvarne uno, ma non lo ricevera indietro.
"""
    with open(os.path.join(DIST, 'LEGGIMI.txt'), 'w') as f:
        f.write(leggimi)

    os.makedirs(os.path.dirname(OUT_ZIP), exist_ok=True)
    with zipfile.ZipFile(OUT_ZIP, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        z.write(exe, 'FraBrowser/FraBrowser.exe')
        z.write(os.path.join(DIST, 'LEGGIMI.txt'), 'FraBrowser/LEGGIMI.txt')
    print('zip bytes:', os.path.getsize(OUT_ZIP))
    with zipfile.ZipFile(OUT_ZIP) as z:
        bad = z.testzip()
        print('zip test:', 'OK' if bad is None else bad)
        for i in z.infolist():
            print(' ', i.filename, i.file_size)
    return 0

if __name__ == '__main__':
    sys.exit(main())
