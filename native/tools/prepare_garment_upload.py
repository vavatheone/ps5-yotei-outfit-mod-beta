"""Pack native garment streams and red texture candidates into an address-free GPU upload image."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

HEADER=struct.Struct("<8sII4Q")
SECTION=struct.Struct("<32s3QII")
TEXTURE_FIXUP=struct.Struct("<32s3QII")
ALLOCATION_BYTES=0x800000


def fnv64(data):
    result=0xcbf29ce484222325
    for byte in data: result=((result^byte)*0x100000001b3)&0xffffffffffffffff
    return result


def pack_sections(sections):
    if not 1<=len(sections)<=16: raise ValueError("unsupported section count")
    image=bytearray(ALLOCATION_BYTES);cursor=4096;rows=[];table=bytearray()
    for name,kind,data in sections:
        if not name or len(name.encode("ascii"))>=32 or any(c not in "abcdefghijklmnopqrstuvwxyz0123456789-_." for c in name):
            raise ValueError("invalid section name")
        if kind not in (1,2,3) or not data or any(row["name"]==name for row in rows):
            raise ValueError("invalid/duplicate section")
        alignment=4096 if kind==2 else 256
        cursor=(cursor+alignment-1)&~(alignment-1)
        if len(data)>len(image)-cursor: raise ValueError("upload image exceeds owned8MiB allocation")
        image[cursor:cursor+len(data)]=data
        digest=fnv64(data)
        table+=SECTION.pack(name.encode(),cursor,len(data),digest,kind,alignment)
        rows.append({"name":name,"kind":kind,"offset":cursor,"bytes":len(data),"alignment":alignment,
                     "fnv64":f"{digest:016x}","sha256":hashlib.sha256(data).hexdigest()})
        cursor+=len(data)
    start=HEADER.size+len(table)
    image[HEADER.size:start]=table
    image[:HEADER.size]=HEADER.pack(b"YOGPU01\0",1,len(rows),len(image),ALLOCATION_BYTES,fnv64(table),fnv64(image[start:]))
    return bytes(image),rows,cursor


def build_image(fit,native_descriptors=False):
    streams=fit/"native-stream-candidates";textures=fit/"native-texture-candidates"
    geometry=json.loads((streams/"stream-report.json").read_bytes())
    materials=json.loads((textures/"conversion-report.json").read_bytes())
    sections=[]
    def verified(directory,row):
        data=(directory/row["file"]).read_bytes()
        if len(data)!=row["bytes"] or hashlib.sha256(data).hexdigest()!=row["sha256"]:
            raise ValueError(f"source content differs from conversion report: {row['file']}")
        return data
    stream_names={"positions.bin":"positions","normal-tangent.bin":"normal-tangent","uv.bin":"uv",
                  "joints.bin":"joints","weights.bin":"weights","indices.bin":"indices",
                  "tangent-handedness.i8":"tangent-sign"}
    for row in geometry["files"]: sections.append((stream_names[row["file"]],1,verified(streams,row)))
    for row in materials["textures"]:
        name={"basecolor":"basecolor-bc1","normal-opengl":"normal-bc5","occlusion":"occlusion-bc4",
              "roughness":"roughness-bc4","metalness":"metalness-bc4"}[row["name"]]
        sections.append((name,2,verified(textures,row)))
    sections.extend((("geometry-metadata",3,(streams/"stream-report.json").read_bytes()),
                     ("texture-metadata",3,(textures/"conversion-report.json").read_bytes())))
    descriptor_rows=[]
    if native_descriptors:
        # Preserve the captured native selectors, mip/tail layout and ancillary
        # bits. Only the captured resource's address is removed from the image.
        descriptors=bytearray()
        for texture in materials["textures"]:
            fmt=texture["format"]
            donor=json.loads((fit/f"yotei-donor-bc{1 if fmt==169 else 5 if fmt==177 else 4}.json").read_bytes())
            if (donor["format"],donor["width"],donor["height"],donor["type"],donor["swizzle_mode"],donor["last_mip"],donor["dcc"])!=(fmt,1024,1024,9,5,10,False):
                raise ValueError("unsupported native descriptor template")
            words=[int(word,16) for word in donor["words"]]
            words[0]=0;words[1]&=~255
            descriptors+=struct.pack("<8I",*words)
            descriptor_rows.append({"texture":texture["name"],"format":fmt,"words":[hex(word) for word in words],
                                    "source_descriptor":f"yotei-donor-bc{1 if fmt==169 else 5 if fmt==177 else 4}.json"})
        sections.extend((("texture-descriptors",3,bytes(descriptors)),("texture-fixups",3,bytes(len(descriptor_rows)*TEXTURE_FIXUP.size))))
        offsets={};cursor=4096
        for name,kind,data in sections:
            alignment=4096 if kind==2 else 256;cursor=(cursor+alignment-1)&~(alignment-1)
            offsets[name]=(cursor,len(data));cursor+=len(data)
        fixups=bytearray()
        for index,row in enumerate(descriptor_rows):
            texture_name={"basecolor":"basecolor-bc1","normal-opengl":"normal-bc5","occlusion":"occlusion-bc4",
                          "roughness":"roughness-bc4","metalness":"metalness-bc4"}[row["texture"]]
            offset,size=offsets[texture_name];descriptor_offset=offsets["texture-descriptors"][0]+index*32
            fixups+=TEXTURE_FIXUP.pack(texture_name.encode(),descriptor_offset,offset,size,row["format"],0)
            row.update({"target_section":texture_name,"descriptor_offset":descriptor_offset,"texture_offset":offset,"texture_bytes":size})
        sections[-1]=("texture-fixups",3,bytes(fixups))
    image,rows,used=pack_sections(sections)
    offsets={row["name"]:row["offset"] for row in rows}
    attributes=[dict(attribute,upload_offset=offsets[stream_names[attribute["file"]]]+attribute["byte_offset"])
                for attribute in geometry["attributes"]]
    report={"status":"address-free upload image; no native texture/material/draw registration",
            "bytes":len(image),"used_bytes":used,"unused_bytes":len(image)-used,
            "sha256":hashlib.sha256(image).hexdigest(),"fnv64":f"{fnv64(image):016x}",
            "vertices":geometry["vertices"],"triangles":geometry["triangles"],
             "sections":rows,"attributes":attributes,
            "limitations":["geometry/sign channels remain shader-layout candidates",
                           "three BC4 channels remain separate until native shader semantics are resolved",
                           "native material/texture registration and draw/LOD attachment are not contained in this image"]}
    if native_descriptors: report["native_texture_descriptors"]={"count":len(descriptor_rows),"relocation_required":True,"templates":descriptor_rows}
    return image,report


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fit_directory",type=Path)
    parser.add_argument("--native-descriptors",action="store_true")
    args=parser.parse_args()
    image,report=build_image(args.fit_directory,args.native_descriptors)
    stem="native-descriptor-upload" if args.native_descriptors else "native-upload"
    (args.fit_directory/f"{stem}.bin").write_bytes(image)
    (args.fit_directory/f"{stem}.json").write_text(json.dumps(report,indent=2)+"\n")
    print(f"Packed {len(report['sections'])} verified sections: {report['used_bytes']} / {len(image)} bytes")
    print(f"SHA256 {report['sha256']}")
