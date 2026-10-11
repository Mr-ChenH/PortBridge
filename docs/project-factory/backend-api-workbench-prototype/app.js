'use strict';
const $ = selector => document.querySelector(selector);
const $$ = selector => [...document.querySelectorAll(selector)];
const escapeHtml = value => String(value ?? '').replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const initialRequests = [
 {id:'query',name:'查询用户',method:'GET',path:'/users/{id}',folder:'用户',description:'通过用户 ID 获取基本信息。需要 Bearer 认证；用户不存在时返回 404。',pathParam:true,query:true},
 {id:'list',name:'用户列表',method:'GET',path:'/users',folder:'用户',description:'分页查询用户列表，可按名称筛选。',query:true},
 {id:'create',name:'创建用户',method:'POST',path:'/users',folder:'用户',description:'创建新用户，name 为必填字段。',body:true},
 {id:'login',name:'用户登录',method:'POST',path:'/auth/login',folder:'认证',description:'使用账号与密码登录，返回本环境可复用的访问 Token。',body:true,noAuth:true},
 {id:'logout',name:'退出登录',method:'POST',path:'/auth/logout',folder:'认证',description:'结束当前登录会话。'},
 {id:'order',name:'订单详情',method:'GET',path:'/orders/{id}',folder:'订单',description:'查看订单状态、金额和明细。',pathParam:true},
 {id:'orders',name:'订单列表',method:'GET',path:'/orders',folder:'订单',description:'查询当前用户的订单。',query:true},
 {id:'health',name:'服务健康状态',method:'GET',path:'/health',folder:'未分类',description:'查看服务是否准备好处理请求。',noAuth:true}
];
let state;
let toastTimer;
const examples = req => req.id === 'login' ? {access_token:'DEMO_ACCESS_TOKEN_ONLY',expires_in:3600} : req.id === 'health' ? {status:'ready'} : {id:42,name:'Alice',email:'alice@example.test'};
const defaultBody = req => req.id === 'login' ? '{\n  "username": "demo",\n  "password": ""\n}' : '{\n  "name": "Alice",\n  "email": "alice@example.test"\n}';
function current(){return state.requests.find(r=>r.id===state.current);}
function draft(id=state.current){
 if (!state.drafts[id]) {
  const req=state.requests.find(r=>r.id===id);
  state.drafts[id]={url:`{{base_url}}${req.path}`,id:'42',query:'',body:req.body?defaultBody(req):'',dirty:false,mode:req.manual?'debug':'docs',tab:'params',responseTab:'body',response:null,auth:'inherit'};
 }
 return state.drafts[id];
}
function notice(message){$('#status').textContent=message;$('#toast').textContent=message;$('#toast').hidden=false;clearTimeout(toastTimer);toastTimer=setTimeout(()=>$('#toast').hidden=true,2600);}
function syncDirty(){const d=draft();$('#saved-state').textContent=d.dirty?'● 未保存修改':'已保存';$('#saved-state').classList.toggle('dirty',d.dirty);$('#save').disabled=!d.dirty;renderTabs();renderTree();}
function markDirty(){const d=draft();d.dirty=true;const t=state.tabs.find(t=>t.id===state.current);if(t)t.pinned=true;syncDirty();resolveUrl();}
function save(){draft().dirty=false;state.saved[state.current]=structuredClone(draft());syncDirty();notice('请求已保存到演示内存，尚未发送');}
function guard(action){
 if(!draft().dirty){action();return;}
 state.pending=action;$('#unsaved').showModal();
}
function renderTree(){
 const search=$('#search').value.toLowerCase().trim();
 const groups=[...new Set(state.requests.map(r=>r.folder))];
 const displayed=state.requests.filter(r=>[r.name,r.path,r.folder,r.method].join(' ').toLowerCase().includes(search));
 $('#tree').innerHTML=groups.map(folder=>{
  const rows=displayed.filter(r=>r.folder===folder);if(!rows.length)return '';
  const open=search.length>0||!state.collapsed.has(folder);
  return `<section class="folder"><button class="folder-toggle" data-folder="${escapeHtml(folder)}" aria-expanded="${open}"><span class="chevron">${open?'⌄':'›'}</span><span class="foldericon">▱</span><span>${escapeHtml(folder)}</span><small>${rows.length}</small></button><div ${open?'':'hidden'}>${rows.map(r=>`<button class="tree-request ${r.id===state.current?'active':''}" data-request="${r.id}" aria-current="${r.id===state.current?'page':'false'}" title="${escapeHtml(r.method+' '+r.path)}"><span class="method ${r.method.toLowerCase()}">${r.method}</span><span class="label">${escapeHtml(r.name)}</span>${state.drafts[r.id]?.dirty?'<span class="local-dot" title="未保存修改">•</span>':''}</button>`).join('')}</div></section>`;
 }).join('')||'<div class="folder-empty">没有匹配接口。<br>试试方法、路径或分类名称。</div>';
 $('#project-count').textContent=`${state.requests.length} 个接口 · ${groups.length} 个分类`;
 $('#collapse-all').textContent=state.collapsed.size===groups.length?'全部展开':'全部折叠';
}
function renderTabs(){
 $('#opened-tabs').innerHTML=state.tabs.map(t=>{
  const req=state.requests.find(r=>r.id===t.id);
  return `<button class="opened-tab ${t.id===state.current?'active':''} ${t.pinned?'':'preview'}" data-tab-id="${t.id}" title="${t.pinned?'已固定':'预览；双击固定'}"><span class="method ${req.method.toLowerCase()}">${req.method}</span><span class="tab-label">${escapeHtml(req.name)}</span><span class="pin-button" ${t.pinned&&state.tabs.length>1?`data-close-tab="${t.id}" title="关闭标签"`:''}>${draft(t.id).dirty?'●':t.pinned&&state.tabs.length>1?'×':t.pinned?'':'◇'}</span></button>`;
 }).join('');
}
function selectRequest(id,pin=false){
 if(id===state.current){if(pin){state.tabs.find(t=>t.id===id).pinned=true;renderTabs();}return;}
 guard(()=>{
  if(!state.tabs.some(t=>t.id===id)){
   const preview=state.tabs.findIndex(t=>!t.pinned);
   if(preview>=0)state.tabs.splice(preview,1,{id,pinned:pin});else state.tabs.push({id,pinned:pin});
  }else if(pin)state.tabs.find(t=>t.id===id).pinned=true;
  state.current=id;state.collapsed.delete(current().folder);render();notice(`${current().name} · ${draft().mode==='docs'?'正在查看接口定义':'正在编辑请求'}，未发送`);
 });
}
function paramsTable(req){
 const fields=[...(req.pathParam?[['id','path','string','用户或订单 ID','42',true]]:[]),...(req.query?[['q','query','string','可选筛选关键字','Alice',false]]:[])];
 if(!fields.length)return '<p class="field-caption">该接口没有定义路径或 Query 参数。</p>';
 return `<table class="data-table"><thead><tr><th>参数</th><th>位置</th><th>类型</th><th>说明</th><th>文档示例</th></tr></thead><tbody>${fields.map(([name,where,type,description,example,required])=>`<tr><td><code>${name}</code>${required?'<span class="required">必填</span>':''}</td><td><span class="pill">${where}</span></td><td><code>${type}</code></td><td>${description}</td><td><code>${example}</code></td></tr>`).join('')}</tbody></table>`;
}
function renderDocs(){
 const req=current();
 $('#docs').innerHTML=`<div class="endpoint"><span class="method ${req.method.toLowerCase()}">${req.method}</span><code>${escapeHtml(req.path)}</code><button data-start-debug class="textbutton">进入调试 →</button></div><p class="doc-description">${escapeHtml(req.description)}</p><div class="doc-meta"><span>认证 <b class="pill">${req.noAuth?'无认证':'Bearer'}</b></span><span>分类 <b class="pill">${escapeHtml(req.folder)}</b></span><span>定义版本 <b class="pill">v1.8</b></span></div><section class="doc-section"><h3>请求参数</h3>${paramsTable(req)}</section>${req.body?`<section class="doc-section"><h3>请求体 <small>application/json</small></h3><div class="code-card"><div class="code-header"><span>文档示例 · 不含登录密码</span><button data-example class="textbutton">填入调试草稿</button></div><pre>${escapeHtml(defaultBody(req))}</pre></div></section>`:''}<section class="doc-section"><h3>响应定义 <small>200 · application/json</small></h3><div class="doc-columns"><div class="code-card"><div class="code-header">数据结构</div>${Object.keys(examples(req)).map(key=>`<div class="schema-line"><code>${key}</code><small>${typeof examples(req)[key]==='number'?'integer':'string'}</small><span>${key==='access_token'?'敏感值':key==='id'?'唯一标识':'返回字段'}</span></div>`).join('')}<div class="schema-line"><small>必填项以定义为准</small></div></div><div class="code-card"><div class="code-header">文档示例 · 非实际响应</div><pre>${escapeHtml(JSON.stringify({...examples(req),...(req.id==='login'?{access_token:'[已遮蔽]'}:{})},null,2))}</pre></div></div></section><details class="doc-disclosure"><summary>定义来源与转换说明</summary><p>http://localhost:8080/openapi.json</p><p>说明来自导入时的定义快照；修改调试参数不会修改接口定义。</p><button data-open="update" class="textbutton">读取最新定义并预览更新 →</button></details>`;
}
function setMode(mode){draft().mode=mode;renderMode();notice(mode==='docs'?'查看接口定义；文档示例不是实际响应':'填写当前请求；只有明确点击发送才调用');}
function renderMode(){const d=draft();$('#docs').hidden=d.mode!=='docs';$('#debug').hidden=d.mode!=='debug';for(const mode of ['docs','debug']){const button=$('#mode-'+mode);button.classList.toggle('active',d.mode===mode);button.setAttribute('aria-selected',d.mode===mode);}$('#definition-note').textContent=current().manual?'自由请求 · 未关联接口定义':d.mode==='docs'?'导入定义 · 只读快照':'本地请求配置 · 可编辑';if(d.mode==='debug')renderDebug();}
function renderDebug(){const req=current(),d=draft();$('#url').value=d.url;$('#debug-method').textContent=req.method;$('#debug-method').className='method '+req.method.toLowerCase();$('#sensitive').checked=state.sensitive;$$('[data-tab]').forEach(button=>{button.classList.toggle('active',button.dataset.tab===d.tab);button.setAttribute('aria-selected',button.dataset.tab===d.tab);});renderFields();resolveUrl();renderResponse();}
function renderFields(){const req=current(),d=draft();let content='';
 if(d.tab==='params')content=`<div class="params-title"><b>路径与 Query 参数</b><small>参数值只影响当前请求</small></div>${req.pathParam||req.query?`<table class="data-table"><thead><tr><th>参数</th><th>位置</th><th>当前值</th><th>说明</th></tr></thead><tbody>${req.pathParam?`<tr><td><code>id</code><span class="required">必填</span></td><td><span class="pill">path</span></td><td><input id="parameter-id" value="${escapeHtml(d.id)}" aria-label="路径参数 id"></td><td>用户或订单 ID</td></tr>`:''}${req.query?`<tr><td><code>q</code></td><td><span class="pill">query</span></td><td><input id="parameter-query" value="${escapeHtml(d.query)}" placeholder="选填" aria-label="查询参数 q"></td><td>筛选关键字</td></tr>`:''}</tbody></table>`:'<p class="field-caption">该接口没有路径或 Query 参数。</p>'}`;
 if(d.tab==='body')content=req.body?`<p class="field-caption">JSON · application/json</p><textarea id="body-input" aria-label="JSON 请求体" spellcheck="false">${escapeHtml(d.body)}</textarea>`:'<p class="field-caption">该接口没有定义请求体。</p>';
 if(d.tab==='headers')content='<p class="field-caption">当前请求头</p><table class="data-table"><thead><tr><th>名称</th><th>值</th><th>来源</th></tr></thead><tbody><tr><td><code>Accept</code></td><td><code>application/json</code></td><td>请求</td></tr><tr><td><code>Authorization</code></td><td>[发送时生成]</td><td>项目认证</td></tr></tbody></table>';
 if(d.tab==='auth')content=`<p class="field-caption">接口定义要求 ${req.noAuth?'无认证':'Bearer'}。实际认证取决于本地配置。</p><label>认证方式 <select id="auth-kind"><option value="inherit" ${d.auth==='inherit'?'selected':''}>继承项目认证</option><option value="none" ${d.auth==='none'?'selected':''}>无认证</option></select></label><div class="notice">${req.noAuth?'该接口无需认证。':'项目 Bearer 引用 {{access_token}}。登录响应提取到当前环境后，可供后续请求复用。'}</div><button data-open="settings" class="outline">配置项目认证</button>`;
 if(d.tab==='checks')content=req.id==='login'?'<h3>响应提取</h3><table class="data-table"><thead><tr><th>JSON 路径</th><th>运行变量</th><th>作用域</th></tr></thead><tbody><tr><td><code>$.access_token</code></td><td><code>access_token</code></td><td>当前环境 · 敏感</td></tr></tbody></table>':'<h3>响应断言</h3><table class="data-table"><thead><tr><th>检查</th><th>预期</th></tr></thead><tbody><tr><td>HTTP 状态码</td><td><code>200</code></td></tr></tbody></table><p class="field-caption" style="margin-top:12px">顺序联调使用已保存请求及当前环境。</p>';
 if(d.tab==='options')content='<div class="settings-row"><span>超时</span><code>10,000 ms</code></div><div class="settings-row"><span>响应上限</span><code>2 MiB</code></div><p class="field-caption">高级执行选项在此设置，不占用主要编辑区域。</p>';
 $('#debug-fields').innerHTML=content;
}
function resolveUrl(){const d=draft(),base=state.env==='dev'?'http://localhost:8080':'https://staging.example.test';let url=d.url.replace('{{base_url}}',base).replace('{id}',encodeURIComponent(d.id));if(d.query)url+=(url.includes('?')?'&':'?')+'q='+encodeURIComponent(d.query);$('#resolved-url').textContent=url;$('#auth-status').textContent=current().noAuth||d.auth==='none'?'无认证':'继承项目认证 · Bearer';return url;}
function mask(value){if(state.sensitive)return value;const copy=structuredClone(value);function walk(o){for(const k of Object.keys(o)){if(/token|authorization|password/i.test(k))o[k]='[已遮蔽]';else if(o[k]&&typeof o[k]==='object')walk(o[k]);}}walk(copy);return copy;}
function renderResponse(){const d=draft(),r=d.response;$$('[data-response]').forEach(b=>{b.classList.toggle('active',b.dataset.response===d.responseTab);b.setAttribute('aria-selected',b.dataset.response===d.responseTab);});$('#copy-response').disabled=!r;if(!r){$('#response-summary').innerHTML='<span>尚未发送</span>';$('#response-content').innerHTML='<div class="response-empty"><span class="empty-symbol">↗</span><strong>准备好参数后发送请求</strong><p>这里显示实际响应；原型发送仅生成本地示例。</p></div>';return;}$('#response-summary').innerHTML=`<span class="success">200 OK</span><span>模拟 · 128 ms</span><span>${JSON.stringify(r.body).length} B</span><span>${r.time}</span><span>${r.env==='dev'?'开发环境':'测试环境'} · 本次记录</span>`;const value=d.responseTab==='sent'?mask(r.snapshot):d.responseTab==='headers'?{'content-type':'application/json','x-request-id':r.requestId}:mask(r.body);$('#response-content').innerHTML=`<pre>${escapeHtml(JSON.stringify(value,null,2))}</pre>`;}
function send(){
 const req=current(),d=draft(),error=$('#inline-error');error.hidden=true;
 if(req.pathParam&&!d.id.trim()){error.textContent='请填写必填路径参数 id。';error.hidden=false;$('#parameter-id')?.focus();notice('未发送：路径参数 id 不能为空');return;}
 if(!d.url.trim()){error.textContent='请填写请求 URL。';error.hidden=false;return;}
 if(req.body){try{JSON.parse(d.body);}catch{error.textContent='JSON 请求体格式无效，未发送。';error.hidden=false;return;}}
 const time=new Date().toLocaleTimeString('zh-CN',{hour12:false}),id='demo-'+(state.history.length+1);
 const snapshot={method:req.method,url:resolveUrl(),headers:{Accept:'application/json',...(!req.noAuth&&d.auth!=='none'?{Authorization:'Bearer DEMO_ACCESS_TOKEN_ONLY'}:{})},environment:state.env==='dev'?'开发环境':'测试环境'};
 const result={requestId:id,id:req.id,name:req.name,time,env:state.env,body:examples(req),snapshot};d.response=result;state.history.unshift(structuredClone(result));renderResponse();$('#history-count').textContent=state.history.filter(h=>h.id===state.current).length;notice('模拟请求完成；历史保留该次环境和发送配置');
}
function render(){const req=current();$('#request-title').textContent=req.name;$('#breadcrumb').textContent=`用户服务 / ${req.folder} / ${req.name}`;$('#inline-error').hidden=true;$('#history-count').textContent=state.history.filter(h=>h.id===req.id).length;renderDocs();renderMode();syncDirty();}
function openPanel(type){
 $('#projectmenu').hidden=true;$('#requestmenu').hidden=true;$('#project-menu-toggle').setAttribute('aria-expanded','false');state.panel=type;const panel=$('#panel');$('#panel-eyebrow').textContent=type==='history'?current().name:'用户服务';
 if(type==='update'){state.updateRead=false;state.updateSelected=new Set(['query']);renderUpdate();}
 if(type==='import'){state.importRead=false;state.importSelected=new Set();renderImport();}
 if(type==='history')renderHistory();
 if(type==='settings')renderSettings();
 if(type==='move')renderMove();
 if(!panel.open)panel.showModal();
}
function buttons(content){$('#panel-actions').innerHTML=content;}
function renderUpdate(){
 $('#panel-title').textContent='更新接口定义';
 const source='<div class="sourcecard"><strong>OpenAPI 3.2 · 当前来源</strong><code>http://localhost:8080/openapi.json</code><p>上次导入：v1.8 · 读取只获取接口定义，不发送业务请求</p></div>';
 if(!state.updateRead){$('#panel-body').innerHTML=source+'<p class="intro">读取后查看定义变化，再决定哪些更新应用到当前项目。</p><details class="advanced"><summary>文档访问认证与来源设置</summary><p>文档凭据只用于本次读取，和业务认证分开。</p><label>认证方式<select><option>无认证</option><option>Bearer</option></select></label></details>';buttons('<button data-close class="outline">取消</button><button id="read-update" class="primary">模拟读取最新定义</button>');return;}
 $('#panel-body').innerHTML=source+'<div class="summarycards"><div><b>1</b><span>说明变更</span></div><div><b>1</b><span>可选新增</span></div><div><b>1</b><span>定义未返回</span></div></div><p class="intro">已有接口默认选中。新增接口由你勾选；未返回接口保留本地。</p><div class="diffrow"><label><input type="checkbox" data-update-select="query" '+(state.updateSelected.has('query')?'checked':'')+'><span class="method get">GET</span><div><b>查询用户</b><small>/users/{id} · 说明增加字段用途</small></div></label><span class="pill">说明变更</span></div><div class="diffdetail"><p><small>原定义</small>　获取用户基本信息</p><p><small>新定义</small>　获取用户基本信息及账号状态</p><p><small>本地影响</small>　参数、Body、认证、分类和运行 Token 保留</p></div><div class="diffrow"><label><input type="checkbox" data-update-select="audit" '+(state.updateSelected.has('audit')?'checked':'')+'><span class="method get">GET</span><div><b>用户操作记录</b><small>/users/{id}/audit · 将归入用户分类</small></div></label><span class="pill">新增</span></div><div class="diffrow"><label><span class="method post">POST</span><div><b>退出登录</b><small>/auth/logout · 当前定义未返回，本地保留</small></div></label><span class="pill">保留</span></div><details class="advanced"><summary>执行字段的更新策略 · 默认全部保留本地</summary>'+['名称','分类','地址/方法','参数/请求头','Body','认证配置'].map((label,i)=>`<label>${label}<select data-policy="${i}"><option value="keep">保留本地</option><option value="safe">仅更新未编辑字段，冲突保留</option><option value="remote">采用远端定义</option></select></label>`).join('')+'</details><div id="policy-impact" class="notice">只更新所选说明；运行 Token、断言和提取规则保留。</div>';buttons(`<button data-close class="outline">取消</button><button id="apply-update" class="primary" ${state.updateSelected.size?'':'disabled'}>确认更新 ${state.updateSelected.size} 项</button>`);
}
function renderImport(){
 $('#panel-title').textContent='导入后端接口';
 if(!state.importRead){$('#panel-body').innerHTML='<p class="intro">从 OpenAPI / Swagger 定义建立接口目录和调试请求。</p><div class="field"><label for="import-url">接口定义 URL</label><input id="import-url" value="http://localhost:8080/openapi.json"><small>也可以在正式实现中选择 JSON / YAML 文件。</small></div><details class="advanced"><summary>文档认证与更多获取设置</summary><p>401 / 403 时展开，填写本次文档访问凭据。</p></details>';buttons('<button data-close class="outline">取消</button><button id="read-import" class="primary">模拟读取接口定义</button>');return;}
 $('#panel-body').innerHTML='<p class="intro">用户服务 · OpenAPI 3.2 · 3 个示例接口</p><h3>选择接口</h3>'+[{id:'i-query',name:'查询用户',path:'/users/{id}',method:'GET'},{id:'i-login',name:'用户登录',path:'/auth/login',method:'POST'},{id:'i-audit',name:'用户操作记录',path:'/users/{id}/audit',method:'GET'}].map(r=>`<div class="diffrow"><label><input type="checkbox" data-import-select="${r.id}" ${state.importSelected.has(r.id)?'checked':''}><span class="method ${r.method.toLowerCase()}">${r.method}</span><div><b>${r.name}</b><small>${r.path}</small></div></label></div>`).join('')+'<h3 style="margin-top:24px">保存到项目</h3><div class="field"><label for="import-project">新项目名称</label><input id="import-project" value="用户服务（导入）"></div><div class="field"><label for="import-base">业务服务地址</label><input id="import-base" value="http://localhost:8080"><small>只创建环境模板，导入不会发送。</small></div><div class="notice">分类方式：按第一个 tag。已有项目不被覆盖。</div>';buttons(`<button data-close class="outline">取消</button><button id="apply-import" class="primary" disabled>演示到此 · 未创建真实项目</button>`);$('#panel-actions').insertAdjacentHTML('afterbegin',`<small>已选 <span id="import-selected-count">${state.importSelected.size}</span> 项</small>`);
}
function renderHistory(){
 $('#panel-title').textContent='请求历史';const rows=state.history.filter(r=>r.id===state.current);$('#panel-body').innerHTML='<p class="intro">仅显示当前接口。点击记录查看当时的响应和发送配置，不重新发送。</p>'+(!rows.length?'<div class="response-empty"><span class="empty-symbol">◷</span><strong>还没有发送记录</strong><p>在调试请求中模拟发送后再查看。</p></div>':rows.map(r=>`<button class="historyrow" data-history="${r.requestId}"><span class="success">200</span><div><b>${escapeHtml(r.name)}</b><small>${r.env==='dev'?'开发环境':'测试环境'} · ${escapeHtml(r.snapshot.url)} · 模拟</small></div><small>${r.time}</small></button>`).join(''));buttons('<button data-close class="outline">关闭</button>');
}
function renderSettings(){
 $('#panel-title').textContent='项目与环境';$('#panel-body').innerHTML='<h3>当前环境</h3><div class="field"><label>环境名称</label><input value="'+(state.env==='dev'?'开发环境':'测试环境')+'" readonly></div><div class="field"><label>base_url</label><input value="'+(state.env==='dev'?'http://localhost:8080':'https://staging.example.test')+'" readonly></div><h3>公共认证</h3><div class="sourcecard"><strong>Bearer · {{access_token}}</strong><p>运行 Token 与定义分开，切换环境不自动登录或发送。</p></div><details class="advanced"><summary>运行变量</summary><p>演示值：access_token = [已遮蔽]</p></details><p class="intro">这里只展示信息层级，编辑环境及其他高级设置留给原生配置窗口。</p>';buttons('<button data-close class="outline">关闭</button>');
}
function renderMove(){const req=current();$('#panel-title').textContent='调整接口分类';$('#panel-body').innerHTML=`<p class="intro">${escapeHtml(req.name)} · 保留请求 ID 和内容</p><div class="field"><label for="move-to">目标分类</label><select id="move-to">${[...new Set(state.requests.map(r=>r.folder))].map(folder=>`<option ${folder===req.folder?'selected':''}>${escapeHtml(folder)}</option>`).join('')}</select></div>`;buttons('<button data-close class="outline">取消</button><button id="apply-move" class="primary">保存分类</button>');}
function reset(){state={requests:structuredClone(initialRequests),current:'query',drafts:{},saved:{},tabs:[{id:'query',pinned:false}],collapsed:new Set(['认证','订单','未分类']),env:'dev',sensitive:false,history:[],pending:null};$('#search').value='';$('#environment').value='dev';$('.app').classList.remove('sidebar-hidden');$('#source-caption').textContent='OpenAPI 3.2 · 手动更新';if($('#panel').open)$('#panel').close();if($('#unsaved').open)$('#unsaved').close();render();}
$('#search').addEventListener('input',renderTree);
$('#tree').addEventListener('click',e=>{const folder=e.target.closest('[data-folder]');if(folder){const id=folder.dataset.folder;if(state.collapsed.has(id))state.collapsed.delete(id);else state.collapsed.add(id);renderTree();return;}const req=e.target.closest('[data-request]');if(req)selectRequest(req.dataset.request);});
$('#tree').addEventListener('dblclick',e=>{const r=e.target.closest('[data-request]');if(r)selectRequest(r.dataset.request,true);});
$('#opened-tabs').addEventListener('click',e=>{const close=e.target.closest('[data-close-tab]');if(close){const id=close.dataset.closeTab;const remove=()=>{state.tabs=state.tabs.filter(t=>t.id!==id);if(state.current===id)state.current=state.tabs.at(-1).id;render();notice('已关闭标签，保存的请求和历史保留');};if(id===state.current)guard(remove);else remove();return;}const t=e.target.closest('[data-tab-id]');if(t)selectRequest(t.dataset.tabId);});
$('#opened-tabs').addEventListener('dblclick',e=>{const t=e.target.closest('[data-tab-id]');if(t)selectRequest(t.dataset.tabId,true);});
$('#collapse-all').onclick=()=>{const groups=[...new Set(state.requests.map(r=>r.folder))];state.collapsed=state.collapsed.size===groups.length?new Set():new Set(groups);renderTree();};
$('#mode-docs').onclick=()=>setMode('docs');$('#mode-debug').onclick=()=>setMode('debug');$('#save').onclick=save;$('#send').onclick=send;
$('#history-open').onclick=()=>openPanel('history');$('#source-open').onclick=()=>openPanel('update');$('#import-open').onclick=()=>openPanel('import');$('#settings').onclick=()=>openPanel('settings');$('#environment-settings').onclick=()=>openPanel('settings');$('#move-folder').onclick=()=>openPanel('move');
$('#project-menu-toggle').onclick=()=>{const b=$('#project-menu-toggle');$('#projectmenu').hidden=!$('#projectmenu').hidden;b.setAttribute('aria-expanded',!$('#projectmenu').hidden);};$('#request-menu-toggle').onclick=()=>{$('#requestmenu').hidden=!$('#requestmenu').hidden;$('#request-menu-toggle').setAttribute('aria-expanded',!$('#requestmenu').hidden);};
$('#url').addEventListener('input',()=>{draft().url=$('#url').value;markDirty();});
$('#environment').addEventListener('change',()=>{state.env=$('#environment').value;resolveUrl();notice('已切换环境；保留请求参数，不自动发送或登录');});
$('#debug-fields').addEventListener('input',e=>{const d=draft();if(e.target.id==='parameter-id')d.id=e.target.value;else if(e.target.id==='parameter-query')d.query=e.target.value;else if(e.target.id==='body-input')d.body=e.target.value;else return;markDirty();});
$('#debug-fields').addEventListener('change',e=>{if(e.target.id==='auth-kind'){draft().auth=e.target.value;markDirty();}});
$$('[data-tab]').forEach(b=>b.onclick=()=>{draft().tab=b.dataset.tab;renderDebug();});$$('[data-response]').forEach(b=>b.onclick=()=>{draft().responseTab=b.dataset.response;renderResponse();});
$('#sensitive').onchange=()=>{state.sensitive=$('#sensitive').checked;renderResponse();notice(state.sensitive?'当前预览显示演示敏感值；发送配置未改变':'当前预览已遮蔽敏感值');};
$('#copy-response').onclick=async()=>{const value=$('#response-content').textContent;try{await navigator.clipboard.writeText(value);notice('已复制当前显示内容');}catch{notice('浏览器不允许直接复制，请选择文本后复制');}};
$('#copy-path').onclick=async()=>{try{await navigator.clipboard.writeText(current().path);notice('已复制接口路径');}catch{notice('接口路径：'+current().path);}$('#requestmenu').hidden=true;};
$('#inspect-snapshot').onclick=()=>{$('#requestmenu').hidden=true;if(!draft().response){notice('当前接口尚无发送配置；请先模拟发送');return;}draft().mode='debug';draft().responseTab='sent';renderMode();};
$('#panel-close').onclick=()=>$('#panel').close();
$('#unsaved-cancel').onclick=()=>{state.pending=null;$('#unsaved').close();notice('继续编辑当前请求');};$('#unsaved-discard').onclick=()=>{const id=state.current;state.drafts[id]=state.saved[id]?structuredClone(state.saved[id]):undefined;const action=state.pending;state.pending=null;$('#unsaved').close();action();};$('#unsaved-save').onclick=()=>{save();const action=state.pending;state.pending=null;$('#unsaved').close();action();};
$('#unsaved').addEventListener('cancel',()=>state.pending=null);
$('#panel-body').addEventListener('change',e=>{
 const update=e.target.dataset.updateSelect;if(update){if(e.target.checked)state.updateSelected.add(update);else state.updateSelected.delete(update);$('#apply-update').textContent=`确认更新 ${state.updateSelected.size} 项`;$('#apply-update').disabled=!state.updateSelected.size;}
 const imported=e.target.dataset.importSelect;if(imported){if(e.target.checked)state.importSelected.add(imported);else state.importSelected.delete(imported);$('#import-selected-count').textContent=state.importSelected.size;}
 if(e.target.matches('[data-policy]')){const changed=$$('[data-policy]').filter(s=>s.value!=='keep');$('#policy-impact').textContent=changed.length?'已选择更新执行字段；需逐项核对。原型暂不应用高级策略，仅演示影响说明。':'只更新所选说明；运行 Token、断言和提取规则保留。';$('#apply-update').disabled=changed.length>0||state.updateSelected.size===0;}
});
document.addEventListener('click',e=>{
 if(e.target.closest('[data-start-debug]'))setMode('debug');
 if(e.target.closest('[data-example]')){setMode('debug');draft().tab='body';renderDebug();notice('已展示示例草稿；正式实现需确认覆盖或仅填空值');}
 const open=e.target.closest('[data-open]');if(open)openPanel(open.dataset.open);
 if(e.target.closest('[data-close]'))$('#panel').close();
 if(e.target.closest('#read-update')){state.updateRead=true;renderUpdate();notice('模拟定义读取完成，请核对差异；业务请求未发送');}
 if(e.target.closest('#apply-update'))guard(()=>{
  if(state.updateSelected.has('query'))state.requests.find(r=>r.id==='query').description='获取用户基本信息及账号状态。需要 Bearer 认证。';
  if(state.updateSelected.has('audit')&&!state.requests.some(r=>r.id==='audit'))state.requests.push({id:'audit',name:'用户操作记录',method:'GET',path:'/users/{id}/audit',folder:'用户',pathParam:true,description:'查询指定用户的操作记录。'});
  $('#source-caption').textContent='OpenAPI 3.2 · 已确认更新';$('#panel').close();render();notice('已更新所选定义；本地执行配置和未返回接口保留，未发送');
 });
 if(e.target.closest('#read-import')){state.importRead=true;renderImport();notice('模拟读取完成，选择接口并核对项目和服务地址');}
 if(e.target.closest('#apply-move')){current().folder=$('#move-to').value;$('#panel').close();render();notice('已调整演示分类；请求 ID、内容与历史保留');}
 const history=e.target.closest('[data-history]');if(history){const r=state.history.find(r=>r.requestId===history.dataset.history);draft().response=structuredClone(r);draft().mode='debug';draft().responseTab='body';$('#panel').close();renderMode();notice('查看历史响应及当时配置，不重新发送');}
});
$('#new-request').onclick=()=>guard(()=>{const id='manual-'+state.requests.length;state.requests.push({id,name:'新请求',method:'GET',path:'/',folder:'未分类',description:'自由调试请求，尚未关联接口定义。',manual:true,noAuth:true});state.current=id;state.tabs.push({id,pinned:true});draft().dirty=true;state.collapsed.delete('未分类');render();notice('已开始新草稿，保存后加入正式请求库；原型只在内存演示');});
$('#sidebar-toggle').onclick=()=>{$('.app').classList.toggle('sidebar-hidden');const hidden=$('.app').classList.contains('sidebar-hidden');$('#sidebar-toggle').setAttribute('aria-label',hidden?'展开接口目录':'折叠接口目录');};
$('#theme').onclick=()=>{const dark=document.documentElement.dataset.theme!=='dark';document.documentElement.dataset.theme=dark?'dark':'light';$('#theme').textContent=dark?'切换浅色':'切换深色';};$('#reset').onclick=()=>{reset();notice('演示已重置；没有读写真实项目');};
document.addEventListener('keydown',e=>{if((e.ctrlKey||e.metaKey)&&e.key.toLowerCase()==='k'){e.preventDefault();$('.app').classList.remove('sidebar-hidden');$('#search').focus();}if((e.ctrlKey||e.metaKey)&&e.key.toLowerCase()==='s'){e.preventDefault();if(!$('#panel').open&&!$('#unsaved').open)save();}if((e.ctrlKey||e.metaKey)&&e.key==='Enter'){e.preventDefault();if(!$('#panel').open&&!$('#unsaved').open&&draft().mode==='debug')send();}});
reset();
window.prototypeState=()=>({current:state.current,mode:draft().mode,dirty:draft().dirty,tabs:structuredClone(state.tabs),historyCount:state.history.length,requestCount:state.requests.length,environment:state.env,sensitive:state.sensitive});
