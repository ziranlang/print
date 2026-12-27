"""Small provider check against the checkout's built ZX library. No dialog or job."""
from pathlib import Path
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
flags = shlex.split(subprocess.check_output(
    ['pkg-config', '--cflags', '--libs', 'gtk+-3.0', 'cairo-pdf'], text=True))
with tempfile.TemporaryDirectory(prefix='print-table-') as directory:
    binary = Path(directory) / 'table'
    pdf = Path(directory) / 'table.pdf'
    subprocess.run(['cc', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Isrc',
                    '-Imodules/host', '-ffunction-sections', '-Wl,--gc-sections',
                    'modules/print/test-table.c', 'modules/json/host.c',
                    'build/libzx.a', 'src/zx/context.c', *flags, '-lm', '-ldl', '-o', str(binary)],
                   cwd=root, check=True)
    subprocess.run([binary, pdf], check=True)
    pages = subprocess.check_output(['pdftotext', pdf, '-'], text=True).split('\f')
    for page, cell in zip(pages, ['0,0', '0,6', '42,0', '42,6']):
        assert 'Synthetic' in page and 'Café ' + cell in page, page[:100]
    assert len(pages) == 5
