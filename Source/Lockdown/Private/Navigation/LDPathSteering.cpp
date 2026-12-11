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
#include "Combat/LDCombatBagBlocker.h"
#include "Vision/LDWorldViewRelay.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace LDPathSteering
{
    static bool TraceLocalFloor(const ULDMapRegistry& Registry, const FVector& Foot, double Step, FHitResult& Hit)
    {
        // A bypass follows the character's current layer, even under a bridge, canopy, or roof.
        const FVector Rise(0., 0., Step);
        return Registry.TraceGround(Foot + Rise, Foot - Rise, Hit);
    }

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

    namespace CreationRoute
    {
        // The parameter at which segment A-B enters the box of half extents (Long, Wide) in the creation's own plan frame.
        bool Enters(const FVector2D& A, const FVector2D& B, double Long, double Wide, double& OutT)
        {
            double Enter = 0., Leave = 1.;
            const FVector2D D = B - A;
            const double Lo[2] = {-Long, -Wide}, Hi[2] = {Long, Wide};
            for (int32 Axis = 0; Axis < 2; ++Axis)
            {
                const double From = Axis == 0 ? A.X : A.Y, Step = Axis == 0 ? D.X : D.Y;
                if (FMath::Abs(Step) < UE_SMALL_NUMBER)
                {
                    if (From <= Lo[Axis] || From >= Hi[Axis]) { return false; }
                    continue;
                }
                double T0 = (Lo[Axis] - From) / Step, T1 = (Hi[Axis] - From) / Step;
                if (T0 > T1) { Swap(T0, T1); }
                Enter = FMath::Max(Enter, T0);
                Leave = FMath::Min(Leave, T1);
                if (Enter >= Leave) { return false; }
            }
            OutT = Enter;
            return true;
        }

        // A point just inside a creation's box (a body pressed against it, a waypoint beside it) put on the box's nearest face.
        FVector2D Outside(const FVector2D& P, double Long, double Wide)
        {
            const double ByX = Long - FMath::Abs(P.X), ByY = Wide - FMath::Abs(P.Y);
            if (ByX <= 0. || ByY <= 0.) { return P; }
            return ByY <= ByX ? FVector2D(P.X, (P.Y >= 0. ? 1. : -1.) * (Wide + 1.)) : FVector2D((P.X >= 0. ? 1. : -1.) * (Long + 1.), P.Y);
        }

        void Collect(UWorld& World, TArray<FLDCreationFootprint>& Out)
        {
            for (TActorIterator<ALDCombatBagBlocker> It(&World); It; ++It)
            {
                if (It->GetActorEnableCollision()) { Out.Add(It->Footprint()); }
            }
            for (TActorIterator<ALDObservedProjectileProxy> It(&World); It; ++It)
            {
                FLDCreationFootprint Print;
                if (It->CollidesLocally() && It->ReadFootprint(Print)) { Out.Add(Print); }
            }
        }
    }

    bool RouteAroundCreations(TArray<FVector>& Path, int32 Index, const ACharacter& Body)
    {
        UWorld* World = Body.GetWorld();
        const auto* Capsule = Body.GetCapsuleComponent();
        const auto* Move = Body.GetCharacterMovement();
        const auto* Registry = World ? World->GetSubsystem<ULDMapRegistry>() : nullptr;
        if (!Path.IsValidIndex(Index) || !World || !Capsule || !Move) { return false; }
        TArray<FLDCreationFootprint> Prints;
        CreationRoute::Collect(*World, Prints);
        if (Prints.IsEmpty()) { return false; }
        const FVector Foot = Body.GetNavAgentLocation(), Goal = Path[Index];
        const double Radius = Capsule->GetScaledCapsuleRadius();
        // The first creation the walk to the waypoint runs into, on this level; every creation of this level the body is not
        // inside and the waypoint is not on bounds the detour's legs too. A body pressed against a creation or a waypoint
        // beside one (a target standing behind a wall) counts from the face it is at: only being inside it (a wall raised on
        // the body, which walks out of it) leaves it out.
        const double Deep = Radius * .5;
        const FLDCreationFootprint* Hit = nullptr;
        TArray<const FLDCreationFootprint*, TInlineAllocator<8>> Near;
        double First = 2.;
        for (const FLDCreationFootprint& Print : Prints)
        {
            const FVector2D U = Print.Along, N(-U.Y, U.X), C(Print.Centre);
            const auto Plan = [&](const FVector& At) { const FVector2D Off = FVector2D(At) - C; return FVector2D(FVector2D::DotProduct(Off, U), FVector2D::DotProduct(Off, N)); };
            const double Long = Print.HalfLengthCm + Radius, Wide = Print.HalfWidthCm + Radius;
            double T = 0.;
            if (Print.Holds(Foot, Deep) || Print.Holds(Goal, Deep)
                || (FMath::Abs(Print.Centre.Z - Foot.Z) > 300. && FMath::Abs(Print.Centre.Z - Goal.Z) > 300.))
            { continue; }
            Near.Add(&Print);
            if (!CreationRoute::Enters(CreationRoute::Outside(Plan(Foot), Long, Wide), CreationRoute::Outside(Plan(Goal), Long, Wide), Long, Wide, T)
                || T >= First)
            { continue; }
            First = T;
            Hit = &Print;
        }
        if (!Hit) { return false; }
        const FVector2D U = Hit->Along, N(-U.Y, U.X), C(Hit->Centre);
        const double Long = Hit->HalfLengthCm + Radius, Wide = Hit->HalfWidthCm + Radius;
        const auto Plan = [&](const FVector& At) { const FVector2D Off = FVector2D(At) - C; return FVector2D(FVector2D::DotProduct(Off, U), FVector2D::DotProduct(Off, N)); };
        const auto Corner = [&](double End, double Side)
        { return FVector2D(End * (Long + CreationClearanceCm), Side * (Wide + CreationClearanceCm)); };
        const auto World2D = [&](const FVector2D& Local) { return C + U * Local.X + N * Local.Y; };
        // A leg (in Hit's plan frame) that runs into no other creation either; the body's start and the waypoint count from the
        // face of one they press against, as for Hit.
        const auto ClearOfOthers = [&](const FVector2D& A, const FVector2D& B, bool bAIsFoot, bool bBIsGoal)
        {
            const FVector2D WA = World2D(A), WB = World2D(B);
            for (const FLDCreationFootprint* Other : Near)
            {
                if (Other == Hit) { continue; }
                const FVector2D OU = Other->Along, ON(-OU.Y, OU.X), OC(Other->Centre);
                const auto Local = [&](const FVector2D& P) { const FVector2D Off = P - OC; return FVector2D(FVector2D::DotProduct(Off, OU), FVector2D::DotProduct(Off, ON)); };
                const double OLong = Other->HalfLengthCm + Radius, OWide = Other->HalfWidthCm + Radius;
                FVector2D LA = Local(WA), LB = Local(WB);
                if (bAIsFoot) { LA = CreationRoute::Outside(LA, OLong, OWide); }
                if (bBIsGoal) { LB = CreationRoute::Outside(LB, OLong, OWide); }
                double T = 0.;
                if (CreationRoute::Enters(LA, LB, OLong, OWide, T)) { return false; }
            }
            return true;
        };
        // Round one end, round one end to the far side, or along one side past both ends: every candidate whose legs all
        // stay clear of the creation (and of every other near it), shortest first.
        struct FRoute { TArray<FVector2D, TInlineAllocator<2>> Corners; double Length = 0.; };
        TArray<FRoute, TInlineAllocator<12>> Routes;
        const FVector2D From = CreationRoute::Outside(Plan(Foot), Long, Wide), To = CreationRoute::Outside(Plan(Goal), Long, Wide);
        for (const double End : {-1., 1.})
        {
            for (const double Side : {-1., 1.})
            {
                for (int32 Kind = 0; Kind < 3; ++Kind)
                {
                    FRoute Route;
                    Route.Corners.Add(Corner(End, Side));
                    if (Kind == 1) { Route.Corners.Add(Corner(End, -Side)); }
                    if (Kind == 2) { Route.Corners.Add(Corner(-End, Side)); }
                    FVector2D Last = From;
                    bool bClear = true;
                    double Ignored = 0.;
                    for (int32 Leg = 0; Leg <= Route.Corners.Num() && bClear; ++Leg)
                    {
                        const FVector2D Next = Leg < Route.Corners.Num() ? Route.Corners[Leg] : To;
                        bClear = !CreationRoute::Enters(Last, Next, Long, Wide, Ignored)
                            && ClearOfOthers(Last, Next, Leg == 0, Leg == Route.Corners.Num());
                        Route.Length += FVector2D::Distance(Last, Next);
                        Last = Next;
                    }
                    if (bClear) { Routes.Add(MoveTemp(Route)); }
                }
            }
        }
        Routes.Sort([](const FRoute& Left, const FRoute& Right) { return Left.Length < Right.Length; });
        // The full body width, kept off the floor as the detour's sweeps are; a corner needs walkable ground of its own.
        FCollisionQueryParams Query = LDNativeGround::Query(*World);
        Query.AddIgnoredActor(&Body);
        const FVector Height(0., 0., Capsule->GetScaledCapsuleHalfHeight());
        const FCollisionShape Shape = FCollisionShape::MakeCapsule(float(FMath::Max(1., Radius - DetourContactSkinCm)),
            float(FMath::Max(1., Capsule->GetScaledCapsuleHalfHeight() - DetourContactSkinCm)));
        // A leg may rise as steeply as the body walks (its walkable floor angle) or by a step.
        const double WalkableZ = FMath::Max(double(Move->GetWalkableFloorZ()), .01);
        const double MaxRise = FMath::Sqrt(FMath::Max(0., 1. - WalkableZ * WalkableZ)) / WalkableZ;
        for (const FRoute& Route : Routes)
        {
            TArray<FVector, TInlineAllocator<2>> Points;
            FVector Last = Foot;
            // A leg is good when the thinned body sweeps through it and the floor holds under it all the way.
            const auto LegClear = [&](const FVector& From, const FVector& To)
            {
                FHitResult Blocked;
                if (LDNativeGround::Sweep(*World, Blocked, From + Height, To + Height, Shape, Query)) { return false; }
                const int32 Steps = FMath::Clamp(FMath::CeilToInt(FVector::Dist2D(From, To) / Radius), 1, 8);
                for (int32 Step = 1; Step <= Steps && Registry; ++Step)
                {
                    FHitResult Support;
                    if (!TraceLocalFloor(*Registry, FMath::Lerp(From, To, double(Step) / Steps), Move->MaxStepHeight * 2., Support)) { return false; }
                }
                return true;
            };
            bool bGood = true;
            for (const FVector2D& Local : Route.Corners)
            {
                const FVector2D Flat = C + U * Local.X + N * Local.Y;
                FVector Ground;
                if (!LDCreationGround::GroundNear(*World, FVector(Flat, FMath::Lerp(Foot.Z, Goal.Z, .5)), Ground)
                    || FMath::Abs(Ground.Z - Last.Z) > FMath::Max(Move->MaxStepHeight, FVector::Dist2D(Ground, Last) * MaxRise)
                    || !LegClear(Last, Ground))
                { bGood = false; break; }
                Points.Add(Ground);
                Last = Ground;
            }
            // The last corner must reach the waypoint too, or the other end of the creation is tried.
            if (!bGood || FMath::Abs(Goal.Z - Last.Z) > FMath::Max(Move->MaxStepHeight, FVector::Dist2D(Goal, Last) * MaxRise)
                || !LegClear(Last, Goal))
            { continue; }
            // From where the body stands, so the first corner is approached (not passed) along its own leg.
            Points.Insert(Foot, 0);
            Path.Insert(Points.GetData(), Points.Num(), Index);
            return true;
        }
        return false;
    }

    bool TryBlockerDetour(TArray<FVector>& Path, int32& Index, const ACharacter& Body)
    {
        if (RouteAroundCreations(Path, Index, Body)) { return true; }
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
        // The native movement leaves a body pressed into another one a fraction of a centimetre deep, so the full capsule
        // starts every sweep inside it: the sweeps use a capsule a contact skin thinner, which sees that body ahead of it and
        // lets a leg leading away from it pass.
        const FCollisionShape Shape = FCollisionShape::MakeCapsule(float(FMath::Max(1., Radius - DetourContactSkinCm)),
            float(FMath::Max(1., Capsule->GetScaledCapsuleHalfHeight() - DetourContactSkinCm)));
        FCollisionQueryParams Query = LDNativeGround::Query(*World);
        Query.AddIgnoredActor(&Body);

        // A standing body (an idle camp member on the route) blocks like a prop: the navmesh path does not go round bodies.
        const FCollisionObjectQueryParams Bodies(ECC_Pawn);
        const auto BodySweep = [&](FHitResult& Hit, const FVector& Start, const FVector& End)
        { return World->SweepSingleByObjectType(Hit, Start + Height, End + Height, FQuat::Identity, Bodies, Shape, Query); };
        const FVector Ahead = Foot + Forward * FMath::Min(Distance, Radius * 3.);
        FHitResult Blocker, BodyBlocker;
        const bool bStatic = LDNativeGround::Sweep(*World, Blocker, Foot + Height, Ahead + Height, Shape, Query) && !Move->IsWalkable(Blocker);
        // A body already pressed into this one (two camp members shoving each other) starts the sweep inside it: that body is
        // the blocker, right at the contact, and the departure leg leaves it (it may still overlap where the leg starts).
        const bool bBody = BodySweep(BodyBlocker, Foot, Ahead);
        const AActor* Pressed = bBody && BodyBlocker.bStartPenetrating ? BodyBlocker.GetActor() : nullptr;
        if (Pressed) { BodyBlocker.Distance = 0.f; }
        if (!bStatic && !bBody) { return false; }
        const bool bBodyBlocks = bBody && (!bStatic || BodyBlocker.Distance < Blocker.Distance);
        if (bBodyBlocks) { Blocker = BodyBlocker; }
        // The route resumes past the blocker: a thin prop needs a few radii, a body its own width beyond the contact too.
        const auto* Other = bBodyBlocks ? Cast<UCapsuleComponent>(Blocker.GetComponent()) : nullptr;
        const double Past = Other ? 2. * (Radius + Other->GetScaledCapsuleRadius()) + Radius : Radius * 4.;
        const double Advance = FMath::Min(Distance, Blocker.Distance + Past);
        const FVector Rejoin = Foot + Forward * Advance;
        // The departure leg starts in contact and takes the thinner capsule. Past props, which never give way, every later leg
        // must fit the body's whole width (keeping the same lift off the floor, which the floor traces below follow); other
        // bodies are pressed against as on the departure leg.
        const FCollisionShape Whole = FCollisionShape::MakeCapsule(float(Radius), Shape.GetCapsuleHalfHeight());
        const auto Clear = [&](const FVector& Start, const FVector& End, bool bDeparture)
        {
            FHitResult Hit;
            FCollisionQueryParams Leaving = Query;
            if (bDeparture && Pressed) { Leaving.AddIgnoredActor(Pressed); }
            if (LDNativeGround::Sweep(*World, Hit, Start + Height, End + Height, bDeparture ? Shape : Whole, Query)
                || World->SweepSingleByObjectType(Hit, Start + Height, End + Height, FQuat::Identity, Bodies, Shape, Leaving))
            { return false; }
            const int32 Steps = FMath::Max(1, FMath::CeilToInt(FVector::Dist2D(Start, End) / Radius));
            for (int32 Step = 1; Step <= Steps; ++Step)
            {
                const FVector Location = FMath::Lerp(Start, End, double(Step) / Steps);
                FHitResult Support;
                if (!TraceLocalFloor(*Registry, Location, Move->MaxStepHeight, Support)) { return false; }
            }
            return true;
        };

        // Try short, swept paths on either side of the prop. The original route resumes beyond it. A body wedged between two
        // blockers first backs off them.
        for (const double Back : {.25, 2.})
        for (const double Width : {1.5, 2.5, 3.5})
        {
            for (const double Side : {-1., 1.})
            {
                const FVector Offset = Left * (Side * Radius * Width);
                const FVector Entry = Foot + Offset - Forward * (Radius * Back);
                const FVector Exit = Rejoin + Offset;
                if (Clear(Foot, Entry, true) && Clear(Entry, Exit, false) && Clear(Exit, Rejoin, false))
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

        UWorld& World = *Body.GetWorld();
        auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
        const auto* Data = Nav ? Nav->GetDefaultNavDataInstance(FNavigationSystem::DontCreate) : nullptr;
        if (!Data) { return false; }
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

                FHitResult Ground;
                FLDLegalGround Landing;
                ELDWorldQueryFailure Failure;
                FString Error;
                FVector OnMesh;
                if (!TraceLocalFloor(Registry, Foot + Offset, Move->MaxStepHeight, Ground)
                    || !VerticalNavPoint(*Data, Ground.ImpactPoint, Move->MaxStepHeight, OnMesh)
                    || !Registry.QueryGround(Registry.Revision(), Ground.ImpactPoint, Shape, Surface, Landing, Failure, Error)) { continue; }
                const FVector Standing = LDSpawnPlacement::StandingOrigin(Landing);
                if (Standing.Z > Across.Z + UCharacterMovementComponent::MAX_FLOOR_DIST
                    || LDNativeGround::Sweep(World, Hit, Across, Standing, Shape, Query)) { continue; }

                // The real movement uses CMC and needs ground for the entire walk off the prop.
                const int32 Samples = FMath::CeilToInt(Offset.Size2D() / (Radius * .5));
                bool bContinuousGround = true;
                for (int32 Sample = 0; Sample < Samples; ++Sample)
                {
                    const FVector XY = Foot + Offset * (double(Sample) / Samples);
                    if (!TraceLocalFloor(Registry, XY, Move->MaxStepHeight, Ground))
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
        const double StepHeight=GetDefault<ALDCharacter>()->GetCharacterMovement()->MaxStepHeight;
        FVector NavPoint;
        FHitResult Support;
        if (!Data || VerticalNavPoint(*Data,BodyGround.SurfaceCm,StepHeight,NavPoint)
            || !SameLayerNavPoint(*Data,BodyGround.SurfaceCm,Reach,StepHeight,NavPoint)
            || !TraceLocalFloor(Registry,NavPoint,StepHeight,Support))
        {
            Out=BodyGround;
            Failure=ELDWorldQueryFailure::None;
            Error.Reset();
            return true;
        }
        // Use the support next to this body on the selected navigation layer.
        FLDLegalGround Snapped;
        ELDWorldQueryFailure SnapFailure=ELDWorldQueryFailure::None;
        FString SnapError;
        if (Registry.QueryGround(Registry.Revision(),Support.ImpactPoint,Capsule,BodyGround.SurfaceId,Snapped,SnapFailure,SnapError))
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
            || Failure==ELDWorldQueryFailure::IncompletePath || Failure==ELDWorldQueryFailure::SearchLimit;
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
        // A blocked ground click stays on that walkable layer. The world-high trace only resolves requests
        // that contain no nearby floor, such as a click on the face of a building.
        const double StepHeight=GetDefault<ALDCharacter>()->GetCharacterMovement()->MaxStepHeight;
        FHitResult ClickFloor;
        const bool bClickedFloor = TraceLocalFloor(Registry,Clicked,StepHeight,ClickFloor);
        const FVector Flat = bClickedFloor ? ClickFloor.ImpactPoint : TerrainFoot(Registry,Clicked.X,Clicked.Y);
        const double Reach=FMath::Max(Max.X-Min.X,Max.Y-Min.Y);
        FNavLocation OnMesh;
        if (!NearestNavPoint(*Nav,*Data,Flat,Reach,StepHeight,OnMesh))
        {
            Failure=ELDWorldQueryFailure::Unreachable;
            Error=TEXT("Unreachable: no navmesh point near the clicked destination.");
            return false;
        }

        FVector NavFrom = From.SurfaceCm;
        VerticalNavPoint(*Data,From.SurfaceCm,StepHeight,NavFrom);
        FPathFindingQuery ReachableQuery(&Registry,*Data,NavFrom,OnMesh.Location);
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

        const auto TryCandidate = [&](const FVector& Target) -> bool
        {
            TRACE_CPUPROFILER_EVENT_SCOPE(LDProjectGoalCandidate);
            FVector NavPoint;
            FHitResult Ground;
            if (!SameLayerNavPoint(*Data,Target,4.,StepHeight,NavPoint)
                || !TraceLocalFloor(Registry,NavPoint,StepHeight,Ground)
                || !Registry.QueryGround(Registry.Revision(),Ground.ImpactPoint,Capsule,SurfaceId,Out,Failure,Error))
            {
                return false;
            }
            return Registry.QueryCompletePath(Registry.Revision(),From,Out,Capsule,OutPath,Failure,Error);
        };

        // A partial path is confined to the start's connected navmesh. Try its closest points to the click first;
        // each candidate must still pass the same legal-ground and complete-route checks as an ordinary destination.
        for (const FVector& Base : Candidates)
        {
            if (TryCandidate(Base)) { return true; }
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
