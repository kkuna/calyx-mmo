import unreal, math
M='/Game/Characters/Mannequins/'
sk=unreal.load_asset(M+'Meshes/SKM_Manny_Simple')
A=unreal.AnimationLibrary
def look(path):
    s=unreal.load_asset(path)
    if not s: unreal.log('MISSING '+path); return
    L=s.get_play_length(); n=32
    opt=unreal.AnimPoseEvaluationOptions()
    opt.set_editor_property('optional_skeletal_mesh', sk)
    opt.set_editor_property('extract_root_motion', False)
    rows=[]
    for i in range(n+1):
        p=unreal.AnimPoseExtensions.get_anim_pose_at_time(s, min(L*i/n,L-1e-4), opt)
        g=lambda b: unreal.AnimPoseExtensions.get_bone_pose(p,b,unreal.AnimPoseSpaces.WORLD).translation
        rows.append([g(b) for b in ('root','ball_l','ball_r','pelvis','hand_r','hand_l')])
    r0,r1=rows[0][0],rows[-1][0]; d=r1-r0
    dist=math.hypot(d.x,d.y); ang=math.degrees(math.atan2(d.y,d.x))
    u=(d.x/dist,d.y/dist) if dist>1 else (0,1)
    f=[((r[1].x-r[0].x)*u[0]+(r[1].y-r[0].y)*u[1]) for r in rows[:-1]]
    g=[((r[2].x-r[0].x)*u[0]+(r[2].y-r[0].y)*u[1]) for r in rows[:-1]]
    lz=[round(r[1].z,1) for r in rows[::2]]
    unreal.log('ANIM %s len=%.3f root=%s dist=%.1f ang=%.0f speed=%.0f Lfwd@%.3f Rfwd@%.3f Lz=%s pelvisz=%.1f hr=(%.0f,%.0f,%.0f) hl=(%.0f,%.0f,%.0f)'%(path.split('/')[-1],L,s.get_editor_property('enable_root_motion'),dist,ang,dist/L,f.index(max(f))/n,g.index(max(g))/n,lz,rows[0][3].z,rows[0][4].x,rows[0][4].y,rows[0][4].z,rows[0][5].x,rows[0][5].y,rows[0][5].z))
for st in ('Unarmed','Rifle'):
    for d in ('Fwd','Fwd_Left','Fwd_Right','Left','Right','Bwd','Bwd_Left','Bwd_Right'):
        look(M+'Anims/%s/Jog/MF_%s_Jog_%s'%(st,st,d))
    look(M+'Anims/%s/Walk/MF_%s_Walk_Fwd'%(st,st))
look(M+'Anims/Unarmed/MM_Idle'); look(M+'Anims/Rifle/MF_Rifle_Idle_ADS')
p=unreal.AnimPoseExtensions.get_anim_pose_at_time(unreal.load_asset(M+'Anims/Rifle/MF_Rifle_Idle_ADS'),0,unreal.AnimPoseEvaluationOptions())
for b in unreal.AnimPoseExtensions.get_bone_names(p):
    t=unreal.AnimPoseExtensions.get_bone_pose(p,b,unreal.AnimPoseSpaces.WORLD)
    r=t.rotation; v=t.translation
    ax=[unreal.MathLibrary.quat_rotate_vector(r,unreal.Vector(*a)) for a in ((1,0,0),(0,1,0),(0,0,1))]
    if not any(k in str(b) for k in ('thumb','index','ring','pinky','twist','_02','_03')) or 'spine' in str(b) or 'neck' in str(b):
        unreal.log('BONE %s pos=(%.0f,%.0f,%.0f) X=(%.1f,%.1f,%.1f) Y=(%.1f,%.1f,%.1f)'%(b,v.x,v.y,v.z,ax[0].x,ax[0].y,ax[0].z,ax[1].x,ax[1].y,ax[1].z))
