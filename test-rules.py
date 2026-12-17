#!/usr/bin/env python3
"""Build real PDF+preview and inspect text, physical page bounds and ruling."""
from pathlib import Path
import re, shlex, subprocess, tempfile
root=Path(__file__).resolve().parents[2]
sources=[p for m in re.finditer(r'^ZX_(?:CORE|POSIX_HOST)\s*(?::=|\+=)\s*(.+)$',(root/'Makefile').read_text(),re.M) for p in m[1].split()]
sources += ['src/zx/execute.c','modules/host/services.c','modules/print/native.c','modules/print/book.c','modules/print/art.c','modules/print/rules.c','modules/print/test-rules.c']
flags=shlex.split(subprocess.check_output(['pkg-config','--cflags','--libs','cairo-pdf','cairo-ft','freetype2','gdk-pixbuf-2.0','libavif'],text=True))
with tempfile.TemporaryDirectory(prefix='diary-print-rules-') as scratch:
    binary=Path(scratch)/'check'
    subprocess.run(['cc','-std=gnu11','-O1','-Isrc','-Imodules/host',*sources,*flags,'-lm','-ldl','-o',str(binary)],cwd=root,check=True)
    font=root.parent/'waozi/printing/print-font.bin'
    result=subprocess.run([str(binary),str(font)],cwd=root,text=True,stdout=subprocess.PIPE,check=True)
    pdf,preview=map(Path,result.stdout.splitlines())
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
