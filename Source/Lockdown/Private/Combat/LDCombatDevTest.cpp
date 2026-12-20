#include "Combat/LDCombatDirector.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDGrowthProtocol.h"
#include "Framework/LDGameMode.h"
#include "Character/LDCharacter.h"
#include "Engine/World.h"

namespace
{
bool CombatDevPermitValid(const ALDGameMode* Mode, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    if (!Mode || Permit.GetPhase() != ELDCommitPhase::Transactions
        || Mode->ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None
        || Permit.GetBoundary().Match != Mode->GetMatchContext())
    {
        Detail = TEXT("A DEV test command needs the current Transactions permit.");
        return false;
    }
    return true;
}
}

bool ALDCombatDirector::DevRefillPool(FLDBodyCombatState::FResources& Pool, int64 MomentumMaxP2)
{
    // HP to its maximum and a full momentum bar.
    const bool bChanged = Pool.HpP2 != Pool.MaxHpP2 || Pool.MomentumP2 != MomentumMaxP2;
    Pool.HpP2 = Pool.MaxHpP2;
    Pool.MomentumP2 = MomentumMaxP2;
    if (bChanged)
    {
        ++Pool.Revision;
    }
    return bChanged;
}

bool ALDCombatDirector::DevSpawnGround(const FGuid& Contender, uint8 Kind, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    Detail.Reset();
    if (!CombatDevPermitValid(Core(), Permit, Detail)) { return false; }
    ALDCharacter* Actor = nullptr;
    FLDBodyCombatState* Body = FindEntityBody(Contender, &Actor);
    const ILDLifeAuthority* Mode = Authority();
    if (!Body || Body->bPendingDeath || !Actor || !Mode || Kind < 1 || Kind >= LDGroundStateKindCount)
    {
        Detail = TEXT("A DEV ground state needs a living body and a ground-state kind 1..6.");
        return false;
    }
    // Ownerless: no entity owns it, so it acts on every body and nobody gains from it.
    FLDElementApplier Nobody;
    Nobody.Level = 1;
    if (!SpawnGround(static_cast<ELDGroundStateKind>(Kind), Nobody, FootOf(*Actor), Mode->GetAuthorityNowMs(), Detail)) { return false; }
    Detail = FString::Printf(TEXT("%s at %s"), LDCombatElements::GroundName(static_cast<ELDGroundStateKind>(Kind)), *FootOf(*Actor).ToString());
    return true;
}

bool ALDCombatDirector::DevKill(const FGuid& Contender, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    Detail.Reset();
    if (!CombatDevPermitValid(Core(), Permit, Detail)) { return false; }
    ALDCharacter* Actor = nullptr;
    const FLDCombatEntityRecord* Record = FindRecord(Contender);
    FLDBodyCombatState* Body = Record && Record->Kind == ELDVictimKind::Contender ? FindEntityBody(Contender, &Actor) : nullptr;
    if (!Body || Body->bPendingDeath || !Actor)
    {
        Detail = TEXT("The contender has no living combat body to kill.");
        return false;
    }
    DevKills.Add(Contender);
    Detail = TEXT("dies at the next boundary");
    return true;
}

bool ALDCombatDirector::DevSetHealthPercent(const FGuid& Contender, int64 Percent, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    Detail.Reset();
    if (!CombatDevPermitValid(Core(), Permit, Detail)) { return false; }
    const FLDCombatEntityRecord* Record = FindRecord(Contender);
    FLDBodyCombatState* Body = Record && Record->Kind == ELDVictimKind::Contender ? FindEntityBody(Contender) : nullptr;
    if (!Body || Body->bPendingDeath || Percent < 1 || Percent > 100)
    {
        Detail = TEXT("Setting HP needs a living body and a percent 1..100.");
        return false;
    }
    const int64 Before = Body->Resources.HpP2;
    const int64 Target = FMath::Max<int64>(1, Body->Resources.MaxHpP2 * Percent / 100);
    if (Body->Resources.HpP2 != Target)
    {
        Body->Resources.HpP2 = Target;
        Body->HpRegenMicroP2 = 0;
        ++Body->Resources.Revision;
        MarkViewChanged(Contender);
    }
    Detail = FString::Printf(TEXT("hp %lld->%lld P2"), Before, Target);
    return true;
}

bool ALDCombatDirector::DevApplyElement(const FGuid& Contender, uint8 Element, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    Detail.Reset();
    if (!CombatDevPermitValid(Core(), Permit, Detail)) { return false; }
    const FLDCombatEntityRecord* Record = FindRecord(Contender);
    FLDBodyCombatState* Body = Record && Record->Kind == ELDVictimKind::Contender ? FindEntityBody(Contender) : nullptr;
    const ILDLifeAuthority* Mode = Authority();
    if (!Body || Body->bPendingDeath || !Mode || Element < 1 || Element >= LDCombatElementCount)
    {
        Detail = TEXT("An element needs a living body and an element 1..5.");
        return false;
    }
    const ELDCombatElement Kind = static_cast<ELDCombatElement>(Element);
    const int64 NowMs = Mode->GetAuthorityNowMs();
    const ELDCombatElement Held = ElementOfBody(*Body, NowMs);
    if (Held != ELDCombatElement::None && Held != Kind)
    {
        Detail = FString::Printf(TEXT("The body holds %s; a different element would react, which a DEV command never starts."),
            LDCombatElements::ElementName(Held));
        return false;
    }
    FLDElementApplier Nobody;
    Nobody.Level = 1;
    FString Error;
    if (!ApplyElement(*Body, Kind, Nobody, 1, FGuid::NewGuid(), NowMs, Error))
    {
        Detail = Error;
        return false;
    }
    MarkViewChanged(Contender);
    Detail = FString::Printf(TEXT("%s applied"), LDCombatElements::ElementName(Kind));
    return true;
}

bool ALDCombatDirector::DevClearGround(const FLDGameplayWritePermit& Permit, FString& Detail)
{
    Detail.Reset();
    if (!CombatDevPermitValid(Core(), Permit, Detail)) { return false; }
    const int32 Count = GroundStates.Num();
    GroundStates.Reset();
    Detail = FString::Printf(TEXT("%d ground states cleared"), Count);
    return true;
}

bool ALDCombatDirector::DevRefillResources(const FGuid& Contender, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    Detail.Reset();
    if (!CombatDevPermitValid(Core(), Permit, Detail))
    {
        return false;
    }
    const FLDCombatEntityRecord* Record = FindRecord(Contender);
    FLDBodyCombatState* Body = Record && Record->Kind == ELDVictimKind::Contender ? FindEntityBody(Contender) : nullptr;
    if (!Body || Body->bPendingDeath)
    {
        Detail = TEXT("The contender has no living combat body to refill.");
        return false;
    }
    const int64 HpBefore = Body->Resources.HpP2, MomentumBefore = Body->Resources.MomentumP2;
    if (!Catalog())
    {
        Detail = TEXT("The refill needs the approved Demo content.");
        return false;
    }
    if (DevRefillPool(Body->Resources, Catalog()->Get().Parameters.Momentum.MaxP2))
    {
        Body->MomentumMicroP2 = 0;
        MarkViewChanged(Contender);
    }
    Detail = FString::Printf(TEXT("hp %lld->%lld P2, momentum %lld->%lld P2"), HpBefore, Body->Resources.HpP2, MomentumBefore,
        Body->Resources.MomentumP2);
    return true;
}

bool ALDCombatDirector::DevSetMomentumPool(FLDBodyCombatState::FResources& Pool, int64& MicroP2, int64 Points, int64 MaxP2,
    bool& OutChanged)
{
    OutChanged = false;
    if (Points < 0 || Points > MaxP2 / 100)
    {
        return false;
    }
    if (Pool.MomentumP2 != Points * 100)
    {
        Pool.MomentumP2 = Points * 100;
        ++Pool.Revision;
        MicroP2 = 0;
        OutChanged = true;
    }
    return true;
}

bool ALDCombatDirector::DevSetMomentum(const FGuid& Contender, int64 Points, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    Detail.Reset();
    if (!CombatDevPermitValid(Core(), Permit, Detail))
    {
        return false;
    }
    const FLDCombatEntityRecord* Record = FindRecord(Contender);
    FLDBodyCombatState* Body = Record && Record->Kind == ELDVictimKind::Contender ? FindEntityBody(Contender) : nullptr;
    if (!Body || Body->bPendingDeath || !Catalog())
    {
        Detail = TEXT("The contender has no living combat body to set momentum on.");
        return false;
    }
    const int64 MaxP2 = Catalog()->Get().Parameters.Momentum.MaxP2;
    const int64 Before = Body->Resources.MomentumP2;
    bool bChanged = false;
    if (!DevSetMomentumPool(Body->Resources, Body->MomentumMicroP2, Points, MaxP2, bChanged))
    {
        Detail = FString::Printf(TEXT("momentum %lld is outside 0..%lld"), Points, MaxP2 / 100);
        return false;
    }
    if (bChanged)
    {
        MarkViewChanged(Contender);
    }
    Detail = FString::Printf(TEXT("momentum %lld->%lld P2"), Before, Body->Resources.MomentumP2);
    return true;
}

bool ALDCombatDirector::DevResetCooldowns(const FGuid& Contender, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    Detail.Reset();
    if (!CombatDevPermitValid(Core(), Permit, Detail))
    {
        return false;
    }
    FLDCombatEntityRecord* Record = FindRecord(Contender);
    if (!Record || Record->Kind != ELDVictimKind::Contender)
    {
        Detail = TEXT("The contender has no combat record.");
        return false;
    }
    const int32 Reset = ResetSkillTracks(Record->Tracks, Permit.GetBoundary().AtMs);
    if (Reset > 0)
    {
        MarkViewChanged(Contender);
    }
    Detail = FString::Printf(TEXT("%d of %d cooldown tracks were cooling down"), Reset, Record->Tracks.Num());
    return true;
}

bool ALDCombatDirector::DevApplyAttribute(TArray<FLDDemoStatBonus>& Bonuses, bool bClearAll, ELDDemoBonusStat Stat, int64 Amount)
{
    if (bClearAll)
    {
        const bool bChanged = !Bonuses.IsEmpty();
        Bonuses.Reset();
        return bChanged;
    }
    const bool bRange = Stat == ELDDemoBonusStat::AttackRangeCmFlat;
    const int32 Index = Bonuses.IndexOfByPredicate([Stat](const FLDDemoStatBonus& Bonus) { return Bonus.Stat == Stat; });
    if (Amount == 0)
    {
        if (Index == INDEX_NONE)
        {
            return false;
        }
        Bonuses.RemoveAt(Index);
        return true;
    }
    FLDDemoStatBonus Term;
    Term.Stat = Stat;
    // Range is authored as a Cm rational; every other stat as an integer in its storage unit.
    if (bRange)
    {
        Term.Cm.Numerator = Amount;
        Term.Cm.Denominator = 1;
    }
    else
    {
        Term.Amount = Amount;
    }
    if (Index != INDEX_NONE)
    {
        FLDDemoStatBonus& Existing = Bonuses[Index];
        const bool bChanged = Existing.Amount != Term.Amount || Existing.Cm.Numerator != Term.Cm.Numerator
            || Existing.Cm.Denominator != Term.Cm.Denominator;
        Existing = Term;
        return bChanged;
    }
    const int32 At = Bonuses.IndexOfByPredicate([Stat](const FLDDemoStatBonus& Bonus) { return uint8(Bonus.Stat) > uint8(Stat); });
    Bonuses.Insert(Term, At == INDEX_NONE ? Bonuses.Num() : At);
    return true;
}

ELDGrowthReason ALDCombatDirector::DevSetAttribute(const FGuid& Contender, bool bClearAll, ELDDemoBonusStat Stat, int64 Amount,
    const FLDGameplayWritePermit& Permit, FString& Detail)
{
    Detail.Reset();
    ALDGameMode* Mode = Core();
    const FLDDemoContentSnapshot* Content = Catalog();
    if (!CombatDevPermitValid(Mode, Permit, Detail) || !Content)
    {
        if (Detail.IsEmpty())
        {
            Detail = TEXT("A DEV attribute change needs the approved Demo content.");
        }
        return ELDGrowthReason::AuthorityFault;
    }
    FLDCombatEntityRecord* Record = FindRecord(Contender);
    if (!Record || Record->Kind != ELDVictimKind::Contender)
    {
        Detail = TEXT("The contender has no combat record yet (its first life has not spawned).");
        return ELDGrowthReason::DataInvalid;
    }
    FLDBuildProjectionInput Input = Record->Build;
    const auto Describe = [](const TArray<FLDDemoStatBonus>& Bonuses)
    {
        FString Text;
        for (const FLDDemoStatBonus& Bonus : Bonuses)
        {
            const FString Name = StaticEnum<ELDDemoBonusStat>()->GetNameStringByValue(int64(Bonus.Stat));
            Text += FString::Printf(TEXT("%s%s=%lld"), Text.IsEmpty() ? TEXT("") : TEXT(", "), *Name,
                Bonus.Stat == ELDDemoBonusStat::AttackRangeCmFlat ? Bonus.Cm.Numerator : Bonus.Amount);
        }
        return Text.IsEmpty() ? FString(TEXT("empty")) : Text;
    };
    if (!DevApplyAttribute(Input.DevBonuses, bClearAll, Stat, Amount))
    {
        Detail = TEXT("dev layer unchanged: ") + Describe(Input.DevBonuses);
        return ELDGrowthReason::None;
    }
    FLDCombatPrepareResult Prepared = PrepareProjected(*Mode, *Content, *Record, Contender, Input, Record->Installed);
    if (!Prepared.IsSuccess())
    {
        Detail = Prepared.Message;
        return ELDGrowthReason::NumericDomain;
    }
    const uint64 SourceBefore = Record->SourceRevision;
    ApplyBuildChange(MoveTemp(Prepared.Value.GetValue()), Permit);
    if (Record->SourceRevision == SourceBefore)
    {
        Detail = TEXT("The DEV attribute install drifted inside its permit scope.");
        return ELDGrowthReason::AuthorityFault;
    }
    const FLDProjectedAttributes& Final = Record->Projection.Final;
    Detail = FString::Printf(TEXT("dev layer: %s; max hp %lld, ad %lld, ap %lld, resist %lld P2"),
        *Describe(Record->Build.DevBonuses), Final.MaxHPP2, Final.ADP2, Final.APP2, Final.ResistP2);
    return ELDGrowthReason::None;
}

FLDCombatPrepareResult ALDCombatDirector::DevPrepareReset(const FGuid& Contender, const FLDBuildProjectionInput& Build,
    uint64 ResultBuildRevision) const
{
    const ALDGameMode* Mode = Core();
    const FLDDemoContentSnapshot* Content = Catalog();
    const FLDCombatEntityRecord* Record = FindRecord(Contender);
    FLDCombatPrepareResult Refused;
    if (!Mode || !Content || !Record || Record->Kind != ELDVictimKind::Contender)
    {
        Refused.Error = ELDCombatPrepareError::UnknownContender;
        Refused.Message = TEXT("UnknownContender: no persistent Combat record yet (the first life has not spawned).");
        return Refused;
    }
    if (ResultBuildRevision <= Record->Installed.BuildRevision)
    {
        Refused.Error = ELDCombatPrepareError::InvalidInput;
        Refused.Message = TEXT("InvalidInput: the reset must advance the build revision.");
        return Refused;
    }
    FLDBuildProjectionInput Input = Build;
    Input.DevBonuses.Reset();
    Input.ResultBuildRevision = ResultBuildRevision;
    return PrepareProjected(*Mode, *Content, *Record, Contender, Input, Record->Installed);
}

int32 ALDCombatDirector::DevDropTracks(TArray<FLDCombatTrack>& Tracks, int64 NowMs)
{
    const int32 Dropped = Tracks.RemoveAll([](const FLDCombatTrack& Track) { return Track.Kind != ELDCombatSourceKind::Innate; });
    for (FLDCombatTrack& Track : Tracks)
    {
        Track.ReadyAtMs = FMath::Min(Track.ReadyAtMs, NowMs);
    }
    return Dropped;
}

int32 ALDCombatDirector::DevFinishReset(const FGuid& Contender, int64 NowMs)
{
    FLDCombatEntityRecord* Record = FindRecord(Contender);
    if (!Record)
    {
        return 0;
    }
    const int32 Dropped = DevDropTracks(Record->Tracks, NowMs);
    // Back at the match start no combat action holds the build safe window.
    Record->LastBuildUnsafeAtMs = 0;
    if (FLDBodyCombatState* Body = FindEntityBody(Contender); Body && !Body->bPendingDeath && Catalog())
    {
        // As at the match start: full HP, momentum at MOMENTUM.Start, and no combo.
        DevRefillPool(Body->Resources, Catalog()->Get().Parameters.Momentum.StartP2);
        Body->MomentumMicroP2 = 0;
        Body->MomentumEngagedAtMs.Reset();
        Body->FightStartedAtMs = 0;
        Body->ComboStep = 0;
    }
    MarkViewChanged(Contender);
    return Dropped;
}

bool ALDCombatDirector::DevKnockback(ALDCharacter& Victim, ALDCharacter& Holder, const FVector& Direction, double Cm, int64 Ms,
    int64 TransferBp, FString& Error)
{
    FLDBodyCombatState* Body=Bodies.Find(TWeakObjectPtr<ALDCharacter>(&Victim));
    const FLDBodyCombatState* Pusher=Bodies.Find(TWeakObjectPtr<ALDCharacter>(&Holder));
    const ALDGameMode* Mode=Core();
    const FVector Way=Direction.GetSafeNormal2D();
    if (!Body || !Pusher || !Mode || Body->bPendingDeath || Way.IsNearlyZero() || Cm<=0. || Ms<=0)
    { Error=TEXT("DevKnockback needs two living bodies, a way, a distance and a time."); return false; }
    FLDCombatHit Hit;
    Hit.HitId=FGuid::NewGuid();
    Hit.EffectId=FGuid::NewGuid();
    Hit.Target={Body->Victim,Body->Identity};
    Hit.SourceBody={Pusher->Victim,Pusher->Identity};
    Hit.SourceEntity=Pusher->Victim.EntityId;
    Hit.CreditOwner=Pusher->Victim.EntityId;
    Hit.HitClass=ELDCombatHitClass::Ability;
    Hit.Source={ELDCombatSourceKind::Learned,FName(TEXT("craft_q_directional"))};
    Hit.KnockbackSource=Hit.Source;
    Hit.KnockbackCm=Cm;
    Hit.KnockbackMs=Ms;
    Hit.KnockbackTransferBp=TransferBp;
    Hit.bKnockbackFromAnchor=true;
    Hit.KnockbackAnchorCm=FootOf(Victim)-Way*100.;
    // A field contender's push interrupts its spray, which only a gameplay permit may commit: outside one (a probe's tick) the
    // push is queued as a hit and lands in the next authority step's Effects phase, inside its permit.
    if (Body->Victim.Kind==ELDVictimKind::Contender && !Mode->ActiveWritePermit)
    {
        PendingHits.Add(Hit);
        return true;
    }
    bool bApplied=false;
    return ApplyKnockback(Victim,*Body,Hit,Mode->GetAuthorityNowMs(),bApplied,Error);
}

bool ALDCombatDirector::DevStrikeCreations(ALDCharacter& By, const FVector& At, double RadiusCm, int64 DamageP2, FString& Error,
    uint8 Element)
{
    const FLDBodyCombatState* Striker=Bodies.Find(TWeakObjectPtr<ALDCharacter>(&By));
    const ALDGameMode* Mode=Core();
    if (!Striker || !Mode) { Error=TEXT("DevStrikeCreations needs a living body."); return false; }
    FLDCombatHit Hit;
    Hit.HitId=FGuid::NewGuid();
    Hit.EffectId=FGuid::NewGuid();
    Hit.SourceBody={Striker->Victim,Striker->Identity};
    Hit.SourceEntity=Striker->Victim.EntityId;
    Hit.CreditOwner=Striker->Victim.EntityId;
    Hit.HitClass=ELDCombatHitClass::Ability;
    Hit.Source={ELDCombatSourceKind::Learned,FName(TEXT("craft_q_ground"))};
    Hit.BaseP2=DamageP2;
    // The strike's element, as a skill of that element would carry it (fire as one burn layer).
    if (Element==uint8(ELDCombatElement::Fire)) { Hit.BurnStacks=1; }
    else if (Element>uint8(ELDCombatElement::Fire) && Element<LDCombatElementCount)
    { Hit.NativeElements|=LDCombatElements::Bit(static_cast<ELDCombatElement>(Element)); }
    return HitBagsInCircle(At,RadiusCm,Hit,Mode->GetAuthorityNowMs(),Error);
}

bool ALDCombatDirector::DevLaunchFlightAtBoard(ALDCharacter& Shooter, ALDCharacter& BoardOwner, FString& Error, double AngleDeg,
    FVector* OutWay)
{
    const FLDBodyCombatState* From=Bodies.Find(TWeakObjectPtr<ALDCharacter>(&Shooter));
    const FLDBodyCombatState* Keeper=Bodies.Find(TWeakObjectPtr<ALDCharacter>(&BoardOwner));
    const ALDGameMode* Mode=Core();
    const FLDCombatBag* Board=Keeper ? Bags.FindByPredicate([Keeper](const FLDCombatBag& Bag)
        { return Bag.bEscort && Bag.HpP2>0 && Bag.Payload.SourceEntity==Keeper->Victim.EntityId; }) : nullptr;
    if (!From || !Board || !Mode) { Error=TEXT("DevLaunchFlightAtBoard needs a shooter and a standing board."); return false; }
    // From 5 m out on the board's far side from its keeper, straight at it: the board is what it meets first. The first of
    // a fan of ways round that side with a clear line to the board.
    const FVector Behind=FVector(Board->CentreCm-FootOf(BoardOwner)).GetSafeNormal2D();
    if (Behind.IsNearlyZero()) { Error=TEXT("The board stands on its keeper."); return false; }
    UWorld* World=GetWorld();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(LDDevBoardFlight),false);
    FVector Origin=FVector::ZeroVector;
    bool bClear=false;
    // Head-on first by default; an angled shot tries its angle on either side, then a little more and less.
    const TArray<double> Turns=FMath::IsNearlyZero(AngleDeg) ? TArray<double>{0.,30.,-30.,60.,-60.}
        : TArray<double>{AngleDeg,-AngleDeg,AngleDeg+15.,-AngleDeg-15.,AngleDeg-15.,-AngleDeg+15.};
    for (const double Turn : Turns)
    {
        Origin=Board->CentreCm+Behind.RotateAngleAxis(Turn,FVector::UpVector)*500.;
        FHitResult Hit;
        if (World && !World->LineTraceSingleByChannel(Hit,Origin+FVector(0,0,90),Board->CentreCm+FVector(0,0,90),ECC_WorldStatic,Query))
        { bClear=true; break; }
    }
    if (!bClear) { Error=TEXT("No clear line to the board."); return false; }
    const FVector Way=FVector(Board->CentreCm-Origin).GetSafeNormal2D();
    if (OutWay) { *OutWay=Way; }
    FLDCombatProjectile Flight;
    Flight.EffectId=FGuid::NewGuid();
    Flight.FlightId=FGuid::NewGuid();
    Flight.SourceBody={From->Victim,From->Identity};
    Flight.SourceEntity=From->Victim.EntityId;
    Flight.CreditOwner=From->Victim.EntityId;
    Flight.Source={ELDCombatSourceKind::Learned,FName(TEXT("craft_e_directional"))};
    Flight.Payload.HitId=FGuid::NewGuid();
    Flight.Payload.EffectId=Flight.EffectId;
    Flight.Payload.SourceBody=Flight.SourceBody;
    Flight.Payload.SourceEntity=Flight.SourceEntity;
    Flight.Payload.CreditOwner=Flight.CreditOwner;
    Flight.Payload.Source=Flight.Source;
    Flight.Payload.HitClass=ELDCombatHitClass::Ability;
    Flight.Payload.BaseP2=100;
    Flight.OriginCm=Origin;
    Flight.Direction=Way;
    Flight.SpeedCmPerSec=1400;
    Flight.RangeCm=FVector::Dist2D(Origin,Board->CentreCm)+600.;
    Flight.RadiusCm=40;
    Flight.AdvancedThroughMs=Mode->GetAuthorityNowMs();
    Flight.bSkillProjectile=true;
    Projectiles.Add(MoveTemp(Flight));
    return true;
}

bool ALDCombatDirector::DevHandWallTo(ALDCharacter& From, ALDCharacter& To, FString& Error)
{
    const FLDBodyCombatState* Giver=Bodies.Find(TWeakObjectPtr<ALDCharacter>(&From));
    const FLDBodyCombatState* Taker=Bodies.Find(TWeakObjectPtr<ALDCharacter>(&To));
    if (!Giver || !Taker) { Error=TEXT("DevHandWallTo needs two bodies."); return false; }
    for (int32 Index=Bags.Num()-1; Index>=0; --Index)
    {
        FLDCombatBag& Bag=Bags[Index];
        if (Bag.HalfLengthCm<=0 || Bag.HpP2<=0 || Bag.Payload.SourceEntity!=Giver->Victim.EntityId) { continue; }
        Bag.Payload.SourceBody={Taker->Victim,Taker->Identity};
        Bag.Payload.SourceEntity=Taker->Victim.EntityId;
        Bag.Payload.CreditOwner=Taker->Victim.EntityId;
        return true;
    }
    Error=TEXT("No standing wall of From's.");
    return false;
}

int32 ALDCombatDirector::DevHandCreationsTo(ALDCharacter& From, ALDCharacter& To)
{
    const FLDBodyCombatState* Giver=Bodies.Find(TWeakObjectPtr<ALDCharacter>(&From));
    const FLDBodyCombatState* Taker=Bodies.Find(TWeakObjectPtr<ALDCharacter>(&To));
    if (!Giver || !Taker) { return 0; }
    const FGuid Old=Giver->Victim.EntityId, New=Taker->Victim.EntityId;
    const FLDCombatBodyRef NewBody{Taker->Victim,Taker->Identity};
    int32 Handed=0;
    const auto HandHit=[&](FLDCombatHit& Hit)
    {
        if (Hit.SourceEntity!=Old) { return; }
        Hit.SourceBody=NewBody;
        Hit.SourceEntity=New;
        Hit.CreditOwner=New;
        ++Handed;
    };
    for (FLDCombatBag& Bag : Bags) { HandHit(Bag.Payload); }
    for (FLDCombatGroundEffect& Ground : GroundEffects) { HandHit(Ground.Payload); }
    for (FLDCombatTape& Tape : Tapes)
    {
        if (Tape.SourceEntity!=Old) { continue; }
        Tape.SourceBody=NewBody;
        Tape.SourceEntity=New;
        Tape.CreditOwner=New;
        ++Handed;
    }
    for (FLDCombatZone& Zone : Zones)
    {
        if (Zone.SourceEntity!=Old) { continue; }
        Zone.SourceBody=NewBody;
        Zone.SourceEntity=New;
        Zone.CreditOwner=New;
        ++Handed;
    }
    return Handed;
}

int32 ALDCombatDirector::DevClearCreations()
{
    const int32 Removed=Bags.Num()+GroundEffects.Num()+Tapes.Num()+Zones.Num()+Projectiles.Num()+GroundStates.Num()
        +ShardBursts.Num();
    RemoveBags([](const FLDCombatBag&) { return true; });
    GroundEffects.Reset();
    Tapes.Reset();
    LinkFeet.Reset();
    Zones.Reset();
    Projectiles.Reset();
    GroundStates.Reset();
    ShardBursts.Reset();
    CreationCues.Reset();
    return Removed;
}

bool ALDCombatDirector::DevOwnBoard(const ALDCharacter& Holder, FVector& OutCentre, FVector& OutAlong) const
{
    const FLDBodyCombatState* Keeper=Bodies.Find(TWeakObjectPtr<ALDCharacter>(const_cast<ALDCharacter*>(&Holder)));
    if (!Keeper) { return false; }
    for (int32 Index=Bags.Num()-1; Index>=0; --Index)
    {
        const FLDCombatBag& Bag=Bags[Index];
        if (!Bag.bEscort || Bag.HpP2<=0 || Bag.Payload.SourceEntity!=Keeper->Victim.EntityId) { continue; }
        OutCentre=Bag.CentreCm;
        OutAlong=Bag.Along;
        return true;
    }
    return false;
}

bool ALDCombatDirector::DevOwnTrap(const ALDCharacter& Holder, FVector& OutCentre, FVector& OutLaunch, bool& bOutTriggered) const
{
    const FLDBodyCombatState* Maker=Bodies.Find(TWeakObjectPtr<ALDCharacter>(const_cast<ALDCharacter*>(&Holder)));
    if (!Maker) { return false; }
    for (int32 Index=GroundEffects.Num()-1; Index>=0; --Index)
    {
        const FLDCombatGroundEffect& Ground=GroundEffects[Index];
        if (!Ground.bTrap || Ground.Payload.SourceEntity!=Maker->Victim.EntityId) { continue; }
        OutCentre=Ground.CentreCm;
        OutLaunch=Ground.LaunchDir;
        bOutTriggered=Ground.bTriggered;
        return true;
    }
    return false;
}

bool ALDCombatDirector::DevOwnWall(const ALDCharacter& Holder, FVector& OutCentre, FVector& OutAlong, double& OutHalfLengthCm,
    bool& bOutRisen) const
{
    const FLDBodyCombatState* Maker=Bodies.Find(TWeakObjectPtr<ALDCharacter>(const_cast<ALDCharacter*>(&Holder)));
    if (!Maker) { return false; }
    for (int32 Index=Bags.Num()-1; Index>=0; --Index)
    {
        const FLDCombatBag& Bag=Bags[Index];
        if (Bag.HalfLengthCm<=0 || Bag.bStake || Bag.bEscort || Bag.HpP2<=0 || Bag.Payload.SourceEntity!=Maker->Victim.EntityId) { continue; }
        OutCentre=Bag.CentreCm;
        OutAlong=Bag.Along;
        OutHalfLengthCm=Bag.HalfLengthCm;
        bOutRisen=Bag.bRisen;
        return true;
    }
    return false;
}

bool ALDCombatDirector::DevOwnTape(const ALDCharacter& Holder, FVector& OutA, FVector& OutB) const
{
    const FLDBodyCombatState* Maker=Bodies.Find(TWeakObjectPtr<ALDCharacter>(const_cast<ALDCharacter*>(&Holder)));
    if (!Maker) { return false; }
    for (int32 Index=Tapes.Num()-1; Index>=0; --Index)
    {
        if (Tapes[Index].SourceEntity!=Maker->Victim.EntityId) { continue; }
        OutA=Tapes[Index].A;
        OutB=Tapes[Index].B;
        return true;
    }
    return false;
}

bool ALDCombatDirector::DevTopUp(ALDCharacter& Body)
{
    FLDBodyCombatState* State=Bodies.Find(TWeakObjectPtr<ALDCharacter>(&Body));
    if (!State || State->bPendingDeath) { return false; }
    if (State->Resources.HpP2<State->Resources.MaxHpP2)
    {
        State->Resources.HpP2=State->Resources.MaxHpP2;
        ++State->Resources.Revision;
        MarkViewChanged(State->Victim.EntityId);
    }
    return true;
}
#endif
