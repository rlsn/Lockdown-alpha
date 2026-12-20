#pragma once

#include "CoreMinimal.h"
#include "Vision/LDViewTypes.h"
#include "Math/Vector.h"

namespace LDHitFeel { struct FTuning; }
enum class ELDDemoTargetMode : uint8;
enum class ELDDemoElement : uint8;

// The designed effects of the combat presentation slice: the three basic swings and their hit tiers, the water line
// (active_hose_down), the shock chain (active_zap), the conduct reaction and the electric ground field. Sources:
// SourceData/VFX/Slice (rendered by SourceData/VFX/Blender/slice_*.py, listed with SHA-256 in vfx_slice_assets.json),
// imported by Scripts\ImportDemoArt.ps1 -Mode ImportVFX (LDDemoVfxImport) into Folder with the importer-built Material.
// Every slice texture packs RGB = glow (0 ink, 0.6 element body, 1 white-hot core) and A = coverage; a flipbook is a
// 4 x 4 atlas whose frame i sits at column i % 4, row i / 4.
namespace LDSliceVfx
{
    constexpr const TCHAR* Folder = TEXT("/Game/Lockdown/Art/VFX/Slice");
    // Translucent unlit two-sided: emissive = Ink where the glow is 0, the Glow body where it is 0.6 and Core where it
    // is 1; opacity = coverage x Fade x the U window x the dissolve erosion. The parameters below drive it.
    constexpr const TCHAR* Material = TEXT("/Game/Lockdown/Art/VFX/Slice/M_LDSlice");
    constexpr const TCHAR* MaskParameter = TEXT("Mask");
    constexpr const TCHAR* NoiseParameter = TEXT("Noise");
    constexpr const TCHAR* GlowParameter = TEXT("Glow");
    constexpr const TCHAR* InkParameter = TEXT("Ink");
    constexpr const TCHAR* CoreParameter = TEXT("Core");
    constexpr const TCHAR* FadeParameter = TEXT("Fade");
    // (columns, rows, frame, U repeats) of the atlas.
    constexpr const TCHAR* FlipParameter = TEXT("Flip");
    // (U window start, U window end, dissolve 0..1, U scroll) over the surface's first UV channel.
    constexpr const TCHAR* ShapeParameter = TEXT("Shape");
    enum class ETex : uint8
    {
        SlashEdge, DissolveNoise, HitSkill,
        // The generated effects' elements (vfx_slice_assets.json, slice_chain_candidates.py), used by the generated Niagara
        // materials and their ground layers.
        ChainAProfile, ChainAEnergyNoise, ChainASparkStreak, ChainAFlash, ChainAGroundGlow, ChainBScorchDash,
        // The electric field's charged floor (slice_field.py): the crack web and its utility noise.
        FieldWeb, FieldEnergyNoise,
        // The other elements' surfaces (slice_elements.py): a stream, a droplet, a wet floor; a soft cloud puff; flame
        // tongues (2 x 2 atlas) and a scorched floor; ice shards (2 x 2 atlas) and a frosted floor; a rotten murk and a bubble.
        WaterFlow, WaterDrop, WaterWet, SoftPuff, FireTongue, FireChar, IceShard, IceFrost, RotMurk, RotBubble, Count
    };
    // The combo's three slash ribbons, then the props a skill's observed proxy is drawn with (a thrown takeout, a dropped
    // slipper, a school bag, a brick, a paper flyer, a metre of barrier tape), then the final's boost pad plate (the runway
    // marker, ALDShowdownRingMarker). A prop has two material slots, body and trim.
    enum class EMesh : uint8 { Slash1, Slash2, Slash3, PropTakeout, PropSlipper, PropBag, PropBrick, PropFlyer, PropTape, SpeedPad, Count };
    inline constexpr int32 SlashMeshCount = 3;
    // The manifest id ("fb_hit_basic", "SM_LD_SlashCombo1") and the package (Folder/T_fb_hit_basic, Folder/SM_LD_SlashCombo1).
    LOCKDOWN_API const TCHAR* TexId(ETex Tex);
    LOCKDOWN_API const TCHAR* MeshId(EMesh Mesh);
    LOCKDOWN_API FString TexturePackage(ETex Tex);
    LOCKDOWN_API FString MeshPackage(EMesh Mesh);
    LOCKDOWN_API bool IsFlipbook(ETex Tex);
    // The authored frame rate of a flipbook (16 frames each); 0 for a still texture.
    LOCKDOWN_API float FlipbookFps(ETex Tex);
    // The slash meshes lie in the swing plane with their origin at the swing centre, forward +X; combo stage 1 sweeps
    // right to left with its head on the left of forward, stage 2 the reverse, stage 3 is the wide finisher. Their imported
    // head points (UV U = 0 on the outer edge), which the importer checks after every import, in Unreal coordinates.
    LOCKDOWN_API FVector SlashHead(EMesh Mesh);
    // Niagara (LDDemoVfxNiagara, built by the VFX import commandlet). Every asset under GeneratedFolder is owned by the
    // generator, rebuilt by each import and never edited by hand.
    constexpr const TCHAR* GeneratedFolder = TEXT("/Game/Lockdown/Art/VFX/Niagara/Generated");
    // The generated systems (GeneratedFolder/NS_LD<name>); every one takes the user parameters below.
    //   Chain        one hop of a chain: Start the hand or the last body struck, End the body struck
    //   HitBasic     a basic (combo 1-2) hit at End struck from Start's side; HitFinisher the combo finisher's
    //   Swing1..3    a basic swing: Start the swing centre at the chest, End a point ahead along the facing
    //   Field        an electric field on the ground: Start its centre on the floor, Width its radius, Intensity its
    //                strength (2.2 full), Duration its life (the ground state's: effectively unbounded; conduct's splash)
    //   Tell1..3     a basic swing's anticipation on the floor: Start the feet, End ahead, Duration the windup
    //   HoseTell     active_hose_down's windup: its band on the floor from Start (the floor under the feet) to End (the
    //                floor at its range), Width the band's half width, Duration the windup
    //   HoseJet      active_hose_down's release: the stream over the same band (Start, End, Width as HoseTell)
    //   WaterHit     a water hit at End struck from Start's side
    //   ZapCharge    active_zap's windup at the casting hand (Start), Duration the windup
    //   SeetheTell   active_seethe's windup round Start (the floor under the caster), Width its radius, Duration the windup
    //   SeetheBurst  active_seethe's release round Start at radius Width, Duration the scorch's life
    //   FireHit      a fire hit at End struck from Start's side
    //   ColaTell     active_cola_shake's windup: its cone on the floor from Start (under the feet) to End (at its reach),
    //                Width its half angle in degrees, Duration the windup
    //   ColaBlast    active_cola_shake's release over the same cone, Duration the frost's life
    //   ChillHit     a chill hit at End struck from Start's side
    //   BurnState..RotState  an element state on a body, looping while it lasts: Start the feet, End the top of the head,
    //                Width the body's radius, Intensity its strength (stacks), Duration effectively unbounded
    //   PuddleGround..MiasmaGround  a public ground state, looping: Start its floor centre, Width its radius, Intensity its
    //                strength (fading with its life), Focus 1 when the local player laid it
    //   Knockout     a visible body's fall: Start the floor under it, End its chest, Duration the scuff's life
    //   CastAim      the windup of a directed skill without its own: Start the casting hand, End the floor a step ahead
    //   CastBrace    the windup of a self-centred skill without its own: Start the floor under the feet
    //   <Skill>Release  a skill's own release: Start the chest at the release, End a point ahead along the facing at its reach
    //   <Skill>Hit      a skill's own hit on a body: Start the side it was struck from, End the struck chest
    //                (a self skill's release: End along the facing at its own radius, Duration its hold where it has one)
    //   ShieldState, BracedState, EmpoweredState, <Skill>Aura  a guard, stance or empowerment worn on a body, looping while
    //                it lasts (laid out as the element states; Intensity kept under theirs)
    //   BraceBurst   active_brace's natural end: Start the chest, End along the facing at its radius
    //   RotHit       a rot cast's hit at End struck from Start's side
    //   SwapArrive   a swap's landing on the moved body: Start the floor under it, End its chest, Duration the scuff's life
    enum class ESystem : uint8
    {
        Chain, HitBasic, HitFinisher, Swing1, Swing2, Swing3, Field, Tell1, Tell2, Tell3,
        HoseTell, HoseJet, WaterHit, ZapCharge, SeetheTell, SeetheBurst, FireHit, ColaTell, ColaBlast, ChillHit,
        BurnState, WetState, ShockState, ChillState, RotState, PuddleGround, IceGround, FireGround, MiasmaGround, Knockout, CastAim, CastBrace,
        ElbowRelease, ElbowHit, PantsRelease, PantsHit, GrabRelease, GrabHit, BailRelease, RamRelease, RamHit,
        ShieldState, BracedState, EmpoweredState, StareDownAura, FlurryAura, UnplugRelease, UnplugHit, NotMadRelease, StareDownRelease,
        BraceRelease, BraceBurst, TripleRelease, OpenMicRelease, OpenMicHit, FlurryRelease, FogReact, FreezeReact, OverloadReact,
        MeltReact, MethaneReact, FermentReact, ShatterReact, CorrodeReact, FrostbiteReact,
        FlightChalk, FlightSock, FlightFist, AreaPlain, ShardBurst,
        RootState, ProtectedState, SlowState, AttackSlowState, StunState, DisarmState, SilenceState, TauntState, ExposedState,
        DashWake, LevelUp,
        OwnMark, RingBand, RingDanger, RingNext, CritBurst, ReturnState, RotHit, SwapArrive, Count
    };
    LOCKDOWN_API const TCHAR* SystemName(ESystem System);
    // An element reaction's own event on the reacting body (ELDCombatReaction): Start the floor under it, End its chest,
    // Width the reaction's radius, Duration its hold. ESystem::Count for a reaction without one yet.
    LOCKDOWN_API ESystem ReactionSystemOf(uint8 Reaction);
    // A visible flight's or placed area's own looping system (ELDObservedProjectileLook): Start where it is, End a metre
    // ahead along its heading, Width its radius. OutTint its ink. ESystem::Count for a look without one yet.
    LOCKDOWN_API ESystem EffectSystemOf(uint8 ProjectileLook, FLinearColor& OutTint);
    // A directional skill flight's speed look (LDObservation::FlightTierOf, LDSkillCraft::EFlightTier), made of the shared
    // flight system and existing layers only: the flight body's scale across its path; a heavy flight drops a small DustRing
    // under itself every DustEverySeconds (0: never); a fast or supersonic one trails a DashWake of WakeTint (WakeWidth 0:
    // none); a supersonic one bursts a DustRing smoke ring of BoomRingScale across its path at launch (0: none).
    struct FFlightTierLook
    {
        float WidthScale = 1.f;
        float DustEverySeconds = 0.f;
        float DustScale = 0.f;
        float WakeWidth = 0.f;
        FLinearColor WakeTint = FLinearColor::White;
        float BoomRingScale = 0.f;
    };
    LOCKDOWN_API FFlightTierLook FlightTierLookOf(uint8 Tier);
    // A body pinned on a wall (Phase 2C, ELDWallSurface order: concrete, rail, creation), from existing systems only: the
    // wall-impact body event always, a DustRing puff of DustScale (concrete grit, a creation's debris; 0 none) and a
    // LightningHit crackle of SparkScale for the sparks off a metal rail (0 none). Untested in engine.
    struct FWallPinLook
    {
        float DustScale = 0.f;
        float SparkScale = 0.f;
    };
    LOCKDOWN_API FWallPinLook WallPinLookOf(uint8 Surface);
    // Point-in-time events on a visible character. Each binding may play several Niagara systems.
    enum class EBodyEvent : uint8
    {
        LevelUp, Cleanse, Overload, ShieldBreak, Critical, BasicWound, PlayerSpawn, FreezeOrb, FreezeIce,
        FrostTick, Frostbite, SelfRelease, Shatter, Conduct, CorrodeFeet, CorrodeBody, MethaneFeet, MethaneBody,
        SkillProjectileFlight, SkillProjectileImpact, PlayerWallImpact, Ferment, FogFeet, FogTorso, PlayerCharge, PlayerDash, MeltHail, MeltMeteor, Count
    };
    inline constexpr float MeltMeteorDelaySeconds = .8f;
    inline constexpr float MeltDurationSeconds = 4.f;
    // Third-party systems (Content/ThirdParty/CCBY, docs/systems/THIRD_PARTY_ASSETS.md) a project effect plays as one of its
    // layers, as shipped apart from its scale and exposed parameters: a ring of dust puffs with debris thrown out over the
    // floor, a compact fire blast with its smoke, and a crackle of lightning.
    enum class EPack : uint8 { DustRing, FireBlast, LightningHit, Count };
    LOCKDOWN_API const TCHAR* PackPath(EPack Pack);
    // The emitters of a pack system that a project effect leaves out (by the emitter's name in the shipped system).
    LOCKDOWN_API TConstArrayView<const TCHAR*> PackMutedEmitters(EPack Pack);
    LOCKDOWN_API FString SystemPackage(ESystem System);
    LOCKDOWN_API FString EditableSystemPackage(ESystem System);
    LOCKDOWN_API const TCHAR* EditablePackPath(EPack Pack);
    // The shocked-body rim glow (LDHitVfx::FGhosts::bShell): an additive fresnel shell pushed 1.2 cm out along the normals.
    constexpr const TCHAR* BodyGlowMaterial = TEXT("/Game/Lockdown/Art/VFX/Niagara/Generated/M_LDChainBodyGlow");
    LOCKDOWN_API FString GeneratedPackage(const TCHAR* Name);
    constexpr const TCHAR* ChainStart = TEXT("User.Start");
    constexpr const TCHAR* ChainEnd = TEXT("User.End");
    constexpr const TCHAR* ChainTint = TEXT("User.Tint");
    constexpr const TCHAR* ChainWidth = TEXT("User.Width");
    constexpr const TCHAR* ChainIntensity = TEXT("User.Intensity");
    constexpr const TCHAR* ChainDuration = TEXT("User.Duration");
    // 1 for the local player's own or focused effect, 0 for others' (60 % wide, half as bright, fewer parts).
    constexpr const TCHAR* ChainFocus = TEXT("User.Focus");

    // The importer-built unit quad: 100 x 100 cm in XY facing +Z, U = (X + 50) / 100, V = (Y + 50) / 100.
    constexpr const TCHAR* QuadMesh = TEXT("/Game/Lockdown/Art/VFX/Slice/SM_LDSliceQuad");

    // How a layer stands in the world. Every placement keeps the texture's +U along Dir.
    enum class EPlace : uint8
    {
        Facing,       // a quad turned to the camera at At, its +U along Dir as seen on screen; Pivot = the hit point's U
        Flat,         // a quad lying on the ground under At
        Strip,        // a quad from At to End, turned about that axis towards the camera
        GroundStrip,  // a quad from At to End lying on the ground
        Slash,        // a slash mesh with its swing centre at At
        GroundSlash,  // a slash mesh laid on the ground under At
    };
    struct FLayer
    {
        ETex Tex = ETex::HitSkill;
        EMesh Mesh = EMesh::Count;   // Slash and GroundSlash only
        EPlace Place = EPlace::Facing;
        FVector At = FVector::ZeroVector, End = FVector::ZeroVector, Dir = FVector::ForwardVector;
        float SizeCm = 100;          // quad width, strip width, or a slash mesh's scale x 100
        float Pivot = .5f;
        float DelaySeconds = 0, Seconds = 0;
        float FadeInSeconds = .02f, FadeOutSeconds = .08f;
        float Alpha = 1;
        FLinearColor Glow = FLinearColor::White, Ink = FLinearColor::Black, Core = FLinearColor::White;
        // The visible U window grows from [RevealLo, RevealLo] to [RevealLo, 1] (or, reversed, from the tail) over
        // RevealSeconds; ErodeFrom (seconds) starts the dissolve that takes ErodeSeconds; ChalkErode is a constant grain.
        float RevealSeconds = 0;
        bool bRevealFromTail = false;
        float ErodeFrom = -1, ErodeSeconds = .1f, ChalkErode = 0;
        float TileCm = 0;            // strips: one texture repeat per TileCm of length; 0 stretches it once
        float ScrollPerSecond = 0;
        int32 Variants = 1;          // strips: stacked rows picked at VariantHz
        float VariantHz = 0;
        float GrowFrom = 1;          // size scale at the start, eased to 1 over the first quarter
        bool bLoop = false;
        bool bOptional = false;      // dropped with reduced effects
        bool bTop = false;           // drawn over the other layers
        bool bTelegraph = false;     // an anticipation layer, cleared when its windup is withdrawn or cancelled

    };
    constexpr int32 MaxLayers = 12;
    struct FRecipe
    {
        TArray<FLayer, TFixedAllocator<MaxLayers>> Layers;
    };
    // What one layer shows AgeSeconds after its recipe started.
    struct FState
    {
        bool bVisible = false;
        float Fade = 0, Frame = 0, WindowLo = -1, WindowHi = 2, Dissolve = 0, Scroll = 0, Scale = 1;
    };
    LOCKDOWN_API FState Evaluate(const FLayer& Layer, float AgeSeconds);
    LOCKDOWN_API bool IsOver(const FLayer& Layer, float AgeSeconds);

    // Which visible strike a hit belongs to (ULDImpactFxSubsystem::NoteStrike / MatchHit); its tier picks the silhouette:
    // basic < finisher (the 3rd basic) < skill < reaction.
    enum class EStrike : uint8 { None, Basic, Finisher, Skill, Hose, Zap };
    // The hits the slice shows (Impact): a plain, water, electric or fire hit without a critical, shield, dodge or
    // parry outcome. A magic hit is its skill's own hit or the heavier Niagara hit; a flag adds its own mark over the hit.
    LOCKDOWN_API bool ShowsHit(ELDObservedHitLook Look, uint8 HitFlags);
    // bOwn: the strike is the local player's (white with the ball orange; others' strikes are white only). bFocus: the
    // local player strikes or is struck, shown full size; others' fights are smaller and fainter (80 % size, 70 %
    // strength) so they stay readable but quieter. Reduced effects (EffectScale < 1) drop optional layers and dim.
    struct FLook
    {
        bool bOwn = false;
        bool bFocus = false;
        float EffectScale = 1;
        // ld.Feel / DA_CombatVfx tuning of this kind of layer: size, duration and brightness multipliers.
        float Size = 1, Seconds = 1, Glow = 1;

    };
    // A basic swing's anticipation and arc are the Niagara Tell and Swing (ULDImpactFxSubsystem::SwingTell, Swing).
    // The ink of a physical strike's effects (swing, hit): the local player's own a soft orange, others' a pale ivory.
    LOCKDOWN_API FLinearColor StrikeTint(const FLook& Look);
    // The world effects' element colours (ELDCombatElement), a token of their own: retuning one never changes a HUD
    // accent (LDBroadcast), and the HUD's element chips never change an effect. Shock keeps the approved chain's value.
    LOCKDOWN_API FLinearColor ElementInk(uint8 Element);
    // A cast's release and hit systems by its delivery and modules (LDCastLook): a targeted strike releases the elbow's hook
    // and lands its hit; a push lands the ram's hit, a pull the grab's. ESystem::Count where
    // the carrier itself is the look (a flight, a landing) or the hit is the plain heavy hit. HitDust: the pack dust ring
    // under the struck body (0 = none).
    struct FSkillSystems { ESystem Release = ESystem::Count; ESystem Hit = ESystem::Count; ESystem Aura = ESystem::Count; float HitDust = 0.f; };
    LOCKDOWN_API FSkillSystems SkillSystemsOf(const FLDObservedCastView& Cast);
    // The layers one cast draws in a phase, composed from its public look alone (never a card, recipe or ability id):
    // the windup's warning (its delivery's shape at the composed geometry, the accent element's ring, the heavy tier's
    // ring and marks) and the release (the delivery's burst). Telegraph widths are danger geometry: callers never scale
    // them by tuning. A decor layer is dropped for others' casts and goes first when the pool is full.
    enum class ECastPhase : uint8 { Telegraph, Release };
    enum class ECastAnchor : uint8 { Floor, Hand, Chest };
    enum class ECastInk : uint8 { Main, Accent, Hot, Displace, Control };
    struct FCastLayer
    {
        ESystem System = ESystem::Count;
        EBodyEvent BodyEvent = EBodyEvent::Count;
        ECastAnchor Anchor = ECastAnchor::Floor;
        // End along the facing to the composed reach (else a short aim ahead of a hand, or the anchor itself).
        bool bAlong = false;
        bool bAim = false;
        float Width = 0.f;
        // The width is decoration sized by the layer tuning (a hand's charge), not danger geometry.
        bool bSized = false;
        ECastInk Ink = ECastInk::Main;
        float Glow = 1.f;
        // Seconds of a release layer as a share of the impact tuning's (telegraphs last their windup).
        float Seconds = 0.f;
        bool bDecor = false;
        // An electric strike's spark at the hand (its arcs follow its hits), not a generated system.
        bool bZapSpark = false;
    };
    constexpr int32 MaxTelegraphLayers = 4;
    constexpr int32 MaxReleaseLayersOwn = 2;
    constexpr int32 MaxReleaseLayersOther = 1;
    // A heavy cast's warning edge is one step brighter.
    constexpr float HeavyEdgeGlow = 1.35f;
    LOCKDOWN_API TArray<FCastLayer, TInlineAllocator<4>> CastLayers(const FLDObservedCastView& Cast, ECastPhase Phase, bool bOwn);
    // The colour of a layer's ink for this cast: its main element (else the strike's), its accent, or a tier mark's.
    LOCKDOWN_API FLinearColor CastInkOf(ECastInk Ink, const FLDObservedCastView& Cast, const FLook& Look);
    // active_zap at its release: the contact spark at the casting hand (the arcs follow the hits it lands).
    LOCKDOWN_API FRecipe ZapRelease(const FVector& Hand, const FLook& Look);
    // One landed hit of a strike on a visible body, its slice layers: the skill burst at the chest along Dir for a skill
    // (white, orange for the local player's, element ink for water), water's splash and wet ground, the zap's contact
    // light and scorch on the ground. The basic and finisher hits themselves are the Niagara Hit
    // (ULDImpactFxSubsystem::Hit), a zap's link the Niagara Chain.
    LOCKDOWN_API FRecipe Impact(EStrike Strike, const FVector& Chest, const FVector& Feet, const FVector& Dir, const FVector& From,
        bool bChained, const FLook& Look);
}

// The shaped hit layers over the Niagara burst (LDImpactFx): a flash star facing the camera, a ground mark under the
// struck body and the per-look signature (fire burn ring, water ripples, electric strike, magic sigil, shield shell),
// plus the kill crack where a visible body falls and the own screen edge flash. Each tier and look has its own shape,
// not only its own colour. Local presentation only: layers are spawned for hits this client already sees and never
// touch collision, navigation, sight or authority.
// Masks: SourceData/VFX (rendered by SourceData/VFX/Blender/hit_textures.py) imported by
// Scripts\ImportDemoArt.ps1 -Mode ImportVFX (LDDemoVfxImport) into Folder, with the importer-built materials.
namespace LDHitVfx
{
    constexpr const TCHAR* Folder = TEXT("/Game/Lockdown/Art/VFX/Hit");
    // Translucent unlit: emissive = Glow x mask.r + Ink, opacity = mask.a x Fade.
    constexpr const TCHAR* LayerMaterial = TEXT("/Game/Lockdown/Art/VFX/Hit/M_LDHitLayer");
    // Additive: Glow x Fade x (hex lattice + fresnel rim).
    constexpr const TCHAR* ShellMaterial = TEXT("/Game/Lockdown/Art/VFX/Hit/M_LDHitShell");
    // Translucent fresnel ghost for skeletal afterimages: emissive = Glow x (rim + 0.3), opacity = Fade x (0.25 + 0.75 rim).
    constexpr const TCHAR* GhostMaterial = TEXT("/Game/Lockdown/Art/VFX/Hit/M_LDHitGhost");
    // The hovered or locked enemy's outline (LDBodyOutline), an overlay on the body's own meshes: the mesh pushed out along its
    // normals by OutlineCm, whose far side is the line (opacity Fade) and whose near side tints the body (opacity Fill), both in
    // Glow. Translucent and depth tested, so a wall still hides it.
    constexpr const TCHAR* OutlineMaterial = TEXT("/Game/Lockdown/Art/VFX/Hit/M_LDBodyOutline");
    constexpr const TCHAR* FillParameter = TEXT("Fill");
    constexpr const TCHAR* OutlineWidthParameter = TEXT("OutlineCm");
    constexpr const TCHAR* MaskParameter = TEXT("Mask");
    constexpr const TCHAR* InkParameter = TEXT("Ink");
    constexpr const TCHAR* GlowParameter = TEXT("Glow");
    constexpr const TCHAR* FadeParameter = TEXT("Fade");

    enum class EMask : uint8 { Star, Cross, Ring, Ripple, Burn, Sigil, Crack, Bolt, Hex, ScreenEdge, Count };
    // The manifest id of a mask ("hit_star") and its texture package (Folder/T_hit_star).
    LOCKDOWN_API const TCHAR* MaskId(EMask Mask);
    LOCKDOWN_API FString TexturePackage(const TCHAR* Id);

    // How a layer is placed: a sprite turned to the camera at the chest (Bolt stands upright), a flat mark on the
    // ground under the body, or a sphere shell around the chest.
    enum class EPlace : uint8 { Sprite, Upright, Ground, Shell };
    struct FLayer
    {
        EMask Mask = EMask::Star;
        EPlace Place = EPlace::Sprite;
        float SizeCm = 0;            // the full width at its largest; a sprite is also held to MinSpritePx on screen
        float FromScale = 1, ToScale = 1;
        float DelaySeconds = 0, Seconds = 0;
        float PeakAt = .2f;          // share of Seconds at full brightness before it fades
        float SpinDegPerSec = 0;
        FLinearColor Glow = FLinearColor::Black, Ink = FLinearColor::Black;
        bool bOptional = false;      // dropped with reduced effects: a repeat or a halo, never the tier's or look's shape
    };
    // The heaviest mix (shield absorbed, critical, electric) needs seven.
    constexpr int32 MaxLayers = 8;
    struct FRecipe
    {
        TArray<FLayer, TFixedAllocator<MaxLayers>> Layers;
    };
    // Size, duration and brightness multipliers of every layer: the catalog's saved values (DA_CombatVfx Layer*) times
    // the live impact controls relative to their starting values (ld.Feel.ImpactScale / ImpactMs / ImpactGlow). An
    // impact size or duration of zero turns the layers off, as it turns the Niagara burst off.
    struct FLayerTuning
    {
        float Size = 1, Seconds = 1, Glow = 1;
    };
    LOCKDOWN_API FLayerTuning TuningOf(const LDHitFeel::FTuning& Feel, float AssetSize, float AssetSeconds, float AssetGlow);
    // 0 before DelaySeconds and from Seconds on; a quick rise to 1 at PeakAt, then an ease-out fade.
    LOCKDOWN_API float Brightness(const FLayer& Layer, float AgeSeconds);
    LOCKDOWN_API float ScaleAt(const FLayer& Layer, float AgeSeconds);

    // Distance compensation of the flash sprites: one factor for every sprite, set so the ordinary star
    // (ReferenceSpriteCm, the full-size flash before its pop animation) keeps at least MinSpritePx of a 1080-line view.
    // Every sprite is multiplied by the same factor after its recipe size and animation, so a critical cross stays 1.5x
    // an ordinary star and a water star stays smaller at any distance. Never below 1.
    constexpr float MinSpritePx = 60.f;
    constexpr float ReferenceSpriteCm = 120.f;
    LOCKDOWN_API float SpriteCompensation(float DistanceCm, float FovDegrees);

    // The own screen edge flash and lens fringe for a receipt (LDCombatCues::DealtLethal over the observed flags):
    // a kill red, a critical hit gold, a broken shield cyan; an ordinary hit none. Reduced effects turn it off.
    struct FScreenFlash
    {
        FLinearColor Colour = FLinearColor::Transparent;
        float Seconds = 0;
        float Fringe = 0;            // SceneFringeIntensity at the flash's start
    };
    LOCKDOWN_API FScreenFlash ScreenFlashOf(uint8 DealtFlags, bool bReduced);
    LOCKDOWN_API float ScreenFlashAlpha(const FScreenFlash& Flash, float AgeSeconds);
    // The own body taking a hit: a short, faint red edge that never replaces a stronger flash still playing.
    LOCKDOWN_API FScreenFlash HurtFlashOf(bool bReduced);
    // A busy fight never strobes the whole screen: within ScreenFlashGapSeconds of the last flash's start only a stronger
    // flash (a kill over a critical hit) replaces it; anything else is skipped.
    constexpr float ScreenFlashGapSeconds = .6f;
    LOCKDOWN_API bool ScreenFlashReplaces(const FScreenFlash& Last, float LastAgeSeconds, const FScreenFlash& Next);

    // Particle kit (Niagara NS_LDBurst, its user parameters): one burst of velocity-stretched sparks with a settable
    // gravity and drag (rising embers, falling droplets, hanging motes, fast arcs), soft smoke, a core flash and mesh
    // shards. Every skill release, element hit, landing, muzzle, dash and fall picks a preset tinted by its source.
    enum class EBurst : uint8 { Strike, Muzzle, Flame, Splash, Zap, Frost, Rot, Gust, Arcane, Dash, Aura, Slam, Count };
    struct FBurst
    {
        int32 Sparks = 0, Smoke = 0, Shards = 0;
        FLinearColor SparkColour = FLinearColor::Black, SmokeColour = FLinearColor::Black;
        FLinearColor CoreColour = FLinearColor::Transparent, ShardColour = FLinearColor::Black;
        float Speed = 1, Scale = 1, Life = 1, Drag = .75f;
        FVector Gravity = FVector(0, 0, -980);
        bool IsEmpty() const { return Sparks + Smoke + Shards <= 0 && CoreColour.A <= 0.f; }
    };
    // Reduced effects keep every preset and its colours but spawn fewer particles (x0.45).
    LOCKDOWN_API FBurst BurstOf(EBurst Kind, const FLinearColor& Tint, float EffectScale);

    // One visible cast's look (LDCastLook), layered: its delivery's tint and release burst (self a steel aura, a targeted strike
    // an orange strike, a flight a chalk-white muzzle, a landing a chalk slam); a main element replaces both with its ink and
    // burst, and the first other element is the accent (transparent without one). bElement: it carries an element.
    struct FSkillLook
    {
        FLinearColor Tint = FLinearColor::White;
        EBurst Release = EBurst::Strike;
        FLinearColor Accent = FLinearColor::Transparent;
        bool bElement = false;
    };
    LOCKDOWN_API FSkillLook CastLookOf(const FLDObservedCastView& Cast);
    // 战术专精's cast tint (LDCastLook::Tactical): a high-key cyan-white, the shield's blue at full brightness.
    inline const FLinearColor TacticalTint = FLinearColor(.72f, .95f, 1.f);
    // 二阶形态 (LDCastLook::Evolved, Phase 2E): the cast's release layers grow EvolvedScale and a gold ring opens at its feet;
    // a cast without an accent takes the gold as its accent. Existing systems only, re-sized and re-tinted.
    constexpr float EvolvedScale = 1.25f;
    inline const FLinearColor EvolvedGold = FLinearColor(1.f, .78f, .22f);
    // Phase 2E action cards (ELDObservedBodyHitFx::Card*, LDCombatCards2E.cpp): one generated System on the shown body's floor
    // (bFloor) or chest, re-tinted, sized Width for Seconds, and an optional third-party Pack burst of PackScale; or (bCross)
    // 再给我来一下's graffiti cross on the floor (RefreshCrossOf: two strokes of Width for Seconds). Existing systems and slice
    // textures only; untested in engine. Kind is the ELDObservedBodyHitFx value; an unknown kind has no System and no Pack.
    // 回春's ring and 补一脚's chase ring are worn on the body while they last (CardAuraLookOf), so their events only sound.
    struct FCardFxLook
    {
        LDSliceVfx::ESystem System = LDSliceVfx::ESystem::Count;
        bool bFloor = true;
        bool bCross = false;
        FLinearColor Tint = FLinearColor::White;
        float Width = 0.f;
        float Seconds = 0.f;
        LDSliceVfx::EPack Pack = LDSliceVfx::EPack::Count;
        float PackScale = 0.f;
    };
    LOCKDOWN_API FCardFxLook CardFxLookOf(uint8 Kind);
    // 再给我来一下's "×" under the marked body: two ground strokes of Look.Width crossing at Feet in Look.Tint, the second
    // painted in just after the first (CrossStrokeSeconds each), both held for Look.Seconds (the card's 4 s mark) and left
    // where they were drawn. Empty without bCross.
    constexpr float CrossStrokeSeconds = .12f;
    constexpr float CrossStrokeWidthCm = 16.f;
    LOCKDOWN_API LDSliceVfx::FRecipe RefreshCrossOf(const FVector& Feet, const FCardFxLook& Look);
    // Phase 2E card looks worn on a body while their cue bit lasts (LDObservation::MendAura, ChaseRing, and the reflect
    // window's ReflectWindow; one bit per call): one generated System looping at its feet and following it, in Tint, sized
    // Width (the ring's radius, cm) at Intensity; another body's at CardAuraOtherDim of it. ESystem::Count for any other bit.
    struct FCardAuraLook
    {
        LDSliceVfx::ESystem System = LDSliceVfx::ESystem::Count;
        FLinearColor Tint = FLinearColor::White;
        float Width = 0.f;
        float Intensity = 0.f;
    };
    LOCKDOWN_API FCardAuraLook CardAuraLookOf(uint16 Flag);
    // P3-C (FFA 回春): the look as the viewer sees it. 回春 on the own body is the caster's inward dashed jade ring (RingNext at
    // MendOwnRingCm); on another body it is only a soft jade glow hugging the ankles (OwnMark's wash, MendOtherGlowCm across),
    // never a ground ring another contender could read as a pad or a zone. Every other bit looks the same to everyone.
    constexpr float MendOwnRingCm = 70.f;
    constexpr float MendOtherGlowCm = 60.f;
    LOCKDOWN_API FCardAuraLook CardAuraLookOf(uint16 Flag, bool bOwnBody);
    constexpr float CardAuraOtherDim = .75f;

    // A visible skill effect (ELDObservedProjectileLook): a ground zone's looping particles (NS_LDZone) sized to its
    // radius, a flight's ribbon trail (NS_LDSwingTrail), and the bursts it lands, launches and ends with.
    struct FZone
    {
        bool bShow = false;
        float Rate = 0, Lifetime = 0, Scale = 1;
        FVector Velocity = FVector::ZeroVector;  // along the effect's heading (+X) and up (+Z)
        FLinearColor Colour = FLinearColor::Black;
    };
    LOCKDOWN_API FZone ZoneOf(ELDObservedProjectileLook Look, float RadiusCm, float EffectScale);
    struct FTrail
    {
        bool bShow = false;
        float WidthCm = 0, Lifetime = 0, Rate = 0;
        FLinearColor Colour = FLinearColor::Black;
    };
    LOCKDOWN_API FTrail TrailOf(ELDObservedProjectileLook Look, float EffectScale);
    // The burst a visible effect shows when it first appears (a launch, a landing) and when it ends (a flight's hit,
    // a dropped book); false when the look has none.
    LOCKDOWN_API bool AppearBurstOf(ELDObservedProjectileLook Look, EBurst& Out, FLinearColor& Tint);
    LOCKDOWN_API bool EndBurstOf(ELDObservedProjectileLook Look, EBurst& Out, FLinearColor& Tint);

    // A body moving faster than any run (every dash, not a knock-back or a fall) streaks a trail from its chest and
    // kicks dust where it starts.
    constexpr float DashSpeedCmPerSec = 950.f;
    LOCKDOWN_API bool IsDashing(float Speed2D, bool bKnockback, bool bFalling);
    // Afterimages of a dashing body: a posed translucent copy of its mesh left every IntervalSeconds, fading over
    // Seconds. Reduced effects leave half as many.
    struct FGhosts
    {
        bool bShow = false;
        float IntervalSeconds = 0, Seconds = 0;
        FLinearColor Glow = FLinearColor::Black;
        // An additive rim shell just outside the pose (LDSliceVfx::BodyGlowMaterial) instead of the afterimage material.
        bool bShell = false;
    };
    LOCKDOWN_API FGhosts GhostsOf(const FLinearColor& Tint, float EffectScale);
    LOCKDOWN_API float GhostFade(const FGhosts& Ghosts, float AgeSeconds);
    // P1-D 迷雾消隐剪影: a unit leaving sight (LDObservedPresentation::LeavesSilhouette) leaves an untextured cold grey-blue rim
    // shell of its last pose (bShell) that belongs to no body: it is never picked, hovered, labelled or targeted, slides along
    // the last presented velocity (FogSilhouetteDrift, never a newer position) and is gone after FogSilhouetteSeconds. Reduced
    // effects only dim it: where the unit slipped away is information, not decoration.
    constexpr float FogSilhouetteSeconds = .25f;
    inline const FLinearColor FogSilhouetteGlow = FLinearColor(.36f, .46f, .58f);
    LOCKDOWN_API FGhosts FogSilhouetteOf(float EffectScale);
    // The slide: the last presented velocity, at most FogSilhouetteMaxSpeedCmPerSec (a dash shows its direction, not a jump);
    // zero for a non-finite velocity.
    constexpr double FogSilhouetteMaxSpeedCmPerSec = 1000.;
    LOCKDOWN_API FVector FogSilhouetteDrift(const FVector& LastVelocity);

    // P1-D 免控霸体 (「急眼了」 and the ST-01 control immunity, LDObservation::HoldsControlImmunity): a body in it wears a
    // hard-edged amber rim shell (Shell, re-laid every PulseSeconds so two always overlap) and a hexagon anchor plate flat at its
    // feet (the hit layer material with the Hex mask, BaseSizeCm wide, BaseGlow / BaseInk at BaseFade). Existing material, mask
    // and shell only, re-tinted and re-sized; another body's at ImmuneOtherDim. bShow false when the effect strength is zero.
    inline const FLinearColor ImmuneAmber = FLinearColor(1.f, .62f, .08f);
    constexpr float ImmuneOtherDim = .75f;
    struct FImmuneLook
    {
        bool bShow = false;
        FGhosts Shell;
        float PulseSeconds = 0.f;
        EMask BaseMask = EMask::Hex;
        float BaseSizeCm = 0.f;
        FLinearColor BaseGlow = FLinearColor::Black;
        FLinearColor BaseInk = FLinearColor::Black;
        float BaseFade = 0.f;
    };
    LOCKDOWN_API FImmuneLook ImmuneLookOf(bool bOwnBody, float EffectScale);
    // A hard control or push turned away (EventResisted) or a hostile hit nullified (EventImmune) on a visible body: a burst of
    // fast, falling gold sparks off the chest (the Strike preset re-tinted, no smoke). Empty when the effect strength is zero.
    inline const FLinearColor ImmuneSparkGold = FLinearColor(1.f, .8f, .25f);
    LOCKDOWN_API FBurst ImmuneSparksOf(float EffectScale);

    // An element reaction on a body other than conduct (LDSliceVfx::Conduct) (ELDCombatElement 1..6, the element that set
    // it off; spec 12 floats its name in the same colour): a cross flash and a ground ring in that colour plus the
    // element's particles. ElementTint is the broadcast element ink (LDBroadcast).
    LOCKDOWN_API FLinearColor ElementTint(uint8 Element);
    LOCKDOWN_API EBurst ElementBurst(uint8 Element);
    LOCKDOWN_API FRecipe ForReaction(uint8 Element, float EffectScale, const FLayerTuning& Tuning = FLayerTuning());
    // A public ground state (ELDGroundStateKind): looping particles over its footprint under its line pattern, and the
    // burst a freshly laid one appears with; the electric field has neither (it is the Niagara Field, ULDImpactFxSubsystem::ShowGroundField). The
    // pattern and the owner outline stay (never colour alone).
    LOCKDOWN_API FZone GroundZoneOf(uint8 Kind, float RadiusCm, float EffectScale);
    LOCKDOWN_API bool GroundAppearBurstOf(uint8 Kind, EBurst& Out, FLinearColor& Tint);
}
