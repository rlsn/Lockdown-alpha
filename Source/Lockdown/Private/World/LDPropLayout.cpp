#include "World/LDPropLayout.h"

#include "Character/LDCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/LDDemoEntry.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavigationSystem.h"
#include "NavMesh/RecastNavMesh.h"
#include "Region/LDMapGeometry.h"
#include "Region/LDMapRegistry.h"
#include "World/LDNativeGround.h"

namespace LDPropLayoutDetail
{
// Engineering sampling terms of the layout search, not gameplay values: the field navigation's polygons are indexed in
// CellCm squares; a polygon edge with no field polygon EdgeTestCm past it is a wall or edge boundary, seeded every SeedCm;
// the boundary must run straight (within StraightBandCm, sampled every StraightStepCm) behind a prop's whole length; a
// prop's back stands BackPastEdgeCm past the boundary toward the wall (the navigation keeps at least a capsule radius off
// it) and its footprint WallGapCm further in; lanes are sampled every LaneStepCm; a navigation height is matched within
// NavZToleranceCm. A pick tries at most TrialsPerPick candidates against the native collision.
constexpr double CellCm = 200.;
constexpr double EdgeTestCm = 8.;
constexpr double SeedCm = 50.;
constexpr double StraightBandCm = 25.;
constexpr double StraightStepCm = 25.;
constexpr double BackPastEdgeCm = 30.;
constexpr double WallGapCm = 5.;
constexpr double LaneStepCm = 25.;
constexpr double NavZToleranceCm = 60.;
constexpr double CornerInsetCm = 5.;
constexpr double FreeHalfHeightCm = 50.;
constexpr double WaistAboveStepCm = 40.;
constexpr int32 TrialsPerPick = 48;
constexpr int32 MaxLayout = 16;
// The raised-deck chord reading: ChordHeadings chords through the foot over a half turn, each side marched every ChordStepCm;
// a side ends at a wall at waist height or where walkable support within a step stops, and drops when nothing a body stands on
// lies within ChordDropCm below.
constexpr int32 ChordHeadings = 24;
constexpr double ChordStepCm = 5.;
constexpr double ChordDropCm = 150.;

// Two vehicles, three hydrants and three coolers early, the ordinary furniture and signs after them.
const TCHAR* const LayoutKinds[] = {
    TEXT("Sedan_Wine"), TEXT("Hydrant"), TEXT("PlasticCooler"), TEXT("Van_Rust"), TEXT("Hydrant"), TEXT("PlasticCooler"),
    TEXT("FoldingTable"), TEXT("CafeSet"), TEXT("Sedan_Jade"), TEXT("Hydrant"), TEXT("FoldingChair"), TEXT("MenuBoard"),
    TEXT("PromoSign"), TEXT("RoadSign"), TEXT("Van_Marine"), TEXT("PlasticCooler")};

double LayoutCm(const FLDDemoRational& Value)
{
    return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.;
}

struct FLayoutPoly
{
    TArray<FVector2D, TInlineAllocator<8>> Points;
    TArray<double, TInlineAllocator<8>> Heights;
    FBox2D Box = FBox2D(ForceInit);
    double MinZ = 0.;
    double MaxZ = 0.;
};

// The field navigation: every polygon linked to the capture flagpole's.
struct FLayoutField
{
    TArray<FLayoutPoly> Polys;
    TMap<FIntPoint, TArray<int32>> Cells;

    static FIntPoint CellOf(const FVector2D& At)
    {
        return FIntPoint(FMath::FloorToInt32(At.X / CellCm), FMath::FloorToInt32(At.Y / CellCm));
    }

    void Add(const TArray<FVector>& Vertices)
    {
        if (Vertices.Num() < 3) { return; }
        FLayoutPoly& Poly = Polys.AddDefaulted_GetRef();
        Poly.MinZ = Poly.MaxZ = Vertices[0].Z;
        for (const FVector& Vertex : Vertices)
        {
            Poly.Points.Add(FVector2D(Vertex));
            Poly.Heights.Add(Vertex.Z);
            Poly.Box += FVector2D(Vertex);
            Poly.MinZ = FMath::Min(Poly.MinZ, Vertex.Z);
            Poly.MaxZ = FMath::Max(Poly.MaxZ, Vertex.Z);
        }
        const int32 Index = Polys.Num() - 1;
        const FIntPoint Low = CellOf(Poly.Box.Min), High = CellOf(Poly.Box.Max);
        for (int32 X = Low.X; X <= High.X; ++X)
        {
            for (int32 Y = Low.Y; Y <= High.Y; ++Y) { Cells.FindOrAdd(FIntPoint(X, Y)).Add(Index); }
        }
    }

    static bool Inside(const FLayoutPoly& Poly, const FVector2D& At)
    {
        int32 Sign = 0;
        const int32 Count = Poly.Points.Num();
        for (int32 Index = 0; Index < Count; ++Index)
        {
            const FVector2D& A = Poly.Points[Index];
            const FVector2D& B = Poly.Points[(Index + 1) % Count];
            const double Cross = (B.X - A.X) * (At.Y - A.Y) - (B.Y - A.Y) * (At.X - A.X);
            if (FMath::Abs(Cross) < 1e-6) { continue; }
            const int32 Side = Cross > 0. ? 1 : -1;
            if (Sign == 0) { Sign = Side; }
            else if (Side != Sign) { return false; }
        }
        return true;
    }

    bool Contains(const FVector2D& At, double Z) const
    {
        const TArray<int32>* Near = Cells.Find(CellOf(At));
        if (!Near) { return false; }
        for (const int32 Index : *Near)
        {
            const FLayoutPoly& Poly = Polys[Index];
            if (At.X < Poly.Box.Min.X || At.X > Poly.Box.Max.X || At.Y < Poly.Box.Min.Y || At.Y > Poly.Box.Max.Y
                || Z < Poly.MinZ - NavZToleranceCm || Z > Poly.MaxZ + NavZToleranceCm) { continue; }
            if (Inside(Poly, At)) { return true; }
        }
        return false;
    }
};

// A point on the field navigation's wall or edge boundary: the boundary's direction and the unit normal into the field.
struct FEdgeSeed
{
    FVector2D At = FVector2D::ZeroVector;
    double Z = 0.;
    FVector2D Along = FVector2D(1., 0.);
    FVector2D Inward = FVector2D(0., 1.);
};

void SeedEdges(const FLayoutField& Field, TArray<FEdgeSeed>& Out)
{
    for (const FLayoutPoly& Poly : Field.Polys)
    {
        const int32 Count = Poly.Points.Num();
        FVector2D Centre = FVector2D::ZeroVector;
        for (const FVector2D& Point : Poly.Points) { Centre += Point; }
        Centre /= double(Count);
        for (int32 Index = 0; Index < Count; ++Index)
        {
            const int32 Next = (Index + 1) % Count;
            const FVector2D A = Poly.Points[Index], B = Poly.Points[Next];
            const double Length = FVector2D::Distance(A, B);
            if (Length < SeedCm * .5) { continue; }
            const FVector2D Along = (B - A) / Length;
            FVector2D Inward(-Along.Y, Along.X);
            const FVector2D Mid = (A + B) * .5;
            if (FVector2D::DotProduct(Centre - Mid, Inward) < 0.) { Inward = -Inward; }
            const double MidZ = (Poly.Heights[Index] + Poly.Heights[Next]) * .5;
            // An edge another field polygon continues past is no boundary.
            if (Field.Contains(Mid - Inward * EdgeTestCm, MidZ)) { continue; }
            const int32 Seeds = FMath::Max(1, FMath::FloorToInt32(Length / SeedCm));
            for (int32 Seed = 0; Seed < Seeds; ++Seed)
            {
                const double T = (double(Seed) + .5) * Length / double(Seeds);
                FEdgeSeed& Row = Out.AddDefaulted_GetRef();
                Row.At = A + Along * T;
                Row.Z = Poly.Heights[Index] + (Poly.Heights[Next] - Poly.Heights[Index]) * T / Length;
                Row.Along = Along;
                Row.Inward = Inward;
            }
        }
    }
}

// One prop class of the layout and its footprint: half extents along (HalfLength) and across (HalfDepth) the wall, around
// the centre of its intact mesh (ALDBreakableProp::FootCm), covering the mesh and its collision box.
struct FPropKind
{
    FString Asset;
    UClass* Class = nullptr;
    ELDPropTactic Tactic = ELDPropTactic::None;
    FVector2D MeshCentre = FVector2D::ZeroVector;
    double MeshBottomZ = 0.;
    double HalfLength = 0.;
    double HalfDepth = 0.;
    bool bLongAlongY = false;
    bool bUsable = false;
    bool bCandidatesRead = false;
    double Radius() const { return FMath::Sqrt(HalfLength * HalfLength + HalfDepth * HalfDepth); }
};

bool ReadKind(const TCHAR* Name, FPropKind& Out)
{
    Out.Asset = FString(TEXT("BP_LD_Breakable_")) + Name;
    Out.Class = LoadClass<ALDBreakableProp>(nullptr,
        *FString::Printf(TEXT("/Game/Lockdown/Art/BreakableProps/Blueprints/%s.%s_C"), *Out.Asset, *Out.Asset));
    const ALDBreakableProp* Default = Out.Class ? Out.Class->GetDefaultObject<ALDBreakableProp>() : nullptr;
    const UStaticMesh* Mesh = Default && Default->Intact ? Default->Intact->GetStaticMesh() : nullptr;
    if (!Mesh || !Default->Solid) { return false; }
    Out.Tactic = Default->Tactic();
    const FVector Scale = Default->Intact->GetRelativeScale3D().GetAbs();
    const FBox MeshBox = Mesh->GetBoundingBox();
    const FBox Scaled(MeshBox.Min * Scale, MeshBox.Max * Scale);
    FBox Whole = Scaled;
    const FTransform SolidTransform = Default->Solid->GetRelativeTransform();
    const FVector Extent = Default->Solid->GetUnscaledBoxExtent();
    for (int32 Corner = 0; Corner < 8; ++Corner)
    {
        const FVector Local((Corner & 1) ? Extent.X : -Extent.X, (Corner & 2) ? Extent.Y : -Extent.Y, (Corner & 4) ? Extent.Z : -Extent.Z);
        Whole += SolidTransform.TransformPosition(Local) * Scale;
    }
    const FVector Centre = Scaled.GetCenter();
    const double HalfX = FMath::Max(Whole.Max.X - Centre.X, Centre.X - Whole.Min.X);
    const double HalfY = FMath::Max(Whole.Max.Y - Centre.Y, Centre.Y - Whole.Min.Y);
    Out.MeshCentre = FVector2D(Centre);
    Out.MeshBottomZ = Scaled.Min.Z;
    Out.bLongAlongY = HalfY > HalfX;
    Out.HalfLength = FMath::Max(HalfX, HalfY);
    Out.HalfDepth = FMath::Min(HalfX, HalfY);
    return Out.HalfDepth > 0.;
}

struct FLaneCandidate
{
    FVector2D Centre = FVector2D::ZeroVector;
    double Z = 0.;
    FVector2D Along = FVector2D(1., 0.);
    FVector2D Lane = FVector2D(0., 1.);
    bool bRejected = false;
};

struct FLayoutAnchors
{
    TArray<FVector2D> All;
    TArray<FVector2D> Captures;
    TArray<FVector2D> Gates;
    TArray<FVector> CaptureFeet;
};

struct FLayoutTerms
{
    double LaneCm = 0.;
    double KeepCm = 0.;
    double CaptureCm = 0.;
    double DeliveryCm = 0.;
    double BridgeCm = 0.;
    double CapsuleCm = 0.;
};

// The navigation half of a candidate: the boundary runs straight behind the prop's whole length, and the field navigation
// covers the lane in front of all of it (a capsule radius off both lane ends).
bool NavFits(const FLayoutField& Field, const FEdgeSeed& Seed, const FPropKind& Kind, const FLayoutTerms& Terms, FLaneCandidate& Out)
{
    const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Kind.HalfLength / StraightStepCm));
    for (int32 Step = -Steps; Step <= Steps; ++Step)
    {
        const FVector2D On = Seed.At + Seed.Along * (Kind.HalfLength * double(Step) / double(Steps));
        if (!Field.Contains(On + Seed.Inward * StraightBandCm, Seed.Z) || Field.Contains(On - Seed.Inward * StraightBandCm, Seed.Z))
        { return false; }
    }
    const FVector2D Back = Seed.At - Seed.Inward * BackPastEdgeCm;
    const double Front = 2. * Kind.HalfDepth + WallGapCm;
    for (const double Side : {-Kind.HalfLength, 0., Kind.HalfLength})
    {
        for (double Ahead = Front + Terms.CapsuleCm; Ahead <= Front + Terms.LaneCm - Terms.CapsuleCm + UE_KINDA_SMALL_NUMBER; Ahead += LaneStepCm)
        {
            if (!Field.Contains(Back + Seed.Inward * Ahead + Seed.Along * Side, Seed.Z)) { return false; }
        }
    }
    Out.Centre = Back + Seed.Inward * (Kind.HalfDepth + WallGapCm);
    Out.Z = Seed.Z;
    Out.Along = Seed.Along;
    Out.Lane = Seed.Inward;
    return true;
}

bool AnchorsClear(const FLayoutAnchors& Anchors, const FVector2D& Centre, double Radius, const FLayoutTerms& Terms)
{
    for (const FVector2D& Capture : Anchors.Captures) { if (FVector2D::Distance(Capture, Centre) < Terms.CaptureCm) { return false; } }
    for (const FVector2D& Gate : Anchors.Gates) { if (FVector2D::Distance(Gate, Centre) < Terms.DeliveryCm) { return false; } }
    for (const FVector2D& Anchor : Anchors.All) { if (FVector2D::Distance(Anchor, Centre) - Radius < Terms.KeepCm) { return false; } }
    return true;
}

struct FLayoutPhysics
{
    const UWorld& World;
    FCollisionQueryParams Query;
    FCollisionResponseParams Response = FCollisionResponseParams(ECR_Ignore);
    double Step = 0.;
    double WalkableZ = 1.;

    explicit FLayoutPhysics(const UWorld& InWorld) : World(InWorld), Query(LDNativeGround::Query(InWorld))
    {
        Response.CollisionResponse.SetResponse(ECC_WorldStatic, ECR_Block);
        if (const UCharacterMovementComponent* Walk = GetDefault<ALDCharacter>()->GetCharacterMovement())
        {
            Step = Walk->MaxStepHeight;
            WalkableZ = Walk->GetWalkableFloorZ();
        }
    }

    // The walkable static floor under At between FromZ and ToZ.
    bool Floor(const FVector2D& At, double FromZ, double ToZ, double& OutZ) const
    {
        FHitResult Hit;
        if (!LDNativeGround::Trace(World, Hit, FVector(At, FromZ), FVector(At, ToZ), Query) || Hit.bStartPenetrating
            || Hit.ImpactNormal.Z < WalkableZ) { return false; }
        OutZ = Hit.ImpactPoint.Z;
        return true;
    }
};

// The collision half of a candidate: walkable support under the whole footprint within a step, no static geometry in it
// above a step, and in front of each end and the middle a lane free of static geometry at waist height whose walkable
// support goes on within a step for its whole length.
bool PhysicsFits(const FLayoutPhysics& Physics, const FLaneCandidate& Candidate, const FPropKind& Kind, const FLayoutTerms& Terms,
    double& OutGroundZ)
{
    double GroundZ = 0.;
    if (!Physics.Floor(Candidate.Centre, Candidate.Z + Physics.Step + 100., Candidate.Z - Physics.Step - 150., GroundZ)
        || FMath::Abs(GroundZ - Candidate.Z) > Physics.Step + NavZToleranceCm) { return false; }
    for (const double AlongSign : {-1., 0., 1.})
    {
        for (const double DepthSign : {-1., 0., 1.})
        {
            const FVector2D Corner = Candidate.Centre + Candidate.Along * (AlongSign * (Kind.HalfLength - CornerInsetCm))
                + Candidate.Lane * (DepthSign * (Kind.HalfDepth - CornerInsetCm));
            double CornerZ = 0.;
            if (!Physics.Floor(Corner, GroundZ + Physics.Step, GroundZ - Physics.Step - 1., CornerZ)) { return false; }
        }
    }
    const FQuat Turn(FVector::UpVector, FMath::Atan2(Candidate.Along.Y, Candidate.Along.X));
    const FVector Half(FMath::Max(Kind.HalfLength - 2., 1.), FMath::Max(Kind.HalfDepth - 2., 1.), FreeHalfHeightCm);
    if (Physics.World.OverlapBlockingTestByChannel(FVector(Candidate.Centre, GroundZ + Physics.Step + 1. + FreeHalfHeightCm), Turn,
        ECC_Pawn, FCollisionShape::MakeBox(Half), Physics.Query, Physics.Response)) { return false; }
    for (const double Side : {-Kind.HalfLength, 0., Kind.HalfLength})
    {
        const FVector2D Start = Candidate.Centre + Candidate.Lane * Kind.HalfDepth + Candidate.Along * Side;
        const double Waist = GroundZ + Physics.Step + WaistAboveStepCm;
        FHitResult Wall;
        if (LDNativeGround::Trace(Physics.World, Wall, FVector(Start, Waist), FVector(Start + Candidate.Lane * Terms.LaneCm, Waist),
            Physics.Query)) { return false; }
        double LastZ = GroundZ;
        for (double Ahead = LaneStepCm; Ahead <= Terms.LaneCm + UE_KINDA_SMALL_NUMBER; Ahead += LaneStepCm)
        {
            double Z = 0.;
            if (!Physics.Floor(Start + Candidate.Lane * Ahead, LastZ + Physics.Step, LastZ - Physics.Step - 1., Z)) { return false; }
            LastZ = Z;
        }
    }
    OutGroundZ = GroundZ;
    return true;
}

struct FTakenSpot
{
    FVector2D At = FVector2D::ZeroVector;
    double Radius = 0.;
};

// Whether some chord through Foot shorter than LimitCm drops away at both ends (what a walking body stands on, the Pawn channel
// against native WorldStatic collision). A narrow bridge has one, and so has the corner of a raised platform with drops on two
// sides: the layout keeps clear of both.
bool ShortDropChord(const FLayoutPhysics& Physics, const FVector& Foot, double LimitCm)
{
    const auto Stands = [&Physics](const FVector2D& At, double FromZ, double ToZ, double& OutZ)
    {
        FHitResult Hit;
        if (!LDNativeGround::Trace(Physics.World, Hit, FVector(At, FromZ), FVector(At, ToZ), Physics.Query)
            || Hit.ImpactNormal.Z < Physics.WalkableZ) { return false; }
        OutZ = Hit.ImpactPoint.Z;
        return true;
    };
    for (int32 Heading = 0; Heading < ChordHeadings; ++Heading)
    {
        const double Angle = UE_DOUBLE_PI * double(Heading) / double(ChordHeadings);
        const FVector2D Way(FMath::Cos(Angle), FMath::Sin(Angle));
        double Reach[2] = {0., 0.};
        bool bDrop[2] = {false, false};
        for (int32 Side = 0; Side < 2; ++Side)
        {
            const FVector2D Dir = Side == 0 ? Way : -Way;
            double Along = 0., LastZ = Foot.Z;
            while (Along <= LimitCm)
            {
                const FVector2D From = FVector2D(Foot) + Dir * Along, To = FVector2D(Foot) + Dir * (Along + ChordStepCm);
                const double Waist = LastZ + Physics.Step + WaistAboveStepCm;
                FHitResult Wall;
                if (LDNativeGround::Trace(Physics.World, Wall, FVector(From, Waist), FVector(To, Waist), Physics.Query)
                    && Wall.ImpactNormal.Z < Physics.WalkableZ) { break; }
                double Z = 0.;
                if (!Stands(To, LastZ + Physics.Step, LastZ - Physics.Step - 1., Z))
                {
                    FHitResult Below;
                    bDrop[Side] = !LDNativeGround::Trace(Physics.World, Below, FVector(To, LastZ + Physics.Step),
                        FVector(To, LastZ - ChordDropCm), Physics.Query);
                    break;
                }
                Along += ChordStepCm;
                LastZ = Z;
            }
            Reach[Side] = Along;
        }
        if (bDrop[0] && bDrop[1] && Reach[0] + Reach[1] < LimitCm) { return true; }
    }
    return false;
}
}

TConstArrayView<const TCHAR*> LDPropLayout::Kinds()
{
    return MakeArrayView(LDPropLayoutDetail::LayoutKinds);
}

FName LDPropLayout::Tag()
{
    static const FName LayoutTag(TEXT("LDPropLayout"));
    return LayoutTag;
}

bool LDPropLayout::Plan(UWorld& World, const FLDDemoWorldGeometry& Geometry, const FLDDemoContentSnapshot& Content,
    TArray<FLDPropPlacement>& Out, FString& Error)
{
    using namespace LDPropLayoutDetail;
    Out.Reset();
    const FLDDemoPropParameters& Props = Content.Get().Parameters.Props;
    FLayoutTerms Terms;
    Terms.LaneCm = LayoutCm(Props.LayoutLaneClearCm);
    Terms.KeepCm = LayoutCm(Props.LayoutKeepClearCm);
    Terms.CaptureCm = LayoutCm(Props.CaptureClearCm);
    Terms.DeliveryCm = LayoutCm(Props.DeliveryClearCm);
    Terms.BridgeCm = LayoutCm(Props.BridgeClearWidthCm);
    const int32 Wanted = int32(FMath::Clamp<int64>(Props.LayoutCount, 0, MaxLayout));
    if (Wanted <= 0 || Terms.LaneCm <= 0. || Terms.KeepCm <= 0.)
    {
        Error = TEXT("The street prop layout needs PROP.LayoutCount, PROP.LayoutLaneClearCm and PROP.LayoutKeepClearCm.");
        return false;
    }
    FCollisionShape Capsule;
    if (!ULDMapRegistry::ContentCapsule(Content, Capsule, Error)) { return false; }
    Terms.CapsuleCm = Capsule.GetCapsuleRadius();
    FLayoutAnchors Anchors;
    for (const FLDDemoWorldAnchor& Anchor : Geometry.Anchors)
    {
        FVector At;
        FString Ignored;
        if (!Anchor.PositionCm.ToVector(At, Ignored)) { continue; }
        Anchors.All.Add(FVector2D(At));
        if (Anchor.Kind == ELDDemoWorldAnchorKind::Capture) { Anchors.Captures.Add(FVector2D(At)); Anchors.CaptureFeet.Add(At); }
        if (Anchor.Kind == ELDDemoWorldAnchorKind::FinalDelivery || Anchor.Id.StartsWith(TEXT("final_delivery_"))) { Anchors.Gates.Add(FVector2D(At)); }
    }
    if (Anchors.CaptureFeet.IsEmpty()) { Error = TEXT("The street prop layout needs the map's capture anchor."); return false; }
    UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
    const ARecastNavMesh* Recast = Nav ? Cast<ARecastNavMesh>(Nav->GetDefaultNavDataInstance(FNavigationSystem::DontCreate)) : nullptr;
    if (!Recast) { Error = TEXT("The street prop layout needs the map's field navigation."); return false; }
    const FLayoutPhysics Physics(World);
    // The field: every navigation polygon linked to the capture flagpole's (the traversal audit floods the same way).
    FVector CaptureFoot = Anchors.CaptureFeet[0];
    double CaptureFloorZ = 0.;
    if (Physics.Floor(FVector2D(CaptureFoot), CaptureFoot.Z + 200., CaptureFoot.Z - 400., CaptureFloorZ)) { CaptureFoot.Z = CaptureFloorZ; }
    const NavNodeRef Start = Recast->FindNearestPoly(CaptureFoot, FVector(Terms.CapsuleCm * 2., Terms.CapsuleCm * 2., 180.));
    if (Start == INVALID_NAVNODEREF) { Error = TEXT("The capture flagpole stands on no field navigation."); return false; }
    FLayoutField Field;
    {
        TSet<NavNodeRef> Reached{Start};
        TArray<NavNodeRef> Open{Start}, Neighbours;
        TArray<FVector> Vertices;
        while (!Open.IsEmpty())
        {
            const NavNodeRef Poly = Open.Pop(EAllowShrinking::No);
            Vertices.Reset();
            if (Recast->GetPolyVerts(Poly, Vertices)) { Field.Add(Vertices); }
            Neighbours.Reset();
            Recast->GetPolyNeighbors(Poly, Neighbours);
            for (const NavNodeRef Next : Neighbours)
            {
                bool bAlready = false;
                Reached.Add(Next, &bAlready);
                if (!bAlready) { Open.Add(Next); }
            }
        }
    }
    TArray<FEdgeSeed> Seeds;
    SeedEdges(Field, Seeds);
    // Props already in the world (authored ones) are kept apart from like the layout's own.
    TArray<FTakenSpot> Taken;
    for (TActorIterator<ALDBreakableProp> It(&World); It; ++It)
    {
        const FVector Foot = It->FootCm();
        Taken.Add({FVector2D(Foot), It->Bounds().GetExtent().Size2D()});
    }
    TMap<FString, FPropKind> KindsRead;
    TMap<FString, TArray<FLaneCandidate>> Candidates;
    bool bAnyKind = false;
    int32 Tried = 0;
    const auto Score = [&](const FVector2D& At)
    {
        double Nearest = TNumericLimits<double>::Max();
        if (Taken.IsEmpty()) { for (const FVector2D& Capture : Anchors.Captures) { Nearest = FMath::Min(Nearest, FVector2D::Distance(Capture, At)); } }
        for (const FTakenSpot& Spot : Taken) { Nearest = FMath::Min(Nearest, FVector2D::Distance(Spot.At, At)); }
        return Nearest;
    };
    bool bPlaced = true;
    while (Out.Num() < Wanted && bPlaced)
    {
        bPlaced = false;
        for (const TCHAR* Name : LayoutKinds)
        {
            if (Out.Num() >= Wanted) { break; }
            FPropKind& Kind = KindsRead.FindOrAdd(FString(Name));
            if (!Kind.bCandidatesRead)
            {
                Kind.bCandidatesRead = true;
                Kind.bUsable = ReadKind(Name, Kind);
                if (!Kind.bUsable) { UE_LOG(LogLDWorld, Warning, TEXT("LD_PROP_LAYOUT_KIND_UNUSABLE kind=%s"), Name); }
                TArray<FLaneCandidate>& Found = Candidates.FindOrAdd(FString(Name));
                for (const FEdgeSeed& Seed : Seeds)
                {
                    FLaneCandidate Candidate;
                    if (Kind.bUsable && NavFits(Field, Seed, Kind, Terms, Candidate) && AnchorsClear(Anchors, Candidate.Centre, Kind.Radius(), Terms))
                    { Found.Add(Candidate); }
                }
            }
            if (!Kind.bUsable) { continue; }
            bAnyKind = true;
            TArray<FLaneCandidate>& Found = Candidates.FindChecked(FString(Name));
            for (int32 Trial = 0; Trial < TrialsPerPick; ++Trial)
            {
                int32 Best = INDEX_NONE;
                double BestScore = -1.;
                for (int32 Index = 0; Index < Found.Num(); ++Index)
                {
                    const FLaneCandidate& Candidate = Found[Index];
                    if (Candidate.bRejected) { continue; }
                    const bool bApart = !Taken.ContainsByPredicate([&](const FTakenSpot& Spot)
                    { return FVector2D::Distance(Spot.At, Candidate.Centre) < Terms.LaneCm + Spot.Radius + Kind.Radius(); });
                    if (!bApart) { continue; }
                    const double Value = Score(Candidate.Centre);
                    const bool bBetter = Best == INDEX_NONE || Value > BestScore
                        || (Value == BestScore && (Candidate.Centre.X < Found[Best].Centre.X
                            || (Candidate.Centre.X == Found[Best].Centre.X && Candidate.Centre.Y < Found[Best].Centre.Y)));
                    if (bBetter) { Best = Index; BestScore = Value; }
                }
                if (Best == INDEX_NONE) { break; }
                FLaneCandidate& Candidate = Found[Best];
                ++Tried;
                double GroundZ = 0.;
                if (!PhysicsFits(Physics, Candidate, Kind, Terms, GroundZ)
                    || LDPropClearance::Judge(World, Geometry, FVector(Candidate.Centre, GroundZ), Props).Degrades()
                    || ShortDropChord(Physics, FVector(Candidate.Centre, GroundZ), Terms.BridgeCm))
                {
                    Candidate.bRejected = true;
                    continue;
                }
                Candidate.bRejected = true;
                FLDPropPlacement& Placement = Out.AddDefaulted_GetRef();
                Placement.Asset = Kind.Asset;
                Placement.Class = Kind.Class;
                Placement.Tactic = Kind.Tactic;
                Placement.FootCm = FVector(Candidate.Centre, GroundZ);
                Placement.AlongWall = Candidate.Along;
                Placement.LaneDirection = Candidate.Lane;
                Placement.HalfLengthCm = Kind.HalfLength;
                Placement.HalfDepthCm = Kind.HalfDepth;
                Placement.RadiusCm = Kind.Radius();
                const double AlongYaw = FMath::RadiansToDegrees(FMath::Atan2(Candidate.Along.Y, Candidate.Along.X));
                const FRotator Turn(0., Kind.bLongAlongY ? AlongYaw - 90. : AlongYaw, 0.);
                const FVector Offset = Turn.RotateVector(FVector(Kind.MeshCentre, 0.));
                Placement.SpawnTransform = FTransform(Turn,
                    FVector(Candidate.Centre.X - Offset.X, Candidate.Centre.Y - Offset.Y, GroundZ - Kind.MeshBottomZ));
                Taken.Add({Candidate.Centre, Kind.Radius()});
                bPlaced = true;
                break;
            }
        }
    }
    UE_LOG(LogLDWorld, Log, TEXT("LD_PROP_LAYOUT_PLAN polys=%d seeds=%d tried=%d placed=%d wanted=%d"), Field.Polys.Num(), Seeds.Num(),
        Tried, Out.Num(), Wanted);
    if (!bAnyKind) { Error = TEXT("No street prop class of the layout loads."); return false; }
    Error.Reset();
    return true;
}

ALDBreakableProp* LDPropLayout::Spawn(UWorld& World, const FLDPropPlacement& Placement)
{
    if (!Placement.Class) { return nullptr; }
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    ALDBreakableProp* Prop = World.SpawnActor<ALDBreakableProp>(Placement.Class, Placement.SpawnTransform, Params);
    if (!Prop) { return nullptr; }
    // The planned transform already puts the intact mesh's foot there; a residue (a class whose root moves) is taken up.
    const FVector Residue = Placement.FootCm - Prop->FootCm();
    if (Residue.SizeSquared() > .25 && Prop->GetRootComponent() && Prop->GetRootComponent()->Mobility == EComponentMobility::Movable)
    {
        Prop->AddActorWorldOffset(Residue);
    }
    Prop->Tags.AddUnique(Tag());
    return Prop;
}

int32 LDPropLayout::SpawnForWorld(UWorld& World)
{
    if (World.GetNetMode() == NM_Client || UWorld::RemovePIEPrefix(World.GetOutermost()->GetName()) != LDDemoEntry::WorldMap) { return 0; }
    for (TActorIterator<ALDBreakableProp> It(&World); It; ++It) { if (It->ActorHasTag(Tag())) { return 0; } }
    const ULDMapRegistry* Registry = World.GetSubsystem<ULDMapRegistry>();
    const FLDDemoWorldGeometry* Geometry = Registry && Registry->Enabled() ? Registry->GetGeometry() : nullptr;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FString Error;
    if (!Geometry || !LDDemoEntry::LoadRuntimeContent(Content, Error) || !Content)
    {
        UE_LOG(LogLDWorld, Warning, TEXT("LD_PROP_LAYOUT_SKIPPED reason=%s"), Error.IsEmpty() ? TEXT("no registered Demo world") : *Error);
        return 0;
    }
    TArray<FLDPropPlacement> Placements;
    if (!Plan(World, *Geometry, *Content, Placements, Error))
    {
        UE_LOG(LogLDWorld, Warning, TEXT("LD_PROP_LAYOUT_SKIPPED reason=%s"), *Error);
        return 0;
    }
    int32 Spawned = 0;
    for (const FLDPropPlacement& Placement : Placements)
    {
        const ALDBreakableProp* Prop = Spawn(World, Placement);
        if (!Prop) { UE_LOG(LogLDWorld, Warning, TEXT("LD_PROP_LAYOUT_SPAWN_FAILED kind=%s"), *Placement.Asset); continue; }
        ++Spawned;
        UE_LOG(LogLDWorld, Log, TEXT("LD_PROP_LAYOUT_PROP kind=%s tactic=%u foot=%s lane=%s"), *Placement.Asset, uint32(Placement.Tactic),
            *Prop->FootCm().ToString(), *Placement.LaneDirection.ToString());
    }
    UE_LOG(LogLDWorld, Display, TEXT("LD_PROP_LAYOUT props=%d planned=%d"), Spawned, Placements.Num());
    return Spawned;
}
