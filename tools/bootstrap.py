"""Download pinned build dependencies into this repository only (Python 3.11+)."""
from pathlib import Path
import hashlib
import json
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT / '.tools'
DEPS = ROOT / '.deps'
ITEMS = [
    ('re2-2025-11-05.zip',
     'https://codeload.github.com/google/re2/zip/refs/tags/2025-11-05',
     'sha256', 'c7b1a7a7c68d2d7cf8d343dc56655c1b5a8c8aadedc017db453d4c1d8913b844', DEPS),
    ('abseil-cpp-20260817.0.zip',
     'https://codeload.github.com/abseil/abseil-cpp/zip/refs/tags/20260817.0',
     'sha256', '21485fc6ddcfd723df931f7f02c5f2920924609678da098bd8a50ab7b083b8aa', DEPS),
    ('llvm-mingw-20261117-ucrt-x86_64.zip',
     'https://github.com/mstorsjo/llvm-mingw/releases/download/20261117/llvm-mingw-20261117-ucrt-x86_64.zip',
     'sha256', '4d002e330a0f703625aa5ccbc37e96f8f824413e163bfc7336774aabd2c3a412', TOOLS),
    ('sqlite-amalgamation-3540100.zip',
     'https://www.sqlite.org/2026/sqlite-amalgamation-3540100.zip',
     'sha3_256', '92281c86e2957f9b9305890f9ac04204caa7b677cc868dc326d942689df28e30', DEPS),
    ('googletest-52eb8108c5bdec04579160ae17225d66034bd723.zip',
     'https://codeload.github.com/google/googletest/zip/52eb8108c5bdec04579160ae17225d66034bd723',
     'sha256', '9a56a54ae784394ff664cd55e8f4c9a03b503ebf0cb99576321c78ab3d87ca84', DEPS),
]


def download(url: str, destination: Path) -> None:
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary = destination.with_suffix(destination.suffix + '.partial')
    request = urllib.request.Request(url, headers={'User-Agent': 'ASNO-development-bootstrap/0.1'})
    with urllib.request.urlopen(request, timeout=60) as response, temporary.open('wb') as output:
        while data := response.read(1024 * 1024):
            output.write(data)
    temporary.replace(destination)


def main() -> None:
    records = []
    for filename, url, algorithm, expected, target in ITEMS:
        archive = TOOLS / 'downloads' / filename
        if not archive.exists():
            print('Downloading', filename, flush=True)
            download(url, archive)
        actual = hashlib.file_digest(archive.open('rb'), algorithm).hexdigest()
        if actual != expected:
            raise RuntimeError(f'Integrity check failed: {filename}')
        unpacked = target / filename.removesuffix('.zip')
        if not unpacked.exists():
            print('Extracting', filename, flush=True)
            with zipfile.ZipFile(archive) as bundle:
                for entry in bundle.infolist():
                    resolved = (target / entry.filename).resolve()
                    if not resolved.is_relative_to(target.resolve()):
                        raise RuntimeError('Archive escapes destination')
                bundle.extractall(target)
        records.append({'url': url, algorithm: actual})
    header = DEPS / 'include' / 'nlohmann' / 'json.hpp'
    if not header.exists():
        download('https://raw.githubusercontent.com/nlohmann/json/v3.12.0/single_include/nlohmann/json.hpp', header)
    if hashlib.sha256(header.read_bytes()).hexdigest() != 'aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63':
        raise RuntimeError('nlohmann/json integrity check failed')
    license_file = DEPS / 'licenses' / 'nlohmann-json-LICENSE.MIT'
    if not license_file.exists():
        download('https://raw.githubusercontent.com/nlohmann/json/v3.12.0/LICENSE.MIT', license_file)
    records.append({'url': 'https://github.com/nlohmann/json/tree/v3.12.0',
                    'sha256': hashlib.sha256(header.read_bytes()).hexdigest()})
    (DEPS / 'resolved-dependencies.json').write_text(json.dumps(records, indent=2), encoding='utf-8')
    print('Local dependencies ready.', flush=True)


if __name__ == '__main__':
    main()
