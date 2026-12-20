#include "Combat/LDCombatElements.h"
#include "Combat/LDCombatDirector.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDSkillGrowth.h"

namespace LDCombatElementsDetail
{
    double Cm(const FLDDemoRational& Value)
    { return Value.Denominator>0 ? double(Value.Numerator)/double(Value.Denominator) : 0.; }

    int64 Share(int64 ValueP2, int64 Bp)
    {
        if (ValueP2<=0 || Bp<=0) { return 0; }
        if (ValueP2/10000>MAX_int64/Bp) { return MAX_int64; }
        return ValueP2/10000*Bp+ValueP2%10000*Bp/10000;
    }

    int32 Small(int64 Value) { return int32(FMath::Clamp<int64>(Value,0,MAX_int32)); }
}

FLDElementTerms FLDElementTerms::From(const FLDDemoContentParameters& Parameters)
{
    using namespace LDCombatElementsDetail;
    const FLDDemoElementParameters& E=Parameters.Elements;
    FLDElementTerms Terms;
    Terms.WetMs=Parameters.WetMs;
    Terms.WetSlowBp=Parameters.WetSlowBp;
    Terms.ShockMs=E.ShockMs;
    Terms.ShockEveryNth=Small(E.ShockEveryNthHit);
    Terms.ShockRatioBp=E.ShockRatioBp;
    Terms.ShockSplashRadiusCm=Cm(E.ShockSplashRadiusCm);
    Terms.ChillMs=E.ChillMs;
    Terms.ChillAttackSlowBp=E.ChillAttackSlowBp;
    Terms.ChillMoveSlowBp=E.ChillMoveSlowBp;
    Terms.RotMs=E.RotMs;
    Terms.RotHealCutBp=E.RotHealCutBp;
    Terms.RotShieldCutBp=E.RotShieldCutBp;
    Terms.RotPerSecP2=E.RotPerSecP2;
    Terms.RotAPRatioPerSecBp=E.RotAPRatioPerSecBp;
    Terms.RotTickMs=E.RotTickMs;
    Terms.ElementSkillRatioBp=E.ElementSkillRatioBp;
    Terms.RotSkillRatioPerSecBp=E.RotSkillRatioPerSecBp;
    Terms.PushMs=E.PushMs;
    Terms.ReactionBaseP2=Parameters.ReactionBaseP2;
    Terms.ReactionPerLevelP2=Parameters.ReactionPerLevelP2;
    Terms.ReactionAPRatioBp=Parameters.ReactionAPRatioBp;
    Terms.ReactionLockMs=Parameters.ReactionLockMs;
    Terms.FogRadiusCm=Cm(Parameters.FogRadiusCm);
    Terms.FogMs=Parameters.FogMs;
    Terms.FogIntervalMs=Parameters.FogIntervalMs;
    Terms.ConductRatioBp=E.ConductRatioBp;
    Terms.ConductRadiusCm=Cm(Parameters.ConductRadiusCm);
    Terms.ConductSlowBp=Parameters.ConductSlowBp;
    Terms.ConductSlowMs=Parameters.ConductSlowMs;
    Terms.OverloadRatioBp=E.OverloadRatioBp;
    Terms.OverloadRadiusCm=Cm(Parameters.OverloadRadiusCm);
    Terms.OverloadBreachStacks=Small(Parameters.OverloadBreachStacks);
    Terms.MeltRatioBp=E.MeltRatioBp;
    Terms.MethaneRatioBp=E.MethaneRatioBp;
    Terms.MethaneBurnStacks=Small(E.MethaneBurnStacks);
    Terms.MethaneRadiusCm=Cm(E.MethaneRadiusCm);
    Terms.FreezeRootMs=E.FreezeRootMs;
    Terms.FermentRotMs=E.FermentRotMs;
    Terms.FermentHealCutBp=E.FermentHealCutBp;
    Terms.ShatterSkillDamageBp=E.ShatterSkillDamageBp;
    Terms.ShatterMs=E.ShatterMs;
    Terms.CorrodeBreachStacks=Small(E.CorrodeBreachStacks);
    Terms.CorrodeBreachMs=E.CorrodeBreachMs;
    Terms.FrostbiteAttackSlowBp=E.FrostbiteAttackSlowBp;
    Terms.FrostbiteMs=E.FrostbiteMs;
    Terms.SkillGrowthPerLevelBp=Parameters.SkillGrowthPerLevelBp;
    return Terms;
}

bool FLDElementTerms::IsUsable() const
{
    const auto Ratio=[](int64 Bp) { return Bp>0 && Bp<10000; };
    return WetMs>0 && Ratio(WetSlowBp) && ShockMs>0 && ShockEveryNth>0 && ShockRatioBp>0 && ShockSplashRadiusCm>0
        && ChillMs>0 && Ratio(ChillAttackSlowBp) && Ratio(ChillMoveSlowBp) && RotMs>0 && Ratio(RotHealCutBp)
        && RotPerSecP2>=0 && RotAPRatioPerSecBp>=0 && RotTickMs>0 && PushMs>0
        && ReactionBaseP2>=0 && ReactionPerLevelP2>=0 && ReactionAPRatioBp>=0 && FogRadiusCm>0 && FogMs>0
        && FogIntervalMs>0 && FogIntervalMs<=FogMs && ConductRatioBp>0 && ConductRadiusCm>0 && Ratio(ConductSlowBp)
        && ConductSlowMs>0 && OverloadRatioBp>0 && OverloadRadiusCm>0 && OverloadBreachStacks>0 && MeltRatioBp>0
        && MethaneRatioBp>0 && MethaneBurnStacks>0 && MethaneRadiusCm>0 && FreezeRootMs>0
        && FermentRotMs>0 && Ratio(FermentHealCutBp) && ShatterSkillDamageBp>0 && ShatterMs>0
        && CorrodeBreachStacks>0 && CorrodeBreachMs>0 && Ratio(FrostbiteAttackSlowBp) && FrostbiteMs>0
        && SkillGrowthPerLevelBp>=0;
}

FLDGroundTerms FLDGroundTerms::From(const FLDDemoContentParameters& Parameters)
{
    using namespace LDCombatElementsDetail;
    const FLDDemoGroundParameters& G=Parameters.Ground;
    FLDGroundTerms Terms;
    const auto Kind=[&Terms](ELDGroundStateKind At, const FLDDemoRational& Radius, int64 LifeMs, int64 TickMs)
    { Terms.Kinds[uint8(At)]={Cm(Radius),LifeMs,TickMs}; };
    Kind(ELDGroundStateKind::Puddle,G.PuddleRadiusCm,G.PuddleMs,G.PuddleTickMs);
    // Ice lays nothing on a tick (its inertia is read by every authority step from the bodies standing on it).
    Kind(ELDGroundStateKind::Ice,G.IceRadiusCm,G.IceMs,G.IceMs);
    Kind(ELDGroundStateKind::Fire,G.FireRadiusCm,G.FireMs,G.FireTickMs);
    Kind(ELDGroundStateKind::Miasma,G.MiasmaRadiusCm,G.MiasmaMs,G.MiasmaTickMs);
    Kind(ELDGroundStateKind::Field,G.FieldRadiusCm,G.FieldMs,G.FieldTickMs);
    Terms.IceAccelScaleBp=G.IceAccelScaleBp;
    Terms.IceDisplacementScaleBp=G.IceDisplacementScaleBp;
    Terms.FireBurnStacks=Small(G.FireBurnStacks);
    Terms.FieldRatioBp=G.FieldRatioBp;
    Terms.MaxPerOwner=Small(G.MaxPerOwner);
    Terms.MaxTotal=Small(G.MaxTotal);
    return Terms;
}

bool FLDGroundTerms::IsUsable() const
{
    for (int32 Index=1; Index<LDGroundStateKindCount; ++Index)
    {
        const FLDGroundKindTerms& Kind=Kinds[Index];
        if (Kind.RadiusCm<=0 || Kind.LifeMs<=0 || Kind.TickMs<=0 || Kind.TickMs>Kind.LifeMs) { return false; }
    }
    return IceAccelScaleBp>0 && IceAccelScaleBp<10000 && IceDisplacementScaleBp>10000 && FireBurnStacks>0 && FieldRatioBp>0
        && MaxPerOwner>0
        && MaxTotal>=MaxPerOwner;
}

namespace LDCombatElements
{
    ELDCombatElement WaveRelay(ELDCombatElement Held, TConstArrayView<ELDCombatElement> Legal)
    {
        using E=ELDCombatElement;
        static constexpr E Ring[]={E::Water,E::Chill,E::Fire,E::Rot,E::Shock};
        const int32 Start=MakeArrayView(Ring).IndexOfByKey(Held);
        if (Start==INDEX_NONE) { return E::None; }
        const int32 Count=UE_ARRAY_COUNT(Ring);
        for (int32 Step=1; Step<Count; ++Step)
        {
            const E Candidate=Ring[(Start+Step)%Count];
            if (Legal.Contains(Candidate)) { return Candidate; }
        }
        return E::None;
    }

    ELDCombatReaction ReactionOf(ELDCombatElement Held, ELDCombatElement Incoming)
    {
        using E=ELDCombatElement;
        using R=ELDCombatReaction;
        if (Held==E::None || Incoming==E::None || Held==Incoming) { return R::None; }
        const uint8 A=FMath::Min(uint8(Held),uint8(Incoming)), B=FMath::Max(uint8(Held),uint8(Incoming));
        // Rows by the lower element (fire 1, water 2, shock 3, chill 4), columns by the higher (.. rot 5).
        static const R Table[LDCombatElementCount][LDCombatElementCount]=
        {
            {R::None,R::None,R::None,R::None,R::None,R::None},
            {R::None,R::None,R::Fog,R::Overload,R::Melt,R::Methane},
            {R::None,R::None,R::None,R::Conduct,R::Freeze,R::Ferment},
            {R::None,R::None,R::None,R::None,R::Shatter,R::Corrode},
            {R::None,R::None,R::None,R::None,R::None,R::Frostbite},
            {R::None,R::None,R::None,R::None,R::None,R::None},
        };
        return A<LDCombatElementCount && B<LDCombatElementCount ? Table[A][B] : R::None;
    }

    FLDReactionRule RuleOf(ELDCombatReaction Reaction, const FLDElementTerms& Terms)
    {
        FLDReactionRule Rule;
        switch (Reaction)
        {
        case ELDCombatReaction::Fog: Rule.PrimaryRatioBp=10000; break;
        case ELDCombatReaction::Overload:
            Rule.PrimaryRatioBp=Terms.OverloadRatioBp;
            Rule.SplashRadiusCm=Terms.OverloadRadiusCm;
            Rule.SplashRatioBp=10000;
            break;
        case ELDCombatReaction::Melt:
            Rule.PrimaryRatioBp=Terms.MeltRatioBp;
            Rule.Ground=ELDGroundStateKind::Puddle;
            break;
        case ELDCombatReaction::Methane:
            Rule.PrimaryRatioBp=Terms.MethaneRatioBp;
            Rule.SplashRadiusCm=Terms.MethaneRadiusCm;
            Rule.SplashRatioBp=10000;
            break;
        // The control and status reactions also deal R once (their effect rides on that hit).
        case ELDCombatReaction::Freeze:
        case ELDCombatReaction::Ferment:
        case ELDCombatReaction::Shatter:
        case ELDCombatReaction::Corrode:
        case ELDCombatReaction::Frostbite:
            Rule.PrimaryRatioBp=10000;
            break;
        case ELDCombatReaction::Conduct:
            Rule.PrimaryRatioBp=Terms.ConductRatioBp;
            Rule.SplashRadiusCm=Terms.ConductRadiusCm;
            Rule.SplashRatioBp=10000;
            Rule.bSplashWetOnly=true;
            break;
        default: break;
        }
        return Rule;
    }

    int64 ReactionDamageP2(int32 Level, int64 SourceAPP2, const FLDElementTerms& Terms)
    {
        const int64 Steps=FMath::Max<int64>(Level-1,0);
        const int64 PerLevel=FMath::Max<int64>(Terms.ReactionPerLevelP2,0);
        const int64 Growth=PerLevel>0 && Steps>MAX_int64/PerLevel ? MAX_int64 : PerLevel*Steps;
        const int64 FromAP=LDCombatElementsDetail::Share(FMath::Max<int64>(SourceAPP2,0),FMath::Max<int64>(Terms.ReactionAPRatioBp,0));
        const int64 Base=FMath::Max<int64>(Terms.ReactionBaseP2,0);
        if (Growth>MAX_int64-Base || FromAP>MAX_int64-Base-Growth) { return MAX_int64; }
        return Base+Growth+FromAP;
    }

    int64 ReactionDamageP2(const FLDElementApplier& Applier, const FLDElementTerms& Terms)
    {
        const int64 Formula=ReactionDamageP2(Applier.Level,Applier.SourceAPP2,Terms);
        return FMath::Max(Formula,LDCombatElementsDetail::Share(FMath::Max<int64>(Applier.SkillRowP2,0),
            FMath::Max<int64>(Terms.ElementSkillRatioBp,0)));
    }

    int64 ScaledP2(int64 ValueP2, int64 RatioBp) { return LDCombatElementsDetail::Share(ValueP2,RatioBp); }

    bool MarkActive(const FLDCombatElementMark& Mark, int64 AtMs)
    {
        return Mark.Kind!=ELDCombatElement::None && Mark.ExpiresAtMs>AtMs;
    }

    ELDCombatElement ElementOf(bool bBurning, const FLDCombatElementMark& Mark, int64 AtMs)
    {
        if (bBurning) { return ELDCombatElement::Fire; }
        return MarkActive(Mark,AtMs) ? Mark.Kind : ELDCombatElement::None;
    }

    bool CountShockHit(FLDCombatElementMark& Mark, int32 EveryNth, int64 AtMs)
    {
        if (Mark.Kind!=ELDCombatElement::Shock || !MarkActive(Mark,AtMs) || EveryNth<=0) { return false; }
        Mark.ShockHits=FMath::Min(Mark.ShockHits+1,EveryNth);
        if (Mark.ShockHits<EveryNth) { return false; }
        Mark.ShockHits=0;
        return true;
    }

    int64 RotPerSecondP2(int32 Level, int64 SourceAPP2, const FLDElementTerms& Terms)
    {
        using namespace LDCombatElementsDetail;
        int64 Base=0;
        const int64 Factor=LDSkillGrowth::FactorBp(Terms.SkillGrowthPerLevelBp,
            uint8(FMath::Clamp(Level,1,int32(MAX_uint8))));
        if (!LDSkillGrowth::GrowP2(FMath::Max<int64>(Terms.RotPerSecP2,0),Factor,Base)) { Base=0; }
        const int64 FromAP=Share(FMath::Max<int64>(SourceAPP2,0),Terms.RotAPRatioPerSecBp);
        return FromAP>MAX_int64-Base ? MAX_int64 : Base+FromAP;
    }

    int64 RotTickP2(int32 Level, int64 SourceAPP2, const FLDElementTerms& Terms)
    {
        if (Terms.RotTickMs<=0) { return 0; }
        const int64 Sum=RotPerSecondP2(Level,SourceAPP2,Terms);
        if (Sum>MAX_int64/Terms.RotTickMs) { return MAX_int64/1000; }
        return Sum*Terms.RotTickMs/1000;
    }

    int64 RotPerSecondP2(const FLDElementApplier& Applier, const FLDElementTerms& Terms)
    {
        return FMath::Max(RotPerSecondP2(Applier.Level,Applier.SourceAPP2,Terms),LDCombatElementsDetail::Share(
            FMath::Max<int64>(Applier.SkillRowP2,0),FMath::Max<int64>(Terms.RotSkillRatioPerSecBp,0)));
    }

    int64 RotTickP2(const FLDElementApplier& Applier, const FLDElementTerms& Terms)
    {
        if (Terms.RotTickMs<=0) { return 0; }
        const int64 Sum=RotPerSecondP2(Applier,Terms);
        if (Sum>MAX_int64/Terms.RotTickMs) { return MAX_int64/1000; }
        return Sum*Terms.RotTickMs/1000;
    }

    int64 AfterRotP2(int64 AmountP2, const FLDCombatElementMark& Mark, int64 AtMs)
    {
        if (AmountP2<=0) { return 0; }
        if (Mark.Kind!=ELDCombatElement::Rot || !MarkActive(Mark,AtMs) || Mark.HealCutBp<=0) { return AmountP2; }
        return AmountP2-LDCombatElementsDetail::Share(AmountP2,FMath::Min<int64>(Mark.HealCutBp,10000));
    }

    int64 AfterRotShieldP2(int64 AmountP2, const FLDCombatElementMark& Mark, int64 AtMs)
    {
        if (AmountP2<=0) { return 0; }
        const int64 CutBp=FMath::Max(Mark.ShieldCutBp,Mark.HealCutBp);
        if (Mark.Kind!=ELDCombatElement::Rot || !MarkActive(Mark,AtMs) || CutBp<=0) { return AmountP2; }
        return AmountP2-LDCombatElementsDetail::Share(AmountP2,FMath::Min<int64>(CutBp,10000));
    }

    FGroundConversion GroundConversion(ELDGroundStateKind Kind, ELDCombatElement Incoming)
    {
        using E=ELDCombatElement;
        using G=ELDGroundStateKind;
        FGroundConversion Out;
        switch (Kind)
        {
        case G::Puddle:
            if (Incoming==E::Shock) { Out.Becomes=G::Field; }
            else if (Incoming==E::Chill) { Out.Becomes=G::Ice; }
            else if (Incoming==E::Fire) { Out.bFog=true; Out.bVanishes=true; }
            break;
        case G::Ice:
            if (Incoming==E::Fire) { Out.Becomes=G::Puddle; }
            break;
        case G::Fire:
            if (Incoming==E::Water) { Out.bFog=true; Out.bVanishes=true; }
            break;
        case G::Miasma:
            if (Incoming==E::Fire) { Out.bBurst=true; Out.bVanishes=true; }
            break;
        default: break;
        }
        return Out;
    }

    ELDCombatElement GroundElement(ELDGroundStateKind Kind)
    {
        switch (Kind)
        {
        case ELDGroundStateKind::Puddle: return ELDCombatElement::Water;
        case ELDGroundStateKind::Fire: return ELDCombatElement::Fire;
        case ELDGroundStateKind::Miasma: return ELDCombatElement::Rot;
        case ELDGroundStateKind::Field: return ELDCombatElement::Shock;
        default: return ELDCombatElement::None;
        }
    }

    ELDGroundStateKind GroundForElement(ELDCombatElement Element)
    {
        switch (Element)
        {
        case ELDCombatElement::Fire: return ELDGroundStateKind::Fire;
        case ELDCombatElement::Water: return ELDGroundStateKind::Puddle;
        case ELDCombatElement::Shock: return ELDGroundStateKind::Field;
        case ELDCombatElement::Chill: return ELDGroundStateKind::Ice;
        case ELDCombatElement::Rot: return ELDGroundStateKind::Miasma;
        default: return ELDGroundStateKind::None;
        }
    }

    bool TakeGroundTouch(TArray<FLDGroundTouch>& Touches, const FGuid& Owner, uint8 Kind, int64 TickAtMs, int64 TickMs)
    {
        const int64 Period=FMath::Max<int64>(TickMs,1);
        Touches.RemoveAll([TickAtMs,Period](const FLDGroundTouch& Touch) { return Touch.AtMs>TickAtMs || TickAtMs-Touch.AtMs>=Period; });
        if (Touches.ContainsByPredicate([&Owner,Kind](const FLDGroundTouch& Touch) { return Touch.Owner==Owner && Touch.Kind==Kind; }))
        { return false; }
        Touches.Add({Owner,Kind,TickAtMs});
        return true;
    }

    bool GroundContains(const FLDGroundState& Ground, const FVector& Foot)
    {
        const FVector2D Offset(Foot.X-Ground.CentreCm.X,Foot.Y-Ground.CentreCm.Y);
        if (Ground.AngleDegrees>0)
        {
            if (Offset.SizeSquared()>Ground.RadiusCm*Ground.RadiusCm) { return false; }
            if (Offset.IsNearlyZero()) { return true; }
            const double Cos=FVector2D::DotProduct(Offset.GetSafeNormal(),Ground.Heading.GetSafeNormal());
            return Cos>=FMath::Cos(FMath::DegreesToRadians(Ground.AngleDegrees*.5))-1e-9;
        }
        if (Ground.HalfLengthCm<=0) { return Offset.SizeSquared()<=Ground.RadiusCm*Ground.RadiusCm; }
        const FVector2D Along=Ground.Heading.GetSafeNormal();
        const double T=FMath::Clamp(FVector2D::DotProduct(Offset,Along),-Ground.HalfLengthCm,Ground.HalfLengthCm);
        return (Offset-Along*T).SizeSquared()<=Ground.RadiusCm*Ground.RadiusCm;
    }

    bool WindIntersectsGround(const FVector& OriginCm, const FVector& Heading, double LengthCm, double HalfWidthCm,
        const FLDGroundState& Ground)
    {
        if (LengthCm<=0. || HalfWidthCm<=0. || Ground.RadiusCm<=0.) { return false; }
        const FVector2D Fwd=FVector2D(Heading.X,Heading.Y).GetSafeNormal();
        if (Fwd.IsNearlyZero()) { return false; }
        const FVector2D Right(-Fwd.Y,Fwd.X);
        const auto ToLocal=[&](const FVector2D& WorldPt)->FVector2D
        {
            const FVector2D Rel=WorldPt-FVector2D(OriginCm.X,OriginCm.Y);
            return FVector2D(FVector2D::DotProduct(Rel,Fwd),FVector2D::DotProduct(Rel,Right));
        };
        const auto ToWorld=[&](const FVector2D& LocalPt)->FVector
        {
            const FVector2D W=FVector2D(OriginCm.X,OriginCm.Y)+Fwd*LocalPt.X+Right*LocalPt.Y;
            return FVector(W.X,W.Y,Ground.CentreCm.Z);
        };
        const auto PointToBoxDistSq=[&](const FVector2D& P)->double
        {
            const double ClampedX=FMath::Clamp(P.X,0.,LengthCm);
            const double ClampedY=FMath::Clamp(P.Y,-HalfWidthCm,HalfWidthCm);
            return FMath::Square(P.X-ClampedX)+FMath::Square(P.Y-ClampedY);
        };
        const auto SegIntersectsSeg=[](const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D)->bool
        {
            const auto Cross=[](const FVector2D& U, const FVector2D& V) { return U.X*V.Y-U.Y*V.X; };
            const FVector2D R=B-A, S=D-C, AC=C-A;
            const double Den=Cross(R,S);
            if (FMath::Abs(Den)<=1e-9) { return false; }
            const double T=Cross(AC,S)/Den, U=Cross(AC,R)/Den;
            return T>=-1e-9 && T<=1.+1e-9 && U>=-1e-9 && U<=1.+1e-9;
        };
        const FVector2D Corners[4]={
            FVector2D(0.,-HalfWidthCm), FVector2D(LengthCm,-HalfWidthCm),
            FVector2D(LengthCm,HalfWidthCm), FVector2D(0.,HalfWidthCm)
        };
        const auto SegToBoxDistSq=[&](const FVector2D& A, const FVector2D& B)->double
        {
            double Best=FMath::Min(PointToBoxDistSq(A),PointToBoxDistSq(B));
            if (Best<=0.) { return 0.; }
            for (int32 E=0; E<4; ++E)
            {
                const FVector2D& E0=Corners[E];
                const FVector2D& E1=Corners[(E+1)%4];
                if (SegIntersectsSeg(A,B,E0,E1)) { return 0.; }
                const FVector2D AB=B-A;
                const double LenSq=AB.SizeSquared();
                const double T=LenSq>1e-9 ? FMath::Clamp(FVector2D::DotProduct(E0-A,AB)/LenSq,0.,1.) : 0.;
                Best=FMath::Min(Best,(E0-(A+AB*T)).SizeSquared());
            }
            return Best;
        };

        const FVector2D Centre2D(Ground.CentreCm.X,Ground.CentreCm.Y);
        const FVector2D LocalCentre=ToLocal(Centre2D);
        // 1. Sector footprint: check vertices, apex, radial boundary segments, and closest points on wind edges to apex.
        if (Ground.AngleDegrees>0.)
        {
            if (PointToBoxDistSq(LocalCentre)<=0.) { return true; }
            for (const FVector2D& Corner : Corners)
            {
                if (GroundContains(Ground,ToWorld(Corner))) { return true; }
            }
            const FVector2D GHead=Ground.Heading.GetSafeNormal();
            const double HalfRad=FMath::DegreesToRadians(Ground.AngleDegrees*.5);
            for (const double Sign : {-1., 1.})
            {
                const double C=FMath::Cos(Sign*HalfRad), S=FMath::Sin(Sign*HalfRad);
                const FVector2D RayDir(GHead.X*C-GHead.Y*S, GHead.X*S+GHead.Y*C);
                const FVector2D RayEnd=ToLocal(Centre2D+RayDir*Ground.RadiusCm);
                if (SegToBoxDistSq(LocalCentre,RayEnd)<=1e-6) { return true; }
            }
            for (int32 E=0; E<4; ++E)
            {
                const FVector2D& E0=Corners[E];
                const FVector2D& E1=Corners[(E+1)%4];
                const FVector2D Edge=E1-E0;
                const double LenSq=Edge.SizeSquared();
                const double T=LenSq>1e-9 ? FMath::Clamp(FVector2D::DotProduct(LocalCentre-E0,Edge)/LenSq,0.,1.) : 0.;
                if (GroundContains(Ground,ToWorld(E0+Edge*T))) { return true; }
            }
            return false;
        }
        // 2. Circle footprint: exact Euclidean distance from Centre to wind rectangle <= RadiusCm.
        if (Ground.HalfLengthCm<=0.)
        {
            return PointToBoxDistSq(LocalCentre)<=FMath::Square(Ground.RadiusCm);
        }
        // 3. Capsule-band footprint: exact 2D distance between band segment and wind rectangle <= RadiusCm.
        const FVector2D Along=Ground.Heading.GetSafeNormal();
        const FVector2D SegA=ToLocal(Centre2D-Along*Ground.HalfLengthCm);
        const FVector2D SegB=ToLocal(Centre2D+Along*Ground.HalfLengthCm);
        return SegToBoxDistSq(SegA,SegB)<=FMath::Square(Ground.RadiusCm);
    }

    void GroundEvictions(const TArray<FLDGroundState>& Live, const FGuid& Owner, int32 MaxPerOwner, int32 MaxTotal,
        TArray<int32>& OutDescending)
    {
        OutDescending.Reset();
        TArray<int32> Order;
        for (int32 Index=0; Index<Live.Num(); ++Index) { Order.Add(Index); }
        Order.Sort([&Live](int32 Left, int32 Right) { return Live[Left].CreatedSerial<Live[Right].CreatedSerial; });
        int32 OwnerCount=0;
        for (int32 Index : Order) { if (Live[Index].Owner.SourceEntity==Owner) { ++OwnerCount; } }
        int32 Total=Live.Num();
        for (int32 Index : Order)
        {
            const bool bOwners=Live[Index].Owner.SourceEntity==Owner;
            if ((bOwners && OwnerCount>=MaxPerOwner) || Total>=MaxTotal)
            {
                OutDescending.Add(Index);
                --Total;
                if (bOwners) { --OwnerCount; }
            }
        }
        OutDescending.Sort([](int32 Left, int32 Right) { return Left>Right; });
    }

    ELDCombatHitCategory CategoryOf(const FLDCombatHit& Hit)
    {
        if (Hit.bStatusSettle || Hit.bBurnTick) { return ELDCombatHitCategory::StatusSettle; }
        if (Hit.HitClass==ELDCombatHitClass::BasicPrimary) { return ELDCombatHitCategory::BasicPrimary; }
        if (Hit.bDirectAbilityDamage) { return ELDCombatHitCategory::SkillDirect; }
        return ELDCombatHitCategory::SkillHit;
    }

    const TCHAR* ReactionName(ELDCombatReaction Reaction)
    {
        switch (Reaction)
        {
        case ELDCombatReaction::Fog: return TEXT("fog");
        case ELDCombatReaction::Conduct: return TEXT("conduct");
        case ELDCombatReaction::Overload: return TEXT("overload");
        case ELDCombatReaction::Melt: return TEXT("melt");
        case ELDCombatReaction::Methane: return TEXT("methane");
        case ELDCombatReaction::Freeze: return TEXT("freeze");
        case ELDCombatReaction::Ferment: return TEXT("ferment");
        case ELDCombatReaction::Shatter: return TEXT("shatter");
        case ELDCombatReaction::Corrode: return TEXT("corrode");
        case ELDCombatReaction::Frostbite: return TEXT("frostbite");
        default: return TEXT("none");
        }
    }

    const TCHAR* ElementName(ELDCombatElement Element)
    {
        switch (Element)
        {
        case ELDCombatElement::Fire: return TEXT("fire");
        case ELDCombatElement::Water: return TEXT("water");
        case ELDCombatElement::Shock: return TEXT("shock");
        case ELDCombatElement::Chill: return TEXT("chill");
        case ELDCombatElement::Rot: return TEXT("rot");
        default: return TEXT("none");
        }
    }

    ELDCombatElement FromDemo(ELDDemoElement Element)
    {
        switch (Element)
        {
        case ELDDemoElement::Fire: return ELDCombatElement::Fire;
        case ELDDemoElement::Water: return ELDCombatElement::Water;
        case ELDDemoElement::Electric: return ELDCombatElement::Shock;
        case ELDDemoElement::Chill: return ELDCombatElement::Chill;
        case ELDDemoElement::Rot: return ELDCombatElement::Rot;
        default: return ELDCombatElement::None;
        }
    }

    const TCHAR* GroundName(ELDGroundStateKind Kind)
    {
        switch (Kind)
        {
        case ELDGroundStateKind::Puddle: return TEXT("puddle");
        case ELDGroundStateKind::Ice: return TEXT("ice");
        case ELDGroundStateKind::Fire: return TEXT("fire");
        case ELDGroundStateKind::Miasma: return TEXT("miasma");
        case ELDGroundStateKind::Field: return TEXT("field");
        default: return TEXT("none");
        }
    }
}
