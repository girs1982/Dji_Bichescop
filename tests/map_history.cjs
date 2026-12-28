const vm=require('node:vm'),assert=require('node:assert/strict');
const code=require('node:fs').readFileSync(__dirname+'/../linux_gui/map.html','utf8').split('<script>')[1].split('</script>')[0];
let markers=new Set(),messages=[];
const element=()=>({children:[],style:{},dataset:{},classList:{toggle(){}},prepend(n){this.children.unshift(n)},appendChild(n){this.children.push(n)},scrollIntoView(){}});
const els={};const ctx={TX_MODE:false,document:{createElement:element,getElementById:id=>els[id]??=element()},setTimeout(){},chrome:{webview:{postMessage:v=>messages.push(v)}},ymaps:{ready:f=>f(),Map:function(){return {getZoom:()=>10,options:{get:()=>({toGlobalPixels:p=>p.map(x=>x*100)})},events:{add(){}},setCenter(p,z){assert.equal(z,undefined)},geoObjects:{add:m=>markers.add(m),remove:m=>markers.delete(m)}}},Placemark:function(p,props){this.props=props;this.events={add:(k,f)=>this.click=f};this.options={set(k,v){this[k]=v}};this.properties={set:(k,v)=>props[k]=v}}}};ctx.window=ctx;vm.createContext(ctx);vm.runInContext(code+';init()',ctx);
ctx.historyRX([[1,'10:00',[51,32],false],[2,'10:01',null,false],[3,'10:02',[52,33],true],[4,'10:03',[51,32],false]],4,false);
assert.equal(markers.size,2);const [a,b]=markers;
assert.match(decodeURIComponent(a.options.iconImageHref),/<circle.*>1<\/text>/);assert.match(decodeURIComponent(b.options.iconImageHref),/>4<\/text>/);assert.notDeepEqual(a.options.iconImageOffset,b.options.iconImageOffset);
ctx.historyRX([],1,true);assert.equal(markers.size,3);ctx.historyRX([[5,'10:04',[55,37],false]],1,false);assert.equal(markers.size,3);for(const m of markers){m.click();assert.ok([1,4,5].includes(messages.pop().record))}
ctx.clearRX();assert.equal(markers.size,0);ctx.historyRX([[1,'11:00',[51,32],false]],1,false);assert.equal(markers.size,1);
ctx.clearRX();
ctx.historyRX([[1,'12:00',[0.16,32],false],[2,'12:01',[0.18,32],false]],2,false);
const [[ax,ay],[bx,by]]=Array.from(markers,m=>m.options.iconImageOffset);
assert.ok(Math.hypot((18+bx)-(16+ax),by-ay)>=34,'centers across a grid boundary must be at least 34px apart');
console.log('Numbered circles, overlap, selection, estimates, reset OK');