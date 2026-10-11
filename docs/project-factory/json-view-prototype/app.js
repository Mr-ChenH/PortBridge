'use strict';
const $=s=>document.querySelector(s),$$=s=>[...document.querySelectorAll(s)];
const esc=v=>String(v).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const fixtures={
 users:JSON.stringify({code:200,message:'ok',data:{total:40,page:1,items:Array.from({length:40},(_,i)=>({id:String(900000000000000001n+BigInt(i)),name:i===0?'Alice':i===1?'李明':`User ${i+1}`,active:i%3!==0,balance:i===0?0:128.5+i,profile:{email:`user${i+1}@example.test`,address:{city:i===0?'杭州':'北京',zip:'00120'}},tags:i%2?[]:['vip','beta'],remark:i===0?'':null}))},meta:{request_id:'req_demo_7f23',elapsed_ms:128,cached:false,access_token:'DEMO_ONLY_VISIBLE_TOKEN',nullable:null}},null,2),
 long:JSON.stringify({'a/b':{'~key':{'a.b':'特殊字段名也可以正确复制路径'}},empty_string:'',empty_array:[],empty_object:{},false_value:false,zero:0,null_value:null,string_null:'null',html:'<img src="https://never-request.example.test" onerror="alert(1)">',description:'很长的说明文本。'.repeat(90),password:'DEMO_LONG_SECRET'},null,2),
 scalar:'false',invalid:'{\n  "data": {\n    "items": [1, 2,]\n  }\n}'
};
let state={mode:'tree',expanded:new Set(),loaded:new Map(),full:new Set(),selected:'',matches:[],match:-1,nodes:new Map(),parsed:null,visible:null,valid:true,error:'',lastCopy:null};
const isContainer=v=>v!==null&&typeof v==='object';
const kind=v=>v===null?'null':Array.isArray(v)?'array':typeof v;
const ptr=parts=>parts.length?'/'+parts.map(p=>String(p).replace(/~/g,'~0').replace(/\//g,'~1')).join('/'):'';
const path=parts=>'$'+parts.map(p=>typeof p==='number'?`[${p}]`:/^[A-Za-z_$][\w$]*$/.test(p)?'.'+p:'['+JSON.stringify(p)+']').join('');
const sensitive=key=>/token|password|secret|authorization|cookie|api.?key/i.test(key);
function masked(value,key=''){
 if(!$('#sensitive').checked&&sensitive(key))return '[已遮蔽]';
 if(Array.isArray(value))return value.map(v=>masked(v));
 if(value!==null&&typeof value==='object')return Object.fromEntries(Object.entries(value).map(([k,v])=>[k,masked(v,k)]));
 return value;
}
function children(v){return Array.isArray(v)?v.map((value,key)=>[key,value]):Object.entries(v);}
function index(value,parts=[],depth=0){
 if(depth>24||state.nodes.size>=2000)return;
 const id=ptr(parts);state.nodes.set(id,{id,parts,key:parts.length?parts.at(-1):'$ (root)',value,type:kind(value),parent:parts.length?ptr(parts.slice(0,-1)):null});
 if(isContainer(value))for(const [k,v]of children(value))index(v,[...parts,k],depth+1);
}
function toast(text){$('#toast').textContent=text;$('#toast').hidden=false;clearTimeout(state.toastTimer);state.toastTimer=setTimeout(()=>$('#toast').hidden=true,2000);}
async function copy(value,scope){state.lastCopy={scope,text:value};try{await navigator.clipboard.writeText(value);toast('已复制 · '+scope);}catch{toast('已生成复制内容 · 浏览器权限限制，可在当前值区选择文本');}}
function display(v,full=false){
 const t=kind(v);if(isContainer(v))return t==='array'?`[ ${v.length} items ]`:`{ ${Object.keys(v).length} fields }`;
 const s=JSON.stringify(v);return !full&&s.length>130?s.slice(0,130)+' …':s;
}
function marked(text){const query=$('#search').value.trim();if(!query)return esc(text);const low=text.toLowerCase(),q=query.toLowerCase();let out='',start=0,at;while((at=low.indexOf(q,start))!==-1){out+=esc(text.slice(start,at))+'<mark>'+esc(text.slice(at,at+query.length))+'</mark>';start=at+query.length;}return out+esc(text.slice(start));}
function reveal(id){const node=state.nodes.get(id);if(!node)return;for(let i=0;i<node.parts.length;i++){
 const parent=ptr(node.parts.slice(0,i));state.expanded.add(parent);
 if(typeof node.parts[i]==='number')state.loaded.set(parent,Math.max(state.loaded.get(parent)||20,node.parts[i]+1));
}}
function treeHtml(id='',depth=0){
 const n=state.nodes.get(id);if(!n)return '';const open=state.expanded.has(id),container=isContainer(n.value),full=state.full.has(id),long=!container&&JSON.stringify(n.value).length>130;
 let html=`<div class="tree-row ${state.selected===id?'selected':''} ${state.matches.includes(id)?'match':''} ${full?'full-value':''}" data-node="${esc(id)}" role="treeitem" aria-level="${depth+1}" aria-selected="${state.selected===id}" ${container?`aria-expanded="${open}"`:''} tabindex="${state.selected===id?'0':'-1'}" style="padding-left:${14+depth*19}px"><button class="twisty" data-toggle="${esc(id)}" ${container?'': 'disabled'} aria-label="${open?'折叠':'展开'} ${esc(String(n.key))}">${container?(open?'⌄':'›'):''}</button><span class="tree-key">${marked(typeof n.key==='number'?'['+n.key+']':String(n.key))}</span><span class="colon">:</span><span class="tree-value ${n.type}">${marked(display(n.value,full))}</span><span class="type">${n.type}</span>${long?`<button class="long-toggle" data-long="${esc(id)}">${full?'收起长值':'显示完整'}</button>`:''}<button class="row-copy" data-copy="${esc(id)}" aria-label="复制 ${esc(String(n.key))}">复制</button></div>`;
 if(container&&open){const entries=children(n.value),limit=Array.isArray(n.value)?state.loaded.get(id)||20:entries.length;
  for(const [k]of entries.slice(0,limit))html+=treeHtml(ptr([...n.parts,k]),depth+1);
  if(entries.length>limit)html+=`<div class="more-row" style="padding-left:${34+depth*19}px">已显示 ${limit} / ${entries.length} 项 <button class="more" data-more="${esc(id)}">加载后续 ${Math.min(20,entries.length-limit)} 项</button></div>`;
 }return html;
}
function highlight(text){
 const expression=/("(?:\\.|[^"\\])*"\s*:)|("(?:\\.|[^"\\])*")|\b(true|false|null)\b|(-?\d+(?:\.\d+)?(?:[eE][+-]?\d+)?)/g;let output='',last=0,m;
 while((m=expression.exec(text))){output+=esc(text.slice(last,m.index));const cls=m[1]?'key':m[2]?'string':m[3]?m[3]==='null'?'null':'boolean':'number';output+=`<span class="json-${cls}">${marked(m[0])}</span>`;last=expression.lastIndex;}return output+esc(text.slice(last));
}
function shownText(){if(!state.valid)return fixtures[$('#fixture').value];if(state.mode==='raw')return $('#sensitive').checked?fixtures[$('#fixture').value]:JSON.stringify(state.visible);return JSON.stringify(state.visible,null,2);}
function renderText(){const text=shownText();$('#text').classList.toggle('wrapped',$('#wrap').checked);$('#text').innerHTML=text.split('\n').map((line,i)=>`<div class="code-line"><span class="lineno">${i+1}</span><span class="code-body">${state.valid&&state.mode==='text'?highlight(line):marked(line)||' '}</span></div>`).join('');}
function inspector(){const n=state.nodes.get(state.selected);for(const id of ['copy-value','copy-json','copy-path','copy-pointer'])$('#'+id).disabled=!n;if(!n){$('#path').textContent='无结构路径';$('#pointer').textContent='无结构路径';$('#selected-type').textContent='invalid';$('#value').textContent=state.error;return;}
 $('#path').textContent=path(n.parts);$('#pointer').textContent=n.id||'"" · root';$('#selected-type').textContent=n.type;$('#value').textContent=JSON.stringify(n.value,null,2);
}
function render(){
 const tree=state.mode==='tree'&&state.valid;$('#tree').hidden=!tree;$('#text').hidden=tree;$('#expand').disabled=!state.valid||state.mode!=='tree';$('#collapse').disabled=!state.valid||state.mode!=='tree';$$('[data-mode]').forEach(b=>{b.classList.toggle('active',b.dataset.mode===state.mode);b.setAttribute('aria-selected',b.dataset.mode===state.mode);b.disabled=b.dataset.mode==='tree'&&!state.valid;});
 if(tree)$('#tree').innerHTML=treeHtml();else renderText();inspector();$('#matches').textContent=state.matches.length?`${state.match>=0?state.match+1:0} / ${state.matches.length} 个匹配`:'0 个匹配';$('#prev').disabled=!state.matches.length;$('#next').disabled=!state.matches.length;
 const visibleRows=$$('[data-node]').length;$('#summary').textContent=state.valid?`${kind(state.visible)} · ${state.nodes.size} 个结构节点 · ${visibleRows} 行当前展开 · ${$('#sensitive').checked?'敏感值可见':'敏感值隐藏'}`:'无效 JSON · 原文本可查看 · 不生成假结构';
 $('#notice').classList.toggle('error',!state.valid);$('#notice').textContent=!state.valid?'JSON解析失败：'+state.error+'；保留原文本，不自动修复或发送。':state.mode==='raw'&&!$('#sensitive').checked?'当前是按显示状态遮蔽后的紧凑文本；查看原始字节需要正式产品的HEX视图。':state.nodes.size>=2000?'结构索引达到2000节点预算；搜索仅覆盖已索引节点。':'显示与复制不修改底层数据；数组按需加载，类型保持原始名称。';
}
function search(jump=true){const q=$('#search').value.toLowerCase().trim();if(q&&!state.searchMemory)state.searchMemory={expanded:new Set(state.expanded),loaded:new Map(state.loaded)};if(!q&&state.searchMemory){state.expanded=state.searchMemory.expanded;state.loaded=state.searchMemory.loaded;state.searchMemory=null;}state.matches=q?[...state.nodes.values()].filter(n=>[String(n.key),path(n.parts),isContainer(n.value)?'':JSON.stringify(n.value)].join('\n').toLowerCase().includes(q)).map(n=>n.id):[];state.match=-1;if(jump&&state.matches.length){state.match=0;state.selected=state.matches[0];reveal(state.selected);}render();if(jump&&state.matches.length)scrollSelected();}
function scrollSelected(){const row=$$('[data-node]').find(e=>e.dataset.node===state.selected);row?.scrollIntoView({block:'nearest'});if(state.mode!=='tree')toast('匹配路径：'+$('#path').textContent);}
function jump(direction){if(!state.matches.length)return;state.match=(state.match+direction+state.matches.length)%state.matches.length;state.selected=state.matches[state.match];reveal(state.selected);render();scrollSelected();}
function load(reset=true){const text=fixtures[$('#fixture').value];$('#bytes').textContent=new TextEncoder().encode(text).length.toLocaleString()+' B';try{state.parsed=JSON.parse(text);state.valid=true;state.error='';state.visible=masked(state.parsed);}catch(error){state.valid=false;state.error=error.message;state.parsed=null;state.visible=null;state.mode='raw';}
 state.nodes=new Map();if(state.valid)index(state.visible);if(reset){state.searchMemory=null;state.expanded=new Set(['','/data']);state.loaded=new Map();state.full=new Set();state.selected='';$('#search').value='';state.matches=[];state.match=-1;}else{if(!state.nodes.has(state.selected))state.selected='';}if(!reset&&$('#search').value)search();else render();
}
$('#fixture').onchange=()=>{state.mode='tree';load();};$('#sensitive').onchange=()=>{load(false);toast($('#sensitive').checked?'只展示内置演示敏感值；复制/搜索同步更新':'显示、复制和搜索均恢复遮蔽');};
$('#search').oninput=()=>search();$('#clear-search').onclick=()=>{$('#search').value='';search(false);};$('#next').onclick=()=>jump(1);$('#prev').onclick=()=>jump(-1);
$$('[data-mode]').forEach(b=>b.onclick=()=>{state.mode=b.dataset.mode;render();});$('#wrap').onchange=render;
$('#expand').onclick=()=>{state.expanded=new Set([...state.nodes.values()].filter(n=>n.parts.length<2&&isContainer(n.value)).map(n=>n.id));render();};$('#collapse').onclick=()=>{state.expanded=new Set();render();};
$('#tree').onclick=e=>{const toggle=e.target.closest('[data-toggle]');if(toggle&&!toggle.disabled){const id=toggle.dataset.toggle;if(state.expanded.has(id))state.expanded.delete(id);else state.expanded.add(id);state.selected=id;render();return;}
 const more=e.target.closest('[data-more]');if(more){const id=more.dataset.more;state.loaded.set(id,(state.loaded.get(id)||20)+20);render();return;}
 const long=e.target.closest('[data-long]');if(long){const id=long.dataset.long;if(state.full.has(id))state.full.delete(id);else state.full.add(id);state.selected=id;render();return;}
 const row=e.target.closest('[data-node]');if(row){state.selected=row.dataset.node;render();if(e.target.closest('[data-copy]'))copyNode('json');}
};
function copyNode(format){const n=state.nodes.get(state.selected);if(!n)return;copy(format==='path'?path(n.parts):format==='value'&&typeof n.value==='string'?n.value:JSON.stringify(n.value,null,2),format==='path'?'JSONPath':format==='value'?'当前字段值':'当前子树 JSON');}
$('#copy-value').onclick=()=>copyNode('value');$('#copy-json').onclick=()=>copyNode('json');$('#copy-pointer').onclick=()=>{const n=state.nodes.get(state.selected);if(n)copy(n.id,'JSON Pointer');};$('#copy-path').onclick=()=>copyNode('path');$('#copy-all').onclick=()=>copy(state.valid?JSON.stringify(state.visible,null,2):shownText(),'当前显示 JSON');
$('#tree').onkeydown=e=>{const rows=$$('[data-node]');let i=rows.findIndex(r=>r.dataset.node===state.selected);const n=state.nodes.get(state.selected);if(e.key==='ArrowDown'||e.key==='ArrowUp'){e.preventDefault();i=Math.min(rows.length-1,Math.max(0,i+(e.key==='ArrowDown'?1:-1)));state.selected=rows[i]?.dataset.node||'';render();scrollSelected();$$('[data-node]').find(r=>r.dataset.node===state.selected)?.focus();}else if(n&&(e.key==='ArrowRight'||e.key==='ArrowLeft'||e.key==='Enter')){e.preventDefault();if(e.key==='ArrowLeft')state.expanded.delete(n.id);else if(isContainer(n.value))state.expanded.add(n.id);render();$$('[data-node]').find(r=>r.dataset.node===state.selected)?.focus();}};
document.onkeydown=e=>{if((e.ctrlKey||e.metaKey)&&e.key.toLowerCase()==='f'){e.preventDefault();$('#search').focus();$('#search').select();}if(e.key==='Enter'&&document.activeElement===$('#search')){e.preventDefault();jump(e.shiftKey?-1:1);}};
$('#theme').onclick=()=>{const dark=document.documentElement.dataset.theme!=='dark';document.documentElement.dataset.theme=dark?'dark':'light';$('#theme').textContent=dark?'切换浅色':'切换深色';};
load();window.jsonPrototypeState=()=>({mode:state.mode,valid:state.valid,selected:state.selected,path:$('#path').textContent,pointer:state.selected,matches:state.matches.length,rows:$$('[data-node]').length,expanded:[...state.expanded],lastCopy:state.lastCopy,visible:state.visible});
