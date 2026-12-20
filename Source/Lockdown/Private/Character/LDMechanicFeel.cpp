#include "Character/LDMechanicFeel.h"
#include "Audio/LDAudioFeel.h"
#include "Audio/LDAudioSubsystem.h"
#include "Character/LDCharacter.h"
#include "Character/LDHitVfx.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Character/LDImpactFx.h"
#include "Character/LDWallChips.h"
#include "Combat/LDCombatElements.h"
#include "UI/LDControlSettings.h"
#include "UI/LDUIInks.h"
#include "Framework/LDPlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Vision/LDWorldViewRelay.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

namespace
{
#if !UE_BUILD_SHIPPING
int32 GLDFeelLegacy = 0;
FAutoConsoleVariableRef CVarLDFeelLegacy(TEXT("ld.Feel.Legacy"), GLDFeelLegacy,
    TEXT("Presentation only (non-shipping): 1 shows the push, wall, bounce, reflect and chain mechanics as before the 2026-12 feel pass."));
#endif

ULDAudioSubsystem* AudioOf(const UObject& Context)
{
    const UWorld* World = Context.GetWorld();
    UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
    return Instance ? Instance->GetSubsystem<ULDAudioSubsystem>() : nullptr;
}

void Sound(const UObject& Context, ELDAudioCue Cue, bool bOwn, const FVector& At, float Gain, float Pitch)
{
    ULDAudioSubsystem* Audio = AudioOf(Context);
    if (!Audio || Cue == ELDAudioCue::None) { return; }
    if (bOwn) { Audio->Play(Cue, Gain, Pitch); }
    else { Audio->PlayAt(Cue, At, Gain * LDAudioFeel::OtherGain, Pitch); }
}

// The wall's grit by its surface (ELDWallSurface: concrete, rail, creation): dust and chips, sparks off a rail, splinters off a
// placed wall. All existing project systems, re-tinted.
FLinearColor GritOf(uint8 Surface)
{
    switch (Surface)
    {
    case 1: return FLinearColor(1.f, .72f, .28f);
    case 2: return FLinearColor(.6f, .5f, .38f);
    default: return FLinearColor(.62f, .61f, .58f);
    }
}
}

FLinearColor LDMechanicFeel::LinkInk(uint8 Element)
{
    // LDAimDecals' own colour: an element's aim ink with its hue purified (each channel against the strongest, squared);
    // fire its own orange, no element white.
    static const FLinearColor Inks[6] = {LDInk::AimPlain, LDInk::AimFire, LDInk::AimWater, LDInk::AimShock, LDInk::AimChill, LDInk::AimRot};
    if (Element == 0 || Element >= 6) { return FLinearColor(.90f, .93f, .97f); }
    if (Element == 1) { return FLinearColor(1.f, .34f, .05f); }
    const FLinearColor& Ink = Inks[Element];
    const float Peak = FMath::Max3(Ink.R, Ink.G, Ink.B);
    const auto Pure = [Peak](float Channel) { const float Share = FMath::Clamp(Channel / Peak, 0.f, 1.f); return Share * Share; };
    return FLinearColor(Pure(Ink.R), Pure(Ink.G), Pure(Ink.B));
}

bool LDMechanicFeel::Legacy()
{
#if UE_BUILD_SHIPPING
    return false;
#else
    return GLDFeelLegacy != 0;
#endif
}

float LDMechanicFeel::ImpactStopSeconds(float LeftCm, bool bWall)
{
    if (!FMath::IsFinite(LeftCm) || LeftCm <= 0.f) { return bWall ? .03f : .025f; }
    // 30 ms for a graze up to 110 ms for a slam with two metres left.
    return FMath::Clamp(.03f + LeftCm / 2500.f, .03f, .11f);
}

float LDMechanicFeel::ImpactKickCm(float LeftCm)
{
    if (!FMath::IsFinite(LeftCm) || LeftCm <= 0.f) { return 4.f; }
    return FMath::Clamp(4.f + LeftCm / 25.f, 4.f, 14.f);
}

float LDMechanicFeel::LaunchKickCm(float PlanarSpeed)
{
    if (!FMath::IsFinite(PlanarSpeed) || PlanarSpeed <= 600.f) { return 0.f; }
    return FMath::Clamp(PlanarSpeed / 450.f, 2.f, 10.f);
}

void ALDPlayerController::ClientMechanicFx_Implementation(ELDMechanicFx Kind, FVector_NetQuantize At, FVector_NetQuantize Other, uint8 Elements,
    uint8 Strength, const FGuid& Handle, uint32 Epoch, uint32 OwnLife, bool bYouPushed)
{
    PresentMechanicFx(Kind, At, Other, Elements, Strength, Handle, Epoch, OwnLife, bYouPushed);
}

void ALDPlayerController::PresentMechanicFx(ELDMechanicFx Kind, const FVector& At, const FVector& Other, uint8 Elements, uint8 Strength,
    const FGuid& Handle, uint32 Epoch, uint32 OwnLife, bool bYouPushed)
{
    if (LDMechanicFeel::Legacy() || At.ContainsNaN() || Other.ContainsNaN()) { return; }
    UWorld* World = GetWorld();
    ULDImpactFxSubsystem* Impacts = World ? World->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    if (!Impacts) { return; }
    // The body it happened to, as this player shows it (its own body, or the presented proxy).
    ULDHumanoidVisualComponent* Body = nullptr;
    ALDCharacter* OwnPawn = Cast<ALDCharacter>(GetPawn());
    const bool bOwnBody = OwnLife != 0 && OwnPawn && OwnerState.Life == OwnLife;
    if (bOwnBody) { Body = OwnPawn->Body; }
    else if (Handle.IsValid())
    {
        const ALDWorldViewRelay* Relay = LocalView();
        Body = const_cast<ULDHumanoidVisualComponent*>(Relay ? Relay->ReadPresentedBody(Handle, Epoch) : nullptr);
    }
    const bool bReduced = Controls && Controls->bReduceCombatEffects;
    const bool bShake = Controls && Controls->bCameraShake;
    LDSliceVfx::FLook Look;
    Look.EffectScale = Impacts->LocalEffectScale();
    Look.bFocus = bOwnBody || bYouPushed;
    const FVector Way = (Other - At).GetSafeNormal2D();
    const FVector Push = FVector(Other.X, Other.Y, 0.).GetSafeNormal2D();
    const float LeftCm = LDMechanicFeel::LeftCmOf(Strength);
    const float Hard = FMath::Clamp(LeftCm / 250.f, 0.f, 1.f);
    const auto Kick = [&](const FVector& Along, float Cm)
    {
        if (bShake && OwnPawn && (bOwnBody || bYouPushed)) { OwnPawn->MechanicKick(Along, Cm * (bReduced ? .45f : 1.f)); }
    };
    switch (Kind)
    {
    case ELDMechanicFx::WallSlam:
    case ELDMechanicFx::WallBump:
    {
        const bool bSlam = Kind == ELDMechanicFx::WallSlam;
        const uint8 Surface = Elements;
        // At the contact on the wall's face, at chest height: the body's own impact in the surface's grit colour thrown back
        // off the face, a puff of the face's dust and a ring of dust at the foot of the wall. No ice shards (those are the
        // chill element's), no generic wall-impact event (its cyan sparks read as ice on concrete).
        const FVector Floor = Impacts->FloorUnder(At);
        const FVector Contact(At.X, At.Y, Floor.Z + 90.);
        const FVector Back = Contact - Push * 60.;
        const float Size = bSlam ? 1.f : .55f;
        // Metal rings with the ram's warm sparks; concrete and stone throw grey grit (the physical hit's streaks take the
        // tint, which they multiply about threefold: a dark grey lands as stone grey). A slam on concrete throws real stone
        // chips off the face instead of the grey streaks (LDWallChips); the streaks stay while the chip meshes are missing.
        ULDWallChipsSubsystem* WallChips = bSlam && Surface == 0 ? World->GetSubsystem<ULDWallChipsSubsystem>() : nullptr;
        const bool bChips = WallChips && WallChips->Burst(Contact, -Push, Hard, Look.EffectScale, Floor.Z);
        if (Surface == 1)
        {
            Impacts->PlayFree(LDSliceVfx::ESystem::RamHit, Contact, Back, GritOf(Surface), (bSlam ? 120.f : 70.f) * (.7f + .3f * Hard), bSlam ? .55f : .35f, Look);
            Impacts->PlayFree(LDSliceVfx::ESystem::CritBurst, Contact, Back, GritOf(Surface), 60.f * Size, .35f, Look);
        }
        else if (!bChips)
        {
            Impacts->PlayFree(bSlam ? LDSliceVfx::ESystem::HitFinisher : LDSliceVfx::ESystem::HitBasic, Contact + Push * 30., Back,
                GritOf(Surface) * .32f, (bSlam ? 110.f : 65.f) * (.7f + .3f * Hard), bSlam ? .5f : .35f, Look);
        }
        Impacts->PlayPack(LDSliceVfx::EPack::DustRing, FVector(Back.X, Back.Y, Floor.Z + 40.), (bSlam ? .55f : .3f) * (.7f + .3f * Hard));
        Impacts->PlayPack(LDSliceVfx::EPack::DustRing, FVector(At.X, At.Y, Floor.Z + 6.), (bSlam ? .7f : .4f) * (.7f + .3f * Hard));
        if (bSlam) { LDAudioFeel::WallPin(*this, bOwnBody, Surface, Contact); }
        else { Sound(*this, ELDAudioCue::HitBasic, bOwnBody, Contact, .55f, .72f); }
        if (Body) { Body->MechanicImpact(LDMechanicFeel::ImpactStopSeconds(bSlam ? LeftCm : LeftCm * .5f, true), bSlam ? 1.f : .45f); }
        Kick(Push, LDMechanicFeel::ImpactKickCm(bSlam ? LeftCm : LeftCm * .4f));
        return;
    }
    case ELDMechanicFx::BodyCrash:
    {
        const FVector Floor = Impacts->FloorUnder(At);
        const FVector Contact(At.X, At.Y, Floor.Z + 95.);
        Impacts->PlayFree(LDSliceVfx::ESystem::HitFinisher, Contact, Contact + Push * 80., FLinearColor(1.f, .86f, .6f), 70.f + 40.f * Hard, .4f, Look);
        Impacts->PlayFree(LDSliceVfx::ESystem::RamHit, Contact, Contact + Push * 60., FLinearColor(.9f, .86f, .8f), 80.f, .4f, Look);
        Sound(*this, ELDAudioCue::HitFinisher, bOwnBody, Contact, .8f, .78f);
        Sound(*this, ELDAudioCue::HitBasic, bOwnBody, Contact, .6f, .9f);
        if (Body) { Body->MechanicImpact(LDMechanicFeel::ImpactStopSeconds(LeftCm, false), .7f); }
        Kick(Push, LDMechanicFeel::ImpactKickCm(LeftCm * .7f));
        return;
    }
    case ELDMechanicFx::FlightBounce:
    {
        // A sharp spark where the flight turned off the wall, thrown along its way out, and a ricochet's ping.
        const FVector Floor = Impacts->FloorUnder(At);
        const FVector Point(At.X, At.Y, Floor.Z + 120.);
        const FLinearColor Ink = LDObservation::MainElementOf(Elements) != 0 ? LDSliceVfx::ElementInk(LDObservation::MainElementOf(Elements))
            : FLinearColor(1.f, .85f, .45f);
        Impacts->PlayFree(LDSliceVfx::ESystem::CritBurst, Point, Point + Way * 80., Ink, 55.f, .3f, Look);
        Impacts->PlayFree(LDSliceVfx::ESystem::ShardBurst, Point, Point + Way * 60., Ink, 40.f, .35f, Look);
        Sound(*this, ELDAudioCue::PropSparks, bYouPushed, Point, .65f, 1.45f);
        return;
    }
    case ELDMechanicFx::FlightReflect:
    case ELDMechanicFx::BodyTurned:
    {
        // 打回去: a cold flash where it was sent back, a burst along the new way, the parry's clang.
        const FVector Floor = Impacts->FloorUnder(At);
        const FVector Point(At.X, At.Y, Floor.Z + (Kind == ELDMechanicFx::FlightReflect ? 120. : 90.));
        Impacts->PlayFree(LDSliceVfx::ESystem::BraceBurst, Point, Point + Way * 90., FLinearColor(.5f, .95f, 1.f), 90.f, .45f, Look);
        Impacts->PlayFree(LDSliceVfx::ESystem::CritBurst, Point, Point + Way * 80., FLinearColor(.75f, 1.f, 1.f), 60.f, .3f, Look);
        Sound(*this, ELDAudioCue::SelfParry, bYouPushed, Point, .85f, Kind == ELDMechanicFx::FlightReflect ? 1.15f : .95f);
        if (bYouPushed) { Kick(-Way, 5.f); }
        return;
    }
    case ELDMechanicFx::FlightReturn:
    {
        const FVector Floor = Impacts->FloorUnder(At);
        const FVector Point(At.X, At.Y, Floor.Z + 120.);
        Impacts->PlayFree(LDSliceVfx::ESystem::ReturnState, Point, Point + Way * 60., FLinearColor(.72f, .42f, 1.f), 60.f, .45f, Look);
        Sound(*this, ELDAudioCue::FlightPass, bYouPushed, Point, .7f, 1.3f);
        return;
    }
    case ELDMechanicFx::ChainHop:
    {
        // Every hop is drawn as a link from body to body in its element's ink, or the plain ink; an electric hop keeps its
        // own arc too (the struck body's chain, LDImpactFx).
        const uint8 Main = LDObservation::MainElementOf(Elements);
        const FVector From = Impacts->FloorUnder(At) + FVector(0, 0, 95);
        const FVector To = Impacts->FloorUnder(Other) + FVector(0, 0, 95);
        // The link in the element's own ink (the aim indicator's colours): the chain system's bolt paints its own warm
        // palette whatever the tint, so the line itself is drawn by the world labels over everything (a dark edge, the ink,
        // a light core; LDWorldLabels), never under a reaction's fireball. A tinted spark where it leaves and lands.
        const FLinearColor Ink = LDMechanicFeel::LinkInk(Main);
        const double Now = World->GetTimeSeconds();
        MechanicLinks.RemoveAll([Now](const FLDMechanicLinkFlash& Link) { return Now - Link.StartSec > LDMechanicFeel::LinkSeconds; });
        MechanicLinks.Add({From, To, Ink, Now});
        Impacts->PlayFree(LDSliceVfx::ESystem::HitBasic, From, From + (To - From).GetSafeNormal() * 40., Ink * .9f, 40.f, .25f, Look);
        Impacts->PlayFree(LDSliceVfx::ESystem::HitBasic, To - (To - From).GetSafeNormal() * 40., To, Ink * .9f, 55.f, .3f, Look);
        Sound(*this, ELDAudioCue::HitBasic, bYouPushed, To, .5f, 1.25f);
        return;
    }
    case ELDMechanicFx::ThornReturn:
    {
        // 反伤: the attacker's own blow pricks it back. A spray of rust-red streaks bursts off its chest away from the thorn
        // holder, a small sharp spark in it, a quick prick of a sound and a short stop of the struck body; bigger as the share
        // of its health it lost grows (8% of its maximum or more is the full prick; LDObservation::ThornStrengthOf).
        const FVector Floor = Impacts->FloorUnder(At);
        const FVector Chest(At.X, At.Y, Floor.Z + 95.);
        const FVector Away = (At - Other).GetSafeNormal2D();
        const FVector Out = Away.IsNearlyZero() ? FVector(1., 0., 0.) : Away;
        const float Share = FMath::Clamp(float(Strength) / 80.f, 0.f, 1.f);
        const FLinearColor Thorn(1.f, .36f, .2f);
        // RamHit's short tinted streaks, not ShardBurst: the shard system ignores the tint and scatters metre-long crystals
        // across the street (seen in the mechanics-closing capture).
        Impacts->PlayFree(LDSliceVfx::ESystem::RamHit, Chest - Out * 20., Chest + Out * 70., Thorn, 60.f + 40.f * Share, .3f, Look);
        Impacts->PlayFree(LDSliceVfx::ESystem::CritBurst, Chest, Chest + Out * 50., FLinearColor(1.f, .72f, .5f), 30.f + 20.f * Share, .22f, Look);
        Sound(*this, ELDAudioCue::HitBasic, bOwnBody, Chest, .5f + .3f * Share, 1.4f);
        if (Body) { Body->MechanicImpact(.025f + .04f * Share, .3f + .4f * Share); }
        if (bOwnBody) { Kick(Out, 3.f + 4.f * Share); }
        return;
    }
    default: return;
    }
}
