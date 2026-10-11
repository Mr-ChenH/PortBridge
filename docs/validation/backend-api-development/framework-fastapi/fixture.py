from pathlib import Path
import socket,json,threading
from fastapi import FastAPI,Request
from pydantic import BaseModel
import uvicorn
out=Path('docs/validation/backend-api-development/framework-fastapi');out.mkdir(parents=True,exist_ok=True)
app=FastAPI(title='PortBridge actual FastAPI acceptance',version='1')
receipts=[]
@app.middleware('http')
async def record(request:Request,call_next):
 response=await call_next(request)
 receipts.append({'method':request.method,'path':request.url.path,'status':response.status_code})
 (out/'wire-receipts.json').write_text(json.dumps(receipts,indent=2)+'\n')
 return response
@app.get('/api/users/{id}',summary='查询用户',tags=['用户'])
async def user(id:int):
 return {'id':id,'name':'Framework fixture'}
class CreateUser(BaseModel):
 name:str
@app.post('/api/users',summary='创建用户',tags=['用户'])
async def create(user:CreateUser):
 return {'id':43,'name':user.name}
sock=socket.socket();sock.bind(('127.0.0.1',0));sock.listen(128)
(out/'server.json').write_text(json.dumps({'url':'http://127.0.0.1:'+str(sock.getsockname()[1]),'fastapi':__import__('fastapi').__version__,'uvicorn':uvicorn.__version__},indent=2)+'\n')
uvicorn.Server(uvicorn.Config(app,log_level='warning')).run(sockets=[sock])
