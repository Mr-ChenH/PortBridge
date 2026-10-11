"""Preserve and measure real Qt 6.8.3 final-03 captures; never execute Qt binaries.
Run from repository root: python docs/validation/backend-api-workbench/independent-review/r13-final/inspect_evidence.py
"""
from pathlib import Path
from collections import Counter
import hashlib
import json
import re
import shutil
from PIL import Image, ImageDraw

ROOT = Path.cwd()
OUT = ROOT / 'docs/validation/backend-api-workbench/independent-review/r13-final'
BASE = ROOT / 'docs/validation/backend-api-workbench/final-03'

def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def luminance(rgb):
    values = [v / 255 for v in rgb]
    values = [v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4 for v in values]
    return sum(v * w for v, w in zip(values, (0.2126, 0.7152, 0.0722)))

def contrast(a, b):
    values = sorted((luminance(a), luminance(b)))
    return (values[1] + 0.05) / (values[0] + 0.05)

def save_json(name, value):
    (OUT / name).write_text(json.dumps(value, indent=2, ensure_ascii=False) + '\n', encoding='utf-8')

old = json.loads((ROOT / 'docs/validation/backend-api-workbench/final-02/source-hashes.json').read_text())
new = json.loads((BASE / 'source-hashes.json').read_text())
assert len(old) == len(new) == 115
assert old.keys() == new.keys()
changed = [p for p in new if old[p] != new[p]]
assert set(changed) == {'src/ui/protocol_debug_page.cpp', 'tests/test_backend_api_updates.hpp'}
assert all(sha(ROOT / p) == h for p, h in new.items())

# Reconstruct the old byte streams in memory only: exact hashes establish that
# these additions are the entire delta from final-02, including whitespace.
page = ROOT / 'src/ui/protocol_debug_page.cpp'
page_bytes = page.read_bytes()
start = page_bytes.index(b'  if (d->http) {\n    // Apply after stylesheet polish')
end = page_bytes.index(b'  if (d->documentation)', start)
page_addition = page_bytes[start:end]
test = ROOT / 'tests/test_backend_api_updates.hpp'
test_bytes = test.read_bytes()
start_test = test_bytes.index(b'        if (mode) {\n          // Sample the actual painted margin:')
end_test = test_bytes.index(b'        QCOMPARE(window.size(), size);', start_test)
test_addition = test_bytes[start_test:end_test]
reconstructed = {
    page.relative_to(ROOT).as_posix(): hashlib.sha256(page_bytes[:start] + page_bytes[end:]).hexdigest(),
    test.relative_to(ROOT).as_posix(): hashlib.sha256(test_bytes[:start_test] + test_bytes[end_test:]).hexdigest(),
}
assert all(old[p] == h for p, h in reconstructed.items())
(OUT / 'exact-r13-additions.txt').write_text('PRODUCT ADDITION\n' + page_addition.decode() + '\nEXISTING NATIVE CAPTURE ASSERTION ADDITION\n' + test_addition.decode(), encoding='utf-8')

files = sorted(BASE.glob('native-*/workbench/*.png'))
selected = [p for p in files if ('-debug-' in p.name and p.name.startswith('workbench-')) or ('1024x768' in p.name and (p.name.startswith('workbench-history-') or p.name.startswith('workbench-sidebar-collapsed-') and '-panel-' not in p.name))]
assert len(selected) == 24
records = []
for path in selected:
    scale = float(re.search(r'scale-([0-9.]+)\.png', path.name)[1])
    dark = '-dark-' in path.name
    collapsed = 'sidebar-collapsed' in path.name
    img = Image.open(path).convert('RGB')
    # Logical coordinates are established from direct full-image inspection.
    # The hint remains at the top of the parameter content in these captures.
    left = 207 if collapsed else 364
    expected_bg = (23, 28, 31) if dark else (255, 255, 255)
    strip_left, strip_right = [round(v * scale) for v in (left - 9, left - 3)]
    # Wide contexts allocate six more logical pixels above the content. Locate
    # the actual transition using an eight-row uniform background margin.
    content_top = next(y for y in range(round(320 * scale), round(355 * scale))
                       if set(img.crop((strip_left, y, strip_right, y + 8)).get_flattened_data()) == {expected_bg})
    hint = [round(left * scale), content_top + round(8 * scale),
            round((left + 383) * scale), content_top + round(34 * scale)]
    margin_bottom = content_top + round((160 if '1024x768' in path.name else 34) * scale)
    margin = [strip_left, content_top + round(2 * scale), strip_right, margin_bottom]
    counts = Counter(img.crop(hint).get_flattened_data())
    bg, bg_count = counts.most_common(1)[0]
    ink, ink_count = counts.most_common(2)[1]
    assert bg == ((23, 28, 31) if dark else (255, 255, 255))
    assert ink == ((229, 237, 238) if dark else (33, 51, 54))
    margin_counts = Counter(img.crop(margin).get_flattened_data())
    assert set(margin_counts) == {bg}, (path, margin_counts)
    ratio = contrast(ink, bg)
    assert ratio > 4.5
    destination = OUT / 'images' / path.name
    destination.parent.mkdir(parents=True, exist_ok=True)
    if destination.exists():
        assert sha(destination) == sha(path)
    else:
        shutil.copy2(path, destination)
    crop_path = OUT / 'hint-crops' / path.name
    crop_path.parent.mkdir(parents=True, exist_ok=True)
    img.crop(hint).save(crop_path)
    records.append({
        'source': path.relative_to(ROOT).as_posix(),
        'preservedImage': destination.relative_to(ROOT).as_posix(),
        'sha256': sha(path), 'imagePhysicalPixels': list(img.size),
        'softwareScale': scale, 'theme': 'dark' if dark else 'light',
        'context': 'collapsed' if collapsed else 'history' if 'history-' in path.name else 'debug',
        'hintCropPhysicalPixels': hint, 'marginCropPhysicalPixels': margin,
        'backgroundRGB': bg, 'backgroundPixelCount': bg_count,
        'solidGlyphRGB': ink, 'solidGlyphPixelCount': ink_count,
        'contrastRatio': round(ratio, 4),
        'marginPixelsAllEqualToBackground': True,
        'marginPixelCount': sum(margin_counts.values()),
        'hintHistogramTopFive': [{'rgb': color, 'count': count} for color, count in counts.most_common(5)],
    })
save_json('actual-native-pixels.json', {
    'method': 'Actual PNG RGB pixels; dominant hint background and most frequent non-background solid glyph color; WCAG sRGB relative luminance. ClearType/antialias edge pixels are retained in histograms, not treated as solid glyph color. Surround sampled from a text-free content strip; Qt capture separately checks actual content/viewport equality.',
    'reviewerExecutedQtBinaries': False, 'acceptedRuntime': 'Qt 6.8.3 Windows native',
    'images': records,
})

sheet = Image.new('RGB', (1240, 12 * 86), '#edf1f2')
draw = ImageDraw.Draw(sheet)
for index, record in enumerate(records):
    x, y = (index // 12) * 620, (index % 12) * 86
    label = Path(record['source']).name
    draw.text((x + 8, y + 4), label, fill='#213336')
    crop = Image.open(OUT / 'hint-crops' / label)
    sheet.paste(crop, (x + 8, y + 24))
sheet.save(OUT / 'actual-hints-contact-sheet.png')

receipts = [BASE / 'result.json', BASE / 'source-hashes.json', BASE / 'ctest-all-driver.txt', BASE / 'test-reports/backend_api.txt', ROOT / 'docs/validation/backend-api-workbench/final/result.json']
for scale in ('1', '1.25', '1.5'):
    for name in ('import-refresh-results.txt', 'protocol-results.txt', 'project-results.txt', 'tree-results.txt', 'advanced-results.txt'):
        receipts.append(BASE / ('native-' + scale) / name)
framework = ROOT / 'docs/validation/backend-api-workbench/framework-fastapi'
receipts.extend(framework / name for name in ('result.json', 'results.txt', 'wire-receipts.json'))
receipts.extend(ROOT / 'docs/validation/backend-api-workbench' / name for name in ('build-10-result.json', 'build-10-driver.txt'))
for path in receipts:
    destination = OUT / 'receipts' / path.relative_to(ROOT / 'docs/validation/backend-api-workbench')
    destination.parent.mkdir(parents=True, exist_ok=True)
    if destination.exists():
        assert sha(destination) == sha(path)
    else:
        shutil.copy2(path, destination)

before_checkpoint = ROOT / 'docs/validation/backend-api-workbench/independent-review/third-pass/checkpoint-before-r13.json'
before = json.loads(before_checkpoint.read_text())
assert all(sha(ROOT / image['copy']) == image['sha256'] for image in before['images'])
final = json.loads((BASE / 'result.json').read_text())
fastapi = json.loads((framework / 'result.json').read_text())
assert final['complete'] and final['passed'] and final['sourcesUnchanged'] and final['applicationUnchanged']
assert fastapi['passed'] and fastapi['sourcesUnchanged']
app = ROOT / 'build/workflow-product/PortBridge.exe'
assert sha(app) == final['applicationSha256'] == fastapi['applicationSha256']
canonical = json.loads((ROOT / 'docs/validation/backend-api-workbench/final/result.json').read_text())
canonical_core = dict(canonical)
canonical_core['checks'] = [c for c in canonical['checks'] if c['name'] != 'framework-fastapi']
assert canonical_core == final
assert [c for c in canonical['checks'] if c['name'] == 'framework-fastapi'] == [
    {'name': 'framework-fastapi', 'exitCode': 0, 'evidence': '../framework-fastapi/result.json'}]
save_json('continuity.json', {
    'taskId': 'task_2ad3c083a988', 'dispatchId': 'ctx_2bf77e189ac0',
    'reviewerExecutedQtBinaries': False,
    'sourceInputs': len(new), 'current115SourcesMatchFinal03': True,
    'changedInputsFromFinal02': {p: {'before': old[p], 'after': new[p], 'removingOnlyRecordedAdditionReconstructsExactBeforeHash': True} for p in changed},
    'beforeApplicationSha256': before['centralFinalReceipt']['applicationSha256'],
    'afterApplicationSha256': sha(app),
    'canonicalFinalMatchesFinal03WithOneAddedFreshFrameworkCheck': True,
    'historicalR13AndMergeImagesUnchanged': True,
    'centralFinalReceipt': final, 'freshFrameworkReceipt': fastapi,
    'currentExecutableHashes': {p.relative_to(ROOT).as_posix(): sha(p) for p in [app, ROOT / 'build/workflow-product/test_backend_api.exe']},
    'receiptHashes': {p.relative_to(ROOT).as_posix(): sha(p) for p in receipts},
})
print(json.dumps({'preservedMeasuredImages': len(records), 'sourceInputs': len(new), 'changedInputs': changed, 'contrast': {r['theme']: r['contrastRatio'] for r in records}, 'applicationSha256': sha(app)}, indent=2))
