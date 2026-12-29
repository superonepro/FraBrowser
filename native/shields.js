// FraBrowser Shields preload: cosmetic filtering + riduzione fingerprinting.
// Gira prima degli script della pagina (contextIsolation=no sulla webview).
(function(){
 try{
  if(!/^https?:$/.test(location.protocol))return;
  const cfg=__FB_CONFIG__;
  if(!cfg||!cfg.enabled)return;
  const host=location.hostname.toLowerCase();
  if(host==='frabrowser.local')return;
  if((cfg.whitelist||[]).some(w=>host===w||host.endsWith('.'+w)))return;

  /* --- Cosmetic filtering: nascondi contenitori pubblicitari comuni --- */
  if(cfg.cosmetic){
   const base=[
    'ins.adsbygoogle','.adsbygoogle','[id^="google_ads"]','[id^="div-gpt-ad"]',
    '[class*="ad-container"]','[class*="ads-container"]','[id*="ad-container"]',
    '[class*="advert"]','[id*="advert"]','.ad-banner','.ads-banner','#ad-banner',
    '.banner-ad','.ad-slot','.adslot','[class*="ad-slot"]','.sponsored-content',
    '[class*="sponsored"]','[data-ad]','[data-ads]','.taboola','.outbrain',
    '[id^="taboola-"]','[class^="trc_"]','.mgid','.revcontent','.ad-wrapper',
    '[class*="ad-wrapper"]','.dfp-ad','[class*="dfp"]','.gpt-ad','amp-ad',
    'iframe[src*="doubleclick"]','iframe[src*="googlesyndication"]',
    'iframe[src*="amazon-adsystem"]','iframe[id^="google_ads"]',
    '.ad-placeholder','[class*="ad-placeholder"]','.sticky-ad','.ad-sticky'
   ];
   const aggressive=[
    '[class*="banner"]','[id*="banner"]','[class*="-ad-"]','[class*="_ad_"]',
    '[id*="-ad-"]','[class*="promo-box"]','[class*="popup"]','[id*="popup"]',
    '[class*="newsletter-modal"]','[class*="cookie-wall"]','[class*="paywall"]'
   ];
   const sels=base.concat(cfg.aggressive?aggressive:[]);
   const css=sels.join(',')+'{display:none!important;visibility:hidden!important;height:0!important;min-height:0!important}';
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
