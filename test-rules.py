#!/usr/bin/env python3
"""Build real PDF+preview and inspect text, physical page bounds and ruling."""
from pathlib import Path
import os, re, shlex, subprocess, tempfile
root=Path(__file__).resolve().parents[2]
sources=[p for m in re.finditer(r'^ZX_(?:CORE|POSIX_HOST)\s*(?::=|\+=)\s*(.+)$',(root/'Makefile').read_text(),re.M) for p in m[1].split()]
sources += ['src/zx/execute.c','modules/host/services.c','modules/json/host.c','modules/print/native.c','modules/pdf/native.c','modules/pdf/book.c','modules/pdf/art.c','modules/pdf/rules.c','modules/print/test-rules.c']
flags=shlex.split(subprocess.check_output(['pkg-config','--cflags','--libs','cairo-pdf','cairo-ft','freetype2','gdk-pixbuf-2.0','libavif'],text=True))
with tempfile.TemporaryDirectory(prefix='diary-print-rules-') as scratch:
    binary=Path(scratch)/'check'
    subprocess.run(['cc','-std=gnu11','-O1','-Isrc','-Imodules/host',*sources,*flags,'-lm','-ldl','-o',str(binary)],cwd=root,check=True)
    font=Path('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf')
    home = Path(scratch)/'home'
    config = home/'config'
    config.mkdir(parents=True)
    (config/'user-dirs.dirs').write_text('XDG_DOCUMENTS_DIR="$HOME/Mis documentos"\n')
    env = dict(os.environ, HOME=str(home), XDG_CONFIG_HOME=str(config))
    result=subprocess.run([str(binary),str(font)],cwd=root,env=env,text=True,stdout=subprocess.PIPE,check=True)
    pdf,directory,preview=map(Path,result.stdout.splitlines())
    exports = home/'Mis documentos/Ziran/Print'
    assert set(exports.iterdir()) == {pdf, directory}
    assert re.fullmatch(r'ziran-book-[A-Za-z0-9]{6}\.pdf', pdf.name)
    assert re.fullmatch(r'ziran-print-[A-Za-z0-9]{6}', directory.name)
    copy = directory/'part_1/01_cover.pdf'
    assert copy.read_bytes() == pdf.read_bytes()
    for item in (exports, directory, copy.parent, copy, pdf):
        assert item.stat().st_mode & 0o777 == (0o700 if item.is_dir() else 0o600)
    try:
        text=subprocess.check_output(['pdftotext',str(pdf),'-'],text=True)
        for word in ['Garden','2026-12-16','Notes','Tasks','Water','the','vegetable','garden','carefully','Plant','café','Bring','seeds','Morning','river','breakfast']: assert word in text, (word,text)
        info=subprocess.check_output(['pdfinfo',str(pdf)],text=True)
        assert '420.945 x 595.276' in info, info
        subprocess.run(['pdftoppm','-scale-to','1024','-png','-singlefile',str(pdf),str(Path(scratch)/'page')],check=True)
        from PIL import Image
        stock=Image.open(preview).convert('RGB')
        assert stock.getpixel((1,1))==(255,255,0)
        image=Image.open(Path(scratch)/'page.png').convert('L')
        assert image.getpixel((1,1))==255, 'Stock color leaked into PDF'
        # mm coordinates scaled against the 210 mm page height.
        scale=image.height/210
        def dark(y,x0,x1): return sum(image.getpixel((x,int(y*scale)))<220 for x in range(int(x0*scale),int(x1*scale)))
        assert dark(40,14,136.5)<15, 'Unexpected divider below date'
        # There must be many long lines confined to the notes column.
        rows=[y for y in range(int(40*scale),int(200*scale)) if sum(image.getpixel((x,y))<220 for x in range(int(14*scale),int(83*scale)))>200]
        assert len(rows)>=15, len(rows)
        print('Print rules: PDF text, A5 dimensions, preview, bounded failure, date band and ruling passed')
    finally:
        pdf.unlink(missing_ok=True)
        preview.unlink(missing_ok=True)
