// FraBrowser Shields preload: cosmetic filtering + riduzione fingerprinting.
// Gira prima degli script della pagina (contextIsolation=no sulla webview).
(function(){
 try{
  if(!/^https?:$/.test(location.protocol))return;
  const cfg=__FB_CONFIG__;
  if(!cfg)return;
  const host=location.hostname.toLowerCase();
  if(host==='frabrowser.local')return;
  if((cfg.whitelist||[]).some(w=>host===w||host.endsWith('.'+w)))return;
  if(cfg.forceDark){
   const injectDark=()=>{
    try{
     if(document.getElementById('frabrowser-force-dark'))return;
     const st=document.createElement('style');
     st.id='frabrowser-force-dark';
     st.textContent='html{filter:invert(1) hue-rotate(180deg)!important;background:#111!important}'+
      'img,video,canvas,picture,iframe{filter:invert(1) hue-rotate(180deg)!important}';
     (document.head||document.documentElement).appendChild(st);
    }catch(e){}
   };
   injectDark();
   document.addEventListener('DOMContentLoaded',injectDark);
  }
  if(!cfg.enabled)return;
  const isYouTube=/(^|\.)youtube\.com$/.test(host)||host==='youtu.be';

  /* --- Cosmetic filtering: solo contenitori pubblicitari specifici --- */
  if(cfg.cosmetic){
   // Niente selettori a sottostringa libera tipo [id*="ad-container"]:
   // colpiscono anche #masthead-container di YouTube ("masthe-AD-CONTAINER"),
   // nascondendo logo, ricerca e profilo. Qui solo classi/id interi o
   // prefissi/suffissi delimitati da trattino.
   const base=[
    'ins.adsbygoogle','.adsbygoogle','[id^="google_ads_"]','[id^="div-gpt-ad-"]',
    '.ad-container','.ads-container','#ad-container','[id^="ad-container-"]',
    '.advertisement','.advertisements','#advertisement','.ad-banner','.ads-banner','#ad-banner',
    '.banner-ad','.ad-slot','.adslot','[id^="ad-slot-"]','.sponsored-content',
    '.sponsored-post','.sponsored-ad','[data-ad-slot]','[data-ad-client]',
    '.taboola','.outbrain','[id^="taboola-"]','[class^="trc_"]','.mgid','.revcontent',
    '.ad-wrapper','#ad-wrapper','[id^="ad-wrapper-"]','.dfp-ad','.gpt-ad','amp-ad',
    'iframe[src*="doubleclick.net"]','iframe[src*="googlesyndication.com"]',
    'iframe[src*="amazon-adsystem.com"]','iframe[id^="google_ads_"]',
    '.ad-placeholder','#ad-placeholder','.sticky-ad','.ad-sticky'
   ];
   // Annunci YouTube veri, senza toccare masthead/logo/ricerca/avatar.
   const youtube=[
    'ytd-ad-slot-renderer','ytd-in-feed-ad-layout-renderer',
    'ytd-promoted-video-renderer','ytd-promoted-sparkles-web-renderer',
    'ytd-display-ad-renderer','ytd-companion-slot-renderer',
    'ytd-action-companion-ad-renderer','ytd-primetime-promo-renderer',
    '#masthead-ad','#player-ads','#companion','ytd-banner-promo-renderer',
    'ytd-statement-banner-renderer','ytd-brand-video-shelf-renderer',
    'ytd-brand-video-singleton-renderer','yt-about-this-ad-renderer',
    '.ytp-ad-overlay-container','.ytp-ad-overlay-slot',
    '.ytp-ad-overlay-image','.ytp-ad-player-overlay-instream-info',
    '.ytp-ad-player-overlay-layout__player-card-container',
    '.ytp-ad-player-overlay-flyout-cta','.ytp-ad-text-overlay',
    '.ytp-ad-image-overlay','.ytp-ad-action-interstitial',
    '.ytp-ad-action-interstitial-slot',
    '.ytp-ad-action-interstitial-background-container',
    '.ytp-video-interstitial-buttoned-centered-layout__content',
    '.ytp-ad-preview-text','.ytp-ad-preview-slot','.ytp-ad-badge',
    '.ytp-ad-simple-ad-badge','.ytp-ad-duration-remaining',
    '.ytp-ad-visit-advertiser-link','.ytp-ad-info-dialog-container'
   ];
   const aggressive=[
    '.banner-ad-container','.promo-box','.newsletter-modal','.cookie-wall'
   ];
   const sels=base.concat(isYouTube?youtube:[]).concat(cfg.aggressive?aggressive:[]);
   // Collassa anche il contenitore: nascondere solo lo slot annuncio lascia
   // il box grigio vuoto con bordo/min-height (visto su YouTube: rich item
   // che contiene ytd-ad-slot-renderer). :has() e supportato da Chromium.
   const ytContainers=isYouTube?[
    'ytd-rich-item-renderer:has(> #content > ytd-ad-slot-renderer)',
    'ytd-rich-item-renderer:has(ytd-ad-slot-renderer)',
    'ytd-rich-item-renderer:has(ytd-in-feed-ad-layout-renderer)',
    'ytd-rich-item-renderer:has(ytd-promoted-video-renderer)',
    'ytd-rich-item-renderer:has(ytd-display-ad-renderer)',
    '#contents > ytd-ad-slot-renderer','#contents > ytd-in-feed-ad-layout-renderer'
   ]:[];
   const hide='{display:none!important;visibility:hidden!important;height:0!important;min-height:0!important;max-height:0!important;margin:0!important;padding:0!important;border:0!important;outline:0!important;box-shadow:none!important;background:transparent!important}';
   let css=sels.concat(ytContainers).join(',')+hide;
   css+='.fb-shields-collapsed'+hide;
   if(isYouTube){
    // Eccezioni esplicite: header e controlli core sempre visibili.
    css+='#masthead-container,ytd-masthead,#container.ytd-masthead,#start.ytd-masthead,#center.ytd-masthead,#end.ytd-masthead,#logo,ytd-topbar-logo-renderer,ytd-searchbox,#search-form,#search-icon-legacy,#voice-search-button,#avatar-btn,ytd-notification-topbar-button-renderer,ytd-topbar-menu-button-renderer{visibility:visible!important;height:auto!important;min-height:0!important}';
    css+='#masthead-container,ytd-masthead{display:block!important}';
   }
   const inject=()=>{
    try{
     const st=document.createElement('style');
     st.id='frabrowser-shields-cosmetic';
     st.textContent=css;
     (document.head||document.documentElement).appendChild(st);
    }catch(e){}
   };
   if(document.head||document.documentElement)inject();
   document.addEventListener('DOMContentLoaded',()=>{
    if(!document.getElementById('frabrowser-shields-cosmetic'))inject();
   });

   /* Collasso contenitori vuoti: slot caricati dopo (scroll infinito
      YouTube) o wrapper generici che restano come box grigio con bordo.
      Si sale solo a contenitori noti e si nasconde solo se dentro non
      resta contenuto visibile reale. Mai header/masthead. */
   const adSel=sels.join(',');
   const containerSel=[
    'ytd-rich-item-renderer','ytd-rich-section-renderer',
    'ytd-item-section-renderer','ytd-compact-video-renderer',
    '.ad-container','.ads-container','.ad-wrapper','.ad-slot','.adslot',
    '.advertisement','.ad-banner','.banner-ad','.sponsored-content',
    '[data-ad-slot]','[data-ad-client]','ins.adsbygoogle'
   ].join(',');
   const neverHide='#masthead-container,ytd-masthead,header,[role="banner"],nav,main,#content,#contents,#primary,#secondary,#player,#movie_player';
   // 3.0.2: niente cloneNode/querySelectorAll su tutta YouTube a ogni
   // mutazione (heap renderer enorme). Solo nodi aggiunti, walk limitata.
   const hasRealContent=el=>{
    try{
     let seen=0;
     const walker=document.createTreeWalker(el,NodeFilter.SHOW_ELEMENT|NodeFilter.SHOW_TEXT);
     let node;
     while((node=walker.nextNode())&&seen++<220){
      if(node.nodeType===3){
       if((node.textContent||'').replace(/\s+/g,' ').trim().length>2&&
          !(node.parentElement&&node.parentElement.closest(adSel)))return true;
       continue;
      }
      if(node!==el&&node.matches&&node.matches(adSel)){walker.currentNode=node;continue}
      if(node.matches&&node.matches('img,video,canvas,svg,a[href],button,input,textarea,select,iframe[src]')&&
         !node.closest(adSel))return true;
     }
     return false;
    }catch(e){return true}
   };
   const collapseFrom=roots=>{
    try{
     const ads=new Set();
     roots.forEach(root=>{
      if(!root||root.nodeType!==1)return;
      if(root.matches&&root.matches(adSel))ads.add(root);
      if(root.querySelectorAll)root.querySelectorAll(adSel).forEach(ad=>ads.add(ad));
     });
     ads.forEach(ad=>{
      let el=ad.parentElement,depth=0;
      while(el&&depth<4){
       if(el.matches&&el.matches(containerSel)&&!el.matches(neverHide)&&
          !el.classList.contains('fb-shields-collapsed')&&!hasRealContent(el))
        el.classList.add('fb-shields-collapsed');
       el=el.parentElement;depth++;
      }
     });
    }catch(e){}
   };
   let collapseTimer=0,pendingRoots=[];
   const scheduleCollapse=root=>{
    if(root&&root.nodeType===1&&pendingRoots.length<200)pendingRoots.push(root);
    if(collapseTimer)return;
    collapseTimer=setTimeout(()=>{
     collapseTimer=0;
     const roots=pendingRoots.length?pendingRoots:[document.body||document.documentElement];
     pendingRoots=[];
     collapseFrom(roots);
    },350);
   };
   const startObserver=()=>{
    try{
     collapseFrom([document.body||document.documentElement]);
     const root=document.body||document.documentElement;
     if(!root||!window.MutationObserver)return;
     new MutationObserver(muts=>{
      for(const m of muts)
       if(m.addedNodes)for(const n of m.addedNodes)
        if(n.nodeType===1)scheduleCollapse(n);
     }).observe(root,{childList:true,subtree:true});
    }catch(e){}
   };
   if(document.readyState==='loading')
    document.addEventListener('DOMContentLoaded',startObserver);
   else startObserver();
   // YouTube SPA: navigazioni interne senza ricaricare la pagina.
   document.addEventListener('yt-navigate-finish',()=>scheduleCollapse(document.body));
   window.addEventListener('load',()=>scheduleCollapse(document.body));
  }


  /* --- YouTube pre/mid-roll: rileva annuncio nel player, nascondi
     overlay nome/foto/CTA (CSS sopra, senza nascondere il contenitore
     che contiene Salta), clicca Salta appena e' davvero disponibile,
     mute+16x finche' non e' skippabile, poi ripristina volume/rate/
     mute originali. Gli annunci video YouTube sono first-party
     (googlevideo.com, stesso dominio del video vero): bloccarli a
     livello rete romperebbe la riproduzione, quindi si agisce sul
     player. Limite onesto: se YouTube cambia classi o impone un
     annuncio non skippabile, lo si attraversa muto/accelerato, non
     sparisce istantaneamente. --- */
  if(isYouTube){
   let saved=null,savedVideo=null,adEndSince=0,lastSeek=0,lastClick=0;
   let observedPlayer=null,observer=null,scheduled=false;
   const skipSel='.ytp-skip-ad-button,.ytp-ad-skip-button,'+
    '.ytp-ad-skip-button-modern,.ytp-ad-skip-button-container button,'+
    '.ytp-ad-skip-button-container [role="button"]';
   const adMarkerSel='.ytp-ad-player-overlay-layout__player-card-container,'+
    '.ytp-ad-player-overlay-instream-info,.ytp-ad-preview-container,'+
    '.ytp-ad-preview-slot,.ytp-ad-action-interstitial-slot';
   const visible=el=>{
    try{
     if(!el||el.disabled||el.getAttribute('aria-disabled')==='true')
      return false;
     const r=el.getBoundingClientRect();
     if(r.width<2||r.height<2)return false;
     const cs=getComputedStyle(el);
     return cs.display!=='none'&&cs.visibility!=='hidden'&&
      parseFloat(cs.opacity||'1')>0.05;
    }catch(e){return false}
   };
   const findSkip=player=>{
    const seen=new Set(),out=[];
    player.querySelectorAll(skipSel).forEach(b=>{
     if(!seen.has(b)){seen.add(b);out.push(b)}
    });
    // Fallback lingua/classi nuove: pulsante Salta/Skip nel player.
    // Testo stretto per non colpire "Salta intro" o altri controlli.
    player.querySelectorAll('button,[role="button"]').forEach(b=>{
     if(seen.has(b))return;
     const label=((b.getAttribute('aria-label')||'')+' '+
      (b.textContent||'')).replace(/\s+/g,' ').trim().toLowerCase();
     if(/^(salta|skip)( annuncio| annunci| ad| ads)?\b/.test(label)||
        /\b(salta annuncio|salta gli annunci|skip ad|skip ads)\b/.test(label)){
      seen.add(b);out.push(b);
     }
    });
    return out.filter(visible);
   };
   const restore=()=>{
    if(saved&&savedVideo){
     try{
      savedVideo.muted=saved.muted;
      savedVideo.volume=saved.volume;
      savedVideo.playbackRate=saved.rate||1;
     }catch(e){}
    }
    saved=null;savedVideo=null;adEndSince=0;
   };
   const handleAd=()=>{
    scheduled=false;
    try{
     const player=document.getElementById('movie_player')||
      document.querySelector('.html5-video-player');
     if(!player){if(saved)restore();return}
     bindObserver(player);
     const video=player.querySelector('video');
     const skipButtons=findSkip(player);
     const marker=player.querySelector(adMarkerSel);
     const adShowing=player.classList.contains('ad-showing')||
      player.classList.contains('ad-interrupting')||
      skipButtons.length>0||visible(marker);
     // Banner overlay sopra il video (non mid-roll): chiudilo.
     player.querySelectorAll('.ytp-ad-overlay-close-button')
      .forEach(b=>{if(visible(b)){try{b.click()}catch(e){}}});
     if(adShowing){
      adEndSince=0;
      const now=Date.now();
      if(skipButtons.length&&now-lastClick>=400){
       lastClick=now;
       skipButtons.forEach(b=>{try{b.click()}catch(e){}});
      }
      if(video){
       if(!saved||savedVideo!==video){
        saved={muted:video.muted,rate:video.playbackRate||1,
         volume:video.volume};
        savedVideo=video;
       }
       video.muted=true;
       try{video.playbackRate=16}catch(e){}
       // Non skippabile: avvicina la fine al massimo una volta al
       // secondo (YouTube puo' annullare il seek: riprovare a raffica
       // causerebbe solo stutter). Solo con durata nota dell'annuncio.
       if(isFinite(video.duration)&&video.duration>0&&
          video.duration-video.currentTime>2&&now-lastSeek>=1000){
        lastSeek=now;
        try{video.currentTime=Math.max(video.currentTime,
         video.duration-0.1)}catch(e){}
       }
      }
     }else if(saved){
      // Pod di annunci: aspetta 700 ms senza annuncio prima di
      // ripristinare, cosi' il secondo annuncio non parte a volume.
      if(!adEndSince)adEndSince=Date.now();
      else if(Date.now()-adEndSince>=700)restore();
     }
    }catch(e){}
   };
   const scheduleAd=()=>{
    if(scheduled)return;
    scheduled=true;
    setTimeout(handleAd,40);
   };
   function bindObserver(player){
    if(!window.MutationObserver||observedPlayer===player)return;
    if(observer)observer.disconnect();
    observedPlayer=player;
    // Solo il player, non tutta la pagina: niente rallentamenti
    // navigazione/scroll per mutazioni irrilevanti di YouTube.
    observer=new MutationObserver(scheduleAd);
    observer.observe(player,{childList:true,subtree:true,
     attributes:true,attributeFilter:['class','style']});
   }
   setInterval(handleAd,500);
   document.addEventListener('yt-navigate-finish',scheduleAd);
   document.addEventListener('yt-page-data-updated',scheduleAd);
   scheduleAd();
  }

  /* --- Fingerprinting: farbling leggero canvas/audio, valori generici --- */
  if(cfg.fingerprint){
   // Seme casuale per sessione: lo stesso sito vede valori diversi a ogni avvio.
   let seed=(Math.random()*1e9)|0;
   const rnd=()=>{seed=(seed*1103515245+12345)&0x7fffffff;return seed/0x7fffffff};
   try{
    const origGetImageData=CanvasRenderingContext2D.prototype.getImageData;
    CanvasRenderingContext2D.prototype.getImageData=function(x,y,w,h){
     const img=origGetImageData.call(this,x,y,w,h);
     try{
      const d=img.data;
      for(let i=0;i<d.length;i+=997){
       d[i]=Math.max(0,Math.min(255,d[i]+(rnd()<0.5?-1:1)));
      }
     }catch(e){}
     return img;
    };
    const origToDataURL=HTMLCanvasElement.prototype.toDataURL;
    HTMLCanvasElement.prototype.toDataURL=function(){
     try{
      const ctx=this.getContext('2d');
      if(ctx&&this.width>0&&this.height>0){
       const px=origGetImageData.call(ctx,0,0,1,1);
       ctx.fillStyle='rgba('+(px.data[0]^1)+','+px.data[1]+','+px.data[2]+',0.003)';
       ctx.fillRect(0,0,1,1);
      }
     }catch(e){}
     return origToDataURL.apply(this,arguments);
    };
   }catch(e){}
   try{
    const AC=window.AudioContext||window.webkitAudioContext;
    if(AC){
     const origGetChannelData=AudioBuffer.prototype.getChannelData;
     AudioBuffer.prototype.getChannelData=function(){
      const data=origGetChannelData.apply(this,arguments);
      try{
       for(let i=0;i<data.length;i+=5000)data[i]+= (rnd()-0.5)*1e-7;
      }catch(e){}
      return data;
     };
    }
   }catch(e){}
   try{
    Object.defineProperty(navigator,'hardwareConcurrency',{get:()=>4});
    if('deviceMemory' in navigator)
     Object.defineProperty(navigator,'deviceMemory',{get:()=>4});
    Object.defineProperty(navigator,'plugins',{get:()=>[]});
    Object.defineProperty(navigator,'mimeTypes',{get:()=>[]});
   }catch(e){}
  }
 }catch(e){}
})();
