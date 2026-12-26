"""Validate authored prose and every generated record; no network or writes."""
from pathlib import Path
import json,struct,re,hashlib
root=Path(__file__).resolve().parents[1]
catalog=json.loads((root/'assets/extended-text/catalog.json').read_text())
rows=catalog['records'];assert catalog['format']==1 and catalog['content_version']=='v2.0'
assert len({r['key'] for r in rows})==len(rows)
blob=(root/'microSD-content/DNSP Content/v2.0/extended-text.bin').read_bytes()
assert blob[:8]==b'DNSPTXT1';count,stride=struct.unpack_from('<HH',blob,8)
assert count==len(rows) and stride==10
end=12+count*stride
for i,r in enumerate(rows):
    at,n,h=struct.unpack_from('<IHI',blob,12+i*stride)
    assert at==end and 0<n<(640 if r["key"].startswith("type/") else 256) and at+n<=len(blob)
    data=blob[at:at+n];assert data.decode()==r['text'] and b'\0' not in data
    check=2166136261
    for b in data:check=((check^b)*16777619)&0xffffffff
    assert check==h
    if r['key'].startswith('device/'):
        import textwrap
        assert len(textwrap.wrap(r['text'],width=34))<=7,r['key']
    elif r['key'].startswith('dex/'):
        assert len(r['text'])<=(198 if r['key'].endswith('/lore') else 66),r['key']
    elif r['key'].startswith('type/'):
        assert len(data)<640
    elif r['key'].startswith(('speech/','pet-speech/')):
        assert '%' not in r['text'] and len(data)<192
        assert 'remington' not in r['text'].lower()
    else:raise AssertionError(r['key'])
    end=at+n
assert end==len(blob)
manifest=json.loads((root/'microSD-content/manifest.json').read_text())
assert manifest['files']['DNSP Content/v2.0/extended-text.bin']==hashlib.sha256(blob).hexdigest()
# Every compact speech reference identifies its original bank/item. Formatting
# banks and onboarding remain built in; references never enter the RF parsers.
s='\n'.join((root/n).read_text() for n in ['src/squachy.cpp','src/pet.cpp','src/pet_toaster.inc','src/pet_meaty.inc','src/pet_jail.inc','src/th3_0n3.inc'])
refs=re.findall(r'ExtendedText::Ref<0x([0-9A-F]{4})>::text',s)
assert sorted(int(ref,16) for ref in refs)==[i for i,r in enumerate(rows) if r['key'].startswith(('speech/','pet-speech/'))]
assert '\\036D' not in s
for n in ['src/signatures.cpp','src/detection.cpp','src/research.cpp','src/remote_id.cpp']:
    assert 'ExtendedText::Ref<' not in (root/n).read_text(),n
print(f'{count} authored paragraphs and dialogue records exactly preserved; indices, checksums, bounds, layouts and speech references PASS')
