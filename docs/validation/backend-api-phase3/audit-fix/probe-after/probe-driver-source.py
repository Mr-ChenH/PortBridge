from pathlib import Path
import os,subprocess,json,hashlib
root=Path.cwd();build=root/'build/workflow-product';work=root/'build/audit-backend-api-phase3';work.mkdir(exist_ok=True);out=root/'docs/validation/backend-api-phase3/audit-fix/probe-after';out.mkdir(parents=True,exist_ok=True)
env=dict(os.environ);env['PATH']='C:/Qt/Tools/mingw1310_64/bin;C:/Qt/6.8.3/mingw_64/bin;'+str(root/'.deps/qtserialport-install/bin')+';'+env.get('PATH','');env['QT_QPA_PLATFORM']='offscreen';env['QT_QPA_FONTDIR']='C:/Windows/Fonts'
commands=subprocess.run(['C:/Qt/Tools/Ninja/ninja.exe','-C',str(build),'-t','commands','test_backend_api.exe'],capture_output=True,text=True,check=True).stdout.splitlines()
object_name='CMakeFiles/test_backend_api.dir/tests/test_backend_api.cpp.obj'
compile_command=next(s for s in commands if object_name in s and ' -c ' in s and 'g++.exe' in s)
compile_command=compile_command.replace(object_name,'../audit-backend-api-phase3/probe.cpp.obj').replace((root/'tests/test_backend_api.cpp').as_posix(),(root/'.pi/backend-api-phase3-audit.cpp').as_posix())
link_command=commands[-1].replace('CMakeFiles/test_backend_api.dir/test_backend_api_autogen/mocs_compilation.cpp.obj','').replace(object_name,'../audit-backend-api-phase3/probe.cpp.obj').replace('-o test_backend_api.exe','-o ../audit-backend-api-phase3/probe.exe').replace('libtest_backend_api.dll.a','../audit-backend-api-phase3/probe.dll.a')
with (out/'probe-build.txt').open('wb') as log:
 for command in (compile_command,link_command):subprocess.run(command,cwd=build,env=env,shell=True,stdout=log,stderr=subprocess.STDOUT,check=True,timeout=40)
with (out/'probe-driver.txt').open('wb') as log:subprocess.run([str(work/'probe.exe'),str(out/'probe-result.json')],cwd=root,env=env,stdout=log,stderr=subprocess.STDOUT,check=True,timeout=25)
print((out/'probe-result.json').read_text(encoding='utf-8'))
