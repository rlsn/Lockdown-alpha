import json, pathlib, unreal as u
from collections import Counter
root=pathlib.Path("D:/MonkeyAI/tmp/freeze80")
paths=[p+'.'+p.split('/')[-1] for p in ['/Game/GrenadeEMP_vfx/Niagara/EMP_Vortex/NS_EMP_Cast_Vortex','/Game/_IceTsunamiVFX/NS/NS_AOE_IcicleBoom','/Game/_IceTsunamiVFX/NS/NS_SleepInFreeze']]
systems=[u.load_asset(p) for p in paths]
def prop(obj, key, default=None):
    try: return obj.get_editor_property(key)
    except Exception: return default
rows=[]
for r in u.ObjectIterator(u.NiagaraRendererProperties):
    p=r.get_path_name()
    system=next((s for s in paths if p.startswith(s+':')),None)
    if not system: continue
    row={'sys':system,'path':p,'cls':r.get_class().get_name(),'enabled':prop(r,'is_enabled',True),'slots':[]}
    for key in ('material','decal_material','component_type','component_template','material_user_param_binding','override_materials','meshes','enable_mesh_override_materials'):
        val=prop(r,key)
        if val is not None: row[key]=str(val)
    for key in ('material','decal_material'):
        m=prop(r,key)
        if isinstance(m,u.MaterialInterface): row['slots'].append([key,m.get_path_name()])
    for i, entry in enumerate(prop(r,'override_materials',[])):
        m=prop(entry,'explicit_mat')
        if m: row['slots'].append(['override.'+str(i),m.get_path_name()])
    for i, entry in enumerate(prop(r,'meshes',[])):
        mesh=prop(entry,'mesh')
        if mesh:
            for j,slot in enumerate(mesh.get_editor_property('static_materials')):
                m=prop(slot,'material_interface')
                if m: row['slots'].append([f'mesh.{i}.{j}',m.get_path_name()])
    rows.append(row)
(root/'inventory.json').write_text(json.dumps(rows,ensure_ascii=False,indent=1),encoding='utf-8')
print(len(rows),Counter(r['cls'] for r in rows))
import unreal as u, pathlib,json, collections
store=pathlib.Path("D:/MonkeyAI/tmp/freeze80")
editor=u.EditorAssetLibrary
dst="/Game/Lockdown/Art/VFX/Niagara/ReactionScale80"
data=json.loads((store/"inventory.json").read_text(encoding="utf8"))
names=sorted(set(x["sys"] for x in data))
for src in names:
    target=dst+'/'+src.split('.')[-1]
    obj=editor.load_asset(target) if editor.does_asset_exist(target) else editor.duplicate_asset(src,target)
    assert obj
    assert editor.save_loaded_asset(obj,False)
print(names)
import unreal as u,json,pathlib
d=pathlib.Path('D:/MonkeyAI/tmp/freeze80')
src=json.loads((d/'inventory.json').read_text(encoding='utf8'))
a=u.EditorAssetLibrary
folder='/Game/Lockdown/Art/VFX/Niagara/ReactionScale80/'
used={}
issues=[]
for row in src:
    if not row['enabled'] or row['cls'] not in ['NiagaraMeshRendererProperties','NiagaraSpriteRendererProperties','NiagaraRibbonRendererProperties']: continue
    name=row['sys'].split('.')[-1]
    obj=a.load_asset(folder+name)
    r=u.find_object(None,obj.get_path_name()+':'+row['path'].split(':',1)[1])
    if not r: issues.append(('unfound',row['path'])); continue
    if row['cls']=='NiagaraMeshRendererProperties':
        meshes=r.get_editor_property('Meshes')
        override=r.get_editor_property('bOverrideMaterials')
        overrides=r.get_editor_property('OverrideMaterials') if override else []
        mats={}
        for i,m in enumerate(meshes):
            mesh=m.get_editor_property('Mesh')
            if mesh:
                for j,slot in enumerate(mesh.get_editor_property('StaticMaterials')):
                    mat=overrides[j].get_editor_property('ExplicitMat') if j<len(overrides) else None
                    mat=mat or slot.get_editor_property('MaterialInterface')
                    if j in mats and mat!=mats[j]: issues.append(('multiple meshes with different bindings',r.get_path_name()))
                    mats[j]=mat
        if not mats: issues.append(('no mesh',r.get_path_name()))
        used[r.get_path_name()]=[m.get_path_name() if m else None for m in mats.values()]
    else:
        m=r.get_editor_property('Material')
        if not m:
            issues.append(('no material',r.get_path_name()))
            continue
        used[r.get_path_name()]=[m.get_path_name()]
bases={}
for mp in set(i for v in used.values() for i in v if i):
    m=a.load_asset(mp)
    while isinstance(m,u.MaterialInstance): m=m.get_editor_property('Parent')
    bases[m.get_path_name()]=[m.get_editor_property('bUseMaterialAttributes'),str(m.get_editor_property('MaterialDomain'))]
(d/'binding.json').write_text(json.dumps(used,indent=1),encoding='utf8')
print('renderers',len(used),'bases',len(bases),'attributes',[(b,v) for b,v in bases.items() if v[0]],'issues',issues)
import json, pathlib, unreal as u, hashlib
a=u.EditorAssetLibrary
e=u.MaterialEditingLibrary
folder='/Game/Lockdown/Art/VFX/Niagara/ReactionScale/Materials/'
data=json.loads(pathlib.Path('D:/MonkeyAI/tmp/freeze80/binding.json').read_text(encoding='utf8'))
assets={}
def variant(path):
    if path in assets: return assets[path]
    source=a.load_asset(path)
    assert source
    sourcepackage=path.split('.')[0]
    assetname=source.get_name()
    # Namespaced by original library plus stable suffix for repeated names within that library.
    lib=sourcepackage.split('/')[2] if sourcepackage.startswith('/Game/') else sourcepackage.split('/')[1]
    target=folder+lib+'/'+assetname+'_'+hashlib.sha1(sourcepackage.encode()).hexdigest()[:6]
    if not a.does_asset_exist(target): target=target.replace('/ReactionScale/','/ReactionScale80/')
    if a.does_asset_exist(target):
        assets[path]=a.load_asset(target)
        return assets[path]
    copied=a.duplicate_asset(path,target)
    assert copied
    if isinstance(source,u.MaterialInstanceConstant):
        parent=variant(source.get_editor_property('Parent').get_path_name())
        if copied.get_editor_property('Parent')!=parent:
            e.set_material_instance_parent(copied,parent)
    elif isinstance(source,u.Material):
        output=u.MaterialProperty.MP_WORLD_POSITION_OFFSET
        old=e.get_material_property_input_node(copied,output)
        if not old or old.get_editor_property('desc')!='Reaction geometry contraction':
            old_output=e.get_material_property_input_node_output_name(copied,output) if old else ''
            def node(cls,x,y):
                return e.create_material_expression(copied,cls,x,y)
            def link(src,srcout,dst,input):
                assert e.connect_material_expressions(src,srcout,dst,input),(src,dst,input)
            pivot=node(u.MaterialExpressionVectorParameter,-920,1170)
            pivot.set_editor_property('ParameterName','LDReactionPivotAndContraction')
            pivot.set_editor_property('DefaultValue',u.LinearColor(0,0,0,0))
            pivot.set_editor_property('bUseCustomPrimitiveData',True)
            pivot.set_editor_property('PrimitiveDataIndex',28)
            position=node(u.MaterialExpressionWorldPosition,-920,940)
            position.set_editor_property('WorldPositionShaderOffset',u.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
            diff=node(u.MaterialExpressionSubtract,-650,940)
            link(pivot,'',diff,'A')
            link(position,'',diff,'B')
            if old:
                anim=node(u.MaterialExpressionSubtract,-450,1000)
                link(diff,'',anim,'A')
                link(old,old_output,anim,'B')
                diff=anim
            mul=node(u.MaterialExpressionMultiply,-220,1130)
            link(diff,'',mul,'A')
            link(pivot,'A',mul,'B')
            result=mul
            if old:
                result=node(u.MaterialExpressionAdd,10,1040)
                link(old,old_output,result,'A')
                link(mul,'',result,'B')
            result.set_editor_property('desc','Reaction geometry contraction')
            assert e.connect_material_property(result,'',output)
            if copied.get_editor_property('MaxWorldPositionOffsetDisplacement')>0:
                copied.set_editor_property('MaxWorldPositionOffsetDisplacement',0)
            e.recompile_material(copied)
    else:
        raise ValueError(source)
    assert a.save_loaded_asset(copied,False),copied
    assets[path]=copied
    return copied
for path in sorted(set(path for v in data.values() for path in v)):
    variant(path)
systems={}
sample=next((r for r in u.ObjectIterator(u.NiagaraMeshRendererProperties) if r.get_editor_property('OverrideMaterials')),None)
for path, orig in data.items():
    system=path.split(':')[0]
    if system not in systems: systems[system]=a.load_asset(system)
    r=u.find_object(None,path)
    assert r,path
    r.modify()
    if r.get_class().get_name()=='NiagaraMeshRendererProperties':
        entries=list(r.get_editor_property('OverrideMaterials'))
        while len(entries)<len(orig): entries.append(sample.get_editor_property('OverrideMaterials')[0].copy())
        for j,p in enumerate(orig):
            if isinstance(entries[j],dict): entries[j]['ExplicitMat']=assets[p]
            else: entries[j].set_editor_property('ExplicitMat',assets[p])
        r.set_editor_property('bOverrideMaterials',True)
        r.set_editor_property('OverrideMaterials',entries)
        assert [x.get_editor_property('ExplicitMat') for x in r.get_editor_property('OverrideMaterials')][:len(orig)]==[assets[p] for p in orig]
    else:
        r.set_editor_property('Material',assets[orig[0]])
        assert r.get_editor_property('Material')==assets[orig[0]]
for s in systems.values():
    s.modify()
    assert a.save_loaded_asset(s,False)
print('Prepared',len(assets),'isolated materials across',len(data),'renderers;',len(systems),'systems')



