"""Prepare a hash-verified, repository-local .NET SDK without changing PATH or the registry."""
from pathlib import Path
import hashlib
import json
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parents[1]
VERSION = '10.0.404'
URL = f'https://builds.dotnet.microsoft.com/dotnet/Sdk/{VERSION}/dotnet-sdk-{VERSION}-win-x64.zip'
SHA512 = '330ddd2665b43cd2e428216a0d8ea1ac7bb19b5434fdc530e62010dc3b52823a620bf95489d628e1ed6f5122401793ee4887cca4a019122361a1231497f632ee'

def main():
    archive = ROOT / f'.tools/downloads/dotnet-sdk-{VERSION}-win-x64.zip'
    destination = ROOT / f'.tools/dotnet-{VERSION}'
    if not archive.exists():
        archive.parent.mkdir(parents=True, exist_ok=True)
        partial = archive.with_suffix('.partial')
        print('Preparando ferramentas locais da interface...', flush=True)
        with urllib.request.urlopen(URL, timeout=60) as response, partial.open('wb') as output:
            while chunk := response.read(1024 * 1024):
                output.write(chunk)
        partial.replace(archive)
    with archive.open('rb') as source:
        if hashlib.file_digest(source, 'sha512').hexdigest() != SHA512:
            raise RuntimeError('Falha de integridade do SDK .NET.')
    destination.mkdir(parents=True, exist_ok=True)
    if not (destination / 'dotnet.exe').exists():
        with zipfile.ZipFile(archive) as bundle:
            for member in bundle.infolist():
                if not (destination / member.filename).resolve().is_relative_to(destination.resolve()):
                    raise RuntimeError('Arquivo fora do destino autorizado.')
            bundle.extractall(destination)
    (ROOT / '.tools/ui-toolchain.json').write_text(json.dumps({'sdk': VERSION, 'url': URL, 'sha512': SHA512}, indent=2), encoding='utf-8')
    print('SDK local preparado.', flush=True)

if __name__ == '__main__':
    main()
