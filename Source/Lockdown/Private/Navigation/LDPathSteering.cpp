#include "Navigation/LDPathSteering.h"
#include "Region/LDMapGeometry.h"
#include "Region/LDMapRegistry.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "NavigationData.h"
#include "NavMesh/RecastNavMesh.h"
#include "Character/LDCharacter.h"
#include "Engine/World.h"
#include "World/LDNativeGround.h"
#include "World/LDSpawnPlacement.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace LDPathSteering
{
    void HaltLocomotion(ACharacter* Body)
    {
        if (!Body) { return; }
        Body->ConsumeMovementInputVector();
        auto* Move=Body->GetCharacterMovement();
        if (Move->IsFalling()) { Move->Velocity.X=Move->Velocity.Y=0; }
        else if (!Move->HasRootMotionSources()) { Move->StopMovementImmediately(); }
    }

    double AlongPath(const TArray<FVector>& Path, const FVector& Position)
    {
        double Length=0, BestDistance=DBL_MAX, Progress=0;
        for (int32 Index=1; Index<Path.Num(); ++Index)
        {
            const FVector A=Path[Index-1], Direction=Path[Index]-A;
            const double Segment=Direction.Size2D();
            if (Segment<UE_SMALL_NUMBER) { continue; }
            const double T=FMath::Clamp(FVector::DotProduct(FVector(Position.X-A.X,Position.Y-A.Y,0),
                FVector(Direction.X,Direction.Y,0))/(Segment*Segment),0.,1.);
            const double Distance=FVector::DistSquared2D(Position,A+Direction*T);
            if (Distance<BestDistance) { BestDistance=Distance; Progress=Length+T*Segment; }
            Length+=Segment;
        }
        return Progress;
    }

    bool ShouldAdvanceCorner(const TArray<FVector>& Path, int32 Index, const FVector& Foot, bool bSlopedFloor)
    {
        if (!Path.IsValidIndex(Index) || Index>=Path.Num()-1) { return false; }
        const FVector Corner=Path[Index];
        const bool bElevationCorner=FMath::Abs(Path[Index+1].Z-Corner.Z)>ElevationCornerDeltaZCm
            || (Index>0 && FMath::Abs(Corner.Z-Path[Index-1].Z)>ElevationCornerDeltaZCm)
            || bSlopedFloor;
        if (bElevationCorner)
        {
            // A body standing above the corner (pushed onto a prop or ledge the navmesh does not cover) is past it: the
            // next segment walks it off and down. Below the corner it still has to climb to it.
            return FVector::DistSquared2D(Foot,Corner)<=FMath::Square(ElevationWaypointToleranceCm)
                && (FMath::Abs(Foot.Z-Corner.Z)<=ElevationCornerMaxVerticalDiffCm || Foot.Z>Corner.Z);
        }
        const FVector Incoming=Index>0?(Corner-Path[Index-1]).GetSafeNormal2D():FVector::ZeroVector;
        return FVector::DistSquared2D(Foot,Corner)<=FMath::Square(WaypointToleranceCm)
            || FVector::DotProduct(FVector(Foot.X-Corner.X,Foot.Y-Corner.Y,0),Incoming)>=0;
    }

    FVector Steering(const TArray<FVector>& Path, int32& Index, const ACharacter& Body)
    {
        if (!Path.IsValidIndex(Index)) { return FVector::ZeroVector; }
        const FVector Foot=Body.GetNavAgentLocation();
        const auto* Move=Body.GetCharacterMovement();
        const bool bSlopedFloor=Move && Move->CurrentFloor.bBlockingHit
            && Move->CurrentFloor.HitResult.ImpactNormal.Z<0.999;
        // Flat corners advance once reached or once the foot crosses the normal plane; elevation/ramp corners require
        // reaching within 28 cm horizontally and 35 cm vertically so pure 2D plane-crossing never skips ramp ends.
        while (ShouldAdvanceCorner(Path,Index,Foot,bSlopedFloor))
        {
            const FVector Next = Path[Index + 1] - Foot;
            const auto* Capsule = Body.GetCapsuleComponent();
            const double CornerDistanceSq = FVector::DistSquared2D(Foot, Path[Index]);
            if (Move && Capsule && !bSlopedFloor && FMath::Abs(Next.Z) <= ElevationCornerDeltaZCm
                && CornerDistanceSq > 1. && CornerDistanceSq <= FMath::Square(WaypointToleranceCm))
            {
                // A Recast corner is a clearance point for the centre of the capsule. Leaving it early can
                // send the capsule straight into the prop even though both original path legs are clear.
                const FVector Centre = Body.GetActorLocation();
                const FVector Ahead = Next.GetSafeNormal2D()
                    * FMath::Min(Next.Size2D(), Capsule->GetScaledCapsuleRadius() + WaypointToleranceCm);
                const FCollisionQueryParams Query(SCENE_QUERY_STAT(LDSteeringCorner), false, &Body);
                FHitResult Hit;
                if (LDNativeGround::Sweep(*Body.GetWorld(), Hit, Centre, Centre + Ahead, Capsule->GetCollisionShape(), Query)
                    && !Move->IsWalkable(Hit))
                {
                    const auto* Registry = Body.GetWorld()->GetSubsystem<ULDMapRegistry>();
                    if (Registry && !Registry->IsTerrainFloor(Hit.GetComponent())) { break; }
                }
            }
            ++Index;
        }
        const FVector Delta=Path[Index]-Foot;
        // Only the final point is an arrival: intermediate corners are taken at full speed.
        const double Scale=Index<Path.Num()-1?1.:
            FMath::Clamp(Delta.Size2D()/FMath::Max(1.,Body.GetCharacterMovement()->GetMaxSpeed()*.2),.08,1.);
        return Delta.GetSafeNormal2D()*Scale;
    }

    bool TryStaticDetour(TArray<FVector>& Path, int32& Index, const ACharacter& Body)
    {
        const UWorld* World = Body.GetWorld();
        const auto* Registry = World ? World->GetSubsystem<ULDMapRegistry>() : nullptr;
        const auto* Move = Body.GetCharacterMovement();
        const auto* Capsule = Body.GetCapsuleComponent();
        if (!Path.IsValidIndex(Index) || !Registry || !Move || !Capsule || !Move->IsMovingOnGround()) { return false; }

        const FVector Foot = Body.GetNavAgentLocation();
        const FVector ToWaypoint = Path[Index] - Foot;
        const double Distance = ToWaypoint.Size2D();
        const double Radius = Capsule->GetScaledCapsuleRadius();
        if (Distance <= WaypointToleranceCm || FMath::Abs(ToWaypoint.Z) > Move->MaxStepHeight) { return false; }
        const FVector Forward = ToWaypoint.GetSafeNormal2D();
        const FVector Left(-Forward.Y, Forward.X, 0.);
        const FVector Height(0., 0., Capsule->GetScaledCapsuleHalfHeight());
        const FCollisionShape Shape = Capsule->GetCollisionShape();
        FCollisionQueryParams Query = LDNativeGround::Query(*World);
        Query.AddIgnoredActor(&Body);

        FHitResult Blocker;
        if (!LDNativeGround::Sweep(*World, Blocker, Foot + Height, Foot + Height + Forward * FMath::Min(Distance, Radius * 3.), Shape, Query)
            || Move->IsWalkable(Blocker)) { return false; }

        const double Advance = FMath::Min(Distance, Blocker.Distance + Radius * 4.);
        const FVector Rejoin = Foot + Forward * Advance;
        const auto Clear = [&](const FVector& Start, const FVector& End)
        {
            FHitResult Hit;
            if (LDNativeGround::Sweep(*World, Hit, Start + Height, End + Height, Shape, Query)) { return false; }
            const int32 Steps = FMath::Max(1, FMath::CeilToInt(FVector::Dist2D(Start, End) / Radius));
            for (int32 Step = 1; Step <= Steps; ++Step)
            {
                const FVector Location = FMath::Lerp(Start, End, double(Step) / Steps);
                FVector Ground;
                if (!Registry->ResolveWalkableGround(FVector2D(Location), Ground, nullptr, false)
                    || FMath::Abs(Ground.Z - Foot.Z) > Move->MaxStepHeight) { return false; }
            }
            return true;
        };

        // Try short, swept paths on either side of the prop. The original route resumes beyond it.
        for (const double Width : {1.5, 2.5, 3.5})
        {
            for (const double Side : {-1., 1.})
            {
                const FVector Offset = Left * (Side * Radius * Width);
                const FVector Entry = Foot + Offset - Forward * (Radius * .25);
                const FVector Exit = Rejoin + Offset;
                if (Clear(Foot, Entry) && Clear(Entry, Exit) && Clear(Exit, Rejoin))
                {
                    const FVector Detour[] = {Foot, Entry, Exit, Rejoin};
                    Path.Insert(Detour, UE_ARRAY_COUNT(Detour), Index);
                    ++Index;
                    return true;
                }
            }
        }
        return false;
    }

    bool FindTerrainExit(const ULDMapRegistry& Registry, const ACharacter& Body, const FVector& Goal,
        FName Surface, FLDLegalGround& Exit)
    {
        const auto* Move = Body.GetCharacterMovement();
        const auto* Capsule = Body.GetCapsuleComponent();
        if (!Move || !Capsule || !Move->IsMovingOnGround() || !Move->CurrentFloor.IsWalkableFloor()) { return false; }
        const FHitResult& Floor = Move->CurrentFloor.HitResult;
        const auto* Support = Floor.GetComponent();
        if (!Support || !LDNativeGround::IsSupport(*Support)) { return false; }

        const UWorld& World = *Body.GetWorld();
        const FVector Foot = Body.GetNavAgentLocation();
        const FVector Centre = Body.GetActorLocation();
        const FCollisionShape Shape = Capsule->GetCollisionShape();
        const double Radius = Shape.GetCapsuleRadius();
        FCollisionQueryParams Query = LDNativeGround::Query(World);
        Query.AddIgnoredActor(&Body);
        FVector SweepStart = Centre;
        if (LDNativeGround::Overlaps(World, Centre, Shape, Query))
        {
            // CMC uses a shortened capsule for its floor sweep. A bevel under the capsule's outer rim can
            // touch the full shape even while the character is grounded. Check clearance just above that contact.
            SweepStart.Z += UCharacterMovementComponent::MAX_FLOOR_DIST * 2.;
            FCollisionQueryParams LiftQuery = Query;
            LiftQuery.AddIgnoredComponent(Support);
            FHitResult Hit;
            if (LDNativeGround::Sweep(World, Hit, Centre, SweepStart, Shape, LiftQuery)
                || LDNativeGround::Overlaps(World, SweepStart, Shape, Query)) { return false; }
        }

        FVector Away = (Centre - Floor.ImpactPoint).GetSafeNormal2D();
        if (Away.IsNearlyZero()) { Away = (Goal - Foot).GetSafeNormal2D(); }
        if (Away.IsNearlyZero()) { Away = FVector::ForwardVector; }
        for (const double Reach : {1.5, 2.5, 3.5})
        {
            for (const double Angle : {0., 45., -45., 90., -90., 135., -135., 180.})
            {
                const FVector Offset = Away.RotateAngleAxis(Angle, FVector::UpVector) * (Radius * Reach);
                const FVector Across = SweepStart + Offset;
                FHitResult Hit;
                if (LDNativeGround::Sweep(World, Hit, SweepStart, Across, Shape, Query)) { continue; }

                FVector Ground;
                FLDLegalGround Landing;
                ELDWorldQueryFailure Failure;
                FString Error;
                if (!Registry.ResolveWalkableGround(FVector2D(Across), Ground, nullptr, false)
                    || FMath::Abs(Ground.Z - Foot.Z) > Move->MaxStepHeight
                    || !Registry.QueryGround(Registry.Revision(), Ground, Shape, Surface, Landing, Failure, Error)) { continue; }
                const FVector Standing = LDSpawnPlacement::StandingOrigin(Landing);
                if (Standing.Z > Across.Z + UCharacterMovementComponent::MAX_FLOOR_DIST
                    || LDNativeGround::Sweep(World, Hit, Across, Standing, Shape, Query)) { continue; }

                // The real movement uses CMC and needs ground for the entire walk off the prop.
                const int32 Samples = FMath::CeilToInt(Offset.Size2D() / (Radius * .5));
                bool bContinuousGround = true;
                for (int32 Sample = 0; Sample < Samples; ++Sample)
                {
                    const FVector XY = Foot + Offset * (double(Sample) / Samples);
                    if (!Registry.ResolveWalkableGround(FVector2D(XY), Ground, nullptr, false)
                        || FMath::Abs(Ground.Z - Foot.Z) > Move->MaxStepHeight)
                    { bContinuousGround = false; break; }
                }
                if (!bContinuousGround) { continue; }
                Exit = MoveTemp(Landing);
                return true;
            }
        }
        return false;
    }

    bool AtGoal(const ACharacter& Body, const FVector& Goal, double AcceptanceCm)
    {
        const auto* Movement=Body.GetCharacterMovement();
        return Movement->IsMovingOnGround() && Movement->CurrentFloor.IsWalkableFloor()
            && !Movement->HasRootMotionSources()
            && FMath::Abs(Body.GetNavAgentLocation().Z-Goal.Z)<=Movement->MaxStepHeight+UCharacterMovementComponent::MAX_FLOOR_DIST
            && FVector::DistSquared2D(Body.GetNavAgentLocation(),Goal)<=FMath::Square(AcceptanceCm);
    }

    FVector AvoidVisibleBodies(const FVector& Foot, const FVector& Waypoint, const FVector& Preferred, double Radius,
        TConstArrayView<FBodyDisc> Others)
    {
        const FVector Direction=Preferred.GetSafeNormal2D();
        const double Remaining=FVector::Dist2D(Foot,Waypoint);
        if (Direction.IsNearlyZero() || Remaining<=UE_KINDA_SMALL_NUMBER) { return Preferred; }
        double BestAlong=DBL_MAX, BestCross=0, BestClearance=0;
        for (const FBodyDisc& Other : Others)
        {
            const FVector2D Delta=Other.Foot-FVector2D(Foot.X,Foot.Y);
            const double Along=Delta.X*Direction.X+Delta.Y*Direction.Y;
            const double Cross=Direction.X*Delta.Y-Direction.Y*Delta.X;
            const double Clearance=Radius+Other.Radius+WaypointToleranceCm;
            if (Along<=0 || Along>=Remaining || Along>=Clearance*3 || FMath::Abs(Cross)>=Clearance) { continue; }
            if (Along<BestAlong || (Along==BestAlong && Cross<BestCross))
            {
                BestAlong=Along;
                BestCross=Cross;
                BestClearance=Clearance;
            }
        }
        if (BestAlong==DBL_MAX) { return Preferred; }
        const FVector Left(-Direction.Y,Direction.X,0);
        const double Side=BestCross>=0 ? -1. : 1.;
        const double Offset=(BestClearance-FMath::Abs(BestCross))*1.5;
        return (Direction*FMath::Max(BestAlong,BestClearance)+Left*Side*Offset).GetSafeNormal2D()*Preferred.Size2D();
    }

    bool BlockedAtHeldGoal(const FVector2D& Foot, double Radius, const FVector2D& Goal, TConstArrayView<FBodyDisc> Others)
    {
        const auto Touch=[](const FVector2D& A, double RA, const FBodyDisc& B)
        { return FVector2D::DistSquared(A,B.Foot)<=FMath::Square(RA+B.Radius+WaypointToleranceCm); };
        TArray<bool> Holds;
        Holds.Init(false,Others.Num());
        TArray<int32> Open;
        for (int32 I=0; I<Others.Num(); ++I)
        {
            if (FVector2D::DistSquared(Others[I].Foot,Goal)<FMath::Square(Others[I].Radius+Radius)) { Holds[I]=true; Open.Add(I); }
        }
        while (!Open.IsEmpty())
        {
            const int32 Holder=Open.Pop(EAllowShrinking::No);
            if (Touch(Foot,Radius,Others[Holder])) { return true; }
            for (int32 I=0; I<Others.Num(); ++I)
            {
                if (!Holds[I] && Touch(Others[Holder].Foot,Others[Holder].Radius,Others[I])) { Holds[I]=true; Open.Add(I); }
            }
        }
        return false;
    }

    bool BlockedAtHeldGoal(const ACharacter& Body, const FVector& Goal)
    {
        const auto* Movement=Body.GetCharacterMovement();
        const auto* World=Body.GetWorld();
        if (!World || !Movement->IsMovingOnGround() || Movement->HasRootMotionSources()
            || FMath::Abs(Body.GetNavAgentLocation().Z-Goal.Z)>Movement->MaxStepHeight+UCharacterMovementComponent::MAX_FLOOR_DIST) { return false; }
        TArray<FBodyDisc> Others;
        for (TActorIterator<ACharacter> It(World); It; ++It)
        {
            const auto* Capsule=It->GetCapsuleComponent();
            if (*It==&Body || !IsValid(*It) || !Capsule || !Capsule->IsCollisionEnabled()
                || Capsule->GetCollisionResponseToChannel(ECC_Pawn)!=ECR_Block) { continue; }
            const FVector Other=It->GetNavAgentLocation();
            Others.Add({FVector2D(Other.X,Other.Y),Capsule->GetScaledCapsuleRadius()});
        }
        const FVector Foot=Body.GetNavAgentLocation();
        return BlockedAtHeldGoal(FVector2D(Foot.X,Foot.Y),Body.GetCapsuleComponent()->GetScaledCapsuleRadius(),
            FVector2D(Goal.X,Goal.Y),Others);
    }

    // #97: the registered terrain's standing height at an XY (ground, plateau or ramp), where a foot there rests.
    FVector TerrainFoot(const ULDMapRegistry& Registry, double X, double Y)
    {
        FVector Walkable = FVector::ZeroVector;
        if (Registry.ResolveWalkableGround(FVector2D(X, Y), Walkable))
        {
            return Walkable;
        }
        double Z = 0;
        FVector Normal;
        Registry.GetTerrain().Ground(FVector2D(X, Y), Z, Normal);
        return FVector(X, Y, FMath::IsFinite(Z) ? Z : 0.);
    }

    bool VerticalNavPoint(const ANavigationData& Data, const FVector& Foot, double HeightToleranceCm, FVector& Out)
    {
        const auto* Recast=Cast<ARecastNavMesh>(&Data);
        if (!Recast || !FMath::IsFinite(HeightToleranceCm) || HeightToleranceCm<=0) { return false; }
        TArray<FNavLocation> Layers;
        if (!Recast->ProjectPointMulti(Foot,Layers,FVector(.01,.01,HeightToleranceCm),
            Foot.Z-HeightToleranceCm,Foot.Z+HeightToleranceCm)) { return false; }
        double Best=HeightToleranceCm+1.;bool bFound=false;
        for (const auto& Layer:Layers)
        {
            const double Height=FMath::Abs(Layer.Location.Z-Foot.Z);
            if (FVector::DistSquared2D(Layer.Location,Foot)<=UE_KINDA_SMALL_NUMBER
                && Height<=HeightToleranceCm && Height<Best)
            { Out=FVector(Foot.X,Foot.Y,Layer.Location.Z);Best=Height;bFound=true; }
        }
        return bFound;
    }

    bool SameLayerNavPoint(const ANavigationData& Data, const FVector& Foot, double ReachCm, double StepCm, FVector& Out)
    {
        FNavLocation OnMesh;
        if (!(ReachCm > 0) || !(StepCm > 0) || !Data.ProjectPoint(Foot, OnMesh, FVector(ReachCm, ReachCm, StepCm))
            || FVector::DistSquared2D(OnMesh.Location, Foot) > FMath::Square(ReachCm) || FMath::Abs(OnMesh.Location.Z - Foot.Z) > StepCm)
        {
            return false;
        }
        Out = OnMesh.Location;
        return true;
    }

    bool PlanStart(const ULDMapRegistry& Registry, const FLDLegalGround& BodyGround, const FCollisionShape& Capsule,
        FLDLegalGround& Out, ELDWorldQueryFailure& Failure, FString& Error)
    {
        UWorld* World=Registry.GetWorld();
        auto* Nav=World?FNavigationSystem::GetCurrent<UNavigationSystemV1>(World):nullptr;
        const ANavigationData* Data=Nav?Nav->GetDefaultNavDataInstance(FNavigationSystem::DontCreate):nullptr;
        const double Reach=Capsule.GetCapsuleRadius()*2.;
        const double VerticalExtent=FMath::Max<double>(Capsule.GetCapsuleHalfHeight(),
            Registry.WalkableVerticalSpanCm()+Capsule.GetCapsuleHalfHeight());
        const double StepHeight=GetDefault<ALDCharacter>()->GetCharacterMovement()->MaxStepHeight;
        FVector Vertical;
        if (Data && VerticalNavPoint(*Data,BodyGround.SurfaceCm,StepHeight,Vertical))
        {
            Out=BodyGround;Failure=ELDWorldQueryFailure::None;Error.Reset();return true;
        }
        // B01: the body's own layer first; the tall box finds a mesh only when this layer has none within reach.
        FNavLocation OnMesh;
        FVector Layer;
        if (Data && SameLayerNavPoint(*Data,BodyGround.SurfaceCm,Reach,StepHeight,Layer)) { OnMesh.Location=Layer; }
        else if (!Data || !Nav->ProjectPointToNavigation(BodyGround.SurfaceCm,OnMesh,FVector(Reach,Reach,VerticalExtent),Data))
        {
            Out=BodyGround;
            Failure=ELDWorldQueryFailure::None;
            Error.Reset();
            return true;
        }
        if (FVector::DistSquared2D(OnMesh.Location,BodyGround.SurfaceCm)<=UE_KINDA_SMALL_NUMBER
            || FVector::DistSquared2D(OnMesh.Location,BodyGround.SurfaceCm)>FMath::Square(Reach))
        {
            Out=BodyGround;
            Failure=ELDWorldQueryFailure::None;
            Error.Reset();
            return true;
        }
        // Only the planar start moves: same support id, the terrain's height there, and it must itself be legal ground.
        FLDLegalGround Snapped;
        ELDWorldQueryFailure SnapFailure=ELDWorldQueryFailure::None;
        FString SnapError;
        if (Registry.QueryGround(Registry.Revision(),TerrainFoot(Registry,OnMesh.Location.X,OnMesh.Location.Y),
            Capsule,BodyGround.SurfaceId,Snapped,SnapFailure,SnapError))
        {
            Out=Snapped;
            Failure=ELDWorldQueryFailure::None;
            Error.Reset();
            return true;
        }
        Out=BodyGround;
        Failure=ELDWorldQueryFailure::None;
        Error.Reset();
        return true;
    }

    // The navmesh point nearest an XY. Detour ranks only the first 128 polygons a query box gathers, in tile order, so a
    // map-wide box over a forest-cut navmesh answers with an arbitrary far point. The box grows from the body's width
    // instead; once one finds the navmesh, a last box as wide as that distance keeps any nearer point just past its edge.
    bool NearestNavPoint(UNavigationSystemV1& Nav, const ANavigationData& Data, const FVector& At, double Limit, double HalfHeight,
        FNavLocation& Out)
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDNearestNavPoint);
        for (double Half=FMath::Min(Limit,100.);; Half=FMath::Min(Limit,Half*2))
        {
            if (Nav.ProjectPointToNavigation(At,Out,FVector(Half,Half,HalfHeight),&Data))
            {
                const double Found=FVector::Dist2D(At,Out.Location);
                FNavLocation Nearer;
                if (Found>Half && Nav.ProjectPointToNavigation(At,Nearer,FVector(Found,Found,HalfHeight),&Data)
                    && FVector::Dist2D(At,Nearer.Location)<Found) { Out=Nearer; }
                return true;
            }
            if (Half>=Limit) { return false; }
        }
    }

    bool ProjectableGoalFailure(ELDWorldQueryFailure Failure)
    {
        // Only a clicked point that is not itself a legal, reachable stand: never a stale/missing world or a bad request.
        return Failure==ELDWorldQueryFailure::Blocked || Failure==ELDWorldQueryFailure::NotGrounded
            || Failure==ELDWorldQueryFailure::WrongSurface || Failure==ELDWorldQueryFailure::Unreachable
            || Failure==ELDWorldQueryFailure::IncompletePath;
    }

    bool ProjectGroundGoal(const ULDMapRegistry& Registry, const FLDLegalGround& From, const FVector& Clicked, FName SurfaceId,
        const FCollisionShape& Capsule, FLDCompletePath& OutPath, FLDLegalGround& Out,
        ELDWorldQueryFailure& Failure, FString& Error)
    {
        // Each fallback candidate costs a synchronous path query; the hover cursor probe reaches this too.
        TRACE_CPUPROFILER_EVENT_SCOPE(LDProjectGroundGoal);
        UWorld* World=Registry.GetWorld();
        auto* Nav=World?FNavigationSystem::GetCurrent<UNavigationSystemV1>(World):nullptr;
        const ANavigationData* Data=Nav?Nav->GetDefaultNavDataInstance(FNavigationSystem::DontCreate):nullptr;
        const auto* Layout=Registry.GetGeometry();
        FVector Min, Max;
        if (!Data || !Layout || Layout->Surfaces.IsEmpty() || Clicked.ContainsNaN()
            || !Layout->Surfaces[0].MinCm.ToVector(Min,Error) || !Layout->Surfaces[0].MaxCm.ToVector(Max,Error))
        {
            Failure=ELDWorldQueryFailure::MissingNavigation;
            Error=TEXT("MissingNavigation: no navigation data to project the destination onto.");
            return false;
        }
        // Search at the walkable floor height under the click, across the whole surface, for the nearest navmesh point to
        // the clicked XY (a wall, a building, a tree or a spot too close to an obstacle or border).
        const FVector Flat=TerrainFoot(Registry,Clicked.X,Clicked.Y);
        const double Reach=FMath::Max(Max.X-Min.X,Max.Y-Min.Y);
        const double VerticalExtent=FMath::Max<double>(Capsule.GetCapsuleHalfHeight(),
            Registry.WalkableVerticalSpanCm()+Capsule.GetCapsuleHalfHeight());
        FNavLocation OnMesh;
        if (!NearestNavPoint(*Nav,*Data,Flat,Reach,VerticalExtent,OnMesh))
        {
            Failure=ELDWorldQueryFailure::Unreachable;
            Error=TEXT("Unreachable: no navmesh point near the clicked destination.");
            return false;
        }

        FPathFindingQuery ReachableQuery(&Registry,*Data,From.SurfaceCm,OnMesh.Location);
        ReachableQuery.SetAllowPartialPaths(true);
        const FPathFindingResult Reachable=Nav->FindPathSync(Data->GetConfig(),ReachableQuery);
        if ((!Reachable.IsSuccessful() && !Reachable.IsPartial()) || !Reachable.Path.IsValid()
            || Reachable.Path->GetPathPoints().IsEmpty())
        {
            Failure=ELDWorldQueryFailure::Unreachable;
            Error=TEXT("Unreachable: no reachable route to a navmesh destination.");
            return false;
        }

        TArray<FVector> Candidates;
        if (Reachable.Path->IsPartial())
        {
            for (const FNavPathPoint& Point : Reachable.Path->GetPathPoints()) { Candidates.Add(Point.Location); }
            Candidates.Sort([&Flat](const FVector& A, const FVector& B)
            {
                return FVector::DistSquared2D(A,Flat)<FVector::DistSquared2D(B,Flat);
            });
        }
        else { Candidates.Add(OnMesh.Location); }

        const auto TryCandidate=[&](const FVector& TargetXY)->bool
        {
            TRACE_CPUPROFILER_EVENT_SCOPE(LDProjectGoalCandidate);
            FNavLocation Candidate;
            if (!Nav->ProjectPointToNavigation(TerrainFoot(Registry,TargetXY.X,TargetXY.Y),Candidate,
                FVector(4.,4.,VerticalExtent),Data))
            {
                return false;
            }
            if (!Registry.QueryGround(Registry.Revision(),TerrainFoot(Registry,Candidate.Location.X,Candidate.Location.Y),
                Capsule,SurfaceId,Out,Failure,Error))
            {
                return false;
            }
            FLDCompletePath CandidatePath;
            if (!Registry.QueryCompletePath(Registry.Revision(),From,Out,Capsule,CandidatePath,Failure,Error))
            {
                return false;
            }
            OutPath=MoveTemp(CandidatePath);
            Failure=ELDWorldQueryFailure::None;
            Error.Reset();
            return true;
        };

        // A partial path is confined to the start's connected navmesh. Try its closest points to the click first;
        // each candidate must still pass the same legal-ground and complete-route checks as an ordinary destination.
        for (const FVector& Base : Candidates)
        {
            if (Registry.QueryGround(Registry.Revision(),TerrainFoot(Registry,Base.X,Base.Y),Capsule,SurfaceId,Out,Failure,Error))
            {
                FLDCompletePath DirectPath;
                if (Registry.QueryCompletePath(Registry.Revision(),From,Out,Capsule,DirectPath,Failure,Error))
                {
                    OutPath=MoveTemp(DirectPath);
                    Failure=ELDWorldQueryFailure::None;
                    Error.Reset();
                    return true;
                }
            }
            const FVector Inward=(Base-Flat).GetSafeNormal2D();
            if (!Inward.IsNearlyZero())
            {
                for (const double Step : { 2., 5., 10., 18., 28., 45. })
                {
                    if (TryCandidate(Base+Inward*Step)) { return true; }
                }
            }
            // Corner/border and unbaked-obstacle fallback: search outward toward From first, then radial rings, up to building scale.
            const FVector TowardStart=(From.SurfaceCm-Base).GetSafeNormal2D();
            const double DistToStart=FVector::Dist2D(From.SurfaceCm,Base);
            const FVector RefDir=!Inward.IsNearlyZero() ? Inward : (!TowardStart.IsNearlyZero() ? TowardStart : FVector(1.,0.,0.));
            if (!TowardStart.IsNearlyZero())
            {
                for (double BackStep=60.; BackStep<=FMath::Min(DistToStart,800.); BackStep+=40.)
                {
                    if (TryCandidate(Base+TowardStart*BackStep)) { return true; }
                }
            }
            TArray<FVector,TInlineAllocator<8>> Directions;
            for (int32 DirIdx=0; DirIdx<8; ++DirIdx)
            {
                const double Angle=UE_DOUBLE_TWO_PI*double(DirIdx)/8.;
                Directions.Add(FVector(FMath::Cos(Angle),FMath::Sin(Angle),0.));
            }
            Directions.Sort([&RefDir](const FVector& A, const FVector& B)
            {
                return FVector::DotProduct(A,RefDir)>FVector::DotProduct(B,RefDir);
            });
            for (const double Step : { 12., 25., 45., 90., 145., 220., 340., 500., 700. })
            {
                for (const FVector& Dir : Directions)
                {
                    if (TryCandidate(Base+Dir*Step)) { return true; }
                }
            }
        }
        Failure=ELDWorldQueryFailure::Unreachable;
        Error=TEXT("Unreachable: no legal navmesh destination has a complete route from the current body.");
        return false;
    }

    bool PlanRoute(const ULDMapRegistry& Registry, const FLDLegalGround& BodyGround, const FVector& Goal, FName SurfaceId,
        EGoal GoalKind, const FCollisionShape& Capsule, FLDCompletePath& OutPath, FLDLegalGround& OutGoal,
        ELDWorldQueryFailure& Failure, FString& Error)
    {
        FLDLegalGround From, GoalGround;
        if (!PlanStart(Registry,BodyGround,Capsule,From,Failure,Error)) { return false; }
        if (GoalKind==EGoal::Body)
        {
            return Registry.QueryGround(Registry.Revision(),Goal,Capsule,SurfaceId,GoalGround,Failure,Error)
                && PlanStart(Registry,GoalGround,Capsule,OutGoal,Failure,Error)
                && Registry.QueryCompletePath(Registry.Revision(),From,OutGoal,Capsule,OutPath,Failure,Error);
        }
        if (Registry.QueryGround(Registry.Revision(),Goal,Capsule,SurfaceId,GoalGround,Failure,Error)
            && Registry.QueryCompletePath(Registry.Revision(),From,GoalGround,Capsule,OutPath,Failure,Error))
        {
            OutGoal=GoalGround;
            return true;
        }
        if (!ProjectableGoalFailure(Failure)) { return false; }
        const FString Strict=Error;
        if (!ProjectGroundGoal(Registry,From,Goal,SurfaceId,Capsule,OutPath,GoalGround,Failure,Error))
        {
            Error=TEXT("Destination projection failed (")+Error+TEXT("); clicked point: ")+Strict;
            return false;
        }
        OutGoal=GoalGround;
        return true;
    }
}
