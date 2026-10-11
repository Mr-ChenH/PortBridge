from pathlib import Path
import json,hashlib,zipfile,os,subprocess
root=Path.cwd();out=root/'docs/validation/backend-api-phase3/completion-audit/extended-sync-final';out.mkdir(parents=True,exist_ok=True)
def digest(path):
 with path.open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()
final=json.loads((root/'docs/validation/backend-api-phase3/final/result.json').read_text());sources=json.loads((root/'docs/validation/backend-api-phase3/final/source-hashes.json').read_text());receipt=json.loads((root/'docs/validation/backend-api-phase3/package-receipt.json').read_text());bundle=root/'dist/PortBridge-backend-api-3';manifest=json.loads((bundle/'release-manifest.json').read_text());archive=root/'dist'/receipt['archive']
source_mismatches=[name for name,value in sources.items() if digest(root/name)!=value];bundle_mismatches=[name for name,value in manifest['sha256'].items() if digest(bundle/name)!=value]
with zipfile.ZipFile(archive) as stream:
 bad=stream.testzip();packaged_manifest=json.loads(stream.read('PortBridge/release-manifest.json'));manifest_matches=packaged_manifest==manifest
status={'scope':'Backend API phase 3 completion audit','sourceInputsChecked':len(sources),'sourceMismatches':source_mismatches,'currentBuildExeMatchesValidatedExe':digest(root/'build/workflow-product/PortBridge.exe')==final['applicationSha256'],'deployedExeMatchesValidatedExe':digest(bundle/'PortBridge.exe')==final['applicationSha256'],'archiveSha256':digest(archive),'archiveShaMatchesReceipt':digest(archive)==receipt['sha256'],'archiveIntegrityError':bad,'archiveManifestMatchesBundle':manifest_matches,'bundleFilesChecked':len(manifest['sha256']),'bundleMismatches':bundle_mismatches,'historicalFullCTestSuitesPassed':12,'completionAccepted':False}
env=dict(os.environ);env['PATH']='C:/Qt/Tools/mingw1310_64/bin;C:/Qt/6.8.3/mingw_64/bin;'+str(root/'.deps/qtserialport-install/bin')+';'+env.get('PATH','');env['QT_QPA_PLATFORM']='offscreen';env['QT_QPA_FONTDIR']='C:/Windows/Fonts'
with (out/'advanced-current-driver.txt').open('wb') as log:
 p=subprocess.run([str(root/'build/workflow-product/test_backend_api_advanced.exe'),'-o',str(out/'advanced-current.txt')+',txt'],env=env,stdout=log,stderr=subprocess.STDOUT,timeout=35)
status['existingAdvancedSuiteExitCode']=p.returncode;status['deliveryEvidenceConsistent']=not source_mismatches and not bundle_mismatches and status['archiveShaMatchesReceipt'] and not bad and manifest_matches and status['currentBuildExeMatchesValidatedExe'] and status['deployedExeMatchesValidatedExe']
(out/'evidence-result.json').write_text(json.dumps(status,indent=2));print(json.dumps(status,indent=2))
