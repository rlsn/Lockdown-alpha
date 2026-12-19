"""Retarget the chosen Epic Paragon clips onto the hooper (docs/systems/AUDIO_AND_FEEL.md, animation; local-only).

Run through Scripts/ImportParagonAnimations.ps1, which stages each pack's skeleton, mesh and chosen clips at the mount the
pack was authored for (/Game/Paragon<Hero>, its internal references) and removes them afterwards.

Paragon (Fab Standard License: no public redistribution of the sources or anything derived from them) is local-only: the
retargeted clips are written to /Game/ThirdParty/Fab/_Adapted/Paragon/PG_<Hero>_<Clip> (Content/ThirdParty/Fab links to
$LD_THIRDPARTY_ROOT/Fab, never committed). The game loads them by soft path and keeps its Quaternius motion without them.
Each clip's peak right-hand speed is logged (LD_PARAGON_CLIP) so its release time can be set in LDActionMotion.
"""
import unreal

DEST = '/Game/ThirdParty/Fab/_Adapted/Paragon'
RIGS = DEST + '/Rigs'
TARGET_MESH = '/Game/Lockdown/Art/Characters/hooper/SK_Hooper'
TARGET_RIG = '/Game/Lockdown/Art/Characters/hooper/Quaternius/Rigs/IKR_Hooper'
HOOPER_IDLE = '/Game/Lockdown/Art/Characters/hooper/Hooper_Idle'
# Hero: (pack mount, the clip it stands upright in at frame 0, the clips kept).
HEROES = {
    'Gideon': ('/Game/ParagonGideon/Characters/Heroes/Gideon', 'Idle', ['Cosmic_Rift_Targeting']),
    'Dekker': ('/Game/ParagonDekker/Characters/Heroes/Dekker', 'Idle', ['Ability_Q_V2_Targeting_Loop', 'Ability_Q_V2']),
    'Crunch': ('/Game/ParagonCrunch/Characters/Heroes/Crunch', 'Idle_Combat', ['Cast', 'Ability_GutPunch']),
}

tools = unreal.AssetToolsHelpers.get_asset_tools()
lib = unreal.EditorAssetLibrary


def fail(why):
    unreal.log_error('LD_PARAGON_FAIL ' + why)
    raise RuntimeError(why)


def load(path):
    asset = lib.load_asset(path) if lib.does_asset_exist(path) else None
    if not asset:
        fail('missing ' + path + ' (was the pack staged?)')
    return asset


def ik_rig(name, mesh):
    rig = tools.create_asset(name, RIGS, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    controller = unreal.IKRigController.get_controller(rig)
    if not controller.set_skeletal_mesh(mesh) or not controller.apply_auto_generated_retarget_definition():
        fail('IK rig %s could not take its mesh or its auto-generated retarget chains' % name)
    return rig


def retargeter(name, source_rig, target_rig, source_mesh, target_mesh):
    rtg = tools.create_asset(name, RIGS, unreal.IKRetargeter, unreal.IKRetargetFactory())
    controller = unreal.IKRetargeterController.get_controller(rtg)
    controller.add_default_ops()
    controller.set_ik_rig(unreal.RetargetSourceOrTarget.SOURCE, source_rig)
    controller.set_ik_rig(unreal.RetargetSourceOrTarget.TARGET, target_rig)
    controller.set_preview_mesh(unreal.RetargetSourceOrTarget.SOURCE, source_mesh)
    controller.set_preview_mesh(unreal.RetargetSourceOrTarget.TARGET, target_mesh)
    controller.assign_ik_rig_to_all_ops(unreal.RetargetSourceOrTarget.SOURCE, source_rig)
    controller.assign_ik_rig_to_all_ops(unreal.RetargetSourceOrTarget.TARGET, target_rig)
    controller.auto_map_chains(unreal.AutoMapChainType.FUZZY, True)
    controller.auto_align_all_bones(unreal.RetargetSourceOrTarget.TARGET)
    return rtg


def fit_to_hooper(anim, root, pelvis_scale):
    """As Scripts/ImportSkillAnimations.py: the hooper's own scaled root is written back and the pelvis translation is
    scaled into the hooper's units."""
    controller = anim.controller
    frames = unreal.AnimationLibrary.get_num_frames(anim) + 1
    positions, rotations, scales = [], [], []
    for frame in range(frames):
        pose = unreal.AnimationLibrary.get_bone_pose_for_frame(anim, 'pelvis', frame, False)
        positions.append(pose.translation * pelvis_scale)
        rotations.append(pose.rotation)
        scales.append(pose.scale3d)
    controller.set_bone_track_keys('pelvis', positions, rotations, scales, False)
    controller.set_bone_track_keys('root', [root.translation] * frames, [root.rotation] * frames, [root.scale3d] * frames, False)


def hand_peak(anim):
    """The normalised time of the right hand's fastest frame against the chest (component space), the strike or throw's
    release. The first and last tenth are skipped: a clip's blend in and settle out are not its strike."""
    frames = unreal.AnimationLibrary.get_num_frames(anim)
    if frames < 4:
        return 0.
    best, at, last = -1., 0, None
    options = unreal.AnimPoseEvaluationOptions()
    for frame in range(frames + 1):
        pose = unreal.AnimPoseExtensions.get_anim_pose_at_frame(anim, frame, options)
        hand = unreal.AnimPoseExtensions.get_bone_pose(pose, 'hand_r', unreal.AnimPoseSpaces.WORLD).translation
        chest = unreal.AnimPoseExtensions.get_bone_pose(pose, 'spine_03', unreal.AnimPoseSpaces.WORLD).translation
        here = hand - chest
        if last is not None and frames * .1 <= frame <= frames * .9:
            speed = (here - last).length()
            if speed > best:
                best, at = speed, frame
        last = here
    return at / float(frames)


def main():
    target_mesh = load(TARGET_MESH)
    target_rig = load(TARGET_RIG)
    idle = load(HOOPER_IDLE)
    root = unreal.AnimationLibrary.get_bone_pose_for_frame(idle, 'root', 0, False)
    hooper_pelvis = unreal.AnimationLibrary.get_bone_pose_for_frame(idle, 'pelvis', 0, False).translation.z
    written = []
    for hero, (mount, standing, clips) in HEROES.items():
        mesh = load('%s/Meshes/%s' % (mount, hero))
        source_rig = ik_rig('IKR_Paragon_' + hero, mesh)
        rtg = retargeter('RTG_Paragon_%s_To_Hooper' % hero, source_rig, target_rig, mesh, target_mesh)
        for clip in [standing] + clips:
            anim = load('%s/Animations/%s' % (mount, clip))
            if anim.get_editor_property('additive_anim_type') != unreal.AdditiveAnimationType.AAT_NONE:
                fail('%s %s is additive' % (hero, clip))
            inputs = unreal.IKRetargetBatchOperationInputs()
            inputs.assets_to_retarget = [lib.find_asset_data('%s/Animations/%s' % (mount, clip))]
            inputs.source_mesh = mesh
            inputs.target_mesh = target_mesh
            inputs.ik_retarget_asset = rtg
            inputs.target_path = RIGS
            inputs.include_referenced_assets = False
            inputs.overwrite_existing_files = True
            out = unreal.IKRetargetBatchOperation.run_batch_retarget(inputs)
            if not out:
                fail('%s %s did not retarget' % (hero, clip))
            final = '%s/PG_%s_%s' % (DEST, hero, clip)
            if lib.does_asset_exist(final):
                lib.delete_asset(final)
            lib.rename_asset(str(out[0].package_name), final)
            written.append((hero, clip, final))
        stand = load('%s/PG_%s_%s' % (DEST, hero, standing))
        source_pelvis = unreal.AnimationLibrary.get_bone_pose_for_frame(stand, 'pelvis', 0, False).translation.z
        if not (hooper_pelvis > 0 and source_pelvis > 0):
            fail('%s: no rest pelvis height to scale by (hooper %.3f, source %.3f)' % (hero, hooper_pelvis, source_pelvis))
        for h, clip, final in written:
            if h != hero:
                continue
            anim = load(final)
            # The pack's curves drive Paragon's own materials and face; the hooper has none of them, and loading a clip
            # that carries them mid-match in an editor -game run crashes (curve metadata added to the skeleton).
            unreal.AnimationLibrary.remove_all_curve_data(anim)
            fit_to_hooper(anim, root, hooper_pelvis / source_pelvis)
            unreal.log_warning('LD_PARAGON_CLIP %s length=%.3f release=%.3f' % (
                final, unreal.AnimationLibrary.get_sequence_length(anim), hand_peak(anim)))
        # The standing clip only measured the pack's rest pelvis.
        lib.delete_asset('%s/PG_%s_%s' % (DEST, hero, standing))
    lib.delete_directory(RIGS)
    lib.save_directory(DEST, only_if_is_dirty=False, recursive=True)
    kept = [final for _, clip, final in written if clip not in [HEROES[h][1] for h in HEROES]]
    unreal.log_warning('LD_PARAGON_OK %d retargeted: %s' % (len(kept), ' '.join(kept)))


main()
