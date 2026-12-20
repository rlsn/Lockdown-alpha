#include "UI/LDMinimap.h"
#include "UI/LDMinimapBeats.h"
#include "UI/LDFxPaint.h"
#include "UI/LDHUDFx.h"
#include "UI/LDUIPaint.h"
#include "World/LDFieldPacing.h"
#include "Framework/LDMatchTimeline.h"
#include "UI/LDMinimapRaster.h"
#include "UI/LDHUD.h"
#include "UI/LDBuildRingPaint.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDUIFonts.h"
#include "Core/LDLog.h"
#include "UI/LDHUDModel.h"
#include "UI/LDTerms.h"
#include "UI/LDUIInks.h"
#include "Framework/LDPlayerController.h"
#include "Character/LDCharacter.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameState.h"
#include "Framework/LDShowdownSettings.h"
#include "World/LDCaptureMarker.h"
#include "World/LDLayoutPoint.h"
#include "EngineUtils.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Development/LDCampGrowth.h"
#include "Development/LDDemoContentCatalog.h"
#include "Vision/LDWorldViewRelay.h"
#include "Navigation/LDNavigationComponent.h"
#include "Region/LDMapRegistry.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "Region/LDMapGeometry.h"
#include "World/LDNativeGround.h"
#include "Core/LDGroundQueries.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/BodyInstance.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Camera/PlayerCameraManager.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/Clipping.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "Components/CapsuleComponent.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/Level.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Math/OrthoMatrix.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"
#include "Widgets/SLeafWidget.h"
#include "UObject/StrongObjectPtr.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

// Registered public geometry and its raster, plus the owner's current coverage upload; no units or remembered marks.
// World shapes resolve per revision; the north-up raster rebuilds only for world/layout changes, not a turn at fixed scale.
struct FLDMinimapStatic
{
    enum class EArea : uint8 { SightOnlyBlocker, FullBlocker, LowBlocker, Ramp, CaptureZone, DormZone };
    enum class ESite : uint8 { Capture, LowCamp, HighCamp, Dorm, BossWaypoint, EliteCamp, AncientCamp, MidCamp, UpperCamp };
    // D27: the approved leader circle radius, read with the static map.
    double LeaderRadiusCm=0;
    struct FArea { EArea Style=EArea::FullBlocker; TArray<FVector2D> Cm; };
    struct FRampChevron { FVector2D LowMidCm=FVector2D::ZeroVector, HighMidCm=FVector2D::ZeroVector; double WidthCm=0.; };
    struct FSite { ESite Kind=ESite::Capture; FVector2D Cm=FVector2D::ZeroVector; FName CampId; };
    struct FRun { FVector2f Position=FVector2f::ZeroVector; FVector2f Extent=FVector2f::ZeroVector; FLinearColor Color=FLinearColor::White; };
    struct FOutline { TArray<FVector2f> Points; FLinearColor Color=FLinearColor::White; bool bDashed=false; };
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FString ContentError;
    bool bContentTried=false,bGroundLogged=false,bResolved=false,bValid=false;
    FLDWorldRevision World;
    // Areas are clipped to the registered ground. The map shows one region at a time, the one the owner is in: the field
    // (Field, where the final also runs) or the #198 rest room (Rest); Rest is invalid when the world has none.
    // Each is the box of its anchors grown by the drawn areas nearest them (see MinimapResolveStatic), kept to the ground.
    TArray<FArea> Areas;
    TArray<FRampChevron> RampChevrons;
    TArray<FSite> Sites;
    // D26 (#79): the Boss's first public patrol point (lowest id), where it appears; unset without one.
    TOptional<FVector2D> BossAppearCm;
    FString BossAppearId;
    FBox2D Field=FBox2D(ForceInit);
    FBox2D Rest=FBox2D(ForceInit);
    struct FMapImage
    {
        FBox2D Region;
        TStrongObjectPtr<UTextureRenderTarget2D> Texture;
        FSlateBrush Brush;
    };
    TArray<FMapImage> MapImages;
    // Transparent public zone overlays above the level artwork.
    FBox2D ResolvedGround=FBox2D(ForceInit);
    LDMinimapRaster::FStaticKey RasterKey;
    TStrongObjectPtr<UTextureRenderTarget2D> Raster;
    FSlateBrush RasterBrush;
    TStrongObjectPtr<UTexture2D> Coverage;
    FSlateBrush CoverageBrush;
    LDMinimapRaster::FCoverageKey CoverageKey;
    // Camp-member triangle around its centre, independent of the widget size.
    TArray<FRun> MemberShadow,MemberBody;
};

LDMinimap::FView LDMinimap::MakeView(ELDMinimapOrientation Mode,const FBox2D& Fit,const FVector2D& FrameSize,double CameraYawDeg,bool bHasBody,double BodyYawDeg)
{
    FView View;
    const FVector2D Span=Fit.GetSize();
    if(!Fit.bIsValid||Span.ContainsNaN()||FrameSize.ContainsNaN()||!(Span.X>0.)||!(Span.Y>0.)||!(FrameSize.X>0.)||!(FrameSize.Y>0.)){return View;}
    View.Mode=Mode==ELDMinimapOrientation::North?ELDMinimapOrientation::North
        :Mode==ELDMinimapOrientation::Facing&&bHasBody?ELDMinimapOrientation::Facing:ELDMinimapOrientation::Camera;
    if(View.Mode!=ELDMinimapOrientation::North)
    {
        const double Yaw=View.Mode==ELDMinimapOrientation::Facing?BodyYawDeg:CameraYawDeg;
        if(!FMath::IsFinite(Yaw)){return FView();}
        const double Radians=FMath::DegreesToRadians(Yaw);
        View.Forward=FVector2D(FMath::Cos(Radians),FMath::Sin(Radians));View.Right=FVector2D(-View.Forward.Y,View.Forward.X);
    }
    View.Centre=Fit.GetCenter();View.FrameSize=FrameSize;
    const double Margin=FMath::Min(EdgeMargin,.25*FMath::Min(FrameSize.X,FrameSize.Y));const FVector2D Room=FrameSize-FVector2D(2.*Margin);
    // Facing fits the circumscribed circle; the others fit the rotated box's bounds, whose extent along a frame axis is
    // the box span projected onto that axis's ground direction.
    View.Scale=View.Mode==ELDMinimapOrientation::Facing?FMath::Min(Room.X,Room.Y)/Span.Size()
        :FMath::Min(Room.X/(Span.X*FMath::Abs(View.Right.X)+Span.Y*FMath::Abs(View.Right.Y)),Room.Y/(Span.X*FMath::Abs(View.Forward.X)+Span.Y*FMath::Abs(View.Forward.Y)));
    if(!FMath::IsFinite(View.Scale)||View.Scale<=0.){return FView();}
    return View;
}
bool LDMinimap::OnGround(const FView& View,const FVector2D& Local,const FBox2D& Ground)
{
    if(!View.IsValid()||!Ground.bIsValid){return false;}
    const FVector World=ToWorld(View,Local);
    return World.X>=Ground.Min.X&&World.X<=Ground.Max.X&&World.Y>=Ground.Min.Y&&World.Y<=Ground.Max.Y;
}
FVector2D LDMinimap::ToFrame(const FView& View,const FVector& World)
{
    const FVector2D Offset(World.X-View.Centre.X,World.Y-View.Centre.Y);
    return View.FrameSize*.5+FVector2D(FVector2D::DotProduct(Offset,View.Right),-FVector2D::DotProduct(Offset,View.Forward))*View.Scale;
}
FVector LDMinimap::ToWorld(const FView& View,const FVector2D& Local)
{
    if(!View.IsValid()){return FVector(View.Centre.X,View.Centre.Y,0.);}
    const FVector2D Along=(Local-View.FrameSize*.5)/View.Scale;const FVector2D Offset=View.Right*Along.X-View.Forward*Along.Y;
    return FVector(View.Centre.X+Offset.X,View.Centre.Y+Offset.Y,0.);
}
FVector LDMinimap::ClampToGround(const FVector& World,const FBox2D& Ground)
{
    const FVector2D Span=Ground.GetSize();
    return FVector(FMath::Clamp(World.X,Ground.Min.X,Ground.Min.X+.999999*Span.X),FMath::Clamp(World.Y,Ground.Min.Y,Ground.Min.Y+.999999*Span.Y),0.);
}
TArray<FVector2D> LDMinimap::SpawnBadgeCentres(const FView& View,TConstArrayView<FVector> CandidatesCm)
{
    TArray<FVector2D> Centres;
    if(!View.IsValid()){return Centres;}
    constexpr double Gap=SpawnBadgeRadius*2.+4.;
    for(const FVector& World:CandidatesCm)
    {
        const FVector2D Anchor=ToFrame(View,World);
        const auto Clear=[&Centres](const FVector2D& At)
        {return !Centres.ContainsByPredicate([&At](const FVector2D& Other){return FVector2D::DistSquared(Other,At)<Gap*Gap-.01;});};
        FVector2D Best=Anchor;
        if(!Clear(Anchor))
        {
            double Cost=TNumericLimits<double>::Max();
            for(int32 Ring=1;Ring<=2;++Ring)
            {
                for(int32 Step=0;Step<12;++Step)
                {
                    const FVector2D At=Anchor+FVector2D(Gap*Ring,0.).GetRotated(Step*30.);
                    if(At.X<SpawnBadgeRadius||At.Y<SpawnBadgeRadius||At.X>View.FrameSize.X-SpawnBadgeRadius
                        ||At.Y>View.FrameSize.Y-SpawnBadgeRadius||!Clear(At)){continue;}
                    const double Score=FVector2D::DistSquared(At,View.FrameSize*.5);
                    if(Score<Cost){Cost=Score;Best=At;}
                }
                if(Cost<TNumericLimits<double>::Max()){break;}
            }
        }
        Centres.Add(Best);
    }
    return Centres;
}
int32 LDMinimap::HitSpawnCandidate(const FView& View,const FVector2D& Local,TConstArrayView<FVector> CandidatesCm)
{
    if(!View.IsValid()||Local.ContainsNaN()){return INDEX_NONE;}
    int32 Best=INDEX_NONE;
    double BestDistSq=SpawnBadgeHitRadius*SpawnBadgeHitRadius;
    const auto Centres=SpawnBadgeCentres(View,CandidatesCm);
    for(int32 Index=0;Index<Centres.Num();++Index)
    {
        const FVector2D Spot=Centres[Index];
        const double DistSq=FVector2D::DistSquared(Local,Spot);
        if(DistSq<=BestDistSq){BestDistSq=DistSq;Best=Index;}
    }
    return Best;
}
int32 LDMinimap::HoveredMark(TConstArrayView<FVector2f> Centres,TConstArrayView<float> Radii,const FVector2D& Local,
    TConstArrayView<uint8> Priorities)
{
    int32 Best=INDEX_NONE;double BestDistance=TNumericLimits<double>::Max();uint8 BestPriority=0;
    for(int32 Index=0;Index<Centres.Num()&&Index<Radii.Num();++Index)
    {
        const double Distance=FVector2D::Distance(FVector2D(Centres[Index]),Local);
        const uint8 Priority=Priorities.IsValidIndex(Index)?Priorities[Index]:0;
        if(Distance<=double(Radii[Index])&&(Priority>BestPriority||(Priority==BestPriority&&Distance<=BestDistance)))
        {Best=Index;BestDistance=Distance;BestPriority=Priority;}
    }
    return Best;
}
bool LDMinimap::IntersectCameraPlane(const FVector& Origin,const FVector& Direction,double PlaneZ,FVector& OutHit)
{
    if(Origin.ContainsNaN()||Direction.ContainsNaN()||!FMath::IsFinite(PlaneZ)||!(Direction.Z<-.001)){return false;}
    const double T=(PlaneZ-Origin.Z)/Direction.Z;
    if(!(T>0.)||!FMath::IsFinite(T)){return false;}
    OutHit=Origin+Direction*T;
    return true;
}
LDMinimap::EBlockerOverlay LDMinimap::ClassifyBlocker(bool bBlocksMovement,bool bBlocksSight)
{
    if(!bBlocksMovement){return EBlockerOverlay::None;}
    return bBlocksSight?EBlockerOverlay::FullBlocker:EBlockerOverlay::LowBlocker;
}
namespace
{
TArray<FVector2D> MinimapConvexHull2D(TArray<FVector2D> Pts)
{
    Pts.Sort([](const FVector2D& A,const FVector2D& B){return A.X!=B.X?A.X<B.X:A.Y<B.Y;});
    TArray<FVector2D> Unique;Unique.Reserve(Pts.Num());
    for(const FVector2D& P:Pts)
    {
        if(Unique.IsEmpty()||FVector2D::DistSquared(Unique.Last(),P)>.25){Unique.Add(P);}
    }
    if(Unique.Num()<3){return {};}
    auto Cross=[](const FVector2D& O,const FVector2D& A,const FVector2D& B)
    {return (A.X-O.X)*(B.Y-O.Y)-(A.Y-O.Y)*(B.X-O.X);};
    TArray<FVector2D> Lower,Upper;
    for(const FVector2D& P:Unique)
    {
        while(Lower.Num()>=2&&Cross(Lower[Lower.Num()-2],Lower.Last(),P)<=1e-3){Lower.Pop(EAllowShrinking::No);}
        Lower.Add(P);
    }
    for(int32 I=Unique.Num()-1;I>=0;--I)
    {
        const FVector2D& P=Unique[I];
        while(Upper.Num()>=2&&Cross(Upper[Upper.Num()-2],Upper.Last(),P)<=1e-3){Upper.Pop(EAllowShrinking::No);}
        Upper.Add(P);
    }
    Lower.Pop(EAllowShrinking::No);Upper.Pop(EAllowShrinking::No);
    Lower.Append(Upper);
    return Lower;
}
}
bool LDMinimap::ExtractRampFromConvexVertices(TConstArrayView<FVector> WorldVertices,FRampOverlay& OutRamp)
{
    OutRamp=FRampOverlay();
    TArray<FVector> Pts;Pts.Reserve(WorldVertices.Num());
    for(const FVector& V:WorldVertices)
    {
        if(V.ContainsNaN()){return false;}
        if(!Pts.ContainsByPredicate([&V](const FVector& Existing){return FVector::DistSquared(Existing,V)<=.25;}))
        {
            Pts.Add(V);
        }
    }
    if(Pts.Num()<4){return false;}
    if(Pts.Num()>32)
    {
        TArray<FVector> Reduced;Reduced.Reserve(32);
        for(int32 Az=0;Az<16;++Az)
        {
            const double Yaw=UE_DOUBLE_TWO_PI*double(Az)/16.;
            for(const double ZSign:{.65,-.65})
            {
                const FVector Dir=FVector(FMath::Cos(Yaw),FMath::Sin(Yaw),ZSign).GetSafeNormal();
                int32 BestIdx=0;double BestDot=FVector::DotProduct(Pts[0],Dir);
                for(int32 I=1;I<Pts.Num();++I)
                {
                    const double D=FVector::DotProduct(Pts[I],Dir);
                    if(D>BestDot){BestDot=D;BestIdx=I;}
                }
                if(!Reduced.ContainsByPredicate([&](const FVector& E){return FVector::DistSquared(E,Pts[BestIdx])<=.25;}))
                {
                    Reduced.Add(Pts[BestIdx]);
                }
            }
        }
        Pts=MoveTemp(Reduced);
        if(Pts.Num()<4){return false;}
    }
    FVector Inside=FVector::ZeroVector;
    for(const FVector& P:Pts){Inside+=P;}
    Inside/=double(Pts.Num());

    const double WalkableFloorZ=double(GetDefault<ALDCharacter>()->GetCharacterMovement()->GetWalkableFloorZ());
    double BestArea=0.;
    FVector BestNormal=FVector::ZeroVector;
    TArray<FVector2D> BestHull;
    for(int32 I=0;I<Pts.Num();++I)
    {
        for(int32 J=I+1;J<Pts.Num();++J)
        {
            for(int32 K=J+1;K<Pts.Num();++K)
            {
                const FVector RawCross=FVector::CrossProduct(Pts[J]-Pts[I],Pts[K]-Pts[I]);
                if(RawCross.SizeSquared()<=1.){continue;}
                FVector N=RawCross.GetSafeNormal();
                if(FVector::DotProduct(N,Pts[I]-Inside)<0.){N=-N;}
                // Match LDCharacter walkable floor limit (50 deg) and LDVisionDirector's .9999 flat/slope cutoff.
                if(N.Z<WalkableFloorZ||N.Z>=.9999){continue;}
                bool bOuterFace=true;
                double MinZ=Pts[I].Z,MaxZ=Pts[I].Z;
                TArray<FVector2D> FaceXY;
                for(const FVector& P:Pts)
                {
                    const double SignedDist=FVector::DotProduct(N,P-Pts[I]);
                    if(SignedDist>1.5){bOuterFace=false;break;}
                    if(SignedDist>=-1.5)
                    {
                        FaceXY.Add(FVector2D(P.X,P.Y));
                        MinZ=FMath::Min(MinZ,P.Z);
                        MaxZ=FMath::Max(MaxZ,P.Z);
                    }
                }
                if(!bOuterFace||FaceXY.Num()<3||(MaxZ-MinZ)<15.){continue;}
                TArray<FVector2D> Hull=MinimapConvexHull2D(MoveTemp(FaceXY));
                if(Hull.Num()<3){continue;}
                double Twice=0.;
                for(int32 H=0;H<Hull.Num();++H)
                {
                    const FVector2D& A=Hull[H];const FVector2D& B=Hull[(H+1)%Hull.Num()];
                    Twice+=A.X*B.Y-B.X*A.Y;
                }
                const double Area=FMath::Abs(Twice)*.5;
                if(Area>BestArea&&Area>100.)
                {
                    BestArea=Area;
                    BestNormal=N;
                    BestHull=MoveTemp(Hull);
                }
            }
        }
    }
    if(BestHull.Num()<3){return false;}
    const FVector2D Uphill=FVector2D(-BestNormal.X,-BestNormal.Y).GetSafeNormal();
    if(Uphill.IsNearlyZero()){return false;}
    const FVector2D Side(-Uphill.Y,Uphill.X);
    double MinAlong=TNumericLimits<double>::Max(),MaxAlong=-TNumericLimits<double>::Max();
    double MinSide=TNumericLimits<double>::Max(),MaxSide=-TNumericLimits<double>::Max();
    for(const FVector2D& P:BestHull)
    {
        const double Along=FVector2D::DotProduct(P,Uphill);
        const double Across=FVector2D::DotProduct(P,Side);
        MinAlong=FMath::Min(MinAlong,Along);MaxAlong=FMath::Max(MaxAlong,Along);
        MinSide=FMath::Min(MinSide,Across);MaxSide=FMath::Max(MaxSide,Across);
    }
    if(MaxAlong-MinAlong<10.){return false;}
    const double Band=FMath::Max(5.,(MaxAlong-MinAlong)*.15);
    FVector2D LowSum=FVector2D::ZeroVector,HighSum=FVector2D::ZeroVector;
    int32 LowCount=0,HighCount=0;
    for(const FVector2D& P:BestHull)
    {
        const double Along=FVector2D::DotProduct(P,Uphill);
        if(Along<=MinAlong+Band){LowSum+=P;++LowCount;}
        if(Along>=MaxAlong-Band){HighSum+=P;++HighCount;}
    }
    OutRamp.FootprintCm=MoveTemp(BestHull);
    OutRamp.LowMidCm=LowCount>0?LowSum/double(LowCount):FVector2D::ZeroVector;
    OutRamp.HighMidCm=HighCount>0?HighSum/double(HighCount):FVector2D::ZeroVector;
    OutRamp.WidthCm=FMath::Max(20.,MaxSide-MinSide);
    return FVector2D::DistSquared(OutRamp.LowMidCm,OutRamp.HighMidCm)>=100.;
}
void LDMinimap::CollectSceneRamps(const UWorld& World,TArray<FRampOverlay>& OutRamps)
{
    OutRamps.Reset();
    TArray<const UStaticMeshComponent*> PartsToInspect;
    for(const ULevel* Level:World.GetLevels())
    {
        if(!Level||!Level->bIsVisible){continue;}
        for(const AActor* Actor:Level->Actors)
        {
            if(!IsValid(Actor)||Actor->IsEditorOnly()||Actor==World.GetDefaultBrush()
                ||!Actor->ActorHasTag(LDDemoWorld::TerrainTag)){continue;}
            TInlineComponentArray<UStaticMeshComponent*> MeshParts(Actor);
            for(const UStaticMeshComponent* Part:MeshParts)
            {
                if(Part&&LDNativeGround::IsSupport(*Part)){PartsToInspect.Add(Part);}
            }
        }
    }
    PartsToInspect.Sort([](const UStaticMeshComponent& A,const UStaticMeshComponent& B)
    {return A.GetPathName()<B.GetPathName();});
    for(const UStaticMeshComponent* Part:PartsToInspect)
    {
        const UBodySetup* Body=Part->GetStaticMesh()?Part->GetStaticMesh()->GetBodySetup():nullptr;
        if(!Body){continue;}
        const FTransform& CompTransform=Part->GetComponentTransform();
        for(const FKConvexElem& Convex:Body->AggGeom.ConvexElems)
        {
            const FTransform ElemWorld=Convex.GetTransform()*CompTransform;
            TArray<FVector> WorldPts;WorldPts.Reserve(Convex.VertexData.Num());
            for(const FVector& V:Convex.VertexData){WorldPts.Add(ElemWorld.TransformPosition(V));}
            FRampOverlay Ramp;
            if(ExtractRampFromConvexVertices(WorldPts,Ramp)){OutRamps.Add(MoveTemp(Ramp));}
        }
        for(const FKBoxElem& Box:Body->AggGeom.BoxElems)
        {
            const FTransform ElemWorld=Box.GetTransform()*CompTransform;
            const FVector Half(Box.X*.5,Box.Y*.5,Box.Z*.5);
            TArray<FVector> WorldPts;WorldPts.Reserve(8);
            for(double SX:{-1.,1.})
            {
                for(double SY:{-1.,1.})
                {
                    for(double SZ:{-1.,1.})
                    {
                        WorldPts.Add(ElemWorld.TransformPosition(FVector(Half.X*SX,Half.Y*SY,Half.Z*SZ)));
                    }
                }
            }
            FRampOverlay Ramp;
            if(ExtractRampFromConvexVertices(WorldPts,Ramp)){OutRamps.Add(MoveTemp(Ramp));}
        }
    }
}
bool LDMinimap::FitRegions(TConstArrayView<FBox2D> Anchors,TConstArrayView<FBox2D> Footprints,const FBox2D& Ground,
    TArray<FBox2D>& Out,FString& Error)
{
    Out.Init(FBox2D(ForceInit),RegionCount);
    if(Anchors.Num()!=RegionCount||!Ground.bIsValid){Error=TEXT("Minimap regions need one anchor box per region and a ground.");return false;}
    // The part of A inside B; invalid when they share no area.
    const auto Overlap=[](const FBox2D& A,const FBox2D& B)
    {
        const FVector2D Min(FMath::Max(A.Min.X,B.Min.X),FMath::Max(A.Min.Y,B.Min.Y)),Max(FMath::Min(A.Max.X,B.Max.X),FMath::Min(A.Max.Y,B.Max.Y));
        return A.bIsValid&&B.bIsValid&&Max.X>Min.X&&Max.Y>Min.Y?FBox2D(Min,Max):FBox2D(ForceInit);
    };
    static const TCHAR* const Names[RegionCount]={TEXT("field"),TEXT("rest room")};
    FBox2D Cells[RegionCount],Boxes[RegionCount];
    for(int32 I=0;I<RegionCount;++I)
    {
        Cells[I]=Ground;Boxes[I]=Anchors[I];
        if(!Anchors[I].bIsValid){continue;}
        for(int32 J=0;J<RegionCount;++J)
        {
            if(J==I||!Anchors[J].bIsValid){continue;}
            const FBox2D& Own=Anchors[I];const FBox2D& Other=Anchors[J];
            const double GapX=FMath::Max(Other.Min.X-Own.Max.X,Own.Min.X-Other.Max.X),GapY=FMath::Max(Other.Min.Y-Own.Max.Y,Own.Min.Y-Other.Max.Y);
            if(GapX<=0.&&GapY<=0.)
            {Error=FString::Printf(TEXT("The %s and the %s overlap on the minimap; their anchors are too close to tell apart."),Names[I],Names[J]);return false;}
            const int32 Axis=GapX>=GapY?0:1;
            if(Other.Min[Axis]>Own.Max[Axis]){Cells[I].Max[Axis]=FMath::Min(Cells[I].Max[Axis],(Own.Max[Axis]+Other.Min[Axis])*.5);}
            else{Cells[I].Min[Axis]=FMath::Max(Cells[I].Min[Axis],(Other.Max[Axis]+Own.Min[Axis])*.5);}
        }
    }
    for(const FBox2D& Footprint:Footprints)
    {
        if(!Footprint.bIsValid){continue;}
        int32 Nearest=INDEX_NONE;double NearestGap=0.;
        for(int32 I=0;I<RegionCount;++I)
        {
            if(!Anchors[I].bIsValid){continue;}
            const FBox2D& Own=Anchors[I];
            const double Gap=FMath::Max3(0.,FMath::Max(Own.Min.X-Footprint.Max.X,Footprint.Min.X-Own.Max.X),FMath::Max(Own.Min.Y-Footprint.Max.Y,Footprint.Min.Y-Own.Max.Y));
            if(Gap<=RegionReachCm&&(Nearest==INDEX_NONE||Gap<NearestGap)){Nearest=I;NearestGap=Gap;}
        }
        if(Nearest==INDEX_NONE){continue;}
        const FBox2D Part=Overlap(Overlap(Footprint,Anchors[Nearest].ExpandBy(RegionReachCm)),Cells[Nearest]);
        if(Part.bIsValid){Boxes[Nearest]+=Part;}
    }
    for(int32 I=0;I<RegionCount;++I){Out[I]=Anchors[I].bIsValid?Overlap(Boxes[I],Cells[I]):FBox2D(ForceInit);}
    if(!Out[FieldRegion].bIsValid){Out[FieldRegion]=Ground;}
    Error.Reset();
    return true;
}

FLinearColor LDMinimapPing::Color(ETint Tint)
{
    switch(Tint)
    {
    case ETint::Teal: return LDInk::MapTeal;
    case ETint::Orange: return LDBroadcast::Orange;
    case ETint::Red: return LDBroadcast::LiveRed;
    default: return LDBroadcast::Gold;
    }
}

LDMinimapPing::FWave LDMinimapPing::WaveAt(double Age)
{
    FWave Wave;
    if(!(Age>=0.)||Age>=AlertSeconds){return Wave;}
    Wave.bShown=true;
    Wave.Index=FMath::Clamp(int32(Age/WaveSeconds),0,Waves-1);
    const double Progress=FMath::Clamp((Age-double(Wave.Index)*WaveSeconds)/WaveSeconds,0.,1.);
    Wave.Progress=float(Progress);
    Wave.Radius=float(FMath::Lerp(double(OuterRadius),double(InnerRadius),Progress));
    Wave.Width=float(FMath::Lerp(double(OuterWidth),double(InnerWidth),Progress));
    Wave.Alpha=float(FMath::Min(1.,Progress*8.));
    Wave.Flash=float(FMath::Clamp((Progress-.7)/.3,0.,1.));
    Wave.bDot=FMath::Fmod(Age,BlinkSeconds*2.)<BlinkSeconds;
    return Wave;
}

uint64 LDMinimapPing::EmblemKey(uint64 Serial)
{
    // EKind::Emblem of PublicEvents.
    return uint64(8)<<56|(Serial&((uint64(1)<<56)-1));
}

TArray<LDMinimapPing::FContestEvent> LDMinimapPing::PublicEvents(const FLDPublicMatchView& Match,const FVector* BossAppearCm)
{
    enum class EKind : uint8 { Objective=1, EscortBox, Airdrop, RainDrop, ColdLocker, Boss, Leader, Emblem, Bounty, Potato, Overtime };
    static_assert(uint8(EKind::Emblem)==8,"EmblemKey tags the emblem with EKind::Emblem");
    const auto Tagged=[](EKind Kind,uint64 Id){return uint64(Kind)<<56|(Id&((uint64(1)<<56)-1));};
    TArray<FContestEvent> Out;
    const auto Add=[&Out](uint64 Key,uint32 State,const FVector& Cm,ETint Tint,bool bAlert)
    {FContestEvent& Event=Out.AddDefaulted_GetRef();Event.Key=Key;Event.State=State;Event.Cm=Cm;Event.Tint=Tint;Event.bAlert=bAlert;};
    for(const FLDObjectiveView& Goal:Match.Objectives)
    {
        if(Goal.Kind==ELDObjectiveKind::None){continue;}
        const uint64 Id=uint64(Goal.Serial)<<8|uint64(Goal.Slot);
        const bool bEscort=Goal.Kind==ELDObjectiveKind::Escort;
        Add(Tagged(EKind::Objective,Id),uint32(Goal.Phase),Goal.CentreCm,bEscort?ETint::Teal:Goal.Kind==ELDObjectiveKind::Arena?ETint::Red:ETint::Gold,Goal.IsLive());
        if(bEscort)
        {
            const bool bBox=Goal.Phase==ELDObjectivePhase::Open;
            Add(Tagged(EKind::EscortBox,Id),bBox?1u:0u,Goal.BoxCm,ETint::Gold,bBox);
        }
    }
    const TPair<EKind,const FLDAirdropView*> Drops[]={{EKind::Airdrop,&Match.Airdrop},{EKind::RainDrop,&Match.Daily.RainDrop}};
    for(const TPair<EKind,const FLDAirdropView*>& Drop:Drops)
    {
        const FLDAirdropView& View=*Drop.Value;
        if(View.Phase==ELDAirdropPhase::None){continue;}
        Add(Tagged(Drop.Key,View.Serial),uint32(View.Phase),View.PositionCm,ETint::Orange,
            View.Phase==ELDAirdropPhase::Announced||View.Phase==ELDAirdropPhase::Landed);
    }
    for(const FLDLockerView& Locker:Match.Lockers)
    {
        if(Locker.bCold){Add(Tagged(EKind::ColdLocker,GetTypeHash(Locker.AnchorId)),1u,Locker.PositionCm,ETint::Teal,true);}
    }
    // Its body stays under fog: the alert marks the public point it appears on, never where it walks.
    Add(Tagged(EKind::Boss,0),uint32(Match.Boss.Phase),BossAppearCm?*BossAppearCm:FVector::ZeroVector,ETint::Red,
        BossAppearCm&&Match.Boss.Phase==ELDBossPhase::Alive);
    const TPair<FGuid,FVector> Trending[]={{Match.Leader.Leader,Match.Leader.CircleCentreCm},{Match.Leader.RunnerUp,Match.Leader.RunnerUpCentreCm}};
    for(const TPair<FGuid,FVector>& Named:Trending)
    {
        if(Named.Key.IsValid()){Add(Tagged(EKind::Leader,GetTypeHash(Named.Key)),1u,Named.Value,ETint::Red,true);}
    }
    for(const FLDEmblemView& Emblem:Match.Emblems)
    {
        const bool bCarried=Emblem.Carrier.IsValid();
        // A pickup never pings; a steal (and the own loss in red) is started by the map's own emblem beat, which can tell a
        // drop picked up again at once from a drop (LDMinimapBeats::FEmblemBeat).
        Add(EmblemKey(Emblem.Serial),bCarried?2u:1u,Emblem.PositionCm,ETint::Gold,!bCarried);
    }
    const bool bBounty=Match.Daily.Has(ELDDailyModifier::Bounty);
    if(bBounty||Match.Daily.Has(ELDDailyModifier::HotPotato))
    {
        const FGuid& Marked=bBounty?Match.Daily.Bounty:Match.Daily.PotatoHolder;
        const FLDDailyMarkView* Mark=Marked.IsValid()?Match.Daily.Marks.FindByPredicate([&Marked](const FLDDailyMarkView& Each){return Each.Contender==Marked;}):nullptr;
        if(Mark){Add(Tagged(bBounty?EKind::Bounty:EKind::Potato,bBounty?GetTypeHash(Marked):0u),1u,Mark->PositionCm,bBounty?ETint::Red:ETint::Orange,true);}
    }
    // 终局狂潮: the final's second hotspot rules the whole map; its alert rings the public turf, the final's centre.
    if(Match.Daily.SecondaryActive!=ELDDailyModifier::None&&Match.Showdown.bStarted)
    {Add(Tagged(EKind::Overtime,0),uint32(Match.Daily.SecondaryActive),Match.TurfCentreCm,ETint::Red,true);}
    return Out;
}

void LDMinimapPing::FQueue::Observe(uint32 Match,TConstArrayView<FContestEvent> Events,double Now)
{
    if(Match!=Generation){Reset();Generation=Match;}
    TMap<uint64,uint32> Next;Next.Reserve(Events.Num());
    for(const FContestEvent& Event:Events)
    {
        const uint32* Was=Seen.Find(Event.Key);
        if(bPrimed&&Event.bAlert&&(!Was||*Was!=Event.State))
        {
            if(Active.Num()>=MaxPings){Active.RemoveAt(0);}
            FPing& Ping=Active.AddDefaulted_GetRef();Ping.Cm=Event.Cm;Ping.Tint=Event.Tint;Ping.StartedAt=Now;Ping.Key=Event.Key;
        }
        Next.Add(Event.Key,Event.State);
    }
    Seen=MoveTemp(Next);
    bPrimed=true;
}

void LDMinimapPing::FQueue::Expire(double Now)
{
    Active.RemoveAll([Now](const FPing& Ping){return Now-Ping.StartedAt>=AlertSeconds;});
}

void LDMinimapPing::FQueue::Start(uint64 Key,const FVector& Cm,ETint Tint,double At)
{
    if(Active.Num()>=MaxPings){Active.RemoveAt(0);}
    FPing& Ping=Active.AddDefaulted_GetRef();Ping.Cm=Cm;Ping.Tint=Tint;Ping.StartedAt=At;Ping.Key=Key;
}

void LDMinimapPing::FQueue::Withdraw(uint64 Key)
{
    Active.RemoveAll([Key](const FPing& Ping){return Ping.Key==Key;});
}

void LDMinimapPing::FQueue::Reset()
{
    Active.Reset();Seen.Reset();Generation=0;bPrimed=false;
}

LDMinimapBeats::EBeat LDMinimapPing::HearEmblem(FQueue& Queue,LDMinimapBeats::FEmblemBeat& Beat,const FLDPublicMatchView& Match,
    const FGuid& Self,double Now)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDMinimap_HearEmblem);
    // The one emblem of the final, as the HUD's spine reads it.
    const FLDEmblemView* Emblem=Match.Emblems.Num()==1?&Match.Emblems[0]:nullptr;
    const LDMinimapBeats::EBeat Played=Beat.Observe(Match.Generation,Emblem?Emblem->Serial:0,Emblem?Emblem->Carrier:FGuid(),
        Emblem?Emblem->PositionCm:FVector::ZeroVector,Self,Now);
    if(Played==LDMinimapBeats::EBeat::Handoff&&Emblem)
    {
        const uint64 Key=EmblemKey(Emblem->Serial);
        if(Beat.bCut){Queue.Withdraw(Key);}
        Queue.Start(Key,Emblem->PositionCm,Beat.bOwnLoss?ETint::Red:ETint::Gold,Now+LDMinimapBeats::PingDelay);
    }
    return Played;
}

namespace
{
// Layout uses the registered ground. The coverage overlay maps its padded square-cell bounds separately.
bool MinimapGroundBounds(const UWorld* World,FBox2D& Out)
{
    const auto* Registry=World?World->GetSubsystem<ULDMapRegistry>():nullptr;
    const FLDDemoWorldGeometry* Geometry=Registry&&Registry->Enabled()?Registry->GetGeometry():nullptr;
    FVector Min,Max;FString Error;
    if(!Geometry||Geometry->Surfaces.Num()!=1||!Geometry->Surfaces[0].MinCm.ToVector(Min,Error)||!Geometry->Surfaces[0].MaxCm.ToVector(Max,Error)||Max.X<=Min.X||Max.Y<=Min.Y){return false;}
    Out=FBox2D(FVector2D(Min.X,Min.Y),FVector2D(Max.X,Max.Y));
    return true;
}
// Rounded to half its height, so a square element paints an anti-aliased disc.
const FSlateBrush* MinimapDiscBrush(){static const FSlateRoundedBoxBrush Disc(FLinearColor::White);return &Disc;}
// Even-odd fill as runs one local unit high: Slate has no filled-polygon element. Non-finite or far-off input is skipped.
void MinimapScanRuns(const TArray<FVector2f>& Polygon,TFunctionRef<void(float,float,float)> Emit)
{
    if(Polygon.Num()<3){return;}
    float Top=Polygon[0].Y,Bottom=Polygon[0].Y;
    for(const FVector2f& Vertex:Polygon){if(!FMath::IsFinite(Vertex.X)||!FMath::IsFinite(Vertex.Y)){return;}Top=FMath::Min(Top,Vertex.Y);Bottom=FMath::Max(Bottom,Vertex.Y);}
    if(Top<-1e5f||Bottom>1e5f){return;}
    TArray<float,TInlineAllocator<8>> Cross;
    for(int32 Row=FMath::FloorToInt(Top);Row<Bottom;++Row)
    {
        const float Mid=Row+.5f;Cross.Reset();
        for(int32 I=0,J=Polygon.Num()-1;I<Polygon.Num();J=I++)
        {const FVector2f& From=Polygon[J];const FVector2f& To=Polygon[I];if((From.Y>Mid)!=(To.Y>Mid)){Cross.Add(From.X+(Mid-From.Y)*(To.X-From.X)/(To.Y-From.Y));}}
        Cross.Sort();
        for(int32 K=0;K+1<Cross.Num();K+=2){if(Cross[K+1]>Cross[K]){Emit(Cross[K],float(Row),Cross[K+1]-Cross[K]);}}
    }
}
// Sutherland-Hodgman against the ground, so geometry beyond it never paints outside the map.
TArray<FVector2D> MinimapClipBox(TArray<FVector2D> Polygon,const FBox2D& Box)
{
    for(int32 Edge=0;Edge<4&&Polygon.Num()>=3;++Edge)
    {
        const int32 Component=Edge/2;const double Toward=Edge%2?-1.:1.,Limit=Edge%2?Box.Max[Component]:Box.Min[Component];
        const TArray<FVector2D> Before=MoveTemp(Polygon);Polygon.Reset();
        for(int32 I=0;I<Before.Num();++I)
        {
            const FVector2D& From=Before[I];const FVector2D& To=Before[(I+1)%Before.Num()];
            const double FromSide=Toward*(From[Component]-Limit),ToSide=Toward*(To[Component]-Limit);
            if(FromSide>=0){Polygon.Add(From);}
            if((FromSide>=0)!=(ToSide>=0)){Polygon.Add(From+(To-From)*(FromSide/(FromSide-ToSide)));}
        }
    }
    return Polygon;
}
double MinimapArea(const TArray<FVector2D>& Polygon)
{double Twice=0;for(int32 I=0;I<Polygon.Num();++I){const FVector2D& From=Polygon[I];const FVector2D& To=Polygon[(I+1)%Polygon.Num()];Twice+=From.X*To.Y-To.X*From.Y;}return FMath::Abs(Twice)*.5;}
// One registered world revision, in world cm. Any unresolved item fails the whole layer, because a partial map could pass
// for the approved one. Spawn anchors are never drawn; they only keep the playable area inside the fit.
// The rest room's anchors: everything else, the final's turfs, gates and entries included, belongs to the field.
LDMinimap::ERegion MinimapRegionOf(ELDDemoWorldAnchorKind Kind)
{
    if(Kind==ELDDemoWorldAnchorKind::RestSpawn||Kind==ELDDemoWorldAnchorKind::RestService){return LDMinimap::RestRegion;}
    return LDMinimap::FieldRegion;
}
bool MinimapResolveStatic(FLDMinimapStatic& Cache,const UWorld* World,const FLDDemoWorldGeometry& Geometry,const FLDDemoContentDefinitions& Approved,const FBox2D& Ground,FString& Error)
{
    Cache.Areas.Reset();Cache.RampChevrons.Reset();Cache.Sites.Reset();Cache.Field=FBox2D(ForceInit);Cache.Rest=FBox2D(ForceInit);
    Cache.BossAppearCm.Reset();Cache.BossAppearId.Reset();
    if (World && Geometry.MapId == LDDemoEntry::VFXTestWorldId
        && UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()) == LDDemoEntry::VFXTestMap)
    {
        // Frame the playable test floor, excluding distant effect showcases in the same package.
        TArray<FVector> Feet;
        for (const FLDDemoWorldAnchor& Anchor : Geometry.Anchors)
        {
            if (Anchor.Kind != ELDDemoWorldAnchorKind::Spawn) { continue; }
            FVector Foot;
            if (!Anchor.PositionCm.ToVector(Foot, Error)) { return false; }
            Feet.Add(Foot);
        }
        FBox2D Navigation(ForceInit);
        for (const ULevel* Level : World->GetLevels())
        {
            if (!Level || !Level->bIsVisible) { continue; }
            for (const AActor* Actor : Level->Actors)
            {
                const auto* Volume = Cast<ANavMeshBoundsVolume>(Actor);
                if (!IsValid(Volume)) { continue; }
                const FBox Bounds = Volume->GetComponentsBoundingBox(true);
                if (Bounds.IsValid && Feet.ContainsByPredicate([&Bounds](const FVector& Foot) { return Bounds.IsInsideOrOn(Foot); }))
                { Navigation += FBox2D(FVector2D(Bounds.Min), FVector2D(Bounds.Max)); }
            }
        }
        Cache.Field = Ground;
        if (Navigation.bIsValid && Ground.Intersect(Navigation))
        {
            Cache.Field = FBox2D(FVector2D(FMath::Max(Ground.Min.X, Navigation.Min.X), FMath::Max(Ground.Min.Y, Navigation.Min.Y)), FVector2D(FMath::Min(Ground.Max.X, Navigation.Max.X), FMath::Min(Ground.Max.Y, Navigation.Max.Y)));
        }
        // Only the scene artwork and live observed units are rendered here.
        Error.Reset();
        return true;
    }
    if(!Approved.World.MapId.Equals(Geometry.MapId,ESearchCase::CaseSensitive))
    {Error=FString::Printf(TEXT("Approved content names map %s but the registered world is %s."),*Approved.World.MapId,*Geometry.MapId);return false;}
    auto ToCm=[&Error](const FString& Id,const FLDDemoWorldPoint& Point,FVector2D& Result)
    {FVector Cm;if(!Point.ToVector(Cm,Error)){Error=Id+TEXT(": ")+Error;return false;}Result=FVector2D(Cm.X,Cm.Y);return true;};
    // An area keeps only its part on the ground; one left without area is not drawn.
    auto Keep=[&Ground](FLDMinimapStatic::FArea& Area)
    {
        Area.Cm=MinimapClipBox(MoveTemp(Area.Cm),Ground);
        return MinimapArea(Area.Cm)>1.;
    };
    bool bHasSceneTerrain=false;
    if(World)
    {
        for(const ULevel* Level:World->GetLevels())
        {
            if(!Level||!Level->bIsVisible){continue;}
            for(const AActor* Actor:Level->Actors)
            {
                if(IsValid(Actor)&&!Actor->IsEditorOnly()&&Actor!=World->GetDefaultBrush()
                    &&Actor->ActorHasTag(LDDemoWorld::TerrainTag))
                {
                    bHasSceneTerrain=true;
                    break;
                }
            }
            if(bHasSceneTerrain){break;}
        }
    }
    if(bHasSceneTerrain&&World)
    {
        TArray<LDMinimap::FRampOverlay> SceneRamps;
        LDMinimap::CollectSceneRamps(*World,SceneRamps);
        for(LDMinimap::FRampOverlay& SceneRamp:SceneRamps)
        {
            FLDMinimapStatic::FArea Area;
            Area.Style=FLDMinimapStatic::EArea::Ramp;
            Area.Cm=MoveTemp(SceneRamp.FootprintCm);
            if(Ground.IsInsideOrOn(SceneRamp.LowMidCm)&&Ground.IsInsideOrOn(SceneRamp.HighMidCm))
            {
                Cache.RampChevrons.Add({SceneRamp.LowMidCm,SceneRamp.HighMidCm,SceneRamp.WidthCm});
            }
            if(Keep(Area)){Cache.Areas.Add(MoveTemp(Area));}
        }
    }
    else
    {
        for(const FLDDemoWorldRamp& Ramp:Geometry.Ramps)
        {
            if(Ramp.PolygonCm.Num()<3){continue;}
            FLDMinimapStatic::FArea Area;
            Area.Style=FLDMinimapStatic::EArea::Ramp;
            Area.Cm.Reserve(Ramp.PolygonCm.Num());
            for(const FLDDemoWorldPoint& Vertex:Ramp.PolygonCm)
            {
                FVector2D Pt=FVector2D::ZeroVector;
                if(!ToCm(Ramp.Id,Vertex,Pt)){return false;}
                Area.Cm.Add(Pt);
            }
            if(Ramp.PolygonCm.Num()==4)
            {
                const FVector2D LowMid=(Area.Cm[0]+Area.Cm[1])*.5;
                const FVector2D HighMid=(Area.Cm[2]+Area.Cm[3])*.5;
                if(Ground.IsInsideOrOn(LowMid)&&Ground.IsInsideOrOn(HighMid))
                {
                    Cache.RampChevrons.Add({LowMid,HighMid,FVector2D::Distance(Area.Cm[0],Area.Cm[1])});
                }
            }
            if(Keep(Area)){Cache.Areas.Add(MoveTemp(Area));}
        }
    }
    TArray<FBox2D> Anchors;Anchors.Init(FBox2D(ForceInit),LDMinimap::RegionCount);
    for(const FLDDemoWorldBlocker& Blocker:Geometry.Blockers)
    {
        if(!Blocker.BlocksMovement&&!Blocker.BlocksSight){continue;}
        FLDMinimapStatic::FArea Area;
        const LDMinimap::EBlockerOverlay Overlay=LDMinimap::ClassifyBlocker(Blocker.BlocksMovement,Blocker.BlocksSight);
        Area.Style=Overlay==LDMinimap::EBlockerOverlay::FullBlocker?FLDMinimapStatic::EArea::FullBlocker
            :Overlay==LDMinimap::EBlockerOverlay::LowBlocker?FLDMinimapStatic::EArea::LowBlocker
            :FLDMinimapStatic::EArea::SightOnlyBlocker;
        if(!LDDemoWorld::Footprint(Blocker,Area.Cm,Error)){Error=Blocker.Id+TEXT(": ")+Error;return false;}
        if(Keep(Area)){Cache.Areas.Add(MoveTemp(Area));}
    }
    const FLDDemoRational& Radius=Approved.Parameters.CaptureRadiusCm;
    const double RadiusCm=Radius.Denominator>0?double(Radius.Numerator)/double(Radius.Denominator):0.;
    const FLDDemoRational& LeaderRadius=Approved.Parameters.LeaderCircleRadiusCm;
    Cache.LeaderRadiusCm=LeaderRadius.Denominator>0?double(LeaderRadius.Numerator)/double(LeaderRadius.Denominator):0.;
    for(const FLDDemoWorldAnchor& Anchor:Geometry.Anchors)
    {
        FLDMinimapStatic::FSite Site;if(!ToCm(Anchor.Id,Anchor.PositionCm,Site.Cm)){return false;}
        Anchors[MinimapRegionOf(Anchor.Kind)]+=Site.Cm;
        if(Anchor.Kind==ELDDemoWorldAnchorKind::Spawn){continue;}
        if(Anchor.Kind==ELDDemoWorldAnchorKind::Capture)
        {
            if(!FMath::IsFinite(RadiusCm)||RadiusCm<=0){Error=TEXT("CAPTURE.RadiusCm is not a positive approved length.");return false;}
            Site.Kind=FLDMinimapStatic::ESite::Capture;FLDMinimapStatic::FArea Zone;Zone.Style=FLDMinimapStatic::EArea::CaptureZone;
            for(int32 Step=0;Step<48;++Step){const double Angle=UE_DOUBLE_TWO_PI*Step/48.;Zone.Cm.Add(Site.Cm+FVector2D(FMath::Cos(Angle),FMath::Sin(Angle))*RadiusCm);}
            if(Keep(Zone)){Cache.Areas.Insert(MoveTemp(Zone),0);}
        }
        else if(Anchor.Kind==ELDDemoWorldAnchorKind::Camp)
        {
            Site.CampId = FName(*Anchor.Id);
            // Tier comes from the approved monster placed on this camp anchor.
            const FString& DefinitionId=Anchor.PrototypeId.IsEmpty()?Anchor.Id:Anchor.PrototypeId;
            const FLDDemoCampPlacement* Camp=Approved.Camps.FindByPredicate([&DefinitionId](const FLDDemoCampPlacement& Placement){return Placement.AnchorId.Equals(DefinitionId,ESearchCase::CaseSensitive);});
            const FLDDemoMonsterDefinition* Monster=Camp?Approved.Monsters.FindByPredicate([Camp](const FLDDemoMonsterDefinition& Definition){return Definition.Id.Equals(Camp->MonsterId,ESearchCase::CaseSensitive);}):nullptr;
            if(!Monster){Error=Anchor.Id+TEXT(": camp has no approved placement or monster tier.");return false;}
            Site.Kind=Monster->Tier==ELDDemoCampTier::Ancient?FLDMinimapStatic::ESite::AncientCamp:Monster->Tier==ELDDemoCampTier::Elite?FLDMinimapStatic::ESite::EliteCamp
                :Monster->Tier==ELDDemoCampTier::Upper?FLDMinimapStatic::ESite::UpperCamp:Monster->Tier==ELDDemoCampTier::High?FLDMinimapStatic::ESite::HighCamp
                :Monster->Tier==ELDDemoCampTier::Mid?FLDMinimapStatic::ESite::MidCamp:FLDMinimapStatic::ESite::LowCamp;
        }
        else if(Anchor.Kind==ELDDemoWorldAnchorKind::Dorm){continue;}
        // D26 (#79): an airdrop point is drawn only while it holds the current public drop (see NativePaint).
        else if(Anchor.Kind==ELDDemoWorldAnchorKind::Airdrop){continue;}
        // D26 (#79): a public Boss patrol point, a small gold ring. The Boss appears on the first one (LDBoss.h).
        else if(Anchor.Kind==ELDDemoWorldAnchorKind::BossWaypoint)
        {
            Site.Kind=FLDMinimapStatic::ESite::BossWaypoint;
            if(!Cache.BossAppearCm.IsSet()||Anchor.Id<Cache.BossAppearId){Cache.BossAppearCm=Site.Cm;Cache.BossAppearId=Anchor.Id;}
        }
        // P6 spec §11.3: lockers show only while out and mini flags only while live (public match view).
        else if(Anchor.Kind==ELDDemoWorldAnchorKind::Locker||Anchor.Kind==ELDDemoWorldAnchorKind::MiniFlag){continue;}
        // #198: rest-space anchors are not field sites.
        else if(Anchor.Kind==ELDDemoWorldAnchorKind::RestSpawn||Anchor.Kind==ELDDemoWorldAnchorKind::RestService
            ||Anchor.Kind==ELDDemoWorldAnchorKind::FinalSpawn
            ||Anchor.Kind==ELDDemoWorldAnchorKind::FinalDelivery
            ||Anchor.Kind==ELDDemoWorldAnchorKind::FinalRespawn
            // Phase 2F: the final's boost pads show from the public match view while the final runs.
            ||Anchor.Kind==ELDDemoWorldAnchorKind::FinalBoost){continue;}
        else{Error=Anchor.Id+TEXT(": unsupported anchor kind.");return false;}
        Cache.Sites.Add(Site);
    }
    TArray<FBox2D> Footprints,Regions;
    for(const FLDMinimapStatic::FArea& Area:Cache.Areas)
    {
        if(Area.Style!=FLDMinimapStatic::EArea::Ramp){Footprints.Add(FBox2D(Area.Cm));}
    }
    if(!LDMinimap::FitRegions(Anchors,Footprints,Ground,Regions,Error)){return false;}
    Cache.Field=Regions[LDMinimap::FieldRegion];Cache.Rest=Regions[LDMinimap::RestRegion];
    return true;
}
class SLDMinimapRaster : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SLDMinimapRaster){} SLATE_END_ARGS()
    void Construct(const FArguments&){}
    TArray<FLDMinimapStatic::FRun> Fills;
    TArray<FLDMinimapStatic::FOutline> Outlines;
    FVector2D Size=FVector2D::ZeroVector;
    virtual FVector2D ComputeDesiredSize(float) const override {return Size;}
    virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,FSlateWindowElementList& E,int32 L,const FWidgetStyle&,bool) const override
    {
        const FSlateBrush* White=FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
        for(const auto& Run:Fills){FSlateDrawElement::MakeBox(E,L,G.ToPaintGeometry(Run.Extent,FSlateLayoutTransform(Run.Position)),White,ESlateDrawEffect::None,Run.Color);}
        for(const auto& Outline:Outlines)
        {
            if(Outline.bDashed)
            {
                TArray<FVector2f> Copy=Outline.Points;
                FSlateDrawElement::MakeDashedLines(E,L+1,G.ToPaintGeometry(),MoveTemp(Copy),ESlateDrawEffect::None,Outline.Color,1.5f,4.f);
            }
            else
            {
                FSlateDrawElement::MakeLines(E,L+1,G.ToPaintGeometry(),Outline.Points,ESlateDrawEffect::None,Outline.Color,true,1.5f);
            }
        }
        return L+1;
    }
};
void MinimapLayoutStatic(const FLDMinimapStatic& Cache,const FVector2D& Origin,double Scale,SLDMinimapRaster& Raster)
{
    const FLinearColor LowBlockerFill=LDInk::MapLowBlocker.CopyWithNewOpacity(.50f);
    // On air: walls are white court lines over the darkened street; low walls a softer grey line.
    const FLinearColor LowBlockerRim=LDBroadcast::Grey.CopyWithNewOpacity(.85f);
    const FLinearColor FullBlockerRim=LDInk::MapBlockerRim.CopyWithNewOpacity(.9f);
    const FLinearColor RampFill=LDInk::MapRamp.CopyWithNewOpacity(.32f);
    const FLinearColor RampChevronInk=LDInk::MapRampChevron.CopyWithNewOpacity(.92f);
    auto EmitFill=[&Raster](const TArray<FVector2f>& Points,const FLinearColor& Fill)
    {
        MinimapScanRuns(Points,[&Raster,&Fill](float X,float Y,float Width)
        {
            FLDMinimapStatic::FRun* Last=Raster.Fills.Num()?&Raster.Fills.Last():nullptr;
            if(Last&&Last->Color==Fill&&FMath::IsNearlyEqual(Last->Position.X,X,.01f)&&FMath::IsNearlyEqual(Last->Extent.X,Width,.01f)&&FMath::IsNearlyEqual(Last->Position.Y+Last->Extent.Y,Y,.01f)){Last->Extent.Y+=1.f;}
            else{Raster.Fills.Add({FVector2f(X,Y),FVector2f(Width,1.f),Fill});}
        });
    };
    for(const FLDMinimapStatic::FArea& Area:Cache.Areas)
    {
        if(Area.Style==FLDMinimapStatic::EArea::SightOnlyBlocker||Area.Cm.Num()<3){continue;}
        TArray<FVector2f> Points;Points.Reserve(Area.Cm.Num()+1);
        for(const FVector2D& Cm:Area.Cm){Points.Add(FVector2f(float((Cm.X-Origin.X)*Scale),float((Cm.Y-Origin.Y)*Scale)));}
        if(Area.Style==FLDMinimapStatic::EArea::Ramp)
        {
            EmitFill(Points,RampFill);
            continue;
        }
        if(Area.Style==FLDMinimapStatic::EArea::LowBlocker)
        {
            EmitFill(Points,LowBlockerFill);
            const FVector2f First=Points[0];Points.Add(First);
            Raster.Outlines.Add({MoveTemp(Points),LowBlockerRim,true});
            continue;
        }
        if(Area.Style==FLDMinimapStatic::EArea::FullBlocker)
        {
            const FVector2f First=Points[0];Points.Add(First);
            Raster.Outlines.Add({MoveTemp(Points),FullBlockerRim,false});
            continue;
        }
        const bool bCaptureZone=Area.Style==FLDMinimapStatic::EArea::CaptureZone;
        const FLinearColor Fill=bCaptureZone?LDInk::MapCaptureFill:LDInk::MapZoneFill;
        const FLinearColor Rim=bCaptureZone?LDInk::MapCaptureRim:LDInk::MapZoneRim;
        EmitFill(Points,Fill);
        const FVector2f First=Points[0];Points.Add(First);Raster.Outlines.Add({MoveTemp(Points),Rim,false});
    }
    for(const FLDMinimapStatic::FRampChevron& Ramp:Cache.RampChevrons)
    {
        const FVector2f Low(float((Ramp.LowMidCm.X-Origin.X)*Scale),float((Ramp.LowMidCm.Y-Origin.Y)*Scale));
        const FVector2f High(float((Ramp.HighMidCm.X-Origin.X)*Scale),float((Ramp.HighMidCm.Y-Origin.Y)*Scale));
        const FVector2f Delta=High-Low;
        const float Len=Delta.Size();
        if(Len<3.f){continue;}
        const FVector2f Dir=Delta/Len;
        const FVector2f Side(-Dir.Y,Dir.X);
        const float Wing=FMath::Clamp(float(Ramp.WidthCm*Scale)*.28f,2.2f,5.f);
        const FVector2f Tip=Low+Dir*(Len*.66f);
        const FVector2f BasePt=Tip-Dir*FMath::Min(Wing*1.1f,Len*.42f);
        Raster.Outlines.Add({{BasePt-Side*Wing,Tip,BasePt+Side*Wing},RampChevronInk,false});
    }
}
void MinimapGlyphTemplates(FLDMinimapStatic& Cache)
{
    const auto Rows=[](const TArray<FVector2f>& Polygon,TArray<FLDMinimapStatic::FRun>& Out)
    {MinimapScanRuns(Polygon,[&Out](float X,float Y,float Width){Out.Add({FVector2f(X,Y),FVector2f(Width,1.f),FLinearColor::White});});};
    Rows({FVector2f(0.f,-6.5f),FVector2f(6.f,4.5f),FVector2f(-6.f,4.5f)},Cache.MemberShadow);
    Rows({FVector2f(0.f,-4.5f),FVector2f(4.f,3.f),FVector2f(-4.f,3.f)},Cache.MemberBody);
}
FLDMinimapStatic& MinimapCache(TSharedPtr<FLDMinimapStatic>& Holder)
{if(!Holder){Holder=MakeShared<FLDMinimapStatic>();MinimapGlyphTemplates(*Holder);}return *Holder;}
// Once per registered world revision and outside paint. Approved content loads once per widget like the HUD's labels;
// a failure is logged once and never replaced by guessed sites.
void MinimapResolveRevision(FLDMinimapStatic& Cache,const UWorld* World,const FBox2D& Ground)
{
    const auto* Registry=World->GetSubsystem<ULDMapRegistry>();const FLDDemoWorldGeometry* Geometry=Registry?Registry->GetGeometry():nullptr;
    if(!Geometry||(Cache.bResolved&&Cache.World==Registry->Revision()&&Cache.ResolvedGround.Min==Ground.Min&&Cache.ResolvedGround.Max==Ground.Max)){return;}
    Cache.bResolved=true;Cache.World=Registry->Revision();Cache.ResolvedGround=Ground;Cache.RasterKey=LDMinimapRaster::FStaticKey();FString Error;
    Cache.MapImages.Reset();
    if(!Cache.bContentTried){Cache.bContentTried=true;if(!LDDemoEntry::LoadRuntimeContent(Cache.Content,Error)||!Cache.Content){Cache.Content.Reset();Cache.ContentError=Error;}}
    Cache.bValid=Cache.Content&&MinimapResolveStatic(Cache,World,*Geometry,Cache.Content->Get(),Ground,Error);
    if(!Cache.bValid)
    {
        Cache.Areas.Reset();Cache.Sites.Reset();Cache.Field=FBox2D(ForceInit);Cache.Rest=FBox2D(ForceInit);
        const FString Reason=Cache.Content?Error:TEXT("Approved game content unavailable: ")+Cache.ContentError;
        UE_LOG(LogLDUI,Warning,TEXT("LD_MINIMAP_STATIC_UNAVAILABLE %s %s"),*Cache.World.MapId.ToString(),*Reason);
    }
}
// A layer resolved for another world revision is never drawn or fitted.
bool MinimapStaticCurrent(const FLDMinimapStatic& Cache,const UWorld* World)
{const auto* Registry=World->GetSubsystem<ULDMapRegistry>();return Cache.bValid&&Registry&&Cache.World==Registry->Revision();}

const FLDMinimapStatic::FMapImage* MinimapFindImage(const FLDMinimapStatic& Cache, const FBox2D& Region)
{
    return Cache.MapImages.FindByPredicate([&](const auto& Image)
    {
        return Image.Region.Min == Region.Min && Image.Region.Max == Region.Max;
    });
}

void MinimapUpdateImage(FLDMinimapStatic& Cache, UWorld* World, const FBox2D& Region, double LongSide)
{
    if (!FApp::CanEverRender() || !MinimapStaticCurrent(Cache, World) || MinimapFindImage(Cache, Region)) { return; }
    TRACE_CPUPROFILER_EVENT_SCOPE(LDMinimap_CaptureArtwork);
    const FVector2D Span = Region.GetSize();
    const double Scale = LongSide / FMath::Max(Span.X, Span.Y);
    const int32 Width = FMath::Max(1, FMath::RoundToInt32(Span.X * Scale));
    const int32 Height = FMath::Max(1, FMath::RoundToInt32(Span.Y * Scale));
    auto& Image = Cache.MapImages.AddDefaulted_GetRef();
    Image.Region = Region;
    auto* Capture = NewObject<USceneCaptureComponent2D>(World, NAME_None, RF_Transient);
    Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
    FBox SceneBounds(ForceInit);
    // Startup components are saved level artwork. Even listen hosts must exclude runtime actors,
    // including bodies the server owns but the local player has no permission to observe.
    for (const ULevel* Level : World->GetLevels())
    {
        if (!Level || !Level->bIsVisible) { continue; }
        for (const AActor* Actor : Level->Actors)
        {
            if (!IsValid(Actor) || Actor->IsHidden() || Actor->IsEditorOnly() || Actor == World->GetDefaultBrush()) { continue; }
            TInlineComponentArray<UPrimitiveComponent*> Parts(Actor);
            for (UPrimitiveComponent* Part : Parts)
            {
                if (!Part->IsNetStartupComponent() || !Part->IsRegistered() || !Part->IsVisible()
                    || Part->bHiddenInGame || Part->IsEditorOnly() || Part->Mobility == EComponentMobility::Movable) { continue; }
                const FBox Bounds = Part->Bounds.GetBox();
                if (!Bounds.IsValid || !Region.Intersect(FBox2D(FVector2D(Bounds.Min), FVector2D(Bounds.Max)))) { continue; }
                Capture->ShowOnlyComponent(Part);
                SceneBounds += Bounds;
            }
        }
    }
    if (!SceneBounds.IsValid)
    {
        UE_LOG(LogLDUI, Warning, TEXT("LD_MINIMAP_ART_UNAVAILABLE No saved visible static artwork in the displayed region."));
        return;
    }

    // Slate can retain a brush through teardown; its transient texture must not retain the old world.
    Image.Texture.Reset(NewObject<UTextureRenderTarget2D>(GetTransientPackage(), NAME_None, RF_Transient));
    Image.Texture->ClearColor = LDMinimapRaster::GroundColor();
    Image.Texture->Filter = TF_Bilinear;
    Image.Texture->InitCustomFormat(Width, Height, PF_B8G8R8A8, true);
    Capture->TextureTarget = Image.Texture.Get();
    Capture->CaptureSource = SCS_BaseColor;
    Capture->ProjectionType = ECameraProjectionMode::Orthographic;
    Capture->OrthoWidth = Span.X;
    Capture->bUseCustomProjectionMatrix = true;
    Capture->bAutoCalculateOrthoPlanes = false;
    Capture->bUpdateOrthoPlanes = false;
    constexpr double DepthPaddingCm = 100.;
    Capture->CustomProjectionMatrix = FReversedZOrthoMatrix(Span.X * .5, Span.Y * .5,
        1. / (SceneBounds.GetSize().Z + 2. * DepthPaddingCm), 0.);
    Capture->bCaptureEveryFrame = false;
    Capture->bCaptureOnMovement = false;
    Capture->ShowFlags.SetFog(false);
    Capture->ShowFlags.SetVolumetricFog(false);
    Capture->ShowFlags.SetAtmosphere(false);
    Capture->ShowFlags.SetDynamicShadows(false);
    Capture->SetWorldLocationAndRotation(FVector(Region.GetCenter(), SceneBounds.Max.Z + DepthPaddingCm), FRotator(-90., -90., 0.));
    Capture->RegisterComponentWithWorld(World);
    Capture->CaptureScene();
    Capture->DestroyComponent();
    Image.Brush.SetResourceObject(Image.Texture.Get());
    Image.Brush.DrawAs = ESlateBrushDrawType::Image;
}

double MinimapArtworkSide(bool bEnlarged) { return bEnlarged ? 1536. : 512.; }

// Paint only consumes the texture built in tick for this exact world and layout.
bool MinimapStaticReady(FLDMinimapStatic& Cache,const UWorld* World,const LDMinimapRaster::FStaticKey& Key)
{
    if(!MinimapStaticCurrent(Cache,World)){return false;}
    return Cache.Raster.IsValid()&&Cache.RasterKey.Matches(Key);
}
void MinimapUpdateStatic(FLDMinimapStatic& Cache,const UWorld* World,const LDMinimapRaster::FStaticKey& Key)
{
    if(!MinimapStaticCurrent(Cache,World)||MinimapStaticReady(Cache,World,Key)||!FApp::CanEverRender()||Key.PixelScale<=0.f){return;}
    TRACE_CPUPROFILER_EVENT_SCOPE(LDMinimap_StaticRebuild);
    const FVector2D PlaneSize=Key.Ground.GetSize()*Key.Scale;
    // Padding keeps the antialiased rims at the ground edge; the same Slate primitives are rasterized at display DPI.
    constexpr double Padding=2.;
    const FVector2D DrawSize=PlaneSize+FVector2D(2.*Padding);
    const FVector2D Pixels(FMath::CeilToDouble(DrawSize.X*Key.PixelScale),FMath::CeilToDouble(DrawSize.Y*Key.PixelScale));
    TSharedRef<SLDMinimapRaster> Layer=SNew(SLDMinimapRaster);
    Layer->Size=Pixels/Key.PixelScale;
    MinimapLayoutStatic(Cache,Key.Ground.Min-FVector2D(Padding/Key.Scale),Key.Scale,*Layer);
    if(!Cache.Raster.IsValid()||Cache.Raster->SizeX!=int32(Pixels.X)||Cache.Raster->SizeY!=int32(Pixels.Y))
    {Cache.Raster.Reset(FWidgetRenderer::CreateTargetFor(Pixels,TF_Bilinear,true));}
    if(!ensureMsgf(Cache.Raster.IsValid(),TEXT("Cannot create minimap static render target"))){return;}
    FWidgetRenderer* Renderer=new FWidgetRenderer(true);
    Renderer->SetApplyColorDeficiencyCorrection(false);
    Renderer->DrawWidget(Cache.Raster.Get(),Layer,Key.PixelScale,Pixels,0.f);
    BeginCleanup(Renderer);
    Cache.RasterBrush.SetResourceObject(Cache.Raster.Get());
    Cache.RasterBrush.DrawAs=ESlateBrushDrawType::Image;
    Cache.RasterBrush.ImageSize=FVector2f(Layer->Size);
    Cache.RasterKey=Key;
}
const FLDWorldView* MinimapAuthorizedFrame(const ALDPlayerController& PC,const FLDObservedFrameRead& Read)
{
    const auto& Own=PC.OwnerState;
    return LDMinimapRaster::AuthorizedFrame(Own.LifePhase==ELDLifePhase::Alive,Own.Match,Own.Life,Read);
}
void MinimapUpdateCoverage(FLDMinimapStatic& Cache,const ALDPlayerController& PC)
{
    const auto* Relay=PC.LocalView();
    uint64 Serial=0;
    const TArray<uint8>* Ground=Relay?Relay->ReadGroundFog(Serial):nullptr;
    if(!Ground)
    {Cache.CoverageKey=LDMinimapRaster::FCoverageKey();return;}
    if(Cache.CoverageKey.Matches(Serial,PC.OwnerState.Match,PC.OwnerState.Life)){return;}
    if(!FApp::CanEverRender()){return;}
    TRACE_CPUPROFILER_EVENT_SCOPE(LDMinimap_CoverageUpload);
    TArray<FColor> Pixels;
    if(!ensureMsgf(LDMinimapRaster::CoveragePixels(*Ground,Pixels),TEXT("Invalid ground fog coverage length"))){Cache.CoverageKey=LDMinimapRaster::FCoverageKey();return;}
    constexpr int32 Width=LDObservation::CoverageWidth,Height=LDObservation::CoverageHeight;
    if(!Cache.Coverage.IsValid())
    {
        Cache.Coverage.Reset(UTexture2D::CreateTransient(Width,Height,PF_B8G8R8A8));
        if(!ensureMsgf(Cache.Coverage.IsValid(),TEXT("Cannot create minimap coverage texture"))){return;}
        Cache.Coverage->SRGB=false;Cache.Coverage->Filter=TF_Nearest;
        Cache.Coverage->AddressX=TA_Clamp;Cache.Coverage->AddressY=TA_Clamp;Cache.Coverage->NeverStream=true;
        void* Data=Cache.Coverage->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
        FMemory::Memcpy(Data,Pixels.GetData(),Pixels.Num()*sizeof(FColor));
        Cache.Coverage->GetPlatformData()->Mips[0].BulkData.Unlock();
        Cache.Coverage->UpdateResource();
        Cache.CoverageBrush.SetResourceObject(Cache.Coverage.Get());Cache.CoverageBrush.DrawAs=ESlateBrushDrawType::Image;
    }
    else
    {
        uint8* Data=new uint8[Pixels.Num()*sizeof(FColor)];
        FMemory::Memcpy(Data,Pixels.GetData(),Pixels.Num()*sizeof(FColor));
        Cache.Coverage->UpdateTextureRegions(0,1,new FUpdateTextureRegion2D(0,0,0,0,Width,Height),Width*sizeof(FColor),sizeof(FColor),Data,
            [](uint8* Bytes,const FUpdateTextureRegion2D* Regions){delete[] Bytes;delete Regions;});
    }
    Cache.CoverageKey={Serial,PC.OwnerState.Match,PC.OwnerState.Life};
}
// The region the map shows: the rest room or the final arena while the owner's living body stands in it (without a body,
// while the camera looks at it), else the field; the whole ground until the layer resolves. It is the map's own ground: the view fits it,
// paint clips to it and gestures clamp into it.
double MinimapOwnFootPlaneZ(const ALDPlayerController& PC)
{
    if(PC.OwnerState.LifePhase!=ELDLifePhase::Alive){return 0.;}
    if(const ACharacter* Character=Cast<ACharacter>(PC.GetPawn());Character&&Character->GetCapsuleComponent())
    {
        return Character->GetActorLocation().Z-Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    }
    if(const APawn* Body=PC.GetPawn()){return Body->GetActorLocation().Z;}
    return 0.;
}
FBox2D MinimapRegion(const ALDPlayerController& PC,const FLDMinimapStatic& Cache,const UWorld* World,const FBox2D& Ground)
{
    if(!MinimapStaticCurrent(Cache,World)){return Ground;}
    if(!Cache.Rest.bIsValid){return Cache.Field;}
    FVector2D Where=FVector2D::ZeroVector;bool bWhere=false;
    if(const APawn* Body=PC.OwnerState.LifePhase==ELDLifePhase::Alive?PC.GetPawn():nullptr){Where=FVector2D(Body->GetActorLocation());bWhere=true;}
    else
    {
        int32 W=0,H=0;PC.GetViewportSize(W,H);FVector Origin,Direction,Hit;
        if(W>0&&H>0&&PC.DeprojectScreenPositionToWorld(W*.5f,H*.5f,Origin,Direction)
            &&LDMinimap::IntersectCameraPlane(Origin,Direction,MinimapOwnFootPlaneZ(PC),Hit))
        {Where=FVector2D(Hit);bWhere=true;}
    }
    return bWhere&&Cache.Rest.IsInsideOrOn(Where)?Cache.Rest:Cache.Field;
}
// The owner's live view: the applied orientation over the shown region. Painting and gestures both use it, so a pointer
// lands where the map shows.
LDMinimap::FView MinimapLiveView(const ALDPlayerController& PC,const FBox2D& Region,const FVector2D& Size)
{
    const ELDMinimapOrientation Mode=PC.Controls?PC.Controls->GetMinimapOrientation():GetDefault<ULDControlSettings>()->GetMinimapOrientation();
    // Without a camera manager the camera yaw is unknown; the Camera view then keeps the north yaw instead of a guess.
    const double CameraYaw=PC.PlayerCameraManager?double(PC.PlayerCameraManager->GetCameraRotation().Yaw):LDMinimap::NorthYawDeg;
    const APawn* Body=PC.OwnerState.LifePhase==ELDLifePhase::Alive?PC.GetPawn():nullptr;
    return LDMinimap::MakeView(Mode,Region,Size,CameraYaw,Body!=nullptr,Body?double(Body->GetActorRotation().Yaw):0.);
}
}
TSharedRef<SWidget> ULDMinimap::RebuildWidget()
{if(!WidgetTree->RootWidget){auto* Background=WidgetTree->ConstructWidget<UBorder>();Background->SetBrushColor(FLinearColor::Transparent);WidgetTree->RootWidget=Background;}return Super::RebuildWidget();}

void ULDMinimap::FreezeForWorldTeardown()
{
    bFrozenForTeardown=true;
    bDragging=false;
    if(StaticMap&&StaticMap->Coverage.IsValid()&&StaticMap->Coverage->GetResource())
    {
        FlushRenderingCommands();
    }
}
void ULDMinimap::NativeDestruct()
{
    FreezeForWorldTeardown();
    StaticMap.Reset();
    Super::NativeDestruct();
}
FVector2D ULDMinimap::Fraction(const FGeometry& G,const FPointerEvent& E) const
{return G.AbsoluteToLocal(E.GetScreenSpacePosition())/G.GetLocalSize();}
bool ULDMinimap::Gesture(FVector2D P,bool Move)
{
    UWorld* World=GetWorld();
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(bFrozenForTeardown||!World||World->bIsTearingDown||!PC||PC->IsFrontend()||!PC->Navigation){return false;}
    // Death keeps camera operations (MOVEMENT_INPUT_AND_CAMERA input ownership); a ground order still needs the controller's world-command gate.
    if(Move&&!PC->CanWorldCommand()){if(PC->IsAwaitingRespawn()){PC->PostIntentNotice(FString(LDTerms::Dead)+TEXT("，不能移动"));}return false;}
    FBox2D Ground(ForceInit);if(!MinimapGroundBounds(World,Ground)){PC->PostIntentNotice(TEXT("小地图不可用：未加载对局地图"));return false;}
    const FBox2D Region=MinimapRegion(*PC,MinimapCache(StaticMap),World,Ground);
    const LDMinimap::FView View=MinimapLiveView(*PC,Region,FrameSize);
    if(!View.IsValid()){PC->PostIntentNotice(TEXT("小地图不可用：尚未完成布局"));return false;}
    // A point off the ground (a turned corner, the fitted margin) is clamped onto it like any edge point; a move is then
    // still validated against the public ground below.
    const FVector XY=LDMinimap::ClampToGround(LDMinimap::ToWorld(View,P*View.FrameSize),Region);
    if(!Move){PC->Navigation->PanTo(XY);return true;}
    FVector Surface;if(!LDGround::MapSurface(World,XY,Surface)){PC->PostIntentNotice(TEXT("无法到达该位置"));return false;}
    // Shift queues the minimap move like a Shift right click in the world.
    PC->Navigation->Navigate(Surface,PC->IsQueueModifierDown());return true;
}
FReply ULDMinimap::NativeOnMouseButtonDown(const FGeometry& G,const FPointerEvent& E)
{
    FrameSize=G.GetLocalSize();
    UWorld* World=GetWorld();
    auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer());
    if(bFrozenForTeardown||!World||World->bIsTearingDown||!Owner){return FReply::Unhandled();}
    const FVector2D LocalClick=Fraction(G,E)*FrameSize;
    const FKey Button=E.GetEffectingButton();
    {
        FBox2D Ground(ForceInit);
        if(!Owner->IsFrontend()&&MinimapGroundBounds(World,Ground))
        {
            const FBox2D Region=MinimapRegion(*Owner,MinimapCache(StaticMap),World,Ground);
            const LDMinimap::FView View=MinimapLiveView(*Owner,Region,FrameSize);
            // Spawn-choice candidate badges take priority within 22 px of any badge centre (left or right click),
            // even if a high-ground edge badge reaches slightly into the minimap margin.
            if(Button==EKeys::LeftMouseButton||Button==EKeys::RightMouseButton)
            {
                int64 NowMs=0;const bool bClock=Owner->ReadDemoAuthorityTimeMs(NowMs);
                const LDHUD::FSpawnChoiceView Choice=LDHUD::SpawnChoice(Owner->OwnerState,bClock,NowMs);
                if(Choice.bVisible)
                {
                    const int32 Count=FMath::Min(Choice.Count,Owner->OwnerState.Pacing.SpawnCandidateCm.Num());
                    const int32 Hit=LDMinimap::HitSpawnCandidate(View,LocalClick,
                        TConstArrayView<FVector>(Owner->OwnerState.Pacing.SpawnCandidateCm.GetData(),Count));
                    if(Hit!=INDEX_NONE)
                    {
                        bDragging=false;
                        if(Owner->HUDUI){Owner->HUDUI->SelectSpawnCandidate(Hit);}
                        else
                        {
                            Owner->SubmitSpawnChoice(uint8(Hit));
                            if(Owner->Navigation){Owner->Navigation->PanTo(Owner->OwnerState.Pacing.SpawnCandidateCm[Hit]);}
                        }
                        return FReply::Handled();
                    }
                }
            }
            if(!LDMinimap::OnGround(View,LocalClick,Region)){return FReply::Unhandled();}
        }
    }
    if(Button==EKeys::LeftMouseButton)
    {
        // The press keeps the pointer until release even when the pan is refused, so the release never reaches the world.
        DragMatch=Owner->OwnerState.Match;DragLife=Owner->OwnerState.Life;
        bDragging=Gesture(Fraction(G,E),false);return FReply::Handled().CaptureMouse(TakeWidget());
    }
    if(Button==EKeys::RightMouseButton){Gesture(Fraction(G,E),true);return FReply::Handled();}return FReply::Handled();
}
void ULDMinimap::NativeOnMouseLeave(const FPointerEvent& E){HoverAt.Reset();Super::NativeOnMouseLeave(E);}
FReply ULDMinimap::NativeOnMouseMove(const FGeometry& G,const FPointerEvent& E)
{FrameSize=G.GetLocalSize();HoverAt=G.AbsoluteToLocal(E.GetScreenSpacePosition());if(bDragging&&!Gesture(Fraction(G,E),false)){bDragging=false;}return FReply::Handled();}
FReply ULDMinimap::NativeOnMouseButtonUp(const FGeometry& G,const FPointerEvent& E)
{if(E.GetEffectingButton()==EKeys::LeftMouseButton){bDragging=false;return FReply::Handled().ReleaseMouseCapture();}return FReply::Handled();}
void ULDMinimap::NativeOnMouseCaptureLost(const FCaptureLostEvent& E){bDragging=false;Super::NativeOnMouseCaptureLost(E);}
void ULDMinimap::Prepare()
{
    UWorld* World=GetWorld();
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(bFrozenForTeardown||!World||World->bIsTearingDown||!PC){return;}
    if(!bPlacesRead)
    {
        bPlacesRead=true;
        for(TActorIterator<ALDLayoutPoint> It(World);It;++It)
        {if(!It->PlaceName.IsEmpty()){Places.Emplace(It->GetActorLocation(),It->PlaceName);}}
    }
    FLDMinimapStatic& Cache=MinimapCache(StaticMap);FBox2D Ground(ForceInit);
    if(!MinimapGroundBounds(World,Ground)){return;}
    MinimapResolveRevision(Cache,World,Ground);
    MinimapUpdateImage(Cache,World,MinimapRegion(*PC,Cache,World,Ground),MinimapArtworkSide(bEnlarged));
}
FString LDMinimapLabels::Clock(int64 LeftMs)
{
    const int64 Seconds=FMath::Max<int64>(0,(LeftMs+999)/1000);
    return FString::Printf(TEXT("%lld:%02lld"),Seconds/60,Seconds%60);
}
TArray<LDMinimapLabels::FContest> LDMinimapLabels::Contests(const FLDPublicMatchView& Match,int64 NowMs)
{
    TArray<FContest> Out;
    const auto Add=[&Out](const FVector& Cm,const TCHAR* Name,const TCHAR* Wait,int64 LeftMs)
    {
        FContest& Each=Out.AddDefaulted_GetRef();
        Each.Cm=Cm;Each.Name=FString(Name);
        if(LeftMs>0){Each.Name+=TEXT(" · ");Each.Name+=Wait;Each.Clock=Clock(LeftMs);}
    };
    // Field times run on the field clock T, which rests between segments; the final's turf on the authority clock.
    const int64 FieldNow=LDMatchTimeline::FieldNowFromView(Match.Timeline,NowMs);
    for(const FLDObjectiveView& Goal:Match.Objectives)
    {
        if(!Goal.IsLive()){continue;}
        const bool bOpen=Goal.Phase==ELDObjectivePhase::Open;
        const TCHAR* Name=Goal.Kind==ELDObjectiveKind::MiniFlag?LDTerms::MiniFlag:Goal.Kind==ELDObjectiveKind::Escort?LDTerms::EscortDock
            :Goal.Kind==ELDObjectiveKind::Arena?LDTerms::Arena:nullptr;
        if(Name){Add(Goal.CentreCm,Name,bOpen?LDTerms::MapClosesIn:LDTerms::MapOpensIn,(bOpen?Goal.ClosesAtT:Goal.OpensAtT)-FieldNow);}
    }
    for(const FLDAirdropView* Drop:{&Match.Airdrop,&Match.Daily.RainDrop})
    {
        if(Drop->Phase==ELDAirdropPhase::Announced){Add(Drop->PositionCm,LDTerms::Airdrop,LDTerms::MapOpensIn,Drop->LandAtMs-FieldNow);}
        else if(Drop->Phase==ELDAirdropPhase::Landed){Add(Drop->PositionCm,LDTerms::Airdrop,LDTerms::MapClosesIn,Drop->ExpireAtMs-FieldNow);}
    }
    for(const FLDLockerView& Locker:Match.Lockers)
    {Add(Locker.PositionCm,Locker.bCold?LDTerms::ColdLocker:LDTerms::Locker,LDTerms::MapClosesIn,Locker.ClosesAtT-FieldNow);}
    if(Match.Showdown.bStarted&&Match.TurfRadiusCm>0.f)
    {
        // Not scheduled (0, or the far end of the clock): the turf keeps its name without a time.
        const int64 At=Match.CircleState==ELDCircleState::NotOpen?Match.OpenAtMs:Match.ReopenAtMs;
        Add(Match.TurfCentreCm,LDTerms::CapturePoint,LDTerms::MapOpensIn,At<MAX_int64/2?At-NowMs:0);
    }
    return Out;
}
FBox2D LDMinimapLabels::Settle(const FBox2D& Box,TConstArrayView<FBox2D> Taken,const FVector2D& Frame)
{
    const FVector2D Size=Box.GetSize();
    const auto Kept=[&](double Y)
    {
        const FVector2D At(FMath::Clamp(Box.Min.X,0.,FMath::Max(0.,Frame.X-Size.X)),FMath::Clamp(Y,0.,FMath::Max(0.,Frame.Y-Size.Y)));
        return FBox2D(At,At+Size);
    };
    const auto Clear=[&Taken](const FBox2D& Try){return !Taken.ContainsByPredicate([&Try](const FBox2D& Each){return Each.Intersect(Try);});};
    const double Row=Size.Y+2.;
    for(int32 Step=0;Step<=4;++Step)
    {
        for(const double Way:{1.,-1.})
        {
            const FBox2D Try=Kept(Box.Min.Y+Way*Step*Row);
            if(Clear(Try)){return Try;}
        }
    }
    return Kept(Box.Min.Y);
}
void ULDMinimap::PaintLabels(FSlateWindowElementList& E,const FGeometry& G,int32 L,const FBox2D& Region,TFunctionRef<FVector2f(const FVector&)> Spot) const
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const ALDGameState* Public=GetWorld()?GetWorld()->GetGameState<ALDGameState>():nullptr;
    const FSlateBrush* White=FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
    const FVector2D Frame(G.GetLocalSize());
    const FSlateFontInfo NameFont=LDUIFonts::Font(LDUIFonts::ERole::Strong,9),ClockFont=LDUIFonts::Font(LDUIFonts::ERole::Figure,11);
    TArray<FBox2D> Taken;
    const auto Plate=[&](const FVector& Cm,float Below,const FString& Name,const FString& Clock,const FLinearColor& Edge)
    {
        if(!Region.IsInsideOrOn(FVector2D(Cm))){return;}
        const FVector2f At=Spot(Cm);
        const FVector2f Words=LDRingPaint::MeasureKept(Name,NameFont);
        const FVector2f Figures=Clock.IsEmpty()?FVector2f::ZeroVector:LDRingPaint::MeasureKept(Clock,ClockFont);
        constexpr float Bar=2.f,PadX=5.f,PadY=2.f,Gap=4.f;
        const FVector2D Size(Bar+PadX*2.f+Words.X+(Clock.IsEmpty()?0.f:Gap+Figures.X),FMath::Max(Words.Y,Figures.Y)+PadY*2.f);
        const FVector2D Min(At.X-Size.X*.5,At.Y+Below);
        const FBox2D Box=LDMinimapLabels::Settle(FBox2D(Min,Min+Size),Taken,Frame);
        Taken.Add(Box);
        const auto Fill=[&](int32 Layer,const FVector2D& From,const FVector2D& Extent,const FLinearColor& Tint)
        {FSlateDrawElement::MakeBox(E,L+Layer,G.ToPaintGeometry(FVector2f(Extent),FSlateLayoutTransform(FVector2f(From))),White,ESlateDrawEffect::None,Tint);};
        Fill(0,Box.Min,Size,LDBroadcast::Ink.CopyWithNewOpacity(.86f));
        Fill(1,Box.Min,FVector2D(Bar,Size.Y),Edge);
        const auto Write=[&](const FString& Text,const FSlateFontInfo& Font,const FVector2f& Extent,float X,const FLinearColor& Tint)
        {
            const FVector2f From(float(Box.Min.X)+X,float(Box.GetCenter().Y)-Extent.Y*.5f);
            FSlateDrawElement::MakeText(E,L+1,G.ToPaintGeometry(Extent,FSlateLayoutTransform(From)),Text,Font,ESlateDrawEffect::None,Tint);
        };
        Write(Name,NameFont,Words,Bar+PadX,LDBroadcast::White);
        if(!Clock.IsEmpty()){Write(Clock,ClockFont,Figures,Bar+PadX+Words.X+Gap,LDBroadcast::Gold);}
    };
    // What can be fought over is placed first, so a place name moves out of its way and never the other way round.
    int64 NowMs=0;
    if(PC&&Public&&Public->PublicMatch.Generation==PC->OwnerState.Match&&PC->ReadDemoAuthorityTimeMs(NowMs))
    {
        for(const LDMinimapLabels::FContest& Each:LDMinimapLabels::Contests(Public->PublicMatch,NowMs))
        {Plate(Each.Cm,12.f,Each.Name,Each.Clock,LDInk::MarkElectrified);}
    }
    for(const TPair<FVector,FString>& Each:Places){Plate(Each.Key,-8.f,Each.Value,FString(),LDBroadcast::White);}
}
void ULDMinimap::NativeTick(const FGeometry& G,float D)
{
    Super::NativeTick(G,D);FrameSize=G.GetLocalSize();
    UWorld* World=GetWorld();
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(bFrozenForTeardown||!World||World->bIsTearingDown||!PC){bDragging=false;return;}
    FLDMinimapStatic& Cache=MinimapCache(StaticMap);FBox2D Ground(ForceInit);
    const bool bGround=MinimapGroundBounds(World,Ground);
    if(bGround)
    {
        MinimapResolveRevision(Cache,World,Ground);
        // Capture the region once. Only the zone overlays depend on the current display scale.
        const FBox2D Region=MinimapRegion(*PC,Cache,World,Ground);
        const LDMinimap::FView View=MinimapLiveView(*PC,Region,FrameSize);
        if(View.IsValid())
        {
            MinimapUpdateImage(Cache, World, Region, MinimapArtworkSide(bEnlarged));
            MinimapUpdateStatic(Cache,World,{Region,FrameSize,View.Scale,G.GetAccumulatedLayoutTransform().GetScale(),Cache.World});
        }
        MinimapUpdateCoverage(Cache,*PC);
    }
    else if(!Cache.bGroundLogged){Cache.bGroundLogged=true;UE_LOG(LogLDUI,Warning,TEXT("LD_MINIMAP_STATIC_UNAVAILABLE No single registered ground surface; only the background is drawn."));}
    // Public contest events of the owner's own match start their converging alerts (LDMinimapPing).
    {
        const double PingNow=FPlatformTime::Seconds();
        const ALDGameState* Public=World->GetGameState<ALDGameState>();
        if(Public&&Public->PublicMatch.Generation!=0&&Public->PublicMatch.Generation==PC->OwnerState.Match)
        {
            const FVector BossAppear=Cache.BossAppearCm.IsSet()?FVector(Cache.BossAppearCm->X,Cache.BossAppearCm->Y,0.):FVector::ZeroVector;
            EventPings.Observe(Public->PublicMatch.Generation,
                LDMinimapPing::PublicEvents(Public->PublicMatch,Cache.BossAppearCm.IsSet()?&BossAppear:nullptr),PingNow);
            // Item 13: the emblem changing hands.
            LDMinimapPing::HearEmblem(EventPings,EmblemBeat,Public->PublicMatch,PC->OwnerState.ContenderId,PingNow);
        }
        else{EventPings.Reset();EmblemBeat.Reset();}
        EventPings.Expire(PingNow);
    }
    // Death alone keeps a drag; it ends when panning is invalid or the owner moved to another match or life.
    if(bDragging&&(PC->IsFrontend()||!bGround||PC->OwnerState.Match!=DragMatch||PC->OwnerState.Life!=DragLife)){bDragging=false;}
}
int32 ULDMinimap::NativePaint(const FPaintArgs& A,const FGeometry& Allotted,const FSlateRect& C,FSlateWindowElementList& E,int32 L,const FWidgetStyle& S,bool Enabled) const
{
    const int32 Base=Super::NativePaint(A,Allotted,C,E,L,S,Enabled);
    const UWorld* World=GetWorld();
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(bFrozenForTeardown||!World||World->bIsTearingDown||!PC){return Base;}
    TRACE_CPUPROFILER_EVENT_SCOPE(LDMinimap_Paint);
    // Item 13: the emblem's beat as the HUD map heard it (the enlarged map hears nothing while hidden and replays nothing).
    const ULDMinimap* HeardMap=bEnlarged&&PC->HUDUI&&PC->HUDUI->Minimap?PC->HUDUI->Minimap.Get():this;
    const LDMinimapBeats::FEmblemBeat& Beat=HeardMap->EmblemBeat;
    const double BeatNow=FPlatformTime::Seconds();
    const double BeatAge=Beat.At>=0.?BeatNow-Beat.At:-1.;
    const bool bOwnLossBeat=Beat.Beat==LDMinimapBeats::EBeat::Handoff&&Beat.bOwnLoss&&BeatAge>=0.;
    const bool bFullFx=!(PC->Controls&&PC->Controls->bReduceCombatEffects);
    // The own loss shakes the whole map sideways (the camera-shake setting allows it).
    const float ShakePx=bOwnLossBeat&&PC->Controls&&PC->Controls->bCameraShake?LDMinimapBeats::FrameShake(BeatAge):0.f;
    const FVector2D AllottedSize=Allotted.GetLocalSize();
    const FGeometry G=ShakePx!=0.f
        ?Allotted.MakeChild(FVector2f(float(AllottedSize.X),float(AllottedSize.Y)),FSlateLayoutTransform(FVector2f(ShakePx,0.f)))
        :Allotted;
    const LDUIPaint::FContext Fx(E,Base,G);
    const FVector2D Size=G.GetLocalSize();const FSlateBrush* White=FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));const FLinearColor Ink(.02f,.03f,.03f,.92f);
    auto Box=[&](int32 Layer,const FVector2f& At,const FVector2f& Extent,const FLinearColor& Tint){FSlateDrawElement::MakeBox(E,Base+Layer,G.ToPaintGeometry(Extent,FSlateLayoutTransform(At)),White,ESlateDrawEffect::None,Tint);};
    auto Diamond=[&](int32 Layer,const FVector2f& At,float Edge,const FLinearColor& Tint){FSlateDrawElement::MakeRotatedBox(E,Base+Layer,G.ToPaintGeometry(FVector2f(Edge,Edge),FSlateLayoutTransform(At-FVector2f(Edge*.5f,Edge*.5f))),White,ESlateDrawEffect::None,UE_PI*.25f,TOptional<FVector2f>(),FSlateDrawElement::RelativeToElement,Tint);};
    auto Disc=[&](int32 Layer,const FVector2f& At,float Diameter,const FLinearColor& Tint){FSlateDrawElement::MakeBox(E,Base+Layer,G.ToPaintGeometry(FVector2f(Diameter,Diameter),FSlateLayoutTransform(At-FVector2f(Diameter*.5f,Diameter*.5f))),MinimapDiscBrush(),ESlateDrawEffect::None,Tint);};
    auto Lines=[&](int32 Layer,const TArray<FVector2f>& Points,const FLinearColor& Tint,float Thickness){FSlateDrawElement::MakeLines(E,Base+Layer,G.ToPaintGeometry(),Points,ESlateDrawEffect::None,Tint,true,Thickness);};
    E.PushClip(FSlateClippingZone(G));
    FBox2D Ground(ForceInit);FLDMinimapStatic& Cache=MinimapCache(StaticMap);
    const bool bGround=MinimapGroundBounds(GetWorld(),Ground);
    const FBox2D Region=bGround?MinimapRegion(*PC,Cache,GetWorld(),Ground):FBox2D(ForceInit);
    const LDMinimap::FView View=bGround?MinimapLiveView(*PC,Region,Size):LDMinimap::FView();
    Marks.Reset();
    // A named mark for the hover tag: its centre and how far from it the pointer still names it.
    auto Named=[this](const FVector2f& At,float Radius,FString Name,uint8 MarkRank=0)
    {if(!Name.IsEmpty()){Marks.Add(FMark{At,FMath::Max(Radius,6.f),MoveTemp(Name),MarkRank});}};
    const auto GoalMark=[&](const FVector2f& At,const TCHAR* Glyph,const FString& Name,bool bBlocked)
    {
        // Leave the centre for the seat marker; the same site can be hovered on the ring or the badge.
        const FVector2f Badge=At+FVector2f(0.f,-18.f);
        const auto Font=LDUIFonts::Font(LDUIFonts::ERole::Strong,11);
        const FVector2f Extent=LDRingPaint::MeasureKept(Glyph,Font);
        Disc(12,Badge,20.f,Ink);
        FSlateDrawElement::MakeText(E,Base+12,G.ToPaintGeometry(Extent,FSlateLayoutTransform(Badge-Extent*.5f)),
            Glyph,Font,ESlateDrawEffect::None,bBlocked?LDBroadcast::LiveRed:LDBroadcast::Gold);
        Named(At,11.f,Name,bBlocked?2:1);Named(Badge,10.f,Name,bBlocked?2:1);
    };
    if(View.IsValid())
    {
        // Every mark goes through the same view as the gestures; point glyphs stay upright at their mapped spot.
        auto Spot=[&View](const FVector& World){const FVector2D Local=LDMinimap::ToFrame(View,World);return FVector2f(float(Local.X),float(Local.Y));};
        // The north-up plane drawn through the view: a pure rotation about the view centre (none in 固定正北), so the area
        // layers keep one layout however the map turns.
        const FVector2D Span=Ground.GetSize();
        const FVector2f PlaneSize(float(Span.X*View.Scale),float(Span.Y*View.Scale));
        const FVector2f Pivot(float((View.Centre.X-Ground.Min.X)*View.Scale),float((View.Centre.Y-Ground.Min.Y)*View.Scale));
        const FGeometry Plane=G.MakeChild(PlaneSize,FSlateLayoutTransform(FVector2f(float(Size.X*.5),float(Size.Y*.5))-Pivot),
            FSlateRenderTransform(FMatrix2x2(float(View.Right.X),float(-View.Forward.X),float(View.Right.Y),float(-View.Forward.Y))),Pivot/PlaneSize);
        auto PlaneBox=[&](int32 Layer,const FVector2f& At,const FVector2f& Extent,const FLinearColor& Tint){FSlateDrawElement::MakeBox(E,Base+Layer,Plane.ToPaintGeometry(Extent,FSlateLayoutTransform(At)),White,ESlateDrawEffect::None,Tint);};
        // Everything is clipped to the shown region, turned with the view: the other region never shows.
        const FVector2f RegionAt(float((Region.Min.X-Ground.Min.X)*View.Scale),float((Region.Min.Y-Ground.Min.Y)*View.Scale));
        const FVector2D RegionSpan=Region.GetSize();const FVector2f RegionSize(float(RegionSpan.X*View.Scale),float(RegionSpan.Y*View.Scale));
        auto Corner=[&](double X,double Y){return FVector2f(G.LocalToAbsolute(FVector2D(Spot(FVector(X,Y,0.)))));};
        E.PushClip(FSlateClippingZone(Corner(Region.Min.X,Region.Min.Y),Corner(Region.Max.X,Region.Min.Y),Corner(Region.Min.X,Region.Max.Y),Corner(Region.Max.X,Region.Max.Y)));
        PlaneBox(1,RegionAt,RegionSize,LDMinimapRaster::GroundColor());
        if (const auto* Image = MinimapFindImage(Cache, Region); MinimapStaticCurrent(Cache, GetWorld()) && Image && Image->Texture.IsValid())
        {
            // The real street colours, darkened under the white wall lines so the markers carry the colour.
            FSlateDrawElement::MakeBox(E, Base+2, Plane.ToPaintGeometry(RegionSize, FSlateLayoutTransform(RegionAt)),
                &Image->Brush, ESlateDrawEffect::IgnoreTextureAlpha, LDInk::MapImageTint);
        }
        const FLDOwnerState& Own=PC->OwnerState;const bool bAlive=Own.LifePhase==ELDLifePhase::Alive;
        const ALDWorldViewRelay* Relay=bAlive?PC->LocalView():nullptr;const FLDObservedFrameRead Read=Relay?Relay->ReadObservedFrame():FLDObservedFrameRead();
        // Dynamic marks only come from the current authorized frame of this match and life; dead, stale or foreign frames draw none.
        const FLDWorldView* Frame=MinimapAuthorizedFrame(*PC,Read);
        const FBox2D CoverageBounds=LDObservation::MapCoverageBounds(GetWorld());
        uint64 FogSerial=0;
        if(CoverageBounds.bIsValid&&Relay&&Relay->ReadGroundFog(FogSerial)&&Cache.Coverage.IsValid()
            &&Cache.CoverageKey.Match==Own.Match&&Cache.CoverageKey.Life==Own.Life)
        {
            const FVector2f CoverageAt((CoverageBounds.Min-Ground.Min)*View.Scale);
            const FVector2f CoverageSize(CoverageBounds.GetSize()*View.Scale);
            FSlateDrawElement::MakeBox(E,Base+4,Plane.ToPaintGeometry(CoverageSize,FSlateLayoutTransform(CoverageAt)),
                &Cache.CoverageBrush,ESlateDrawEffect::NoGamma);
        }
        else { PlaneBox(4, RegionAt, RegionSize, LDMinimapRaster::FogColor()); }
        if(MinimapStaticReady(Cache,GetWorld(),{Region,Size,View.Scale,G.GetAccumulatedLayoutTransform().GetScale(),Cache.World}))
        {
            TRACE_CPUPROFILER_EVENT_SCOPE(LDMinimap_Sites);
            FSlateDrawElement::MakeBox(E,Base+3,Plane.ToPaintGeometry(Cache.RasterBrush.ImageSize,FSlateLayoutTransform(RegionAt-FVector2f(2.f))),
                &Cache.RasterBrush,ESlateDrawEffect::PreMultipliedAlpha|ESlateDrawEffect::NoGamma);
            // Capture: flag on the zone centre. Camps: small diamond or large bordered one. The final clears the field's
            // camps, Boss and flagpole play; its turfs and gates are drawn from the public match below.
            const ALDGameState* SitesPublic=GetWorld()?GetWorld()->GetGameState<ALDGameState>():nullptr;
            const bool bFinalField=SitesPublic&&SitesPublic->PublicMatch.Showdown.bStarted;
            const uint8 CampSegment=SitesPublic?SitesPublic->PublicMatch.Timeline.FieldSegment:0;
            // Every standing camp of a timed field segment has that segment's growth stage (LDHUD::StandingCampStage); a camp
            // diamond takes the own verdict of its tier there (the worst over the tier's species: the site's is not seen).
            const uint8 SiteStage=uint8(FMath::Max(0,SitesPublic?LDHUD::StandingCampStage(Cache.Content?&Cache.Content->Get().Parameters:nullptr,
                SitesPublic->PublicMatch.Timeline):0));
            const FLDProgressionView* ThreatProgression=Cache.Content?PC->ReadOwnProgression():nullptr;
            const bool bThreat=ThreatProgression&&PC->CombatView.Generation==Own.Match
                &&CampThreat.Observe(*ThreatProgression,PC->CombatView,*Cache.Content);
            // Phase 2D 饥饿猎场: the segment's hot zone, a pale amber wash under the camps around each hotspot centre; in the
            // last CAMP.HotspotSmokeLeadSec before the hotspot opens, grey smoke puffs rise on its rim (the street-corner
            // smoke column of the plan, here on the map).
            const FLDCampActivationView* Rotation=SitesPublic&&!bFinalField&&SitesPublic->PublicMatch.Generation==Own.Match
                &&SitesPublic->PublicMatch.CampActivation.bPlanned?&SitesPublic->PublicMatch.CampActivation:nullptr;
            if(Rotation&&Rotation->HotRadiusCm>0.f)
            {
                const float Diameter=FMath::Max(24.f,float(2.*double(Rotation->HotRadiusCm)*View.Scale));
                for(const FVector& Hot:Rotation->Hotspots){Disc(4,Spot(Hot),Diameter,LDInk::MapHotspot);}
                int64 SmokeNowMs=SitesPublic->PublicMatch.ServerNowMs;PC->ReadDemoAuthorityTimeMs(SmokeNowMs);
                const int64 FieldNow=LDMatchTimeline::FieldNowFromView(SitesPublic->PublicMatch.Timeline,SmokeNowMs);
                if(SitesPublic->PublicMatch.Timeline.Stage==ELDMatchStage::Field&&FieldNow>=Rotation->SmokeFromT&&FieldNow<Rotation->SmokeUntilT)
                {
                    const float Rise=float(FMath::Fmod(FPlatformTime::Seconds(),1.5)/1.5);
                    for(const FVector& Hot:Rotation->Hotspots)
                    {
                        for(int32 Rim=0;Rim<4;++Rim)
                        {
                            const float Angle=float(UE_DOUBLE_HALF_PI*Rim+UE_DOUBLE_PI*.25);
                            const FVector2f Foot=Spot(Hot)+FVector2f(FMath::Cos(Angle),FMath::Sin(Angle))*Diameter*.5f;
                            for(int32 Puff=0;Puff<3;++Puff)
                            {
                                const float Lift=FMath::Fmod(Rise+Puff/3.f,1.f);
                                Disc(5,Foot-FVector2f(0.f,14.f*Lift),5.f+4.f*Lift,LDInk::MapFootfall.CopyWithNewOpacity(.75f*(1.f-Lift)));
                            }
                        }
                    }
                }
            }
            for(FLDMinimapStatic::FSite Site:bFinalField?TArray<FLDMinimapStatic::FSite>():Cache.Sites)
            {
                // Phase 2D: a dormant camp stands nowhere this segment and shows no icon.
                if(Rotation&&!Site.CampId.IsNone()&&Rotation->IsDormant(Site.CampId)){continue;}
                // App Spec §5: an Upper camp stands as a Low camp and an Elite or Ancient camp as a Mid camp until its tier
                // opens (LDCampGrowth::StandInTier).
                const ELDDemoCampTier SiteTier=Site.Kind==FLDMinimapStatic::ESite::EliteCamp?ELDDemoCampTier::Elite
                    :Site.Kind==FLDMinimapStatic::ESite::AncientCamp?ELDDemoCampTier::Ancient
                    :Site.Kind==FLDMinimapStatic::ESite::UpperCamp?ELDDemoCampTier::Upper:ELDDemoCampTier::Low;
                if(LDCampGrowth::Gated(SiteTier)&&Cache.Content&&!LDCampGrowth::TierOpen(Cache.Content->Get().Parameters,SiteTier,CampSegment))
                {Site.Kind=LDCampGrowth::StandInTier(SiteTier)==ELDDemoCampTier::Low?FLDMinimapStatic::ESite::LowCamp:FLDMinimapStatic::ESite::MidCamp;}
                const FVector2f At=Spot(FVector(Site.Cm.X,Site.Cm.Y,0.));
                const FString SiteName=Site.Kind==FLDMinimapStatic::ESite::Capture?FString(LDTerms::CapturePoint)
                    :Site.Kind==FLDMinimapStatic::ESite::LowCamp?FString(LDTerms::CampLow)
                    :Site.Kind==FLDMinimapStatic::ESite::MidCamp?FString(LDTerms::CampMid)
                    :Site.Kind==FLDMinimapStatic::ESite::HighCamp?FString(LDTerms::CampHigh)
                    :Site.Kind==FLDMinimapStatic::ESite::UpperCamp?FString(LDTerms::CampUpper)
                    :Site.Kind==FLDMinimapStatic::ESite::EliteCamp?FString(LDTerms::CampElite)
                    :Site.Kind==FLDMinimapStatic::ESite::AncientCamp?FString(TEXT("远古野怪"))
                    :Site.Kind==FLDMinimapStatic::ESite::BossWaypoint?FString::Printf(TEXT("%s巡逻点"),
                        Cache.Content?*LDHUD::ContentName(&Cache.Content->Get(),Cache.Content->Get().Boss.Id):LDTerms::Boss)
                    :FString(LDTerms::Dorm);
                const float SiteRadius=Site.Kind==FLDMinimapStatic::ESite::AncientCamp?10.f:Site.Kind==FLDMinimapStatic::ESite::EliteCamp?8.f:7.f;
                const ELDDemoCampTier ShownTier=Site.Kind==FLDMinimapStatic::ESite::MidCamp?ELDDemoCampTier::Mid
                    :Site.Kind==FLDMinimapStatic::ESite::HighCamp?ELDDemoCampTier::High:Site.Kind==FLDMinimapStatic::ESite::UpperCamp?ELDDemoCampTier::Upper
                    :Site.Kind==FLDMinimapStatic::ESite::EliteCamp?ELDDemoCampTier::Elite:Site.Kind==FLDMinimapStatic::ESite::AncientCamp?ELDDemoCampTier::Ancient
                    :ELDDemoCampTier::Low;
                const ELDCampThreat SiteVerdict=bThreat?CampThreat.TierVerdict(ShownTier,SiteStage):ELDCampThreat::Unknown;
                // One step dimmer than the verdict ink, so the own marker and the contenders stand above the camps.
                const FLinearColor CampVerdictInk=SiteVerdict==ELDCampThreat::Unknown?LDHUDStyle::CampBandInk(0):LDCampThreat::Ink(SiteVerdict);
                const FLinearColor CampInk(CampVerdictInk.R*LDHUDStyle::MinimapCampShade,CampVerdictInk.G*LDHUDStyle::MinimapCampShade,
                    CampVerdictInk.B*LDHUDStyle::MinimapCampShade,CampVerdictInk.A);
                if (Frame && !Site.CampId.IsNone() && Frame->WitnessedEmptyCamps.Contains(Site.CampId))
                {
                    Named(At,SiteRadius,SiteName+TEXT(" · 已清空"));
                    const float Radius = Site.Kind == FLDMinimapStatic::ESite::LowCamp ? 4.5f
                        : Site.Kind == FLDMinimapStatic::ESite::MidCamp ? 6.5f
                        : Site.Kind == FLDMinimapStatic::ESite::HighCamp ? 8.5f
                        : Site.Kind == FLDMinimapStatic::ESite::UpperCamp ? 9.75f
                        : Site.Kind == FLDMinimapStatic::ESite::EliteCamp ? 11.f : 14.f;
                    TArray<FVector2f> Outline{At+FVector2f(0.f,-Radius), At+FVector2f(Radius,0.f),
                        At+FVector2f(0.f,Radius), At+FVector2f(-Radius,0.f), At+FVector2f(0.f,-Radius)};
                    Lines(6, Outline, LDInk::MapOutline, 1.5f);
                    continue;
                }
                switch(Site.Kind)
                {
                case FLDMinimapStatic::ESite::Capture:Box(5,At+FVector2f(-.75f,-9.f),FVector2f(1.5f,9.5f),LDInk::MapFlagPole);Box(6,At+FVector2f(.75f,-9.f),FVector2f(6.f,4.f),LDInk::MapRed);break;
                // Camps grow with their tier and wear the own verdict's colour, the same as their level badges.
                case FLDMinimapStatic::ESite::LowCamp:Diamond(5,At,6.5f,Ink);Diamond(6,At,4.5f,CampInk);break;
                case FLDMinimapStatic::ESite::MidCamp:Diamond(5,At,8.75f,Ink);Diamond(6,At,6.5f,CampInk);break;
                case FLDMinimapStatic::ESite::HighCamp:Diamond(5,At,11.f,Ink);Diamond(6,At,8.5f,CampInk);Diamond(7,At,3.f,Ink);break;
                case FLDMinimapStatic::ESite::UpperCamp:Diamond(5,At,12.5f,Ink);Diamond(6,At,9.75f,CampInk);Diamond(7,At,3.75f,Ink);break;
                case FLDMinimapStatic::ESite::EliteCamp:Diamond(5,At,14.f,Ink);Diamond(6,At,11.f,CampInk);Diamond(7,At,4.5f,LDInk::MapEliteCore);break;
                case FLDMinimapStatic::ESite::AncientCamp:Diamond(5,At,17.f,Ink);Diamond(6,At,14.f,CampInk);Diamond(7,At,8.f,Ink);Diamond(8,At,4.f,CampInk);break;
                // Dorm: a small bed, a white pillow on a blue frame.
                case FLDMinimapStatic::ESite::Dorm:Box(5,At-FVector2f(6.f,4.f),FVector2f(12.f,8.f),Ink);Box(6,At-FVector2f(5.f,3.f),FVector2f(10.f,6.f),LDInk::MapDorm);Box(7,At-FVector2f(5.f,3.f),FVector2f(3.f,6.f),LDInk::MapPaper);break;
                // Boss patrol point: a gold dot on an ink disc.
                case FLDMinimapStatic::ESite::BossWaypoint:Disc(5,At,8.f,Ink);Disc(6,At,5.f,LDInk::MapBossPoint);break;
                }
                // 摸底 (owner-only camp layer): the camp's remaining HP under its diamond, an orange dot while someone fights it.
                if(const FLDScoutCampView* Scout=Site.CampId.IsNone()?nullptr:Own.Pacing.ScoutCamps.FindByPredicate(
                    [&Site](const FLDScoutCampView& Row){return Row.CampId==Site.CampId;}))
                {
                    const float W=16.f,Frac=float(Scout->HealthPercent)/100.f;
                    Box(8,At+FVector2f(-W*.5f-1.f,10.f),FVector2f(W+2.f,4.f),Ink);
                    Box(9,At+FVector2f(-W*.5f,11.f),FVector2f(W*Frac,2.f),FMath::Lerp(LDInk::MapRed,LDInk::MapGreen,Frac));
                    if(Scout->bFighting){Disc(9,At+FVector2f(W*.5f+4.f,12.f),2.5f,LDInk::MapFighting);}
                    Named(At,SiteRadius,FString::Printf(TEXT("%s · 剩 %d%%%s"),*SiteName,int32(Scout->HealthPercent),Scout->bFighting?TEXT(" · 有人在打"):TEXT("")));
                }
                else{Named(At,SiteRadius,SiteName);}
            }
        }
        // D26: the current public airdrop, a crate on an orange plate (outlined while it is only announced).
        if(const auto* Public=GetWorld()?GetWorld()->GetGameState<ALDGameState>():nullptr)
        {
            const FLDAirdropView& Drop=Public->PublicMatch.Airdrop;
            // D27: the public 上热搜 circle, a dashed red ring of the approved radius around the published fuzzy centre.
            const FLDLeaderView& Notice=Public->PublicMatch.Leader;
            // A rumor day's runner-up gets the same ring around its own fuzzy centre.
            if(Public->PublicMatch.Generation==Own.Match&&Cache.LeaderRadiusCm>0)
            {
                const TPair<FGuid,FVector> Trending[]={{Notice.Leader,Notice.CircleCentreCm},{Notice.RunnerUp,Notice.RunnerUpCentreCm}};
                for(const TPair<FGuid,FVector>& One:Trending)
                {
                    if(!One.Key.IsValid()){continue;}
                    TArray<FVector2f> Ring;
                    for(int32 Step=0;Step<=40;++Step){const double Angle=UE_DOUBLE_TWO_PI*Step/40.;Ring.Add(Spot(One.Value+FVector(FMath::Cos(Angle),FMath::Sin(Angle),0.)*Cache.LeaderRadiusCm));}
                    FSlateDrawElement::MakeDashedLines(E,Base+5,G.ToPaintGeometry(),MoveTemp(Ring),ESlateDrawEffect::None,LDInk::MapAlarm,2.f,5.f);
                }
            }
            // 天降横财: the hotspot's own drops draw like the field airdrop.
            for(const FLDAirdropView* Shown:{&Drop,&Public->PublicMatch.Daily.RainDrop})
            if(Public->PublicMatch.Generation==Own.Match&&(Shown->Phase==ELDAirdropPhase::Announced||Shown->Phase==ELDAirdropPhase::Landed))
            {
                const FLDAirdropView& Each=*Shown;
                const FVector2f At=Spot(Each.PositionCm);const FLinearColor Orange=ALDAirdropMarker::Color();
                Box(5,At-FVector2f(7.f,7.f),FVector2f(14.f,14.f),Ink);Box(6,At-FVector2f(6.f,6.f),FVector2f(12.f,12.f),Orange);
                if(Each.Phase==ELDAirdropPhase::Landed){Box(7,At-FVector2f(4.f,4.f),FVector2f(8.f,8.f),LDInk::MapCrate);Box(7,At-FVector2f(4.f,.75f),FVector2f(8.f,1.5f),Ink);}
                else{Box(7,At-FVector2f(4.f,4.f),FVector2f(8.f,8.f),Ink);}
                Named(At,9.f,Each.Phase==ELDAirdropPhase::Landed?FString(LDTerms::AirdropLanded):FString(LDTerms::Airdrop)+TEXT(" · 快到了"));
            }
            if(Public->PublicMatch.Generation==Own.Match)
            {
                const int32 OwnZoneSeat=LDHUD::SeatOf(Public->DemoLobby,Own.ContenderId);
                const FLinearColor OwnZoneInk=OwnZoneSeat!=INDEX_NONE?LDBroadcast::SeatInk(uint8(OwnZoneSeat)):LDBroadcast::Orange;
                // Phase 2B: every objective row of the segment (F1's two flags, the arena, the F3 dock and its black box). A
                // circle is dashed while announced and solid while open.
                for(const FLDObjectiveView& Objective:Public->PublicMatch.Objectives)
                {
                    if((Objective.Phase!=ELDObjectivePhase::Announced&&Objective.Phase!=ELDObjectivePhase::Open)||Objective.RadiusCm<=0.f){continue;}
                    const bool bEscort=Objective.Kind==ELDObjectiveKind::Escort;
                    TArray<FVector2f> Ring;
                    for(int32 Step=0;Step<=32;++Step){const double Angle=UE_DOUBLE_TWO_PI*Step/32.;Ring.Add(Spot(Objective.CentreCm+FVector(FMath::Cos(Angle),FMath::Sin(Angle),0.)*double(Objective.RadiusCm)));}
                    // The escort's dock lights green; the box is hazard yellow, never the final's gold emblem.
                    const FLinearColor Gold=bEscort?LDBroadcast::DockGreen.CopyWithNewOpacity(.95f):LDInk::MapGoldSoft;
                    // 画地: the own zone contests this open mini flag: its edge reads in the own seat ink.
                    const bool bOwnZone=Objective.Kind==ELDObjectiveKind::MiniFlag
                        &&(Own.Pacing.ZoneContestMask&FLDOwnerPacingView::ZoneObjectiveBitOf(Objective.Slot))!=0;
                    if(Objective.Phase==ELDObjectivePhase::Announced){FSlateDrawElement::MakeDashedLines(E,Base+5,G.ToPaintGeometry(),MoveTemp(Ring),ESlateDrawEffect::None,Gold,2.f,4.f);}
                    else{Lines(5,Ring,bOwnZone?OwnZoneInk:Gold,2.f);}
                    const bool bFlagObjective=Objective.Kind==ELDObjectiveKind::MiniFlag;
                    const bool bOpen=Objective.Phase==ELDObjectivePhase::Open;
                    int64 NowMs=0;
                    const APawn* Pawn=PC->GetPawn();
                    const bool bProtected=bFlagObjective&&bOpen&&Pawn&&PC->ReadDemoAuthorityTimeMs(NowMs)
                        &&LDHUD::OwnProtected(Own,true,NowMs)&&Objective.ContainsFoot(Pawn->GetActorLocation());
                    const bool bBlocked=bProtected||(bFlagObjective&&bOpen&&Objective.bContested)||(bEscort&&bOpen&&Objective.bDeliverHeld);
                    const FString Name=bBlocked?LDHUD::ObjectivePlateName(Objective,nullptr,bProtected)
                        :FString(bFlagObjective?LDTerms::MiniFlag:bEscort?LDTerms::EscortDock:LDTerms::Arena)+(bOpen?TEXT(""):TEXT(" · 快开了"));
                    GoalMark(Spot(Objective.CentreCm),bFlagObjective?LDTerms::FlagGlyph:bEscort?LDTerms::DockGlyph:LDTerms::ArenaGlyph,Name,bBlocked);
                    if(bEscort&&bOpen)
                    {
                        // The black box: a hazard-yellow square with a black band where it lies or at its carrier's public marker.
                        const FVector2f At=Spot(Objective.BoxCm);
                        Box(6,At-FVector2f(6.f,6.f),FVector2f(12.f,12.f),Ink);Box(7,At-FVector2f(5.f,5.f),FVector2f(10.f,10.f),LDBroadcast::HazardYellow);
                        Box(8,At-FVector2f(5.f,1.f),FVector2f(10.f,2.f),Ink);
                        int64 BoxNowMs=0;
                        const LDHUD::FSonarLook BoxSonar=LDHUD::SonarLook(Objective.Ping,Objective.Carrier.IsValid(),PC->ReadDemoAuthorityTimeMs(BoxNowMs),BoxNowMs);
                        FString BoxLabel=Objective.Carrier.IsValid()?FString(LDTerms::EscortBox)+TEXT(" · 被扛走"):FString(LDTerms::EscortBox);
                        // Phase 2F: the box's sonar pulse, live exposure and overheat, as for the final's emblem.
                        if(BoxSonar.bShown&&!BoxSonar.Tag.IsEmpty()){BoxLabel+=TEXT(" · ")+BoxSonar.Tag;}
                        // The box's earlier pulses fade where they were, as for the final's emblem.
                        if(PC->HUDUI)
                        {
                            for(const LDHUD::FSonarEchoes::FEcho& Echo:PC->HUDUI->GetSonarEchoes().Echoes)
                            {
                                const float Alpha=Echo.Key==~uint64(Objective.Serial)?LDHUD::FSonarEchoes::Alpha(Echo,BoxNowMs):0.f;
                                if(Alpha<=0.f){continue;}
                                const FVector2f Was=Spot(Echo.At);
                                Lines(7,TArray<FVector2f>{Was+FVector2f(-4.f,-4.f),Was+FVector2f(4.f,-4.f),Was+FVector2f(4.f,4.f),Was+FVector2f(-4.f,4.f),Was+FVector2f(-4.f,-4.f)},
                                    LDBroadcast::HazardYellow.CopyWithNewOpacity(.7f*Alpha),1.5f);
                            }
                        }
                        if(BoxSonar.bLive||BoxSonar.bOverheated)
                        {
                            Lines(9,TArray<FVector2f>{At+FVector2f(-8.f,-8.f),At+FVector2f(8.f,-8.f),At+FVector2f(8.f,8.f),At+FVector2f(-8.f,8.f),At+FVector2f(-8.f,-8.f)},LDBroadcast::LiveRed,1.5f);
                        }
                        Named(At,9.f,BoxLabel);
                    }
                }
                // Turf Rush (App Spec §2.2): the turf in its state colour, the delivery gate as a dashed white ring and the emblem
                // as a gold diamond (a carrier's at his last public position). The one goal of the guidance (LDHUD::TurfBar)
                // pulses: the turf while it is to be sprayed, the carrier's marker and the gate while someone else carries,
                // the gate in gold while the player carries, the emblem on the ground while it lies there.
                const FLDPublicMatchView& Match=Public->PublicMatch;
                if(Match.Showdown.bStarted)
                {
                    const auto Circle=[&](const FVector& Centre,double RadiusCm,int32 Steps)
                    {
                        TArray<FVector2f> Ring;
                        for(int32 Step=0;Step<=Steps;++Step){const double Angle=UE_DOUBLE_TWO_PI*Step/Steps;Ring.Add(Spot(Centre+FVector(FMath::Cos(Angle),FMath::Sin(Angle),0.)*RadiusCm));}
                        return Ring;
                    };
                    int64 TurfNowMs=0;const bool bTurfClock=PC->ReadDemoAuthorityTimeMs(TurfNowMs);
                    const LDHUD::FTurfBarView Guide=LDHUD::TurfBar(Match,Own.ContenderId,[&](const FGuid& Id){return LDHUD::SeatOf(Public->DemoLobby,Id);},bTurfClock,TurfNowMs);
                    const float GoalPulse=float(FMath::Fmod(FPlatformTime::Seconds()*1.2,1.));
                    const FLinearColor Gold(1.f,.80f,.20f);
                    const auto Flash=[&](const FVector& Centre,double RadiusCm,const FLinearColor& Tint)
                    {
                        const double Base0=FMath::Max(RadiusCm,8./FMath::Max(View.Scale,1e-6));
                        Lines(6,Circle(Centre,Base0*(1.+.9*GoalPulse),32),Tint.CopyWithNewOpacity(.85f*(1.f-GoalPulse)),2.5f);
                    };
                    if(Match.TurfRadiusCm>0.f)
                    {
                        Lines(5,Circle(Match.TurfCentreCm,Match.TurfRadiusCm,32),ALDCaptureMarker::ColorFor(Match.CircleState),3.f);
                        const bool bSpray=Guide.Goal==LDHUD::ETurfGoal::Spray;
                        if(bSpray||Guide.Goal==LDHUD::ETurfGoal::Wait)
                        {
                            const APawn* Pawn=PC->GetPawn();
                            const bool bProtected=bSpray&&Pawn&&LDHUD::OwnProtected(Own,bTurfClock,TurfNowMs)
                                &&FVector::DistSquared2D(Pawn->GetActorLocation(),Match.TurfCentreCm)<=FMath::Square(double(Match.TurfRadiusCm));
                            GoalMark(Spot(Match.TurfCentreCm),LDTerms::TurfGlyph,bProtected?FString(LDTerms::SiteProtected):Guide.Head,
                                bProtected||Guide.bOwnFrozen);
                        }
                        else{Named(Spot(Match.TurfCentreCm),10.f,LDTerms::CapturePoint);}
                        // 画地: the own zone covers the turf (bit 0), so its edge is doubled in the own seat ink (the own map only).
                        if((Own.Pacing.ZoneContestMask&1u)!=0){Lines(6,Circle(Match.TurfCentreCm,Match.TurfRadiusCm,32),OwnZoneInk,1.5f);}
                        if(Guide.Goal==LDHUD::ETurfGoal::Spray||Guide.Goal==LDHUD::ETurfGoal::Wait){Flash(Match.TurfCentreCm,Match.TurfRadiusCm,FLinearColor::White);}
                    }
                    // Match point: someone one delivery from the win carries the emblem, so the gate glows gold too.
                    const bool bMatchPoint=!Guide.MatchPointSeats.IsEmpty();
                    LDHUD::FTurfDefense Defense=PC->HUDUI?PC->HUDUI->GetTurfDefense():LDHUD::FTurfDefense();
                    const APawn* Defender=PC->GetPawn();
                    const FVector Feet=Defender?Defender->GetActorLocation():FVector::ZeroVector;
                    const TCHAR* GateNote=Defense.Observe(Match,Own,bTurfClock&&Defender?&Feet:nullptr,TurfNowMs);
                    for(const FLDDeliveryGateView& Gate:Match.Gates)
                    {
                        FSlateDrawElement::MakeDashedLines(E,Base+5,G.ToPaintGeometry(),Circle(Gate.CentreCm,Gate.RadiusCm,24),ESlateDrawEffect::None,LDInk::MapGate,2.f,4.f);
                        const bool bOwnGoal=Guide.Goal==LDHUD::ETurfGoal::Deliver;
                        if(bOwnGoal||*GateNote)
                        {
                            const bool bHeld=bOwnGoal?Guide.bOwnFrozen:Match.Emblems[0].bDeliverHeld;
                            GoalMark(Spot(Gate.CentreCm),LDTerms::GateGlyph,bOwnGoal?Guide.Head:FString(GateNote),bHeld);
                        }
                        else{Named(Spot(Gate.CentreCm),10.f,TEXT("栈桥交章点"));}
                        if(bOwnGoal||bMatchPoint){Lines(6,Circle(Gate.CentreCm,Gate.RadiusCm,24),Gold.CopyWithNewOpacity(.95f),3.f);}
                        if(bOwnGoal||bMatchPoint||Guide.Goal==LDHUD::ETurfGoal::Intercept){Flash(Gate.CentreCm,Gate.RadiusCm,Gold);}
                    }
                    // Phase 2F 加速带: the final_boost_* pads as green chevrons (none placed: nothing drawn).
                    for(const FVector& Pad:Match.Showdown.BoostPadsCm)
                    {
                        const FVector2f At=Spot(Pad);
                        Lines(7,TArray<FVector2f>{At+FVector2f(-6.f,4.f),At+FVector2f(0.f,-3.f),At+FVector2f(6.f,4.f)},LDBroadcast::DockGreen,2.5f);
                        Lines(7,TArray<FVector2f>{At+FVector2f(-6.f,0.f),At+FVector2f(0.f,-7.f),At+FVector2f(6.f,0.f)},LDBroadcast::DockGreen,2.5f);
                        Named(At,9.f,LDTerms::BoostPad);
                    }
                    // Phase 2F 声呐脉冲: the earlier pulses' fading footprints, and under a carried marker the ring counting down to
                    // the next pulse (red and whole while live).
                    if(PC->HUDUI)
                    {
                        for(const LDHUD::FSonarEchoes::FEcho& Echo:PC->HUDUI->GetSonarEchoes().Echoes)
                        {
                            const float Alpha=Match.Emblems.ContainsByPredicate([&Echo](const FLDEmblemView& Each){return Each.Serial==Echo.Key;})
                                ?LDHUD::FSonarEchoes::Alpha(Echo,TurfNowMs):0.f;
                            if(Alpha<=0.f){continue;}
                            const FVector2f At=Spot(Echo.At);
                            Lines(7,TArray<FVector2f>{At+FVector2f(0.f,-5.f),At+FVector2f(5.f,0.f),At+FVector2f(0.f,5.f),At+FVector2f(-5.f,0.f),At+FVector2f(0.f,-5.f)},
                                Gold.CopyWithNewOpacity(.7f*Alpha),1.5f);
                        }
                    }
                    // Item 13 (加强): the watched emblem's beat. Every point drawn is public: the new marker arrives at the emblem's
                    // sonar point, the old one dissolves at the carrier's last sonar point, and nothing travels between them.
                    TRACE_CPUPROFILER_EVENT_SCOPE(LDMinimap_EmblemBeat);
                    const bool bWatched=Match.Emblems.Num()==1;
                    const auto SeatInkOf=[&](const FGuid& Id)
                    {
                        const int32 CarrierSeat=LDHUD::SeatOf(Public->DemoLobby,Id);
                        return CarrierSeat>=0&&CarrierSeat<8?LDBroadcast::SeatInk(uint8(CarrierSeat)):LDInk::MapGold;
                    };
                    const auto DiamondLoop=[](const FVector2f& Centre,float Radius)
                    {
                        return TArray<FVector2f>{Centre+FVector2f(0.f,-Radius),Centre+FVector2f(Radius,0.f),Centre+FVector2f(0.f,Radius),
                            Centre+FVector2f(-Radius,0.f),Centre+FVector2f(0.f,-Radius)};
                    };
                    const auto CircleLoop=[](const FVector2f& Centre,float Radius)
                    {
                        TArray<FVector2f> Loop;Loop.Reserve(33);
                        for(int32 Step=0;Step<=32;++Step){const float Angle=float(UE_DOUBLE_TWO_PI*Step/32.);Loop.Add(Centre+FVector2f(FMath::Cos(Angle),FMath::Sin(Angle))*Radius);}
                        return Loop;
                    };
                    // The emblem's core: a gold square on an ink one (12 / 9 px), scaled about its centre.
                    const auto EmblemCore=[&](const FVector2f& Centre,float Scale,float Alpha)
                    {
                        Box(8,Centre-FVector2f(6.f,6.f)*Scale,FVector2f(12.f,12.f)*Scale,Ink.CopyWithNewOpacity(Ink.A*Alpha));
                        Box(9,Centre-FVector2f(4.5f,4.5f)*Scale,FVector2f(9.f,9.f)*Scale,Gold.CopyWithNewOpacity(Alpha));
                    };
                    constexpr float DiamondR=LDMinimapBeats::DiamondRadius;
                    // The old marker: its four seat-ink edges drift apart where it stood and fade, its core shrinking with them.
                    if(bWatched&&Beat.OldAt>=0.&&Beat.OldCarrier.IsValid())
                    {
                        const LDMinimapBeats::FDissolve Gone=LDMinimapBeats::DissolveAt(BeatNow-Beat.OldAt,Beat.Beat==LDMinimapBeats::EBeat::Drop);
                        if(Gone.bShown)
                        {
                            const FVector2f OldSpot=Spot(Beat.OldCm);
                            const FLinearColor OldInk=SeatInkOf(Beat.OldCarrier);
                            for(int32 Side=0;Side<4;++Side)
                            {
                                FVector2D EdgeFrom,EdgeTo;
                                LDMinimapBeats::DissolvedEdge(Gone,Side,FVector2D(OldSpot),DiamondR,EdgeFrom,EdgeTo);
                                const TArray<FVector2f> Piece{FVector2f(EdgeFrom),FVector2f(EdgeTo)};
                                Lines(9,Piece,Ink.CopyWithNewOpacity(.8f*Gone.Alpha),LDMinimapBeats::DiamondBedWidth);
                                Lines(9,Piece,OldInk.CopyWithNewOpacity(Gone.Alpha),LDMinimapBeats::DiamondWidth);
                            }
                            EmblemCore(OldSpot,Gone.CoreScale,Gone.Alpha);
                        }
                    }
                    for(const FLDEmblemView& Emblem:Match.Emblems)
                    {
                        const FVector2f At=Spot(Emblem.PositionCm);
                        const bool bCarried=Emblem.Carrier.IsValid();
                        const bool bArriving=bWatched&&bCarried&&BeatAge>=0.&&BeatAge<LDMinimapBeats::ArriveSeconds
                            &&(Beat.Beat==LDMinimapBeats::EBeat::Handoff||Beat.Beat==LDMinimapBeats::EBeat::Pickup);
                        const bool bDropping=bWatched&&!bCarried&&BeatAge>=0.&&Beat.Beat==LDMinimapBeats::EBeat::Drop;
                        const LDMinimapBeats::FArrival Arrival=bArriving?LDMinimapBeats::ArrivalAt(BeatAge):LDMinimapBeats::FArrival();
                        const LDHUD::FSonarLook Sonar=LDHUD::SonarLook(Emblem.Ping,bCarried,bTurfClock,TurfNowMs);
                        if(Sonar.bShown)
                        {
                            // The countdown ring grows back clockwise as a new carrier's marker arrives.
                            const float Fraction=(Sonar.bLive||Sonar.bOverheated?1.f:Sonar.Ring)*Arrival.Regrow;
                            if(Fraction>0.f)
                            {
                                TArray<FVector2f> Arc;
                                const int32 Steps=FMath::Max(1,FMath::CeilToInt32(32.f*Fraction));
                                for(int32 Step=0;Step<=Steps;++Step){const float Angle=-UE_HALF_PI+float(UE_TWO_PI)*Fraction*float(Step)/float(Steps);Arc.Add(At+FVector2f(FMath::Cos(Angle),FMath::Sin(Angle))*16.f);}
                                Lines(8,Arc,Sonar.bLive||Sonar.bOverheated?LDBroadcast::LiveRed:Gold,1.5f);
                            }
                        }
                        float CoreScale=Arrival.CoreScale,CoreLift=0.f;
                        if(bCarried)
                        {
                            // The carried diamond in the carrier's seat ink over an ink bed; a new one is traced clockwise from
                            // the top with a white head after a white core flash and a seat-ink ring leaving the point, then
                            // bursts outwards once.
                            const FLinearColor SeatLine=SeatInkOf(Emblem.Carrier);
                            if(bArriving&&bFullFx)
                            {
                                if(Arrival.FlashAlpha>0.f){Disc(10,At,Arrival.FlashDiameter,FLinearColor::White.CopyWithNewOpacity(Arrival.FlashAlpha));}
                                const FVector2D Seed(At);const FVector2D SeedHalf(LDMinimapBeats::OutFrom,LDMinimapBeats::OutFrom);
                                const FBox2D SeedBox(Seed-SeedHalf,Seed+SeedHalf);
                                const float Grow=LDMinimapBeats::OutTo/LDMinimapBeats::OutFrom;
                                LDFx::Burst(Fx,Base+8,SeedBox,Ink.CopyWithNewOpacity(.6f),BeatAge,Grow,LDMinimapBeats::OutRingSeconds,3.5f,true);
                                LDFx::Burst(Fx,Base+8,SeedBox,SeatLine,BeatAge,Grow,LDMinimapBeats::OutRingSeconds,1.5f,true);
                            }
                            if(Arrival.Trace>=1.f)
                            {
                                Lines(9,DiamondLoop(At,DiamondR),Ink.CopyWithNewOpacity(.8f),LDMinimapBeats::DiamondBedWidth);
                                Lines(9,DiamondLoop(At,DiamondR),SeatLine,LDMinimapBeats::DiamondWidth);
                            }
                            else if(Arrival.Trace>0.f)
                            {
                                Lines(9,DiamondLoop(At,DiamondR),Ink.CopyWithNewOpacity(.8f*Arrival.TraceBed),LDMinimapBeats::DiamondBedWidth);
                                TArray<FVector2D> Traced;
                                const FVector2D Head=LDMinimapBeats::DiamondTrace(FVector2D(At),DiamondR,Arrival.Trace,Traced);
                                TArray<FVector2f> TracedLine;TracedLine.Reserve(Traced.Num());
                                for(const FVector2D& Point:Traced){TracedLine.Add(FVector2f(Point));}
                                if(TracedLine.Num()>=2){Lines(9,TracedLine,SeatLine,LDMinimapBeats::DiamondWidth);}
                                if(bFullFx)
                                {
                                    Disc(10,FVector2f(Head),8.f,FLinearColor::White.CopyWithNewOpacity(.25f));
                                    Disc(10,FVector2f(Head),4.5f,FLinearColor::White.CopyWithNewOpacity(.95f));
                                }
                            }
                            if(bFullFx&&Arrival.BurstAlpha>0.f)
                            {Lines(10,DiamondLoop(At,DiamondR*Arrival.BurstScaleNow),SeatLine.CopyWithNewOpacity(Arrival.BurstAlpha),1.5f);}
                        }
                        else if(bWatched)
                        {
                            // On the ground: the core lifts, falls back past its size and rings the ground once; after the drop's
                            // gather ping two slow rings pulse from it half a beat apart over a breathing gold glow.
                            if(bDropping)
                            {
                                const LDMinimapBeats::FDrop Fall=LDMinimapBeats::DropAt(BeatAge);
                                CoreScale=Fall.CoreScale;CoreLift=Fall.CoreLift;
                                if(Fall.bRing)
                                {
                                    Lines(8,CircleLoop(At,Fall.RingRadius),Ink.CopyWithNewOpacity(Fall.RingBed),3.f);
                                    Lines(8,CircleLoop(At,Fall.RingRadius),LDInk::MapGold.CopyWithNewOpacity(Fall.RingAlpha),1.5f);
                                }
                            }
                            if(Beat.GroundAt>=0.)
                            {
                                const LDMinimapBeats::FGroundPulse Pulse=LDMinimapBeats::GroundPulseAt(BeatNow-Beat.GroundAt);
                                for(int32 PulseRing=0;PulseRing<(bFullFx?2:1);++PulseRing)
                                {
                                    if(!Pulse.bRing[PulseRing]){continue;}
                                    Lines(6,CircleLoop(At,Pulse.Radius[PulseRing]),Ink.CopyWithNewOpacity(.45f*Pulse.Alpha[PulseRing]),3.4f);
                                    Lines(6,CircleLoop(At,Pulse.Radius[PulseRing]),LDInk::MapGold.CopyWithNewOpacity(Pulse.Alpha[PulseRing]),1.6f);
                                }
                                if(bFullFx&&Pulse.Glow>0.f)
                                {
                                    const FBox2D GlowCore(FVector2D(At)-FVector2D(1.,1.),FVector2D(At)+FVector2D(1.,1.));
                                    Fx.Halo(Base+7,LDUIPaint::EShape::Circle,GlowCore,1.f,LDInk::MapGold.CopyWithNewOpacity(Pulse.Glow),LDMinimapBeats::GlowReach);
                                }
                            }
                        }
                        EmblemCore(At-FVector2f(0.f,CoreLift),CoreScale,1.f);
                        FString Label=bCarried
                            ?FString::Printf(TEXT("徽章 · %s 带着"),*(Emblem.Carrier==Own.ContenderId?FString(TEXT("你")):LDHUD::ObservedContenderName(Public->DemoLobby,Emblem.Carrier)))
                            :FString(TEXT("徽章"));
                        if(Sonar.bShown&&!Sonar.Tag.IsEmpty()){Label+=TEXT(" · ")+Sonar.Tag;}
                        if(Guide.Goal==LDHUD::ETurfGoal::Intercept||Guide.Goal==LDHUD::ETurfGoal::Pickup)
                        {
                            if(!*GateNote){GoalMark(At,LDTerms::EmblemGlyph,Label,false);}
                            else{Named(At,12.f,Label);}
                            // The 1.2 Hz goal flash stays on a carried emblem once its new marker has arrived; on the ground the
                            // slow ground pulse replaces it, so lying and carried read apart at a glance.
                            if(!bWatched||(bCarried&&!bArriving)){Flash(Emblem.PositionCm,0.,Gold);}
                        }
                        else{Named(At,12.f,Label);}
                    }
                }
                // P6 spec §11.3: the delivery lockers out now (public), a brown box with a pale lid while someone holds it.
                for(const FLDLockerView& Locker:Public->PublicMatch.Lockers)
                {
                    const FVector2f At=Spot(Locker.PositionCm);
                    Box(5,At-FVector2f(6.f,6.f),FVector2f(12.f,12.f),Ink);
                    Box(6,At-FVector2f(5.f,5.f),FVector2f(10.f,10.f),LDInk::MapLocker);
                    if(Locker.bChanneling){Box(7,At-FVector2f(5.f,5.f),FVector2f(10.f,3.f),LDInk::MapLockerOpen);}
                    Named(At,8.f,FString(LDTerms::Locker)+(Locker.bChanneling?TEXT(" · 有人在开"):TEXT("")));
                }
                // #198 outer §5: an open camp marker, a marker-violet ring around its camp diamond.
                for(const FLDFieldMarkerView& Marker:Public->PublicMatch.Markers)
                {
                    if(Marker.Phase!=ELDFieldMarkerPhase::Revealed){continue;}
                    const FVector2f At=Spot(Marker.PositionCm);TArray<FVector2f> Ring;
                    for(int32 Step=0;Step<=24;++Step){const float Angle=float(UE_DOUBLE_TWO_PI*Step/24.);Ring.Add(At+FVector2f(FMath::Cos(Angle),FMath::Sin(Angle))*18.f);}
                    Lines(7,Ring,LDHUD::MarkerColor(),2.5f);
                    Named(At,18.f,LDTerms::CampMarkName(Marker.Kind==ELDFieldMarkerKind::High));
                }
                // D3: the own personal commission (owner view only), a commission-teal square around each camp still to clear;
                // its Elite camp doubled. A ring is a public marker, a square is the player's own.
                if(Own.Pacing.Commission.IsOpen())
                {
                    for(const FLDCommissionCampView& Camp:Own.Pacing.Commission.Camps)
                    {
                        if(Camp.bDone||Camp.bVoid){continue;}
                        const FVector2f At=Spot(Camp.PositionCm);
                        const auto Square=[&](float Half){return TArray<FVector2f>{At+FVector2f(-Half,-Half),At+FVector2f(Half,-Half),At+FVector2f(Half,Half),At+FVector2f(-Half,Half),At+FVector2f(-Half,-Half)};};
                        Lines(7,Square(14.f),LDHUD::CommissionColor(),2.5f);
                        if(Camp.bElite){Lines(7,Square(18.f),LDHUD::CommissionColor(),1.5f);}
                        Named(At,Camp.bElite?18.f:14.f,Camp.bElite?LDTerms::CommissionEliteCamp:LDTerms::CommissionMidCamp);
                    }
                }
                // APP_SPEC §2.1 悬赏 and 烫手山芋: the bounty target's or the bomb holder's published position is public by the
                // hotspot's rule (an explicit exception to fog): a seat-ink dot ringed in the hotspot's colour.
                const FLDDailyView& Daily=Public->PublicMatch.Daily;
                if(Daily.Has(ELDDailyModifier::Bounty)||Daily.Has(ELDDailyModifier::HotPotato))
                {
                    const bool bBomb=Daily.Has(ELDDailyModifier::HotPotato);
                    for(const FLDDailyMarkView& Mark:Daily.Marks)
                    {
                        const FVector2f At=Spot(Mark.PositionCm);
                        const int32 Seat=LDHUD::SeatOf(Public->DemoLobby,Mark.Contender);
                        Disc(7,At,13.f,bBomb?LDInk::MapBomb:LDInk::MapGold);
                        Disc(8,At,9.f,Seat>=0&&Seat<8?LDBroadcast::SeatInk(uint8(Seat)):LDBroadcast::Grey);
                        const FString Who=Mark.Contender==Own.ContenderId?FString(TEXT("你")):LDHUD::ObservedContenderName(Public->DemoLobby,Mark.Contender);
                        Named(At,7.f,FString(LDTerms::DailyGlyph(bBomb?ELDDailyModifier::HotPotato:ELDDailyModifier::Bounty))+TEXT(" ")+Who);
                    }
                }
                if(const ULDHUD* Hud=PC->HUDUI.Get())
                {
                    const auto& Warning=Hud->GetDailyWarning();
                    const APawn* Self=PC->GetPawn();
                    // 台风: a gold arrow downwind through the map's centre while a gust is announced.
                    if(Warning.bTyphoon)
                    {
                        const FVector2f Centre(float(Size.X*.5),float(Size.Y*.5));
                        const FVector2f Down=(Spot(FVector(View.Centre.X+Warning.Wind.X*1000.,View.Centre.Y+Warning.Wind.Y*1000.,0.))-Centre).GetSafeNormal();
                        const FVector2f Across(-Down.Y,Down.X);
                        const float Reach=float(FMath::Min(Size.X,Size.Y))*.32f;
                        Lines(12,{Centre-Down*Reach,Centre+Down*Reach},LDBroadcast::Gold,3.f);
                        Lines(12,{Centre+Down*Reach-Down*12.f+Across*10.f,Centre+Down*Reach,Centre+Down*Reach-Down*12.f-Across*10.f},LDBroadcast::Gold,3.f);
                    }
                    // 串台: a dashed line from the own body to the partner's known position, his dot at its end.
                    if(Warning.bSwap&&Warning.bPartnerAt&&Self)
                    {
                        const FLinearColor PartnerInk=Warning.PartnerSeat>=0&&Warning.PartnerSeat<8?LDBroadcast::SeatInk(uint8(Warning.PartnerSeat)):FLinearColor::White;
                        const FVector2f To=Spot(Warning.PartnerAt);
                        FSlateDrawElement::MakeDashedLines(E,Base+12,G.ToPaintGeometry(),TArray<FVector2f>{Spot(Self->GetActorLocation()),To},ESlateDrawEffect::None,PartnerInk,3.f,6.f);
                        Disc(12,To,12.f,PartnerInk);
                    }
                }
            }
        }
        // A contender that left the view: where it was last seen, in its seat's ink, fading over LDSight::GhostSeconds while a
        // ring closes on the spot. Only what this player's own frames showed (ULDNavigationComponent::SightMemory).
        if(Frame&&PC->Navigation&&PC->Navigation->SightMemory().GetMatch()==Own.Match&&PC->Navigation->SightMemory().GetLife()==Own.Life)
        {
            const double GhostNow=FPlatformTime::Seconds();
            const ALDGameState* GhostState=GetWorld()?GetWorld()->GetGameState<ALDGameState>():nullptr;
            TArray<LDSight::FSeen> Ghosts;
            PC->Navigation->SightMemory().Ghosts(GhostNow,Ghosts);
            for(const LDSight::FSeen& Ghost:Ghosts)
            {
                const float Alpha=LDSight::GhostAlpha(GhostNow-Ghost.SeenAt);
                const int32 Seat=GhostState?LDHUD::SeatOf(GhostState->DemoLobby,Ghost.Contender):INDEX_NONE;
                const FLinearColor SeatTint=(Seat>=0&&Seat<8?LDBroadcast::SeatInk(uint8(Seat)):LDBroadcast::Grey).CopyWithNewOpacity(Alpha);
                const FVector2f At=Spot(Ghost.AtCm);
                const auto Round=[&At](float Radius)
                {
                    TArray<FVector2f> Ring;
                    for(int32 Step=0;Step<=24;++Step){const float Angle=float(UE_DOUBLE_TWO_PI*Step/24.);Ring.Add(At+FVector2f(FMath::Cos(Angle),FMath::Sin(Angle))*Radius);}
                    return Ring;
                };
                Disc(7,At,16.f,Ink.CopyWithNewOpacity(.55f*Alpha));
                FSlateDrawElement::MakeDashedLines(E,Base+8,G.ToPaintGeometry(),Round(8.f),ESlateDrawEffect::None,SeatTint,2.5f,4.f);
                Lines(8,Round(16.f*FMath::Lerp(.3f,1.f,Alpha)),SeatTint,1.5f);
            }
        }
        if(Frame)
        {
            TRACE_CPUPROFILER_EVENT_SCOPE(LDMinimap_Units);
            for (const FLDObservedRecoveryOrb& Pack : Frame->RecoveryOrbs)
            {
                const FVector2f At = Spot(Pack.PositionCm);
                // Phase 2D 属性回血球: an amber cross, apart from the green recovery cross and the gold rune box.
                if (Pack.Kind == ELDFieldPickupKind::PointOrb)
                {
                    const FLinearColor Amber(1.f, .62f, .05f);
                    Box(7, At - FVector2f(4.5f, 1.25f), FVector2f(9.f, 2.5f), Amber);
                    Box(7, At - FVector2f(1.25f, 4.5f), FVector2f(2.5f, 9.f), Amber);
                    continue;
                }
                if (Pack.Kind != ELDFieldPickupKind::Recovery)
                {
                    Box(7, At - FVector2f(3.f, 3.f), FVector2f(6.f, 6.f), LDBroadcast::Gold);
                    continue;
                }
                const FLinearColor Green(.25f, 1.f, .45f);
                Box(7, At - FVector2f(3.5f, 1.f), FVector2f(7.f, 2.f), Green);
                Box(7, At - FVector2f(1.f, 3.5f), FVector2f(2.f, 7.f), Green);
            }
            // Currently visible units only, where their world proxy is presented (the frame sample until it is placed), so
            // they glide with the world instead of jumping per frame: contenders as seat-ink dots, camp members amber.
            const ALDGameState* PublicState=GetWorld()?GetWorld()->GetGameState<ALDGameState>():nullptr;
            for(const FLDObservedUnitView& Unit:Frame->Units)
            {
                FVector Presented=FVector::ZeroVector;const FVector2f At=Spot(Relay->ReadPresentedLocation(Unit.Handle,Unit.ObservationEpoch,Presented)?Presented:FVector(Unit.FeetCm));
                if(Unit.Kind==ELDObservedUnitKind::Contender)
                {
                    // A dot in the seat ink inside a dark outline and a white edge, so it reads over any ground and camp.
                    int32 Seat=PublicState?LDHUD::SeatOf(PublicState->DemoLobby,Unit.ContenderId):INDEX_NONE;
                    if(Seat==INDEX_NONE){Seat=Unit.Presentation;}
                    Disc(8,At,21.f,FLinearColor::White);
                    Disc(9,At,18.f,LDBroadcast::Ink);
                    Disc(10,At,13.f,Seat>=0&&Seat<8?LDBroadcast::SeatInk(uint8(Seat)):LDBroadcast::Raised);
                    Named(At,10.f,PublicState?LDHUD::ObservedContenderName(PublicState->DemoLobby,Unit.ContenderId):FString());
                }
                // P6 spec §11.3: the second-hand dealer, a green diamond with a pale core.
                else if(Unit.Kind==ELDObservedUnitKind::CampMember&&Unit.bPeddler)
                {Diamond(8,At,12.f,Ink);Diamond(9,At,9.f,LDInk::MapPeddler);Diamond(10,At,3.5f,LDInk::MapPaper);Named(At,7.f,LDTerms::Peddler);}
                else if(Unit.Kind==ELDObservedUnitKind::CampMember)
                {for(const FLDMinimapStatic::FRun& Run:Cache.MemberShadow){Box(8,At+Run.Position,Run.Extent,Ink);}for(const FLDMinimapStatic::FRun& Run:Cache.MemberBody){Box(9,At+Run.Position,Run.Extent,LDInk::MapMember);}}
            }
        }
        if(const APawn* Body=bAlive?PC->GetPawn():nullptr)
        {
            // Own living body: the largest mark, an orange arrow along its facing (straight up in 跟随角色朝向) inside a white
            // ring on a faint orange disc, so it is found first among the camps and contenders.
            const FVector2f At=Spot(Body->GetActorLocation());const FVector Facing=Body->GetActorForwardVector();
            FVector2f Ahead=FVector2f(float(Facing.X*View.Right.X+Facing.Y*View.Right.Y),float(-(Facing.X*View.Forward.X+Facing.Y*View.Forward.Y))).GetSafeNormal();
            if(Ahead.IsNearlyZero()){Ahead=FVector2f(0.f,-1.f);}
            const FVector2f Across(-Ahead.Y,Ahead.X);
            Disc(10,At,24.f,LDBroadcast::Orange.CopyWithNewOpacity(.25f));
            {
                TArray<FVector2f> Ring;
                for(int32 Step=0;Step<=24;++Step){const float Angle=float(UE_DOUBLE_TWO_PI*Step/24.);Ring.Add(At+FVector2f(FMath::Cos(Angle),FMath::Sin(Angle))*12.f);}
                Lines(11,Ring,FLinearColor::White,2.f);
                // Item 13: the own contender just lost the emblem, so the own ring beats red twice.
                if(const float Loss=bOwnLossBeat?LDMinimapBeats::OwnLossRing(BeatAge):0.f;Loss>0.f)
                {
                    Lines(11,Ring,Ink.CopyWithNewOpacity(.7f*Loss),LDMinimapBeats::OwnRingWidth+2.f);
                    Lines(11,Ring,LDBroadcast::LiveRed.CopyWithNewOpacity(Loss),LDMinimapBeats::OwnRingWidth);
                }
            }
            const TArray<FVector2f> Arrow={At+Ahead*10.f,At-Ahead*8.f+Across*8.f,At-Ahead*3.5f,At-Ahead*8.f-Across*8.f};
            MinimapScanRuns(Arrow,[&Box](float X,float Y,float Width){Box(12,FVector2f(X,Y),FVector2f(Width,1.f),LDBroadcast::Orange);});
            TArray<FVector2f> Rim=Arrow;Rim.Add(Arrow[0]);Lines(13,Rim,Ink,1.f);
            Named(At,13.f,TEXT("你"));
        }
        // Actual camera's footprint on Z = OwnFootZ (0 when dead/bodiless) so elevated terrain adds zero parallax offset.
        int32 W=0,H=0;PC->GetViewportSize(W,H);TArray<FVector2f> Footprint;
        const double PlaneZ=MinimapOwnFootPlaneZ(*PC);
        for(FVector2D Pixel:{FVector2D(0,0),FVector2D(W,0),FVector2D(W,H),FVector2D(0,H)})
        {
            FVector Origin,Direction,Hit;
            if(PC->DeprojectScreenPositionToWorld(float(Pixel.X),float(Pixel.Y),Origin,Direction)
                &&LDMinimap::IntersectCameraPlane(Origin,Direction,PlaneZ,Hit))
            {Footprint.Add(Spot(FVector(FMath::Clamp(Hit.X,Region.Min.X,Region.Max.X),FMath::Clamp(Hit.Y,Region.Min.Y,Region.Max.Y),0.)));}
        }
        if(Footprint.Num()==4){const FVector2f First=Footprint[0];Footprint.Add(First);Lines(11,Footprint,LDInk::Light(.8f),1.5f);}
        E.PopClip();
        // #97: the map is the shown region itself, turned with the view (a diamond in 跟随镜头) and drawn whole; its rim is
        // the minimap's edge and the frame beyond it stays see-through.
        TArray<FVector2f> Rim={Spot(FVector(Region.Min.X,Region.Min.Y,0.)),Spot(FVector(Region.Max.X,Region.Min.Y,0.)),
            Spot(FVector(Region.Max.X,Region.Max.Y,0.)),Spot(FVector(Region.Min.X,Region.Max.Y,0.))};
        const FVector2f Closing=Rim[0];Rim.Add(Closing);Lines(13,Rim,LDHUDStyle::PanelRim.CopyWithNewOpacity(.9f),1.5f);
        // Item 13: the own loss lights the map's edge live red, fading out.
        if(const float RimRed=bOwnLossBeat?LDMinimapBeats::FrameFlash(BeatAge):0.f;RimRed>0.f)
        {Lines(13,Rim,LDBroadcast::LiveRed.CopyWithNewOpacity(RimRed),LDMinimapBeats::FrameFlashWidth);}
        // 小地图事件提示 (LDMinimapPing): each running alert of a public contest event in the shown region, its ring closing on
        // the point in the event's tint over a dark edge, a white core that flares as the ring closes, and a blinking dot.
        {
            const double PingNow=FPlatformTime::Seconds();
            // The enlarged map hears nothing while it is hidden, so it shows the HUD map's alerts.
            const ULDMinimap* Heard=bEnlarged&&PC&&PC->HUDUI&&PC->HUDUI->Minimap?PC->HUDUI->Minimap.Get():this;
            for(const LDMinimapPing::FPing& Ping:Heard->EventPings.Live())
            {
                if(!Region.IsInsideOrOn(FVector2D(Ping.Cm.X,Ping.Cm.Y))){continue;}
                const LDMinimapPing::FWave Wave=LDMinimapPing::WaveAt(PingNow-Ping.StartedAt);
                if(!Wave.bShown){continue;}
                const FVector2f At=Spot(Ping.Cm);const FLinearColor PingInk=LDMinimapPing::Color(Ping.Tint);
                TArray<FVector2f> PingRing;PingRing.Reserve(33);
                for(int32 Step=0;Step<=32;++Step){const float Angle=float(UE_DOUBLE_TWO_PI*Step/32.);PingRing.Add(At+FVector2f(FMath::Cos(Angle),FMath::Sin(Angle))*Wave.Radius);}
                Lines(14,PingRing,Ink.CopyWithNewOpacity(.8f*Wave.Alpha),Wave.Width+2.f);
                Lines(15,PingRing,PingInk.CopyWithNewOpacity(Wave.Alpha),Wave.Width);
                Lines(16,PingRing,FLinearColor::White.CopyWithNewOpacity(Wave.Alpha*(.45f+.55f*Wave.Flash)),FMath::Max(1.f,Wave.Width*.35f));
                if(Wave.Flash>0.f){Disc(16,At,LDMinimapPing::InnerRadius*2.f*(1.f+Wave.Flash),FLinearColor::White.CopyWithNewOpacity(.9f*Wave.Flash));}
                if(Wave.bDot){Disc(17,At,8.f,Ink);Disc(18,At,5.f,PingInk);}
            }
        }
        if(bEnlarged){PaintLabels(E,G,Base+19,Region,Spot);}
        // Spawn-choice candidate badges (14 px radius) sit above the region rim so edge spawn anchors are never clipped.
        if(const auto* Public=GetWorld()?GetWorld()->GetGameState<ALDGameState>():nullptr;
            Public&&Public->PublicMatch.Generation==Own.Match&&Own.LifePhase==ELDLifePhase::Dead&&Own.Pacing.SpawnLife==Own.Life)
        {
            int64 NowMs=0;const bool bClock=PC->ReadDemoAuthorityTimeMs(NowMs);
            const LDHUD::FSpawnChoiceView Choice=LDHUD::SpawnChoice(Own,bClock,NowMs);
            if(Choice.bVisible)
            {
                const double UiSec=FPlatformTime::Seconds();
                const float Breath=float(.5+.5*FMath::Sin(UiSec*6.));
                const float HaloPhase=float(FMath::Fmod(UiSec*1.25,1.));
                const FLinearColor Gold=LDInk::AimGold;
                const FLinearColor Emerald=LDInk::MapEmerald;
                const FLinearColor DarkFill=LDInk::MapNight;
                const FSlateFontInfo BadgeFont=LDUIFonts::Font(LDUIFonts::ERole::Number,10);
                FSlateRenderer* Renderer=FSlateApplication::IsInitialized()?FSlateApplication::Get().GetRenderer():nullptr;
                const TSharedPtr<FSlateFontMeasure> FontMeasure=Renderer?TSharedPtr<FSlateFontMeasure>(Renderer->GetFontMeasureService()):nullptr;
                const int32 Count=FMath::Min(Choice.Count,Own.Pacing.SpawnCandidateCm.Num());
                const float Diameter=float(LDMinimap::SpawnBadgeRadius*2.);
                const auto Centres=LDMinimap::SpawnBadgeCentres(View,MakeArrayView(Own.Pacing.SpawnCandidateCm).Left(Count));
                for(int32 Index=0;Index<Count;++Index)
                {
                    const FVector2f Anchor=Spot(Own.Pacing.SpawnCandidateCm[Index]);
                    const FVector2f At(Centres[Index]);
                    if(!At.Equals(Anchor,.1f)){Lines(13,{Anchor,At},FLinearColor::White,1.5f);}
                    const bool bChosen=Index==Choice.Chosen;
                    // The spawn button under the pointer: a widening white ring around its candidate.
                    if(PC->HUDUI&&PC->HUDUI->HoveredSpawnCandidate()==Index)
                    {
                        const float Ring=float(LDMinimap::SpawnBadgeRadius)+3.f+7.f*HaloPhase;
                        TArray<FVector2f> Hover;Hover.Reserve(25);
                        for(int32 Step=0;Step<=24;++Step)
                        {
                            const float Angle=float(UE_DOUBLE_TWO_PI*Step/24.);
                            Hover.Add(At+FVector2f(FMath::Cos(Angle),FMath::Sin(Angle))*Ring);
                        }
                        Lines(14,Hover,FLinearColor::White.CopyWithNewOpacity(1.f-.7f*HaloPhase),2.f);
                    }
                    if(bChosen)
                    {
                        const float HaloRadius=float(LDMinimap::SpawnBadgeRadius)+6.f*HaloPhase;
                        TArray<FVector2f> Halo;Halo.Reserve(25);
                        for(int32 Step=0;Step<=24;++Step)
                        {
                            const float Angle=float(UE_DOUBLE_TWO_PI*Step/24.);
                            Halo.Add(At+FVector2f(FMath::Cos(Angle),FMath::Sin(Angle))*HaloRadius);
                        }
                        Lines(14,Halo,Gold.CopyWithNewOpacity((1.f-HaloPhase)*.85f),2.f);
                        Disc(14,At,Diameter+3.f,Ink);
                        Disc(15,At,Diameter,Gold);
                    }
                    else if(Choice.IsSealed(Index))
                    {
                        // An emblem stands beside it: grey and struck through, no pulse.
                        Disc(14,At,Diameter+2.f,Ink);
                        Disc(15,At,Diameter,LDHUDStyle::SpawnSealed);
                        Disc(16,At,Diameter-4.f,DarkFill.CopyWithNewOpacity(.96f));
                        const float Strike=float(LDMinimap::SpawnBadgeRadius)*.8f;
                        Lines(18,{At+FVector2f(-Strike,Strike),At+FVector2f(Strike,-Strike)},LDHUDStyle::SpawnSealed,2.f);
                    }
                    else
                    {
                        const float PulseRim=Diameter+1.f*Breath;
                        Disc(14,At,PulseRim+2.f,Ink);
                        Disc(15,At,PulseRim,Emerald.CopyWithNewOpacity(.82f+.18f*Breath));
                        Disc(16,At,Diameter-4.f,DarkFill.CopyWithNewOpacity(.96f));
                    }
                    Named(At,float(LDMinimap::SpawnBadgeRadius),LDTerms::SpawnCandidate(Index),3);
                    const FString Label=FString::FromInt(Index+1);
                    const FVector2f Extent=FontMeasure.IsValid()?FontMeasure->Measure(Label,BadgeFont):FVector2f(9.f,16.f);
                    const FLinearColor TextInk=bChosen?LDInk::KeyInk:Choice.IsSealed(Index)?LDHUDStyle::SpawnSealed:FLinearColor::White;
                    FSlateDrawElement::MakeText(E,Base+17,G.ToPaintGeometry(Extent,FSlateLayoutTransform(At-Extent*.5f)),
                        Label,BadgeFont,ESlateDrawEffect::None,TextInk);
                }
            }
            else if(!Own.Pacing.SpawnCandidateCm.IsEmpty())
            {
                const int32 Locked=Own.Pacing.SpawnCandidateCm.IsValidIndex(Choice.Locked)?Choice.Locked:0;
                const FVector2f At=Spot(Own.Pacing.SpawnCandidateCm[Locked]);
                // The locked point keeps a gold pulse until the player stands on it.
                const float Pulse=float(FMath::Fmod(FPlatformTime::Seconds()*1.25,1.));
                TArray<FVector2f> Locking;Locking.Reserve(25);
                for(int32 Step=0;Step<=24;++Step)
                {const float Angle=float(UE_DOUBLE_TWO_PI*Step/24.);Locking.Add(At+FVector2f(FMath::Cos(Angle),FMath::Sin(Angle))*(6.f+9.f*Pulse));}
                Lines(14,Locking,LDBroadcast::Gold.CopyWithNewOpacity(1.f-Pulse),2.f);
                Disc(14,At,11.f,Ink);Disc(15,At,8.f,LDInk::AimGold);
                Named(At,6.f,LDTerms::SpawnCandidate(Locked),3);
            }
        }
        // The hover tag: the mark under the pointer names itself on a small panel above it, kept inside the frame.
        if(HoverAt.IsSet()&&!bDragging&&!Marks.IsEmpty())
        {
            TArray<FVector2f> Centres;TArray<float> Radii;TArray<uint8> Priorities;
            for(const FMark& Each:Marks){Centres.Add(Each.At);Radii.Add(Each.Radius);Priorities.Add(Each.Priority);}
            const int32 Hovered=LDMinimap::HoveredMark(Centres,Radii,HoverAt.GetValue(),Priorities);
            FSlateRenderer* TagRenderer=FSlateApplication::IsInitialized()?FSlateApplication::Get().GetRenderer():nullptr;
            if(Marks.IsValidIndex(Hovered)&&TagRenderer)
            {
                const FMark& Shown=Marks[Hovered];
                const FSlateFontInfo TagFont=LDUIFonts::Font(LDUIFonts::ERole::Strong,11);
                const FVector2f Extent=TagRenderer->GetFontMeasureService()->Measure(Shown.Name,TagFont);
                const FVector2f Pad(7.f,3.f),Panel=Extent+Pad*2.f;
                FVector2f TopLeft(Shown.At.X-Panel.X*.5f,Shown.At.Y-Shown.Radius-4.f-Panel.Y);
                if(TopLeft.Y<0.f){TopLeft.Y=Shown.At.Y+Shown.Radius+4.f;}
                TopLeft.X=FMath::Clamp(TopLeft.X,0.f,FMath::Max(0.f,float(Size.X)-Panel.X));
                TopLeft.Y=FMath::Clamp(TopLeft.Y,0.f,FMath::Max(0.f,float(Size.Y)-Panel.Y));
                Box(19,TopLeft,Panel,LDHUDStyle::PanelFill);
                Lines(19,{TopLeft,TopLeft+FVector2f(Panel.X,0.f),TopLeft+Panel,TopLeft+FVector2f(0.f,Panel.Y),TopLeft},LDHUDStyle::PanelRim,1.f);
                FSlateDrawElement::MakeText(E,Base+20,G.ToPaintGeometry(Extent,FSlateLayoutTransform(TopLeft+Pad)),Shown.Name,TagFont,
                    ESlateDrawEffect::None,LDHUDStyle::TextPrimary);
            }
        }
    }
    E.PopClip();return Base+21;
}
