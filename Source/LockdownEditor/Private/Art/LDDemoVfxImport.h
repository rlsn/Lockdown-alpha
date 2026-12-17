#pragma once
#include "CoreMinimal.h"

// The hit-effect masks of SourceData\VFX\vfx_textures.json (rendered for this project by
// SourceData\VFX\Blender\hit_textures.py), each one effect texture at LDHitVfx::TexturePackage(id), and the four
// importer-built materials LDHitVfx::LayerMaterial, ShellMaterial, GhostMaterial and OutlineMaterial. Their graphs are code: an import rebuilds
// a material whose graph differs from the importer's, so edits made to the material assets are replaced; tint,
// brightness and fade are runtime parameters.
// The combat slice (LDSliceVfx) comes from SourceData\VFX\vfx_slice_assets.json: its textures and flipbooks
// (LDSliceVfx::TexturePackage), the FBX slash meshes (LDSliceVfx::MeshPackage, checked against the runtime orientation),
// and the importer-built unit quad and slice material, all under LDSliceVfx::Folder.
namespace LDDemoVfxImport
{
    // Imports every listed mask whose texture differs from its source, rebuilds any material whose graph differs and saves it.
    bool Import(FString& Error);
    // Checks the manifest, hashes, the generator script and unlisted files, that every texture exists with effect
    // settings and was imported from the current source bytes, and that all four materials hold the importer's graph.
    // Every material, instance and generated Niagara system in the importer's and generator's folders must hold only
    // existing textures the manifests list (a lost texture leaves a material drawing the engine's opaque default surface)
    // and blend translucent or additive.
    bool Validate(FString& Error);
}
