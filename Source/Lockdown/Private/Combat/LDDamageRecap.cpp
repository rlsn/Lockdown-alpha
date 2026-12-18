#include "Combat/LDDamageRecap.h"
#include "Combat/LDCombatElements.h"
#include "Combat/LDCombatControlRules.h"
#include "Combat/LDCombatSourceRules.h"

namespace LDDamageRecapDetail
{
bool SourceLess(const FLDCombatSourceRef& A, const FLDCombatSourceRef& B)
{
    if (A.Kind!=B.Kind) { return uint8(A.Kind)<uint8(B.Kind); }
    return A.DefinitionId.LexicalLess(B.DefinitionId);
}

bool LineLess(const FLDDamageLine& A, const FLDDamageLine& B)
{
    if (A.Source!=B.Source) { return SourceLess(A.Source,B.Source); }
    if (A.Reaction!=B.Reaction) { return A.Reaction<B.Reaction; }
    if (A.Consumed!=B.Consumed) { return A.Consumed<B.Consumed; }
    return A.Setter<B.Setter;
}

// ELDCombatElement and ELDCombatReaction (Combat/LDCombatElements.h) both end at their third value.
// A consumed element is one a target can hold (fire..rot); the reactions are ELDCombatReaction 1..13 (6, 9 and 12 retired).
constexpr uint8 LastElement=uint8(ELDCombatElement::Rot);
constexpr uint8 LastReaction=uint8(ELDCombatReaction::Frostbite);

bool AttackerLess(const FLDDamageLine& A, const FLDDamageLine& B)
{
    if (A.Contender!=B.Contender) { return A.Contender<B.Contender; }
    return A.MonsterId.LexicalLess(B.MonsterId);
}
}

bool LDDamageRecap::Record(TArray<FLDDamageSample>& Log, const FLDDamageLine& Hit, int64 NowMs, int64 WindowMs,
    int64 ShieldP2, int64 HealthAfterP2, int64 ShieldAfterP2, int64 HealthLostP2, int64 ShieldDrainedP2)
{
    if (Hit.DamageP2<=0 || WindowMs<=0) { return false; }
    Log.RemoveAll([NowMs,WindowMs](const FLDDamageSample& Sample) { return Sample.AtMs>NowMs || NowMs-Sample.AtMs>WindowMs; });
    Log.Add({NowMs,Hit,FMath::Clamp<int64>(ShieldP2,0,Hit.DamageP2),FMath::Max<int64>(HealthAfterP2,0),FMath::Max<int64>(ShieldAfterP2,0),
        HealthLostP2<0 ? -1 : FMath::Min<int64>(HealthLostP2,Hit.DamageP2),ShieldDrainedP2<0 ? -1 : ShieldDrainedP2});
    return true;
}

bool LDDamageRecap::RecordControl(TArray<FLDControlSample>& Log, const FLDControlSample& Control, int64 WindowMs)
{
    if (Control.DurationMs<=0 || WindowMs<=0) { return false; }
    const int64 NowMs=Control.AtMs;
    Log.RemoveAll([NowMs,WindowMs](const FLDControlSample& Each) { return Each.AtMs>NowMs || NowMs-(Each.AtMs+Each.DurationMs)>WindowMs; });
    Log.Add(Control);
    if (Log.Num()>MaxControls) { Log.RemoveAt(0,Log.Num()-MaxControls); }
    return true;
}

int32 LDDamageRecap::EndControls(TArray<FLDControlSample>& Log, uint8 Kind, int64 NowMs)
{
    int32 Cut=0;
    for (FLDControlSample& Each : Log)
    {
        if (Each.Kind!=Kind || Each.AtMs>NowMs || Each.AtMs+Each.DurationMs<=NowMs) { continue; }
        Each.DurationMs=NowMs-Each.AtMs;
        ++Cut;
    }
    Log.RemoveAll([](const FLDControlSample& Each) { return Each.DurationMs<=0; });
    return Cut;
}

namespace LDDamageRecapDetail
{
struct FTimelinePoint
{
    int64 AtMs=0;
    int64 FirstMs=0;
    FLDRecapHit Hit;
};

// Folds each point into the latest earlier group of its attacker (and source unless bAnySource) begun at most MergeMs
// before it; a group sits at its latest hit and keeps the pools after it. Oldest first.
TArray<FTimelinePoint> MergeTimeline(const TArray<FTimelinePoint>& In, int64 MergeMs, bool bAnySource)
{
    TArray<FTimelinePoint> Out;
    for (const FTimelinePoint& Point : In)
    {
        FTimelinePoint* Group=nullptr;
        for (int32 Index=Out.Num()-1; Index>=0; --Index)
        {
            FTimelinePoint& Candidate=Out[Index];
            if (Candidate.Hit.Contender==Point.Hit.Contender && Candidate.Hit.MonsterId==Point.Hit.MonsterId
                && (bAnySource || Candidate.Hit.Source==Point.Hit.Source)) { Group=&Candidate; break; }
        }
        if (Group && Point.AtMs-Group->FirstMs<=MergeMs)
        {
            // The grown group moves to the end: at one timestamp the output keeps the commit order of the last hits.
            FTimelinePoint Grown=*Group;
            Out.RemoveAt(int32(Group-Out.GetData()));
            Grown.AtMs=Point.AtMs;
            Grown.Hit.HealthP2+=Point.Hit.HealthP2;
            Grown.Hit.ShieldP2+=Point.Hit.ShieldP2;
            Grown.Hit.HealthAfterP2=Point.Hit.HealthAfterP2;
            Grown.Hit.ShieldAfterP2=Point.Hit.ShieldAfterP2;
            Out.Add(MoveTemp(Grown));
        }
        else { Out.Add(Point); }
    }
    Out.StableSort([](const FTimelinePoint& A, const FTimelinePoint& B) { return A.AtMs<B.AtMs; });
    return Out;
}
}

void LDDamageRecap::Timeline(const TArray<FLDDamageSample>& Log, const TArray<FLDControlSample>& Controls, int64 DeathAtMs,
    int64 WindowMs, const FGuid& Victim, const TArray<FGuid>& Assisters, TArray<FLDRecapHit>& OutHits,
    TArray<FLDRecapControl>& OutControls)
{
    using LDDamageRecapDetail::FTimelinePoint;
    OutHits.Reset();
    OutControls.Reset();
    WindowMs=FMath::Min<int64>(WindowMs,MAX_int32);
    if (WindowMs<=0) { return; }
    TArray<FGuid> Readable=Assisters;
    if (Victim.IsValid()) { Readable.AddUnique(Victim); }
    TArray<FTimelinePoint> Raw;
    for (const FLDDamageSample& Sample : Log)
    {
        if (Sample.Line.DamageP2<=0 || Sample.AtMs>DeathAtMs || DeathAtMs-Sample.AtMs>WindowMs) { continue; }
        FTimelinePoint& Point=Raw.AddDefaulted_GetRef();
        Point.AtMs=Point.FirstMs=Sample.AtMs;
        Point.Hit.Contender=Sample.Line.Contender;
        Point.Hit.MonsterId=Sample.Line.MonsterId;
        Point.Hit.Source=Sample.Line.Source;
        Point.Hit.ShieldP2=FMath::Clamp<int64>(Sample.ShieldP2,0,Sample.Line.DamageP2);
        Point.Hit.HealthP2=Sample.Line.DamageP2-Point.Hit.ShieldP2;
        Point.Hit.HealthAfterP2=FMath::Max<int64>(Sample.HealthAfterP2,0);
        Point.Hit.ShieldAfterP2=FMath::Max<int64>(Sample.ShieldAfterP2,0);
        // The line starts from the health the hit really took (overkill past zero is not health); the amounts stay whole.
        Point.Hit.HealthBeforeP2=Point.Hit.HealthAfterP2+(Sample.HealthLostP2>=0 ? Sample.HealthLostP2 : Point.Hit.HealthP2);
        // The pool before the hit: what it drained (unmitigated), not its mitigated share of the damage.
        Point.Hit.ShieldBeforeP2=Point.Hit.ShieldAfterP2+(Sample.ShieldDrainedP2>=0 ? Sample.ShieldDrainedP2 : Point.Hit.ShieldP2);
        if (Sample.Line.Contender.IsValid()) { Readable.AddUnique(Sample.Line.Contender); }
    }
    Raw.StableSort([](const FTimelinePoint& A, const FTimelinePoint& B) { return A.AtMs<B.AtMs; });
    // The narrowest merge window that fits wins; within one window, hits keep their source when they can.
    TArray<FTimelinePoint> Points;
    for (int64 MergeMs=HitMergeMs; ; MergeMs=FMath::Min(MergeMs*2,WindowMs))
    {
        Points=LDDamageRecapDetail::MergeTimeline(Raw,MergeMs,false);
        if (Points.Num()<=MaxHits) { break; }
        Points=LDDamageRecapDetail::MergeTimeline(Raw,MergeMs,true);
        if (Points.Num()<=MaxHits || MergeMs>=WindowMs) { break; }
    }
    if (Points.Num()>MaxHits) { Points.RemoveAt(0,Points.Num()-MaxHits); }
    // The line starts before the earliest kept hit: with attackers interleaved, that may open a later group than the first.
    if (!Points.IsEmpty())
    {
        const FTimelinePoint* Earliest=&Points[0];
        for (const FTimelinePoint& Point : Points) { if (Point.FirstMs<Earliest->FirstMs) { Earliest=&Point; } }
        Points[0].Hit.HealthBeforeP2=Earliest->Hit.HealthBeforeP2;
        Points[0].Hit.ShieldBeforeP2=Earliest->Hit.ShieldBeforeP2;
    }
    for (FTimelinePoint& Point : Points)
    {
        Point.Hit.BeforeMs=int32(DeathAtMs-Point.AtMs);
        OutHits.Add(Point.Hit);
    }
    const int64 StartMs=DeathAtMs-WindowMs;
    for (const FLDControlSample& Control : Controls)
    {
        if (Control.DurationMs<=0 || Control.AtMs>DeathAtMs) { continue; }
        const int64 BeginMs=FMath::Max(Control.AtMs,StartMs);
        const int64 EndMs=FMath::Min(Control.AtMs+Control.DurationMs,DeathAtMs);
        if (EndMs<=BeginMs) { continue; }
        FLDRecapControl& Row=OutControls.AddDefaulted_GetRef();
        Row.BeforeMs=int32(DeathAtMs-BeginMs);
        Row.DurationMs=int32(EndMs-BeginMs);
        Row.Kind=Control.Kind;
        if (Control.Contender.IsValid() && Readable.Contains(Control.Contender)) { Row.Contender=Control.Contender; }
        Row.MonsterId=Control.MonsterId;
    }
    OutControls.StableSort([](const FLDRecapControl& A, const FLDRecapControl& B) { return A.BeforeMs>B.BeforeMs; });
    if (OutControls.Num()>MaxControls) { OutControls.RemoveAt(0,OutControls.Num()-MaxControls); }
}

bool LDDamageRecap::ValidateTimeline(const FLDDeathRecapView& Recap, FString& Error)
{
    if (Recap.Hits.Num()>MaxHits || Recap.Controls.Num()>MaxControls)
    {
        Error=FString::Printf(TEXT("A recap timeline has %d hits and %d controls, above the bounds of %d and %d."),
            Recap.Hits.Num(),Recap.Controls.Num(),MaxHits,MaxControls);
        return false;
    }
    if (Recap.MaxHealthP2<0 || (!Recap.Hits.IsEmpty() && Recap.MaxHealthP2==0))
    {
        Error=TEXT("A recap timeline has no max health.");
        return false;
    }
    for (int32 Index=0; Index<Recap.Hits.Num(); ++Index)
    {
        const FLDRecapHit& Hit=Recap.Hits[Index];
        if (Hit.BeforeMs<0 || Hit.BeforeMs>Recap.WindowMs || (Index>0 && Hit.BeforeMs>Recap.Hits[Index-1].BeforeMs)
            || Hit.HealthP2<0 || Hit.ShieldP2<0 || Hit.HealthP2+Hit.ShieldP2<=0 || Hit.HealthAfterP2<0 || Hit.ShieldAfterP2<0
            || Hit.HealthBeforeP2<0 || Hit.ShieldBeforeP2<0)
        {
            Error=TEXT("A recap timeline hit is out of its window, order or amounts.");
            return false;
        }
    }
    for (int32 Index=0; Index<Recap.Controls.Num(); ++Index)
    {
        const FLDRecapControl& Control=Recap.Controls[Index];
        const ELDControlKind Kind=ELDControlKind(Control.Kind);
        const bool bKind=Control.Kind<=uint8(ELDControlKind::Silence) && Kind!=ELDControlKind::Slow;
        if (!bKind || Control.DurationMs<=0 || Control.BeforeMs>Recap.WindowMs || Control.DurationMs>Control.BeforeMs
            || (Index>0 && Control.BeforeMs>Recap.Controls[Index-1].BeforeMs))
        {
            Error=TEXT("A recap timeline control is malformed.");
            return false;
        }
    }
    Error.Reset();
    return true;
}

void LDDamageRecap::Summarize(const TArray<FLDDamageSample>& Log, int64 DeathAtMs, int64 WindowMs, TArray<FLDDamageLine>& Out)
{
    Out.Reset();
    if (WindowMs<=0) { return; }
    // Each attacker's total over all its sources, for the attacker order.
    TArray<FLDDamageLine> Attackers;
    for (const FLDDamageSample& Sample : Log)
    {
        if (Sample.Line.DamageP2<=0 || Sample.AtMs>DeathAtMs || DeathAtMs-Sample.AtMs>WindowMs) { continue; }
        const FLDDamageLine& Hit=Sample.Line;
        // P1-E ledger: what the hit really took from each pool (overkill is not health). An unknown amount falls back to
        // the mitigated split of the committed damage, as the timeline does.
        const int64 ShieldShareP2=FMath::Clamp<int64>(Sample.ShieldP2,0,Hit.DamageP2);
        const int64 HealthP2=Sample.HealthLostP2>=0 ? Sample.HealthLostP2 : Hit.DamageP2-ShieldShareP2;
        const int64 BrokenP2=Sample.ShieldDrainedP2>=0 ? Sample.ShieldDrainedP2 : ShieldShareP2;
        FLDDamageLine* Row=Out.FindByPredicate([&Hit](const FLDDamageLine& Candidate) { return Candidate.SameKey(Hit); });
        if (Row) { Row->DamageP2+=Hit.DamageP2; }
        else
        {
            Row=&Out.Add_GetRef(Hit);
            Row->HealthLostP2=0;
            Row->ShieldBrokenP2=0;
        }
        Row->HealthLostP2+=HealthP2;
        Row->ShieldBrokenP2+=BrokenP2;
        if (FLDDamageLine* Total=Attackers.FindByPredicate([&Hit](const FLDDamageLine& Candidate) { return Candidate.SameAttacker(Hit); }))
        { Total->DamageP2+=Hit.DamageP2; }
        else { Attackers.Add(Hit); }
    }
    const auto TotalOf=[&Attackers](const FLDDamageLine& Line)
    {
        const FLDDamageLine* Total=Attackers.FindByPredicate([&Line](const FLDDamageLine& Candidate) { return Candidate.SameAttacker(Line); });
        return Total ? Total->DamageP2 : int64(0);
    };
    Out.Sort([&TotalOf](const FLDDamageLine& A, const FLDDamageLine& B)
    {
        if (!A.SameAttacker(B))
        {
            const int64 TotalA=TotalOf(A), TotalB=TotalOf(B);
            return TotalA!=TotalB ? TotalA>TotalB : LDDamageRecapDetail::AttackerLess(A,B);
        }
        return A.DamageP2!=B.DamageP2 ? A.DamageP2>B.DamageP2 : LDDamageRecapDetail::LineLess(A,B);
    });
}

void LDDamageRecap::HideUnreadableSetters(TArray<FLDDamageSample>& Log, int64 DeathAtMs, int64 WindowMs, const FGuid& Victim,
    const TArray<FGuid>& Assisters)
{
    TArray<FGuid> Readable=Assisters;
    if (Victim.IsValid()) { Readable.AddUnique(Victim); }
    for (const FLDDamageSample& Sample : Log)
    {
        if (Sample.Line.DamageP2>0 && Sample.AtMs<=DeathAtMs && DeathAtMs-Sample.AtMs<=WindowMs && Sample.Line.Contender.IsValid())
        { Readable.AddUnique(Sample.Line.Contender); }
    }
    for (FLDDamageSample& Sample : Log)
    {
        if (Sample.Line.Setter.IsValid() && !Readable.Contains(Sample.Line.Setter)) { Sample.Line.Setter.Invalidate(); }
    }
}

bool LDDamageRecap::AddTotal(TArray<FLDDamageLine>& Totals, const FLDCombatSourceRef& Source, int64 DamageP2)
{
    if (DamageP2<=0) { return false; }
    if (FLDDamageLine* Row=Totals.FindByPredicate([&Source](const FLDDamageLine& Candidate) { return Candidate.Source==Source; }))
    {
        Row->DamageP2+=DamageP2;
        return true;
    }
    FLDDamageLine& Row=Totals.AddDefaulted_GetRef();
    Row.Source=Source;
    Row.DamageP2=DamageP2;
    return true;
}

void LDDamageRecap::SortTotals(TArray<FLDDamageLine>& Totals)
{
    Totals.Sort([](const FLDDamageLine& A, const FLDDamageLine& B)
    { return A.DamageP2!=B.DamageP2 ? A.DamageP2>B.DamageP2 : LDDamageRecapDetail::SourceLess(A.Source,B.Source); });
}

TArray<TPair<FGuid,FLDCombatSourceRef>> LDDamageRecap::MainSkills(const TArray<FLDDamageLine>& Lines, const FGuid& Victim)
{
    struct FBest { FGuid Attacker; FLDCombatSourceRef Source; int64 P2 = 0; };
    TArray<FBest> Best;
    for (const FLDDamageLine& Line : Lines)
    {
        if (!Line.Contender.IsValid() || Line.Contender == Victim || Line.Source.Kind != ELDCombatSourceKind::Learned
            || Line.Source.DefinitionId.IsNone() || Line.DamageP2 <= 0) { continue; }
        FBest* Row = Best.FindByPredicate([&Line](const FBest& Each) { return Each.Attacker == Line.Contender; });
        if (!Row)
        {
            Row = &Best.AddDefaulted_GetRef();
            Row->Attacker = Line.Contender;
        }
        // The same skill over several lines (reactions it set off apart) adds up before it is compared.
        int64 Sum = 0;
        for (const FLDDamageLine& Other : Lines)
        {
            if (Other.Contender == Line.Contender && Other.Source == Line.Source && Other.DamageP2 > 0) { Sum += Other.DamageP2; }
        }
        if (Sum > Row->P2) { Row->P2 = Sum; Row->Source = Line.Source; }
    }
    TArray<TPair<FGuid,FLDCombatSourceRef>> Out;
    for (const FBest& Row : Best)
    {
        if (Out.Num() >= MaxBuilds) { break; }
        Out.Emplace(Row.Attacker, Row.Source);
    }
    return Out;
}

FLDSeatDamageView LDDamageRecap::SeatDamage(const FGuid& Contender, const TArray<FLDDamageLine>& SortedTotals)
{
    FLDSeatDamageView Seat;
    Seat.Contender=Contender;
    Seat.bAvailable=true;
    for (int32 Index=0; Index<SortedTotals.Num(); ++Index)
    {
        if (Index<SeatLines) { Seat.Lines.Add(SortedTotals[Index]); }
        else { Seat.RestP2+=FMath::Max<int64>(0,SortedTotals[Index].DamageP2); }
    }
    return Seat;
}

int32 LDDamageRecap::SkillSlotOf(const FLDCombatSourceRef& Source, const FLDBuildProjectionInput& Build, const FLDDemoContentDefinitions& Content)
{
    const auto SkillSlot=[&Build,&Content](FName Skill) -> int32
    {
        if (Skill.IsNone()) { return int32(INDEX_NONE); }
        if (const FLDLearnedActiveValue* Held=Build.Actives.FindByPredicate([Skill](const FLDLearnedActiveValue& Each) { return Each.AbilityId==Skill; }))
        {
            switch (Held->Entry)
            {
            case ELDCombatEntry::Q: return 0;
            case ELDCombatEntry::W: return 1;
            case ELDCombatEntry::E: return 2;
            default: break;
            }
        }
        return LDCombatSourceRules::SlotOf(Content,Skill);
    };
    int32 Slot=INDEX_NONE;
    if (Source.Kind==ELDCombatSourceKind::Learned) { Slot=SkillSlot(Source.DefinitionId); }
    else if (Source.Kind==ELDCombatSourceKind::Card && !Source.DefinitionId.IsNone())
    {
        for (const FLDInstalledCardValue& Installed : Build.Cards)
        {
            if (Installed.CardId!=Source.DefinitionId) { continue; }
            const int32 Hosted=Installed.TargetKind==ELDCardTargetKind::Skill ? SkillSlot(Installed.Active) : INDEX_NONE;
            // A copy off the skills, or copies on two slots: the card's damage belongs to no one slot.
            if (Hosted==INDEX_NONE || (Slot!=INDEX_NONE && Slot!=Hosted)) { return SlotOther; }
            Slot=Hosted;
        }
    }
    return Slot>=0 && Slot<SlotOther ? Slot : SlotOther;
}

bool LDDamageRecap::AddSlotDamage(FSlotDamage& Into, int32 Slot, bool bContenderVictim, bool bFinalField, int64 HealthLostP2,
    int64 ShieldDrainedP2)
{
    const int64 AmountP2=FMath::Max<int64>(0,HealthLostP2)+FMath::Max<int64>(0,ShieldDrainedP2);
    if (!bContenderVictim || AmountP2<=0) { return false; }
    const int32 Index=Slot>=0 && Slot<SkillSlots ? Slot : SlotOther;
    Into.MatchP2[Index]+=AmountP2;
    if (bFinalField) { Into.FinalP2[Index]+=AmountP2; }
    return true;
}

void LDDamageRecap::WriteSlotDamage(const FSlotDamage& Damage, FLDSeatDamageView& Seat)
{
    Seat.SlotFinalP2=TArray<int64>(Damage.FinalP2,SkillSlots);
    Seat.SlotMatchP2=TArray<int64>(Damage.MatchP2,SkillSlots);
}

bool LDDamageRecap::ValidateSlotDamage(const FLDSeatDamageView& Seat, FString& Error)
{
    if (Seat.SlotFinalP2.IsEmpty() && Seat.SlotMatchP2.IsEmpty()) { return true; }
    if (!Seat.bAvailable) { Error=TEXT("A seat without a statistic carries slot damage."); return false; }
    if (Seat.SlotFinalP2.Num()!=SkillSlots || Seat.SlotMatchP2.Num()!=SkillSlots)
    {
        Error=FString::Printf(TEXT("A seat's slot damage has %d and %d entries, not %d."),Seat.SlotFinalP2.Num(),Seat.SlotMatchP2.Num(),SkillSlots);
        return false;
    }
    for (int32 Slot=0; Slot<SkillSlots; ++Slot)
    {
        if (Seat.SlotFinalP2[Slot]<0 || Seat.SlotFinalP2[Slot]>Seat.SlotMatchP2[Slot])
        {
            Error=FString::Printf(TEXT("A seat's slot %d damage is negative or its final field exceeds its match."),Slot);
            return false;
        }
    }
    return true;
}

bool LDDamageRecap::ValidateLines(const TArray<FLDDamageLine>& Lines, FString& Error)
{
    if (Lines.Num()>MaxLines)
    {
        Error=FString::Printf(TEXT("A damage list has %d lines, above the bound of %d."),Lines.Num(),MaxLines);
        return false;
    }
    for (int32 Index=0; Index<Lines.Num(); ++Index)
    {
        const FLDDamageLine& Line=Lines[Index];
        if (Line.DamageP2<=0)
        {
            Error=TEXT("A damage line has no positive amount.");
            return false;
        }
        // The ledger is either unknown (-1) or a real share: health lost never exceeds the committed damage.
        if (Line.HealthLostP2<-1 || Line.ShieldBrokenP2<-1 || Line.HealthLostP2>Line.DamageP2)
        {
            Error=TEXT("A damage line has a malformed health and shield ledger.");
            return false;
        }
        if (Line.Consumed>LDDamageRecapDetail::LastElement || Line.Reaction>LDDamageRecapDetail::LastReaction
            || (Line.Consumed!=0 && Line.Reaction==0) || (Line.Setter.IsValid() && Line.Consumed==0))
        {
            Error=TEXT("A damage line has a malformed rule chain.");
            return false;
        }
        for (int32 Earlier=0; Earlier<Index; ++Earlier)
        {
            if (Lines[Earlier].SameKey(Lines[Index]))
            {
                Error=TEXT("A damage list repeats one attacker, source and rule chain.");
                return false;
            }
        }
    }
    Error.Reset();
    return true;
}

bool LDDamageRecap::ValidateReactionAssist(const FLDReactionAssistView& View, FString& Error)
{
    if (View.Match==0 || View.Life==0 || View.AtMs<0 || View.Consumed==0 || View.Consumed>LDDamageRecapDetail::LastElement
        || View.Reaction==0 || View.Reaction>LDDamageRecapDetail::LastReaction)
    {
        Error=TEXT("A reaction assist prompt has no match, life, element or reaction.");
        return false;
    }
    Error.Reset();
    return true;
}

LDDamageRecap::EAssistKeep LDDamageRecap::KeepReactionAssist(TArray<FLDReactionAssistView>& Kept, uint64& Serial,
    const FLDReactionAssistView& View, uint32 OwnMatch, uint32 OwnLife, int32 Cap, FString& Error)
{
    if (Cap<=0) { Error=TEXT("The assist prompt cap must be positive."); return EAssistKeep::Invalid; }
    if (!ValidateReactionAssist(View,Error)) { return EAssistKeep::Invalid; }
    auto Older=[](uint32 MatchA, uint32 LifeA, uint32 MatchB, uint32 LifeB)
    { return MatchA<MatchB || (MatchA==MatchB && LifeA<LifeB); };
    if (OwnMatch!=0 && (View.Match<OwnMatch || (View.Match==OwnMatch && OwnLife!=0 && View.Life<OwnLife)))
    {
        Error=TEXT("The assist prompt belongs to an earlier match or life of this player.");
        return EAssistKeep::Stale;
    }
    for (const FLDReactionAssistView& Each:Kept)
    {
        if (Older(View.Match,View.Life,Each.Match,Each.Life))
        {
            Error=TEXT("A newer match or life already has kept assist prompts.");
            return EAssistKeep::Stale;
        }
    }
    Kept.RemoveAll([&View,&Older](const FLDReactionAssistView& Each) { return Older(Each.Match,Each.Life,View.Match,View.Life); });
    FLDReactionAssistView& Added=Kept.Add_GetRef(View);
    Added.Serial=++Serial;
    if (Kept.Num()>Cap) { Kept.RemoveAt(0,Kept.Num()-Cap); }
    Error.Reset();
    return EAssistKeep::Kept;
}
