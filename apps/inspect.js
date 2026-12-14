// Read-only inventory unless an explicit, separately confirmed operation was
// supplied by the UI. Injected only into a named isolated world of one tab.
// Never send cookie bodies, record values or localStorage values to the UI.
if(location.origin!==owner) throw Error('Changed origin');
const lines=[];
function add(group,name='',n=-1,bytes=-1){
 if(lines.length>=1200 || name.length>400 || /\0/.test(name)){partial=true;return}
 try{lines.push(group+'\t'+n+'\t'+bytes+'\t'+encodeURIComponent(name))}catch{partial=true}
}
let partial=false;
const names=async()=>{
 if(!indexedDB.databases)throw Error('Cannot enumerate');
 return (await indexedDB.databases()).map(d=>d.name);
};
const drop=key=>new Promise((resolve,reject)=>{
 const op=indexedDB.deleteDatabase(key);
 op.onsuccess=()=>resolve();op.onerror=()=>reject(op.error);
 op.onblocked=()=>reject(Error('Blocked'));
});
async function scan(t,remove){
 let keys=[];
 if(t==1||t==2){
  const s=t==1?localStorage:sessionStorage;
  if(remove){if(single)s.removeItem(item);else s.clear();return}
  const length=s.length;
  for(let i=0;i<Math.min(length,1200);i++){
   const k=s.key(i);if(k==null){partial=true;continue}
   const len=s.getItem(k)?.length;
   if(len!=null)add(t,k,1,(len+k.length)*2);else partial=true;
  }
  if(s.length!==length||length>1200)partial=true;
 }else if(t==3){
  keys=await names();
  for(const k of keys)if(!remove)add(t,k);else if(!single||item===k)await drop(k);
 }else if(t==4){
  if(!('caches' in globalThis)){add(20+t);return}
  // Only inspect containers here. caches.open would create an empty
  // replacement for a cache that disappeared concurrently.
  for(const k of await caches.keys())if(!remove)add(t,k);else if(!single||item===k)await caches.delete(k);
 }else if(t==5){
  if(!navigator.serviceWorker){add(20+t);return}
  for(const r of await navigator.serviceWorker.getRegistrations()){
   if(!remove)add(t,r.scope);else if(!single||r.scope===item)await r.unregister();
  }
 }else if(t==6){
  if(!navigator.storage?.getDirectory){add(20+t);return}
  const root=await navigator.storage.getDirectory();
  if(remove){if(!single)throw Error('Select a single file');await root.removeEntry(item);return}
  for await(const [k,h] of root.entries()){
   if(lines.length>=1200){partial=true;break}
   if(h.kind==='file')add(t,k,1,(await h.getFile()).size);else add(t,k,0,-1);
  }
 }
}
if(action>0){await scan(action,true);return 'submitted'}
if(action<0){for(let t=1;t<=5;t++)if(mask&(1<<t))await scan(t,true);return 'submitted'}
for(let t=1;t<=6;t++){
 try{await scan(t,false);add(10+t)}catch{add(20+t)}
}
try{if(navigator.storage?.persisted)add(31,'',Number(await navigator.storage.persisted()))}catch{}
try{
 if(navigator.storage?.estimate){
  const q=await navigator.storage.estimate();
  if(Number.isSafeInteger(q.usage)&&q.usage>=0)add(32,'',0,q.usage);
  if(Number.isSafeInteger(q.quota)&&q.quota>=0)add(33,'',0,q.quota);
 }
}catch{}
if(partial)lines.push('40\t0\t0\t');
return lines.join('\n');
