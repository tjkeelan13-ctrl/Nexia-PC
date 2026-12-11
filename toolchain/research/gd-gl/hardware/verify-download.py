"""Verify the hardware package's source, signed payload identity, and delivery inventory."""
import hashlib
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET
import zipfile


def verify(folder, commit):
    packages = list(folder.glob('Nexia-PC-OpenGL-Test-*-x64.msix'))
    if len(packages) != 1:
        raise ValueError('Expected one hardware MSIX')
    package = packages[0]
    match = re.fullmatch(r'Nexia-PC-OpenGL-Test-(1\.0\.\d+\.\d+)-x64', package.stem)
    if not match or (folder / 'SOURCE-COMMIT.txt').read_text().strip() != commit:
        raise ValueError('Unexpected test version or source commit')
    version = match.group(1)
    files = {package.name, package.with_suffix('.cer').name, 'Microsoft.VCLibs.x64.14.00.appx',
             'README.md', 'SOURCE-COMMIT.txt', 'Nexia-PC-OpenGL-source.zip', 'Mesa-24.3.4-source.tar.xz'}
    if {f.name for f in folder.iterdir()} != files | {'SHA256SUMS.txt'}:
        raise ValueError('Unexpected download contents')
    records = {}
    for line in (folder / 'SHA256SUMS.txt').read_text().splitlines():
        digest, name = line.split('  ', 1)
        if name not in files or name in records or not re.fullmatch('[0-9a-f]{64}', digest):
            raise ValueError('Unexpected checksum entry')
        with (folder / name).open('rb') as source:
            if hashlib.file_digest(source, 'sha256').hexdigest() != digest:
                raise ValueError(f'Checksum mismatch in {name}')
        records[name] = digest
    if set(records) != files or records['Mesa-24.3.4-source.tar.xz'] != 'e641ae27191d387599219694560d221b7feaa91c900bcec46bf444218ed66025':
        raise ValueError('Missing checksum or unexpected Mesa archive')
    with zipfile.ZipFile(package) as packed:
        for path in ['resources.pri', 'AppxSignature.p7x', 'AppxBlockMap.xml', 'opengl32.dll', 'osmesa.dll', 'probe.exe']:
            if packed.getinfo(path).file_size == 0:
                raise ValueError(f'Empty {path}')
        manifest = ET.fromstring(packed.read('AppxManifest.xml'))
        identity = manifest.find('{*}Identity')
        families = {node.get('Name') for node in manifest.findall('{*}Dependencies/{*}TargetDeviceFamily')}
        if identity is None or identity.get('Name') != 'NexiaPC.SoftpipeQualification' or identity.get('Version') != version or identity.get('Publisher') != 'CN=NexiaPC.Research' or identity.get('ProcessorArchitecture') != 'x64' or families != {'Windows.Desktop','Windows.Xbox'}:
            raise ValueError('Unexpected package manifest')
    return version


if __name__ == '__main__':
    print(verify(Path(sys.argv[1]), sys.argv[2]))
