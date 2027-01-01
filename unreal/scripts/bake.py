# Builds every original mesh, material and the map for the trial. Re-run any time: it overwrites /Game/Calyx only.
import unreal, math, random
ROOT='/Game/Calyx'
EAL=unreal.EditorAssetLibrary; MEL=unreal.MaterialEditingLibrary; MP=unreal.MaterialProperty
tools=unreal.AssetToolsHelpers.get_asset_tools()
V=lambda *a: unreal.Vector(*a)
def add(a,b): return (a[0]+b[0],a[1]+b[1],a[2]+b[2])
def sub(a,b): return (a[0]-b[0],a[1]-b[1],a[2]-b[2])
def mul(a,s): return (a[0]*s,a[1]*s,a[2]*s)
def dot(a,b): return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]
def cross(a,b): return (a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0])
def norm(a):
    l=math.sqrt(dot(a,a)) or 1; return mul(a,1/l)
def smooth(a,b,x):
    t=min(1,max(0,(x-a)/(b-a))); return t*t*(3-2*t)

# ------------------------------------------------------------------ materials
def material(name, build, two_sided=False, foliage=False, usage_instanced=False):
    path=ROOT+'/Materials/'+name
    if EAL.does_asset_exist(path): m=unreal.load_asset(path); MEL.delete_all_material_expressions(m)
    else: m=tools.create_asset(name,ROOT+'/Materials',unreal.Material,unreal.MaterialFactoryNew())
    m.set_editor_property('two_sided',two_sided)
    m.set_editor_property('shading_model',unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE if foliage else unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    m.set_editor_property('used_with_instanced_static_meshes',usage_instanced)
    def E(cls,**props):
        e=MEL.create_material_expression(m,getattr(unreal,'MaterialExpression'+cls),-400,0)
        for k,v in props.items(): e.set_editor_property(k,v)
        return e
    def C(src,dst,pin='',out=''):
        if MEL.connect_material_expressions(src,out,dst,pin): return
        ins=[str(n) for n in MEL.get_material_expression_input_names(dst)]
        for n in ([x for x in ins if pin.lower() in x.lower()] or ins[:1]):
            if MEL.connect_material_expressions(src,out,dst,n): return
        raise AssertionError((name,type(dst).__name__,pin,out,ins))
    def P(src,prop,out=''): assert MEL.connect_material_property(src,out,prop), (name,prop)
    def const(x): return E('Constant',r=x)
    def col(r,g,b): return E('Constant3Vector',constant=unreal.LinearColor(r,g,b,1))
    def op(cls,a,b,ao='',bo=''): e=E(cls); C(a,e,'A',ao); C(b,e,'B',bo); return e
    def lerp(a,b,t,to=''): e=E('LinearInterpolate'); C(a,e,'A'); C(b,e,'B'); C(t,e,'Alpha',to); return e
    def noise(pos,scale,levels=3,lo=0.0,hi=1.0): e=E('Noise',scale=scale,levels=levels,output_min=lo,output_max=hi,quality=1); C(pos,e,'Position') if pos else None; return e
    class K: pass
    k=K(); k.E,k.C,k.P,k.const,k.col,k.op,k.lerp,k.noise=E,C,P,const,col,op,lerp,noise
    build(k); MEL.recompile_material(m); EAL.save_asset(path); return m

def surface(base, dark, rough, metal=0.0, scale=0.12, emissive=None):
    """Worn two-tone surface. Vertex colour R darkens crevices, local noise breaks up the tone."""
    def b(k):
        pos=k.E('LocalPosition') if hasattr(unreal,'MaterialExpressionLocalPosition') else k.E('WorldPosition')
        n=k.noise(pos,scale,4); vc=k.E('VertexColor')
        tone=k.lerp(k.col(*dark),k.col(*base),n)
        k.P(k.op('Multiply',tone,vc,bo='R'),MP.MP_BASE_COLOR)
        k.P(k.lerp(k.const(min(1,rough+0.18)),k.const(max(0.05,rough-0.1)),n),MP.MP_ROUGHNESS)
        k.P(k.const(metal),MP.MP_METALLIC)
    return b
WOOD=material('M_Wood',surface((0.27,0.16,0.085),(0.11,0.06,0.03),0.72,scale=0.09))
DARKWOOD=material('M_DarkWood',surface((0.13,0.07,0.04),(0.05,0.028,0.018),0.55,scale=0.2))
STRAW=material('M_Straw',surface((0.52,0.37,0.15),(0.27,0.17,0.06),0.95,scale=0.35))
ROPE=material('M_Rope',surface((0.42,0.33,0.2),(0.2,0.14,0.08),0.95,scale=0.6))
LEATHER=material('M_Leather',surface((0.20,0.095,0.045),(0.085,0.038,0.02),0.6,scale=0.25))
COPPER=material('M_Copper',surface((0.72,0.34,0.18),(0.34,0.17,0.11),0.38,1.0,scale=0.18))
STEEL=material('M_Steel',surface((0.55,0.56,0.55),(0.32,0.33,0.34),0.34,1.0,scale=0.2))
CLOTH=material('M_Cloth',surface((0.10,0.19,0.17),(0.055,0.10,0.095),0.92,scale=0.5))
STRING=material('M_String',surface((0.6,0.55,0.44),(0.5,0.45,0.35),0.8))
FEATHER=material('M_Feather',surface((0.62,0.58,0.5),(0.4,0.35,0.28),0.9),two_sided=True)
ROCK=material('M_Rock',surface((0.27,0.265,0.24),(0.11,0.115,0.095),0.9,scale=0.03),usage_instanced=True)
BARK=material('M_Bark',surface((0.36,0.32,0.27),(0.12,0.10,0.08),0.92,scale=0.06),usage_instanced=True)

def foliage(root,tip,dry,wind,rough=0.62):
    """UV.y is height along the blade: dark at the root, lit at the tip, swaying with it."""
    def b(k):
        uv=k.E('TextureCoordinate'); h=k.E('ComponentMask',r=False,g=True,b=False,a=False); k.C(uv,h)
        wp=k.E('WorldPosition'); patch=k.noise(wp,0.0016,3); fine=k.E('PerInstanceRandom')
        tipc=k.lerp(k.col(*tip),k.col(*dry),k.op('Multiply',patch,k.op('Add',fine,k.const(0.25))))
        c=k.lerp(k.col(*root),tipc,h); k.P(c,MP.MP_BASE_COLOR)
        k.P(k.op('Multiply',c,k.const(0.55)),MP.MP_SUBSURFACE_COLOR)
        k.P(k.const(rough),MP.MP_ROUGHNESS); k.P(k.const(0.25),MP.MP_SPECULAR)
        # Two slow sines rolling across the field.
        t=k.E('Time'); mx=k.E('ComponentMask',r=True,g=False,b=False,a=False); k.C(wp,mx); my=k.E('ComponentMask',r=False,g=True,b=False,a=False); k.C(wp,my)
        ph=k.op('Add',k.op('Multiply',mx,k.const(0.0042)),k.op('Multiply',my,k.const(0.0026)))
        s1=k.E('Sine',period=6.28318); k.C(k.op('Add',ph,k.op('Multiply',t,k.const(1.5))),s1)
        s2=k.E('Sine',period=6.28318); k.C(k.op('Add',k.op('Multiply',ph,k.const(5.3)),k.op('Multiply',t,k.const(3.7))),s2)
        sway=k.op('Add',k.op('Add',s1,k.op('Multiply',s2,k.const(0.35))),k.const(0.4))
        amt=k.op('Multiply',k.op('Multiply',sway,k.op('Multiply',h,h)),k.const(wind))
        k.P(k.op('Multiply',amt,k.col(1,0.45,-0.12)),MP.MP_WORLD_POSITION_OFFSET)
    return b
GRASS=material('M_Grass',foliage((0.035,0.055,0.016),(0.20,0.27,0.065),(0.40,0.34,0.13),5.5),True,True,True)
LEAF=material('M_Leaf',foliage((0.055,0.10,0.022),(0.16,0.235,0.045),(0.34,0.27,0.06),3.0,0.55),True,True,True)
PETAL=material('M_Petal',foliage((0.05,0.09,0.03),(0.80,0.70,0.48),(0.72,0.38,0.24),5.5),True,True,True)
def ground(k):
    wp=k.E('WorldPosition'); vc=k.E('VertexColor'); a=k.noise(wp,0.0016,3); f=k.noise(wp,0.05,4); g=k.noise(wp,0.009,3)
    turf=k.lerp(k.col(0.055,0.075,0.022),k.col(0.135,0.135,0.05),k.op('Multiply',a,g)); soil=k.lerp(k.col(0.10,0.066,0.038),k.col(0.215,0.155,0.095),f)
    edge=k.E('Saturate'); k.C(k.op('Multiply',vc,k.op('Add',f,k.const(0.75)),ao='R'),edge)
    k.P(k.lerp(turf,soil,edge),MP.MP_BASE_COLOR); k.P(k.lerp(k.const(0.95),k.const(0.82),f),MP.MP_ROUGHNESS); k.P(k.const(0.2),MP.MP_SPECULAR)
GROUND=material('M_Ground',ground)

# ------------------------------------------------------------------ geometry
class Mesh:
    def __init__(s): s.v=[];s.uv=[];s.c=[];s.t={}
    def vert(s,p,uv=(0,0),shade=1.0): s.v.append(p);s.uv.append(uv);s.c.append(shade);return len(s.v)-1
    def tri(s,m,a,b,c): s.t.setdefault(m,[]).append((a,b,c))
    def quad(s,m,a,b,c,d): s.tri(m,a,b,c);s.tri(m,a,c,d)
    def tube(s,m,path,radii,sides=12,caps=True,flat=1.0,side=None,shades=None):
        """Sweeps an ellipse along a path. flat squashes it across the side axis."""
        rings=[]; n=len(path); ref=side or (0,0,1)
        L=0
        for i,p in enumerate(path):
            d=norm(sub(path[min(i+1,n-1)],path[max(i-1,0)]))
            u=cross(ref,d)
            if dot(u,u)<1e-4: u=cross((1,0,0),d)
            u=norm(u); w=norm(cross(d,u))
            if i: L+=math.dist(path[i],path[i-1])
            r=radii[i] if isinstance(radii,(list,tuple)) else radii
            sh=shades[i] if shades else 1.0
            rings.append([s.vert(add(p,add(mul(u,math.cos(a)*r*flat),mul(w,math.sin(a)*r))),(j/sides,L/40),sh) for j in range(sides+1) for a in [j/sides*2*math.pi]])
        for i in range(n-1):
            for j in range(sides): s.quad(m,rings[i][j],rings[i][j+1],rings[i+1][j+1],rings[i+1][j])
        if caps:
            for i,rev in ((0,True),(n-1,False)):
                c=s.vert(path[i]); ring=[s.vert(s.v[q]) for q in rings[i]]
                for j in range(sides): s.tri(m,*((c,ring[j+1],ring[j]) if rev else (c,ring[j],ring[j+1])))
    def box(s,m,c,h,ax=((1,0,0),(0,1,0),(0,0,1)),bevel=0.12):
        """A chamfered block built as a superellipse so no edge is razor sharp."""
        n=12
        def pt(u,v):
            f=lambda x: math.copysign(abs(x)**bevel,x)
            x,y,z=f(math.cos(v))*f(math.cos(u)),f(math.cos(v))*f(math.sin(u)),f(math.sin(v))
            return add(c,add(add(mul(ax[0],x*h[0]),mul(ax[1],y*h[1])),mul(ax[2],z*h[2])))
        grid=[[s.vert(pt(i/(n*2)*2*math.pi+0.01,(j/n-0.5)*math.pi)) for i in range(n*2+1)] for j in range(n+1)]
        for j in range(n):
            for i in range(n*2): s.quad(m,grid[j][i],grid[j][i+1],grid[j+1][i+1],grid[j+1][i])
    def save(s,name,mats,df=True,keep_normals=None):
        dm=unreal.DynamicMesh()
        buf=unreal.GeometryScriptSimpleMeshBuffers()
        keys=list(s.t)
        buf.set_editor_property('vertices',[V(*p) for p in s.v])
        buf.set_editor_property('uv0',[unreal.Vector2D(*u) for u in s.uv])
        buf.set_editor_property('vertex_colors',[unreal.LinearColor(c,c,c,1) for c in s.c])
        if keep_normals: buf.set_editor_property('normals',[V(*n) for n in keep_normals])
        tris=[];ids=[]
        for i,k in enumerate(keys):
            for a,b,c in s.t[k]: tris.append(unreal.IntVector(a,c,b)); ids.append(i)
        buf.set_editor_property('triangles',tris); buf.set_editor_property('tri_group_i_ds',ids)
        for i,k in enumerate(keys): pass
        # one append per material keeps material ids simple
        start=0
        for i,k in enumerate(keys):
            b2=unreal.GeometryScriptSimpleMeshBuffers(); used={}; vs=[]
            T=[]
            for tri in s.t[k]:
                r=[]
                for q in tri:
                    if q not in used: used[q]=len(vs); vs.append(q)
                    r.append(used[q])
                T.append(unreal.IntVector(r[0],r[2],r[1]))
            b2.set_editor_property('vertices',[V(*s.v[q]) for q in vs]); b2.set_editor_property('uv0',[unreal.Vector2D(*s.uv[q]) for q in vs])
            b2.set_editor_property('vertex_colors',[unreal.LinearColor(s.c[q],s.c[q],s.c[q],1) for q in vs])
            if keep_normals: b2.set_editor_property('normals',[V(*keep_normals[q]) for q in vs])
            b2.set_editor_property('triangles',T)
            unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm,b2,i)
        if not keep_normals:
            o=unreal.GeometryScriptCalculateNormalsOptions(); so=unreal.GeometryScriptSplitNormalsOptions(); so.set_editor_property('opening_angle_deg',42.0)
            unreal.GeometryScript_Normals.compute_split_normals(dm,so,o)
        path=ROOT+'/Meshes/'+name
        if EAL.does_asset_exist(path): EAL.delete_asset(path)
        opt=unreal.GeometryScriptCreateNewStaticMeshAssetOptions(); opt.set_editor_property('enable_collision',False); opt.set_editor_property('enable_recompute_normals',False); opt.set_editor_property('enable_recompute_tangents',True)
        unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm,path,opt)
        sm=unreal.load_asset(path); assert sm,name
        sm.set_editor_property('static_materials',[unreal.StaticMaterial(material_interface=mats[k],material_slot_name=k) for k in keys])
        EAL.save_asset(path,False); unreal.log('MESH %s verts=%d tris=%d'%(name,len(s.v),sum(map(len,s.t.values()))))
M=dict(wood=WOOD,dark=DARKWOOD,straw=STRAW,rope=ROPE,leather=LEATHER,copper=COPPER,steel=STEEL,cloth=CLOTH,string=STRING,feather=FEATHER,rock=ROCK,bark=BARK,grass=GRASS,leaf=LEAF,petal=PETAL,ground=GROUND)
rng=random.Random(11)
def wrap(m,mat,a,b,r,turns,thick=0.45):
    d=norm(sub(b,a)); u=norm(cross((0,0,1) if abs(d[2])<0.9 else (1,0,0),d)); w=cross(d,u); n=turns*10
    m.tube(mat,[add(add(a,mul(sub(b,a),i/n)),add(mul(u,math.cos(i/10*2*math.pi)*r),mul(w,math.sin(i/10*2*math.pi)*r))) for i in range(n+1)],thick,5)

# Spear: +X is the point, origin sits in the rear hand.
m=Mesh()
m.tube('dark',[(x,0,0) for x in (-74,-73,-40,0,60,104,106)],[0.9,1.35,1.5,1.55,1.5,1.35,1.2],12)
m.tube('copper',[(-78,0,0),(-74,0,0),(-70,0,0)],[0.5,1.9,1.7],10)
m.tube('copper',[(98,0,0),(100,0,0),(109,0,0),(112,0,0)],[1.6,2.1,1.9,1.4],12)
wrap(m,'leather',(-16,0,0),(14,0,0),1.75,16); wrap(m,'leather',(40,0,0),(60,0,0),1.7,11)
# leaf blade with a raised spine
prof=[(109,1.3),(114,3.4),(121,4.7),(129,4.3),(138,2.9),(146,1.2),(150,0.05)]
for side in (1,-1):
    top=[m.vert((x,0,side*1.05*(1-(x-109)/43))) for x,_ in prof]
    for s2 in (1,-1):
        e=[m.vert((x,s2*w,0)) for x,w in prof]; t=[m.vert(m.v[q]) for q in top]
        for i in range(len(prof)-1):
            a=(t[i],t[i+1],e[i+1],e[i]); m.quad('steel',*(a if side*s2<0 else a[::-1]))
for i in range(7): # short wool tassel below the head
    a=i/7*2*math.pi; m.tube('cloth',[(103,math.cos(a)*1.7,math.sin(a)*1.7),(97,math.cos(a)*3,math.sin(a)*3),(89-2*(i%2),math.cos(a+.3)*3.2,math.sin(a+.3)*3.2)],[0.7,0.8,0.15],5)
m.save('SM_Spear',M)

# Bow: +X faces the target, limbs run along Z, grip at the origin.
m=Mesh()
def limb(z):
    t=abs(z)/70; return (-1.5+5*math.sin(t*math.pi*0.8)*1.1-21*t**3+6.5*max(0,t-0.88)*8*0.9,0,z)
zs=[i*70/18 for i in range(19)]
for sg in (1,-1):
    m.tube('dark',[limb(sg*z) for z in zs],[2.1-1.35*(z/70) for z in zs],10,flat=0.62,side=(0,1,0))
    m.tube('copper',[limb(sg*z) for z in (13,14,17,18)],[2.1,2.35,2.3,2.0],10,flat=0.72,side=(0,1,0))
    m.tube('copper',[limb(sg*z) for z in (64.5,66.5,69.5)],[1.0,1.25,0.7],8)
wrap(m,'leather',(-1.5,0,-9),(-1.2,0,9),2.15,13,0.55)
m.save('SM_Bow',M)
m=Mesh(); m.tube('string',[(0,0,0),(0.5,0,0),(1,0,0)],0.22,5); m.save('SM_BowString',M)

m=Mesh() # arrow, nock at the origin
m.tube('wood',[(0,0,0),(30,0,0),(64,0,0)],0.42,7); m.tube('steel',[(63,0,0),(65,0,0),(72,0,0)],[0.5,1.25,0.02],4)
for i in range(3):
    a=i*2*math.pi/3; d=(0,math.cos(a),math.sin(a)); q=[m.vert(add((x,0,0),mul(d,h))) for x,h in ((3,0.4),(1,2.2),(9,1.9),(13,0.4))]; m.quad('feather',*q)
m.save('SM_Arrow',M)

m=Mesh() # quiver, opening towards +Z, flat side towards -X
m.tube('leather',[(0,0,z) for z in (-24,-23,0,20,22)],[3.5,4.8,5.6,6.2,6.0],14,flat=0.8)
for z in (-17,15): m.tube('copper',[(0,0,z-1.2),(0,0,z),(0,0,z+1.2)],[5.6 if z<0 else 6.3,5.9 if z<0 else 6.7,5.6 if z<0 else 6.4],14,caps=False,flat=0.82)
for i in range(6):
    a=i*1.05; x,y=math.cos(a)*2.9,math.sin(a)*3.4; h=34+rng.random()*4
    m.tube('wood',[(x,y,10),(x*1.15,y*1.15,h)],0.42,6)
    for j in range(3):
        b=j*2.09+i; d=(math.cos(b),math.sin(b),0); q=[m.vert(add((x*1.12,y*1.12,zz),mul(d,r))) for zz,r in ((h-10,0.4),(h-8,2.0),(h-1,2.2),(h-3,0.4))]; m.quad('feather',*q)
m.save('SM_Quiver',M)

m=Mesh() # pauldron: three overlapping plates over the shoulder, +Z outward
for k,(r,z0,mat) in enumerate(((10.2,-4.5,'leather'),(9.6,-1.2,'leather'),(7.6,2.2,'copper'))):
    g=[]
    for j in range(7):
        th=j/6*1.05; g.append([m.vert((math.cos(a)*math.sin(th)*r*1.15,math.sin(a)*math.sin(th)*r,math.cos(th)*r-9+z0),(0,0),1-0.35*(j/6)) for i in range(21) for a in [i/20*2*math.pi]])
    for j in range(6):
        for i in range(20): m.quad(mat,g[j][i],g[j+1][i],g[j+1][i+1],g[j][i+1])
    m.tube(mat,[(math.cos(a)*math.sin(1.05)*r*1.15,math.sin(a)*math.sin(1.05)*r,math.cos(1.05)*r-9+z0) for i in range(25) for a in [i/24*2*math.pi]],0.55,6,caps=False)
m.save('SM_Pauldron',M)

m=Mesh() # satchel
m.box('leather',(3,0,-8),(3.6,9,7.5),bevel=0.35); m.box('leather',(4.6,0,-4.6),(3.0,9.5,4.8),bevel=0.3); m.box('copper',(7.7,0,-8.4),(0.6,1.5,1.7),bevel=0.4); m.save('SM_Satchel',M)

m=Mesh() # practice post: timber, straw body, rope, copper target boss, origin on the ground
m.tube('wood',[(0,0,z) for z in (-12,0,40,100,170,196,199)],[11,10.5,9.8,9.6,9.2,8.8,6.5],14,shades=[.5,.6,1,1,1,1,1])
m.tube('straw',[(0,0,z) for z in (72,76,92,112,132,146,150)],[13,19,22,23,21.5,18,12],22,shades=[.5,.75,1,1,1,.85,.6])
for z in (84,104,124,140):
    r={84:21.2,104:23.1,124:22.6,140:20}[z]; m.tube('rope',[(math.cos(a)*r,math.sin(a)*r,z+0.8*math.sin(3*a)) for i in range(37) for a in [i/36*2*math.pi]],1.15,7,caps=False)
m.tube('wood',[(0,-52,158),(0,-50,158),(0,0,160),(0,50,158),(0,52,158)],[4.2,5,5.6,5,4.2],10)
for y in (-44,44): wrap(m,'rope',(0,y-4,158),(0,y+4,158),5.5,5,0.8)
for a in (0.6,2.2): wrap(m,'rope',(0,-7*math.cos(a),150),(0,7*math.cos(a),168),10.5,3,0.9)
for x in (-1,1): # a boss on both faces so every approach has a mark
    for r,d,mat in ((13,22,'leather'),(9.5,23.4,'straw'),(5.2,24.8,'copper')):
        ring=[m.vert((x*(d+1.2),math.cos(a)*r,112+math.sin(a)*r)) for i in range(25) for a in [i/24*2*math.pi]]; back=[m.vert((x*(d-4),math.cos(a)*r*1.02,112+math.sin(a)*r*1.02)) for i in range(25) for a in [i/24*2*math.pi]]; c=m.vert((x*(d+2.0),0,112))
        for i in range(24):
            T=[(c,ring[i],ring[i+1]),(ring[i],back[i],back[i+1]),(ring[i],back[i+1],ring[i+1])]
            for t in T: m.tri(mat,*(t if x>0 else t[::-1]))
for i in range(9): # packed stones at the foot
    a=i/9*2*math.pi; m.box('rock',(math.cos(a)*19,math.sin(a)*19,2),(6+rng.random()*3,5+rng.random()*2,4+rng.random()*3),bevel=0.55)
m.save('SM_PracticePost',M)

def tuft(name,blades,h,spread,w,mat='grass'):
    m=Mesh(); N=[]
    for i in range(blades):
        a=rng.random()*6.283; r=math.sqrt(rng.random())*spread; bx,by=math.cos(a)*r,math.sin(a)*r
        d=a+rng.uniform(-.7,.7); H=h*rng.uniform(.6,1.1); bend=H*rng.uniform(.15,.55); sx,sy=-math.sin(d)*w,math.cos(d)*w; prev=None
        for k,(t,ww) in enumerate(((0,.8),(.4,1),(.75,.66),(1,0))):
            x,y,z=bx+math.cos(d)*bend*t*t,by+math.sin(d)*bend*t*t,H*t*(1-.12*t)
            n=norm((math.cos(d)*.35,math.sin(d)*.35,1)) # soft upward normals light the field as one surface
            if ww: cur=(m.vert((x-sx*ww,y-sy*ww,z),(0,t)),m.vert((x+sx*ww,y+sy*ww,z),(1,t))); N+=[n,n]
            else: cur=(m.vert((x,y,z),(.5,t)),); N+=[n]
            if prev:
                if len(cur)==2: m.quad(mat,prev[0],prev[1],cur[1],cur[0])
                else: m.tri(mat,prev[0],prev[1],cur[0])
            prev=cur
    m.save(name,M,keep_normals=N)
tuft('SM_GrassA',11,27,13,.75); tuft('SM_GrassB',9,38,12,.7); tuft('SM_GrassC',13,18,14,.9)
m=Mesh();N=[]
for i in range(3):
    a=i*2.1+.3; bx,by=math.cos(a)*7,math.sin(a)*7; H=34+6*i
    for dx,dy in ((.35,0),(0,.35)):
        q=[m.vert((bx-dx,by-dy,0),(0,0)),m.vert((bx+dx,by+dy,0),(0,0)),m.vert((bx+dx,by+dy,H),(0,.35)),m.vert((bx-dx,by-dy,H),(0,.35))]; N+=[(0,0,1)]*4; m.quad('petal',*q)
    for p in range(6):
        b=p*1.047; d=(math.cos(b),math.sin(b)); q=[m.vert((bx,by,H),(0,.75)),m.vert((bx+d[0]*2.4-d[1]*1.3,by+d[1]*2.4+d[0]*1.3,H+1.2),(0,1)),m.vert((bx+d[0]*4,by+d[1]*4,H+.9),(0,1)),m.vert((bx+d[0]*2.4+d[1]*1.3,by+d[1]*2.4-d[0]*1.3,H+1.2),(0,1))]; N+=[(0,0,1)]*4; m.quad('petal',*q)
m.save('SM_Bloom',M,keep_normals=N)

def tree(name,seed,H):
    g=random.Random(seed); m=Mesh(); N={}
    lean=(g.uniform(-30,30),g.uniform(-30,30)); tr=lambda t:(lean[0]*t*t,lean[1]*t*t,H*t); R=H*0.021
    m.tube('bark',[tr(t) for t in (0,.02,.08,.3,.6,.85,1)],[R*1.9,R*1.45,R*1.08,R*.85,R*.55,R*.25,R*.08],12)
    tips=[]
    for i in range(15):
        t=.36+.6*i/15; b=tr(t); a=i*2.4+g.random(); L=H*(.30*(1-.72*(t-.36)/.64))*g.uniform(.8,1.15); up=g.uniform(.3,.62); p=[add(b,(math.cos(a)*L*s,math.sin(a)*L*s,L*up*s-L*.16*s*s)) for s in (0,.35,.7,1)]
        m.tube('bark',p,[R*.36*(1.15-t),R*.25*(1.15-t),R*.15*(1.15-t),R*.05],6); tips+=[(p[1],L*.22),(p[2],L*.36),(p[3],L*.42)]
    tips.append((tr(1),H*.065)); mid=tr(.66); norms=[None]*len(m.v)
    for c,r in tips:
        for _ in range(int(60+r*1.0)):
            z=g.uniform(-1,1); a=g.random()*6.283; q=math.sqrt(1-z*z); k=r*g.uniform(.35,1.05)**.6; o=add(c,(math.cos(a)*q*k,math.sin(a)*q*k,z*k*.72))
            n=norm(add(mul(norm(sub(o,c)),.6),norm(sub(o,mid)))); u=norm(cross(n,(g.uniform(-1,1),g.uniform(-1,1),g.uniform(-1,1)))); w=cross(n,u); u=norm(add(u,mul(n,g.uniform(-.5,.5)))); s=g.uniform(7,12); hh=.35+.65*smooth(-1,1,z*.6+(o[2]-mid[2])/(H*.5))
            m.quad('leaf',*[m.vert(add(o,add(mul(u,x*s),mul(w,y*s*.55))),(0,hh)) for x,y in ((-1,0),(0,-1),(1,0),(0,1))]); norms+=[n]*4
    # bark normals straight out from the limb are good enough at this distance
    for i,n in enumerate(norms):
        if n is None: p=m.v[i]; t=min(1,max(0,p[2]/H)); norms[i]=norm(add(sub(p,tr(t)),(0,0,.01)))
    m.save(name,M,keep_normals=norms)
tree('SM_TreeA',3,820); tree('SM_TreeB',8,640)

m=Mesh(); g=random.Random(5); ph=[(norm((g.uniform(-1,1),g.uniform(-1,1),g.uniform(-.4,1))),g.uniform(.62,.95)) for _ in range(13)]; rows=[]
for j in range(15):
    row=[]
    for i in range(29):
        th=j/14*math.pi; a=i/28*2*math.pi; d=(math.sin(th)*math.cos(a),math.sin(th)*math.sin(a),math.cos(th)); r=1.0
        for n,o in ph:
            k=dot(d,n)
            if k>.05: r=min(r,o/k)
        r*=1+.03*math.sin(a*3+th*5); row.append(m.vert((d[0]*r*62,d[1]*r*48,d[2]*r*40+18),(0,0),.55+.45*smooth(-.5,.6,d[2])))
    rows.append(row)
for j in range(14):
    for i in range(28): m.quad('rock',rows[j][i],rows[j+1][i],rows[j+1][i+1],rows[j][i+1])
m.save('SM_Rock',M)

def height(x,y): # mirrors GroundHeight and Worn in CalyxWorld.cpp
    return smooth(2200,5600,math.hypot(x,y))*(430+150*math.sin(3*math.atan2(y,x)+1)+90*math.sin(x*.0017)*math.cos(y*.0013))
def worn(x,y):
    ring=1-smooth(110,260,math.hypot(x,y)); trail=(1-smooth(25,95,abs(y-90*math.sin(x*.0031)))) if -2400<x<0 else 0
    return max(ring,trail*.9)
m=Mesh(); n=150; co=[math.copysign(abs(i/(n/2)-1)**1.7,i/(n/2)-1)*9000 for i in range(n+1)]
gd=[[m.vert((x,y,height(x,y)),(0,0),worn(x,y)) for x in co] for y in co]
for j in range(n):
    for i in range(n): m.quad('ground',gd[j][i],gd[j][i+1],gd[j+1][i+1],gd[j+1][i])
m.save('SM_Ground',M)

# ------------------------------------------------------------------ map
les=unreal.get_editor_subsystem(unreal.LevelEditorSubsystem); act=unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
MAP=ROOT+'/Clearing'
if EAL.does_asset_exist(MAP): les.load_level(MAP); [act.destroy_actor(a) for a in act.get_all_level_actors() if 'Calyx' in a.get_class().get_name() or isinstance(a,unreal.PlayerStart)]
else: les.new_level(MAP)
act.spawn_actor_from_class(unreal.load_class(None,'/Script/Calyx.CalyxClearing'),V(0,0,0))
act.spawn_actor_from_class(unreal.load_class(None,'/Script/Calyx.CalyxPost'),V(0,0,100))
act.spawn_actor_from_class(unreal.PlayerStart,V(-900,-150,100))
les.save_current_level(); unreal.log('BAKE COMPLETE')
