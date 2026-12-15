const $=(s,r=document)=>r.querySelector(s), $$=(s,r=document)=>Array.from(r.querySelectorAll(s));
const symbols={
 reset:'M4.2 7.7A8.7 8.7 0 112.9 14M4 3v5h5',compare:'M10 3H5a2 2 0 00-2 2v14a2 2 0 002 2h5M14 3h5a2 2 0 012 2v14a2 2 0 01-2 2h-5M12 2v20',
 zoom:'M3 9V4h5M16 4h5v5M3 15v5h5M16 20h5v-5',shrink:'M8 4v5H3M16 4v5h5M8 20v-5H3M16 20v-5h5',split:'M9 7l-5 5 5 5M15 7l5 5-5 5',x:'M5 5l14 14M19 5L5 19',
 pointer:'M4 3l16 9-7 1.5L9 21 4 3Z',arrow:'M4 12h16m-7-7 7 7-7 7',down:'m6 9 6 6 6-6',tick:'m4 12 5 5L20 6',copy:'M9 8h11v13H9ZM15 5V3H4v13h2',
 file:'M3 6a2 2 0 012-2h5l2.2 2.6H19a2 2 0 012 2V18a2 2 0 01-2 2H5a2 2 0 01-2-2V6ZM3 9h18',desk:'M3 4h18v13H3Zm5 17h8M12 17v4',grid:'M4 4h6v6H4ZM14 4h6v6h-6ZM4 14h6v6H4ZM14 14h6v6h-6Z',
 settings:'M9.3 4.7 10 2h4l.7 2.7 2.2.9 2.5-1.1 2.1 3.1-1.6 2.3.3 2.2 1.8 2-1.8 3.4-2.7-.6-2 1.5-1.1 3h-4.3l-.7-2.7-2.3-1.2-2.4.7-2.3-3.3 1.7-2.2v-2.1L2 8.2l2.1-3.4 2.8.9ZM15.5 12a3.5 3.5 0 11-7 0 3.5 3.5 0 117 0Z',
 minus:'M5 12h14',square:'M5 5h14v14H5Z',left:'m14 5-7 7 7 7',right:'m10 5 7 7-7 7',up:'M12 20V4l-7 7m7-7 7 7',list:'M8.5 5.5H21M8.5 12H21M8.5 18.5H21M3 5.5h.2M3 12h.2M3 18.5h.2',
 home:'M3 10.5 12 3l9 7.5V20h-6v-6H9v6H3Z',doc:'M5 3h9l5 5v13H5Zm8 0v6h6M9 13h6m-6 4h5',downfile:'M12 3v13l-5-5m5 5 5-5M4 17v4h16v-4',photo:'M4 4h16v16H4ZM4 17l6-7 6 7 2-2 2 2M15 8.5h.3',
 recent:'M2 6v5h5M2.6 11a9.2 9.2 0 111.4 6M12 6v6l4 2',disk:'M5 5h14l2 9v5H3v-5Zm-2 9h18m-4 2.4h.3',search:'M17 10a7 7 0 11-14 0 7 7 0 1114 0Zm-2 5 6 6',
 star:'m12 2.6 3 6.1 6.9.9-5 4.9 1.1 6.9-6-3.3-6.1 3.3 1.2-6.9-5-4.9 6.9-.9Z',clock:'M21 12a9 9 0 11-18 0 9 9 0 1118 0ZM12 6v6l3 2',more:'M5 12h.25m6.6 0h.3m6.6 0H19',
 sound:'M3 9h4l5-4v14l-5-4H3Zm12-1a5 5 0 010 8m3-11a9 9 0 010 14',web:'M21 12a9 9 0 11-18 0 9 9 0 1118 0ZM3 12h18m-9-9c-5 5-5 13 0 18 5-5 5-13 0-18Z',wifi:'M2 8q10-8 20 0M5 12q7-6 14 0m-11 3.5q4-3.8 8 0M12 19h.2',
 note:'M5 4h14v16H5Zm4 4h6M9 12h6m-6 4h3',board:'M3 4h18v16H3Zm6 1v15m6-15v15m-9-12v2m6-2v7m6-7v4',movie:'M3 4h18v16H3Zm7 4v8l6-4Z',help:'M21 12a9 9 0 11-18 0 9 9 0 1118 0ZM9 9a3 3 0 114 2.8q-1 .2-1 2M12 17v.2',trash:'M3 6h18M6 7l1 14h10l1-14M9.5 3h5m-4.8 7v7m4.6-7v7',
 user:'M16 7.5a4 4 0 11-8 0 4 4 0 118 0ZM4 20c0-8 16-8 16 0',power:'M12 2v10M7 5a9 9 0 1010 0',moon:'M20 14A9 9 0 019.5 3 9.3 9.3 0 1020 14Z',win:'M3 3h13v11H3Zm6 14v4h12V10h-2',palette:'M12 3c-13 0-12 17 0 18 4 .3 5-2 3-4-.9-1.5-.5-3 3-3s4-3 2.8-6C19.5 5.1 16 3 12 3ZM7 12v.3M10 7v.3m5-.3v.3'
};
function ic(name,n=19,w=1.65){return `<svg aria-hidden="true" width="${n}" height="${n}" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="${name==='more'?3:w}" stroke-linecap="round" stroke-linejoin="round"><path d="${symbols[name]||symbols.star}"/></svg>`;}
function star(n=28){return `<svg aria-hidden="true" width="${n}" height="${n}" viewBox="0 0 48 48" fill="currentColor"><path d="M24 1C27.6 18.3 29.4 20 47 24 30 28 27.5 30.3 24 47 20.4 29 18.6 28 1 24 19 20.3 20 18.5 24 1Z"/><circle cx="41" cy="7.5" r="3.2"/></svg>`;}
let serial=0;
function firstIcon(i,n=38,old=false,as=''){
 if(old&&i<ORIGINAL.length)return `<img class="appicon" width="${n}" height="${n}" alt="" src="${ORIGINAL[i]}">`;
 const symbolsById=['star','web','file','note','board','settings','photo','movie','help','trash'];
 const mono=as==='ink',a=mono?'#f5f5f8':i===1?'#76cfff':i===2?'#FFD27D':i===3?'#fff8f0':i===4?'#c7c2ff':i===5?'#c4d0e2':i===6?'#ffc3ae':i===7?'#ff9bc5':i===8?'#7ad2ff':'#d6e4fa';
 const b=mono?'#b0b1bf':['#4382ff','#3363e3','#E88B2B','#e0e6f6','#7463de','#687c9d','#eb6743','#eb3d7d','#1673e0','#788eb1'][i];
 const ink=mono?'#24262b':'#fff';const uid='app_'+serial++;
 let details='';
 const north=`<circle cx="24" cy="24" r="13" fill="#174697" opacity=".35"/><circle cx="24" cy="24" r="12.1" fill="none" stroke="#ffffffdd" stroke-width="2.2"/><ellipse cx="24" cy="24" rx="21" ry="6.6" transform="rotate(-33 24 24)" fill="none" stroke="#d2f0ff" stroke-width="2.2"/><path d="M35.7 5.6q.9 5.6 6.5 6.4-5.6 1.2-6.5 6.6Q34.5 13.1 29 12q5.5-.8 6.7-6.4Z" fill="#fff"/>`;
 if(mono){details=`<g transform="translate(7 7) scale(1.41)"><path d="${symbols[symbolsById[i]]}" fill="none" stroke="${ink}" stroke-width="1.8" stroke-linejoin="round" stroke-linecap="round"/></g>`;}
 else if(i===1)details=north;
 else if(i===2)details=`<path d="M3 13Q3 7 8 7h11l4 4h17q5 0 5 5v20q0 5-5 5H8q-5 0-5-5Z" fill="#f39028"/><rect x="7" y="13" width="34" height="18" rx="2" fill="#fff3d7"/><path d="M2 19q0-3 4-3h36q4 0 4 3l-1 17q0 5-5 5H8q-5 0-5-5Z" fill="url(#${uid})"/><path d="M4 17.5h40" stroke="#fff8d1" opacity=".7"/>`;
 else if(i===3)details=`<path d="M3 15v-2Q3 3 13 3h22q10 0 10 10v2Z" fill="#ffbb60"/><path d="M11 22h24m-24 7h21m-21 7h13" stroke="#8898ad" stroke-width="2.3" stroke-linecap="round"/><path d="M38 18 23 34l-1 5 5-1 15-16Z" fill="#5085dc"/>`;
 else if(i===4)details=`<rect x="10" y="11" rx="2" width="28" height="25" fill="white"/><path d="M17 18v12m7-12v7m7-7v10" stroke="#8773ec" stroke-width="3.5" stroke-linecap="round"/>`;
 else if(i===5)details=`<circle cx="24" cy="24" r="15" fill="none" stroke="#4f5f7e" stroke-width="7" stroke-dasharray="5 5.47"/><circle cx="24" cy="24" r="11" fill="#364765" stroke="#ecf3ff" stroke-width="4"/><circle cx="24" cy="24" r="5.5" fill="#ccdefe"/>`;
 else if(i===6)details=`<circle cx="30" cy="15" r="5" fill="#ffecbc"/><path d="M6 34 18 18l13 18 6-9 5 10H6Z" fill="white"/>`;
 else if(i===7)details='<path d="M18 12v24l19-12Z" fill="#fff"/>';
 else details=`<g transform="translate(6 6) scale(1.5)"><path d="${symbols[symbolsById[i]]}" fill="none" stroke="#fff" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"/></g>`;
 return `<svg class="appicon" aria-hidden="true" width="${n}" height="${n}" viewBox="0 0 48 48"><defs><linearGradient x1=".4" x2=".65" y1=".09" y2="1" id="${uid}"><stop stop-color="${a}"/><stop offset="1" stop-color="${b}"/></linearGradient></defs>${i!==2||mono?`<rect x="3" y="3" width="42" height="42" rx="${mono?9:11}" fill="url(#${uid})" stroke="#ffffff60" stroke-width="1"/>`:''}${details}</svg>`;
}
Object.assign(symbols,{
 heart:'M12 20S3 14.6 3 8.7A4.9 4.9 0 0112 6a4.9 4.9 0 019 2.7C21 14.6 12 20 12 20Z',
 lock:'M5 11a2 2 0 012-2h10a2 2 0 012 2v8a2 2 0 01-2 2H7a2 2 0 01-2-2ZM8 9V6a4 4 0 018 0v3m-4 5v2',
 pin:'M6.2 3h11.6l-2 2.5v4.8l3.1 3.4v1.2H5.1v-1.2l3.1-3.4V5.5ZM12 15v6',
 unpin:'M2 2l20 20M8 3h10l-2 2.7v4.4M7 10l-2 3v2h10M12 15v6',
 edges:'M5 2v20m14-20v20m-4-13 3 3-3 3M9 9l-3 3 3 3',
 external:'M15 3h6v6m0-6L11 13m8 0v5a2 2 0 01-2 2H6a2 2 0 01-2-2V7a2 2 0 012-2h5',
 plus:'M12 5v14M5 12h14',back:'M20 12H4l7 7M4 12l7-7',
 swap:'M3 8h17l-4-4M21 16H4l4 4',snap:'M5 4h14a2 2 0 012 2v12a2 2 0 01-2 2H5a2 2 0 01-2-2V6a2 2 0 012-2Zm7 0v16',
 browse:'M5 4h14a2 2 0 012 2v12a2 2 0 01-2 2H5a2 2 0 01-2-2V6a2 2 0 012-2ZM3 9h18m-11-5v5',
 dots:'M4.8 6h.25m6.8 0h.25m6.8 0h.25M4.8 12h.25m6.8 0h.25m6.8 0h.25M4.8 18h.25m6.8 0h.25m6.8 0h.25',
 cal:'M5 5h14a2 2 0 012 2v12a2 2 0 01-2 2H5a2 2 0 01-2-2V7a2 2 0 012-2ZM3 10h18M8 3v4m8-4v4m-9 7h2m2 0h2m2 0h2M7 17h2m2 0h2',
 previous:'M6 5v14m3-7 10 7V5L9 12Z',next:'M18 5v14m-3-7L5 19V5l10 7Z',play:'M6 4v16l14-8-14-8Z',pause:'M7 5v14m10-14v14',
 tune:'M3 5h13m3 0h2M3 12h3m4 0h11M3 19h10m4 0h4M16 3v4M8 10v4m7 1v6',
 mute:'M4 9h3l5-4v14l-5-4H4Zm12 0 6 6m0-6-6 6',
 download:'M12 3v12l-5-5m5 5 5-5M4 16v4h16v-4',
 page:'M4 3h16v18H4Zm4 4h8m-8 4h8m-8 4h5',
 journal:'M12 6a10 10 0 00-9-1v14a10 10 0 019 1 10 10 0 019-1V5a10 10 0 00-9 1v14',
 sun:'M17 12a5 5 0 11-10 0 5 5 0 0110 0ZM12 2v2m0 16v2M2 12h2m16 0h2M5 5l1.5 1.5m11 11L19 19M5 19l1.5-1.5m11-11L19 5',
 shield:'M12 2.5C9 4.5 6 5.5 4 6v5c0 4.2 2.8 8.2 8 10.8 5.2-2.6 8-6.6 8-10.8V6c-2-.5-5-1.5-8-3.5ZM8.5 12l2.5 2.5 4.6-5',
 menu:'M4 6h16M4 12h16M4 18h16',
 dock:'M5 4h14a2 2 0 012 2v12a2 2 0 01-2 2H5a2 2 0 01-2-2V6a2 2 0 012-2Zm-2 11h18',
 tray:'M4 18h16m-12-4 4-4 4 4',
 layers:'m3 8 9-5 9 5-9 5Zm0 4.8 9 5 9-5M3 17.5l9 5 9-5',
 bag:'M3 5h18l-1 16H4Zm5 3a4 4 0 008 0M8 5a4 4 0 018 0',
 pen:'M5 15 17 3l4 4L9 19l-6 2ZM14 6l4 4',
 backspace:'M9 5H21V19H9L2 12Zm3 4 6 6m0-6-6 6',
 bookmark:'M6 3h12v18l-6-4-6 4Z',magnify:'M16 10a6 6 0 11-12 0 6 6 0 1112 0Zm-2 4 7 7M7.5 10h5M10 7.5v5',
 panel:'M4 4h16v16H4Zm6 0v16',effects:'M10 2L8 8l-6 2 6 2 2 6 2-6 6-2-6-2ZM19 14l-1 3-3 1 3 1 1 3 1-3 3-1-3-1Z',
 flag:'M5 22V4c6-5 9 5 15 0v10c-6 5-9-5-15 0',
 globe:'M20 12a8 8 0 11-16 0 8 8 0 1116 0ZM12 4c-5 4-5 12 0 16 5-4 5-12 0-16ZM4 12h16',
 radio:'M4 5v14m4-11v8m4-12v16m4-11v6m4-8v10',
 maximize:'M4 10V4h6m4 0h6v6M4 14v6h6m4 0h6v-6'
});
function svg(d,n=18,w=1.7,fill=false){return `<svg aria-hidden="true" width="${n}" height="${n}" viewBox="0 0 24 24" fill="${fill?'currentColor':'none'}" stroke="currentColor" stroke-width="${w}" stroke-linecap="round" stroke-linejoin="round"><path d="${symbols[d]||d}"/></svg>`}
function solid(d,n=18){return d==='pause'?svg('M8 5v14m8-14v14',n,3.9):svg(d,n,1.4,true)}
const esc=v=>String(v??'').replace(/[&<>'"]/g,s=>({'&':'&amp;','<':'&lt;','>':'&gt;',"'":'&#39;','"':'&quot;'}[s]));
function btn(action,title,shape,n=19,cls='',att=''){return `<button data-act="${action}" aria-label="${esc(title)}" title="${esc(title)}" class="${cls}" ${att}>${ic(shape,n,shape==='dots'?3.25:1.7)}</button>`}
const pressed=on=>'aria-pressed="'+!!on+'"';

Object.assign(symbols,{
 battery:'M3 6h16a1.5 1.5 0 011.5 1.5v9A1.5 1.5 0 0119 18H3a1.5 1.5 0 01-1.5-1.5v-9A1.5 1.5 0 013 6ZM23 10v4M5 9v6m3-6v6m3-6v6m3-6v6m3-6v6',
 book:'M6 3h14v18H6a3 3 0 01-3-3V6a3 3 0 013-3Zm-3 15a3 3 0 013-3h14M9 3v7l2.5-2 2.5 2V3',
 unroll:'M7 4H3v16h4m10-16h4v16h-4M7 12h10m-3-3 3 3-3 3',
 restore:'M4 7h13v13H4ZM9 4h11v11',return:'M20 5v10H4m5-5-5 5 5 5',
 arrange:'M3 4h13v15H3Zm17 0v15M7 4v15',
 resize:'M8 20 20 8m-4 12 4-4',
 arrowup:'M5 19 19 5M6 5h13v13',
 flag2:'M3 4h18v16H3ZM3 8h18M7 6.1h.01M10 6.1h.01',
 sort:'M3 7h18M7 12h10m-6 5h2',
 window:'M3 4h18v16H3ZM3 9h18m-14 0V5',
 notification:'M5 16v-5c0-3 2-6 7-6s7 3 7 6v5l2 2H3ZM12 3v2m-2 16h4',
 mic:'M9 5a3 3 0 016 0v7a3 3 0 01-6 0ZM5 11a7 7 0 0014 0m-7 7v3m-3 0h6',
 locate:'M12 21S5 14 5 9a7 7 0 0114 0c0 5-7 12-7 12Zm2.5-12a2.5 2.5 0 11-5 0 2.5 2.5 0 015 0Z',
 link:'M8 15.8l-1 1a3.6 3.6 0 005.2 5l4-4a3.6 3.6 0 00-1-6m.8-3.6 1-1a3.6 3.6 0 00-5.2-5l-4 4a3.6 3.6 0 001 6m.2 2.8 6-6',
 image:'M3 4h18v16H3ZM3 17l6-7 6 7 3-3 3 3M16 8a1 1 0 11-2 0 1 1 0 112 0Z',
 contrast:'M21 12a9 9 0 11-18 0 9 9 0 1118 0Zm-9-9v18',
 exit:'M10 4H4v16h6m-1-8h12m-5-5 5 5-5 5'
});
const strBtn=(act,text,cls='',att='')=>`<button class="${cls}" data-act="${act}" ${att}>${text}</button>`;
const shot=(id,n=34)=>iconDraw(id,n);
const titleOf=id=>apps[id].name;
const sm=(s)=>`<span class="tinyico">${ic(s,16)}</span>`;
const chosen=(x,y)=>x===y?' selected':'';
const dateShort='12 月 12 日',dateFull='12 月 12 日　星期六',timeDemo='17:42';
// 48-unit original artwork. Every small symbol shares a silhouette with the larger one.
const strokes=['M24 5Q25 21 43 24Q26 26 24 43Q21 26 5 24Q21 21 24 5ZM37 6v8m-4-4h8',
'M38 24a14 14 0 11-28 0 14 14 0 1128 0Zm-14-14c-10 6-10 22 0 28 10-6 10-22 0-28ZM11 19h26m-26 10h26',
'M6 15q0-4 4-4h10l4 4h13q5 0 5 4v15q0 4-5 4H10q-4 0-4-4Zm0 5h36',
'M11 7h26v34H11Zm0 10h26M17 24h14m-14 7h9',
'M10 8h28q3 0 3 3v26q0 3-3 3H10q-3 0-3-3V11q0-3 3-3ZM16 16v13m8-13v7m8-7v16',
'M21 6h6l1 5 4 2 5-2 4 6-4 4v6l4 4-4 6-5-2-4 2-1 5h-6l-1-5-4-2-5 2-4-6 4-4v-6l-4-4 4-6 5 2 4-2Zm9 18a6 6 0 11-12 0 6 6 0 1112 0Z',
'M8 11q0-3 3-3h26q3 0 3 3v26q0 3-3 3H11q-3 0-3-3ZM8 34l11-13 9 10 5-5 7 8M32 16a3 3 0 11-6 0 3 3 0 116 0Z',
'M12 11h24q6 0 6 6v14q0 6-6 6H12q-6 0-6-6V17q0-6 6-6Zm9 7 10 6-10 6Z',
'M24 15Q16 8 6 11v25q11-3 18 3 7-6 18-3V11q-10-3-18 4Zm0 1v23M11 18l7 1m-7 5 7 1m12-6 7-1m-7 7 7-1',
'M10 10h28q3 0 3 3v23q0 4-4 4H11q-4 0-4-4V13q0-3 3-3ZM7 19h34M16 6v7m16-7v7M15 26h2m7 0h2m6 0h2m-19 7h2m7 0h2',
'M7 40l4-13L32 6l10 10-21 21-14 3ZM12 27l9 9m4-23 10 10m-19 7L29 17M30 40h10',
'M24 5 5 16l19 11 19-11ZM6 24l18 11 18-11M6 32l18 11 18-11'];
const inks=['A591FF','3466FE','F5A333','FFB541','8564E6','7D91B4','ED7772','F83B52','E86B3E','EF5574','367CCA','945FD9'].map(h=>'#'+h);
const silver=['6E60CF','2960CA','B57631','AE651D','7656C5','50668B','C94955','CE2542','C05129','C63953','23749E','7251B0'].map(h=>'#'+h);
const high=['E8DAFF','63DCFF','FFE390','FFE499','CAB5FF','EEF4FF','FFC6A8','FF9796','FFCE85','FFB0C7','62DBFF','DDB0FF'].map(h=>'#'+h);
const low=['4D31B7','1537BE','EB8122','DB641A','453AC0','32456A','DF556E','BD0F3B','C7492C','BC1846','1652CA','4232AB'].map(h=>'#'+h);
const accents=['D0BCFF','6CCBFF','FFD46E','FFC976','B6B0FF','C5D9FF','FFC29B','FF839D','FFAB76','FF9ABD','73C7FF','C19DFC'].map(h=>'#'+h);
function iconDraw(id,n=38,sty=D.icons){
 const isBili=id===12, a=isBili?7:apps[id].art;
 if(sty===11&&a<=7)return firstIcon(a,n,true);
 if(sty===1&&a>=1&&a<=7&&!isBili)return firstIcon(a,n);
 const t='i'+(serial++)+'_';let defs='';
 const src=k=>`url(#${t+k})`;
 const grad=(k,cs,diagonal=false)=>{defs+=`<linearGradient id="${t+k}" x1="0" x2="${diagonal?1:0}" y1="0" y2="1">`+cs.map((s,i)=>`<stop offset="${i/(cs.length-1)}" stop-color="${s}"/>`).join('')+'</linearGradient>';return src(k)};
 const base=grad('g',[high[a],inks[a],low[a]],true),rim=grad('r',['#ffffff','#fffbdf','#d7dced']),edge=grad('s',['#ffffff','#d6dcf1','#8e99b4']);
 const path=(v,c,more='')=>`<path d="${v}" fill="${c}" ${more}/>`;
 const rr=(x,y,w,h,r,c,more='')=>`<rect x="${x}" y="${y}" width="${w}" height="${h}" rx="${r}" fill="${c}" ${more}/>`;
 const dot=(x,y,r,c,more='')=>`<circle cx="${x}" cy="${y}" r="${r}" fill="${c}" ${more}/>`;
 const line=(v,c,w=2.4,more='')=>path(v,'none',`stroke="${c}" stroke-width="${w}" stroke-linecap="round" stroke-linejoin="round" ${more}`);
 const marker=(x,y,s,color='#fff')=>`<path transform="translate(${x} ${y}) scale(${s})" fill="${color}" d="M0-10C1.8-2.6 2.8-1.4 10 0 2.6 1.6 1.6 2.7 0 10-1.6 2.5-2.7 1.7-10 0-2.6-1.7-1.6-2.7 0-10Z"/>`;
 const frame=(r,b)=>rr(2,3.5,44,43,r,low[a])+rr(2,1.7,44,43,r,b,'stroke="#ffffff50" stroke-width=".9"');
 const glyph=(c,w=3.2,z=.86)=>`<g transform="translate(${24-24*z} ${24-24*z}) scale(${z})">`+line(isBili?'M15 8l5 5m13-5-5 5M11 14h26q4 0 4 4v14q0 4-4 4H11q-4 0-4-4V18q0-4 4-4Zm6 9v4m14-4v4':strokes[a],c,w)+'</g>';
 let o='';const compact=n<27;
 if(sty===0||sty===1){
  // Silhouettes and depth are made with fills (no CSS filters needed for the artwork).
  const pale='#FFFADC',white='#FFFFFF',bleu='#3876DF';
  if(a===0)o=frame(13,grad('b',['#6763AA','#273C7F','#172244']))+marker(22,25,1.78,'#FFD19E')+marker(37,10,.56);
  if(a===1){o=frame(13,grad('blue',['#89E8FF','#348CFF','#214FD8']))+dot(24,23.5,17.1,'#2258D1')+dot(24,22.7,16.2,grad('ocean',['#CBFBFF','#56CDFF','#1873F4','#2640CE']),'stroke="#f1f7ff" stroke-width="1.8"');
   if(!compact)o+=line('M8 22.5h32M12.6 12.5q11.4 6 22.8 0m-22 21q11-6 21 0M24 7c-11 7-11 24 0 31 11-7 11-24 0-31Z','#F4FBFF',1.1,'opacity=".74"');
   o+=`<ellipse cx="24" cy="23" rx="23" ry="6.8" transform="rotate(-36 24 23)" fill="none" stroke="#fff" stroke-width="2.1"/>`+marker(37,11,compact?.9:.72,'#FFDB87')+dot(14,32,1.5,'#FAFCFF');}
  if(a===2)o=path('M2 12Q2 6 8 6h12l5 4h15q6 0 6 6v20q0 6-6 6H8q-6 0-6-6Z','#E47621')+path('M2 12Q2 5 8 5h11l5 4h16q6 0 6 6v20H2Z','#FDA23A')+rr(5,12,38,23,2,'#ffe5b6')+rr(6,14,36,23,2,'#fffcee')+path('M1 22q0-4 4-4h38q4 0 4 4l-1 14q0 5-6 5H8q-6 0-6-5Z',grad('flap',['#FFE9A0','#FFC451','#F39625']),'stroke="#ffedb2" stroke-width=".7"')+line('M7 20h34','#fffffd',1.35,'opacity=".55"')+marker(37,31,.55,'#FFF6CF');
  if(a===3){o=rr(4,3,39,43,9,'#C9CEDA')+rr(4,2,39,42,9,grad('paper',['#FFF9E0','#FFFFFF','#F4F6FE']))+path('M4 14v-2Q4 2 13 2h21q9 0 9 10v2Z',grad('yellow',['#FFDC57','#FFA629']));for(let y=21;y<39;y+=7)o+=line(`M11 ${y}h${y===21?21:y===28?17:10}`,'#97A3B7',1.65);o+=path('m42 14 4 4-18 22-7.8 3 1.7-8Z','#b64721')+path('m41 13 5.2 4.3L27.4 39l-5.4-4.3Z',grad('pen',['#FFB43E','#FF673A']))+path('m22 34.7 5.4 4.5-7 2.5Z','#F0BF7A')+line('m38 17 4 3','#fff3d1',2);}
  if(a===4){o=frame(12,grad('iris',['#D3C5FF','#9D79FF','#6B42E5']))+rr(9,9,30,29,5,'#4733b7')+rr(9,8,30,29,5,grad('cab',['#fff','#e7e6ff']));o+=line('M14 14h19','#9183D5',2)+rr(13,19,5,11,2.3,'#8D82FC')+rr(21.5,19,5,15,2.3,'#7961D6')+rr(30,19,5,7,2.3,'#FF9A67');}
  if(a===5){o=frame(13,edge)+dot(24,23.5,17.5,'#3b4d68')+dot(24,22.8,15.8,'#192943');o+=`<circle cx="24" cy="23" r="13.1" fill="none" stroke="${rim}" stroke-width="5.2" stroke-dasharray="4.1 4.13"/>`+dot(24,23,11.7,edge)+dot(24,23,8.5,'#46587c')+dot(24,23,5.8,grad('bolt',['#7584a4','#e6f4ff']),'stroke="#a5bddc" stroke-width="1"');}
  if(a===6){o=frame(13,grad('sky',['#FFE99F','#FE916A','#AF569D']))+dot(28.5,16,7,'#FFF8D0')+path('M3 30 14 18l13 13 8-8 10 9q-2 11-12 12H16Q5 44 3 30Z','#F5CBC9')+path('M3 33 15 24l10 11 10-7 10 5q-2 11-12 11H16Q6 44 3 33Z','#9057A7')+path('M5 39Q14 32 20 37T43 36Q38 45 32 45H15Q7 44 5 39Z','#57488D');}
  if(a===7&&!isBili)o=frame(13,grad('red',['#FF9B80','#FF454E','#D91744']))+rr(7,11,34,25,7,'#ae0b34')+rr(7,10,34,24,7,grad('coral',['#fff8ea','#ffebef']))+path('M20 15.7v12.6a.65.65 0 001 .55L31 22.6a.7.7 0 000-1.2L21 15a.65.65 0 00-1 .7Z','#F33047');
  if(isBili)o=frame(13,grad('bili',['#FFB8D3','#F96C9F','#D63876']))+line('M14 8l6 6M34 8l-6 6','#FFF',2.5)+rr(7,14,34,25,7,'#FFF')+rr(11,18,26,17,4,'#ED6096')+line('M18 24v4m12-4v4','#FFF',2.6);
  if(a===8){o=frame(13,grad('orange',['#FFBE7D','#FF7E55','#C94231']))+path('M6 14q8-1 18 4 10-5 18-4v23q-9-2-18 2-9-4-18-2Z','#9d392e')+path('M6 12q9-1 18 4 9-5 18-4v22q-9-2-18 3-9-5-18-3Z','#FFE0BB')+path('M9 8q10 0 15 7v21q-6-6-15-6Z',grad('page',['#fffef0','#FFEDD3'],true))+path('M39 8q-10 0-15 7v21q6-6 15-6Z',grad('book',['#ffdfac','#FFFBEC','#fff'],true))+path('M31 10.4V23l2.5-3 2.5 1V8.8Z','#FF7953');}
  if(a===9)o=frame(11,grad('ivory',['#FFF','#f1f2ff']))+path('M2 16V13Q2 2 13 2h22q11 0 11 11v3Z','#F45968')+rr(12,1,3,8,1.5,'#e3eafa')+rr(33,1,3,8,1.5,'#e3eafa')+line('M10.5 24l5-3v17M24 25q.3-5 5.5-5c4.7 0 6.4 4 5 7.3-1.4 2.9-10 6.6-10 10.7H36','#263450',3.6);
  if(a===10)o=frame(13,grad('a',['#83DBFD','#6A80FF','#8C54D7']))+dot(16,15,8,'#FFB9CD')+dot(31,29,9,'#CDB9FF')+path('M7 40 14 22 35 8l6 6-14 20Z','#ffefcf')+path('M7 40 14 23l13 11Z','#FFB057')+line('m8 39 11-10','#4F3F91',2.4)+dot(19,29,3.1,'#4F3F91');
  if(a===11)o=frame(13,grad('purple',['#BD96FF','#9D76F8','#5750DE']))+path('M6 29 24 40l18-11-18-11Z','#FEA777')+path('M6 23 24 34l18-11-18-11Z','#A2CBFF')+path('M6 17 24 28l18-11L24 6Z','#FFF');
  if(a!==2&&a!==3&&!compact)o+=line('M9 5.1Q11 3.7 15 3.7h18Q38 3.7 40 6','#FFFFFF',1,'opacity=".34"');
 }else if(sty===2){o=rr(3,3,42,42,9,grad('grey',['#F9FAFF','#DEE1E7','#A8ABB7']))+rr(5,5,38,38,7,'none','stroke="#ffffff77" stroke-width=".8"')+glyph('#25262D',3.1,.91);}
 else if(sty===3){o=rr(2,3,44,43,14,'#B3C6EB')+rr(2,2,44,42,14,grad('ceramic',['#FAFCFF','#FFFFFF','#EBEFFB']),'stroke="#A6B4D1" stroke-width=".85"')+dot(27,26,13.9,high[a],'opacity=".51"')+glyph(silver[a],3.3,.87);}
 else if(sty===4){o=dot(24,24,22.5,base,'stroke="#ede6ff77" stroke-width="1"')+dot(24,24,18.7,grad('orb',[inks[a],low[a],inks[a]]),'stroke="#ffffff60" stroke-width=".7"')+glyph('#fff',3.15,.8)+dot(11.5,10.5,2.1,'#FFFCED');}
 else if(sty===5){const v=isBili?'M5 12Q5 8 10 8h28q5 0 5 4v25q0 5-5 5H10q-5 0-5-5Z':['M24 3Q27 21 46 24 26 27 24 45 21 27 3 24 21 21 24 3Z','M45 24a21 21 0 11-42 0 21 21 0 1142 0','M3 12q0-5 5-5h12l6 4h14q5 0 5 5v22q0 3-4 3H6q-3 0-3-4Z','M6 3h28l8 8v34H6Z','M5 3h38v42H5Z','M17 3h14l3 5 5-1 6 10-3 7 3 7-6 10-5-1-3 5H17l-3-5-5 1-6-10 3-7-3-7L9 7l5 1Z','M3 5h42v35H3Z','M5 4 45 23 5 44Z','M3 5Q14 3 24 11Q34 3 45 5v34Q34 37 24 45Q14 37 3 39Z','M5 4h38v40H5Z','M3 44 8 26 32 2 46 16 22 40Z','M24 3 46 24 24 45 2 24Z'][a];o=`<g transform="rotate(${a%2?-6:5} 24 24)">`+path(v,low[a],'transform="translate(1 1.6)"')+path(v,grad('cut',[high[a],inks[a]]))+(!isBili&&[0,7].includes(a)?path(v,'#FFE7BA','transform="translate(8 8) scale(.62)"'):glyph('#48293A',3,.81))+'</g>';}
 else if(sty===6){let c=D.light?silver[a]:accents[a];o=dot(19,27,16,c,'opacity=".16"')+glyph(c,3.1,1.02)+dot(37,9,3.6,c);}
 else if(sty===7){o=path('M3 4h33l9 9v31H3Z','#143469','stroke="#6898da" stroke-width="1.4"')+line('M13 5v38M24 5v38M35 5v38M4 13h39M4 24h39M4 35h39','#245092',.8)+glyph(a===2||a===9?'#FFE09E':'#AEDEFF',2.8,.85)+line('M4 12V5h7m33 31v7h-7','#FFF',1.8);}
 else if(sty===8){o=isBili?`<g shape-rendering="crispEdges" transform="scale(3)"><path fill="#20223A" d="M3 1h2v2h1v1h4V3h1V1h2v3h1v1h1v8h-1v1H2v-1H1V5h1V4h1Z"/><path fill="#F83B8D" d="M3 5h10v7H3Z"/><path fill="#FFF7EB" d="M5 7h2v3H5Zm4 0h2v3H9Z"/></g>`:pixelIcon(a);}
 else if(sty===9){const b=['#FFCD35','#82BFFF','#FFAD34','#FFDF59','#A8A0FC','#FDFCF5','#FFA4BE','#FF6B4E','#FFB34E','#FFE790','#8CC7EF','#F89BB8'][a],c='#252035';const baseShape=a%3===0?dot(24,23,20.5,b,'stroke="#252035" stroke-width="2.6"'):rr(4,3,40,39,9,b,'stroke="#252035" stroke-width="2.6"');o=`<g transform="rotate(${a%2===0?5:-5} 24 24)">`+rr(6,8,39,38,10,c)+baseShape+glyph(c,3.5,.83)+marker(38,10,.46)+'</g>';}
 else if(sty===10){o=rr(2,2,44,44,13,'#101323',`stroke="${accents[a]}" stroke-opacity=".5" stroke-width="1.2"`)+`<g opacity=".18">`+glyph(high[a],8,.88)+'</g>'+glyph(accents[a],2.9,.88)+marker(36,11,.48);}
 else{o=path('M1 10 10 1h32l5 5v32l-9 9H6l-5-5Z',base)+glyph('#FFFFFF',3.3,.87);}
 return `<svg class="appglyph pack-${sty}" width="${n}" height="${n}" viewBox="0 0 48 48" fill="none" aria-hidden="true"><defs>${defs}</defs>${o}</svg>`;
}
function pixelIcon(i){
 const paths=[
 ['M7 1h2v4h2v2h4v2h-4v2H9v4H7v-4H5V9H1V7h4V5h2Z','M7 6h2v4H7Z'],
 ['M5 1h6v1h2v2h1v2h1v5h-2v2h-2v2H5v-1H3v-2H2v-2H1V6h1V4h1V2h2Z','M4 4h3v2h2v3H6v3H4V9H3V6h1Zm6-1h2v2h-2Zm1 5h3v2h-1v2h-2Z'],
 ['M1 3h6v1h2v1h6v9H1Z','M2 5h5v1h7v1H2Z'],
 ['M2 1h12v14H2Z','M3 5h10v9H3Z'],
 ['M1 2h14v12H1Z','M3 4h2v6H3Zm4 0h2v4H7Zm4 0h2v8h-2Z'],
 ['M6 1h4v2h2V2h2v2h-1v2h2v4h-2v2h1v2h-2v-1h-2v2H6v-2H4v1H2v-2h1v-2H1V6h2V4H2V2h2v1h2Z','M6 5h4v1h1v4h-1v1H6v-1H5V6h1Z'],
 ['M1 2h14v12H1Z','M2 12h1v-2h1V8h1V7h1v2h2v2h2V9h2v1h1v2h1v1H2Zm8-8h3v3h-3Z'],
 ['M3 2h10v1h2v10h-2v1H3v-1H1V3h2Z','M6 5h2v1h2v1h2v2h-2v1H8v1H6Z'],
 ['M1 3h5v1h4V3h5v10h-5v1H6v-1H1Z','M2 4h4v1h1v7H6v-1H2Zm8 0h4v7h-4v1H9V5h1Z'],
 ['M2 2h12v12H2Z','M3 6h10v7H3Z'],
 ['M1 15v-4h2V9h2V7h2V5h2V3h2V1h2v2h2v3h-2v2h-2v2H9v2H7v2H5v1Z','M9 4h2v2H9ZM2 12h2v2H2Z'],
 ['M2 4h3V2h6v2h3v9h-3v2H5v-2H2Z','M4 5h8v3H4Zm0 5h8v2H4Z']
 ];
 const e=paths[i],c=i===5?'#CBD2F3':inks[i];return `<g shape-rendering="crispEdges" transform="scale(3)"><path d="${e[0]}" stroke="#20223A" stroke-width="1.8" fill="#20223A"/><path d="${e[0]}" fill="${c}"/><path d="${e[1]}" fill="${i===5?'#545278':'#FFF7EB'}"/>${i===3?'<path fill="#49496A" d="M4 7h8v1H4Zm0 3h6v1H4Z"/>':i===9?'<path fill="#49496A" d="M5 7h1v5H5Zm3 0h3v3H9v1h2v1H8V9h2V8H8Z"/>':''}</g>`;
}
const apps=Array.from({length:13},(_,art)=>({art})),D={light:0};
let list=[];for(let i=0;i<12;i++)for(let k=0;k<13;k++)for(let c of [0,1]){
 if(i==11) continue;
 for(let light=0;light<=(i==6?1:0);light++){D.light=light;list.push([i,k,c,light,iconDraw(k,c?22:40,i)])}}
console.log(JSON.stringify(list));
