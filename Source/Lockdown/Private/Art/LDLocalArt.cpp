#include "Art/LDLocalArt.h"
#include "Core/LDLog.h"
#include "Engine/StaticMesh.h"
#include "Misc/PackageName.h"
#include "UObject/SoftObjectPtr.h"

UStaticMesh* LDLocalArt::LoadMesh(const TCHAR* ObjectPath, const TCHAR* Use)
{
    check(IsInGameThread());
    static TMap<FString, TWeakObjectPtr<UStaticMesh>> Loaded;
    static TSet<FString> Missing;
    const FString Key(ObjectPath);
    if (const TWeakObjectPtr<UStaticMesh>* Found = Loaded.Find(Key); Found && Found->IsValid()) { return Found->Get(); }
    if (Missing.Contains(Key)) { return nullptr; }
    const FSoftObjectPath Path(Key);
    const TSoftObjectPtr<UStaticMesh> Soft(Path);
    // Checking the package first keeps a missing local store from raising load errors.
    UStaticMesh* Mesh = FPackageName::DoesPackageExist(Path.GetLongPackageName()) ? Soft.LoadSynchronous() : nullptr;
    if (!Mesh)
    {
        Missing.Add(Key);
        UE_LOG(LogLDContent, Display, TEXT("LD_LOCAL_ART_MISSING %s is not installed (local store); %s keeps its tracked look."), ObjectPath, Use);
        return nullptr;
    }
    Loaded.Add(Key, Mesh);
    return Mesh;
}
