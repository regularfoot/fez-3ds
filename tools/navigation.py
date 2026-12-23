"""Original MapTree, map screenshots and 3D inventory. No generated room names."""
from collections import Counter
import struct
from fez_content import Record, check
from levels import NAMES, MAPS, ARTIFACTS
from village import NORMALS

# FaceOrientation enum in the serialized level and map readers.
AXES=((-1,0,0),(0,-1,0),(0,0,-1),(1,0,0),(0,1,0),(0,0,1))
SIZES=(1.,2.,.5)


def tree(root):
    nodes=[]
    def visit(n,parent,pos,incoming=None):
        here=len(nodes)
        nodes.append((n,parent,pos))
        # Avoid obscuring the incoming edge. Parallel exits are spread
        # along the perpendicular horizontal axis by their multi-branch ID.
        for e in n.edges:
            if e.node.kind!=2:
                continue
            if any(other.face==e.face and other.node.kind!=2 for other in n.edges):
                for face in (4,1):
                    if all(other.face!=face for other in n.edges):
                        e.face=face
                        break
        counts=Counter(e.face for e in n.edges)
        index=Counter()
        for e in n.edges:
            count=counts[e.face]
            k=index[e.face]-(count-1)*.5
            index[e.face]+=1
            face=e.face if incoming is None or (e.face-incoming)%6!=3 else incoming
            norm=AXES[face]
            a,b=n.kind,e.node.kind
            length=3+(SIZES[a]+SIZES[b])*.5
            if 1 in (a,b) and 2 not in (a,b):
                length+=1
            if 2 in (a,b) and count==1:
                length-=1 if norm[1]==0 else 2
            length*=1.25+e.oversize
            branch=length*.375*k*(1.5 if a==0 and b==0 else 1)
            end=tuple(p+q*length+(mask-abs(q))*branch for p,q,mask in zip(pos,norm,(1,0,1)))
            visit(e.node,here,end,face)
    visit(root,0,(0.,0.,0.))
    return nodes


def thumbnail(t):
    # Door vignettes are larger than the node faces on the world map.
    # Retain at least 64 texels across even for the smallest interior.
    check(t.w==t.h and t.w in (128,256,512),"map image size")
    stride=2 if t.w==128 else 4
    return Record(w=t.w//stride,h=t.h//stride,pixels=b''.join(t.pixels[i:i+4]
                  for y in range(stride//2,t.h,stride)
                  for i in range((y*t.w+stride//2)*4,(y+1)*t.w*4,stride*4)))


def build(content,output,story):
    from prepare_room import Atlas,Scene
    atlas=Atlas(1024)
    root=content.open("maptree").map_tree()
    nodes=tree(root)
    check(0<len(nodes)<=160,"map capacity")
    for n,_,_ in nodes:
        photo=content.open("other textures/map_screens/"+n.name).texture()
        atlas.add("map/"+n.name,thumbnail(photo),"sprite")
    cube=content.open("art objects/menu_cubeao").art()
    models=[("cube",cube.texture,cube.mesh)]
    tiles=content.open("trile sets/untitled").trile_set()
    for actor in (23,59,25,4):
        m=next(m for m in tiles.tiles.values() if m.actor==actor and m.mesh.vertices)
        models.append((str(actor),tiles.texture,m.mesh))
    hearts=content.open("trile sets/lib_int").trile_set()
    heart=next(m for m in hearts.tiles.values() if m.actor==84 and m.mesh.vertices)
    models.append(("84",hearts.texture,heart.mesh))
    for name in (*ARTIFACTS,"TOME_BAO","TOME_COVERAO"):
        obj=content.open("art objects/"+name).art()
        models.append((name,obj.texture,obj.mesh))
    for k,t,m in models:
        atlas.add(k,t,"mesh",m)
    decorations=["menu_cube_cover","maps/map_crypt_d_1","map_controls/icons","maps/map_crypt_d_2"]
    for k in decorations:
        atlas.add(k,content.open("other textures/"+k).texture(),"sprite")
    decorations.extend(("flare","rainbow_flare"))
    atlas.add("flare",content.open("background planes/flare").texture(),"sprite")
    atlas.add("rainbow_flare",content.open("other textures/rainbow_flare").texture(),"sprite")
    for prefix in ("","small_","code_machine_"):
        for suffix in ("","_anti"):
            key="glow/"+prefix+"glowbit"+suffix
            atlas.add(key,content.open("other textures/"+key).texture(),"sprite")
            decorations.append(key)
    decorations.append("smooth_ray")
    atlas.add("smooth_ray",content.open("other textures/smooth_ray").texture(),"sprite")
    for key in ("glow/secret_passage","pages/blank"):
        decorations.append(key)
        atlas.add(key,content.open("other textures/"+key).texture(),"sprite")
    # The 768-wide menu cube and the 256-wide glow cannot share one
    # skyline row once both one-texel gutters are included.
    atlas.pack(priority=("cube",))
    story.write(struct.pack("<I",len(nodes)))
    for n,parent,pos in nodes:
        k="map/"+n.name
        x,y=atlas.origins[k]
        goal=n.goal
        index=NAMES.index(n.name) if n.name in NAMES else 0xffffffff
        story.write(struct.pack("<II3ff4H8B",index,parent,*pos,SIZES[n.kind],
                    x,y,*atlas.items[k][4:6],goal.chests,goal.locked,goal.doors,goal.cubes,
                    goal.bits,goal.secrets,n.lesser,n.warp))
    scene=Scene(atlas,None)
    parts=[]
    for name,_,m in models:
        i=len(scene.indices)
        j=len(scene.vertices)
        scene.add(name,m,(0,0,0),(0,0,0,1),lit=False)
        for k,vert in enumerate(m.vertices):
            nx,ny,nz=NORMALS[vert[3]]
            value=round(190+48*ny+26*nz+12*nx)
            if name=="cube" and ny==0: value=255
            scene.vertices[j+k]=(*scene.vertices[j+k][:5],value,value,value,255)
        parts.append((i,len(m.indices)))
    check(len(scene.vertices)<65532,"inventory mesh")
    with (output/"navigation.bin").open("wb") as file:
        file.write(struct.pack("<4sII",b"FNM9",len(scene.vertices),len(scene.indices)))
        for part in parts:
            file.write(struct.pack("<II",*part))
        for key in decorations:
            file.write(struct.pack("<4H",*atlas.origins[key],*atlas.items[key][4:6]))
        for x,y,z,u,v,r,g,b,a in scene.vertices:
            file.write(struct.pack("<6h4B",round(x*64),round(y*64),round(z*64),64,
                                   round(u*16384),round(v*16384),r,g,b,a))
        file.write(struct.pack(f"<{len(scene.indices)}H",*scene.indices))
        # The lightning and rain images each use a single colour. Keep
        # their alpha at full precision in one PICA A8 sheet.
        bolt=content.open("other textures/rain/lightning_a").texture()
        drop=content.open("other textures/rain/rain").texture()
        check((bolt.w,bolt.h,drop.w,drop.h)==(256,512,2,64),"rain texture layout")
        sheet=bytearray(256*512)
        for y in range(512):
            for x in range(256):
                alpha=bolt.pixels[4*(y*256+x)+3]
                if x<8:
                    check(not alpha,"lightning margin")
                    if x<2 and y<64:
                        alpha=drop.pixels[4*(y*2+x)+3]
                    elif x==4 and not y:
                        alpha=255
                morton=(x&1)|((y&1)<<1)|((x&2)<<1)|((y&2)<<2)|((x&4)<<2)|((y&4)<<3)
                sheet[(y//8)*256*8+(x//8)*64+morton]=alpha
        file.write(sheet)
        # 5551 is enough for the small opaque map tiles. One 2 MiB
        # texture is shared by all nodes and all sides of the inventory.
        b=atlas.tiled()
        data=bytearray(1024*1024*2)
        for p in range(0,len(b),4):
            a,blue,green,red=b[p:p+4]
            n=(red>>3)<<11|(green>>3)<<6|(blue>>3)<<1|(a>>7)
            data[p//2]=n&255
            data[p//2+1]=n>>8
        file.write(data)
        # Keep the cover and default Crypt page at their original indices.
        # The remaining sixteen map images fit next to the bound book.
        paper=bytearray(512*256*2)
        def paste(tex,left,top):
            for y in range(tex.h):
                for x in range(tex.w):
                    p=(y*tex.w+x)*4
                    r,g,b,a=tex.pixels[p:p+4]
                    t=left+x
                    u=top+y
                    morton=(t&1)|((u&1)<<1)|((t&2)<<1)|((u&2)<<2)|((t&4)<<2)|((u&4)<<3)
                    dest=((u//8)*512*8+(t//8)*64+morton)*2
                    struct.pack_into("<H",paper,dest,(r>>3)<<11|(g>>3)<<6|(b>>3)<<1|(a>>7))
        for index,name in enumerate(MAPS[1:]):
            for side in range(2):
                image=content.open(f"other textures/maps/{name}_{side+1}").texture()
                check(image.w==image.h==64,"map dimensions")
                slot=index*2+side
                paste(image,slot%4*64,slot//4*64)
        pages=content.open("other textures/pages/tome_pages").texture()
        check(pages.w==pages.h==256,"book dimensions")
        paste(pages,256,0)
        file.write(paper)
    return len(nodes)
