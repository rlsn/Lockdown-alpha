#include "Character/LDActionMotion.h"
#include "Development/LDDemoContentDefinitions.h"

LDActionMotion::EFamily LDActionMotion::FamilyOf(bool bAttack, uint8 ComboStep, uint8 Delivery)
{
    if (bAttack) { return ComboStep >= 3 ? EFamily::Finisher : ComboStep == 2 ? EFamily::Cross : EFamily::Jab; }
    if (Delivery == 0) { return EFamily::TwoHandShot; }
    switch (static_cast<ELDDemoTargetMode>(Delivery - 1))
    {
    case ELDDemoTargetMode::Unit:
    case ELDDemoTargetMode::DirectionProjectile: return EFamily::OneHandThrow;
    case ELDDemoTargetMode::GroundPoint: return EFamily::HeavySlam;
    case ELDDemoTargetMode::Self: return EFamily::Ready;
    default: return EFamily::TwoHandShot;
    }
}

const TCHAR* LDActionMotion::FamilyName(EFamily Family)
{
    switch (Family)
    {
    case EFamily::Jab: return TEXT("Jab");
    case EFamily::Cross: return TEXT("Cross");
    case EFamily::Finisher: return TEXT("Finisher");
    case EFamily::OneHandThrow: return TEXT("OneHandThrow");
    case EFamily::TwoHandShot: return TEXT("TwoHandShot");
    case EFamily::HeavySlam: return TEXT("HeavySlam");
    case EFamily::Ready: return TEXT("Ready");
    default: return TEXT("Unknown");
    }
}

LDActionMotion::FShape LDActionMotion::ShapeOf(EFamily Family, float Age, float Impact)
{
    FShape Out;
    if (!FMath::IsFinite(Age) || !FMath::IsFinite(Impact) || Age < 0.f || Impact <= 0.f || Age > Impact + SettleSeconds) { return Out; }
    // Wind-up to 70 % of the windup, snap through at the release, settle back to rest.
    const float Wind = FMath::SmoothStep(0.f, .7f * Impact, Age) * (1.f - FMath::SmoothStep(.7f * Impact, Impact, Age));
    const float Snap = Age <= Impact ? FMath::SmoothStep(.7f * Impact, Impact, Age) : 1.f - FMath::SmoothStep(Impact, Impact + SettleSeconds, Age);
    switch (Family)
    {
    // The right jab loads the right shoulder back, then turns the chest left into the blow.
    case EFamily::Jab: Out.YawDeg = 10.f * Wind - 16.f * Snap; break;
    // The left cross loads the other way and turns further, stepping to the right side.
    case EFamily::Cross: Out.YawDeg = -16.f * Wind + 30.f * Snap; Out.SideCm = 14.f * Snap; Out.LungeScale = 1.3f; break;
    // The finisher sinks back through the windup and drives forward hardest.
    case EFamily::Finisher: Out.YawDeg = -6.f * Snap; Out.LungeScale = 1.8f; break;
    case EFamily::OneHandThrow: Out.YawDeg = 8.f * Wind - 18.f * Snap; break;
    case EFamily::HeavySlam:
    {
        // S1: crouch and load to 70 % of the windup, spring up stretched to the release, land squashed and rebound.
        Out.LungeScale = 1.6f;
        const FVector Crouch(-12.f, 1.05f, .92f), Rise(16.f, .94f, 1.08f), Land(0.f, 1.07f, .93f), Rest(0.f, 1.f, 1.f);
        FVector Pose;
        if (Age <= .7f * Impact) { Pose = FMath::Lerp(Rest, Crouch, FMath::SmoothStep(0.f, .7f * Impact, Age)); }
        else if (Age <= Impact) { Pose = FMath::Lerp(Crouch, Rise, FMath::SmoothStep(.7f * Impact, Impact, Age)); }
        else if (Age <= Impact + SlamLandSeconds) { Pose = FMath::Lerp(Rise, Land, FMath::SmoothStep(Impact, Impact + .05f, Age)); }
        else { Pose = FMath::Lerp(Land, Rest, FMath::SmoothStep(Impact + SlamLandSeconds, Impact + SettleSeconds, Age)); }
        Out.ZCm = float(Pose.X); Out.ScaleXY = float(Pose.Y); Out.ScaleZ = float(Pose.Z);
        break;
    }
    default: break;
    }
    return Out;
}

LDActionMotion::FBlend LDActionMotion::BlendOf(EFamily Family, bool bMoving)
{
    switch (Family)
    {
    // A jab stays light over the stance; the cross turns the chest further.
    case EFamily::Jab: return {0.f, .42f, 1.f};
    case EFamily::Cross: return {0.f, .7f, 1.f};
    case EFamily::OneHandThrow: return {0.f, 1.f, 1.f};
    case EFamily::Ready: return bMoving ? FBlend{0.f, 1.f, 1.f} : FBlend{1.f, 0.f, 0.f};
    // The finisher, set shots and slams shift the whole weight when standing.
    case EFamily::Finisher:
    case EFamily::TwoHandShot:
    case EFamily::HeavySlam: return bMoving ? FBlend{0.f, 1.f, 1.f} : FBlend{1.f, 0.f, 0.f};
    default: return {0.f, 1.f, 1.f};
    }
}

const LDActionMotion::FOwnMotion* LDActionMotion::OwnMotionOf(uint8 Delivery)
{
    // Strike frames measured as the striking hand's furthest reach from the chest (block: the held extension).
    static const FOwnMotion Motions[] = {
        {uint8(uint8(ELDDemoTargetMode::Unit) + 1), TEXT("QN_Melee_Hook"), 0.f, .27f, .47f, false},
        {uint8(uint8(ELDDemoTargetMode::DirectionProjectile) + 1), TEXT("QN_OverhandThrow"), 0.f, .37f, .9f, false},
        {uint8(uint8(ELDDemoTargetMode::Self) + 1), TEXT("QN_Sword_Block"), 0.f, .27f, .9f, false},
    };
    for (const FOwnMotion& Motion : Motions) { if (Delivery != 0 && Motion.Delivery == Delivery) { return &Motion; } }
    return nullptr;
}

const LDActionMotion::FOwnMotion* LDActionMotion::ParagonMotionOf(uint8 Delivery)
{
    // Releases measured by Scripts/ImportParagonAnimations.py (hand_peak: the right hand's furthest reach from the chest);
    // Dekker's throw peaks inside the skipped wind-in, so its release is read off the clip (the arm comes through ~.4 s).
    static const FOwnMotion Motions[] = {
        {uint8(uint8(ELDDemoTargetMode::Unit) + 1), TEXT("PG_Crunch_Ability_GutPunch"), 0.f, .31f, .7f, false},
        {uint8(uint8(ELDDemoTargetMode::DirectionProjectile) + 1), TEXT("PG_Dekker_Ability_Q_V2"), 0.f, .4f, .9f, false},
        {uint8(uint8(ELDDemoTargetMode::GroundPoint) + 1), TEXT("PG_Dekker_Ability_Q_V2"), 0.f, .4f, .9f, false},
        {uint8(uint8(ELDDemoTargetMode::Self) + 1), TEXT("PG_Crunch_Cast"), 0.f, .14f, .7f, false},
    };
    for (const FOwnMotion& Motion : Motions) { if (Delivery != 0 && Motion.Delivery == Delivery) { return &Motion; } }
    return nullptr;
}

const TCHAR* LDActionMotion::ParagonAimClipOf(uint8 Delivery)
{
    if (Delivery == 0) { return nullptr; }
    // A ground landing raises the rift-targeting stance; everything else holds Dekker's aiming loop.
    return Delivery == uint8(uint8(ELDDemoTargetMode::GroundPoint) + 1) ? TEXT("PG_Gideon_Cosmic_Rift_Targeting")
        : TEXT("PG_Dekker_Ability_Q_V2_Targeting_Loop");
}

LDActionMotion::FBlend LDActionMotion::OwnBlendOf(bool bMoving)
{
    return bMoving ? FBlend{0.f, 1.f, 1.f} : FBlend{1.f, 0.f, 0.f};
}
