#pragma once
#include "CoreMinimal.h"
#include "UI/LDMotionTokens.h"
#include "Blueprint/UserWidget.h"
#include "UI/LDControlSettings.h"
#include "AI/LDCampThreat.h"
#include "UI/LDMinimapBeats.h"
#include "LDMinimap.generated.h"
struct FLDMinimapStatic;
struct FLDPublicMatchView;

// Minimap placement. Every orientation is a rotation plus one uniform scale of the true top view, never a reflection: UE
// axes are left-handed, so seen from above the right-hand side of a ground direction is its yaw +90°. A view draws its
// Forward straight up and its Right (Forward turned +90° yaw) to the right.
namespace LDMinimap
{
    // Frame units kept clear inside every frame edge. None: the map sits right on the screen corner (PO 2026-12-12).
    constexpr double EdgeMargin=0.;
    // 固定正北 draws world -Y up: the editor top view, +X right and +Y down.
    constexpr double NorthYawDeg=-90.;
    struct FView
    {
        // Effective orientation: Facing without a living body is the Camera view.
        ELDMinimapOrientation Mode=ELDMinimapOrientation::North;
        // World point drawn at the frame centre: the centre of the fitted box.
        FVector2D Centre=FVector2D::ZeroVector;
        // Ground unit vectors drawn straight up and to the right.
        FVector2D Forward=FVector2D(0.,-1.);
        FVector2D Right=FVector2D(1.,0.);
        FVector2D FrameSize=FVector2D::ZeroVector;
        // Frame units per world cm along both frame axes; zero for an invalid view.
        double Scale=0.;
        bool IsValid() const {return Scale>0.&&FrameSize.X>0.&&FrameSize.Y>0.;}
    };
    // Fit is the world box the frame shows. Camera: the camera's ground forward is up and the rotated box's bounds fit the
    // frame. Facing: the living body's facing is up and the box's circumscribed circle fits, so turning never rescales;
    // without a body it is the Camera view. North: world -Y is up whatever the camera or body. Fitting keeps EdgeMargin
    // clear. An empty box or frame, or a non-finite yaw in use, gives an invalid view. #97: the whole box is always drawn;
    // a turned square ground shows as a diamond whose corners touch the frame, and nothing of it is cut off.
    LOCKDOWN_API FView MakeView(ELDMinimapOrientation Mode,const FBox2D& Fit,const FVector2D& FrameSize,double CameraYawDeg,bool bHasBody,double BodyYawDeg);
    // Whether a frame point (local units) shows the ground: the map is the turned ground itself, and the frame around it
    // is see-through, so a press there belongs to the world beneath.
    LOCKDOWN_API bool OnGround(const FView& View,const FVector2D& Local,const FBox2D& Ground);
    // Frame point (local units, y down) of a world point; only X and Y are read.
    LOCKDOWN_API FVector2D ToFrame(const FView& View,const FVector& World);
    // Ground point (Z = 0) under a frame point: the exact inverse of ToFrame, unclamped.
    LOCKDOWN_API FVector ToWorld(const FView& View,const FVector2D& Local);
    // A gesture's ground point: X and Y clamped inside the registered ground (half-open at the far edges), Z = 0. The
    // map grants no height and no target; a move is still validated against the ground surface below.
    LOCKDOWN_API FVector ClampToGround(const FVector& World,const FBox2D& Ground);
    // Paint and hit testing share the same separated badge positions. The actual spawn points never move.
    constexpr double SpawnBadgeRadius=8.;
    constexpr double SpawnBadgeHitRadius=22.;
    LOCKDOWN_API TArray<FVector2D> SpawnBadgeCentres(const FView& View,TConstArrayView<FVector> CandidatesCm);
    LOCKDOWN_API int32 HitSpawnCandidate(const FView& View,const FVector2D& Local,TConstArrayView<FVector> CandidatesCm);
    // Within hit radii, prefer a blocking reason, then the current goal, then the nearest mark (last on ties).
    LOCKDOWN_API int32 HoveredMark(TConstArrayView<FVector2f> Centres,TConstArrayView<float> Radii,const FVector2D& Local,
        TConstArrayView<uint8> Priorities={});
    // Intersects a downward camera ray with the horizontal plane Z = PlaneZ (OwnFootZ while alive, 0 otherwise) so elevated
    // terrain never shifts the minimap camera frustum by high-ground parallax.
    LOCKDOWN_API bool IntersectCameraPlane(const FVector& Origin,const FVector& Direction,double PlaneZ,FVector& OutHit);
    enum class EBlockerOverlay : uint8 { None=0, LowBlocker=1, FullBlocker=2 };
    LOCKDOWN_API EBlockerOverlay ClassifyBlocker(bool bBlocksMovement,bool bBlocksSight);
    struct FRampOverlay
    {
        TArray<FVector2D> FootprintCm;
        FVector2D LowMidCm=FVector2D::ZeroVector;
        FVector2D HighMidCm=FVector2D::ZeroVector;
        double WidthCm=0.;
    };
    LOCKDOWN_API bool ExtractRampFromConvexVertices(TConstArrayView<FVector> WorldVertices,FRampOverlay& OutRamp);
    LOCKDOWN_API void CollectSceneRamps(const UWorld& World,TArray<FRampOverlay>& OutRamps);
    // The regions the map shows one at a time, as indices into FitRegions' anchors and output.
    enum ERegion : int32 { FieldRegion, RestRegion, RegionCount };
    // The walls around a region's anchors lie within this reach of them.
    constexpr double RegionReachCm=1500.;
    // Each region with anchors is its anchor box grown by the drawn areas (footprints) lying nearest those anchors and
    // within RegionReachCm of them, by each area's part inside that reach and the region's cell, kept to the ground. The
    // cell is the ground on the region's side of the midline of the widest gap between its anchors and each other
    // region's, so a wall running along the whole ground widens no region into another. A region without anchors is
    // invalid, except the field, which then fits the ground. False with Error when two regions' anchor boxes overlap.
    LOCKDOWN_API bool FitRegions(TConstArrayView<FBox2D> Anchors,TConstArrayView<FBox2D> Footprints,const FBox2D& Ground,
        TArray<FBox2D>& Out,FString& Error);
}

// War3-style converging alert (VISION_AND_UI 小地图事件提示): when a public contest event is revealed or changes state, its
// map point gets AlertSeconds of Waves rings, each WaveSeconds long, shrinking from OuterRadius to InnerRadius (frame units)
// while thickening from OuterWidth to InnerWidth, a white core flash as each ring closes and a blinking centre dot. SC-06:
// only events of the public match view ping; nothing owner-only or fogged. Local presentation only.
namespace LDMinimapPing
{
    constexpr double WaveSeconds=.8;
    constexpr int32 Waves=3;
    constexpr double AlertSeconds=WaveSeconds*Waves;
    constexpr float OuterRadius=42.f,InnerRadius=6.f;
    constexpr float OuterWidth=1.5f,InnerWidth=5.f;
    // The centre dot is lit for BlinkSeconds, then dark for as long.
    constexpr double BlinkSeconds=LDMotionTokens::Knock;
    // Beyond MaxPings running alerts the oldest leaves early.
    constexpr int32 MaxPings=6;
    enum class ETint : uint8 { Gold, Teal, Orange, Red };
    LOCKDOWN_API FLinearColor Color(ETint Tint);
    // One instant of an alert: the running wave (0..Waves-1), its progress (0..1), ring radius and width, opacity, the white
    // core flash (0..1, rising as the ring closes) and whether the centre dot is lit. Not shown before 0 or from AlertSeconds.
    struct FWave
    {
        bool bShown=false;
        int32 Index=0;
        float Progress=0.f;
        float Radius=0.f;
        float Width=0.f;
        float Alpha=0.f;
        float Flash=0.f;
        bool bDot=false;
    };
    LOCKDOWN_API FWave WaveAt(double Age);
    // A public contest event as one observation reads it: its identity, its state, its public map point and tint, and whether
    // this state alerts (bAlert). Unplaced events (no public point) never alert.
    struct FContestEvent
    {
        uint64 Key=0;
        uint32 State=0;
        FVector Cm=FVector::ZeroVector;
        ETint Tint=ETint::Gold;
        bool bAlert=false;
    };
    // F1's flags (gold), F2's cage (red) and F3's dock (teal) announced and open; F3's black box appearing (gold); the
    // airdrop and the 天降横财 drop announced and landed (orange); the cold-zone locker coming out (teal); the Boss appearing
    // on its first public patrol point BossAppearCm (red; unplaced when null); a newly named hot-search contender at his
    // public fuzzy centre (red); the final's emblem minted or dropped (gold); the hotspots' bounty named (red) and bomb handed
    // out (orange), each at its published mark, never again when the mark only moves or the bomb changes hands; the final's
    // second hotspot 终局狂潮 joining (red), at the public turf centre (it rules the whole map).
    LOCKDOWN_API TArray<FContestEvent> PublicEvents(const FLDPublicMatchView& Match,const FVector* BossAppearCm);
    // The key of the final's emblem Serial among PublicEvents.
    LOCKDOWN_API uint64 EmblemKey(uint64 Serial);
    struct FPing
    {
        FVector Cm=FVector::ZeroVector;
        ETint Tint=ETint::Gold;
        double StartedAt=0.;
        // The event that started it.
        uint64 Key=0;
    };
    // The alerts running now. Each observation of a match compares its events with the last: an alerting event that is new
    // or changed state starts a ping at Now. The first observation of a match (or after Reset) only records, so a screen
    // that joins mid-match never replays what already happened.
    class LOCKDOWN_API FQueue
    {
    public:
        void Observe(uint32 Match,TConstArrayView<FContestEvent> Events,double Now);
        // Drops every alert AlertSeconds old.
        void Expire(double Now);
        // An alert the map itself starts for event Key (the emblem changing hands, LDMinimapBeats), at At (it may lie ahead:
        // it shows from then); beyond MaxPings the oldest leaves.
        void Start(uint64 Key,const FVector& Cm,ETint Tint,double At);
        // Ends Key's alerts at once (a drop that turned into a steal).
        void Withdraw(uint64 Key);
        void Reset();
        const TArray<FPing>& Live() const {return Active;}
    private:
        TArray<FPing> Active;
        TMap<uint64,uint32> Seen;
        uint32 Generation=0;
        bool bPrimed=false;
    };
    // One observation of the public match's emblem (item 13) after Queue observed PublicEvents: Beat follows it, and a steal
    // starts its gather ping at the new public sonar point LDMinimapBeats::PingDelay later (red when Self lost it); a drop
    // that turns into a steal takes its drop ping back at once. Self only colours the own loss.
    LOCKDOWN_API LDMinimapBeats::EBeat HearEmblem(FQueue& Queue,LDMinimapBeats::FEmblemBeat& Beat,const FLDPublicMatchView& Match,
        const FGuid& Self,double Now);
}

// The words of the enlarged map: one label per contest with its public countdown.
namespace LDMinimapLabels
{
    struct FContest
    {
        FVector Cm=FVector::ZeroVector;
        // "擂台 · 开", and the time left to that as m:ss (empty where the match names none).
        FString Name;
        FString Clock;
    };
    // The mid-field objectives announced or open, the airdrop and the hotspot's drop, the lockers and, in the final, the turf
    // while it waits to open: exactly what FLDPublicMatchView tells everyone. NowMs is the authority clock.
    LOCKDOWN_API TArray<FContest> Contests(const FLDPublicMatchView& Match,int64 NowMs);
    // Whole seconds, rounded up, so it never reads 0:00 while time is left.
    LOCKDOWN_API FString Clock(int64 LeftMs);
    // Moves Box down, then up, until it clears Taken, kept inside Frame; the box itself when nothing clears it.
    LOCKDOWN_API FBox2D Settle(const FBox2D& Box,TConstArrayView<FBox2D> Taken,const FVector2D& Frame);
}

UCLASS()
class LOCKDOWN_API ULDMinimap : public UUserWidget
{
    GENERATED_BODY()
public:
    // Same operation is used by pointer capture and deterministic native probes. A pan is a camera operation and
    // stays available while dead; a ground move needs CanWorldCommand. True only when the pan or order was issued.
    // Fraction is of the widget area and goes through the same view as the painted map, then the ground clamp.
    bool Gesture(FVector2D Fraction,bool Move);
    bool IsDragging() const {return bDragging;}
    // The enlarged map (ULDBigMap): sharper artwork, place names and contest countdowns. Set before it is first shown.
    void SetEnlarged(){bEnlarged=true;}
    // Builds the region's artwork ahead of the first showing, so holding the key never waits for it.
    void Prepare();
    // Ends a running drag (the map is about to hide).
    void EndGesture(){bDragging=false;}
    void FreezeForWorldTeardown();
    virtual void NativeTick(const FGeometry& Geometry,float Delta) override;
    virtual void NativeDestruct() override;
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual int32 NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool Enabled) const override;
    virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseMove(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseButtonUp(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& Event) override;
    virtual void NativeOnMouseLeave(const FPointerEvent& Event) override;
private:
    // A named mark the last paint drew (local units): the one nearest the pointer, within its radius, names itself in a tag.
    struct FMark { FVector2f At=FVector2f::ZeroVector; float Radius=0.f; FString Name; uint8 Priority=0; };
    mutable TArray<FMark> Marks;
    // The pointer over the map (local units); unset while it is elsewhere.
    TOptional<FVector2D> HoverAt;
    bool bDragging=false;
    bool bFrozenForTeardown=false;
    bool bEnlarged=false;
    // The level's named places (ALDLayoutPoint::PlaceName), read once for the enlarged map.
    TArray<TPair<FVector,FString>> Places;
    bool bPlacesRead=false;
    void PaintLabels(FSlateWindowElementList& Elements,const FGeometry& Geometry,int32 Layer,const FBox2D& Region,
        TFunctionRef<FVector2f(const FVector&)> Spot) const;
    // Owner match/life at drag start: a new life ends the drag so its camera is not overridden by an old gesture.
    uint32 DragMatch=0,DragLife=0;
    // Local size of the last tick or pointer event; a gesture's view is built for it.
    FVector2D FrameSize=FVector2D::ZeroVector;
    // Public terrain raster and owner-local current coverage texture. Units are read from the authorized frame at paint.
    mutable TSharedPtr<FLDMinimapStatic> StaticMap;
    // The own verdict of each camp tier at the standing stage (the camp diamonds' colour).
    mutable FLDCampThreatCache CampThreat;
    // The converging alerts of public contest events (LDMinimapPing), observed each tick from the public match view.
    LDMinimapPing::FQueue EventPings;
    // The public emblem's beat (item 13): observed each tick with the alerts; the enlarged map paints the HUD map's.
    LDMinimapBeats::FEmblemBeat EmblemBeat;
    FVector2D Fraction(const FGeometry& Geometry,const FPointerEvent& Event) const;
};
