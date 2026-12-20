#pragma once
#include "CoreMinimal.h"

// The importer-built post-process materials of the view. Their graphs are code: an import rebuilds and saves them. Today one:
// LDCameraMotion::SweepMaterial, the downed grey that a confirmed respawn sweeps away from the own body (复活回场).
namespace LDDemoPostProcessImport
{
    // Builds every post-process material and saves it.
    bool Import(FString& Error);
}
