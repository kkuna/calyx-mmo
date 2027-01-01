import unreal
sk=unreal.load_asset('/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple')
m=unreal.SkeletalMeshEditorSubsystem() if False else None
c=unreal.SkeletalMeshComponent(); c.set_skeletal_mesh_asset(sk)
n=[str(c.get_bone_name(i)) for i in range(c.get_num_bones())]
unreal.log('BONES %d %s'%(len(n),[b for b in n if 'weapon' in b or 'ik_' in b or 'hand' in b or 'ball' in b]))
