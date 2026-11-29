#include "Combat/LDSkillCraft.h"

#include "Combat/LDAttributeProjection.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDSkillGrowth.h"

namespace LDSkillCraftDetail
{
    bool AddInto(int64& InOut, int64 Amount)
    {
        if (Amount<0 || InOut<0 || InOut>MAX_int64-Amount) { return false; }
        InOut+=Amount;
        return true;
    }

    // A + B as an exact rational; both are nonnegative lengths in cm.
    bool AddCm(FLDDemoRational& InOut, const FLDDemoRational& Amount)
    {
        if (Amount.Denominator<=0 || Amount.Numerator<0) { return false; }
        if (InOut.Denominator<=0) { InOut=Amount; return true; }
        const int64 A=InOut.Numerator, B=InOut.Denominator, C=Amount.Numerator, D=Amount.Denominator;
        if (B==D) { return AddInto(InOut.Numerator,C); }
        if (A>MAX_int64/D || C>MAX_int64/B || B>MAX_int64/D || A*D>MAX_int64-C*B) { return false; }
        InOut.Numerator=A*D+C*B;
        InOut.Denominator=B*D;
        return true;
    }

    FLDDemoEffectDefinition& FindOrAdd(FLDDemoAbilityValues& Values, ELDDemoEffectOp Op, bool& bAdded)
    {
        FLDDemoEffectDefinition* Found=Values.Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& Row) { return Row.GetOp()==Op; });
        bAdded=Found==nullptr;
        if (Found) { return *Found; }
        FLDDemoEffectDefinition& Row=Values.Effects.AddDefaulted_GetRef();
        Row.Opcode=static_cast<uint16>(Op);
        return Row;
    }
}

bool LDSkillCraft::IsPayloadOp(ELDDemoEffectOp Op)
{
    switch (Op)
    {
    case ELDDemoEffectOp::Damage: case ELDDemoEffectOp::Burn: case ELDDemoEffectOp::Breach: case ELDDemoEffectOp::Wet:
    case ELDDemoEffectOp::Electrify: case ELDDemoEffectOp::Chill: case ELDDemoEffectOp::Rot: case ELDDemoEffectOp::Slow:
    case ELDDemoEffectOp::Stun: case ELDDemoEffectOp::Knockback:
        return true;
    default:
        return false;
    }
}

// The four deliveries hand the release's one hit payload to the bodies they reach (a unit, a flight's contacts, a ground
// impact, a self area), so each carries every payload operation; the other target forms are no delivery of a crafted skill.
bool LDSkillCraft::Delivers(ELDDemoTargetMode Mode, ELDDemoEffectOp Op)
{
    if (!IsPayloadOp(Op)) { return false; }
    switch (Mode)
    {
    case ELDDemoTargetMode::Self: case ELDDemoTargetMode::Unit: case ELDDemoTargetMode::DirectionProjectile:
    case ELDDemoTargetMode::GroundPoint:
        return true;
    default:
        return false;
    }
}

bool LDSkillCraft::Fits(ELDDemoTargetMode Mode, const FLDDemoCardDefinition& Card)
{
    if (Card.Form!=ELDCardForm::Build) { return false; }
    for (const FLDDemoEffectDefinition& Effect : Card.Effects)
    {
        if (IsPayloadOp(Effect.GetOp()) && !Delivers(Mode,Effect.GetOp())) { return false; }
    }
    return true;
}

int64 LDSkillCraft::MomentumCostP2(const FLDDemoCardDefinition& Card)
{
    int64 Out=0;
    for (const FLDDemoEffectDefinition& Effect : Card.Effects)
    {
        if (Effect.GetOp()==ELDDemoEffectOp::CraftCost) { Out+=FMath::Max<int64>(Effect.BaseP2,0); }
    }
    return Out;
}

bool LDSkillCraft::AddCopy(ELDDemoTargetMode Mode, TConstArrayView<FLDDemoEffectDefinition> Effects, FLDDemoAbilityValues& Values,
    int64& WindupMs, FString& Error)
{
    using namespace LDSkillCraftDetail;
    for (const FLDDemoEffectDefinition& Effect : Effects)
    {
        const ELDDemoEffectOp Op=Effect.GetOp();
        if (Op==ELDDemoEffectOp::CraftCost)
        {
            if (!AddInto(Values.MomentumCostP2,Effect.BaseP2) || !AddInto(Values.CooldownMs,Effect.AmountMs)
                || !AddInto(WindupMs,Effect.DelayMs))
            {
                Error=TEXT("A build card's cost overflows its host.");
                return false;
            }
            continue;
        }
        // Workshop modifiers (reshape, cooldown_cost ...) are read from the installed cards by their own handlers.
        if (!IsPayloadOp(Op)) { continue; }
        if (!Delivers(Mode,Op))
        {
            Error=FString::Printf(TEXT("A build card carries effect %d its host's delivery %d cannot deliver."),int32(Op),int32(Mode));
            return false;
        }
        bool bAdded=false;
        FLDDemoEffectDefinition& Into=FindOrAdd(Values,Op,bAdded);
        bool bFits=true;
        switch (Op)
        {
        case ELDDemoEffectOp::Damage:
            bFits=AddInto(Into.BaseP2,Effect.BaseP2) && AddInto(Into.ADRatioBp,Effect.ADRatioBp) && AddInto(Into.APRatioBp,Effect.APRatioBp)
                && AddInto(Into.AdaptiveRatioBp,Effect.AdaptiveRatioBp) && AddInto(Into.MaxHPRatioBp,Effect.MaxHPRatioBp)
                && AddInto(Into.ResistRatioBp,Effect.ResistRatioBp);
            // A hit carries one package: an adaptive host keeps choosing its type from the caster's attack and power; a
            // host without damage of its own takes the type of the first package it is given.
            if (bAdded) { Into.DamageType=Effect.DamageType; }
            break;
        case ELDDemoEffectOp::Burn: case ELDDemoEffectOp::Breach:
            if (Effect.Count<0 || Into.Count>MAX_int32-Effect.Count) { bFits=false; }
            else { Into.Count+=Effect.Count; }
            break;
        case ELDDemoEffectOp::Slow:
            Into.RatioBp=FMath::Max(Into.RatioBp,Effect.RatioBp);
            bFits=AddInto(Into.DurationMs,Effect.DurationMs);
            break;
        case ELDDemoEffectOp::Stun:
            bFits=AddInto(Into.DurationMs,Effect.DurationMs);
            break;
        case ELDDemoEffectOp::Knockback:
            bFits=AddCm(Into.DistanceCm,Effect.DistanceCm);
            Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
            Into.ExtraDurationMs=FMath::Max(Into.ExtraDurationMs,Effect.ExtraDurationMs);
            break;
        case ELDDemoEffectOp::Rot:
            Into.RatioBp=FMath::Max(Into.RatioBp,Effect.RatioBp);
            Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
            break;
        default:
            // wet, electrify, chill: present once.
            break;
        }
        if (!bFits)
        {
            Error=FString::Printf(TEXT("A build card's effect %d overflows its host."),int32(Op));
            return false;
        }
    }
    return true;
}

bool LDSkillCraft::Compose(const FLDAttributeProjection& Projection, FName Active, const FLDDemoContentSnapshot& Content,
    ELDDemoTargetMode Mode, FLDDemoAbilityValues& Values, int64& WindupMs, FString& Error)
{
    const int64 PerLevelBp=Content.Get().Parameters.SkillGrowthPerLevelBp;
    for (const FLDInstalledCardTerm& Term : Projection.InstalledCards)
    {
        if (Term.TargetKind!=ELDCardTargetKind::Skill || Term.Active!=Active) { continue; }
        const FLDDemoCardDefinition* Card=nullptr;
        FString LookupError;
        if (!Content.FindCardByName(Term.CardId,Card,LookupError) || !Card)
        {
            Error=FString::Printf(TEXT("Installed card %s is not in the approved catalog: %s"),*Term.CardId.ToString(),*LookupError);
            return false;
        }
        if (Card->Form!=ELDCardForm::Build) { continue; }
        // Fixed amounts grow with the holder's level like the host's own; ratios, times and costs do not.
        const int64 Factor=LDSkillGrowth::FactorBp(PerLevelBp,Term.Level);
        TArray<FLDDemoEffectDefinition> Grown;
        Grown.Reserve(Card->Effects.Num());
        for (const FLDDemoEffectDefinition& Authored : Card->Effects)
        {
            if (Factor<=0 || !LDSkillGrowth::GrowEffect(Authored,Factor,Grown.AddDefaulted_GetRef()))
            {
                Error=FString::Printf(TEXT("Installed card %s does not grow for level %u."),*Term.CardId.ToString(),uint32(Term.Level));
                return false;
            }
        }
        if (!AddCopy(Mode,Grown,Values,WindupMs,Error))
        {
            Error=FString::Printf(TEXT("%s on %s: %s"),*Term.CardId.ToString(),*Active.ToString(),*Error);
            return false;
        }
    }
    return true;
}
