"""Level-one standing pose versus bounded, offline replay of this Windows release."""

import configparser
from pathlib import Path
import struct
import subprocess
import sys

from PIL import Image, ImageChops
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_PROT_EXEC, UC_PROT_READ, UC_PROT_WRITE
from unicorn import x86_const as reg

from check_terrain import checked_bytes


def windows_pose(exe, level, wire, config, sheet, inputs=None):
    cpu = Uc(UC_ARCH_X86, UC_MODE_32)
    pages = set()
    # Only game math and its scalar sqrt helpers are executable. No game process, imports, or OS calls.
    for lo, hi in [(0x4015e0,0x401739), (0x4d4da0,0x4d4db8), (0x403e30,0x403e4d),
                   (0x40d360,0x40d3dc), (0x438770,0x439534), (0x439600,0x439960),
                   (0x4399f0,0x439b2d), (0x43ac00,0x43acf0), (0x414540,0x4146c0),
                   (0x5deba0,0x5dec60), (0x5e0025,0x5e00e5), (0x411974,0x41198e),
                   (0x41258d,0x4125a1), (0x412fdd,0x412ff7), (0x413220,0x41323e),
                   (0x4132d9,0x413475), (0x4134b5,0x4134b7), (0x41fa00,0x41fa58), (0x41bfc5,0x41c005),
                   (0x413575,0x4135f0), (0x41f9c0,0x41f9fe)]:
        for page in range(lo & ~4095,hi,4096):
            if page not in pages:
                cpu.mem_map(page,4096,UC_PROT_READ | UC_PROT_EXEC)
                pages.add(page)
        cpu.mem_write(lo,exe[lo-0x400000:hi-0x400000])
    cpu.mem_map(0x5ed000,0x37000,UC_PROT_READ)
    cpu.mem_write(0x5ed000,exe[0x1ed000:0x224000])
    cpu.mem_map(0x62b000,4096,UC_PROT_READ)
    cpu.mem_map(0x100000,0x20000,UC_PROT_READ | UC_PROT_WRITE)
    cpu.reg_write(reg.UC_X86_REG_FPCW,0x27f)
    hero, anim, desc, image = 0x100000,0x102000,0x103000,0x104000
    query, contacts, segments, sp, stop = 0x105000,0x106000,0x107000,0x11e000,0x11f000

    def put(addr, fmt, *values):
        cpu.mem_write(addr,struct.pack("<"+fmt,*values))

    def get(addr, fmt):
        return struct.unpack("<"+fmt,cpu.mem_read(addr,struct.calcsize("<"+fmt)))

    def run(start, end=stop, args=(), **registers):
        put(sp, "I"*(1+len(args)),stop,*args)
        cpu.reg_write(reg.UC_X86_REG_ESP,sp)
        for name,value in registers.items():
            cpu.reg_write(getattr(reg,"UC_X86_REG_"+name),value)
        cpu.emu_start(start,end,timeout=500_000,count=15000)
        assert cpu.reg_read(reg.UC_X86_REG_EIP)==end, f"Windows reference did not finish {start:#x}"

    # Independent byte offsets for the pinned map fixture only; production indexes the tables.
    p = 0x873a
    size, definition = struct.unpack_from("<IH",level,p)
    assert definition==10 and struct.unpack_from("<H",level,0xa41+4)[0]==1001
    assert level[p+36:p+46] == b"\x33\x00\x09player\x00"
    fields = {k:v for k,t,v in struct.iter_unpack("<HBf",level[p+46:p+size]) if t==8}
    put(hero,"I",0x5fce14)
    put(hero+12,"ff",fields[39],fields[40])
    run(0x411974,0x41198e,EDI=hero)
    run(0x41258d,0x4125a1,EBP=hero)
    spawn = get(hero+12,"ff")
    assert spawn == (-5831,-57)

    stand, body = config["stand"], config["default"]
    put(anim,"I",desc)
    put(anim+0x1c,"ff",1,1)
    put(desc+4,"I",image)
    put(image+0x24,"4i",*sheet,int(stand["frames"]),1)
    put(desc+8,"8h",int(stand["sprx"]),int(stand["spry"]),0,0,
        *(int(body[k]) for k in ("bbx","bby","bbxs","bbys")))
    run(0x4015e0,args=(hero+0x1c0,hero+0x1c8,0),ESI=anim,EDI=hero+0x1c,EBX=hero+0x14)
    ox,oy,width,height = get(hero+0x14,"4f")
    assert (ox,oy,width,height)==(-38,-139,66,145)
    put(hero+0x218,"H",0xffff)
    n = struct.unpack_from("<I",wire,1)[0]
    for i in range(n):
        cpu.mem_write(segments+24*i,wire[5+21*i:5+21*(i+1)])

    def move(dx,dy):
        put(hero+0x1d0,"ff",dx,dy)
        put(contacts+0x500,"I",0)
        run(0x439600,args=(contacts,),EDI=hero,ESI=query,ECX=hero+12,EAX=hero+0x1d0)
        # Enumerating the candidates directly replaces only the spatial grid lookup.
        l,top,r,bottom=get(query+0x50,"4f")
        for i in range(n):
            ax,ay,bx,by=struct.unpack_from("<4f",wire,5+21*i)
            if min(ax,bx)>r or max(ax,bx)<l or min(ay,by)>bottom or max(ay,by)<top: continue
            run(0x439780,EAX=query,ESI=segments+24*i,EBX=0)
        if get(contacts+0x500,"I")== (0,):
            run(0x412fdd,0x412ff7,EDI=hero)
            return None,get(hero+12,"ff"),get(hero+0x1d0,"ff")
        assert get(contacts+0x500,"I")== (1,)
        nx,ny,t,obj,segment = get(contacts,"fffII")
        assert (nx,ny,obj)==(0,-1,0) and segment==segments+24*7
        # Resume at the original solver's first contact, including the hero vtable callback.
        response_sp=sp-0x800
        put(response_sp+0xc,"4f",dx,dy,*get(hero+12,"ff"))
        cpu.mem_write(response_sp+0xa0,bytes(cpu.mem_read(contacts,20)))
        cpu.reg_write(reg.UC_X86_REG_ESP,response_sp)
        cpu.reg_write(reg.UC_X86_REG_EBX,0)
        cpu.reg_write(reg.UC_X86_REG_EDI,hero)
        cpu.emu_start(0x4399f0,0x439b2d,timeout=500_000,count=3000)
        assert cpu.reg_read(reg.UC_X86_REG_EIP)==0x439b2d
        run(0x412fdd,0x412ff7,EDI=hero)
        return t,get(hero+12,"ff"),get(hero+0x1d0,"ff")

    # Sweep through the floor, then press down again while already standing.
    first,rest,vel=move(0,32)
    second,again,vel2=move(0,1)
    assert first==0.75 and second==0 and rest==again==(-5831,-33) and vel==vel2==(0,0)
    if inputs is not None:
        rows=[]
        for direction,jump in inputs:
            put(hero+0x228,"b",direction)
            put(hero+0x553,"B",int(direction!=0))
            run(0x413220,0x41323e,EDI=hero)
            run(0x4132d9,0x413469,EDI=hero,EBX=hero+0x1d0,EBP=0)
            run(0x4134b5,0x4134b7)
            if jump:
                run(0x41bfc5,0x41c005,ESI=hero)
            elif get(hero+0x564,"I")[0]:
                run(0x413575,0x4135f0,EDI=hero,EBX=hero+0x1d0,EBP=0)
            contact,position,velocity=move(*get(hero+0x1d0,"ff"))
            if contact is not None: put(hero+0x564,"I",0)
            rows.append((*position,*velocity,contact is not None))
            put(hero+0x538,"b",direction)
        return rows
    return spawn,rest,(round(rest[0]+ox),round(rest[1]+oy),int(width),int(height))


def main(game, build):
    data = game / "data"
    exe = checked_bytes(game/"Game.exe","10bd494db5d1272e60f063f937c98f688976abb59c94c8cc5eab0a3947b07749")
    map_path = data/"maps/map1-1.map"
    level = checked_bytes(map_path,"0f9d91c0d3d61f2309aca9c9e198e59cb48a77226b87adfb397232d04008fdfa")
    config = configparser.ConfigParser()
    config.read(data/"objects/hero/cat.ini",encoding="latin1")
    stem = Path(config["stand"]["name"].replace("\\","/")).with_suffix("")
    with Image.open(game/stem.with_suffix(".jpg")) as color, Image.open(game/stem.with_name("_"+stem.name+".tga")) as mask:
        spawn,rest,(x,y,w,h) = windows_pose(exe,level,map_path.with_suffix(".wrf").read_bytes(),config,color.size)
        print(f"Windows: spawn={spawn}, resting anchor={rest}, segment=7, idle rectangle={(x,y,w,h)}",flush=True)
        viewport = [str(x),str(y),str(w),str(h)]
        cli = build/"terrain.exe"
        ground,pose = build/"player-reference-background.png",build/"map1-1-alex.png"
        subprocess.run([cli,"render",data,map_path,ground,*viewport],check=True)
        report=subprocess.check_output([cli,"player",data,map_path,pose,*viewport],text=True)
        assert "Player: spawn=(-5831,-57), rest=(-5831,-33), WRF segment 7" in report
        print(report.strip())
        with Image.open(ground) as bg, Image.open(pose) as actual:
            frame = color.crop((0,0,w,h)).convert("RGBA")
            frame.putalpha(mask.crop((0,0,w,h)).convert("L"))
            expected=Image.alpha_composite(bg.convert("RGBA"),frame)
            delta=ImageChops.difference(actual.convert("RGBA"),expected)
            assert delta.getchannel("A").getextrema()[1]<=1 and max(hi for _,hi in delta.getextrema()[:3])<=3, delta.getextrema()
            print("Standing sprite agrees with the Windows placement; second contact did not move the feet.")

        inputs=[(1,0)]*28+[(-1,0)]*12+[(0,0)]*4+[(1,1)]+[(1,0)]*90+[(0,0)]*5
        expected=windows_pose(exe,level,map_path.with_suffix(".wrf").read_bytes(),config,color.size,inputs)
        trace=subprocess.check_output([cli,"trace",data,map_path],text=True,
                                      input="".join(f"{d} {j}\n" for d,j in inputs))
        observed=[list(map(float,row.split())) for row in trace.splitlines()]
        assert len(observed)==len(expected)
        for i,(real,port) in enumerate(zip(expected,observed)):
            assert max(abs(x-y) for x,y in zip(real[:4],port[:4]))<0.002 and bool(port[4])==real[4], (i,real,port)
        assert any(p[1]<-210 for p in observed) and observed[-1][1]==-33
        assert any(p[6]>0 for p in observed) and observed[28][7] and not observed[0][7]
        print(f"Matched Windows dry input, x/y, vx/vy and floor contact for {len(inputs)} ticks; "
              f"jump height {rest[1]-min(p[1] for p in observed):.3f}.")


if __name__=="__main__":
    if not __debug__ or len(sys.argv)!=3: sys.exit("Usage: python check_player.py GAME_DIR NATIVE_BUILD_DIR")
    main(*(Path(arg).resolve() for arg in sys.argv[1:]))
