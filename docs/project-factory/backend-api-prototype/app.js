'use strict';
const $ = id => document.getElementById(id);
const all = selector => [...document.querySelectorAll(selector)];
const esc = value => String(value ?? '').replace(/[&<>"']/g, ch => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[ch]));
const data = {
  users: [
    {id:'getUser',method:'GET',path:'/api/users/{id}',name:'查询用户',tag:'用户',description:'根据用户编号获取用户信息。接口要求登录后访问。',params:[{name:'id',in:'path',type:'integer',required:true,example:'42',description:'用户编号'},{name:'verbose',in:'query',type:'boolean',required:false,example:'false',description:'是否包含扩展信息'}],response:{id:42,name:'示例用户'},auth:'Bearer Token',ready:true},
    {id:'createUser',method:'POST',path:'/api/users',name:'创建用户',tag:'用户',description:'创建用户；name 为必填字段。',params:[],body:{name:'示例用户',email:'demo@example.test'},response:{id:43,name:'示例用户'},auth:'Bearer Token',ready:true},
    {id:'upload',method:'POST',path:'/api/users/{id}/avatar',name:'上传头像',tag:'文件',description:'使用 multipart/form-data 上传文件。',params:[{name:'id',in:'path',type:'integer',required:true,example:'42',description:'用户编号'}],response:{url:'/avatars/example.png'},auth:'Bearer Token',ready:false,reason:'第一期尚不支持 multipart 文件上传。可以阅读接口说明。'},
    {id:'legacy',method:'GET',path:'/api/legacy/users',name:'旧版用户列表',tag:'用户',description:'已弃用，请使用新版查询接口。',params:[],response:[{id:42}],auth:'无认证',ready:true,deprecated:true}
  ],
  orders:[{id:'getOrder',method:'GET',path:'/api/orders/{id}',name:'查询订单',tag:'订单',description:'查询订单详情。此处的 id 属于当前请求，不与用户编号共享。',params:[{name:'id',in:'path',type:'string',required:true,example:'ORD-01',description:'订单编号'}],response:{id:'ORD-01',status:'pending'},auth:'Bearer Token',ready:true}]
};
const state = {step:1,source:'url',phase:'idle',busy:false,generation:0,group:'users',loaded:new Set(),selected:new Set(),focused:'getUser',detail:'params',imported:[],current:null,editorTab:'params',values:{},body:'',drafts:{},sends:0,fileLabel:'',simulatedDocumentGets:0};
const errors = {
  '401':'接口文档需要认证（HTTP 401）。请检查文档访问设置后重新获取。',
  '403':'当前账号无权访问接口文档（HTTP 403）。请检查授权或更换文档来源。',
  '404':'未找到接口定义（HTTP 404）。文档可能已关闭或使用自定义地址。',
  html:'收到网页（HTTP 200），未取得接口定义。请填写 JSON 地址，例如 /v3/api-docs。',
  tls:'证书验证失败。正式实现可配置受信任 CA；不会忽略证书验证。',
  timeout:'获取超时。请检查地址与服务状态后重试。',
  size:'文档超过 8 MiB 上限。请选择更小的文档分组。',
  version:'检测到 OpenAPI 3.2。第一期支持 Swagger 2.0 / OpenAPI 3.0、3.1 JSON。'
};
function validUrl(value){try{const u=new URL(value);return ['http:','https:'].includes(u.protocol)&&!u.username&&!u.password&&!u.hash;}catch{return false;}}
function sourceValid(){return state.source==='file'?!!state.fileLabel:validUrl($(state.source==='url'?'documentUrl':'serviceUrl').value.trim());}
function sourceAddress(){return state.source==='file'?state.fileLabel:$(state.source==='url'?'documentUrl':'serviceUrl').value.trim();}
function status(text,error=false){$('fetchStatus').textContent=text;$('fetchStatus').classList.toggle('error',error);}
function candidates(){
  let values=[];
  if(state.source==='file')values=[state.fileLabel||'选择一个 JSON 文件'];
  else if(state.source==='url')values=[$('documentUrl').value||'填写接口定义 URL'];
  else {
    const base=$('serviceUrl').value.trim().replace(/\/$/,'');
    const paths={'Spring / Knife4j':['/v3/api-docs/swagger-config','/v3/api-docs','/swagger-resources','/v2/api-docs'],'FastAPI':['/openapi.json'],'ASP.NET Core':['/openapi/v1.json','/swagger/v1/swagger.json'],'NestJS':['/api-json'],'Gin':['/swagger/doc.json']}[$('framework').value];
    values=paths.map(path=>base+path);
  }
  $('candidates').replaceChildren(...values.map(value=>{const el=document.createElement('div');el.textContent=value;return el;}));
}
function invalidate(){
  if(state.busy)return;
  state.phase='idle';state.loaded.clear();state.selected.clear();$('fetchSummary').hidden=true;
  status('来源已更新，请重新获取。原型仅演示，不连接输入的地址。');candidates();update();
}
function summaryHtml(){return `<strong>${state.selected.size} 个请求</strong> · 新建项目与 ${esc($('newEnvironment').value.trim()||'未命名')} 环境<br>按 ${$('folderMode').value==='tags'?'第一个 tag':'统一文件夹'} 分类 · 示例库剩余容量 ${512-state.selected.size} / 512<br>文档 ${esc(sourceAddress())}<br>参数与业务认证在导入后配置；导入不会发送请求。`;}
function selectedOperations(){return data[state.group].filter(op=>state.selected.has(op.id));}
function importValid(){return !!$('newProject').value.trim()&&!!$('newEnvironment').value.trim()&&$('confirmTarget').checked&&($('targetMode').value==='document'||validUrl($('baseUrl').value.trim()))&&($('folderMode').value!=='one'||!!$('folderName').value.trim())&&state.selected.size>0;}
function update(){
  const step=state.step;
  [1,2,3].forEach(n=>{$('step'+n).hidden=n!==step;});
  all('[data-step]').forEach(b=>{const n=Number(b.dataset.step);b.disabled=state.busy||n>step;b.classList.toggle('active',n===step);if(n===step)b.setAttribute('aria-current','step');else b.removeAttribute('aria-current');});
  $('back').hidden=step===1;$('back').disabled=state.busy;
  $('step2').querySelector('.groupbar').hidden=state.source!=='service';
  $('close').disabled=state.phase==='committing';$('cancel').disabled=state.phase==='committing';
  all('#step1 input,#step1 select,#step1 .segments button,#sampleFile').forEach(el=>el.disabled=state.busy);
  $('readGroup').disabled=state.busy||state.loaded.has(state.group);$('group').disabled=state.busy;
  const primary=$('primary');
  if(step===1){primary.textContent=state.busy?'取消获取':state.phase==='ready'?'下一步：预览接口':state.source==='file'?'读取文件':state.source==='service'?'查找定义':'获取定义';primary.disabled=!state.busy&&state.phase!=='ready'&&!sourceValid();$('footerStatus').textContent=state.busy?'正在演示获取，可取消':state.phase==='ready'?'定义已就绪，可进入预览':'输入来源，点击获取';}
  else if(step===2){primary.textContent='下一步：导入设置';primary.disabled=state.busy||state.selected.size===0;$('footerStatus').textContent=state.selected.size?`已选 ${state.selected.size} 个可导入接口；未调用业务接口`:'请选择要导入的接口';}
  else{primary.textContent=state.phase==='committing'?'正在导入…':`创建项目并导入 ${state.selected.size} 个请求`;primary.disabled=state.busy||!importValid();$('footerStatus').textContent=importValid()?'设置已核对，导入后仍需点击发送':'填写名称并核对业务服务地址';$('importSummary').innerHTML=summaryHtml();}
}
function setStep(n){if(state.busy||n>state.step+1)return;state.step=n;update();$('wizard').querySelector('.dialogbody').scrollTop=0;if(n===2)renderOperations();if(n===3)targetPreview();}
function setSource(kind){state.source=kind;all('[data-source]').forEach(b=>{const active=b.dataset.source===kind;b.classList.toggle('active',active);b.setAttribute('aria-pressed',String(active));});['url','file','service'].forEach(k=>$(k+'Fields').hidden=k!==kind);invalidate();}
function stop(){state.generation++;state.busy=false;state.phase='idle';status('已取消获取。未改变请求库。');update();}
async function fetchDemo(groupOnly=false){
  if(state.busy){stop();return;}
  if(!groupOnly&&!sourceValid())return;
  const gen=++state.generation;state.busy=true;state.phase='fetching';$('fetchSummary').hidden=true;
  status('正在演示读取定义… 不会访问后端。');$('groupStatus').textContent=groupOnly?'正在演示读取分组…':'';update();
  await new Promise(resolve=>setTimeout(resolve,650));
  if(gen!==state.generation)return;
  state.busy=false;
  const scene=$('scenario').value;
  if(scene!=='success'){
    state.phase='error';status(errors[scene],true);$('groupStatus').textContent=groupOnly?errors[scene]:'';
    if(scene==='401'||scene==='403')$('access').open=true;
    update();return;
  }
  state.simulatedDocumentGets++;state.phase='ready';
  if(groupOnly||state.source!=='service')state.loaded.add(state.group);
  status(groupOnly?'分组读取完成（模拟）。':'定义获取完成（模拟）。');
  $('fetchSummary').hidden=false;$('fetchSummary').innerHTML=state.source==='service'&&!groupOnly?'<strong>发现 2 个文档分组</strong><p>下一步选择分组并点击“读取分组”。</p>':'<strong>本地用户服务 · OpenAPI 3.1</strong><p>4 个接口：3 个可导入，1 个仅说明。示例文档。</p>';
  $('docOrigin').textContent=sourceAddress();renderOperations();update();
}
function visibleOperations(){if(!state.loaded.has(state.group))return [];const query=$('search').value.toLowerCase();const filter=$('filter').value;return data[state.group].filter(op=>`${op.method} ${op.path} ${op.name} ${op.tag}`.toLowerCase().includes(query)&&(filter==='all'||(filter==='ready'&&op.ready)||(filter==='docs'&&!op.ready)||(filter==='selected'&&state.selected.has(op.id))));}
function renderOperations(){
  const ops=visibleOperations();$('groupStatus').textContent=state.loaded.has(state.group)?'已读取（示例缓存）':'尚未读取，选择分组后点击读取';
  $('operationList').innerHTML=ops.length?ops.map(op=>`<div class="operationrow ${op.id===state.focused?'active':''}"><input type="checkbox" data-select="${op.id}" aria-label="选择 ${esc(op.name)}" ${state.selected.has(op.id)?'checked':''} ${op.ready?'':`disabled title="${esc(op.reason)}"`}><button data-focus="${op.id}"><span class="method ${op.method==='POST'?'post':''}">${op.method}</span><span class="path">${esc(op.path)}</span><span class="description">${esc(op.name)}</span><span class="badge">${op.tag}</span><span class="badge ${op.ready?'':'warning'}">${op.ready?'可导入':'仅说明'}</span>${op.deprecated?'<span class="badge warning">已弃用</span>':''}</button></div>`).join(''):`<p class="muted">${state.loaded.has(state.group)?'当前筛选没有结果；可清除搜索，隐藏的勾选仍保留。':'此分组尚未读取。点击“读取分组”后预览接口。'}</p>`;
  const visibleSelected=ops.filter(op=>state.selected.has(op.id)).length;
  $('count').textContent=`已选 ${state.selected.size}；当前显示 ${ops.length} / ${state.loaded.has(state.group)?data[state.group].length:0}${state.selected.size>visibleSelected?`；隐藏已选 ${state.selected.size-visibleSelected}`:''}`;
  $('selectVisible').disabled=!ops.some(op=>op.ready);$('clearVisible').disabled=!visibleSelected;
  renderDetails();update();
}
function parameterHtml(op){return op.params.length?`<table><thead><tr><th>参数 / 位置</th><th>类型 / 必填</th><th>示例与说明</th></tr></thead><tbody>${op.params.map(p=>`<tr><td><code>${p.name}</code><br>${p.in}</td><td>${p.type}<br>${p.required?'必填':'可选'}</td><td><code>${esc(p.example)}</code><br>${p.description}</td></tr>`).join('')}</tbody></table>`:'<p class="muted">文档未声明路径或查询参数。</p>';}
function docsHtml(op,tab){
  if(tab==='params')return parameterHtml(op);
  if(tab==='body')return op.body?`<p>application/json · 文档明确示例</p><pre>${esc(JSON.stringify(op.body,null,2))}</pre><p class="muted">name：string，必填；email：string。</p>`:op.ready?'<p class="muted">此接口没有请求体。</p>':'<p class="notice warning">multipart/form-data · 文件上传。第一期仅说明。</p>';
  if(tab==='response')return `<p><span class="badge">200 · application/json</span> 文档响应示例</p><pre>${esc(JSON.stringify(op.response,null,2))}</pre><p class="muted">这是接口定义中的示例，尚未调用业务接口。</p>`;
  if(tab==='auth')return `<h2>文档要求：${op.auth}</h2><p>实际认证在导入后的 HTTP 认证页配置。</p><p class="muted">文档下载凭据不会自动作为业务认证。</p>`;
  return op.ready?'<p>可转换为当前 HTTP 请求模板。</p><p class="muted">必填参数和认证仍需用户配置。</p>':`<p class="notice warning">${op.reason}</p>`;
}
function renderDetails(){
  const op=data[state.group].find(item=>item.id===state.focused);
  if(!op||!state.loaded.has(state.group)){$('detailTitle').innerHTML='<h2>选择一个接口</h2>';$('detailContent').innerHTML='<p class="muted">读取分组并选中接口，查看参数、请求体和响应定义。</p>';return;}
  $('detailTitle').innerHTML=`<h2>${op.name}</h2><p class="mono"><span class="method">${op.method}</span>${esc(op.path)}</p><p class="muted">${op.description}</p>`;
  all('[data-detail]').forEach(b=>{const active=b.dataset.detail===state.detail;b.classList.toggle('active',active);b.setAttribute('aria-selected',String(active));});
  $('detailContent').innerHTML=docsHtml(op,state.detail);
}
function targetPreview(){
  const documentMode=$('targetMode').value==='document';$('baseLabel').hidden=documentMode;
  $('targetHelp').textContent=documentMode?'示例接口均声明同一个地址。使用完整 URL；环境切换不会改写它。':'生成 {{base_url}}/接口路径，切换环境后解析对应地址。请核对实际业务服务。';
  $('targetPreview').textContent='导入后的业务地址：'+(documentMode?'http://localhost:8080/app':$('baseUrl').value.trim()||'请填写地址')+' /api/…';
  $('folderLabel').hidden=$('folderMode').value!=='one';update();
}
let confirmCallback=null;
function confirmAction(title,message,label,callback){$('confirmTitle').textContent=title;$('confirmMessage').textContent=message;$('confirmYes').textContent=label;confirmCallback=callback;$('confirmDialog').showModal();$('confirmNo').focus();}
function closeWizard(){state.generation++;state.busy=false;$('docToken').value='';$('wizard').close();$('open').focus();}
function requestClose(){if(state.phase==='committing')return;if(state.busy){stop();return;}if(state.selected.size)confirmAction('放弃本次导入？','已选择的接口尚未导入。关闭后不会创建项目。','放弃并关闭',closeWizard);else closeWizard();}
function openWizard(){
  state.step=1;state.source='url';state.phase='idle';state.busy=false;state.generation++;state.group='users';state.loaded.clear();state.selected.clear();state.focused='getUser';state.detail='params';state.fileLabel='';
  $('group').value='users';$('file').value='';$('fileName').textContent='尚未选择文件';$('docToken').value='';$('confirmTarget').checked=false;$('search').value='';$('filter').value='all';$('importError').hidden=true;
  setSource('url');status('等待获取。支持 Swagger 2.0 / OpenAPI 3.0、3.1 JSON。');$('wizard').showModal();$('documentUrl').focus();
}
async function importDemo(){
  if(!importValid()||state.busy)return;
  state.phase='committing';state.busy=true;update();
  await new Promise(resolve=>setTimeout(resolve,300));
  state.drafts={};
  state.imported=selectedOperations().map(op=>({...op,target:$('targetMode').value==='document'?'http://localhost:8080/app':$('baseUrl').value.trim().replace(/\/$/,'')}));
  $('project').replaceChildren(new Option($('newProject').value.trim()));
  $('libraryRows').innerHTML=state.imported.map(op=>`<button class="requestrow" data-request="${op.id}"><span class="method">${op.method}</span>${op.name}<br><small class="mono">${esc(op.path)}</small></button>`).join('');
  state.busy=false;state.phase='ready';const first=state.imported[0];closeWizard();loadRequest(first.id);
  $('editorNotice').textContent=`已模拟导入 ${state.imported.length} 个请求，尚未发送。请配置参数和业务认证。`;
  $('editorPane').querySelector('input')?.focus();
}
function loadRequest(id){state.current=state.imported.find(op=>op.id===id);const draft=state.drafts[id]||(state.drafts[id]={values:{},body:''});state.values=draft.values;state.body=draft.body;state.editorTab='params';$('requestName').value=state.current.name;$('requestMethod').value=state.current.method;$('requestUrl').value=($('targetMode').value==='document'?state.current.target:'{{base_url}}')+state.current.path;$('savedStatus').textContent='导入定义快照 · 演示';$('response').textContent='尚未发送。文档响应示例在“接口说明”中。';all('[data-request]').forEach(b=>b.classList.toggle('active',b.dataset.request===id));renderEditor();}
function renderEditor(){
  all('[data-editor-tab]').forEach(b=>{const active=b.dataset.editorTab===state.editorTab;b.classList.toggle('active',active);b.setAttribute('aria-selected',String(active));});
  const op=state.current;
  if(!op){$('editorPane').innerHTML='<p class="muted">还没有关联的接口定义。点击左侧“获取后端接口…”开始。</p>';return;}
  if(state.editorTab==='params'){
    const paths=op.params.filter(p=>p.in==='path'),query=op.params.filter(p=>p.in==='query');
    const fields=items=>items.map(p=>`<div class="pathfield"><div><code>${p.name}</code> ${p.required?'· 必填':''}<br><small class="muted">${p.type} · ${p.description}</small></div><label><span class="muted">当前值</span><input data-param="${p.in}:${p.name}" aria-label="${p.in} 参数 ${p.name}" value="${esc(state.values[p.in+':'+p.name]||'')}" placeholder="示例：${p.example}"></label></div>`).join('');
    $('editorPane').innerHTML=`<h2>路径参数 · 当前请求独立保存</h2>${paths.length?fields(paths):'<p class="muted">没有路径参数。</p>'}<h2>查询参数</h2>${query.length?fields(query):'<p class="muted">没有查询参数。</p>'}`;
  } else if(state.editorTab==='auth')$('editorPane').innerHTML=`<h2>文档要求：${op.auth}</h2><label>业务认证<select><option>${op.auth==='无认证'?'无认证':'Bearer Token（待配置）'}</option></select></label><label>演示 Token<input type="password" placeholder="仅使用演示值"></label><p class="muted">原型不校验 Token，也不发送请求。正式实现使用现有认证能力。</p>`;
  else if(state.editorTab==='body')$('editorPane').innerHTML=`<label>当前请求体<textarea id="editBody" placeholder="可从接口说明应用文档示例">${esc(state.body)}</textarea></label>`;
  else $('editorPane').innerHTML=`<div class="docshead"><div><h2>${op.name}</h2><p class="mono">${op.method} ${esc(op.path)}</p><p class="muted">OpenAPI 3.1 · 导入时快照</p></div><button id="applyExample">应用文档示例…</button></div>${parameterHtml(op)}${docsHtml(op,op.body?'body':'response')}`;
}
function applyExample(){confirmAction('应用文档示例','将填入当前请求为空的参数与 Body；保留已有输入。不会修改认证或发送请求。','仅填空值',()=>{const op=state.current;for(const p of op.params){const key=p.in+':'+p.name;if(!state.values[key])state.values[key]=p.example;}if(op.body&&!state.body)state.body=JSON.stringify(op.body,null,2);state.drafts[op.id].body=state.body;$('editorNotice').textContent='已填入文档示例的空值，请核对后再发送。';state.editorTab=op.body?'body':'params';renderEditor();});}
function sendDemo(){
  if(!state.current){$('editorNotice').textContent='请先导入或载入示例请求。';return;}
  const missing=state.current.params.find(p=>p.required&&!state.values[p.in+':'+p.name]);
  if(missing){state.editorTab='params';renderEditor();$('editorNotice').textContent=`请填写必填 ${missing.in} 参数：${missing.name}`;$('editorPane').querySelector(`[data-param="${missing.in}:${missing.name}"]`)?.focus();return;}
  state.sends++;$('traffic').textContent=`模拟业务发送：${state.sends} 次`;$('response').textContent='模拟发送完成。原型未建立网络连接，没有真实 HTTP 状态或响应数据。';$('editorNotice').textContent='已演示显式发送操作。文档示例仍位于接口说明中。';
}
$('theme').addEventListener('click',()=>{const light=document.documentElement.dataset.theme!=='light';document.documentElement.dataset.theme=light?'light':'dark';$('theme').textContent=light?'切换深色':'切换浅色';});
$('open').addEventListener('click',openWizard);$('emptyOpen').addEventListener('click',openWizard);
$('close').addEventListener('click',requestClose);$('cancel').addEventListener('click',requestClose);
$('wizard').addEventListener('cancel',e=>{e.preventDefault();requestClose();});
$('confirmNo').addEventListener('click',()=>{$('confirmDialog').close();confirmCallback=null;});
$('confirmYes').addEventListener('click',()=>{const callback=confirmCallback;confirmCallback=null;$('confirmDialog').close();callback?.();});
$('confirmDialog').addEventListener('cancel',()=>{confirmCallback=null;});
all('[data-source]').forEach(b=>b.addEventListener('click',()=>setSource(b.dataset.source)));
all('[data-step]').forEach(b=>b.addEventListener('click',()=>{const n=Number(b.dataset.step);if(n<=state.step)setStep(n);}));
['documentUrl','serviceUrl','framework','docAuth','docToken'].forEach(id=>$(id).addEventListener(id==='framework'||id==='docAuth'?'change':'input',invalidate));
$('docAuth').addEventListener('change',()=>{$('docTokenField').hidden=$('docAuth').value!=='bearer';});
$('file').addEventListener('change',()=>{state.fileLabel=$('file').files[0]?.name||'';$('fileName').textContent=state.fileLabel||'尚未选择文件';invalidate();});
$('sampleFile').addEventListener('click',()=>{state.fileLabel='users.openapi.json（内置示例）';$('fileName').textContent=state.fileLabel;invalidate();});
$('primary').addEventListener('click',()=>{if(state.step===1){if(state.phase==='ready'&&!state.busy)setStep(2);else fetchDemo();}else if(state.step===2)setStep(3);else importDemo();});
$('back').addEventListener('click',()=>setStep(state.step-1));
$('readGroup').addEventListener('click',()=>fetchDemo(true));
$('group').addEventListener('change',()=>{const desired=$('group').value;const perform=()=>{state.group=desired;state.selected.clear();state.focused=data[desired][0].id;renderOperations();};if(state.selected.size){$('group').value=state.group;confirmAction('切换文档分组？','第一期一次导入一个分组。切换会清除本分组的勾选，已读取的文档仍保留缓存。','清除选择并切换',()=>{$('group').value=desired;perform();});}else perform();});
['search','filter'].forEach(id=>$(id).addEventListener(id==='search'?'input':'change',renderOperations));
$('operationList').addEventListener('change',event=>{const id=event.target.dataset.select;if(!id)return;if(event.target.checked)state.selected.add(id);else state.selected.delete(id);renderOperations();});
$('operationList').addEventListener('click',event=>{const button=event.target.closest('[data-focus]');if(!button)return;state.focused=button.dataset.focus;renderOperations();});
$('selectVisible').addEventListener('click',()=>{visibleOperations().filter(op=>op.ready).forEach(op=>state.selected.add(op.id));renderOperations();});
$('clearVisible').addEventListener('click',()=>{visibleOperations().forEach(op=>state.selected.delete(op.id));renderOperations();});
all('[data-detail]').forEach(b=>b.addEventListener('click',()=>{state.detail=b.dataset.detail;renderDetails();}));
$('showList').addEventListener('click',()=>{$('preview').classList.remove('details');$('showList').classList.add('active');$('showDetails').classList.remove('active');});
$('showDetails').addEventListener('click',()=>{$('preview').classList.add('details');$('showDetails').classList.add('active');$('showList').classList.remove('active');});
['newProject','newEnvironment','baseUrl','folderName'].forEach(id=>$(id).addEventListener('input',()=>{if(id==='baseUrl')$('confirmTarget').checked=false;targetPreview();}));
['targetMode','folderMode'].forEach(id=>$(id).addEventListener('change',()=>{$('confirmTarget').checked=false;targetPreview();}));
$('confirmTarget').addEventListener('change',update);
$('libraryRows').addEventListener('click',event=>{const b=event.target.closest('[data-request]');if(b)loadRequest(b.dataset.request);});
all('[data-editor-tab]').forEach(b=>b.addEventListener('click',()=>{state.editorTab=b.dataset.editorTab;renderEditor();}));
$('editorPane').addEventListener('input',event=>{if(event.target.dataset.param)state.values[event.target.dataset.param]=event.target.value;if(event.target.id==='editBody'){state.body=event.target.value;if(state.current)state.drafts[state.current.id].body=state.body;}});
$('editorPane').addEventListener('click',event=>{if(event.target.closest('#applyExample'))applyExample();});
$('send').addEventListener('click',sendDemo);
$('wizard').addEventListener('keydown',event=>{if(event.key==='Enter'&&!event.ctrlKey&&state.step===1&&!['BUTTON','SUMMARY','SELECT','TEXTAREA'].includes(event.target.tagName)){event.preventDefault();if(!$('primary').disabled)$('primary').click();}if(event.ctrlKey&&event.key==='Enter')event.preventDefault();});
renderEditor();candidates();update();
