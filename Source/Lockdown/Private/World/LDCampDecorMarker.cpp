#include "World/LDCampDecorMarker.h"
#include "World/LDCaptureMarker.h"
#include "World/LDFieldPacing.h"
#include "World/LDObjectiveProps.h"
#include "Art/LDArtCatalog.h"
#include "Framework/LDCaptureTypes.h"
#include "Region/LDMapRegistry.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

bool LDCampDecor::HasProp(ELDCampAffix Affix)
{
    return Affix == ELDCampAffix::Fridge || Affix == ELDCampAffix::Bonus;
}

void LDCampDecor::FAffixMemory::Observe(uint32 InGeneration, uint8 InSegment, TConstArrayView<TPair<FName, FVector>> CampCentres,
    TConstArrayView<TPair<FVector, ELDCampAffix>> Seen, const FVector& OwnAtCm)
{
    if (InGeneration != Generation || InSegment != Segment)
    {
        Generation = InGeneration;
        Segment = InSegment;
        Camps.Reset();
    }
    if (!Generation) { return; }
    TSet<FName> SeenCamps;
    for (const TPair<FVector, ELDCampAffix>& Member : Seen)
    {
        if (!HasProp(Member.Value)) { continue; }
        const TPair<FName, FVector>* Nearest = nullptr;
        double Best = AffixMatchCm * AffixMatchCm;
        for (const TPair<FName, FVector>& Camp : CampCentres)
        {
            const double Dist = FVector::DistSquared2D(Camp.Value, Member.Key);
            if (Dist <= Best) { Best = Dist; Nearest = &Camp; }
        }
        if (!Nearest) { continue; }
        SeenCamps.Add(Nearest->Key);
        FAffixCamp* Known = Camps.FindByPredicate([Nearest](const FAffixCamp& Each) { return Each.CampId == Nearest->Key; });
        if (!Known)
        {
            Known = &Camps.AddDefaulted_GetRef();
            Known->CampId = Nearest->Key;
            Known->CentreCm = Nearest->Value;
        }
        Known->Affix = Member.Value;
        Known->bCleared = false;
    }
    for (FAffixCamp& Camp : Camps)
    {
        if (!SeenCamps.Contains(Camp.CampId) && FVector::DistSquared2D(OwnAtCm, Camp.CentreCm) <= ClearSightCm * ClearSightCm) { Camp.bCleared = true; }
    }
}

void LDCampDecor::Collect(TConstArrayView<FAffixCamp> AffixCamps, TConstArrayView<FLDFieldMarkerView> Markers,
    const FLDCommissionView* Commission, const FLinearColor& MarkerInk, const FLinearColor& CommissionInk, TArray<FLDCampDecorPiece>& Out)
{
    Out.Reset();
    for (const FAffixCamp& Camp : AffixCamps)
    {
        if (!HasProp(Camp.Affix)) { continue; }
        FLDCampDecorPiece& Piece = Out.AddDefaulted_GetRef();
        Piece.Key = FName(*FString::Printf(TEXT("affix:%s"), *Camp.CampId.ToString()));
        Piece.Kind = Camp.Affix == ELDCampAffix::Fridge ? ELDCampDecorKind::ColdLocker : ELDCampDecorKind::EscortCase;
        Piece.AtCm = Camp.CentreCm + FVector(SideOffsetCm, 0., 0.);
        Piece.bDim = Camp.bCleared;
    }
    for (const FLDFieldMarkerView& Marker : Markers)
    {
        if (Marker.Phase != ELDFieldMarkerPhase::Revealed && Marker.Phase != ELDFieldMarkerPhase::Claimed) { continue; }
        FLDCampDecorPiece& Piece = Out.AddDefaulted_GetRef();
        Piece.Key = FName(*FString::Printf(TEXT("marker:%s"), *Marker.CampId.ToString()));
        Piece.AtCm = Marker.PositionCm + FVector(0., -SideOffsetCm, 0.);
        Piece.Tint = MarkerInk;
        Piece.bDim = Marker.Phase == ELDFieldMarkerPhase::Claimed;
    }
    if (Commission && Commission->IsOpen())
    {
        for (const FLDCommissionCampView& Camp : Commission->Camps)
        {
            if (Camp.bVoid) { continue; }
            FLDCampDecorPiece& Piece = Out.AddDefaulted_GetRef();
            Piece.Key = FName(*FString::Printf(TEXT("commission:%s"), *Camp.CampId.ToString()));
            Piece.AtCm = Camp.PositionCm + FVector(0., SideOffsetCm, 0.);
            Piece.Tint = CommissionInk;
            Piece.bDim = Camp.bDone;
        }
    }
}

ALDCampDecorMarker::ALDCampDecorMarker()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = false;
    SetCanBeDamaged(false);
    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    RootComponent = Root;
}

void ALDCampDecorMarker::Sync(TConstArrayView<FLDCampDecorPiece> Pieces)
{
    if (!Root) { return; }
    TSet<FName> Wanted;
    for (const FLDCampDecorPiece& Piece : Pieces) { Wanted.Add(Piece.Key); }
    for (auto It = Shown.CreateIterator(); It; ++It)
    {
        if (Wanted.Contains(It.Key())) { continue; }
        if (UStaticMeshComponent* Body = It.Value().Body.Get())
        {
            Bodies.Remove(Body);
            Body->DestroyComponent();
        }
        It.RemoveCurrent();
    }
    for (const FLDCampDecorPiece& Piece : Pieces)
    {
        FShown* Existing = Shown.Find(Piece.Key);
        if (Existing && Existing->Body && Existing->Kind == Piece.Kind)
        {
            Paint(*Existing, Piece);
            continue;
        }
        const TCHAR* Id = Piece.Kind == ELDCampDecorKind::ColdLocker ? LDObjectiveProps::ColdLocker
            : Piece.Kind == ELDCampDecorKind::EscortCase ? LDObjectiveProps::EscortCase : LDObjectiveProps::MiniflagBanner;
        UStaticMesh* Mesh = LDObjectiveProps::FindMesh(*this, Id, TEXT("the camp's prop (its plate only)"));
        if (!Mesh) { continue; }
        FShown& Entry = Existing ? *Existing : Shown.Add(Piece.Key);
        if (!Entry.Body)
        {
            Entry.Body = LDObjectiveProps::NewFixture(*this, *Root);
            Bodies.Add(Entry.Body);
        }
        if (!LDObjectiveProps::Dress(*Entry.Body, Mesh)) { continue; }
        Entry.Kind = Piece.Kind;
        Entry.AtCm = FVector(TNumericLimits<double>::Max());
        Entry.Tint = FLinearColor(-1.f, -1.f, -1.f, -1.f);
        Entry.bDim = !Piece.bDim;
        Paint(Entry, Piece);
    }
}

void ALDCampDecorMarker::Paint(FShown& Entry, const FLDCampDecorPiece& Piece)
{
    UStaticMeshComponent* Body = Entry.Body.Get();
    if (!Body || !Body->GetStaticMesh()) { return; }
    if (!Entry.AtCm.Equals(Piece.AtCm, 1.))
    {
        Entry.AtCm = Piece.AtCm;
        FVector At = Piece.AtCm;
        const UWorld* World = GetWorld();
        const ULDMapRegistry* Registry = World ? World->GetSubsystem<ULDMapRegistry>() : nullptr;
        FVector Surface;
        if (Registry && Registry->ResolveWalkableGround(FVector2D(At), Surface)) { At.Z = Surface.Z; }
        Body->SetWorldTransform(LDObjectiveProps::OnFootprint(Body->GetStaticMesh()->GetBoundingBox(), FTransform(At)));
    }
    const bool bBanner = Piece.Kind == ELDCampDecorKind::Banner;
    if (Entry.bDim == Piece.bDim && (!bBanner || Entry.Tint.Equals(Piece.Tint, 1.e-3f))) { Body->SetVisibility(true); return; }
    Entry.bDim = Piece.bDim;
    Entry.Tint = Piece.Tint;
    bool bCloth = false;
    if (bBanner)
    {
        // The banner's cloth takes the plate's ink (the bounty's or the commission's); without a cloth slot it glows in it instead.
        const FLinearColor Cloth = Piece.bDim ? Piece.Tint * .35f : Piece.Tint;
        const TArray<FName> Slots = Body->GetMaterialSlotNames();
        for (const FName& Slot : Slots)
        {
            if (!LDObjectiveProps::IsTintSlotName(Slot.ToString())) { continue; }
            if (auto* Ink = Cast<UMaterialInstanceDynamic>(Body->GetMaterial(Body->GetMaterialIndex(Slot))))
            {
                Ink->SetVectorParameterValue(ULDArtCatalog::TintParameter, Cloth);
                bCloth = true;
            }
        }
    }
    const FLinearColor Lit = bBanner ? Piece.Tint : Piece.Kind == ELDCampDecorKind::ColdLocker ? FLinearColor(.45f, .8f, 1.f) : FLinearColor(1.f, .8f, .2f);
    LDObjectiveProps::SetGlow(*Body, Piece.bDim ? FLinearColor::Black : Lit * (bCloth ? LDCampDecor::DimGlow : LDCampDecor::LitGlow));
    Body->SetVisibility(true);
}

int32 ALDCampDecorMarker::GetShownCount() const
{
    int32 Count = 0;
    for (const TPair<FName, FShown>& Each : Shown) { Count += Each.Value.Body && Each.Value.Body->IsVisible() ? 1 : 0; }
    return Count;
}

bool ALDCampDecorMarker::IsPresentationOnly() const
{
    for (const TObjectPtr<UStaticMeshComponent>& Body : Bodies)
    {
        if (!LDGroundRing::IsPresentationOnly(Body)) { return false; }
    }
    return true;
}
