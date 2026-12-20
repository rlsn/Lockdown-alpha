#pragma once
#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "LDDustDebrisCommandlet.generated.h"

// -run=LDDustDebris tones down the black ground grit of the project's dust ring (NS_场景_尘环, LDSliceVfx::EditablePackPath
// DustRing, played on landings, dashes, hits and slams). Playtest 2026-12-20: its stones read too black, too big and too many.
// Every enabled emitter that draws meshes (the thrown stones; the smoke puffs are sprites and stay as they are) gets one
// SetParameters module at the end of its spawn script: each stone's mesh scale times StoneScale, its particle colour pulled
// StoneLighten of the way to a dusty concrete grey, and (unless -NoThin) StoneDrop of its stones killed at birth. A material
// that ignores the particle colour keeps its colour (the dump says which material each mesh renderer draws).
// Idempotent: a system that already holds User.LDDebrisTuned is left as it is. -Dump only logs the emitters (LD_DUST_DEBRIS_DUMP).
UCLASS()
class ULDDustDebrisCommandlet : public UCommandlet
{
    GENERATED_BODY()
public:
    ULDDustDebrisCommandlet();
    virtual int32 Main(const FString& Params) override;
};
