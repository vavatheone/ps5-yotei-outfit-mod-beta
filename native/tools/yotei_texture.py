"""Read-only GFX10 2D descriptor / BC texture conversion for observed clothing.

Bit layouts: Mesa gfx10-rsrc.json. Non-XOR 4KiB standard-swizzle equations:
AMD AddrLib gfx10SwizzlePattern.h (SW_4K_S, 8/16 bytes per BC element).
Only mip0, 2D, non-DCC BC1/BC4/BC5 are decoded. No console communication/writes.
"""
import argparse
import json
from pathlib import Path
import struct
import sys

import numpy as np
from PIL import Image

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"yotei-outfit"))
from compare import read_snapshot
from skeleton_report import covered_bytes

FORMATS={169:("BC1_UNORM",8),170:("BC1_SRGB",8),175:("BC4_UNORM",8),177:("BC5_UNORM",16)}


def descriptor(raw):
    if len(raw)!=32: raise ValueError("expected eight descriptor words")
    w=struct.unpack("<8I",raw)
    fmt=(w[1]>>20)&511
    return {"words":[hex(value) for value in w],"base_address":hex((w[0]<<8)|((w[1]&255)<<40)),
            "format":fmt,"format_name":FORMATS.get(fmt,("unsupported",0))[0],
            "width":(((w[2]&4095)<<2)|(w[1]>>30))+1,"height":((w[2]>>14)&16383)+1,
            "type":w[3]>>28,"swizzle_mode":(w[3]>>20)&31,"bc_swizzle":(w[3]>>25)&7,
            "base_mip":(w[3]>>12)&15,"last_mip":(w[3]>>16)&15,
            "array_base":(w[4]>>16)&8191,"depth":(w[4]&8191)+1,
            "dcc":bool(w[6]&(1<<21)),"component_selectors":[(w[3]>>shift)&7 for shift in (0,3,6,9)]}


def sw4k_addresses(width,height,element_bytes):
    if element_bytes not in (8,16) or not 0<width<=4096 or not 0<height<=4096:
        raise ValueError("unsupported block dimensions/element size")
    # Coordinates here count BC blocks, not uncompressed pixels.
    tile_width=32 if element_bytes==8 else 16
    tile_height=16
    x,y=np.meshgrid(np.arange(width,dtype=np.uint64),np.arange(height,dtype=np.uint64))
    result=((y//tile_height)*((width+tile_width-1)//tile_width)+x//tile_width)*4096
    x_bits=(3,6,7,9,11) if element_bytes==8 else (6,7,9,11)
    for bit,destination in enumerate(x_bits): result|=((x>>bit)&1)<<destination
    for bit,destination in enumerate((4,5,8,10)): result|=((y>>bit)&1)<<destination
    size=((width+tile_width-1)//tile_width)*((height+tile_height-1)//tile_height)*4096
    return result.astype(np.int64),size


def untile(raw,width,height,element_bytes):
    addresses,size=sw4k_addresses(width,height,element_bytes)
    if len(raw)<size: raise ValueError("captured tiled surface is incomplete")
    source=np.frombuffer(raw,dtype=np.uint8)
    return source[addresses[:,:,None]+np.arange(element_bytes)].tobytes()


def tile(raw,width,height,element_bytes):
    addresses,size=sw4k_addresses(width,height,element_bytes)
    if len(raw)!=width*height*element_bytes: raise ValueError("linear BC surface size differs")
    result=np.zeros(size,dtype=np.uint8)
    result[addresses[:,:,None]+np.arange(element_bytes)]=np.frombuffer(raw,dtype=np.uint8).reshape(height,width,element_bytes)
    return result.tobytes()


def mip0_region(width,height,element_bytes,last_mip):
    """4KiB standard 2D layout stores the shared tail and smaller mips first.

    Return mip0 byte offset/size and whole-chain size for non-tail mip0.
    Mip-tail internals are not interpreted by this function.
    """
    if width<4 or height<4 or width&(width-1) or height&(height-1) or last_mip<0 or last_mip>14:
        raise ValueError("only bounded power-of-two image mip chains supported")
    bw,bh=width//4,height//4
    tile_width=32 if element_bytes==8 else 16
    if bw<=tile_width//2 and bh<=16: raise ValueError("mip0 itself is in the shared tail")
    sizes=[]; has_tail=False
    for level in range(last_mip+1):
        w,h=max(1,bw>>level),max(1,bh>>level)
        if w<=tile_width//2 and h<=16:
            has_tail=True; break
        _,size=sw4k_addresses(w,h,element_bytes)
        sizes.append(size)
    offset=(4096 if has_tail else 0)+sum(sizes[1:])
    return offset,sizes[0],offset+sizes[0]


def mip_layout(width,height,element_bytes,last_mip):
    """Narrow POT, 2D, SW4KB_S layout with reverse order and a shared mip tail."""
    if element_bytes not in (8,16) or min(width,height)<4 or width&(width-1) or height&(height-1) or not 0<=last_mip<=int(np.log2(max(width,height))):
        raise ValueError("unsupported image/mip layout")
    tw,th=(32 if element_bytes==8 else 16),16
    rows=[]; tail=None
    for level in range(last_mip+1):
        w,h=max(1,width>>level),max(1,height>>level)
        bw,bh=(w+3)//4,(h+3)//4
        if tail is None and bw<=tw//2 and bh<=th and last_mip-level+1<=8: tail=level
        rows.append({"level":level,"width":w,"height":h,"blocks_x":bw,"blocks_y":bh,"tail":tail is not None})
    if tail==0: raise ValueError("mip0 tail layout outside this conversion scope")
    offset=4096 if tail is not None else 0
    for level in range((tail if tail is not None else len(rows))-1,-1,-1):
        row=rows[level]; _,size=sw4k_addresses(row["blocks_x"],row["blocks_y"],element_bytes)
        row.update({"offset":offset,"size":size}); offset+=size
    if tail is not None:
        micro_width=8 if element_bytes==8 else 4
        for row in rows[tail:]:
            m=7-(row["level"]-tail)
            tail_offset=(16<<m) if m>6 else (m<<8)
            x=sum(((tail_offset>>(9+2*i))&1)<<i for i in range(6))
            y=sum(((tail_offset>>(8+2*i))&1)<<i for i in range(6))
            row.update({"offset":0,"size":4096,"tail_x":x*micro_width,"tail_y":y*4})
    return rows,offset


def mip_addresses(row,element_bytes):
    if not row["tail"]:
        addresses,_=sw4k_addresses(row["blocks_x"],row["blocks_y"],element_bytes)
    else:
        addresses,_=sw4k_addresses(32 if element_bytes==8 else 16,16,element_bytes)
        x,y=row["tail_x"],row["tail_y"]
        addresses=addresses[y:y+row["blocks_y"],x:x+row["blocks_x"]]
        if addresses.shape!=(row["blocks_y"],row["blocks_x"]): raise ValueError("mip tail exceeds tile")
    return addresses+row["offset"]


def pack_mip_chain(levels,width,height,element_bytes):
    rows,size=mip_layout(width,height,element_bytes,len(levels)-1)
    packed=np.zeros(size,dtype=np.uint8)
    for raw,row in zip(levels,rows):
        expected=row["blocks_x"]*row["blocks_y"]*element_bytes
        if len(raw)!=expected: raise ValueError("linear mip byte count differs")
        address=mip_addresses(row,element_bytes)
        packed[address[:,:,None]+np.arange(element_bytes)]=np.frombuffer(raw,dtype=np.uint8).reshape(row["blocks_y"],row["blocks_x"],element_bytes)
    return packed.tobytes(),rows


def unpack_mip_chain(raw,width,height,element_bytes,last_mip):
    rows,size=mip_layout(width,height,element_bytes,last_mip)
    if len(raw)!=size: raise ValueError("tiled mip-chain size differs")
    packed=np.frombuffer(raw,dtype=np.uint8)
    return [packed[mip_addresses(row,element_bytes)[:,:,None]+np.arange(element_bytes)].tobytes() for row in rows]


def bc4(blocks):
    a=blocks[:,0].astype(np.uint16); b=blocks[:,1].astype(np.uint16)
    palette=np.zeros((len(blocks),8),dtype=np.uint16); palette[:,0]=a; palette[:,1]=b
    long=a>b
    for index in range(2,8):
        if index<6: short=((6-index)*a+(index-1)*b)//5
        else: short=np.full(len(blocks),0 if index==6 else 255,dtype=np.uint16)
        palette[:,index]=np.where(long,((8-index)*a+(index-1)*b)//7,short)
    packed=np.zeros(len(blocks),dtype=np.uint64)
    for i in range(6): packed|=blocks[:,i+2].astype(np.uint64)<<(8*i)
    indices=((packed[:,None]>>(3*np.arange(16,dtype=np.uint64)))&7).astype(int)
    return np.take_along_axis(palette,indices,axis=1).astype(np.uint8)


def decode_bc(raw,width,height,fmt):
    if fmt not in FORMATS or width%4 or height%4 or width<=0 or height<=0:
        raise ValueError("unsupported BC surface")
    element=FORMATS[fmt][1]
    if len(raw)!=(width//4)*(height//4)*element: raise ValueError("BC block count differs")
    blocks=np.frombuffer(raw,dtype=np.uint8).reshape(-1,element)
    result=np.full((len(blocks),16,4),255,dtype=np.uint8)
    if fmt in (169,170):
        endpoints=blocks[:,:4].copy().view("<u2").reshape(-1,2).astype(np.uint32)
        palette=np.zeros((len(blocks),4,4),dtype=np.uint16); palette[:,:,3]=255
        for i in range(2):
            color=endpoints[:,i]
            r=(color>>11)&31; g=(color>>5)&63; b=color&31
            palette[:,i,:3]=np.stack(((r<<3)|(r>>2),(g<<2)|(g>>4),(b<<3)|(b>>2)),axis=1)
        long=endpoints[:,0]>endpoints[:,1]
        palette[:,2,:3]=np.where(long[:,None],(2*palette[:,0,:3]+palette[:,1,:3])//3,
                                 (palette[:,0,:3]+palette[:,1,:3])//2)
        palette[:,3,:3]=np.where(long[:,None],(palette[:,0,:3]+2*palette[:,1,:3])//3,0)
        palette[~long,3,3]=0
        packed=blocks[:,4:8].copy().view("<u4").ravel()
        indices=((packed[:,None]>>(2*np.arange(16,dtype=np.uint32)))&3).astype(int)
        result=palette[np.arange(len(blocks))[:,None],indices].astype(np.uint8)
    elif fmt==175:
        result[:,:,:3]=bc4(blocks)[:,:,None]
    else:
        result[:,:,0]=bc4(blocks[:,:8]); result[:,:,1]=bc4(blocks[:,8:])
        result[:,:,2]=255 # raw R/G diagnostic, not reconstructed shader normal
    return result.reshape(height//4,width//4,4,4,4).transpose(0,2,1,3,4).reshape(height,width,4)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("descriptors",type=Path)
    parser.add_argument("pixels",type=Path)
    parser.add_argument("--descriptor",type=lambda value:int(value,0),required=True)
    parser.add_argument("--output",type=Path,required=True)
    parser.add_argument("--extra-pixels",type=Path,action="append",default=[])
    args=parser.parse_args()
    identity,_,descriptors=read_snapshot(args.descriptors); other,_,pixels=read_snapshot(args.pixels)
    if identity!=other: parser.error("descriptor/pixel process identities differ")
    for extra in args.extra_pixels:
        extra_identity,_,extra_blocks=read_snapshot(extra)
        if extra_identity!=identity: parser.error("additional capture process identity differs")
        try:
            fresh_descriptor=covered_bytes(extra_blocks,args.descriptor,32)
        except ValueError: fresh_descriptor=None
        if fresh_descriptor is not None and fresh_descriptor!=covered_bytes(descriptors,args.descriptor,32):
            parser.error("descriptor changed between captures")
        for address,data in extra_blocks.items():
            if address in pixels and pixels[address]!=data: parser.error("conflicting overlapping capture data")
            pixels[address]=data
    info=descriptor(covered_bytes(descriptors,args.descriptor,32))
    if info["type"]!=9 or info["base_mip"] or info["swizzle_mode"]!=5 or info["dcc"] or info["array_base"] or info["depth"]!=1 or info["bc_swizzle"]:
        parser.error("only observed mip0 non-XOR SW4KB_S 2D non-DCC textures supported")
    if info["format"] not in FORMATS: parser.error("unsupported BC format")
    width,height=info["width"],info["height"]
    offset,size,chain_size=mip0_region(width,height,FORMATS[info["format"]][1],info["last_mip"])
    raw=covered_bytes(pixels,int(info["base_address"],0)+offset,size)
    linear=untile(raw,width//4,height//4,FORMATS[info["format"]][1])
    image=Image.fromarray(decode_bc(linear,width,height,info["format"]))
    image.save(args.output)
    chain=covered_bytes(pixels,int(info["base_address"],0),chain_size)
    levels=unpack_mip_chain(chain,width,height,FORMATS[info["format"]][1],info["last_mip"])
    mip_checks=[]
    for level in (1,2,4,info["last_mip"]):
        if not 0<level<len(levels): continue
        w,h=max(1,width>>level),max(1,height>>level)
        decoded=decode_bc(levels[level],max(4,w),max(4,h),info["format"])[:h,:w]
        resized=np.asarray(image.resize((w,h),Image.Resampling.BOX))
        output=args.output.with_name(args.output.stem+f"-mip{level}.png")
        Image.fromarray(decoded).save(output)
        mip_checks.append({"level":level,"mean_absolute_byte_difference_from_box_filtered_mip0":float(np.abs(decoded[:,:,:3].astype(float)-resized[:,:,:3]).mean())})
    info.update({"decoded_image":str(args.output),"tiled_mip0_bytes":size,"mip0_offset":offset,
                 "chain_bytes":chain_size,"read_only":True,"component_swizzle_applied":False,
                 "native_mip_diagnostics":mip_checks})
    args.output.with_suffix(".json").write_text(json.dumps(info,indent=2)+"\n")
    print(json.dumps(info,indent=2))
