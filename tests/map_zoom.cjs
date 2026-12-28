const vm=require('node:vm'), assert=require('node:assert/strict');
const script=require('node:fs').readFileSync(__dirname+'/../linux_gui/map.html','utf8').split('<script>')[1].split('</script>')[0];
let last;
function make(tx){
 const events={}, map={zoom:10,events:{add:(k,f)=>events[k]=f},geoObjects:{add(){},remove(){}},getZoom(){return this.zoom},setZoom(z){const oldZoom=this.zoom;this.zoom=z;events.boundschange?.({get:k=>({oldZoom,newZoom:z})[k]})},setCenter(p,z=this.zoom){this.center=p;this.setZoom(z)}};
 const ctx=vm.createContext({TX_MODE:tx,setTimeout(){},document:{getElementById:()=>({})},ymaps:{ready:f=>f(),Map:function(){return map},Placemark:function(){return {events:{add(){}},geometry:{setCoordinates(){}}}}}});
 ctx.window=ctx; ctx.chrome={webview:{postMessage:z=>{last=z}}};vm.runInContext(script+';init()',ctx);return {map,ctx};
}
const rx=make(false),tx=make(true);
for(const z of [7,11,13,16]){
 rx.map.setZoom(z);rx.ctx.locate([55,37]);rx.ctx.locate(null);rx.ctx.locate([56,38],true);
 assert.equal(rx.map.zoom,z);assert.equal(last,z);tx.ctx.applyZoom(last);tx.ctx.locate([57,39]);assert.equal(tx.map.zoom,z);
 tx.map.setZoom(z+1);rx.ctx.applyZoom(last);assert.equal(rx.map.zoom,z+1);
}
console.log('RX history, no GPS, v3 and RX/TX zoom: OK');