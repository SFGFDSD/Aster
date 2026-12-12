"""Build a flat PrismFS disk. Runs outside the target; boot code is ours."""
import argparse, pathlib, subprocess, struct, time, os, stat
Path=pathlib.Path
src=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser();p.add_argument('work',type=Path);p.add_argument('--update',action='store_true');p.add_argument('--output',default='aster.raw');args=p.parse_args()
w=args.work; dest=w/args.output;root=w/'root';kernel=(w/'kernel.bin').read_bytes()
assert len(kernel)<=512*1024
if not args.update:
    files=sorted(root.rglob('*'));block=(2048+1+len(files)+7)//8*8
    records=bytearray();contents=[]
    for f in files:
        path=('/'+str(f.relative_to(root))).encode(); assert len(path)<480
        directory=f.is_dir();n=f.stat().st_size if not directory else 0
        mode=0o40755 if directory else 0o100755 if os.access(f,os.X_OK) else 0o100644
        records+=struct.pack('<480sIIIQ12x',path,block if n else 0,n,mode,int(f.stat().st_mtime))
        if n:contents.append((block,f));block+=(n+4095)//4096*8
    sectors=(block+65536+2047)//2048*2048
    print('PrismFS:',len(files),'objects;',sectors//2048,'MiB')
    with dest.open('xb') as out:
        out.truncate(sectors*512);out.seek(2048*512);out.write(struct.pack('<8sII496x',b'ASTERFS2',len(files),block));out.write(records)
        for pos,f in contents:
            out.seek(pos*512)
            with f.open('rb') as file:
                while buf:=file.read(1024*1024):out.write(buf)
else:sectors=dest.stat().st_size//512
subprocess.run(['nasm','-fbin','-DKERNEL_BLOCKS='+str((len(kernel)+32767)//32768),'-DDISK_SECTORS='+str(sectors),src/'kernel/boot.asm','-o',w/'boot.bin'],check=True)
with dest.open('r+b') as out:out.write((w/'boot.bin').read_bytes());out.write(kernel)
