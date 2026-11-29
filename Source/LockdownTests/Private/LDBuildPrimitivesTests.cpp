#include "LDVisionTestParameters.h"
#include "Combat/LDAutoEmpower.h"
#include "Development/LDBreakoutPresets.h"
#include "Combat/LDMomentum.h"
#include "Algo/AllOf.h"
#include "Algo/Count.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatKeywords.h"
#include "Combat/LDCombatElements.h"
#include "Combat/LDCombatControlRules.h"
#include "Combat/LDCombatMechanics.h"
#include "Combat/LDTacticalRules.h"
#include "Combat/LDDashContactRules.h"
#include "Combat/LDCombatSourceRules.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Character/LDFlightTrailComponent.h"
#include "Character/LDNativeMotionTypes.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDPlayerController.h"
#include "Region/LDMapDefinition.h"
#include "Region/LDMapGeometry.h"
#include "Region/LDMapRegistry.h"
#include "Vision/LDVisionDirector.h"
#include "Vision/LDWorldViewRelay.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/RootMotionSource.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Framework/LDGameState.h"
#include "Framework/LDMatchProviders.h"
#include "Misc/AutomationTest.h"
#include "LDTestApprovedFixture.h"
#include "UI/LDHUDModel.h"
#include "Misc/ScopeExit.h"
#include "Core/LDLog.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#if WITH_DEV_AUTOMATION_TESTS

// #147 build v7 combat primitives (docs/systems/COMBAT_AND_GROWTH.md, "构筑 v7 战斗原语") and the #198 build safe window.
// The installed base components that feed the trigger handlers are covered by LDComponentCombatTests.

struct FLDBuildPrimitivesAccess
{
    static TMap<TWeakObjectPtr<ALDCharacter>, FLDBodyCombatState>& Bodies(ALDCombatDirector& Driver) { return Driver.Bodies; }
    static TMap<FGuid, FLDCombatEntityRecord>& Records(ALDCombatDirector& Driver) { return Driver.Records; }
    static TArray<FLDCombatHit>& PendingHits(ALDCombatDirector& Driver) { return Driver.PendingHits; }
    // Issue #287 P1: perfect dodges and branch riders.
    static int64 Vulnerable(const ALDCombatDirector& Driver, const FLDBodyCombatState& Target, const FLDCombatHit& Hit, int64 NowMs)
    { return Driver.BranchVulnerableBp(Target, Hit, NowMs); }
    static bool AdvanceBranches(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceBranches(NowMs, Error); }
    static auto& MonsterStrikes(ALDCombatDirector& Driver){return Driver.MonsterStrikes;}
    static bool MonsterRelease(ALDCombatDirector& D,ALDCharacter& A,FLDBodyCombatState& B,const FLDCombatAction& Action,ELDCombatReject& Reject,FString& Error)
    {return D.ReleaseMonsterSkill(A,B,Action,Reject,Error);}
    static bool MonsterStep(ALDCombatDirector& D,int64 Now,FString& Error){return D.AdvanceMonsterStrikes(Now,Error);}
    static TArray<FLDCombatZone>& Zones(ALDCombatDirector& Driver) { return Driver.Zones; }
    static bool ApplyHit(ALDCombatDirector& Driver, const FLDCombatHit& Hit, FString& Error) { return Driver.ApplyHit(Hit, Error); }
    static bool AdvanceBurns(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceBurns(NowMs, Error); }
    static bool LandBasic(ALDCombatDirector& Driver, ALDCharacter& Actor, FLDBodyCombatState& Body, const FLDCombatAction& Action,
        FString& Error)
    { return Driver.LandBasic(Actor, Body, Action, Error); }
    static bool ApplyCleanses(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDDemoAbilityValues& Values, int64 NowMs)
    { return Driver.ApplyCleanses(Body, Values, NowMs); }
    static void ExpireStatuses(ALDCombatDirector& Driver, int64 NowMs) { Driver.ExpireStatuses(NowMs); }
    static void CancelEntityEffects(ALDCombatDirector& Driver, const FGuid& Entity) { Driver.CancelEntityEffects(Entity); }
    static void CancelChannel(ALDCombatDirector& Driver, FLDBodyCombatState& Body) { Driver.CancelChannel(Body); }
    static void KeywordStatuses(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, int64 NowMs, TArray<FLDObservedStatus>& Out)
    { Driver.AppendKeywordStatuses(Body, NowMs, Out); }
    static void MarkBuildUnsafe(ALDCombatDirector& Driver, const FGuid& Entity, int64 NowMs) { Driver.MarkBuildUnsafe(Entity, NowMs); }
    static void AbandonAction(ALDCombatDirector& Driver, FLDBodyCombatState& Body, ELDCombatReject Reason) { Driver.AbandonAction(Body, Reason); }
    static FLDProtoSettings& Proto(ALDCombatDirector& Driver) { return Driver.Proto; }
    static FLDEmpowerProtoSettings& EmpowerProto(ALDCombatDirector& Driver) { return Driver.EmpowerProto; }
    static void AdvanceAgency(ALDCombatDirector& Driver, int64 NowMs) { Driver.AdvanceAgency(NowMs); }
    static bool ActiveOf(const ALDCombatDirector& Driver, const FLDCombatEntityRecord& Record, const FLDCombatSourceRef& Source,
        const FLDDemoAbilityDefinition* Ability, FLDCombatActiveTerms& Out) { return Driver.ActiveOf(Record, Source, Ability, Out); }
    static void FinishAction(ALDCombatDirector& Driver, FLDBodyCombatState& Body, ELDCombatReject Reason, bool bReleased)
    { Driver.FinishAction(Body, Reason, bReleased); }
    static bool ReleaseMechanics(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
        const FLDDemoAbilityValues& Values, const FVector& Origin, const FVector& Point, FString& Error)
    {
        FLDCombatActiveTerms Terms;
        Terms.Values = Values;
        return Driver.ReleaseMechanics(Body, Source, Terms, Origin, Point, (Point-Origin).GetSafeNormal2D(), FGuid::NewGuid(), 0, MakeShared<FLDCombatCastLedger>(), Error);
    }
    static void Bind(ALDGameMode& Mode, ALDCombatDirector& Driver, const TSharedPtr<const FLDDemoContentSnapshot>& Catalog)
    {
        Mode.Combat = &Driver;
        Mode.DemoContent = Catalog;
    }
    static void SetNow(ALDGameMode& Mode, int64 NowMs) { Mode.AuthorityNowMs = NowMs; }
    static bool Delivery(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDDemoAbilityValues& Values,
        const FLDDemoTargetDefinition& Target, const FLDCombatAction& Action, FLDCombatHit& Hit, int64 Now, bool& Handled, FString& Error)
    {
        FLDCombatActiveTerms Terms;
        Terms.Values = Values;
        Terms.Target = Target;
        return Driver.StartSkillDelivery(Body, Terms, Action, Hit, Now, Handled, Error);
    }
    static TArray<FLDCombatGroundEffect>& Ground(ALDCombatDirector& Driver) { return Driver.GroundEffects; }
    // #198 elements.
    static TArray<FLDCombatFog>& Fogs(ALDCombatDirector& Driver) { return Driver.Fogs; }
    // Issue #287 P4 ground states and the S10 chain.
    static TArray<FLDGroundState>& GroundStates(ALDCombatDirector& Driver) { return Driver.GroundStates; }
    static bool SpawnGround(ALDCombatDirector& Driver, ELDGroundStateKind Kind, const FLDElementApplier& Owner, const FVector& Centre,
        int64 NowMs, FString& Error) { return Driver.SpawnGround(Kind, Owner, Centre, NowMs, Error); }
    static bool ConvertGround(ALDCombatDirector& Driver, const FVector& Foot, ELDCombatElement Incoming, const FLDElementApplier& Applier,
        int64 NowMs, FString& Error) { return Driver.ConvertGroundAt(Foot, Incoming, Applier, NowMs, Error); }
    static bool AdvanceGround(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceGround(NowMs, Error); }
    static void SetDaily(ALDGameMode& Mode, const TArray<ELDDailyModifier>& Daily) { Mode.DailyModifiers = Daily; }
    static int64 NextGroundDueMs(const ALDCombatDirector& Driver, int64 NowMs) { return Driver.NextGroundDueMs(NowMs); }
    // Spec §5 N4 bags.
    static TArray<FLDCombatBag>& Bags(ALDCombatDirector& Driver) { return Driver.Bags; }
    static TArray<ALDCombatDirector::FLDCombatSlipperDrop>& SlipperDrops(ALDCombatDirector& Driver) { return Driver.SlipperDrops; }
    static TArray<ALDCombatDirector::FLDCombatCordon>& Cordons(ALDCombatDirector& Driver) { return Driver.Cordons; }
    static TArray<FLDCombatFan>& Fans(ALDCombatDirector& Driver) { return Driver.Fans; }
    static bool OwnerCardStacks(ALDCombatDirector& Driver, const FLDCombatEntityRecord& Record, const FLDBodyCombatState* Body,
        const FLDAttributeProjection& Projection, int64 NowMs, TArray<FLDCombatCardStackView>& Out)
    { return Driver.OwnerCardStacks(Record, Body, Projection, NowMs, Out); }
    static bool AdvanceStaggerBleeds(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceStaggerBleeds(NowMs, Error); }
    static bool AdvanceSlipperDrops(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceSlipperDrops(NowMs, Error); }
    static bool AdvanceCordons(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceCordons(NowMs, Error); }
    static bool AdvanceSynergyStates(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceSynergyStates(NowMs, Error); }
    static bool PlaceBag(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDCombatHit& Payload, const FLDDemoEffectDefinition& Effect,
        const FVector& Centre, int64 NowMs, FString& Error) { return Driver.PlaceBag(Body, Payload, Effect, nullptr, Centre, NowMs, Error); }
    static bool AdvanceBags(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceBags(NowMs, Error); }
    static void HitBags(ALDCombatDirector& Driver, const FVector& Centre, double RadiusCm, const FLDCombatHit& Payload, int64 NowMs)
    { FString Error; Driver.HitBagsInCircle(Centre, RadiusCm, Payload, NowMs, Error); }
    static int32 BagOnSegment(const ALDCombatDirector& Driver, const FGuid& Source, const FVector& From, const FVector& To, double& At)
    { return Driver.FirstBagOnSegment(Source, From, To, 10., At); }
    static void GroundFactors(const ALDCombatDirector& Driver, const FLDBodyCombatState& Source, const FLDBodyCombatState& Target,
        TArray<FLDDamageFactor>& Out) { Driver.GroundFactors(Source, Target, Out); }
    static TArray<FLDCombatChain>& Chains(ALDCombatDirector& Driver) { return Driver.Chains; }
    static bool StartChain(ALDCombatDirector& Driver, const FLDCombatHit& Payload, const FLDCombatBodyRef& First, const FVector& Foot,
        const FLDDemoEffectDefinition& Bounce, int64 NowMs, FString& Error) { return Driver.StartChain(Payload, First, Foot, Bounce, NowMs, Error); }
    static TArray<FLDCombatReactionFact>& Reactions(ALDCombatDirector& Driver) { return Driver.ReactionFacts; }
    static bool RunAutoRecasts(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.RunAutoRecasts(NowMs, Error); }
    static void SeedCritRandom(ALDCombatDirector& Driver, int32 Seed) { Driver.CritRandom.Initialize(Seed); }
    static bool AdvanceElements(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceElements(NowMs, Error); }
    static bool ReleaseBrace(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDDemoEffectDefinition& Effect, int64 NowMs,
        FString& Error)
    { return Driver.ReleaseBrace(Body, Effect, FLDCombatSourceRef(), FGuid::NewGuid(), 1, NowMs, Error); }
    static bool GrantShield(ALDCombatDirector& Driver, FLDBodyCombatState& Body, int64 AmountP2, int64 NowMs, FString& Error)
    { return Driver.GrantShieldTo(Body, AmountP2, 3000, FGuid::NewGuid(), Body.Victim.EntityId, NowMs, Error); }
    static bool Heal(ALDCombatDirector& Driver, FLDBodyCombatState& Body, int64 AmountP2) { return Driver.HealBody(Body, AmountP2); }
    static bool HealSourced(ALDCombatDirector& Driver, FLDBodyCombatState& Body, int64 AmountP2, const FLDCombatSourceRef& Source, FString& Error)
    { return Driver.HealBody(Body, AmountP2, Source, nullptr, FGuid(), &Error); }
    static bool Regenerate(ALDCombatDirector& Driver, int64 NowMs, FString& Error)
    {
        const FLDDemoContentParameters& P = Driver.Catalog()->Get().Parameters;
        return Driver.RegenerateBodies({P.OutOfCombatRegenDelayMs, P.OutOfCombatMaxHPRegenBp}, NowMs, Error);
    }
    static bool ApplyReactionElement(ALDCombatDirector& Driver, FLDBodyCombatState& Body, ELDCombatElement Element,
        const FLDCombatBodyRef& SourceRef, const FLDCombatSourceRef& Source, int64 NowMs, FString& Error)
    {
        FLDElementApplier Applier;
        Applier.SourceEntity = SourceRef.Victim.EntityId;
        Applier.SourceBody = SourceRef;
        Applier.CreditOwner = SourceRef.Victim.EntityId;
        Applier.Source = Source;
        Applier.Level = 6;
        return Driver.ApplyElement(Body, Element, Applier, Element == ELDCombatElement::Fire ? 1 : 0, FGuid::NewGuid(), NowMs, Error);
    }
    // #198 B components.
    static bool ResolveDashCompletions(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.ResolveDashCompletions(NowMs, Error); }
    static bool Collect(const ALDCombatDirector& Driver, const FLDAttributeProjection& Projection, ELDDemoEffectOp Op,
        TArray<FLDPassiveEffectRef>& Out, FString& Error)
    { return Driver.CollectPassiveEffects(Projection, Op, Out, Error); }
    // #198 F mods and connectors.
    static bool Compile(const ALDCombatDirector& Driver, const FLDAttributeProjection& Projection, const FLDCombatSourceRef& Source,
        FLDCombatActiveTerms& Terms, FString& Error)
    { return Driver.CompileActive(Projection, Source, Terms, Error); }
    static bool CastRange(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, const FLDDemoTargetDefinition& Target,
        double& OutCm, FString& Error)
    { return Driver.CastRangeCm(Body, Target, OutCm, Error); }
    static bool ReleaseTerms(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
        const FLDCombatActiveTerms& Terms, const FVector& Origin, const FVector& Point, FString& Error)
    { return Driver.ReleaseMechanics(Body, Source, Terms, Origin, Point, (Point-Origin).GetSafeNormal2D(), FGuid::NewGuid(), 0, MakeShared<FLDCombatCastLedger>(), Error); }
    static bool DeliverTerms(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDCombatActiveTerms& Terms,
        const FLDCombatAction& Action, FLDCombatHit& Hit, int64 Now, bool& Handled, FString& Error)
    { return Driver.StartSkillDelivery(Body, Terms, Action, Hit, Now, Handled, Error); }
    static TArray<FLDCombatChannel>& Channels(ALDCombatDirector& Driver) { return Driver.Channels; }
    static bool Watch(ALDCombatDirector& Driver, ALDCharacter& Target, FLDBodyCombatState& Body, const FLDCombatHit& Hit, int64 NowMs,
        FString& Error)
    { return Driver.WatchKnockbackImpact(Target, Body, Hit, FVector::ForwardVector, NowMs, Error); }
    static bool Impact(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDCombatKnockbackImpact& Impact, bool bBody,
        const ALDCharacter* Blocker, int64 NowMs, FString& Error)
    { return Driver.ResolveKnockbackImpact(Body, Impact, bBody, Blocker, NowMs, Error); }
    // #198 H combat event correctness: the real release, delivery and Effects entries.
    static bool BuildPayload(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
        const FLDCombatActiveTerms& Terms, const FVector& Foot, FLDCombatHit& Out, FString& Error)
    { return Driver.BuildReleasePayload(Body, Source, Terms, Foot, FGuid::NewGuid(), 1, MakeShared<FLDCombatCastLedger>(), Out, Error); }
    static bool DeliverPayload(ALDCombatDirector& Driver, const ALDCharacter& Actor, const FLDBodyCombatState& Body,
        const FLDCombatActiveTerms& Terms, const FLDCombatAction& Action, const FLDCombatHit& Template, const FLDCombatBodyRef& Unit,
        const FVector& UnitFoot, const FVector& Foot, int64 NowMs, FString& Error)
    { return Driver.DeliverReleasePayload(Actor, Body, Terms, Action, Template, Unit, UnitFoot, Foot, {}, NowMs, Error); }
    static bool ApplyPendingHits(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.ApplyPendingHits(NowMs, Error); }
    static bool BurnDealt(ALDCombatDirector& Driver, FLDBodyCombatState& Source, int64 BurnP2, int64 NowMs, FString& Error)
    { return Driver.OnBurnDealtCards(Source, BurnP2, NowMs, Error); }
    static bool EndBranchProjectile(ALDCombatDirector& Driver, const FLDCombatProjectile& Projectile, const FVector& EndCm, FString& Error)
    { return Driver.EndBranchProjectile(Projectile, EndCm, true, Error); }
    static bool AdvanceMechanics(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceMechanics(NowMs, Error); }
    static bool MakeEmpower(const ALDCombatDirector& Driver, const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
        const FLDDemoEffectDefinition& Effect, int64 NowMs, FLDCombatEmpower& Out, FString& Error)
    { return Driver.MakeEmpower(Body, Source, Effect, FGuid::NewGuid(), NowMs, Out, Error); }
    static bool AdvanceSkillContent(ALDCombatDirector& Driver, int64 NowMs, FString& Error) { return Driver.AdvanceSkillContent(NowMs, Error); }
    static bool AdvanceProjectiles(ALDCombatDirector& Driver, FString& Error) { return Driver.AdvanceProjectiles(Error); }
    static TArray<FLDCombatProjectile>& Projectiles(ALDCombatDirector& Driver) { return Driver.Projectiles; }
    // C13: the cut ResolveDashContacts applies at a hosted dash's contact (and OnNativeDirectHit at a host hit).
    static bool HasteOther(ALDCombatDirector& Driver, FLDBodyCombatState& Body, const FLDCombatSourceRef& Host, const FGuid& EffectId,
        int64 NowMs, FString& Error)
    { return Driver.HasteOtherActives(Body, Host, EffectId, NowMs, Error); }
    static bool ReleaseAbility(ALDCombatDirector& Driver, ALDCharacter& Actor, FLDBodyCombatState& Body,
        const FLDCombatAction& Action, ELDCombatReject& Reject, FString& Error)
    { return Driver.ReleaseAbility(Actor, Body, Action, Reject, Error); }
    static void CaptureSkillMotion(ALDCombatDirector& Driver, TSharedPtr<const FLDNativeMotionBatch> Batch)
    { Driver.CaptureSkillMotion(MoveTemp(Batch)); }
    static bool ResolveDashContacts(ALDCombatDirector& Driver, int64 NowMs, FString& Error)
    { return Driver.ResolveDashContacts(NowMs, Error); }
    // The registered sight of the approved geometry for an isolated world: the registry revision and the observation
    // owner's sight, as a match's world binding would give them.
    static bool GiveSight(ALDGameMode& Mode, UWorld& World, const FLDDemoWorldGeometry& Geometry, const FLDWorldRevision& Revision,
        const FLDDemoRational& Radius, FString& Error)
    {
        ULDMapRegistry* Registry = World.GetSubsystem<ULDMapRegistry>();
        ALDVisionDirector* Vision = World.SpawnActor<ALDVisionDirector>();
        if (!Registry || !Vision) { Error = TEXT("The sight world needs its map registry and observation owner."); return false; }
        Registry->WorldRevision = Revision;
        if (!Vision->Sight.Build(Geometry, Revision, Radius, LDVisionTestRange(), Error)) { return false; }
        Mode.Vision = Vision;
        return true;
    }
    static const FLDSightGeometry& Sight(const ALDVisionDirector& Vision) { return Vision.Sight; }
    static bool BindReactionObserver(ALDGameMode& Mode, ALDPlayerController& Controller,
        const TArray<TPair<FLDCombatBodyRef, ALDCharacter*>>& Bodies, FString& Error)
    {
        Mode.MatchContext.Generation = 1;
        Mode.MatchContext.LedgerMatch = FGuid::NewGuid();
        Mode.Contenders.Add(&Controller).Session = Bodies[0].Key.Victim.EntityId;
        for (const auto& Entry : Bodies)
        {
            auto& Life = Mode.Lives.Add(Entry.Key.Victim.EntityId);
            Life.Kind = Entry.Key.Victim.Kind;
            Life.Phase = ELDLifePhase::Alive;
            Life.Life = Entry.Key.Victim.Life;
            Life.Body = Entry.Key;
            Life.Actor = Entry.Value;
        }
        ALDVisionDirector& Vision = *Mode.Vision;
        Vision.ActiveMatch = Mode.MatchContext;
        Vision.bActive = true;
        auto& Observer = Vision.Observers.AddDefaulted_GetRef();
        Observer.ContenderId = Bodies[0].Key.Victim.EntityId;
        Observer.Controller = &Controller;
        bool Reset = false;
        if (!Observer.Ledger.Begin(1, Error) || !Observer.Ledger.Bind(ELDLifePhase::Alive, 1, Reset, Error)) { return false; }
        TArray<FLDObservedTarget> Targets;
        for (int32 Index = 1; Index < Bodies.Num(); ++Index)
        {
            FLDObservedTarget& Target = Targets.AddDefaulted_GetRef();
            Target.Body = Bodies[Index].Key;
            Target.Presented.AuthorizedFieldMask = LDObservation::ContenderFields;
            Target.Presented.Kind = ELDObservedUnitKind::Contender;
            Target.Presented.Presentation = 2;
            Target.Presented.ContenderId = Target.Body.Victim.EntityId;
            Target.Presented.Level = 1;
            Target.Presented.Health.CurrentP2 = Target.Presented.Health.MaxP2 = 100000;
        }
        TArray<const FLDObservedTarget*> Visible;
        for (const FLDObservedTarget& Target : Targets) { Visible.Add(&Target); }
        TArray<FGuid> Removed;
        TArray<FLDObservedUnitView> Units;
        return Observer.Ledger.Sample(Visible, Removed, Units, Error);
    }
    static ELDReactionAssistDelivery SendReaction(ALDGameMode& Mode, const FLDCombatBodyRef& Setter, const FLDCombatBodyRef& Target,
        const FLDCombatBodyRef& Trigger, FLDReactionAssistView& Sent, FString& Error, FGuid Credit = FGuid())
    {
        FLDReactionAssistView View;
        View.Match = Mode.MatchContext.Generation;
        View.Trigger = Credit.IsValid() ? Credit : Trigger.Victim.EntityId;
        View.Consumed = 2;
        View.Reaction = 2;
        View.AtMs = 1000;
        return Mode.SendReactionAssist(Setter.Victim.EntityId, Target, Trigger, View, Sent, Error);
    }
    // The auto-empower experiment.
    static ELDCombatEntry AutoHostOf(const ALDCombatDirector& Driver, const FLDCombatEntityRecord& Record) { return Driver.AutoHostOf(Record); }
    static ELDEmpowerProcessor EmpowerProcessorOf(const ALDCombatDirector& Driver, const FLDCombatEntityRecord& Record, ELDCombatEntry Entry)
    { return Driver.EmpowerProcessorOf(Record, Entry); }
    static ELDEmpowerProcessor AdmitEmpower(ALDCombatDirector& Driver, const FLDBodyCombatState& Body, ELDCombatEntry Entry,
        const FLDCombatBodyRef* Target, int64 NowMs)
    { return Driver.AdmitEmpower(Body, Driver.Records.FindChecked(Body.Victim.EntityId), Entry, Target, NowMs); }
    static int64 GrantMomentum(ALDCombatDirector& Driver, FLDBodyCombatState& Body, int64 AmountP2)
    { return Driver.GrantMomentum(Body, AmountP2, ELDMomentumBook::Skill); }
    // Opens a chain of Body's own action and marks it empowered; it stays current until the next SetChain.
    static void OpenEmpoweredChain(ALDCombatDirector& Driver, const FLDBodyCombatState& Body, int64 NowMs)
    {
        Driver.CurrentChain = Driver.OpenChain(Body, FGuid::NewGuid(), FGuid(), NowMs);
        Driver.MarkEmpoweredChain();
    }
    static void SetChain(ALDCombatDirector& Driver, const FGuid& Chain) { Driver.CurrentChain = Chain; }
    static void SetMatch(ALDGameMode& Mode)
    {
        Mode.MatchContext.Generation = 1;
        Mode.MatchContext.LedgerMatch = FGuid::NewGuid();
    }
};

namespace LDBuildPrimitivesTests
{
using FAccess = FLDBuildPrimitivesAccess;
// One isolated world with a real Combat director over the approved fixture.
struct FFixture
{
    UWorld* World = nullptr;
    ALDGameMode* Mode = nullptr;
    ALDCombatDirector* Driver = nullptr;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    TMap<FGuid, ALDCharacter*> Actors;
    // Sight worlds (Init with bSight): a flat open foot point of the approved geometry that Place offsets from (up to 6.75 m).
    FVector Origin = FVector::ZeroVector;
    LDDemoWorld::FTerrain Terrain;

    ~FFixture()
    {
        if (World)
        {
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
        }
    }

    // bSight: the world is bound as the Demo world (its map registry exists) with the registered sight of the approved
    // geometry, so area, line, fog and projectile queries run as in a match; bodies are placed with Place.
    bool Init(FAutomationTestBase& Test, bool bSight = false)
    {
        if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }
        const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
            .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
        UPackage* Package = nullptr;
        FName WorldName = NAME_None;
        if (bSight)
        {
            // A PIE-prefixed name of the Demo world package selects its map registry without touching the saved map.
            // DestroyWorld leaves its package until GC; never create another world inside that retained package.
            uint32 Instance = 100;
            FString Short, PackageName;
            do
            {
                Short = FString::Printf(TEXT("UEDPIE_%u_%s"), Instance++,
                    *FPackageName::GetShortName(LDDemoEntry::WorldMap));
                PackageName = FPackageName::GetLongPackagePath(LDDemoEntry::WorldMap) / Short;
            }
            while (FindPackage(nullptr, *PackageName));
            Package = CreatePackage(*PackageName);
            WorldName = FName(*Short);
        }
        World = UWorld::CreateWorld(EWorldType::Game, false, WorldName, Package, true, ERHIFeatureLevel::Num, &Values);
        if (!World) { Test.AddError(TEXT("Fixture world")); return false; }
        GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
        Mode = World->SpawnActor<ALDGameMode>();
        Driver = World->SpawnActor<ALDCombatDirector>();
        if (!Mode || !Driver) { Test.AddError(TEXT("Fixture actors")); return false; }
        FAccess::Bind(*Mode, *Driver, Catalog);
        World->CopyGameState(Mode, nullptr);
        Now(1000);
        return !bSight || InitSight(Test);
    }

    bool InitSight(FAutomationTestBase& Test)
    {
        TSharedPtr<const FLDDemoContentSnapshot> Runtime;
        TSharedPtr<const FLDDemoWorldGeometry> Geometry;
        FString Error;
        const auto* Definition = LoadObject<ULDMapDefinition>(nullptr, *(FString(LDDemoEntry::WorldDefinition) + TEXT(".DA_DemoWorld")));
        if (!Definition || !LDDemoEntry::LoadRuntimeContent(Runtime, Error) || !Definition->Read(*Runtime, Geometry, Error))
        {
            Test.AddError(TEXT("Sight fixture geometry: ") + Error);
            return false;
        }
        FLDWorldRevision Revision;
        Revision.MapId = FName(*Geometry->MapId);
        Revision.LayoutRevision = Geometry->LayoutRevision;
        Revision.GeometryRevision = Geometry->GeometryRevision;
        if (!Terrain.Build(*Geometry, Error)
            || !FAccess::GiveSight(*Mode, *World, *Geometry, Revision, Runtime->Get().Parameters.VisionRadiusCm, Error))
        {
            Test.AddError(TEXT("Sight fixture binding: ") + Error);
            return false;
        }
        const ALDVisionDirector& Vision = *Mode->Vision;
        // The first 13.5 x 13.5 m patch of one tier in the approved world, every sampled pair within 7 m in clear sight.
        int32 MixedTiers = 0, Blocked = 0, Other = 0;
        const auto Open = [&](const FVector2D& At, double& OutZ)
        {
            TArray<FVector> Feet;
            FVector Normal;
            Terrain.Ground(At, OutZ, Normal);
            for (int32 X = -3; X <= 3; ++X)
            {
                for (int32 Y = -3; Y <= 3; ++Y)
                {
                    const FVector2D Point = At + FVector2D(X * 225., Y * 225.);
                    double Z = 0;
                    Terrain.Ground(Point, Z, Normal);
                    if (Terrain.Tier(Point) != Terrain.Tier(At)) { ++MixedTiers; return false; }
                    Feet.Emplace(Point.X, Point.Y, Z);
                }
            }
            // Every pair within the sight radius sees each other (no body interaction of these tests reaches farther).
            for (const FVector& From : Feet)
            {
                for (const FVector& To : Feet)
                {
                    const ELDSightResult Seen = FVector::Dist2D(From, To) <= 700. ? Vision.TraceSight(From, To, Revision) : ELDSightResult::Visible;
                    if (Seen != ELDSightResult::Visible) { ++(Seen == ELDSightResult::Blocked ? Blocked : Other); return false; }
                }
            }
            return true;
        };
        const FVector2D Low = FAccess::Sight(Vision).MinCm() + FVector2D(700.), High = FAccess::Sight(Vision).MaxCm() - FVector2D(700.);
        for (double X = Low.X; X <= High.X; X += 300.)
        {
            for (double Y = Low.Y; Y <= High.Y; Y += 300.)
            {
                double Z = 0;
                if (Open(FVector2D(X, Y), Z)) { Origin = FVector(X, Y, Z); return true; }
            }
        }
        Test.AddError(FString::Printf(TEXT("Sight fixture: the approved world has no open patch (mixed tiers %d, blocked %d, other %d)"),
            MixedTiers, Blocked, Other));
        return false;
    }

    // Puts a registered body's foot on the ground at Origin + (X, Y) of the open patch.
    void Place(const FLDCombatBodyRef& Ref, double X, double Y)
    {
        ALDCharacter& Body = Actor(Ref);
        const FVector2D At(Origin.X + X, Origin.Y + Y);
        double Z = Origin.Z;
        FVector Normal;
        if (Terrain.IsValid()) { Terrain.Ground(At, Z, Normal); }
        Body.SetActorLocation(FVector(At.X, At.Y, Z + Body.GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
    }

    FVector Foot(const FLDCombatBodyRef& Ref) { return ALDCombatDirector::FootOf(Actor(Ref)); }

    void Now(int64 Ms) { FAccess::SetNow(*Mode, Ms); }

    // A registered body (a contender also gets its Combat record, so assists can credit it).
    FLDCombatBodyRef AddBody(ELDVictimKind Kind = ELDVictimKind::Contender, int64 HPP2 = 100000)
    {
        ALDCharacter* Actor = World->SpawnActor<ALDCharacter>();
        const FLDCombatBodyRef Ref{{Kind, FGuid::NewGuid(), 1}, FGuid::NewGuid()};
        FLDBodyCombatState State;
        State.Identity = Ref.BodyIdentity;
        State.Victim = Ref.Victim;
        State.Resources.MaxHpP2 = State.Resources.HpP2 = HPP2;
        FAccess::Bodies(*Driver).Add(Actor, MoveTemp(State));
        Actors.Add(Ref.Victim.EntityId, Actor);
        if (Kind == ELDVictimKind::Contender)
        {
            FLDCombatEntityRecord& Record = FAccess::Records(*Driver).Add(Ref.Victim.EntityId);
            Record.Kind = Kind;
            Record.Entity = Ref.Victim.EntityId;
            Record.Build.Level = 1;
        }
        return Ref;
    }

    FLDBodyCombatState& Body(const FLDCombatBodyRef& Ref) { return FAccess::Bodies(*Driver).FindChecked(Actors.FindChecked(Ref.Victim.EntityId)); }
    ALDCharacter& Actor(const FLDCombatBodyRef& Ref) { return *Actors.FindChecked(Ref.Victim.EntityId); }
    int64 LastUnsafe(const FLDCombatBodyRef& Ref) { return FAccess::Records(*Driver).FindChecked(Ref.Victim.EntityId).LastBuildUnsafeAtMs; }

    // A magical ability hit of BaseP2 from one body to another.
    static FLDCombatHit Hit(const FLDCombatBodyRef& From, const FLDCombatBodyRef& To, int64 BaseP2)
    {
        FLDCombatHit Out;
        Out.HitId = Out.EffectId = FGuid::NewGuid();
        Out.Target = To;
        Out.SourceBody = From;
        Out.SourceEntity = From.Victim.EntityId;
        Out.CreditOwner = From.Victim.Kind == ELDVictimKind::Contender ? From.Victim.EntityId : FGuid();
        Out.HitClass = ELDCombatHitClass::Ability;
        Out.DamageType = ELDDemoDamageType::Magical;
        Out.BaseP2 = BaseP2;
        return Out;
    }

    // A hand-built payload gets the hit identity every release path issues; queued hits keep theirs (Flush).
    bool Apply(const FLDCombatHit& Hit, FString& Error)
    {
        FLDCombatHit Issued = Hit;
        if (!Issued.HitId.IsValid()) { Issued.HitId = FGuid::NewGuid(); }
        return FAccess::ApplyHit(*Driver, Issued, Error);
    }

    // Applies every queued hit (and what those queue) like one Effects phase.
    bool Flush(FString& Error)
    {
        TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*Driver);
        for (int32 Index = 0; Index < Pending.Num(); ++Index)
        {
            const FLDCombatHit Each = Pending[Index];
            if (!FAccess::ApplyHit(*Driver, Each, Error)) { return false; }
        }
        Pending.Reset();
        return true;
    }

    bool HasContribution(const FLDCombatBodyRef& Victim, const FLDCombatBodyRef& From)
    {
        return Body(Victim).AssistContributions.ContainsByPredicate([&From](const FLDAssistContribution& Row)
        { return Row.Contributor == From.Victim.EntityId; });
    }

    static const FLDObservedStatus* FindStatus(const TArray<FLDObservedStatus>& Statuses, ELDDemoStatusId Id)
    {
        return Statuses.FindByPredicate([Id](const FLDObservedStatus& Row) { return Row.StatusId == uint8(Id); });
    }
};

FLDKeywordTerms Terms()
{
    FLDKeywordTerms Out;
    Out.BreachPerStackP2 = 300;
    Out.BreachMaxStacks = 5;
    Out.BreachMs = 4000;
    Out.BurnPerSecP2 = 300;
    Out.BurnAPRatioBp = 300;
    Out.BurnTickMs = 500;
    Out.BurnMs = 3000;
    Out.BurnMaxStacks = 5;
    return Out;
}

// A level-1 layer; its AP sets the per-second damage (3 + 3% AP).
FLDCombatBurnLayer Layer(const FGuid& Source, int64 SourceAPP2)
{
    FLDCombatBurnLayer Out;
    Out.SourceEntity = Out.CreditOwner = Source;
    Out.SourceBody = {{ELDVictimKind::Contender, Source, 1}, FGuid::NewGuid()};
    Out.Level = 1;
    Out.SourceAPP2 = SourceAPP2;
    return Out;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDReactionPromptSightTest, "Lockdown.Rules.DamageRecap.LiveSight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDReactionPromptSightTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Setter = F.AddBody(), Target = F.AddBody(), Trigger = F.AddBody();
    F.Place(Setter, 0, 0); F.Place(Target, 200, 0); F.Place(Trigger, 400, 0);
    ALDPlayerController* Controller = F.World->SpawnActor<ALDPlayerController>();
    FString Error;
    if (!TestNotNull(TEXT("The setter has a controller"), Controller)
        || !TestTrue(TEXT("The setter has a sampled observation"),
            FAccess::BindReactionObserver(*F.Mode, *Controller,
                {{Setter, &F.Actor(Setter)}, {Target, &F.Actor(Target)}, {Trigger, &F.Actor(Trigger)}}, Error)))
    { AddError(Error); return false; }
    FLDReactionAssistView Sent;
    TestTrue(TEXT("Currently visible reaction and trigger are reported"),
        FAccess::SendReaction(*F.Mode, Setter, Target, Trigger, Sent, Error) == ELDReactionAssistDelivery::Sent
        && Sent.Trigger == Trigger.Victim.EntityId);
    const FVector Origin = F.Actor(Target).GetActorLocation();
    const FLDSightGeometry& Sight = FAccess::Sight(*F.Mode->Vision);
    const FVector2D FarXY = Sight.MaxCm() - FVector2D(10, 10);
    const FVector FarFoot(FarXY.X, FarXY.Y, F.Foot(Setter).Z);
    if (!TestTrue(TEXT("The test point is out of sight but inside the registered map"),
        F.Mode->Vision->TraceSight(F.Foot(Setter), FarFoot, Sight.Revision()) == ELDSightResult::OutOfRange)) { return false; }
    const FVector FarActor = FarFoot + FVector(0, 0, F.Actor(Target).GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
    F.Actor(Target).SetActorLocation(FarActor);
    TestTrue(TEXT("A stale observation cannot report a target that has moved out of sight"),
        FAccess::SendReaction(*F.Mode, Setter, Target, Trigger, Sent, Error) == ELDReactionAssistDelivery::Unavailable && Error.IsEmpty());
    F.Actor(Target).SetActorLocation(Origin);
    F.Actor(Trigger).SetActorLocation(FarActor);
    TestTrue(TEXT("A stale trigger observation cannot disclose its identity"),
        FAccess::SendReaction(*F.Mode, Setter, Target, Trigger, Sent, Error) == ELDReactionAssistDelivery::Sent && !Sent.Trigger.IsValid());
    F.Place(Trigger, 400, 0);
    TestTrue(TEXT("A visible source body cannot disclose a different credited contender"),
        FAccess::SendReaction(*F.Mode, Setter, Target, Trigger, Sent, Error, FGuid::NewGuid()) == ELDReactionAssistDelivery::Sent
        && !Sent.Trigger.IsValid());
    F.Place(Setter, 0, 0);
    F.Body(Target).IsolationGroup = FGuid::NewGuid();
    TestTrue(TEXT("A target newly isolated from the setter cannot disclose its reaction"),
        FAccess::SendReaction(*F.Mode, Setter, Target, Trigger, Sent, Error) == ELDReactionAssistDelivery::Unavailable && Error.IsEmpty());
    F.Body(Target).IsolationGroup.Invalidate();
    F.Body(Target).bPendingDeath = true;
    TestTrue(TEXT("A fatal hit can report before the current target life is retired"),
        FAccess::SendReaction(*F.Mode, Setter, Target, Trigger, Sent, Error) == ELDReactionAssistDelivery::Sent);
    F.Actor(Target).SetActorLocation(F.Actor(Setter).GetActorLocation() + FVector(100000, 0, 0));
    TestTrue(TEXT("Invalid sight is an authority fault rather than a hidden target"),
        FAccess::SendReaction(*F.Mode, Setter, Target, Trigger, Sent, Error) == ELDReactionAssistDelivery::AuthorityFault && !Error.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildKeywordRulesTest, "Lockdown.Rules.DemoBuildPrimitives.KeywordRules",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBuildKeywordRulesTest::RunTest(const FString& Parameters)
{
    using namespace LDCombatKeywords;
    using namespace LDBuildPrimitivesTests;
    const FLDKeywordTerms T = Terms();
    // D12 breach: one shared group, fixed -3 per stack, five stacks, four seconds refreshed whole.
    FLDCombatSharedBreach Breach;
    TestFalse(TEXT("No stacks is no breach"), ApplyBreach(Breach, 0, 1000, T));
    TestTrue(TEXT("Two stacks land"), ApplyBreach(Breach, 2, 1000, T) && Breach.Stacks == 2 && Breach.ExpiresAtMs == 5000);
    TestTrue(TEXT("Any source adds to the same group, capped at five, and restarts it"),
        ApplyBreach(Breach, 4, 2000, T) && Breach.Stacks == 5 && Breach.ExpiresAtMs == 6000);
    TestTrue(TEXT("A full group only restarts"), ApplyBreach(Breach, 1, 3000, T) && Breach.Stacks == 5 && Breach.ExpiresAtMs == 7000);
    TestEqual(TEXT("Each stack takes 3 armor and magic resist"), BreachFlatP2(Breach, 3000, T), int64(1500));
    TestEqual(TEXT("A lapsed group takes nothing (half-open)"), BreachFlatP2(Breach, 7000, T), int64(0));
    TestTrue(TEXT("and ends"), ExpireBreach(Breach, 7000) && Breach.Stacks == 0);
    TestTrue(TEXT("A new stack after a lapse starts over"), ApplyBreach(Breach, 1, 8000, T) && Breach.Stacks == 1);
    TestEqual(TEXT("A stack takes its flat off the resistance"), BreachedResistanceP2(2000, Breach, 8000, T), int64(1700));
    TestEqual(TEXT("and never drives a resistance below zero"), BreachedResistanceP2(200, Breach, 8000, T), int64(0));

    // #198 fire: every layer keeps its applier, snapshot and own three-second timer; same-instant ticks of one applier merge.
    const FGuid A = FGuid::NewGuid(), B = FGuid::NewGuid();
    TestEqual(TEXT("A level-1 layer burns 3 + 3% AP per second"), BurnLayerPerSecondP2(1, 5000, T), int64(300 + 150));
    FLDCombatBurn Burn;
    TestTrue(TEXT("Two layers of A"), ApplyBurn(Burn, Layer(A, 0), 2, 1000, T) && Burn.Layers.Num() == 2
        && Burn.Layers[0].NextTickAtMs == 1500 && Burn.Layers[0].ExpiresAtMs == 4000);
    TestTrue(TEXT("A layer of B joins on its own timer; A's layers keep theirs"),
        ApplyBurn(Burn, Layer(B, 10000), 1, 1200, T) && Burn.Layers.Num() == 3 && Burn.Layers[2].NextTickAtMs == 1700
        && Burn.Layers[2].ExpiresAtMs == 4200 && Burn.Layers[0].ExpiresAtMs == 4000 && BurnExpiresAtMs(Burn) == 4200);
    TArray<FLDBurnTickShare> Shares;
    int64 TickAt = 0;
    TestTrue(TEXT("The earliest tick merges A's two layers into one share"), PopBurnTick(Burn, 1500, T, TickAt, Shares)
        && TickAt == 1500 && Shares.Num() == 1 && Shares[0].SourceEntity == A && Shares[0].DamageP2 == 300);
    TestTrue(TEXT("B ticks on its own instant"), !PopBurnTick(Burn, 1600, T, TickAt, Shares)
        && PopBurnTick(Burn, 1700, T, TickAt, Shares) && Shares.Num() == 1 && Shares[0].SourceEntity == B && Shares[0].DamageP2 == 300);
    BurnRemainingShares(Burn, T, Shares);
    TestTrue(TEXT("An early settle pays every tick still owed, per applier"), Shares.Num() == 2 && Shares[0].SourceEntity == A
        && Shares[0].DamageP2 == 1500 && Shares[1].SourceEntity == B && Shares[1].DamageP2 == 1500);
    TestTrue(TEXT("At the cap each new layer replaces the one that ends first"), ApplyBurn(Burn, Layer(B, 10000), 3, 1300, T)
        && Burn.Layers.Num() == 5
        && Burn.Layers.FilterByPredicate([&A](const FLDCombatBurnLayer& Row) { return Row.SourceEntity == A; }).Num() == 1);
    TestEqual(TEXT("A leaving applier takes its layers"), RemoveBurnSource(Burn, B), 4);
    FLDCombatBurn Fresh;
    TestTrue(TEXT("A new burn"), ApplyBurn(Fresh, Layer(A, 0), 1, 0, T));
    int32 Ticks = 0;
    int64 LastTick = 0;
    while (PopBurnTick(Fresh, 3000, T, TickAt, Shares)) { ++Ticks; LastTick = TickAt; }
    TestTrue(TEXT("ticks six times, the last on its deadline, and then ends"), Ticks == 6 && LastTick == 3000 && Fresh.Layers.IsEmpty());
    TestTrue(TEXT("A layer lasts through its deadline"), ApplyBurn(Fresh, Layer(A, 0), 1, 0, T) && BurnActive(Fresh, 3000)
        && !ExpireBurn(Fresh, 3000));
    TestTrue(TEXT("and ends after it"), !BurnActive(Fresh, 3001) && ExpireBurn(Fresh, 3001) && Fresh.Layers.IsEmpty());

    // Charged empowerment.
    TArray<FLDCombatEmpower> Armed;
    FLDCombatEmpower Charged;
    Charged.Source.Kind = ELDCombatSourceKind::Learned;
    Charged.Source.DefinitionId = TEXT("active_triple_combo");
    Charged.Charges = 3;
    Charged.AmountP2 = 2000;
    Charged.ExpiresAtMs = 5000;
    LDCombatControl::ArmEmpower(Armed, Charged);
    TArray<FLDCombatEmpower> Taken;
    int64 SumP2 = 0;
    TestTrue(TEXT("The first charge"), LDCombatControl::ConsumeEmpowers(Armed, 1000, Taken, SumP2) && SumP2 == 2000
        && Armed.Num() == 1 && Armed[0].Charges == 2);
    TestTrue(TEXT("the second"), LDCombatControl::ConsumeEmpowers(Armed, 1100, Taken, SumP2) && SumP2 == 2000
        && Armed.Num() == 1 && Armed[0].Charges == 1);
    TestTrue(TEXT("and the last end the record"), LDCombatControl::ConsumeEmpowers(Armed, 1200, Taken, SumP2)
        && Taken.Num() == 1 && Taken[0].Charges == 0 && Armed.IsEmpty());
    TestTrue(TEXT("then nothing is left"), LDCombatControl::ConsumeEmpowers(Armed, 1300, Taken, SumP2) && Taken.IsEmpty() && SumP2 == 0);
    Charged.ExpiresAtMs = 1000;
    LDCombatControl::ArmEmpower(Armed, Charged);
    TestTrue(TEXT("An expired empowerment is dropped untaken"), LDCombatControl::ConsumeEmpowers(Armed, 1000, Taken, SumP2)
        && Taken.IsEmpty() && Armed.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildSilenceTest, "Lockdown.Rules.DemoBuildPrimitives.Silence",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBuildSilenceTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Caster = F.AddBody(), Victim = F.AddBody();
    FLDBodyCombatState& Body = F.Body(Victim);
    const auto Commit = [&](ELDControlKind Kind, int64 DurationMs, bool& bApplied)
    {
        FLDControlApplication App;
        App.Kind = Kind;
        App.EffectId = FGuid::NewGuid();
        App.SourceEntity = App.CreditOwner = Caster.Victim.EntityId;
        App.SourceBody = Caster;
        App.DurationMs = DurationMs;
        FString Error;
        const bool bOk = F.Driver->CommitControl(Body, App, F.Mode->GetAuthorityNowMs(), bApplied, Error);
        if (!bOk) { AddError(Error); }
        return bOk;
    };
    // A learned skill winding up ends unpaid; a basic or the innate dash winding up goes on.
    FLDCombatAction Windup;
    Windup.Kind = ELDCombatActionKind::Ability;
    Windup.Key.Origin = ELDCombatRequestOrigin::Nav;
    Windup.Source.Kind = ELDCombatSourceKind::Learned;
    Windup.Source.DefinitionId = TEXT("active_snark_bolt");
    Windup.ReleaseAtMs = 2000;
    Body.Action = Windup;
    bool bApplied = false;
    TestTrue(TEXT("A silence commits through the single control path"), Commit(ELDControlKind::Silence, 1000, bApplied) && bApplied);
    TestTrue(TEXT("It lasts its full time and is a hard control"),
        Body.Silences.Num() == 1 && Body.Silences[0].ExpiresAtMs == 2000 && Body.HardControl.Count == 0 && Body.HardControl.WindowEndMs > 0);
    TestFalse(TEXT("The silenced skill windup ended unpaid"), Body.Action.IsSet());
    TestTrue(TEXT("It forbids Q/W only"), F.Driver->IsActionBlocked(Body, ELDCombatControlAction::Skill)
        && !F.Driver->IsActionBlocked(Body, ELDCombatControlAction::Cast) && !F.Driver->IsActionBlocked(Body, ELDCombatControlAction::Move)
        && !F.Driver->IsActionBlocked(Body, ELDCombatControlAction::Basic)
        && !F.Driver->IsActionBlocked(Body, ELDCombatControlAction::Displacement));
    TestTrue(TEXT("A learned active is blocked, the innate dash is not"),
        F.Driver->IsCastBlocked(Body, ELDCombatSourceKind::Learned) && !F.Driver->IsCastBlocked(Body, ELDCombatSourceKind::Innate));
    TestTrue(TEXT("A silenced body counts as controlled (\"被减速或被控制\")"), F.Driver->IsImpaired(Body, 1500));
    TestTrue(TEXT("The silence locks the cast bar in the display"), LDCombatControl::SilenceBlockBits() == uint8(ELDCombatControlBlock::Cast));
    FLDCombatAction Basic = Windup;
    Basic.Kind = ELDCombatActionKind::Basic;
    Basic.Source.Kind = ELDCombatSourceKind::Basic;
    Body.Action = Basic;
    TestTrue(TEXT("A second silence diminishes with the shared chain"), Commit(ELDControlKind::Silence, 1000, bApplied) && bApplied
        && Body.Silences.Last().ExpiresAtMs == 1600);
    TestTrue(TEXT("and leaves a basic windup alone"), Body.Action.IsSet());
    FLDCombatAction Dash = Windup;
    Dash.Source.Kind = ELDCombatSourceKind::Innate;
    Body.Action = Dash;
    TestTrue(TEXT("A third silence"), Commit(ELDControlKind::Silence, 1000, bApplied) && bApplied);
    TestTrue(TEXT("leaves a dash windup alone"), Body.Action.IsSet());
    Body.Action.Reset();
    TArray<FLDObservedStatus> Statuses;
    FAccess::KeywordStatuses(*F.Driver, Body, 1500, Statuses);
    const FLDObservedStatus* Shown = FFixture::FindStatus(Statuses, ELDDemoStatusId::Silence);
    TestTrue(TEXT("Every observer sees the silence with its latest deadline"), Shown && Shown->ExpiresAtServerMs == 2000);
    FAccess::ExpireStatuses(*F.Driver, 2000);
    TestTrue(TEXT("It ends at its deadline"), Body.Silences.IsEmpty() && !F.Driver->IsActionBlocked(Body, ELDCombatControlAction::Skill));
    TestTrue(TEXT("A new one"), Commit(ELDControlKind::Silence, 1000, bApplied) && bApplied);
    FAccess::CancelEntityEffects(*F.Driver, Caster.Victim.EntityId);
    TestTrue(TEXT("ends with its leaving source"), Body.Silences.IsEmpty());
    // S14's cleanse ends roots and slows, never a disarm.
    Body.Disarms.Add({FGuid::NewGuid(), Caster.Victim.EntityId, 5000});
    Body.Roots.Add({FGuid::NewGuid(), Caster.Victim.EntityId, 5000});
    Body.Slows.Add({FGuid::NewGuid(), Caster.Victim.EntityId, 3000, 5000});
    FLDDemoAbilityValues Cleanse;
    Cleanse.Effects.AddDefaulted_GetRef().Opcode = uint8(ELDDemoEffectOp::DispelSlow);
    Cleanse.Effects.AddDefaulted_GetRef().Opcode = uint8(ELDDemoEffectOp::DispelRoot);
    TestTrue(TEXT("A slow and root cleanse changes the move-speed term"), FAccess::ApplyCleanses(*F.Driver, Body, Cleanse, 1500));
    TestTrue(TEXT("and removes every root and slow, keeping the disarm"), Body.Roots.IsEmpty() && Body.Slows.IsEmpty()
        && Body.Disarms.Num() == 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildSharedBreachBurnTest, "Lockdown.Rules.DemoBuildPrimitives.SharedBreachAndBurn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBuildSharedBreachBurnTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef A = F.AddBody(), B = F.AddBody(), Target = F.AddBody();
    FLDBodyCombatState& Body = F.Body(Target);
    Body.AttributeProjection.Final.ArmorP2 = 1500;
    FString Error;
    // Breach from two sources lands in one group capped at five stacks of -3.
    FLDCombatHit Hit = FFixture::Hit(A, Target, 0);
    Hit.BreachStacks = 2;
    if (!TestTrue(FString::Printf(TEXT("A breach hit: %s"), *Error), F.Apply(Hit, Error))) { return false; }
    TestTrue(TEXT("Two stacks for four seconds"), Body.SharedBreach.Stacks == 2 && Body.SharedBreach.ExpiresAtMs == 5000);
    TestTrue(TEXT("The breach is its applier's assist contribution"), F.HasContribution(Target, A));
    Hit = FFixture::Hit(B, Target, 0);
    Hit.BreachStacks = 4;
    TestTrue(TEXT("Another source's stacks join the same group up to five"), F.Apply(Hit, Error) && Body.SharedBreach.Stacks == 5);
    FLDCombatHit Strike = FFixture::Hit(A, Target, 10000);
    Strike.DamageType = ELDDemoDamageType::Physical;
    TestTrue(TEXT("Five stacks take 15 armor off: the full 100 lands"), F.Apply(Strike, Error) && Body.Resources.HpP2 == 90000);
    // Burn: layers keep their applier; one tick credits each applier its own damage.
    Hit = FFixture::Hit(A, Target, 0);
    Hit.BurnStacks = 2;
    Hit.ElementAPP2 = 0;
    TestTrue(TEXT("Two burn layers of A"), F.Apply(Hit, Error) && Body.Burn.Layers.Num() == 2
        && LDCombatKeywords::NextBurnTickAtMs(Body.Burn) == 1500);
    Hit = FFixture::Hit(B, Target, 0);
    Hit.BurnStacks = 1;
    Hit.ElementAPP2 = 10000;
    TestTrue(TEXT("One of B"), F.Apply(Hit, Error) && Body.Burn.Layers.Num() == 3 && LDCombatKeywords::BurnExpiresAtMs(Body.Burn) == 4000);
    TArray<FLDObservedStatus> Statuses;
    FAccess::KeywordStatuses(*F.Driver, Body, 1000, Statuses);
    const FLDObservedStatus* Exposed = FFixture::FindStatus(Statuses, ELDDemoStatusId::Exposed);
    const FLDObservedStatus* Burning = FFixture::FindStatus(Statuses, ELDDemoStatusId::Burn);
    TestTrue(TEXT("Observers see breach x5 and burn x3"), Exposed && Exposed->Stacks == 5 && Burning && Burning->Stacks == 3
        && Burning->ExpiresAtServerMs == 4000);
    F.Now(1500);
    TestTrue(FString::Printf(TEXT("The first tick: %s"), *Error), FAccess::AdvanceBurns(*F.Driver, 1500, Error));
    const TArray<FLDCombatHit>& Ticks = FAccess::PendingHits(*F.Driver);
    TestTrue(TEXT("One magic tick per applier, never a crit or on-hit"), Ticks.Num() == 2 && Ticks[0].SourceEntity == A.Victim.EntityId
        && Ticks[0].BaseP2 == 450 && Ticks[1].SourceEntity == B.Victim.EntityId && Ticks[1].BaseP2 == 375 && Ticks[0].bBurnTick
        && Ticks[0].bPeriodic && Ticks[0].OnHitScaleBp == 0 && Ticks[0].DamageType == ELDDemoDamageType::Magical);
    TestTrue(TEXT("The ticks land: 4.50 and 3.75"), F.Flush(Error) && Body.Resources.HpP2 == 89175
        && LDCombatKeywords::NextBurnTickAtMs(Body.Burn) == 2000);
    FAccess::CancelEntityEffects(*F.Driver, A.Victim.EntityId);
    TestTrue(TEXT("A leaving applier's layers end; the shared breach stays"), Body.Burn.Layers.Num() == 1 && Body.SharedBreach.Stacks == 5);
    Hit.BurnStacks = 6;
    F.Now(1500);
    TestTrue(TEXT("At five layers each new one replaces the one ending first"), F.Apply(Hit, Error) && Body.Burn.Layers.Num() == 5);
    TestEqual(TEXT("Every new layer runs its own three seconds"), LDCombatKeywords::BurnExpiresAtMs(Body.Burn), int64(4500));
    F.Now(4500);
    FAccess::ExpireStatuses(*F.Driver, 4500);
    TestTrue(TEXT("The burn ticks every half second through its last instant"), FAccess::AdvanceBurns(*F.Driver, 4500, Error)
        && FAccess::PendingHits(*F.Driver).Num() == 6);
    TestTrue(TEXT("and then ends"), F.Flush(Error) && Body.Burn.Layers.IsEmpty());
    F.Now(5000);
    FAccess::ExpireStatuses(*F.Driver, 5000);
    TestFalse(TEXT("The breach ended at its deadline"), Body.SharedBreach.Stacks > 0);
    return true;
}

// #198: S02 roots, it never turns into a stun on a slowed body (the retired slowed-stun).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildRootOnSlowedTest, "Lockdown.Rules.DemoBuildPrimitives.RootOnSlowed",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBuildRootOnSlowedTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Source = F.AddBody(), Slowed = F.AddBody(), Plain = F.AddBody();
    FString Error;
    F.Body(Slowed).Slows.Add({FGuid::NewGuid(), Source.Victim.EntityId, 3000, 5000});
    FLDCombatHit Hit = FFixture::Hit(Source, Slowed, 0);
    Hit.RootDurationMs = 1000;
    TestTrue(TEXT("A root on a slowed body roots it"), F.Apply(Hit, Error) && F.Body(Slowed).Roots.Num() == 1
        && F.Body(Slowed).Roots[0].ExpiresAtMs == 2000 && F.Body(Slowed).Stuns.IsEmpty() && F.Body(Slowed).Slows.Num() == 1);
    Hit.Target = Plain;
    TestTrue(TEXT("exactly as a body that is not slowed"), F.Apply(Hit, Error) && F.Body(Plain).Roots.Num() == 1
        && F.Body(Plain).Stuns.IsEmpty());
    return true;
}

// #198 build safe window: Combat's per-contender timestamp of the last combat action. Hostile positive damage dealt or
// taken (burn ticks included), a hard control or a knockback received mark it; a slow, healing, a self hit, a zero hit and
// reading or expiring statuses do not. The basic windup and offensive release triggers sit in StartNavAttack and
// ReleaseAbility; IsOffensive below is their classification of every approved active.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildSafeWindowTest, "Lockdown.Rules.DemoBuildPrimitives.BuildSafeWindow",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBuildSafeWindowTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const int64 WindowMs = F.Catalog->Get().Parameters.BuildSafeWindowMs;
    TestEqual(TEXT("The approved window is 4 s"), WindowMs, int64(4000));
    TestEqual(TEXT("Never unsafe is safe at once"), LDCombatSourceRules::BuildSafeAtMs(0, WindowMs), int64(0));
    TestEqual(TEXT("The window runs from the last combat action"), LDCombatSourceRules::BuildSafeAtMs(1500, WindowMs), int64(5500));
    TestEqual(TEXT("A window past the clock saturates instead of wrapping"), LDCombatSourceRules::BuildSafeAtMs(MAX_int64 - 10, WindowMs),
        MAX_int64);

    // Offensive releases: every approved active with a hostile effect; a self buff, a shield, a plain dash or a defensive
    // parry/brace stance (its counter-answer is hostile damage, marked when it lands) is not one.
    const TSet<FString> Peaceful = {TEXT("active_bail_out"), TEXT("active_not_mad"), TEXT("active_triple_combo"), TEXT("active_brace"),
        TEXT("active_unplug")};
    for (const FLDDemoAbilityDefinition& Ability : F.Catalog->Get().Abilities)
    {
        TestEqual(FString::Printf(TEXT("%s is %s"), *Ability.Id, Peaceful.Contains(Ability.Id) ? TEXT("not offensive") : TEXT("offensive")),
            LDCombatSourceRules::IsOffensive(Ability.Values), !Peaceful.Contains(Ability.Id));
    }
    TestFalse(TEXT("The innate dash is not offensive"), LDCombatSourceRules::IsOffensive(F.Catalog->Get().Character.Dash.Values));

    const FLDCombatBodyRef Attacker = F.AddBody(), Victim = F.AddBody(), Bystander = F.AddBody(), Camp = F.AddBody(ELDVictimKind::CampMember);
    FString Error;
    TestEqual(TEXT("A new contender has no combat action"), F.Driver->ReadBuildSafeAtMs(Victim.Victim.EntityId), int64(0));
    F.Now(2000);
    TestTrue(TEXT("A zero hit lands"), F.Apply(FFixture::Hit(Attacker, Victim, 0), Error));
    TestTrue(TEXT("A hit without damage marks nobody"), F.LastUnsafe(Attacker) == 0 && F.LastUnsafe(Victim) == 0);
    FLDCombatHit SelfHit = FFixture::Hit(Victim, Victim, 1000);
    TestTrue(TEXT("A self hit lands"), F.Apply(SelfHit, Error));
    TestEqual(TEXT("A self-inflicted hit marks nobody"), F.LastUnsafe(Victim), int64(0));
    F.Now(2500);
    TestTrue(TEXT("A hostile hit lands"), F.Apply(FFixture::Hit(Attacker, Victim, 1000), Error));
    TestTrue(TEXT("Hostile positive damage marks its victim and its credited contender"),
        F.LastUnsafe(Victim) == 2500 && F.LastUnsafe(Attacker) == 2500 && F.LastUnsafe(Bystander) == 0);
    TestEqual(TEXT("Combat reads the window for growth commits"), F.Driver->ReadBuildSafeAtMs(Victim.Victim.EntityId), int64(2500) + WindowMs);
    F.Now(2600);
    TestTrue(TEXT("A camp member's hit lands"), F.Apply(FFixture::Hit(Camp, Bystander, 1000), Error));
    TestEqual(TEXT("A camp's hostile damage marks the contender it hit"), F.LastUnsafe(Bystander), int64(2600));
    F.Now(2700);
    TestTrue(TEXT("A hit on a camp member lands"), F.Apply(FFixture::Hit(Attacker, Camp, 1000), Error));
    TestEqual(TEXT("Damaging a camp member marks the contender credited with it"), F.LastUnsafe(Attacker), int64(2700));
    FAccess::MarkBuildUnsafe(*F.Driver, Attacker.Victim.EntityId, 2650);
    TestEqual(TEXT("An older combat action never moves the window back"), F.LastUnsafe(Attacker), int64(2700));

    // Burn ticks are hostile damage of their applier.
    FLDCombatHit Burning = FFixture::Hit(Bystander, Victim, 0);
    Burning.BurnStacks = 1;
    Burning.ElementAPP2 = 0;
    TestTrue(TEXT("A burn layer without damage lands"), F.Apply(Burning, Error));
    TestEqual(TEXT("A layer alone is no damage yet"), F.LastUnsafe(Bystander), int64(2600));
    F.Now(3200);
    TestTrue(TEXT("The burn ticks"), FAccess::AdvanceBurns(*F.Driver, 3200, Error) && F.Flush(Error));
    TestTrue(TEXT("A burn tick marks its victim and its applier"), F.LastUnsafe(Victim) == 3200 && F.LastUnsafe(Bystander) == 3200);

    // Controls received: hard controls and knockbacks mark the victim; a slow does not.
    const auto Commit = [&](ELDControlKind Kind, int64 AtMs)
    {
        F.Now(AtMs);
        FLDControlApplication App;
        App.Kind = Kind;
        App.EffectId = FGuid::NewGuid();
        App.SourceEntity = App.CreditOwner = Camp.Victim.EntityId;
        App.SourceBody = Camp;
        App.DurationMs = 500;
        App.RatioBp = Kind == ELDControlKind::Slow ? 3000 : 0;
        bool bApplied = false;
        return F.Driver->CommitControl(F.Body(Bystander), App, AtMs, bApplied, Error) && bApplied;
    };
    TestTrue(TEXT("A slow lands"), Commit(ELDControlKind::Slow, 4000));
    TestEqual(TEXT("A slow alone is no combat action"), F.LastUnsafe(Bystander), int64(3200));
    int64 At = 4100;
    for (const ELDControlKind Kind : {ELDControlKind::Root, ELDControlKind::Stun, ELDControlKind::Silence, ELDControlKind::Disarm,
        ELDControlKind::Taunt, ELDControlKind::Knockback})
    {
        TestTrue(FString::Printf(TEXT("Control %u lands"), uint32(Kind)), Commit(Kind, At));
        TestEqual(FString::Printf(TEXT("Control %u received marks its victim"), uint32(Kind)), F.LastUnsafe(Bystander), At);
        At += 100;
    }

    // Healing, reading the body and expiring statuses never refresh the window.
    const int64 Before = F.LastUnsafe(Victim);
    F.Now(9000);
    F.Body(Victim).Resources.HpP2 = 50000;
    FLDCombatHit Heal = FFixture::Hit(Victim, Victim, 0);
    TestTrue(TEXT("A self hit without damage lands"), F.Apply(Heal, Error));
    TArray<FLDObservedStatus> Statuses;
    F.Driver->AppendObservedStatuses(F.Actor(Victim), 9000, Statuses);
    FAccess::ExpireStatuses(*F.Driver, 9000);
    TestTrue(TEXT("Observation and expiry are no combat actions"), F.LastUnsafe(Victim) == Before
        && F.Driver->ReadBuildSafeAtMs(Victim.Victim.EntityId) == Before + WindowMs);
    // The window is the contender's, not the body's: it outlives a removed body.
    FAccess::Bodies(*F.Driver).Remove(&F.Actor(Victim));
    TestEqual(TEXT("A death keeps the window"), F.Driver->ReadBuildSafeAtMs(Victim.Victim.EntityId), Before + WindowMs);
    return true;
}

// A contender's basic windup committed its cadence at its start; cut before its release (a dash, a skill, S, control) it
// swung nothing and gives the cadence back. A swing refused at its release moment keeps it spent.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBasicWindupCancelRefundTest, "Lockdown.Rules.DemoBuildPrimitives.BasicWindupCancelRefund",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBasicWindupCancelRefundTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Attacker = F.AddBody(), Target = F.AddBody();
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Attacker.Victim.EntityId);
    const auto Windup = [&](int64 StartMs)
    {
        F.Now(StartMs);
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Basic;
        Action.Key.Origin = ELDCombatRequestOrigin::Nav;
        Action.Key.Entity = Attacker.Victim.EntityId;
        Action.TargetBody = Target;
        Action.StartedAtMs = StartMs;
        Action.ReleaseAtMs = StartMs + 300;
        F.Body(Attacker).Action = Action;
        Record.NextAttackAtMs = StartMs + 1000;
    };
    Windup(2000);
    F.Now(2080);
    FAccess::AbandonAction(*F.Driver, F.Body(Attacker), ELDCombatReject::Cancelled);
    TestFalse(TEXT("The cancelled windup ends"), F.Body(Attacker).Action.IsSet());
    TestEqual(TEXT("A windup cut before its release gives the cadence back"), Record.NextAttackAtMs, int64(2000));

    Windup(5000);
    F.Now(5300);
    FAccess::FinishAction(*F.Driver, F.Body(Attacker), ELDCombatReject::Blocked, false);
    TestEqual(TEXT("A swing refused at its release keeps the cadence spent"), Record.NextAttackAtMs, int64(6000));

    Windup(8000);
    F.Now(8300);
    FAccess::FinishAction(*F.Driver, F.Body(Attacker), ELDCombatReject::None, true);
    TestEqual(TEXT("A released swing keeps the cadence spent"), Record.NextAttackAtMs, int64(9000));

    FLDBodyCombatState& Released = F.Body(Attacker);
    Released.Cues.bReleasedBasic = true;
    Released.Cues.ReleasedComboStep = 1;
    Released.Cues.ReleasedStartedAtMs = 8000;
    Released.Cues.ReleasedAtMs = 8300;
    Released.ReleasedSource = {ELDCombatSourceKind::Basic, NAME_None};
    FLDObservedPublicFacts Observed;
    FString Error;
    TestTrue(TEXT("The released basic is observable before its order ends"),
        F.Driver->AppendObservedAction(F.Actor(Attacker), 8300, Observed, Error)
        && Observed.ActionCue == ELDObservedActionCue::Attack);
    F.Driver->CancelNavAttack(Attacker.Victim.EntityId, FLDMoveIdentity());
    Observed = {};
    Error.Reset();
    const bool bObserved = F.Driver->AppendObservedAction(F.Actor(Attacker), 8300, Observed, Error);
    TestTrue(TEXT("Ending a released basic's order does not fault its observed action"), bObserved);
    TestTrue(TEXT("The cancelled recovery publishes no cast"),
        bObserved && Observed.ActionCue == ELDObservedActionCue::None && Observed.ActionAbility == 0);
    TestEqual(TEXT("Ending the order keeps the committed attack cadence"), Record.NextAttackAtMs, int64(9000));

    Released.Cues.ReleasedStartedAtMs = Released.Cues.ReleasedAtMs = 8400;
    Released.ReleasedSource = {ELDCombatSourceKind::Innate, NAME_None};
    F.Now(8450);
    F.Driver->CancelNavAttack(Attacker.Victim.EntityId, FLDMoveIdentity());
    Observed = {};
    Error.Reset();
    TestTrue(TEXT("Ending an order leaves a real innate cast visible"),
        F.Driver->AppendObservedAction(F.Actor(Attacker), 8450, Observed, Error)
        && Observed.ActionCue == ELDObservedActionCue::Cast && Observed.ActionAbility == 0);

    // A Direct request still queued (held behind an own windup) ends with a terminal receipt when the body's effects are
    // cancelled (a training reset), never silently.
    FLDCombatActionRequest Held;
    Held.Generation = 1;
    Held.Life = 1;
    Held.DirectSequence = 7;
    Held.Entry = ELDCombatEntry::W;
    Record.Pending.Add(Held);
    FAccess::CancelEntityEffects(*F.Driver, Attacker.Victim.EntityId);
    const FLDCombatDirectEntry* Closed = Record.Recent.FindByPredicate([](const FLDCombatDirectEntry& Entry)
        { return Entry.Request.DirectSequence == 7; });
    TestTrue(TEXT("A cancelled queued request leaves the queue with a Cancelled receipt"), Record.Pending.IsEmpty() && Closed
        && Closed->Receipt.Phase == ELDCombatPhase::Rejected && Closed->Receipt.Reject == ELDCombatReject::Cancelled);
    return true;
}

// #198 S08 脚底开锅: a fixed zone with three pulses at +0/+1/+2 s; each pulse deals its damage, adds one burn layer and slows
// 20% for 0.5 s (zone_slow DurationMs, no linger, no root).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildZonePulsesTest, "Lockdown.Rules.DemoBuildPrimitives.ZonePulses",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBuildZonePulsesTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoAbilityDefinition* Ability = nullptr;
    FString Error;
    if (!TestTrue(TEXT("S08 is approved"), F.Catalog->FindAbility(TEXT("active_quick_meeting"), Ability, Error) && Ability)) { return false; }
    const FLDDemoAbilityValues* Values = F.Catalog->FindValues(*Ability, 1, ELDSkillBranch::None);
    if (!TestNotNull(TEXT("S08 has its level-1 values"), Values)) { return false; }
    const auto Op = [Values](ELDDemoEffectOp Wanted) { return Values->Effects.FindByPredicate(
        [Wanted](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == Wanted; }); };
    const FLDDemoEffectDefinition* Zone = Op(ELDDemoEffectOp::Zone);
    const FLDDemoEffectDefinition* Slow = Op(ELDDemoEffectOp::ZoneSlow);
    const FLDDemoEffectDefinition* Burn = Op(ELDDemoEffectOp::ZoneBurn);
    if (!TestTrue(TEXT("S08 carries a zone, its slow and its burn"), Zone && Slow && Burn && Op(ELDDemoEffectOp::ZoneDamage)
        && !Op(ELDDemoEffectOp::Root)))
    { return false; }
    TestTrue(TEXT("Three pulses one second apart from the release, inside three seconds"), Zone->Count == 3 && Zone->IntervalMs == 1000
        && Zone->DelayMs == 0 && Zone->DurationMs == 3000);
    TestTrue(TEXT("Each check slows 20% for 0.5 s and burns one layer every second"), Slow->RatioBp == 2000 && Slow->IntervalMs == 1000
        && Slow->DurationMs == 500 && Burn->Count == 1 && Burn->IntervalMs == 1000);

    const FLDCombatBodyRef Caster = F.AddBody();
    FLDCombatSourceRef Source;
    Source.Kind = ELDCombatSourceKind::Learned;
    Source.DefinitionId = TEXT("active_quick_meeting");
    F.Now(5000);
    if (!TestTrue(FString::Printf(TEXT("The zone is released: %s"), *Error), FAccess::ReleaseMechanics(*F.Driver, F.Body(Caster), Source,
        *Values, FVector(0, 0, 0), FVector(300, 0, 0), Error) && FAccess::Zones(*F.Driver).Num() == 1))
    { return false; }
    const FLDCombatZone& Placed = FAccess::Zones(*F.Driver)[0];
    TestTrue(TEXT("The zone keeps the approved schedule from its release"), Placed.StartMs == 5000 && Placed.EndMs == 8000
        && Placed.Count == 3 && Placed.IntervalMs == 1000 && Placed.DelayMs == 0 && Placed.bDamage && Placed.CentreCm.X == 300);
    TestTrue(TEXT("Each slow check slows for the check's own duration, starting at the release"), Placed.bSlow && Placed.SlowBp == 2000
        && Placed.SlowIntervalMs == 1000 && Placed.SlowDurationMs == 500 && Placed.NextSlowAtMs == 5000);
    TestTrue(TEXT("The burn rides on every damage pulse (one element batch), with no separate burn checks"),
        Placed.PulseBurnStacks == 1 && Placed.BurnStacks == 0);
    TArray<int64> Pulses;
    for (int64 At = Placed.StartMs; At <= Placed.EndMs; ++At)
    {
        const int64 Next = LDCombatMechanics::NextPulseAtMs(Placed.StartMs, Placed.DelayMs, Placed.IntervalMs, Placed.Count, At);
        if (Next == At) { Pulses.Add(At); }
    }
    TestTrue(TEXT("Exactly three damage pulses: +0, +1 and +2 s, none at the end"),
        Pulses == TArray<int64>({5000, 6000, 7000}));
    TArray<int64> Checks;
    for (int64 At = Placed.NextSlowAtMs; At < Placed.EndMs; At += Placed.SlowIntervalMs) { Checks.Add(At); }
    TestTrue(TEXT("Exactly three slow checks on the pulse beats (the end is no check)"),
        Checks == TArray<int64>({5000, 6000, 7000}));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildEmpowerChargesTest, "Lockdown.Rules.DemoBuildPrimitives.EmpowerCharges",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBuildEmpowerChargesTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Attacker = F.AddBody(), Camp = F.AddBody(ELDVictimKind::CampMember);
    FLDBodyCombatState& Body = F.Body(Attacker);
    const FLDAttributeProjectionResult Base = LDAttributeProjection::Project(FLDAttributeBuildValues(1, {}), *F.Catalog);
    if (!TestTrue(TEXT("A level-1 projection"), Base.IsSuccess())) { return false; }
    Body.BuildProjection = Body.AttributeProjection = Base.Value.GetValue();
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Attacker.Victim.EntityId);
    Record.Build.Actives = {{TEXT("active_snark_bolt"), ELDCombatEntry::Q}, {TEXT("active_pants_down"), ELDCombatEntry::W},
        {TEXT("active_elbow"), ELDCombatEntry::E}};
    for (const TCHAR* Id : {TEXT("active_snark_bolt"), TEXT("active_pants_down"), TEXT("active_elbow")})
    {
        FLDCombatTrack& Track = Record.Tracks.AddDefaulted_GetRef();
        Track.IssuedCooldownId = FGuid::NewGuid();
        Track.Kind = ELDCombatSourceKind::Learned;
        Track.DefinitionId = Id;
        Track.ReadyAtMs = 6000;
    }
    // S17 左右开抽: three charges of +16 physical each, attack speed +25% while charges remain.
    const FGuid Release = FGuid::NewGuid();
    FLDCombatEmpower Armed;
    Armed.EffectId = Release;
    Armed.Source.Kind = ELDCombatSourceKind::Learned;
    Armed.Source.DefinitionId = TEXT("active_triple_combo");
    Armed.AmountP2 = 1600;
    Armed.ExpiresAtMs = 6000;
    Armed.Charges = 3;
    Armed.bChargeBonus = true;
    Body.Empowers.Add(Armed);
    FLDCombatTimedBonus Haste;
    Haste.EffectId = Release;
    Haste.SourceDefinition = Armed.Source.DefinitionId;
    Haste.Stats.Add({ELDDemoBonusStat::AttackSpeedBonusRatio, 2500, {}});
    Haste.ExpiresAtMs = 6000;
    Body.TimedBonuses.Add(Haste);
    FString Error;
    for (int32 Swing = 1; Swing <= 4; ++Swing)
    {
        FAccess::PendingHits(*F.Driver).Reset();
        FLDCombatAction Action;
        Action.Kind = ELDCombatActionKind::Basic;
        Action.Key.Origin = ELDCombatRequestOrigin::Nav;
        Action.Token = uint64(Swing);
        Action.Entry = ELDCombatEntry::Basic;
        Action.Source.Kind = ELDCombatSourceKind::Basic;
        Action.TargetBody = Camp;
        // The landing half only: release sight and observation need a Vision director this fixture does not build.
        if (!TestTrue(FString::Printf(TEXT("Swing %d lands: %s"), Swing, *Error),
            FAccess::LandBasic(*F.Driver, F.Actor(Attacker), Body, Action, Error)))
        { return false; }
        const TArray<FLDCombatHit>& Hits = FAccess::PendingHits(*F.Driver);
        const FLDCombatHit* Primary = Hits.FindByPredicate([](const FLDCombatHit& Row) { return Row.HitClass == ELDCombatHitClass::BasicPrimary; });
        if (!TestNotNull(TEXT("The swing's primary hit"), Primary)) { return false; }
        TestEqual(TEXT("A basic hits its one target only"), Hits.Num(), 1);
        if (Swing <= 3)
        {
            TestEqual(FString::Printf(TEXT("Charge %d adds its damage"), Swing), Primary->BaseP2, int64(1600));
            TestEqual(FString::Printf(TEXT("No empowered hit adds breach (%d)"), Swing), Primary->BreachStacks, 0);
            TestEqual(TEXT("The attack-speed bonus lasts while charges remain"),
                Body.TimedBonuses.ContainsByPredicate([&Release](const FLDCombatTimedBonus& Row) { return Row.EffectId == Release; }), Swing < 3);
        }
        else
        {
            TestTrue(TEXT("After three charges the basic is plain"), Primary->BaseP2 == 0 && Body.Empowers.IsEmpty());
        }
        TestFalse(TEXT("Without a held trigger a basic carries no lifesteal"), Primary->bLifesteal);
    }
    TestTrue(TEXT("Without a held trigger a landed basic refunds no cooldown"),
        Record.Tracks[0].ReadyAtMs == 6000 && Record.Tracks[1].ReadyAtMs == 6000 && Record.Tracks[2].ReadyAtMs == 6000);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildFullDebuffObservationTest, "Lockdown.Rules.DemoBuildPrimitives.FullDebuffObservation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBuildFullDebuffObservationTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Source = F.AddBody(), Target = F.AddBody();
    FLDBodyCombatState& Body = F.Body(Target);
    const FGuid From = Source.Victim.EntityId;
    const auto Control = [&From](int64 Until) { return FLDCombatRoot{FGuid::NewGuid(), From, Until}; };
    // Every public combat cue at once.
    Body.Roots.Add(Control(5000));
    const FGuid ShieldId = FGuid::NewGuid();
    Body.Shield = FLDCombatShield{ShieldId, From, 5000};
    Body.ShieldLayers.Add({ShieldId, 5000, 1000});
    Body.Resources.ShieldP2 = 1000;
    Body.Slows.Add({FGuid::NewGuid(), From, 3000, 5000});
    FLDCombatTimedBonus Boost;
    Boost.ExpiresAtMs = 5000;
    Body.TimedBonuses.Add(Boost);
    Body.SharedBreach.Stacks = 3;
    Body.SharedBreach.ExpiresAtMs = 5000;
    Body.Disarms.Add(Control(5000));
    Body.Stuns.Add(Control(5000));
    Body.Knockbacks.Add(Control(5000));
    Body.Silences.Add(Control(5000));
    TestTrue(TEXT("Five burn layers"), LDCombatKeywords::ApplyBurn(Body.Burn, Layer(From, 0), 5, 1000, Terms()));
    TArray<FLDObservedStatus> Statuses;
    F.Driver->AppendObservedStatuses(F.Actor(Target), 1000, Statuses);
    TestEqual(TEXT("Each public combat cue shows once"), Statuses.Num(), 10);
    const FLDObservedStatus* Exposed = FFixture::FindStatus(Statuses, ELDDemoStatusId::Exposed);
    const FLDObservedStatus* Burn = FFixture::FindStatus(Statuses, ELDDemoStatusId::Burn);
    TestTrue(TEXT("with the breach and burn stacks"), Exposed && Exposed->Stacks == 3 && Burn && Burn->Stacks == 5
        && FFixture::FindStatus(Statuses, ELDDemoStatusId::Silence));
    // The observation adds respawn protection to a contender's cues; all of them stay inside the published bound.
    Statuses.Add({uint8(ELDDemoStatusId::RespawnProtection), 1, 2000});
    FLDObservedUnitView Unit;
    Unit.Handle = FGuid::NewGuid();
    Unit.ObservationEpoch = Unit.StateRevision = 1;
    Unit.AuthorizedFieldMask = LDObservation::ContenderFields;
    Unit.Kind = ELDObservedUnitKind::Contender;
    Unit.ContenderId = FGuid::NewGuid();
    Unit.Level = 1;
    Unit.Health.CurrentP2 = Unit.Health.MaxP2 = 100000;
    Unit.Statuses = Statuses;
    FString Error;
    TestTrue(TEXT("A fully debuffed contender is still a valid observation"), LDObservation::ValidateUnit(Unit, Error));
    AddInfo(Error);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDExpandedDashCapsulesTest, "Lockdown.Rules.DemoSkillExpansion.DashCapsuleContact",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDExpandedDashCapsulesTest::RunTest(const FString& Parameters)
{
    TOptional<double> Contact;
    FString Error;
    const FVector A(0,0,88), B(300,0,88), Target(150,0,88);
    TestTrue(TEXT("Swept capsules contact before their centres coincide"),
        LDDashContactRules::FirstContact(A,B,Target,Target,80,96,Contact,Error)
        && Contact.IsSet() && FMath::IsNearlyEqual(Contact.GetValue(),70./300.,.000001));
    TestTrue(TEXT("Two moving bodies can cross between step endpoints"),
        LDDashContactRules::FirstContact(A,B,FVector(150,-200,88),FVector(150,200,88),80,96,Contact,Error) && Contact.IsSet());
    TestTrue(TEXT("Vertical separation is not a planar false hit"),
        LDDashContactRules::FirstContact(A,B,Target+FVector(0,0,300),Target+FVector(0,0,300),80,96,Contact,Error) && !Contact.IsSet());
    TestTrue(TEXT("Leaving an initial overlap is not a new collision"),
        LDDashContactRules::FirstContact(A,FVector(-300,0,88),FVector(70,0,88),FVector(70,0,88),80,96,Contact,Error) && !Contact.IsSet());
    TestTrue(TEXT("Entering from initial contact is a collision"),
        LDDashContactRules::FirstContact(A,B,FVector(80,0,88),FVector(80,0,88),80,96,Contact,Error)
        && Contact.IsSet() && Contact.GetValue()==0.);
    TestTrue(TEXT("A dash blocked without displacement cannot farm contacts"),
        LDDashContactRules::FirstContact(A,A,Target,A,80,96,Contact,Error) && !Contact.IsSet());
    TestFalse(TEXT("Invalid geometry is an explicit error"),
        LDDashContactRules::FirstContact(A,B,Target,Target,0,96,Contact,Error));
    TestFalse(TEXT("Invalid geometry has a diagnostic"),Error.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDExpandedMitigationTest, "Lockdown.Rules.DemoSkillExpansion.MitigationAndAttackSlow",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDExpandedMitigationTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this,Catalog)) { return false; }
    FLDDamageEvaluationInput Hit;
    Hit.Definition.Emplace(10000,0,0,ELDDemoDamageType::Physical);
    Hit.HitClass=ELDCombatHitClass::BasicPrimary;
    Hit.bCritical=false;
    Hit.TargetResistanceP2=0;
    Hit.TargetHPP2=100000;
    Hit.TargetShieldP2=2000;
    Hit.bTargetProtected=false;
    Hit.DeliveryScaleBp=4800;
    const auto Result=LDTactical::EvaluateDamage(Hit,*Catalog);
    if (!TestTrue(TEXT("Exact mitigation evaluates"),Result.IsSuccess())) { return false; }
    TestEqual(TEXT("The delivery scale applies to the mitigated amount"),Result.Value->DamageP2,int64(4800));
    TestEqual(TEXT("Shield absorbs only after mitigation"),Result.Value->HPLostP2,int64(2800));
    Hit.DeliveryScaleBp=-1;
    TestFalse(TEXT("A negative delivery share is refused"),LDTactical::EvaluateDamage(Hit,*Catalog).IsSuccess());

    // Eighty agility points past level 16 stay below the cap of 5 until a large temporary bonus is applied.
    FLDAttributeBuildValues Values(16,{FLDStatPointsValue(TEXT("stat_agility"),80)});
    const auto Build=LDAttributeProjection::Project(Values,*Catalog);
    if (!TestTrue(TEXT("The capped build projects"),Build.IsSuccess())) { return false; }
    FLDTemporaryAttributeTerms Terms;
    FLDDemoStatBonus Speed;
    Speed.Stat=ELDDemoBonusStat::AttackSpeedBonusRatio;
    Speed.Amount=60000;
    Terms.Bonuses.Add(Speed);
    Terms.AttackSlowBp=2500;
    const auto Slowed=LDAttributeProjection::ApplyTemporary(Build.Value.GetValue(),Terms,*Catalog);
    TestTrue(TEXT("An attack slow slows the capped attack speed, not the pre-cap sum"),
        Slowed.IsSuccess() && Slowed.Value->Final.AttackSpeed.Numerator==15 && Slowed.Value->Final.AttackSpeed.Denominator==4);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDExpandedDeliveryTest, "Lockdown.Rules.DemoSkillExpansion.PublicEffects",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDExpandedDeliveryTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const auto Source=F.AddBody();
    auto& Body=F.Body(Source);
    FString Error;
    for (const TCHAR* Id : {TEXT("active_cola_shake"),TEXT("active_calculus_drop"),TEXT("active_flyer_trap")})
    {
        const FLDDemoAbilityDefinition* Ability=nullptr;
        if (!TestTrue(TEXT("Approved delivery exists"),F.Catalog->FindAbility(Id,Ability,Error))) { return false; }
        auto Hit=FFixture::Hit(Source,Source,10000);
        Hit.Source.Kind=ELDCombatSourceKind::Learned; Hit.Source.DefinitionId=Id;
        Hit.CastLedger=MakeShared<FLDCombatCastLedger>();
        Hit.bDirectAbilityDamage=true;
        FLDCombatAction Action;
        Action.Direction=FVector(1,0,0); Action.TargetPoint=FVector(2000,0,0); Action.Key.DirectSequence=1;
        bool Handled=false;
        TestTrue(TEXT("Delivery is registered instead of immediate area damage"),
            FAccess::Delivery(*F.Driver,Body,Ability->Values,Ability->Target,Action,Hit,1000,Handled,Error) && Handled);
    }
    TestTrue(TEXT("Channel is an ongoing action cue"),ALDCombatDirector::CueFactsOf(Body).bActing);
    TArray<FLDObservedProjectileFact> Facts;
    TestTrue(TEXT("Telegraphs and channel export public geometry"),F.Driver->ReadObservedProjectiles(Facts,Error));
    TestEqual(TEXT("Three distinct visible effects"),Facts.Num(),3);
    TestTrue(TEXT("The brick telegraph exposes its outer and full-damage radii"),
        Facts.ContainsByPredicate([](const auto& Fact) { return Fact.Look==ELDObservedProjectileLook::BookShadow
            && Fact.RadiusCm==200 && Fact.InnerRadiusCm==80 && Fact.PositionCm.X==650; }));
    auto* Brick=FAccess::Ground(*F.Driver).FindByPredicate([](const auto& Ground)
        { return Ground.Origin==ELDCombatGroundOrigin::Impact; });
    if (!TestNotNull(TEXT("The brick ground effect exists"),Brick)) { return false; }
    Brick->Origin=ELDCombatGroundOrigin::Echo;
    Facts.Reset();
    TestTrue(TEXT("The brick echo retains its own recognizable outline"),
        F.Driver->ReadObservedProjectiles(Facts,Error)
        && Facts.ContainsByPredicate([](const auto& Fact) { return Fact.Look==ELDObservedProjectileLook::BookShadow
            && Fact.RadiusCm==200 && Fact.InnerRadiusCm==80 && Fact.PositionCm.X==650; }));
    Brick->Origin=ELDCombatGroundOrigin::Impact;
    FAccess::CancelChannel(*F.Driver,Body);
    TestFalse(TEXT("Cancelling the channel ends it"),Body.ChannelEffectId.IsValid());
    Body.bPendingDeath=true;
    Facts.Reset();
    TestTrue(TEXT("Released ground effects survive normal source death"),F.Driver->ReadObservedProjectiles(Facts,Error));
    TestEqual(TEXT("Only the two independent ground effects remain visible"),Facts.Num(),2);
    FAccess::CancelEntityEffects(*F.Driver,Source.Victim.EntityId);
    TestTrue(TEXT("Departure cancels those independent effects"),FAccess::Ground(*F.Driver).IsEmpty());
    return true;
}

// C-12: a ground impact in its windup shows the landing it will strike, from the first frame, under the key its ground
// effect keeps; the release lands there whatever point it is handed; an interrupted windup shows nothing.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGroundWarningFromWindupTest, "Lockdown.Rules.DemoSkillExpansion.GroundWarningFromWindup",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGroundWarningFromWindupTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const auto Source=F.AddBody();
    auto& Body=F.Body(Source);
    FString Error;
    const FLDDemoAbilityDefinition* Ability=nullptr;
    if (!TestTrue(TEXT("The brick exists"),F.Catalog->FindAbility(TEXT("active_calculus_drop"),Ability,Error))) { return false; }
    F.Now(1000);
    FLDCombatAction Action;
    Action.Kind=ELDCombatActionKind::Ability;
    Action.Source.Kind=ELDCombatSourceKind::Learned; Action.Source.DefinitionId=TEXT("active_calculus_drop");
    Action.Direction=FVector(1,0,0); Action.TargetPoint=FVector(2000,0,0); Action.Key.DirectSequence=1;
    Action.StartedAtMs=1000; Action.ReleaseAtMs=1250;
    FLDCombatLandingPreview& Landing=Action.Landing.Emplace();
    Landing.CentreCm=FVector(500,100,0); Landing.RadiusCm=200; Landing.InnerRadiusCm=80; Landing.ImpactAtMs=1800;
    Landing.ObservedKey=FGuid::NewGuid();
    Body.Action=Action;
    TArray<FLDObservedProjectileFact> Facts;
    TestTrue(TEXT("The windup is observable"),F.Driver->ReadObservedProjectiles(Facts,Error));
    TestTrue(TEXT("Its landing shows from the first frame with the full warning and the release's radii"),Facts.Num()==1
        && Facts[0].Key==Landing.ObservedKey && Facts[0].Look==ELDObservedProjectileLook::BookShadow && Facts[0].PositionCm.X==500
        && Facts[0].PositionCm.Y==100 && Facts[0].RadiusCm==200 && Facts[0].InnerRadiusCm==80 && Facts[0].WarningRemainingMs==800);
    Body.Action.Reset();
    Facts.Reset();
    TestTrue(TEXT("An interrupted windup shows nothing"),F.Driver->ReadObservedProjectiles(Facts,Error) && Facts.IsEmpty());
    F.Now(1250);
    auto Hit=FFixture::Hit(Source,Source,10000);
    Hit.Source=Action.Source;
    Hit.CastLedger=MakeShared<FLDCombatCastLedger>();
    Hit.bDirectAbilityDamage=true;
    bool Handled=false;
    TestTrue(TEXT("The release delivers its impact"),
        FAccess::Delivery(*F.Driver,Body,Ability->Values,Ability->Target,Action,Hit,1250,Handled,Error) && Handled);
    const auto* Brick=FAccess::Ground(*F.Driver).FindByPredicate([](const auto& Ground) { return Ground.Origin==ELDCombatGroundOrigin::Impact; });
    if (!TestNotNull(TEXT("The brick lands"),Brick)) { return false; }
    TestTrue(TEXT("It lands on the previewed landing under the same key"), Brick->CentreCm.X==500 && Brick->CentreCm.Y==100
        && Brick->ObservedKey==Landing.ObservedKey);
    Facts.Reset();
    TestTrue(TEXT("The observer keeps one handle across the release"),F.Driver->ReadObservedProjectiles(Facts,Error)
        && Facts.Num()==1 && Facts[0].Key==Landing.ObservedKey && Facts[0].WarningRemainingMs==550);
    return true;
}

// C-12: a learned unit skill in its windup locks only its target, never its caster or a bystander, until it releases.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDIncomingLockTest, "Lockdown.Rules.DemoSkillExpansion.IncomingLock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDIncomingLockTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const auto Caster=F.AddBody(), Target=F.AddBody(), Bystander=F.AddBody();
    FString Error;
    const FLDDemoAbilityDefinition* Zap=nullptr;
    if (!TestTrue(TEXT("The zap exists"),F.Catalog->FindAbility(TEXT("active_zap"),Zap,Error))) { return false; }
    F.Now(1000);
    FLDCombatAction Action;
    Action.Kind=ELDCombatActionKind::Ability;
    Action.Source.Kind=ELDCombatSourceKind::Learned; Action.Source.DefinitionId=TEXT("active_zap");
    Action.Target.Kind=ELDCombatTargetKind::Unit;
    Action.TargetBody=Target;
    Action.StartedAtMs=1000; Action.ReleaseAtMs=1250;
    F.Body(Caster).Action=Action;
    TArray<FLDCombatIncomingLock> Locks;
    TestTrue(TEXT("The target reads its lock"),F.Driver->ReadIncomingLocks(Target.Victim.EntityId,Locks,Error) && Locks.Num()==1
        && Locks[0].SourceEntity==Caster.Victim.EntityId && Locks[0].RemainingMs==250 && Locks[0].Ability==Zap->NativeId);
    TestTrue(TEXT("Nobody else is locked"),F.Driver->ReadIncomingLocks(Bystander.Victim.EntityId,Locks,Error) && Locks.IsEmpty()
        && F.Driver->ReadIncomingLocks(Caster.Victim.EntityId,Locks,Error) && Locks.IsEmpty());
    F.Now(1250);
    TestTrue(TEXT("A windup at its release locks nothing more"),F.Driver->ReadIncomingLocks(Target.Victim.EntityId,Locks,Error) && Locks.IsEmpty());
    F.Now(1100);
    F.Body(Caster).Action.Reset();
    TestTrue(TEXT("An abandoned windup locks nothing"),F.Driver->ReadIncomingLocks(Target.Victim.EntityId,Locks,Error) && Locks.IsEmpty());
    return true;
}

// Every flight a contender can throw has a public look: A05's flying basic (an unnamed basic source) and N3 used to stop
// the match when the observation step met them.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDFlightLookTest, "Lockdown.Rules.DemoSkillExpansion.FlightLooks",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDFlightLookTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const auto Source=F.AddBody();
    const auto Fly=[&](ELDCombatSourceKind Kind, const TCHAR* Definition)
    {
        FLDCombatProjectile Flight;
        Flight.EffectId=FGuid::NewGuid();
        Flight.FlightId=FGuid::NewGuid();
        Flight.SourceBody=Source;
        Flight.SourceEntity=Source.Victim.EntityId;
        Flight.Source.Kind=Kind;
        Flight.Source.DefinitionId=Definition ? FName(Definition) : NAME_None;
        Flight.OriginCm=FVector::ZeroVector;
        Flight.Direction=FVector(1,0,0);
        Flight.SpeedCmPerSec=1800;
        Flight.RangeCm=600;
        Flight.RadiusCm=55;
        FAccess::Projectiles(*F.Driver).Add(Flight);
        return Flight.FlightId;
    };
    const FGuid Basic=Fly(ELDCombatSourceKind::Basic,nullptr);
    const FGuid Takeout=Fly(ELDCombatSourceKind::Learned,TEXT("active_stale_takeout"));
    const FGuid Shoe=Fly(ELDCombatSourceKind::Learned,TEXT("active_snark_bolt"));
    TArray<FLDObservedProjectileFact> Facts;
    FString Error;
    if (!TestTrue(TEXT("Every contender flight is observable: ")+Error,F.Driver->ReadObservedProjectiles(Facts,Error))) { return false; }
    const auto LookOf=[&Facts](const FGuid& Key)
    {
        const FLDObservedProjectileFact* Fact=Facts.FindByPredicate([&Key](const auto& One) { return One.Key==Key; });
        return Fact ? Fact->Look : ELDObservedProjectileLook(0);
    };
    TestEqual(TEXT("A05's flying basic is drawn as a chalk throw"),LookOf(Basic),ELDObservedProjectileLook::Chalk);
    TestEqual(TEXT("N3 shares the rot sock look with S21"),LookOf(Takeout),ELDObservedProjectileLook::Sock);
    TestEqual(TEXT("S06 keeps its chalk look"),LookOf(Shoe),ELDObservedProjectileLook::Chalk);
    Fly(ELDCombatSourceKind::Learned,TEXT("active_elbow"));
    TestFalse(TEXT("A skill that never flies still has no projectile look"),F.Driver->ReadObservedProjectiles(Facts,Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDExpandedCatalogTest, "Lockdown.Rules.DemoSkillExpansion.CatalogGrowthBounds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDExpandedCatalogTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this,Catalog)) { return false; }
    for (const auto& Ability : Catalog->Get().Abilities)
    {
        const FLDDemoAbilityValues* First=Catalog->FindValues(Ability,1, ELDSkillBranch::None);
        if (!TestNotNull(*FString::Printf(TEXT("%s has its level-1 values"),*Ability.Id),First)) { continue; }
        for (const uint8 Level : {uint8(5),uint8(10),uint8(13),uint8(16)})
        {
            const FLDDemoAbilityValues* Grown=Catalog->FindValues(Ability,Level, ELDSkillBranch::None);
            bool bBounded=Grown && Grown->MomentumCostP2==First->MomentumCostP2 && Grown->CooldownMs==First->CooldownMs
                && Grown->Effects.Num()==First->Effects.Num();
            for (int32 Index=0; bBounded && Index<First->Effects.Num(); ++Index)
            {
                bBounded=Grown->Effects[Index].BaseP2>=First->Effects[Index].BaseP2
                    && Grown->Effects[Index].DurationMs==First->Effects[Index].DurationMs
                    && Grown->Effects[Index].RatioBp==First->Effects[Index].RatioBp;
            }
            TestTrue(*FString::Printf(TEXT("%s at level %u grows its amounts only, never momentum, cooldown, ratios or durations"),
                *Ability.Id,uint32(Level)),bBounded);
        }
    }
    return true;
}

// #198 elements (docs/systems/COMBAT_AND_GROWTH.md "水火电与反应"): the reaction table, R, the S16 record and the S21 cut.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoElementRulesTest, "Lockdown.Rules.DemoElements.Rules",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoElementRulesTest::RunTest(const FString& Parameters)
{
    using namespace LDCombatElements;
    using E = ELDCombatElement;
    using R = ELDCombatReaction;
    TestTrue(TEXT("Fire and water fog either way"), ReactionOf(E::Fire, E::Water) == R::Fog && ReactionOf(E::Water, E::Fire) == R::Fog);
    TestTrue(TEXT("Water and shock conduct"), ReactionOf(E::Water, E::Shock) == R::Conduct && ReactionOf(E::Shock, E::Water) == R::Conduct);
    TestTrue(TEXT("Fire and shock overload"), ReactionOf(E::Fire, E::Shock) == R::Overload && ReactionOf(E::Shock, E::Fire) == R::Overload);
    TestTrue(TEXT("The same element or none never reacts"), ReactionOf(E::Water, E::Water) == R::None && ReactionOf(E::None, E::Fire) == R::None);
    FLDElementTerms Terms;
    Terms.ReactionBaseP2 = 2000;
    Terms.ReactionPerLevelP2 = 100;
    Terms.ReactionAPRatioBp = 2000;
    TestEqual(TEXT("R at level 1 without AP is 20"), ReactionDamageP2(1, 0, Terms), int64(2000));
    TestEqual(TEXT("R = 20 + (L-1) + 0.2 AP, never scaled by G"), ReactionDamageP2(6, 5000, Terms), int64(2000 + 500 + 1000));
    TestEqual(TEXT("The S16 record grows by the cut"), BraceRecordP2(2000, 1500, 10000), int64(3500));
    TestEqual(TEXT("and stops at its cap"), BraceRecordP2(9000, 5000, 10000), int64(10000));
    FLDCombatBrace Brace;
    Brace.BaseP2 = 5000;
    Brace.RecordRatioBp = 6000;
    Brace.RecordedP2 = 10000;
    TestEqual(TEXT("The answer is 50 + 60% of the record"), BraceAnswerP2(Brace), int64(11000));
    FLDCombatElementMark Rot;
    Rot.Kind = E::Rot;
    Rot.HealCutBp = 2500;
    Rot.ExpiresAtMs = 4000;
    TestEqual(TEXT("A rot cuts a new heal or shield by 25%"), AfterRotP2(10000, Rot, 2000), int64(7500));
    TestEqual(TEXT("and nothing after it ends"), AfterRotP2(10000, Rot, 4000), int64(10000));
    FLDCombatHit Hit;
    Hit.HitClass = ELDCombatHitClass::Ability;
    Hit.bDirectAbilityDamage = true;
    TestTrue(TEXT("An active's own damage is skill-direct"), CategoryOf(Hit) == ELDCombatHitCategory::SkillDirect);
    Hit.bStatusSettle = true;
    TestTrue(TEXT("Reaction, shock and settle damage is status damage"), CategoryOf(Hit) == ELDCombatHitCategory::StatusSettle);
    return true;
}

// #198: one element slot per target; wet refreshes; a new fire on wet fogs (R plus the fire's whole budget at once); a new
// water on fire settles the held layers to their own applier. One fog per owner; its 0 s pulse wets the element-free bodies
// inside before the batch that made it continues (spec §11.1), the next one a second later.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoElementFogTest, "Lockdown.Rules.DemoElements.FogAndSlot",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoElementFogTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef A = F.AddBody(), B = F.AddBody(), Target = F.AddBody(), Second = F.AddBody(), Third = F.AddBody();
    // Every body stands outside the others' 2.5 m fog.
    F.Place(A, -600, -600);
    F.Place(B, 600, -600);
    F.Place(Target, -600, 600);
    F.Place(Second, 600, 600);
    F.Place(Third, 0, 0);
    FLDBodyCombatState& Body = F.Body(Target);
    FString Error;
    FLDCombatHit Wet = FFixture::Hit(A, Target, 0);
    Wet.NativeElements = LDCombatElements::Bit(ELDCombatElement::Water);
    if (!TestTrue(FString::Printf(TEXT("A wet hit: %s"), *Error), F.Apply(Wet, Error))) { return false; }
    TestTrue(TEXT("The target is wet for four seconds with its slow"), Body.ElementMark.Kind == ELDCombatElement::Water
        && Body.ElementMark.ExpiresAtMs == 5000 && Body.Slows.Num() == 1 && Body.Slows[0].RatioBp == 1500);
    TArray<FLDObservedStatus> Statuses;
    FAccess::KeywordStatuses(*F.Driver, Body, 1000, Statuses);
    TestNotNull(TEXT("Observers see wet"), FFixture::FindStatus(Statuses, ELDDemoStatusId::Wet));
    F.Now(1500);
    TestTrue(TEXT("Wet again refreshes it and keeps one slow"), F.Apply(Wet, Error) && Body.ElementMark.ExpiresAtMs == 5500
        && Body.Slows.Num() == 1);
    FLDCombatHit Fire = FFixture::Hit(B, Target, 0);
    Fire.BurnStacks = 1;
    TestTrue(FString::Printf(TEXT("A fire hit on wet: %s"), *Error), F.Apply(Fire, Error));
    const TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    TestTrue(TEXT("Fog consumes both elements; its 0 s pulse wets the element-free target again as B's fog, with one new slow"),
        Body.ElementMark.Kind == ELDCombatElement::Water && Body.ElementMark.Applier.SourceEntity == B.Victim.EntityId
        && Body.ElementMark.ExpiresAtMs == 5500 && Body.Slows.Num() == 1 && Body.Burn.Layers.IsEmpty());
    TestTrue(TEXT("The new fire's whole budget (six ticks of 2.25) settles at once as B's fire, then R = 30 from B"),
        Pending.Num() == 2 && Pending[0].bBurnTick && Pending[0].BaseP2 == 1350 && Pending[0].SourceEntity == B.Victim.EntityId
        && Pending[1].bStatusSettle && !Pending[1].bBurnTick && Pending[1].BaseP2 == 3000 && Pending[1].SourceEntity == B.Victim.EntityId
        && Pending[1].Target == Target);
    TestTrue(TEXT("B owns one fog, its next pulse one second later, and the reaction is reported with B as trigger"),
        FAccess::Fogs(*F.Driver).Num() == 1 && FAccess::Fogs(*F.Driver)[0].Owner.SourceEntity == B.Victim.EntityId
        && FAccess::Fogs(*F.Driver)[0].NextPulseMs == 2500 && FAccess::Reactions(*F.Driver).Num() == 1
        && FAccess::Reactions(*F.Driver)[0].Kind == ELDCombatReaction::Fog
        && FAccess::Reactions(*F.Driver)[0].TriggerEntity == B.Victim.EntityId);
    TestTrue(TEXT("The settles land"), F.Flush(Error) && Body.Resources.HpP2 == 100000 - 4350);

    FLDBodyCombatState& Other = F.Body(Second);
    FLDCombatHit TwoLayers = FFixture::Hit(A, Second, 0);
    TwoLayers.BurnStacks = 2;
    TestTrue(TEXT("Two fire layers of A"), F.Apply(TwoLayers, Error) && Other.Burn.Layers.Num() == 2);
    F.Now(2000);
    FLDCombatHit Water = FFixture::Hit(B, Second, 0);
    Water.NativeElements = LDCombatElements::Bit(ELDCombatElement::Water);
    TestTrue(FString::Printf(TEXT("Water on fire: %s"), *Error), F.Apply(Water, Error));
    TestTrue(TEXT("A's held layers settle their remaining six ticks each to A; B's R follows; the new fog wets the target"),
        Pending.Num() == 2 && Pending[0].SourceEntity == A.Victim.EntityId && Pending[0].BaseP2 == 2700 && Pending[0].bBurnTick
        && Pending[1].SourceEntity == B.Victim.EntityId && Pending[1].BaseP2 == 3000
        && Other.Burn.Layers.IsEmpty() && Other.ElementMark.Kind == ELDCombatElement::Water);
    TestEqual(TEXT("B's newer fog replaced its first one"), FAccess::Fogs(*F.Driver).Num(), 1);
    TestTrue(TEXT("The settles land"), F.Flush(Error));

    FLDBodyCombatState& Free = F.Body(Third);
    FLDCombatHit Zap = FFixture::Hit(A, Third, 0);
    Zap.NativeElements = LDCombatElements::Bit(ELDCombatElement::Shock);
    TestTrue(TEXT("Shock on an element-free target marks it"), F.Apply(Zap, Error)
        && Free.ElementMark.Kind == ELDCombatElement::Shock && Free.ElementMark.ExpiresAtMs == 6000);
    FAccess::CancelEntityEffects(*F.Driver, A.Victim.EntityId);
    TestTrue(TEXT("A leaving applier's mark ends with it"), Free.ElementMark.Kind == ELDCombatElement::None);
    return true;
}

// S09 3A2 and S10 3A1 carry two elements of their own: both apply as one batch in the fixed order, so the second
// reacts with the first on an element-free target.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoElementDualNativeTest, "Lockdown.Rules.DemoElements.DualNative",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoElementDualNativeTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef A = F.AddBody(), Hosed = F.AddBody(), Zapped = F.AddBody();
    F.Place(A, -600, -600);
    F.Place(Hosed, 600, -600);
    F.Place(Zapped, -600, 600);
    FString Error;
    FLDCombatHit WetShock = FFixture::Hit(A, Hosed, 0);
    WetShock.NativeElements = LDCombatElements::Bit(ELDCombatElement::Water) | LDCombatElements::Bit(ELDCombatElement::Shock);
    if (!TestTrue(FString::Printf(TEXT("A water and shock hit: %s"), *Error), F.Apply(WetShock, Error))) { return false; }
    TestTrue(TEXT("Water then shock conducts"), FAccess::Reactions(*F.Driver).Num() == 1
        && FAccess::Reactions(*F.Driver)[0].Kind == ELDCombatReaction::Conduct);
    FLDCombatHit ShockFire = FFixture::Hit(A, Zapped, 0);
    ShockFire.BurnStacks = 1;
    ShockFire.NativeElements = LDCombatElements::Bit(ELDCombatElement::Shock);
    if (!TestTrue(FString::Printf(TEXT("A shock hit with a burn layer: %s"), *Error), F.Apply(ShockFire, Error))) { return false; }
    TestTrue(TEXT("Fire then shock overloads"), FAccess::Reactions(*F.Driver).Num() == 2
        && FAccess::Reactions(*F.Driver)[1].Kind == ELDCombatReaction::Overload);
    return true;
}

// #198 S16 顶着揍 (AI spec §9.1): 20% of hostile damage after resistance is cut and recorded up to the cap; its own damage is
// not; a dying stance ends without its answer.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoElementBraceTest, "Lockdown.Rules.DemoElements.Brace",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoElementBraceTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef A = F.AddBody(), Target = F.AddBody(ELDVictimKind::Contender, 10000000);
    FLDBodyCombatState& Body = F.Body(Target);
    FString Error;
    FLDDemoEffectDefinition Brace;
    Brace.Opcode = uint8(ELDDemoEffectOp::Brace);
    Brace.DurationMs = 3000;
    Brace.RatioBp = 2000;
    Brace.LimitP2 = 10000;
    Brace.RadiusCm.Numerator = 300;
    Brace.BaseP2 = 5000;
    Brace.SecondaryRatioBp = 6000;
    if (!TestTrue(FString::Printf(TEXT("The stance starts: %s"), *Error), FAccess::ReleaseBrace(*F.Driver, Body, Brace, 1000, Error)))
    { return false; }
    TArray<FLDObservedStatus> Statuses;
    FAccess::KeywordStatuses(*F.Driver, Body, 1000, Statuses);
    const FLDObservedStatus* Shown = FFixture::FindStatus(Statuses, ELDDemoStatusId::Braced);
    TestTrue(TEXT("Observers see the stance and its end"), Shown && Shown->ExpiresAtServerMs == 4000);
    TestTrue(TEXT("A hostile 100 lands as 80 and records the 20 cut"), F.Apply(FFixture::Hit(A, Target, 10000), Error)
        && Body.Resources.HpP2 == 10000000 - 8000 && Body.Brace.RecordedP2 == 2000);
    TestTrue(TEXT("Its own damage is neither cut nor recorded"), F.Apply(FFixture::Hit(Target, Target, 10000), Error)
        && Body.Resources.HpP2 == 10000000 - 18000 && Body.Brace.RecordedP2 == 2000);
    TestTrue(TEXT("The record stops at its cap"), F.Apply(FFixture::Hit(A, Target, 500000), Error) && Body.Brace.RecordedP2 == 10000);
    TestEqual(TEXT("Its answer would be 50 + 60% of the record"), LDCombatElements::BraceAnswerP2(Body.Brace), int64(11000));
    F.Now(4500);
    Body.bPendingDeath = true;
    TestTrue(TEXT("A dying stance ends without its answer"), FAccess::AdvanceElements(*F.Driver, 4500, Error)
        && !Body.Brace.EffectId.IsValid() && FAccess::PendingHits(*F.Driver).IsEmpty());
    Body.bPendingDeath = false;
    return true;
}

// #198 B base components (docs/systems/COMBAT_AND_GROWTH.md, "基础构件"): the projection terms, the merged empowered basic,
// B12's dash completion, the B02 ledger and the component element gate, over the approved component catalog.
namespace LDBuildPrimitivesTests
{
// One installed card of a test build: its definition, place (a learned skill for a skill card) and Y25's element.
struct FCard
{
    const TCHAR* Id = nullptr;
    ELDCardTargetKind Target = ELDCardTargetKind::Body;
    FName Active;
    ELDDemoElement Element = ELDDemoElement::None;
    uint8 Tier = 1;
};

FLDAttributeProjectionResult ProjectCards(const FLDDemoContentSnapshot& Catalog, uint8 Level, const TArray<FCard>& Rows)
{
    FLDAttributeBuildValues Values(Level, {});
    uint16 Serial = 0;
    for (const FCard& Row : Rows)
    {
        FLDInstalledCardValue& Installed = Values.Cards.AddDefaulted_GetRef();
        Installed.CardId = FName(Row.Id);
        Installed.Serial = ++Serial;
        Installed.TargetKind = Row.Target;
        Installed.Active = Row.Active;
        Installed.Element = Row.Element;
        Installed.Tier = Row.Tier;
    }
    return LDAttributeProjection::Project(Values, Catalog);
}

// Installs a projection with Rows on a fixture contender at Level (its record's level is what G reads).
bool InstallCards(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Ref, uint8 Level, const TArray<FCard>& Rows)
{
    const FLDAttributeProjectionResult Result = ProjectCards(*F.Catalog, Level, Rows);
    if (!Result.IsSuccess())
    {
        Test.AddError(FString::Printf(TEXT("Card projection: %s: %s"), *Result.Error.Field, *Result.Error.Message));
        return false;
    }
    FLDBodyCombatState& Body = F.Body(Ref);
    Body.BuildProjection = Body.AttributeProjection = Result.Value.GetValue();
    FAccess::Records(*F.Driver).FindChecked(Ref.Victim.EntityId).Build.Level = Level;
    return true;
}

bool SameRational(const FLDDemoRational& Value, int64 Numerator, int64 Denominator = 1)
{
    return Value.Denominator > 0 && Value.Numerator * Denominator == Numerator * Value.Denominator;
}

FLDCombatSourceRef SourceOf(ELDCombatSourceKind Kind, const TCHAR* Id)
{
    FLDCombatSourceRef Out;
    Out.Kind = Kind;
    Out.DefinitionId = FName(Id);
    return Out;
}

// The card triggers of a contender's current build version (0 before its first fact).
int64 Triggers(const FFixture& F, const FLDCombatBodyRef& Ref)
{
    const TArray<FLDBlueprintVersion>* Versions = F.Driver->GetBuildLedger().Find(Ref.Victim.EntityId);
    return Versions && !Versions->IsEmpty() ? Versions->Last().Facts[int32(ELDBlueprintFact::Triggers)].Value : 0;
}

FLDCombatAction BasicAt(const FLDCombatBodyRef& Target, uint64 Token)
{
    FLDCombatAction Action;
    Action.Kind = ELDCombatActionKind::Basic;
    Action.Key.Origin = ELDCombatRequestOrigin::Nav;
    Action.Token = Token;
    Action.Entry = ELDCombatEntry::Basic;
    Action.Source.Kind = ELDCombatSourceKind::Basic;
    Action.TargetBody = Target;
    return Action;
}
}

#endif
namespace LDBuildPrimitivesTests
{
bool ActiveTerms(FAutomationTestBase& Test, FFixture& F, const TCHAR* Active, FLDCombatActiveTerms& Out)
{
    const FLDDemoAbilityDefinition* Ability = nullptr;
    FString Error;
    if (!F.Catalog->FindAbility(Active, Ability, Error) || !Ability) { Test.AddError(FString(TEXT("Missing active ")) + Active); return false; }
    const FLDDemoAbilityValues* Values = F.Catalog->FindValues(*Ability, 1, ELDSkillBranch::None);
    if (!Values) { Test.AddError(TEXT("Missing level-1 values")); return false; }
    Out = FLDCombatActiveTerms();
    Out.Target = Ability->Target;
    Out.Values = *Values;
    Out.WindupMs = Ability->WindupMs;
    return true;
}

const FLDDemoEffectDefinition* FindEffect(const FLDDemoAbilityValues& Values, ELDDemoEffectOp Op)
{
    return Values.Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == Op; });
}
}

#if WITH_DEV_AUTOMATION_TESTS
// ---- #198 H combat event correctness (review R03-R05, R07-R11, S20 teammates, C01 windows). Every case starts from the
// production release, delivery, zone, projectile, basic, burn or workshop entry; nothing hand-builds the event under test.
namespace LDBuildPrimitivesTests
{
// One release of Active by Caster as Combat builds it: its catalog terms compiled with the caster's mods, then the payload.
bool Released(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Caster, const TCHAR* Active, FLDCombatActiveTerms& Terms,
    FLDCombatHit& Payload)
{
    FString Error;
    if (!ActiveTerms(Test, F, Active, Terms)) { return false; }
    const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, Active);
    if (!FAccess::Compile(*F.Driver, F.Body(Caster).AttributeProjection, Source, Terms, Error)
        || !FAccess::BuildPayload(*F.Driver, F.Body(Caster), Source, Terms, F.Foot(Caster), Payload, Error))
    {
        Test.AddError(FString::Printf(TEXT("Release of %s: %s"), Active, *Error));
        return false;
    }
    return true;
}

// The standard unit delivery of a released payload onto Target.
bool DeliverOnUnit(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Caster, const FLDCombatActiveTerms& Terms,
    const FLDCombatHit& Payload, const FLDCombatBodyRef& Target)
{
    FLDCombatAction Action;
    Action.Kind = ELDCombatActionKind::Ability;
    Action.TargetBody = Target;
    FString Error;
    if (!FAccess::DeliverPayload(*F.Driver, F.Actor(Caster), F.Body(Caster), Terms, Action, Payload, Target, F.Foot(Target),
        F.Foot(Caster), F.Mode->GetAuthorityNowMs(), Error))
    {
        Test.AddError(TEXT("Unit delivery: ") + Error);
        return false;
    }
    return true;
}

// One landed primary basic of Holder on Target through LandBasic.
bool Basic(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Holder, const FLDCombatBodyRef& Target)
{
    FString Error;
    if (!FAccess::LandBasic(*F.Driver, F.Actor(Holder), F.Body(Holder), BasicAt(Target, 1), Error))
    {
        Test.AddError(TEXT("Basic: ") + Error);
        return false;
    }
    return true;
}

bool Drain(FAutomationTestBase& Test, FFixture& F)
{
    FString Error;
    if (!FAccess::ApplyPendingHits(*F.Driver, F.Mode->GetAuthorityNowMs(), Error)) { Test.AddError(TEXT("Effects: ") + Error); return false; }
    return true;
}

// The one queued hit taken out and applied alone, leaving what it queued.
bool ApplyFirst(FAutomationTestBase& Test, FFixture& F)
{
    TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    if (Pending.IsEmpty()) { Test.AddError(TEXT("No queued hit")); return false; }
    const FLDCombatHit First = Pending[0];
    Pending.Reset();
    FString Error;
    if (!F.Apply(First, Error)) { Test.AddError(TEXT("Hit: ") + Error); return false; }
    return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatEventAttributeMarginalTest, "Lockdown.Rules.Combat.Events.AttributeMarginal",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatEventAttributeMarginalTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    for (const uint8 Level : {uint8(3), uint8(6), uint8(10), uint8(16)})
    {
        FFixture F;
        if (!F.Init(*this)) { return false; }
        constexpr int64 HP = 10000000;
        const FLDCombatBodyRef Caster = F.AddBody(), Target = F.AddBody(ELDVictimKind::Contender, HP);
        const FLDAttributeProjectionResult TargetStats = LDAttributeProjection::Project(FLDAttributeBuildValues(Level, {}), *F.Catalog);
        if (!TestTrue(TEXT("The same-level unallocated target projects"), TargetStats.IsSuccess())) { return false; }
        F.Body(Target).BuildProjection = F.Body(Target).AttributeProjection = TargetStats.Value.GetValue();
        const FLDDemoAbilityDefinition* Ability = nullptr;
        FString Error;
        if (!F.Catalog->FindAbility(TEXT("active_snark_bolt"), Ability, Error) || !Ability)
        { AddError(TEXT("S06 lookup: ") + Error); return false; }
        const FLDDemoAbilityValues* Values = F.Catalog->FindValues(*Ability, Level, ELDSkillBranch::None);
        if (!TestNotNull(TEXT("S06 has level-grown values"), Values)) { return false; }
        int64 SkillLoss[2] = {}, BasicLoss[2] = {};
        for (int32 Variant = 0; Variant < 2; ++Variant)
        {
            const int32 Budget = 3 * Level;
            TArray<FLDStatPointsValue> Points = {FLDStatPointsValue(TEXT("stat_brains"), Budget - Variant)};
            if (Variant) { Points.Emplace(TEXT("stat_strength"), 1); }
            const FLDAttributeProjectionResult Projected = LDAttributeProjection::Project(
                FLDAttributeBuildValues(Level, MoveTemp(Points)), *F.Catalog);
            if (!TestTrue(TEXT("Equal-budget source attributes project"), Projected.IsSuccess())) { return false; }
            FLDBodyCombatState& Body = F.Body(Caster);
            Body.BuildProjection = Body.AttributeProjection = Projected.Value.GetValue();
            FAccess::Records(*F.Driver).FindChecked(Caster.Victim.EntityId).Build.Level = Level;
            const FLDProjectedAttributes Stats = Body.AttributeProjection.Final;
            FLDCombatActiveTerms Terms;
            Terms.Target = Ability->Target;
            Terms.Values = *Values;
            Terms.WindupMs = Ability->WindupMs;
            const FLDCombatSourceRef Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("active_snark_bolt"));
            FLDCombatHit Payload;
            if (!FAccess::Compile(*F.Driver, Body.AttributeProjection, Source, Terms, Error)
                || !FAccess::BuildPayload(*F.Driver, Body, Source, Terms, F.Foot(Caster), Payload, Error))
            { AddError(TEXT("S06 release: ") + Error); return false; }
            Payload.Target = Target;
            F.Body(Target).Resources.HpP2 = HP;
            if (!F.Apply(Payload, Error)) { AddError(TEXT("S06 hit: ") + Error); return false; }
            SkillLoss[Variant] = HP - F.Body(Target).Resources.HpP2;
            F.Body(Target).Resources.HpP2 = HP;
            Body.AttributeProjection.Final.CritChanceBp = 0;
            if (!Basic(*this, F, Caster, Target) || !Drain(*this, F)) { return false; }
            BasicLoss[Variant] = HP - F.Body(Target).Resources.HpP2;
            AddInfo(FString::Printf(TEXT("LD_EVAL_MEASURE attribute_marginal level=%u strength_points=%d ap_p2=%lld ad_p2=%lld crit_bp=%lld haste_p2=%lld s06_hp_loss_p2=%lld noncrit_basic_hp_loss_p2=%lld"),
                uint32(Level), Variant, Stats.APP2, Stats.ADP2, Stats.CritChanceBp, Stats.CooldownHasteP2,
                SkillLoss[Variant], BasicLoss[Variant]));
        }
        TestTrue(TEXT("One brain point increases this S06 hit; one strength point increases a noncritical basic"),
            SkillLoss[0] > SkillLoss[1] && BasicLoss[1] > BasicLoss[0]);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatEventDefenseBudgetTest, "Lockdown.Rules.Combat.Events.DefenseBudget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatEventDefenseBudgetTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    for (const uint8 Level : {uint8(3), uint8(6), uint8(10), uint8(16)})
    {
        for (const TCHAR* Stat : {TEXT("stat_physique"), TEXT("stat_thick_skin")})
        {
            for (const ELDDemoDamageType Type : {ELDDemoDamageType::Physical, ELDDemoDamageType::Magical})
            {
                for (const bool bShield : {false, true})
                {
                    FFixture F;
                    if (!F.Init(*this)) { return false; }
                    const FLDCombatBodyRef Attacker = F.AddBody(), Target = F.AddBody();
                    const FLDAttributeProjectionResult Projected = LDAttributeProjection::Project(
                        FLDAttributeBuildValues(Level, {FLDStatPointsValue(Stat, 3 * Level)}), *F.Catalog);
                    if (!TestTrue(TEXT("An equal-budget defensive build projects"), Projected.IsSuccess())) { return false; }
                    FLDBodyCombatState& Body = F.Body(Target);
                    Body.BuildProjection = Body.AttributeProjection = Projected.Value.GetValue();
                    Body.Resources.MaxHpP2 = Body.Resources.HpP2 = Projected.Value->Final.MaxHPP2;
                    FString Error;
                    if (bShield && !FAccess::GrantShield(*F.Driver, Body, 10000, 1000, Error))
                    { AddError(TEXT("Shield: ") + Error); return false; }
                    int64 TotalLost = 0, TotalAbsorbed = 0, Healed = 0;
                    for (int32 HitIndex = 0; HitIndex < 3; ++HitIndex)
                    {
                        F.Now(1000 + HitIndex * 100);
                        if (HitIndex == 1)
                        {
                            const int64 Before = Body.Resources.HpP2;
                            // A full body (the thick-skin keystone and the shield can stop the first hit) has nothing to heal.
                            if (!FAccess::Heal(*F.Driver, Body, 10000) && Before < Body.Resources.MaxHpP2)
                            { AddError(TEXT("The planned heal failed")); return false; }
                            Healed = Body.Resources.HpP2 - Before;
                        }
                        // 460 HP: the first hit still reaches HP past the thick-skin keystone and the 100 HP shield, and the light builds live.
                        FLDCombatHit Hit = FFixture::Hit(Attacker, Target, 46000);
                        Hit.DamageType = Type;
                        const int64 BeforeHP = Body.Resources.HpP2, BeforeShield = Body.Resources.ShieldP2;
                        if (!F.Apply(Hit, Error)) { AddError(TEXT("Defensive hit: ") + Error); return false; }
                        TotalLost += BeforeHP - Body.Resources.HpP2;
                        TotalAbsorbed += BeforeShield - Body.Resources.ShieldP2;
                    }
                    AddInfo(FString::Printf(TEXT("LD_EVAL_MEASURE defense_budget level=%u stat=%s type=%s shield=%d max_hp_p2=%lld resistance_p2=%lld hp_lost_p2=%lld shield_absorbed_p2=%lld healed_p2=%lld hp_end_p2=%lld"),
                        uint32(Level), Stat, Type == ELDDemoDamageType::Physical ? TEXT("physical") : TEXT("magical"), bShield,
                        Body.Resources.MaxHpP2, Type == ELDDemoDamageType::Physical ? Body.AttributeProjection.Final.ArmorP2
                            : Body.AttributeProjection.Final.MagicResistP2, TotalLost, TotalAbsorbed, Healed, Body.Resources.HpP2));
                    TestTrue(TEXT("The controlled sequence preserves health, uses the shield only when granted, and heals actual HP"),
                        Body.Resources.HpP2 > 0 && TotalLost > 0 && Healed > 0 && (bShield ? TotalAbsorbed == 10000 : TotalAbsorbed == 0));
                }
            }
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatEventProjectileCounterplayTest, "Lockdown.Rules.Combat.Events.ProjectileCounterplay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatEventProjectileCounterplayTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    TArray<TStrongObjectPtr<UPackage>> RetainedPackages;
    for (const TCHAR* Active : {TEXT("active_snark_bolt"), TEXT("active_stale_takeout")})
    {
        for (int32 Case = 0; Case < 3; ++Case)
        {
            FFixture F;
            if (!F.Init(*this, true)) { return false; }
            UPackage* Package = F.World->GetOutermost();
            if (!TestFalse(TEXT("Successive sight worlds never reuse a retained fixture package"),
                RetainedPackages.ContainsByPredicate([Package](const TStrongObjectPtr<UPackage>& Previous)
                    { return Previous.Get() == Package; })))
            { return false; }
            RetainedPackages.Emplace(Package);
            const FLDCombatBodyRef Caster = F.AddBody(), Target = F.AddBody(), Blocker = F.AddBody();
            F.Place(Caster, 0, 0);
            F.Place(Target, 300, 0);
            F.Place(Blocker, Case == 2 ? 150 : 600, Case == 2 ? 0 : 600);
            if (!InstallCards(*this, F, Caster, 1, {})) { return false; }
            FLDCombatActiveTerms Terms;
            FLDCombatHit Payload;
            if (!Released(*this, F, Caster, Active, Terms, Payload)) { return false; }
            FLDCombatAction Action;
            Action.Direction = FVector(1, 0, 0);
            FString Error;
            if (!TestTrue(FString::Printf(TEXT("%s projectile is released: %s"), Active, *Error),
                FAccess::DeliverPayload(*F.Driver, F.Actor(Caster), F.Body(Caster), Terms, Action, Payload,
                    FLDCombatBodyRef(), FVector::ZeroVector, F.Foot(Caster), 1000, Error))) { return false; }
            if (Case == 1) { F.Place(Target, 300, 200); }
            F.Now(1400);
            if (!TestTrue(FString::Printf(TEXT("%s projectile advances: %s"), Active, *Error),
                FAccess::AdvanceProjectiles(*F.Driver, Error))) { return false; }
            const TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
            if (Case == 1)
            {
                TestTrue(TEXT("A lateral move outside the projectile and body radii avoids contact"), Pending.IsEmpty());
            }
            else
            {
                const FLDCombatBodyRef Expected = Case == 2 ? Blocker : Target;
                if (!TestTrue(TEXT("The first body on the line receives the only projectile hit"),
                    Pending.Num() == 1 && Pending[0].Target == Expected)) { return false; }
                if (!Drain(*this, F)) { return false; }
                if (Case == 0 && FString(Active) == TEXT("active_snark_bolt"))
                { TestTrue(TEXT("S06 applies its movement slow"), !F.Body(Target).Slows.IsEmpty()); }
                if (Case == 0 && FString(Active) == TEXT("active_stale_takeout"))
                { TestTrue(TEXT("N3 applies rot"), F.Body(Target).ElementMark.Kind == ELDCombatElement::Rot); }
            }
        }
    }
    return true;
}

// R03: a real S02 root and S03 stun carry their active as the control's exit, so C05 marks and consumes and C07 grants.
// R04: B10/B11 water and electric are their component's own applications: C09 on B11 arms on its conduct and M11 on B11 picks
// its discharge target.
// R05 (spec §11.1/§18.1): an S08 pulse carries its native fire and B18's electric in one batch: fire fogs the wet target, the
// fog's 0 s wet lands at once, then the electric conducts. Fire before electric, never the other way round.
// R07: B02 counts the basic, not the reaction or fire settle the same basic set off.
// R08 (spec §9 S19): armed for 6 s from placement; a trigger starts a 0.45 s fuse at the trap's point; untriggered it ends
// without a blast; a trigger just before the end still blows.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatEventTrapFuseTest, "Lockdown.Rules.Combat.Events.TrapFuse",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatEventTrapFuseTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Caster = F.AddBody(), Enemy = F.AddBody(ELDVictimKind::Contender, 10000000);
    F.Place(Caster, 0, 0);
    F.Place(Enemy, 500, 0);
    TArray<FLDCombatGroundEffect>& Ground = FAccess::Ground(*F.Driver);
    const TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    FString Error;
    const auto Place = [&](int64 AtMs)
    {
        F.Now(AtMs);
        FLDCombatActiveTerms Trap;
        FLDCombatHit Payload;
        if (!Released(*this, F, Caster, TEXT("active_flyer_trap"), Trap, Payload)) { return false; }
        FLDCombatAction Action;
        Action.TargetPoint = F.Origin + FVector(300, 0, 0);
        bool bHandled = false;
        return TestTrue(FString::Printf(TEXT("The trap is placed: %s"), *Error), FAccess::DeliverTerms(*F.Driver, F.Body(Caster), Trap,
            Action, Payload, AtMs, bHandled, Error) && bHandled && Ground.Num() == 1);
    };
    const auto Advance = [&](int64 AtMs)
    {
        F.Now(AtMs);
        return TestTrue(FString::Printf(TEXT("Skill content at %lld: %s"), AtMs, *Error), FAccess::AdvanceSkillContent(*F.Driver, AtMs, Error));
    };
    if (!Place(1000)) { return false; }
    TestTrue(TEXT("Armed from placement for 6 s with a 0.45 s fuse"), Ground[0].ReadyAtMs == 1000 && Ground[0].ExpiresAtMs == 7000
        && Ground[0].FuseMs == 450 && !Ground[0].bTriggered);
    if (!Advance(3000)) { return false; }
    TestTrue(TEXT("Nobody within 1 m: it waits"), Ground.Num() == 1 && !Ground[0].bTriggered && Pending.IsEmpty());
    F.Place(Enemy, 350, 0);
    if (!Advance(3000)) { return false; }
    TestTrue(TEXT("A step inside triggers the fuse; nothing blows yet"), Ground.Num() == 1 && Ground[0].bTriggered
        && Ground[0].ReadyAtMs == 3450 && Pending.IsEmpty());
    if (!Advance(3449)) { return false; }
    TestTrue(TEXT("Still fusing"), Ground.Num() == 1 && Pending.IsEmpty());
    if (!Advance(3450)) { return false; }
    TestTrue(TEXT("It blows at its own point 0.45 s after the trigger"), Ground.IsEmpty() && Pending.Num() == 1 && Pending[0].Target == Enemy);
    FAccess::PendingHits(*F.Driver).Reset();
    F.Place(Enemy, 650, 0);
    if (!Place(4000) || !Advance(9999)) { return false; }
    TestTrue(TEXT("An untriggered trap lasts until its 6 s end"), Ground.Num() == 1 && Pending.IsEmpty());
    if (!Advance(10000)) { return false; }
    TestTrue(TEXT("and ends without a blast"), Ground.IsEmpty() && Pending.IsEmpty());
    if (!Place(10000) || !Advance(15900)) { return false; }
    F.Place(Enemy, 330, 0);
    if (!Advance(15900) || !Advance(16000)) { return false; }
    TestTrue(TEXT("A trigger before its end keeps fusing past the end"), Ground.Num() == 1 && Ground[0].bTriggered && Pending.IsEmpty());
    if (!Advance(16350)) { return false; }
    TestTrue(TEXT("and blows"), Ground.IsEmpty() && Pending.Num() == 1);
    return true;
}

// S19 A1 (issue #287 spec §5.1): two armed traps of one owner within the wire distance strike each enemy body on the segment
// between them once with the wire package; a body off the segment, or a pair farther apart than the wire, is not struck.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatSkillRankTrapWireTest, "Lockdown.Rules.Combat.SkillRank.TrapWire",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatSkillRankTrapWireTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Caster = F.AddBody(), Enemy = F.AddBody(ELDVictimKind::Contender, 10000000);
    F.Place(Caster, 0, -1000);
    F.Place(Enemy, 200, 600);
    TArray<FLDCombatGroundEffect>& Ground = FAccess::Ground(*F.Driver);
    TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    FLDCombatActiveTerms Trap;
    FLDCombatHit Payload;
    F.Now(1000);
    if (!Released(*this, F, Caster, TEXT("active_flyer_trap"), Trap, Payload)) { return false; }
    // Two armed traps 400 cm apart on the X axis, wired at the S19 A1 values (400 cm, 30 + 0.3 AP).
    const auto Armed = [&](double X, uint64 Serial)
    {
        FLDCombatGroundEffect Row;
        Row.Payload = Payload;
        Row.CentreCm = F.Origin + FVector(X, 0, 0);
        Row.RadiusCm = 180;
        Row.InnerRadiusCm = 100;
        Row.bTrap = true;
        Row.Origin = ELDCombatGroundOrigin::Trap;
        Row.ReadyAtMs = 1000;
        Row.ExpiresAtMs = 7000;
        Row.FuseMs = 450;
        Row.WireCm = 400;
        Row.WireBaseP2 = 3000;
        Row.WireAPRatioBp = 3000;
        Row.CreatedSerial = Serial;
        return Row;
    };
    Ground.Add(Armed(0, 1));
    Ground.Add(Armed(400, 2));
    FString Error;
    const auto Advance = [&](int64 AtMs)
    {
        F.Now(AtMs);
        return TestTrue(FString::Printf(TEXT("Skill content at %lld: %s"), AtMs, *Error), FAccess::AdvanceSkillContent(*F.Driver, AtMs, Error));
    };
    if (!Advance(1100)) { return false; }
    TestTrue(TEXT("A body off the wire is not struck"), Pending.IsEmpty() && Ground.Num() == 2);
    // On the segment's middle, outside both trigger radii.
    F.Place(Enemy, 200, 0);
    if (!Advance(1200)) { return false; }
    TestTrue(TEXT("Crossing the wire strikes once with the wire package, magic, without triggering a trap"),
        Pending.Num() == 1 && Pending[0].Target == Enemy && Pending[0].BaseP2 == 3000 && Pending[0].APRatioBp == 3000
        && Pending[0].DamageType == ELDDemoDamageType::Magical && !Ground[0].bTriggered && !Ground[1].bTriggered);
    if (!Advance(1300)) { return false; }
    TestTrue(TEXT("Staying on the wire does not strike again"), Pending.Num() == 1);
    // A pair farther apart than the wire distance has no wire.
    Pending.Reset();
    Ground.Reset();
    Ground.Add(Armed(0, 3));
    Ground.Add(Armed(500, 4));
    F.Place(Enemy, 250, 0);
    if (!Advance(1400)) { return false; }
    TestTrue(TEXT("Traps 500 cm apart are not wired"), Pending.IsEmpty());
    return true;
}

// R09 (spec §9.1/§12.1): a due M12 debt is paid at its original amount through a live S16 stance and feeds no record.
// R10: C10's one answer to a broken shield shares one effect identity over every body it reaches, so C11's 30G on it is one
// budget.
// Spec §13.3: a C08 counter fed by a C11 heal continues that root action, so C11 cannot reopen a new 30G budget for it.
namespace LDBuildPrimitivesTests
{
}

// Two C11 roots that feed one C08 store before it fires merge into one counter, spent once under the latest root;
// no second counter and no fresh root identity appear.
// C11's 30G per root is consumed by the root and its derived same-effect hits; the C08 counter it feeds spends no
// C11 budget and refills nothing, so the loop cannot reopen healing.
// R11 (spec §12.1): M01 spreads S21's damage around the struck body; the cut of heals and shields and the attack slow stay on it.
// S20 (spec §9): its owner and the owner's current-match teammates run faster inside the puddle; enemies and teammates outside do
// not; leaving drops it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatEventZoneHasteTest, "Lockdown.Rules.Combat.Events.ZoneHaste",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatEventZoneHasteTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    constexpr int64 Big = 10000000;
    const FLDCombatBodyRef Owner = F.AddBody(), Other = F.AddBody(ELDVictimKind::Contender, Big);
    F.Place(Owner, 250, 0);
    F.Place(Other, 300, -80);
    FLDCombatActiveTerms ZoneTerms;
    if (!ActiveTerms(*this, F, TEXT("active_quick_meeting"), ZoneTerms)) { return false; }
    {
        FLDDemoEffectDefinition Haste;
        Haste.Opcode = uint8(ELDDemoEffectOp::ZoneHaste);
        Haste.RatioBp = 2500;
        ZoneTerms.Values.Effects.Add(Haste);
    }
    FString Error;
    const FLDCombatSourceRef S08 = SourceOf(ELDCombatSourceKind::Learned, TEXT("active_quick_meeting"));
    if (!TestTrue(FString::Printf(TEXT("Zone with ally haste is released: %s"), *Error), FAccess::ReleaseTerms(*F.Driver, F.Body(Owner), S08, ZoneTerms,
        F.Foot(Owner), F.Origin + FVector(300, 0, 0), Error) && FAccess::Zones(*F.Driver).Num() == 1)) { return false; }
    const FGuid ZoneId = FAccess::Zones(*F.Driver)[0].EffectId;
    const auto Hasted = [&](const FLDCombatBodyRef& Ref)
    { return F.Body(Ref).TimedBonuses.ContainsByPredicate([&ZoneId](const FLDCombatTimedBonus& Row) { return Row.EffectId == ZoneId; }); };
    if (!TestTrue(FString::Printf(TEXT("The zone runs: %s"), *Error), FAccess::AdvanceMechanics(*F.Driver, 1000, Error))) { return false; }
    TestTrue(TEXT("The owner inside is hasted; another contender inside is not"), Hasted(Owner) && !Hasted(Other));
    TestTrue(TEXT("Its pulse still reaches the other contender"), FAccess::PendingHits(*F.Driver).ContainsByPredicate(
        [&Other](const FLDCombatHit& Row) { return Row.Target == Other; }));
    FAccess::PendingHits(*F.Driver).Reset();
    F.Place(Owner, -600, 0);
    F.Now(1100);
    if (!TestTrue(FString::Printf(TEXT("The zone runs on: %s"), *Error), FAccess::AdvanceMechanics(*F.Driver, 1100, Error))) { return false; }
    TestFalse(TEXT("Leaving drops it"), Hasted(Owner));
    return true;
}

// C01 (spec §13.3): fixed 1 s windows from its first install; a window settles after every fire fact up to its boundary;
// an uninstall drops the open window and a reinstall keeps the original boundaries.
// ---- Skill-rule base components (B04, B13-B16) on the real basic and release payloads. A "native direct hit" is a
// hostile ability hit of the host active's own release (IsNativeDirectHit); basics never are.
namespace LDBuildPrimitivesTests
{
// One S06 release of Caster as Combat builds it, aimed at Target (its payload applied alone, as a landed hit).
bool SnarkBolt(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Caster, const FLDCombatBodyRef& Target,
    FLDCombatHit& Payload)
{
    FLDCombatActiveTerms Terms;
    if (!Released(Test, F, Caster, TEXT("active_snark_bolt"), Terms, Payload)) { return false; }
    Payload.Target = Target;
    return Test.TestTrue(TEXT("S06's payload is a native direct hit with its release ledger"),
        IsNativeDirectHit(Payload) && Payload.CastLedger.IsValid());
}

bool Land(FAutomationTestBase& Test, FFixture& F, const FLDCombatHit& Hit)
{
    FString Error;
    if (!F.Apply(Hit, Error)) { Test.AddError(TEXT("Hit: ") + Error); return false; }
    return true;
}
}

// ---- M13-M15: derived host hits of the same release (spec §4 "Hit identity vocabulary").
namespace LDBuildPrimitivesTests
{
// One release of Active by Caster, sent along +X through the real projectile delivery.
bool Throw(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Caster, const FLDCombatActiveTerms& Terms,
    const FLDCombatHit& Payload)
{
    FLDCombatAction Action;
    Action.Direction = FVector(1, 0, 0);
    FString Error;
    if (!FAccess::DeliverPayload(*F.Driver, F.Actor(Caster), F.Body(Caster), Terms, Action, Payload, FLDCombatBodyRef(),
        FVector::ZeroVector, F.Foot(Caster), F.Mode->GetAuthorityNowMs(), Error))
    {
        Test.AddError(TEXT("Projectile delivery: ") + Error);
        return false;
    }
    return true;
}

bool Fly(FAutomationTestBase& Test, FFixture& F, int64 NowMs)
{
    F.Now(NowMs);
    FString Error;
    if (!FAccess::AdvanceProjectiles(*F.Driver, Error)) { Test.AddError(TEXT("Projectiles: ") + Error); return false; }
    return true;
}
}

// Connectors C13-C16 (docs/systems/COMBAT_AND_GROWTH.md): learned-active cooldown tracks of a fixture contender.
namespace LDBuildPrimitivesTests
{
FLDCombatTrack& TrackOf(FFixture& F, const FLDCombatBodyRef& Ref, const TCHAR* Active, int64 ReadyAtMs)
{
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Ref.Victim.EntityId);
    FLDCombatTrack* Track = Record.Tracks.FindByPredicate([Active](const FLDCombatTrack& Row) { return Row.DefinitionId == FName(Active); });
    if (!Track)
    {
        Track = &Record.Tracks.AddDefaulted_GetRef();
        Track->IssuedCooldownId = FGuid::NewGuid();
        Track->Kind = ELDCombatSourceKind::Learned;
        Track->DefinitionId = FName(Active);
    }
    Track->ReadyAtMs = ReadyAtMs;
    return *Track;
}
}

// ---- Mods M16-M20 (docs/systems/COMBAT_AND_GROWTH.md): real releases of a fixture contender's learned active.
namespace LDBuildPrimitivesTests
{
// One real ReleaseAbility of Active on Q, with the body's installed projection as its record's build, from a bar of
// StartMomentumP2.
bool ReleaseOnQ(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Ref, const TCHAR* Active,
    int64 StartMomentumP2 = 10000)
{
    FLDBodyCombatState& Body = F.Body(Ref);
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Ref.Victim.EntityId);
    Record.Projection = Body.AttributeProjection;
    Record.Build.Actives.Reset();
    Record.Build.Actives.Add({FName(Active), ELDCombatEntry::Q});
    TrackOf(F, Ref, Active, 0);
    Body.Resources.MomentumP2 = StartMomentumP2;
    FLDCombatAction Action;
    Action.Kind = ELDCombatActionKind::Ability;
    Action.Entry = ELDCombatEntry::Q;
    Action.Source = SourceOf(ELDCombatSourceKind::Learned, Active);
    Action.Direction = FVector(1, 0, 0);
    ELDCombatReject Reject = ELDCombatReject::None;
    FString Error;
    if (!FAccess::ReleaseAbility(*F.Driver, F.Actor(Ref), Body, Action, Reject, Error) || Reject != ELDCombatReject::None)
    {
        Test.AddError(FString::Printf(TEXT("Release of %s: reject %d: %s"), Active, int32(Reject), *Error));
        return false;
    }
    return true;
}

// The planar displacement of the body's running forced move (its dash root motion), if any.
bool PushOf(FFixture& F, const FLDCombatBodyRef& Ref, FVector& Out)
{
    auto* Movement = Cast<ULDCharacterMovementComponent>(F.Actor(Ref).GetCharacterMovement());
    const TSharedPtr<FRootMotionSource> Source = Movement ? Movement->GetRootMotionSource(FName(TEXT("LDDemoDash"))) : nullptr;
    if (!Source.IsValid()) { return false; }
    const FRootMotionSource_ConstantForce& Force = static_cast<const FRootMotionSource_ConstantForce&>(*Source);
    Out = Force.Force * double(Force.Duration);
    return true;
}

double CmOf(const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : -1.; }

const FLDCombatHit* PendingOn(FFixture& F, const FLDCombatBodyRef& Target)
{
    return FAccess::PendingHits(*F.Driver).FindByPredicate([&Target](const FLDCombatHit& Row) { return Row.Target == Target; });
}
}

// ---- Connectors C17-C21 (docs/systems/COMBAT_AND_GROWTH.md): the production dash completion, shield, release and
// native-hit entries of a fixture contender's installed build.
namespace LDBuildPrimitivesTests
{

void StartDash(FFixture& F, const FLDCombatBodyRef& Ref, int64 EndMs)
{
    FLDCombatVoluntaryDash& Dash = F.Body(Ref).VoluntaryDash.Emplace();
    Dash.EffectId = FGuid::NewGuid();
    Dash.Source = SourceOf(ELDCombatSourceKind::Innate, TEXT("innate_dash"));
    Dash.StartFootCm = F.Foot(Ref);
    Dash.EndMs = EndMs;
}
}

// C22: a host release's first native direct hit calls the holder's newest unmoved zone to the struck enemy (once per
// release, once per zone life, shared with C17); with C21 on the same host the called zone detonates on that same hit.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMonsterDeliveryTest,"Lockdown.Rules.DemoCamp.SkillDelivery",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDMonsterDeliveryTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;if(!F.Init(*this,true)){return false;}FString Error;
    const auto Source=F.AddBody(ELDVictimKind::CampMember);
    const auto Target=F.AddBody();
    F.Place(Source,0,0);F.Place(Target,300,0);
    auto& SourceBody=F.Body(Source);SourceBody.MonsterId=TEXT("monster_client");
    SourceBody.AttributeProjection.Final.ADP2=9000;SourceBody.MonsterAttackCount=2;
    auto& Record=FAccess::Records(*F.Driver).Add(Source.Victim.EntityId);
    Record.Kind=ELDVictimKind::CampMember;Record.Entity=Source.Victim.EntityId;Record.MonsterId=SourceBody.MonsterId;
    Record.MonsterLives.Add(1,SourceBody.MonsterId);
    const FLDDemoMonsterDefinition* Definition=nullptr;
    if(!F.Catalog->FindMonster(TEXT("monster_client"),Definition,Error)){AddError(Error);return false;}
    FLDCombatAction Action;Action.Token=41;Action.bMonsterSpecial=true;Action.StartedAtMs=1000;Action.ReleaseAtMs=2000;
    SourceBody.Action=Action;
    const auto Areas=LDMonsterRules::Areas(Definition->Skill,0,F.Foot(Source),F.Foot(Target));
    auto& Strikes=FAccess::MonsterStrikes(*F.Driver);
    for(const auto& Area:Areas)
    {
        FLDMonsterStrike S;S.Key=FGuid::NewGuid();S.Area=Area;S.Token=Action.Token;S.AtMs=2000+Area.DelayMs;
        S.Payload.SourceBody=Source;S.Payload.SourceEntity=Source.Victim.EntityId;Strikes.Add(S);
    }
    TArray<FLDObservedProjectileFact> Warnings;
    auto OriginalStrikes=MoveTemp(Strikes);
    for(const auto& M:F.Catalog->Get().Monsters)
    {
        if(M.Tier==ELDDemoCampTier::Boss || M.Skill.Pattern==ELDMonsterPattern::Enrage){continue;}
        Strikes.Reset();
        for(const auto& Area:LDMonsterRules::Areas(M.Skill,6,F.Foot(Source),F.Foot(Target)))
        {
            FLDMonsterStrike S;S.Key=FGuid::NewGuid();S.Area=Area;S.Token=Action.Token;S.AtMs=2000+Area.DelayMs;
            S.Payload.SourceBody=Source;S.Payload.SourceEntity=Source.Victim.EntityId;Strikes.Add(S);
        }
        if(!F.Driver->ReadObservedProjectiles(Warnings,Error)){AddError(Error);return false;}
        for(const auto& Fact:Warnings)
        {
            FLDObservedProjectileView V;V.Handle=FGuid::NewGuid();V.PositionCm=Fact.PositionCm;V.Look=Fact.Look;
            V.RadiusCm=Fact.RadiusCm;V.AngleDegrees=Fact.AngleDegrees;V.LengthCm=Fact.LengthCm;V.WarningRemainingMs=Fact.WarningRemainingMs;
            if(!TestTrue(*M.Id,LDObservation::ValidateProjectile(V,Error))){AddError(Error);return false;}
            if(Fact.Look==ELDObservedProjectileLook::LineWarning)
            {TestEqual(TEXT("A line authorizes at the caster origin, even when its midpoint is occluded"),Fact.PositionCm,F.Foot(Source));}
        }
    }
    Strikes=MoveTemp(OriginalStrikes);Warnings.Reset();
    TestTrue(TEXT("Pending monster warnings publish on the existing effect channel"),F.Driver->ReadObservedProjectiles(Warnings,Error));
    TestEqual(TEXT("Both delayed warning areas are published"),Warnings.Num(),Areas.Num());
    for(const auto& Fact:Warnings)
    {
        FLDObservedProjectileView View;View.Handle=FGuid::NewGuid();View.PositionCm=Fact.PositionCm;View.Look=Fact.Look;
        View.RadiusCm=Fact.RadiusCm;View.InnerRadiusCm=Fact.InnerRadiusCm;View.AngleDegrees=Fact.AngleDegrees;View.LengthCm=Fact.LengthCm;
        View.WarningRemainingMs=Fact.WarningRemainingMs;
        TestTrue(TEXT("A monster telegraph satisfies the actual observation wire contract"),LDObservation::ValidateProjectile(View,Error));
    }
    const int64 Before=F.Body(Target).Resources.HpP2;
    TestTrue(TEXT("An unexpired warning cannot hurt"),FAccess::MonsterStep(*F.Driver,1999,Error)&&F.Flush(Error));
    TestEqual(TEXT("No damage before release"),F.Body(Target).Resources.HpP2,Before);
    F.Now(2000);F.Place(Target,300,300);ELDCombatReject Reject;
    if(!TestTrue(TEXT("Real monster release accepts its approved pattern"),FAccess::MonsterRelease(*F.Driver,F.Actor(Source),SourceBody,Action,Reject,Error))){AddError(Error);return false;}
    TestEqual(TEXT("Successful special wraps its shared attack loop"),SourceBody.MonsterAttackCount,0);
    TestTrue(TEXT("First pulse uses the locked warning location"),FAccess::MonsterStep(*F.Driver,2000,Error)&&F.Flush(Error));
    TestEqual(TEXT("Moving out of the warned circle avoids damage"),F.Body(Target).Resources.HpP2,Before);
    F.Place(Target,300,0);
    // The caster dies, then its camp changes species. The released pulse retains the old life and definition.
    FAccess::Bodies(*F.Driver).Remove(&F.Actor(Source));
    Record.MonsterId=TEXT("monster_advisor");Record.MonsterLives.Add(2,Record.MonsterId);
    F.Now(2800);
    if(!TestTrue(TEXT("Released second pulse survives caster death"),FAccess::MonsterStep(*F.Driver,2800,Error)&&F.Flush(Error))){AddError(Error);return false;}
    TestEqual(TEXT("Exactly one 1.0 AD pulse lands through Combat"),F.Body(Target).Resources.HpP2,Before-int64(9000));
    TestTrue(TEXT("Damage attribution keeps the releasing species after a refresh"),
        !F.Body(Target).DamageLog.IsEmpty()&&F.Body(Target).DamageLog.Last().Line.MonsterId==FName(TEXT("monster_client")));
    const int64 After=F.Body(Target).Resources.HpP2;
    TestTrue(TEXT("Revisiting the same authority deadline is idempotent"),FAccess::MonsterStep(*F.Driver,2800,Error)&&F.Flush(Error));
    TestEqual(TEXT("No duplicate delayed damage"),F.Body(Target).Resources.HpP2,After);
    FLDMonsterStrike Cancelled;Cancelled.Key=FGuid::NewGuid();Cancelled.Payload.SourceBody=Source;
    Cancelled.Payload.SourceEntity=Source.Victim.EntityId;Cancelled.AtMs=3000;Cancelled.Token=99;Strikes.Add(Cancelled);
    TestTrue(TEXT("An unreleased warning of a retired life is discarded"),FAccess::MonsterStep(*F.Driver,3000,Error)&&Strikes.IsEmpty());
    {
        FFixture Charge;if(!Charge.Init(*this,true)){return false;}
        const auto Runner=Charge.AddBody(ELDVictimKind::CampMember), Victim=Charge.AddBody();
        const auto Peer=Charge.AddBody(ELDVictimKind::CampMember);
        Charge.Place(Runner,0,0);Charge.Place(Victim,300,0);Charge.Place(Peer,120,0);
        auto& RunnerBody=Charge.Body(Runner);RunnerBody.MonsterId=TEXT("monster_courier");
        RunnerBody.AttributeProjection.Final.ADP2=1000;
        if(!Charge.Catalog->FindMonster(TEXT("monster_courier"),Definition,Error)){AddError(Error);return false;}
        const FVector Origin=Charge.Foot(Runner);
        Action.Direction=FVector(1,0,0);RunnerBody.Action=Action;
        for(const auto& Area:LDMonsterRules::Areas(Definition->Skill,0,Origin,Charge.Foot(Victim)))
        {
            FLDMonsterStrike S;S.Key=FGuid::NewGuid();S.Area=Area;S.Token=Action.Token;S.AtMs=2000+Area.DelayMs;
            S.Payload.SourceBody=Runner;S.Payload.SourceEntity=Runner.Victim.EntityId;
            FAccess::MonsterStrikes(*Charge.Driver).Add(S);
        }
        Charge.Now(2000);
        if(!FAccess::MonsterRelease(*Charge.Driver,Charge.Actor(Runner),RunnerBody,Action,Reject,Error)
            || Reject!=ELDCombatReject::None || !RunnerBody.DashContact){AddError(TEXT("Courier release: ")+Error);return false;}
        const int64 VictimHp=Charge.Body(Victim).Resources.HpP2, PeerHp=Charge.Body(Peer).Resources.HpP2;
        TestTrue(TEXT("Releasing a charge cannot instantly hit the full warned line"),
            FAccess::MonsterStep(*Charge.Driver,2000,Error)&&Charge.Flush(Error));
        TestEqual(TEXT("A distant target is untouched at release"),Charge.Body(Victim).Resources.HpP2,VictimHp);
        const auto Motion=[&](double From,double To,int64 Start,int64 End)
        {
            auto Batch=MakeShared<FLDNativeMotionBatch>();Batch->Body=Runner;
            Batch->Step.StartServerSeconds=double(Start)/1000.;Batch->Step.EndServerSeconds=double(End)/1000.;
            Batch->StartFootCm=Origin+FVector(From,0,0);Batch->EndFootCm=Origin+FVector(To,0,0);
            auto& Move=Batch->Records.AddDefaulted_GetRef();Move.Kind=ELDNativeMotionRecordKind::Movement;
            Move.FromFootCm=Batch->StartFootCm;Move.ToFootCm=Batch->EndFootCm;
            Move.StartServerSeconds=Batch->Step.StartServerSeconds;Move.EndServerSeconds=Batch->Step.EndServerSeconds;
            FAccess::CaptureSkillMotion(*Charge.Driver,Batch);
            for(const auto TargetRef:{Victim,Peer})
            {
                auto Still=MakeShared<FLDNativeMotionBatch>();Still->Body=TargetRef;Still->Step=Batch->Step;
                Still->StartFootCm=Still->EndFootCm=Charge.Foot(TargetRef);
                FAccess::CaptureSkillMotion(*Charge.Driver,Still);
            }
            Charge.Now(End);
            return FAccess::ResolveDashContacts(*Charge.Driver,End,Error)&&Charge.Flush(Error);
        };
        TestTrue(TEXT("A terrain-clipped short prefix does not reach the distant target"),Motion(0,100,2000,2200));
        TestEqual(TEXT("No damage beyond the traveled prefix"),Charge.Body(Victim).Resources.HpP2,VictimHp);
        TestTrue(TEXT("A later real swept contact lands"),Motion(100,400,2200,2800));
        TestEqual(TEXT("The courier's native contact delivers one 1.5 AD package"),Charge.Body(Victim).Resources.HpP2,VictimHp-int64(1500));
        TestEqual(TEXT("The same charge cannot damage another camp member"),Charge.Body(Peer).Resources.HpP2,PeerHp);
        TestTrue(TEXT("Repeated native contact is deduplicated per body life"),Motion(100,400,2200,2800));
        TestEqual(TEXT("No duplicate contact damage"),Charge.Body(Victim).Resources.HpP2,VictimHp-int64(1500));
    }
    {
        FFixture Shot;if(!Shot.Init(*this,true)){return false;}
        const auto Agent=Shot.AddBody(ELDVictimKind::CampMember), Peer=Shot.AddBody(ELDVictimKind::CampMember), Victim=Shot.AddBody();
        Shot.Place(Agent,0,0);Shot.Place(Peer,120,0);Shot.Place(Victim,300,0);
        auto& AgentBody=Shot.Body(Agent);AgentBody.MonsterId=TEXT("monster_agent");AgentBody.AttributeProjection.Final.ADP2=3600;
        if(!Shot.Catalog->FindMonster(TEXT("monster_agent"),Definition,Error)){AddError(Error);return false;}
        AgentBody.Action=Action;
        for(const auto& Area:LDMonsterRules::Areas(Definition->Skill,0,Shot.Foot(Agent),Shot.Foot(Victim)))
        {
            FLDMonsterStrike S;S.Key=FGuid::NewGuid();S.Area=Area;S.Token=Action.Token;S.AtMs=2000+Area.DelayMs;
            S.Payload.SourceBody=Agent;S.Payload.SourceEntity=Agent.Victim.EntityId;FAccess::MonsterStrikes(*Shot.Driver).Add(S);
        }
        Shot.Now(2000);
        if(!FAccess::MonsterRelease(*Shot.Driver,Shot.Actor(Agent),AgentBody,Action,Reject,Error)
            || Reject!=ELDCombatReject::None || !FAccess::MonsterStep(*Shot.Driver,2000,Error)){AddError(Error);return false;}
        const int64 PeerHp=Shot.Body(Peer).Resources.HpP2, VictimHp=Shot.Body(Victim).Resources.HpP2;
        Shot.Now(2500);
        if(!FAccess::AdvanceProjectiles(*Shot.Driver,Error)||!Shot.Flush(Error)){AddError(Error);return false;}
        TestEqual(TEXT("A camp projectile passes its peer without causing damage"),Shot.Body(Peer).Resources.HpP2,PeerHp);
        TestEqual(TEXT("The existing projectile path delivers the approved 1.5 AD to a contender"),Shot.Body(Victim).Resources.HpP2,VictimHp-int64(5400));
    }
    {
        FFixture Sweep;if(!Sweep.Init(*this,true)){return false;}
        const auto Auditor=Sweep.AddBody(ELDVictimKind::CampMember), Victim=Sweep.AddBody();
        Sweep.Place(Auditor,0,0);Sweep.Place(Victim,300,0);
        auto& AuditorBody=Sweep.Body(Auditor);AuditorBody.MonsterId=TEXT("monster_auditor");AuditorBody.AttributeProjection.Final.ADP2=9000;
        Sweep.Body(Victim).AttributeProjection.Final.ArmorP2=0;Sweep.Body(Victim).AttributeProjection.Final.MagicResistP2=10000;
        if(!Sweep.Catalog->FindMonster(TEXT("monster_auditor"),Definition,Error)){AddError(Error);return false;}
        AuditorBody.Action=Action;
        for(const auto& Area:LDMonsterRules::Areas(Definition->Skill,0,Sweep.Foot(Auditor),Sweep.Foot(Victim)))
        {
            FLDMonsterStrike S;S.Key=FGuid::NewGuid();S.Area=Area;S.Token=Action.Token;S.AtMs=2000+Area.DelayMs;
            S.Payload.SourceBody=Auditor;S.Payload.SourceEntity=Auditor.Victim.EntityId;FAccess::MonsterStrikes(*Sweep.Driver).Add(S);
        }
        Sweep.Now(2000);
        if(!FAccess::MonsterRelease(*Sweep.Driver,Sweep.Actor(Auditor),AuditorBody,Action,Reject,Error)
            || Reject!=ELDCombatReject::None){AddError(Error);return false;}
        const int64 Hp=Sweep.Body(Victim).Resources.HpP2;Sweep.Now(2500);
        if(!FAccess::MonsterStep(*Sweep.Driver,2500,Error)||!Sweep.Flush(Error)){AddError(Error);return false;}
        TestEqual(TEXT("The auditor's middle sweep deals its physical package despite the target's magic resistance"),Sweep.Body(Victim).Resources.HpP2,Hp-int64(6750));
    }
    return true;
}

// ---- Issue #287 P1: branch riders on Combat ----

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillRankRidersTest, "Lockdown.Rules.Combat.SkillRank.Riders",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillRankRidersTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody(), Target = F.AddBody(ELDVictimKind::Contender, 10000000);
    FLDCombatHit Payload;
    if (!SnarkBolt(*this, F, Holder, Target, Payload)) { return false; }
    // S01 B2's rider on this release: the struck body takes 20% more for 3 s; S04 B2's: 10 momentum per body.
    FLDDemoEffectDefinition Vulnerable;
    Vulnerable.Opcode = uint8(ELDDemoEffectOp::Vulnerable);
    Vulnerable.RatioBp = 2000;
    Vulnerable.DurationMs = 3000;
    FLDDemoEffectDefinition Gain;
    Gain.Opcode = uint8(ELDDemoEffectOp::MomentumGain);
    Gain.BaseP2 = 1000;
    Payload.CastLedger->Riders = {Vulnerable, Gain};
    FLDBodyCombatState& Body = F.Body(Holder);
    Body.Resources.MomentumP2 = 0;
    if (!Land(*this, F, Payload)) { return false; }
    const int64 Hit = F.Catalog->Get().Parameters.Momentum.SkillHitP2;
    TestEqual(TEXT("The rider grants its momentum beside the skill hit"), Body.Resources.MomentumP2, 1000 + Hit);
    FLDCombatHit Probe;
    Probe.SourceEntity = FGuid::NewGuid();
    Probe.HitClass = ELDCombatHitClass::BasicPrimary;
    TestEqual(TEXT("The struck body is vulnerable to everyone for 3 s"), FAccess::Vulnerable(*F.Driver, F.Body(Target), Probe,
        F.Mode->GetAuthorityNowMs()), int64(2000));
    TestEqual(TEXT("and no longer once it ran out"), FAccess::Vulnerable(*F.Driver, F.Body(Target), Probe,
        F.Mode->GetAuthorityNowMs() + 3000), int64(0));
    FLDCombatHit Again = Payload;
    Again.HitId = FGuid::NewGuid();
    if (!Land(*this, F, Again)) { return false; }
    TestEqual(TEXT("Another hit of the release grants the per-hit rider again, never the skill hit"), Body.Resources.MomentumP2, 2000 + Hit);
    TestEqual(TEXT("A once-per-body rider does not stack its vulnerability"), F.Body(Target).Branch.Vulnerabilities.Num(), 1);
    return true;
}


// ---- Spec §7 P2 cards: one rule test per card (Lockdown.Rules.Combat.Cards.<code>). Each installs two copies of the card
// on its form's place in a real Combat director, checks the projection takes them and Combat collects each copy as its own
// effect under the card's factor key (copies stack), then checks the card's own compiled or committed result where Combat
// exposes it without a match (terms, projection, a committed hit).
namespace LDBuildPrimitivesTests
{
const TCHAR* const CardHost = TEXT("active_elbow");

struct FCardRule
{
    const TCHAR* Id = nullptr;
    ELDDemoEffectOp Op = ELDDemoEffectOp::Damage;
    ELDCardTargetKind Target = ELDCardTargetKind::Body;
    ELDDemoElement Element = ELDDemoElement::None;
};

// Installs Copies copies of Rule on Holder at level 6 and checks the projection and the collected effects.
bool InstallRule(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Holder, const FCardRule& Rule, int32 Copies)
{
    TArray<FCard> Rows;
    for (int32 Index = 0; Index < Copies; ++Index)
    {
        Rows.Add({Rule.Id, Rule.Target, Rule.Target == ELDCardTargetKind::Skill ? FName(CardHost) : NAME_None, Rule.Element});
    }
    if (!InstallCards(Test, F, Holder, 6, Rows)) { return false; }
    TArray<FLDPassiveEffectRef> Refs;
    FString Error;
    if (!Test.TestTrue(FString::Printf(TEXT("%s: Combat collects its effects (%s)"), Rule.Id, *Error),
        FAccess::Collect(*F.Driver, F.Body(Holder).AttributeProjection, Rule.Op, Refs, Error)))
    {
        return false;
    }
    TSet<uint16> Serials;
    for (const FLDPassiveEffectRef& Ref : Refs) { Serials.Add(Ref.Serial); }
    return Test.TestTrue(FString::Printf(TEXT("%s: each of %d copies is its own effect under the card's factor key, on its place"), Rule.Id, Copies),
        Refs.Num() == Copies && Serials.Num() == Copies && Algo::AllOf(Refs, [&Rule](const FLDPassiveEffectRef& Ref)
        {
            return Ref.Key == FName(Rule.Id) && Ref.Source.Kind == ELDCombatSourceKind::Card && Ref.Source.DefinitionId == FName(Rule.Id)
                && Ref.TargetKind == Rule.Target && (Rule.Target != ELDCardTargetKind::Skill || Ref.Active == FName(CardHost));
        }));
}

// The host skill's terms compiled with Holder's cards.
bool HostTerms(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Holder, FLDCombatActiveTerms& Out)
{
    FString Error;
    if (!ActiveTerms(Test, F, CardHost, Out)) { return false; }
    return Test.TestTrue(TEXT("The host skill compiles: ") + Error,
        FAccess::Compile(*F.Driver, F.Body(Holder).AttributeProjection, SourceOf(ELDCombatSourceKind::Learned, CardHost), Out, Error));
}

// The installed rule plus Check(F, Holder) on one copy and on two.
bool RunCardRule(FAutomationTestBase& Test, const FCardRule& Rule,
    TFunction<bool(FFixture&, const FLDCombatBodyRef&, int32)> Check = nullptr)
{
    bool bGood = true;
    for (const int32 Copies : {1, 2})
    {
        FFixture F;
        if (!F.Init(Test)) { return false; }
        const FLDCombatBodyRef Holder = F.AddBody();
        if (!InstallRule(Test, F, Holder, Rule, Copies)) { return false; }
        if (Check) { bGood &= Check(F, Holder, Copies); }
    }
    return bGood;
}
}

// The basic attack's cards (installed on the body).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA01Test, "Lockdown.Rules.Combat.Cards.A01",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA01Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_third_breath"), ELDDemoEffectOp::ComboMomentum, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA02Test, "Lockdown.Rules.Combat.Cards.A02",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA02Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_punch_think"), ELDDemoEffectOp::BasicCooldownCut, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA03Test, "Lockdown.Rules.Combat.Cards.A03",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA03Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_solid_punch"), ELDDemoEffectOp::ComboSkillHit, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA04Test, "Lockdown.Rules.Combat.Cards.A04",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA04Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_third_shove"), ELDDemoEffectOp::ComboKnockback, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA06Test, "Lockdown.Rules.Combat.Cards.A06",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA06Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_both_hands"), ELDDemoEffectOp::ComboDouble, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA09Test, "Lockdown.Rules.Combat.Cards.A09",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA09Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_quick_hands"), ELDDemoEffectOp::OvercapExtraHit, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA11Test, "Lockdown.Rules.Combat.Cards.A11",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA11Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_scholar_punch"), ELDDemoEffectOp::BasicApRider, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA12Test, "Lockdown.Rules.Combat.Cards.A12",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA12Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_heated_up"), ELDDemoEffectOp::FocusAttackSpeed, ELDCardTargetKind::Body});
}
// A09 strikes converted from attack speed are no new attacks of the attack-speed growth they convert: with A12 and A09 (and
// A13) on one holder, every attack on the same unkillable body adds one A12 stack and one A13 count, never one per strike
// (each strike stacking A12 fed A09 back: the strikes per attack grew exponentially until the server stalled).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardA12A09NoFeedbackTest, "Lockdown.Rules.Combat.Cards.A12A09NoFeedback",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardA12A09NoFeedbackTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody(), Target = F.AddBody(ELDVictimKind::Contender, int64(1) << 50);
    FLDAttributeBuildValues Values(16, {FLDStatPointsValue(TEXT("stat_agility"), 80)});
    uint16 Serial = 0;
    for (const TCHAR* Id : {TEXT("card_heated_up"), TEXT("card_heated_up"), TEXT("card_quick_hands"), TEXT("card_quick_hands"),
        TEXT("card_muscle_memory")})
    {
        FLDInstalledCardValue& Installed = Values.Cards.AddDefaulted_GetRef();
        Installed.CardId = FName(Id);
        Installed.Serial = ++Serial;
        Installed.TargetKind = ELDCardTargetKind::Body;
        Installed.Tier = 1;
    }
    const FLDAttributeProjectionResult Build = LDAttributeProjection::Project(Values, *F.Catalog);
    if (!TestTrue(TEXT("The A12 + A09 + A13 build projects"), Build.IsSuccess())) { return false; }
    FLDBodyCombatState& Body = F.Body(Holder);
    Body.BuildProjection = Body.AttributeProjection = Build.Value.GetValue();
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    Record.Build.Level = 16;
    constexpr int32 Attacks = 12;
    int32 Strikes = 0, MostPerAttack = 0;
    for (int32 Attack = 1; Attack <= Attacks; ++Attack)
    {
        F.Now(1000 + Attack * 200);
        FAccess::PendingHits(*F.Driver).Reset();
        if (!Basic(*this, F, Holder, Target)) { return false; }
        const int32 These = Algo::CountIf(FAccess::PendingHits(*F.Driver), [](const FLDCombatHit& Hit) { return Hit.bAttackSpeedStrike; });
        Strikes += These;
        MostPerAttack = FMath::Max(MostPerAttack, These);
        if (!Drain(*this, F)) { return false; }
    }
    TestTrue(FString::Printf(TEXT("A09 converts the build's attack speed into strikes (%d)"), Strikes), Strikes >= Attacks);
    TestEqual(TEXT("A12 stacks once per attack, never per converted strike"), Body.FocusHits, Attacks);
    TestEqual(TEXT("A13 counts each attack on a contender once (2), never a converted strike"), Record.CardGrowth.BasicHits, 2 * Attacks);
    TestTrue(FString::Printf(TEXT("The strikes per attack grow only with the stacks (%d at most)"), MostPerAttack), MostPerAttack <= 16);
    return true;
}
// An extra strike on another body (A07's sweep, D06's pass-through contact) is no change of target: A12 keeps its focus and
// its stacks on the attacked body, which only another attacked body restarts.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardA12SweepKeepsFocusTest, "Lockdown.Rules.Combat.Cards.A12SweepKeepsFocus",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardA12SweepKeepsFocusTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody(), Target = F.AddBody(ELDVictimKind::Contender, int64(1) << 50),
        Beside = F.AddBody(ELDVictimKind::Contender, int64(1) << 50);
    F.Place(Holder, 0, 0);
    F.Place(Target, 150, 0);
    F.Place(Beside, 150, 90);
    if (!InstallCards(*this, F, Holder, 16, {{TEXT("card_heated_up"), ELDCardTargetKind::Body},
        {TEXT("card_wide_swing"), ELDCardTargetKind::Body}})) { return false; }
    constexpr int32 Attacks = 6;
    int32 Swept = 0;
    for (int32 Attack = 1; Attack <= Attacks; ++Attack)
    {
        F.Now(1000 + Attack * 200);
        FAccess::PendingHits(*F.Driver).Reset();
        FLDCombatAction Swing = BasicAt(Target, uint64(Attack));
        Swing.ComboStep = uint8((Attack - 1) % 3 + 1);
        FString Error;
        if (!TestTrue(TEXT("The basic lands: ") + Error, FAccess::LandBasic(*F.Driver, F.Actor(Holder), F.Body(Holder), Swing, Error)))
        { return false; }
        Swept += Algo::CountIf(FAccess::PendingHits(*F.Driver), [&Beside](const FLDCombatHit& Hit) { return Hit.Target == Beside; });
        if (!Drain(*this, F)) { return false; }
    }
    const FLDBodyCombatState& Body = F.Body(Holder);
    TestEqual(TEXT("Each third step sweeps the body beside the target"), Swept, Attacks / 3);
    TestTrue(TEXT("A12 keeps its focus on the attacked body"), Body.FocusTarget == Target);
    TestEqual(TEXT("A12 stacks every attack on it, the sweeps neither moving nor restarting it"), Body.FocusHits, Attacks);
    return true;
}
// B02 F1 experiment (EXPERIMENT, off by default): -LDProtoFocusCap holds A12's stacks, -LDProtoFocusOncePerSwing lets only the
// swing stack (A06's second strike of a third step does not). Without the switches every strike on the focus stacks.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardA12FocusCapExperimentTest, "Lockdown.Rules.Combat.Cards.A12FocusCapExperiment",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardA12FocusCapExperimentTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FLDProtoSettings Switched;
    FString SwitchError;
    TestTrue(TEXT("Both switches parse and describe themselves"),
        LDProto::Parse(TEXT("-LDProtoFocusCap=10 -LDProtoFocusOncePerSwing"), Switched, SwitchError) && Switched.FocusCap == 10
        && Switched.bFocusOncePerSwing && Switched.Any() && LDProto::Describe(Switched).Contains(TEXT("focus_cap=10")));
    TestFalse(TEXT("A cap outside 1..1000 is refused"), LDProto::Parse(TEXT("-LDProtoFocusCap=0"), Switched, SwitchError));
    TestFalse(TEXT("A fractional cap is refused"), LDProto::Parse(TEXT("-LDProtoFocusCap=2.5"), Switched, SwitchError));
    TestTrue(TEXT("No switch, no experiment"), LDProto::Parse(TEXT(""), Switched, SwitchError) && !Switched.Any());
    struct FCase { int32 Cap; bool bOnce; int32 Expected; const TCHAR* What; };
    // Nine attacks on one body with A06: three third steps add a second strike each.
    const FCase Cases[] = {{0, false, 12, TEXT("Today every strike on the focus stacks (9 swings + 3 doubles)")},
        {0, true, 9, TEXT("Once per swing: the doubles refresh but do not stack")},
        {5, false, 5, TEXT("The cap holds the stacks")}, {5, true, 5, TEXT("Both switches")}};
    for (const FCase& Case : Cases)
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        FAccess::Proto(*F.Driver) = FLDProtoSettings();
        FAccess::Proto(*F.Driver).FocusCap = Case.Cap;
        FAccess::Proto(*F.Driver).bFocusOncePerSwing = Case.bOnce;
        const FLDCombatBodyRef Holder = F.AddBody(), Target = F.AddBody(ELDVictimKind::Contender, int64(1) << 50);
        F.Place(Holder, 0, 0);
        F.Place(Target, 150, 0);
        if (!InstallCards(*this, F, Holder, 16, {{TEXT("card_heated_up"), ELDCardTargetKind::Body},
            {TEXT("card_both_hands"), ELDCardTargetKind::Body}})) { return false; }
        for (int32 Attack = 1; Attack <= 9; ++Attack)
        {
            F.Now(1000 + Attack * 200);
            FAccess::PendingHits(*F.Driver).Reset();
            FLDCombatAction Swing = BasicAt(Target, uint64(Attack));
            Swing.ComboStep = uint8((Attack - 1) % 3 + 1);
            FString Error;
            if (!TestTrue(TEXT("The basic lands: ") + Error, FAccess::LandBasic(*F.Driver, F.Actor(Holder), F.Body(Holder), Swing, Error))
                || !Drain(*this, F)) { return false; }
        }
        TestEqual(Case.What, F.Body(Holder).FocusHits, Case.Expected);
    }
    return true;
}
// B02 Y16 count experiment (EXPERIMENT, off by default): -LDProtoY16PerRelease pays card_quick_brain once per release (its
// first native skill hit); without it every native skill hit pays.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardY16PerReleaseExperimentTest, "Lockdown.Rules.Combat.Cards.Y16PerReleaseExperiment",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardY16PerReleaseExperimentTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FLDProtoSettings Switched;
    FString SwitchError;
    TestTrue(TEXT("The switch parses and describes itself"), LDProto::Parse(TEXT("-LDProtoY16PerRelease"), Switched, SwitchError)
        && Switched.bY16PerRelease && Switched.Any() && LDProto::Describe(Switched).Contains(TEXT("Y16PerRelease")));
    const FName Y16Source(TEXT("card_card_quick_brain"));
    int64 Paid[2] = {0, 0};
    for (const bool bPerRelease : {false, true})
    {
        FFixture F;
        if (!F.Init(*this)) { return false; }
        FAccess::Proto(*F.Driver) = FLDProtoSettings();
        FAccess::Proto(*F.Driver).bY16PerRelease = bPerRelease;
        const FLDCombatBodyRef Caster = F.AddBody(), Target = F.AddBody(ELDVictimKind::Contender, int64(1) << 50);
        if (!InstallCards(*this, F, Caster, 6, {{TEXT("card_quick_brain"), ELDCardTargetKind::Body}})) { return false; }
        F.Body(Caster).AttributeProjection.Final.CooldownHasteP2 = 2000;
        F.Body(Caster).Resources.MomentumP2 = 0;
        FLDCombatHit Payload;
        if (!SnarkBolt(*this, F, Caster, Target, Payload)) { return false; }
        // Three native hits of one release (a multi-hit skill's ticks), then the first hit of a second release.
        for (int32 Tick = 0; Tick < 3; ++Tick)
        {
            FLDCombatHit Hit = Payload;
            Hit.HitId = FGuid::NewGuid();
            if (!Land(*this, F, Hit)) { return false; }
        }
        const int64 FirstRelease = F.Body(Caster).MomentumSources.FindRef(Y16Source);
        FLDCombatHit Again;
        if (!SnarkBolt(*this, F, Caster, Target, Again) || !Land(*this, F, Again)) { return false; }
        Paid[bPerRelease ? 1 : 0] = FirstRelease;
        TestTrue(TEXT("Every release pays at least once"), F.Body(Caster).MomentumSources.FindRef(Y16Source) > FirstRelease);
    }
    TestTrue(TEXT("Today each of the three hits pays; per release only the first does"),
        Paid[1] > 0 && Paid[0] == 3 * Paid[1]);
    return true;
}
// B02 S3 H1 (EXPERIMENT, off by default): -LDProtoCooldownFloor=<share> keeps a released Q/W/E cooldown at least share x its
// defined cooldown after haste, and every later cut stops at that moment (booked as floor_clipped).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCooldownFloorExperimentTest, "Lockdown.Rules.Combat.Cards.CooldownFloorExperiment",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCooldownFloorExperimentTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FLDProtoSettings Switched;
    FString SwitchError;
    TestTrue(TEXT("A share parses and describes itself"), LDProto::Parse(TEXT("-LDProtoCooldownFloor=0.5"), Switched, SwitchError)
        && Switched.CooldownFloorBp == 5000 && Switched.Any() && LDProto::Describe(Switched).Contains(TEXT("cooldown_floor_bp=5000")));
    for (const TCHAR* Bad : {TEXT("-LDProtoCooldownFloor=0"), TEXT("-LDProtoCooldownFloor=1.5"), TEXT("-LDProtoCooldownFloor=abc")})
    {
        TestFalse(FString::Printf(TEXT("%s is refused"), Bad), LDProto::Parse(Bad, Switched, SwitchError));
    }
    int64 Issued[2] = {0, 0};
    for (const int32 FloorBp : {0, 5000})
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        FAccess::Proto(*F.Driver) = FLDProtoSettings();
        FAccess::Proto(*F.Driver).CooldownFloorBp = FloorBp;
        const FLDCombatBodyRef Holder = F.AddBody(ELDVictimKind::Contender, 500000);
        F.Place(Holder, 0., 0.);
        const FName HoseId(TEXT("active_hose_down"));
        FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindOrAdd(Holder.Victim.EntityId);
        Record.Kind = ELDVictimKind::Contender;
        Record.Entity = Holder.Victim.EntityId;
        Record.Build.Level = 16;
        Record.Build.Actives = {{HoseId, ELDCombatEntry::Q}};
        FLDAttributeBuildValues BuildVals(16, Record.Build.StatPoints);
        const auto Projected = LDAttributeProjection::Project(BuildVals, *F.Catalog);
        if (!TestTrue(TEXT("The build projects"), Projected.IsSuccess())) { return false; }
        Record.Projection = Projected.Value.GetValue();
        FLDBodyCombatState& Body = F.Body(Holder);
        Body.BuildProjection = Body.AttributeProjection = Record.Projection;
        // Haste 200: the hasted cooldown is a third of the defined one, under a half floor.
        Body.AttributeProjection.Final.CooldownHasteP2 = 20000;
        Body.Resources.MomentumP2 = 10000;
        Record.Tracks.Reset();
        TrackOf(F, Holder, *HoseId.ToString(), 0);
        F.Now(1000);
        FLDCombatAction Cast;
        Cast.Kind = ELDCombatActionKind::Ability;
        Cast.Token = 1;
        Cast.Entry = ELDCombatEntry::Q;
        Cast.Source = SourceOf(ELDCombatSourceKind::Learned, *HoseId.ToString());
        Cast.Direction = FVector(1., 0., 0.);
        Cast.StartedAtMs = Cast.ReleaseAtMs = 1000;
        ELDCombatReject Reject = ELDCombatReject::None;
        FString Error;
        if (!TestTrue(TEXT("The hose releases: ") + Error,
            FAccess::ReleaseAbility(*F.Driver, F.Actor(Holder), Body, Cast, Reject, Error) && Reject == ELDCombatReject::None)) { return false; }
        FLDCombatTrack& Track = TrackOf(F, Holder, *HoseId.ToString(), Record.Tracks[0].ReadyAtMs);
        Issued[FloorBp > 0 ? 1 : 0] = Track.ReadyAtMs - 1000;
        F.Now(1100);
        TestTrue(TEXT("A cut is accepted"), F.Driver->ReduceCooldown(Holder.Victim.EntityId, ELDCombatEntry::Q, 60000));
        if (FloorBp > 0)
        {
            TestTrue(TEXT("Under the floor a cut stops at the floor moment and books the clipped part"),
                Track.ReadyAtMs == Track.FloorReadyAtMs && Track.FloorReadyAtMs > 1100
                && Body.CooldownCutMs.FindRef(TEXT("floor_clipped")) > 0);
        }
        else
        {
            TestTrue(TEXT("Without the floor the cut readies the skill"), Track.ReadyAtMs <= 1100);
        }
    }
    TestTrue(TEXT("The floor lengthens the hasted cooldown it issues"), Issued[0] > 0 && Issued[1] > Issued[0]);
    return true;
}
// The server's hit budget (not a game rule): an ordinary step resolves every queued hit; a flood resolves TechHitsPerStep
// per step, the rest waiting, and never keeps more than TechPendingHitsCap queued.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatHitBudgetTest, "Lockdown.Rules.Combat.Events.HitBudget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatHitBudgetTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef From = F.AddBody(), To = F.AddBody(ELDVictimKind::Contender, int64(1) << 50);
    TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    const auto Queue = [&](int32 Count)
    {
        for (int32 Index = 0; Index < Count; ++Index)
        {
            FLDCombatHit Hit = FFixture::Hit(From, To, 100);
            Hit.HitId = FGuid::NewGuid();
            Pending.Add(MoveTemp(Hit));
        }
    };
    Queue(10);
    if (!Drain(*this, F)) { return false; }
    bool bGood = TestEqual(TEXT("An ordinary step resolves all its hits"), Pending.Num(), 0);
    constexpr int32 Flood = ALDCombatDirector::TechPendingHitsCap + ALDCombatDirector::TechHitsPerStep + 500;
    Queue(Flood);
    AddExpectedError(TEXT("LD_CHAIN_GUARD reason=Overflow"), EAutomationExpectedErrorFlags::Contains, 1);
    if (!Drain(*this, F)) { return false; }
    bGood &= TestEqual(TEXT("A flood resolves one step's budget and keeps at most the cap queued"), Pending.Num(),
        ALDCombatDirector::TechPendingHitsCap);
    return bGood;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA14Test, "Lockdown.Rules.Combat.Cards.A14",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA14Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_breach_fist"), ELDDemoEffectOp::Breach, ELDCardTargetKind::Body});
}
// The skill cards (on the host skill).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK01Test, "Lockdown.Rules.Combat.Cards.K01",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK01Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_next_up"), ELDDemoEffectOp::HitHasteOther, ELDCardTargetKind::Skill});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK02Test, "Lockdown.Rules.Combat.Cards.K02",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK02Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_pay_back"), ELDDemoEffectOp::SkillHitMomentum, ELDCardTargetKind::Skill});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK04Test, "Lockdown.Rules.Combat.Cards.K04",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK04Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_setup_line"), ELDDemoEffectOp::SetupMark, ELDCardTargetKind::Skill});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK06Test, "Lockdown.Rules.Combat.Cards.K06",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK06Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    if (!RunCardRule(*this, {TEXT("card_encore"), ELDDemoEffectOp::AutoRecast, ELDCardTargetKind::Skill}, [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
{
    FLDCombatActiveTerms Terms;
    return HostTerms(*this, F, Holder, Terms) && TestTrue(TEXT("K06: one repeat per copy, 0.6 s later at 60%"),
        Terms.AutoRecasts == Copies && Terms.AutoRecastDelayMs == 600 && Terms.AutoRecastScaleBp == 6000);
}))
    {
        return false;
    }

    // Regression (CARD-05): a free K06 auto-recast deals its 60% scaled effect without granting unpaid once-per-cast
    // momentum or cooldown refunds (card_pay_back, card_next_up, card_again_now track CD, or keystone_brains CD/momentum).
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody(ELDVictimKind::Contender, 500000);
    const FLDCombatBodyRef Target = F.AddBody(ELDVictimKind::Contender, 5000000);
    F.Place(Holder, 0., 0.);
    F.Place(Target, 260., 0.);
    // Install active_hose_down (DirectionLine 600cm, applies Wet) on Q + active_elbow on W, with K06/K08/K02/K01 on Q + Y05 on Body + 18 Brains.
    FAccess::SeedCritRandom(*F.Driver, 1337);
    const FName HoseId(TEXT("active_hose_down")), ElbowId(TEXT("active_elbow"));
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindOrAdd(Holder.Victim.EntityId);
    Record.Kind = ELDVictimKind::Contender;
    Record.Entity = Holder.Victim.EntityId;
    Record.Build.Level = 16;
    Record.Build.StatPoints = {FLDStatPointsValue(TEXT("stat_brains"), 18)};
    Record.Build.Actives = {{HoseId, ELDCombatEntry::Q}, {ElbowId, ELDCombatEntry::W}};
    Record.Build.Cards = {
        {FName(TEXT("card_encore")), 1, ELDCardTargetKind::Skill, HoseId},
        {FName(TEXT("card_again_now")), 2, ELDCardTargetKind::Skill, HoseId},
        {FName(TEXT("card_pay_back")), 3, ELDCardTargetKind::Skill, HoseId},
        {FName(TEXT("card_next_up")), 4, ELDCardTargetKind::Skill, HoseId},
        {FName(TEXT("card_wave_after")), 5, ELDCardTargetKind::Body}
    };
    FLDAttributeBuildValues BuildVals(16, Record.Build.StatPoints);
    BuildVals.Cards = Record.Build.Cards;
    FString Error;
    const auto Projected = LDAttributeProjection::Project(BuildVals, *F.Catalog);
    if (!TestTrue(TEXT("K06 + K08 + K02 + K01 + 18 Brains build projects"), Projected.IsSuccess()))
    {
        return false;
    }
    const FLDAttributeProjection Proj = Projected.Value.GetValue();
    Record.Projection = Proj;
    FLDBodyCombatState& HolderBody = F.Body(Holder);
    HolderBody.BuildProjection = HolderBody.AttributeProjection = Proj;
    HolderBody.Resources.MomentumP2 = 10000;
    Record.Tracks.Reset();
    TrackOf(F, Holder, TEXT("active_hose_down"), 0);
    TrackOf(F, Holder, TEXT("active_elbow"), 9000);

    // Prime Target with Rot at t=1000 so paid Hose (Wet) triggers Ferment, then re-prime Rot at t=1600 before K06 repeat!
    F.Now(1000);
    if (!TestTrue(TEXT("Prime Rot before paid cast"),
        FAccess::ApplyReactionElement(*F.Driver, F.Body(Target), ELDCombatElement::Rot, Holder,
            SourceOf(ELDCombatSourceKind::Learned, TEXT("active_elbow")), 1000, Error)))
    {
        AddError(Error);
        return false;
    }
    FLDCombatAction CastAction;
    CastAction.Kind = ELDCombatActionKind::Ability;
    CastAction.Token = 1;
    CastAction.Entry = ELDCombatEntry::Q;
    CastAction.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("active_hose_down"));
    CastAction.Direction = FVector(1., 0., 0.);
    CastAction.StartedAtMs = CastAction.ReleaseAtMs = 1000;
    ELDCombatReject Reject = ELDCombatReject::None;
    if (!TestTrue(FString::Printf(TEXT("Paid Hose releases (reject=%d): %s"), int32(Reject), *Error),
        FAccess::ReleaseAbility(*F.Driver, F.Actor(Holder), HolderBody, CastAction, Reject, Error) && Reject == ELDCombatReject::None)
        || !TestTrue(TEXT("Paid Hose hit settles: ") + Error, FAccess::ApplyPendingHits(*F.Driver, 1000, Error)))
    {
        return false;
    }
    const int64 PaidHoseReadyAt = TrackOf(F, Holder, TEXT("active_hose_down"), Record.Tracks[0].ReadyAtMs).ReadyAtMs;
    const int64 ElbowReadyAfterPaid = Record.Tracks[1].ReadyAtMs;
    const int64 TargetHpAfterPaid = F.Body(Target).Resources.HpP2;
    TestTrue(TEXT("Paid cast reduced cooling Elbow via K01 + Brains"), ElbowReadyAfterPaid < 9000);

    // Advance past reaction lock on a fresh chain: cast #2 has its paid cast miss (aimed away), and its +600ms free K06
    // auto-recast hits Rot-marked Target (re-aimed by moving Target into the +Y line) so bExemptAvailable is true on the
    // free repeat and Y05 deterministically triggers a secondary reaction!
    bool bSawRepeatY05Secondary = false;
    for (int32 Seed = 1; Seed <= 16 && !bSawRepeatY05Secondary; ++Seed)
    {
        const int64 CastAtMs = 3000 + Seed * 2000;
        FAccess::SeedCritRandom(*F.Driver, Seed);
        F.Place(Target, 300., 0.); // Out of +Y line during paid cast so paid cast does not consume chain Y05 exemption!
        F.Now(CastAtMs);
        TrackOf(F, Holder, TEXT("active_hose_down"), 0);
        TrackOf(F, Holder, TEXT("active_elbow"), CastAtMs + 8000);
        HolderBody.Resources.MomentumP2 = 10000;
        FLDCombatAction AimY = CastAction;
        AimY.Token = uint64(10 + Seed);
        AimY.Direction = FVector(0., 1., 0.);
        AimY.StartedAtMs = AimY.ReleaseAtMs = CastAtMs;
        Reject = ELDCombatReject::None;
        if (!TestTrue(TEXT("Second paid Hose releases cleanly: ") + Error,
            FAccess::ReleaseAbility(*F.Driver, F.Actor(Holder), HolderBody, AimY, Reject, Error) && Reject == ELDCombatReject::None)
            || !TestTrue(TEXT("Second paid Hose settles: ") + Error, FAccess::ApplyPendingHits(*F.Driver, CastAtMs, Error)))
        {
            return false;
        }
        const int64 RepeatAtMs = CastAtMs + 600;
        const int64 HoseReadyBeforeRepeat = Record.Tracks[0].ReadyAtMs;
        const int64 ElbowReadyBeforeRepeat = Record.Tracks[1].ReadyAtMs;
        F.Place(Target, 0., 300.); // Step into the +Y line before the +600ms free K06 auto-recast!
        F.Now(RepeatAtMs);
        F.Body(Target).ReactionLockedUntilMs = 0;
        F.Body(Target).ElementMark = FLDCombatElementMark();
        F.Body(Target).Burn = FLDCombatBurn();
        FAccess::GroundStates(*F.Driver).Reset();
        FAccess::Fogs(*F.Driver).Reset();
        if (!TestTrue(TEXT("Prime Rot before free K06 repeat"),
            FAccess::ApplyReactionElement(*F.Driver, F.Body(Target), ELDCombatElement::Rot, Holder,
                SourceOf(ELDCombatSourceKind::Learned, TEXT("active_elbow")), RepeatAtMs, Error)))
        {
            AddError(Error);
            return false;
        }
        HolderBody.Resources.MomentumP2 = 2000;
        FAccess::Reactions(*F.Driver).Reset();
        const int64 HpBeforeRepeat = F.Body(Target).Resources.HpP2;
        if (!TestTrue(TEXT("Free K06 auto-recast runs at +600ms: ") + Error, FAccess::RunAutoRecasts(*F.Driver, RepeatAtMs, Error))
            || !TestTrue(TEXT("Free K06 auto-recast hit settles: ") + Error, FAccess::ApplyPendingHits(*F.Driver, RepeatAtMs, Error)))
        {
            return false;
        }
        const int32 RepeatReactions = FAccess::Reactions(*F.Driver).Num();
        const int64 ReactionBaseGain = int64(RepeatReactions) * F.Catalog->Get().Parameters.Momentum.ReactionP2;
        TestTrue(TEXT("Free K06 repeat dealt scaled damage to Target"), F.Body(Target).Resources.HpP2 < HpBeforeRepeat);
        TestEqual(TEXT("Free K06 repeat + Y05 preserve K08 host cooldown ReadyAtMs without refunding CD"),
            Record.Tracks[0].ReadyAtMs, HoseReadyBeforeRepeat);
        TestEqual(TEXT("Free K06 repeat + Y05 grant zero K01/Brains cooldown cuts to cooling skills"),
            Record.Tracks[1].ReadyAtMs, ElbowReadyBeforeRepeat);
        TestEqual(TEXT("Free K06 repeat + Y05 grant zero unpaid K02/SkillHit/Brains-cast momentum refunds"),
            HolderBody.Resources.MomentumP2, 2000 + ReactionBaseGain);
        if (RepeatReactions >= 2)
        {
            bSawRepeatY05Secondary = true;
        }
    }
    TestTrue(TEXT("Free K06 repeat deterministically exercised Y05 secondary reaction without Brains refund"), bSawRepeatY05Secondary);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK08Test, "Lockdown.Rules.Combat.Cards.K08",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK08Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_again_now"), ELDDemoEffectOp::CooldownCost, ELDCardTargetKind::Skill}, [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
{
    FLDCombatActiveTerms Plain, Terms;
    if (!ActiveTerms(*this, F, CardHost, Plain) || !HostTerms(*this, F, Holder, Terms)) { return false; }
    // Copies add into one multiplier: x(1 - 0.35 n) on the cooldown, x(1 + 0.5 n) on the cost.
    const int64 Cooldown = Plain.Values.CooldownMs * (10000 - 3500 * Copies) / 10000;
    const int64 Cost = Plain.Values.MomentumCostP2 * (10000 + 5000 * Copies) / 10000;
    return TestTrue(FString::Printf(TEXT("K08 x%d: cooldown %lld -> %lld (want %lld), cost %lld -> %lld (want %lld)"), Copies,
        Plain.Values.CooldownMs, Terms.Values.CooldownMs, Cooldown, Plain.Values.MomentumCostP2, Terms.Values.MomentumCostP2, Cost),
        FMath::Abs(Terms.Values.CooldownMs - Cooldown) <= 1 && FMath::Abs(Terms.Values.MomentumCostP2 - Cost) <= 1);
});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK09Test, "Lockdown.Rules.Combat.Cards.K09",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK09Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_big_one"), ELDDemoEffectOp::CooldownCost, ELDCardTargetKind::Skill}, [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
{
    FLDCombatActiveTerms Plain, Terms;
    if (!ActiveTerms(*this, F, CardHost, Plain) || !HostTerms(*this, F, Holder, Terms)) { return false; }
    TArray<FLDPassiveEffectRef> Factors;
    FString Error;
    FAccess::Collect(*F.Driver, F.Body(Holder).AttributeProjection, ELDDemoEffectOp::SkillDamageFactor, Factors, Error);
    const int64 Cooldown = Plain.Values.CooldownMs * (10000 + 5000 * Copies) / 10000;
    return TestTrue(TEXT("K09: cooldown +50% per copy and one x1.8 factor per copy under the card's key"),
        FMath::Abs(Terms.Values.CooldownMs - Cooldown) <= 1 && Factors.Num() == Copies
        && Algo::AllOf(Factors, [](const FLDPassiveEffectRef& Ref) { return Ref.Key == FName(TEXT("card_big_one")) && Ref.Effect.RatioBp == 8000; }));
});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK12Test, "Lockdown.Rules.Combat.Cards.K12",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK12Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_blood_price"), ELDDemoEffectOp::HpCost, ELDCardTargetKind::Skill}, [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
{
    FLDCombatActiveTerms Terms;
    return HostTerms(*this, F, Holder, Terms) && TestTrue(TEXT("K12: the skill pays 0.25% max HP per momentum instead"),
        Terms.HPCostBpPerMomentum == 25 * Copies);
});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK13Test, "Lockdown.Rules.Combat.Cards.K13",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK13Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_lend_fist"), ELDDemoEffectOp::SkillAdRider, ELDCardTargetKind::Skill});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK15Test, "Lockdown.Rules.Combat.Cards.K15",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK15Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_hurt_heal"), ELDDemoEffectOp::SkillLifesteal, ELDCardTargetKind::Skill});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK16Test, "Lockdown.Rules.Combat.Cards.K16",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK16Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_held_shot"), ELDDemoEffectOp::IdleReadyAmp, ELDCardTargetKind::Skill});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK17Test, "Lockdown.Rules.Combat.Cards.K17",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK17Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_practice"), ELDDemoEffectOp::SkillGrowth, ELDCardTargetKind::Skill});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK25Test, "Lockdown.Rules.Combat.Cards.K25",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK25Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_blast_reload"), ELDDemoEffectOp::ReactionHaste, ELDCardTargetKind::Skill});
}

// The dash cards.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleD01Test, "Lockdown.Rules.Combat.Cards.D01",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleD01Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_bump_reset"), ELDDemoEffectOp::DashContactReset, ELDCardTargetKind::Dash});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleD02Test, "Lockdown.Rules.Combat.Cards.D02",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleD02Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_bump_again"), ELDDemoEffectOp::HitHasteOther, ELDCardTargetKind::Dash});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleD03Test, "Lockdown.Rules.Combat.Cards.D03",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleD03Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_dash_punch"), ELDDemoEffectOp::EmpowerBasic, ELDCardTargetKind::Dash});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleD05Test, "Lockdown.Rules.Combat.Cards.D05",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleD05Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_double_dash"), ELDDemoEffectOp::DashSplit, ELDCardTargetKind::Dash});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleD06Test, "Lockdown.Rules.Combat.Cards.D06",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleD06Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_pass_through"), ELDDemoEffectOp::DashPhase, ELDCardTargetKind::Dash});
}
// The body cards.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY01Test, "Lockdown.Rules.Combat.Cards.Y01",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY01Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_spiky_hide"), ELDDemoEffectOp::Thorns, ELDCardTargetKind::Body}, [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
{
    // A direct hit on the holder queues one magic reflection to the attacker at 25% per copy of the damage it dealt.
    const FLDCombatBodyRef Attacker = F.AddBody();
    FString Error;
    FAccess::PendingHits(*F.Driver).Reset();
    const int64 Before = F.Body(Holder).Resources.HpP2;
    if (!TestTrue(TEXT("Y01: the hit applies: ") + Error, F.Apply(FFixture::Hit(Attacker, Holder, 20000), Error))) { return false; }
    const int64 Dealt = Before - F.Body(Holder).Resources.HpP2;
    const TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    const FLDCombatHit* Reflect = Pending.FindByPredicate([](const FLDCombatHit& Hit) { return Hit.bReflect; });
    bool bGood = TestTrue(FString::Printf(TEXT("Y01 x%d: one magic reflection of 25%% per copy to the attacker"), Copies),
        Reflect && Reflect->Target.Victim == Attacker.Victim && Reflect->DamageType == ELDDemoDamageType::Magical
        && Reflect->BaseP2 == Dealt * 2500 * Copies / 10000);
    bGood &= TestTrue(TEXT("Y01: a reflection never lifesteals"), Reflect && !Reflect->bLifesteal && Reflect->LifestealRatioBp == 0);
    if (Copies == 1)
    {
        TSharedPtr<const FLDDemoContentSnapshot> RuntimeSnap;
        FString LoadErr;
        if (TestTrue(TEXT("Y01 runtime content loads for display check"), LDDemoEntry::LoadRuntimeContent(RuntimeSnap, LoadErr) && RuntimeSnap.IsValid()))
        {
            const FLDDemoDisplayDefinition* Disp = RuntimeSnap->Get().Display.FindByPredicate(
                [](const FLDDemoDisplayDefinition& Row) { return Row.Id == TEXT("card_spiky_hide"); });
            bGood &= TestTrue(TEXT("Y01 display text states reflection cannot lifesteal or crit"),
                Disp && Disp->DescriptionText.Contains(TEXT("反弹不能吸血，不会暴击")));
        }
    }
    // A reflection is never reflected back.
    if (Reflect)
    {
        const FLDCombatHit Back = *Reflect;
        FAccess::PendingHits(*F.Driver).Reset();
        bGood &= TestTrue(TEXT("Y01: the reflection applies: ") + Error, F.Apply(Back, Error))
            && TestFalse(TEXT("Y01: a reflection does not reflect"), FAccess::PendingHits(*F.Driver).ContainsByPredicate(
                [](const FLDCombatHit& Hit) { return Hit.bReflect; }));
    }
    return bGood;
});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY02Test, "Lockdown.Rules.Combat.Cards.Y02",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY02Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_takedown"), ELDDemoEffectOp::TakedownReset, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY03Test, "Lockdown.Rules.Combat.Cards.Y03",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY03Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_hang_on"), ELDDemoEffectOp::LastStand, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY04Test, "Lockdown.Rules.Combat.Cards.Y04",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY04Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_reaction_refund"), ELDDemoEffectOp::ReactionMomentum, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY05Test, "Lockdown.Rules.Combat.Cards.Y05",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY05Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    if (!RunCardRule(*this, {TEXT("card_wave_after"), ELDDemoEffectOp::ReactionElement, ELDCardTargetKind::Body}))
    {
        return false;
    }
    // Regression: when Water + Rot triggers Ferment (leaving Rot and starting the 500ms reaction lock), card_wave_after draws
    // from full Choices (excluding Water) while the chain exemption is available so a secondary reaction can actually fire.
    bool bSawSecondaryReaction = false;
    bool bSawMethane = false;
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        FAccess::SeedCritRandom(*F.Driver, 1337);
        const FLDCombatBodyRef Holder = F.AddBody();
        F.Place(Holder, 0., 0.);
        const FLDCombatBodyRef Target = F.AddBody(ELDVictimKind::Contender, 5000000);
        F.Place(Target, 600., 0.);
        if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_wave_after"), ELDCardTargetKind::Body}})) { return false; }
        const FLDCombatSourceRef Src = SourceOf(ELDCombatSourceKind::Learned, TEXT("active_snark_bolt"));
        for (int32 Trial = 0; Trial < 32 && (!bSawSecondaryReaction || !bSawMethane); ++Trial)
        {
            const int64 AtMs = 2000 + Trial * 1000;
            FAccess::SetNow(*F.Mode, AtMs);
            FAccess::Reactions(*F.Driver).Reset();
            FAccess::GroundStates(*F.Driver).Reset();
            FAccess::Fogs(*F.Driver).Reset();
            FAccess::PendingHits(*F.Driver).Reset();
            FLDBodyCombatState& TargetState = F.Body(Target);
            TargetState.ElementMark = FLDCombatElementMark();
            TargetState.Burn = FLDCombatBurn();
            TargetState.ReactionLockedUntilMs = 0;
            TargetState.WaveAfterExemptChainId.Invalidate();
            FString Error;
            if (!FAccess::ApplyReactionElement(*F.Driver, TargetState, ELDCombatElement::Rot, Holder, Src, AtMs, Error)
                || !FAccess::ApplyReactionElement(*F.Driver, TargetState, ELDCombatElement::Water, Holder, Src, AtMs, Error)
                || !FAccess::AdvanceElements(*F.Driver, AtMs, Error))
            {
                AddError(Error);
                return false;
            }
            const TArray<FLDCombatReactionFact>& Facts = FAccess::Reactions(*F.Driver);
            if (Facts.Num() >= 2)
            {
                bSawSecondaryReaction = true;
                bSawMethane |= Facts.ContainsByPredicate([](const FLDCombatReactionFact& Fact)
                    { return Fact.Kind == ELDCombatReaction::Methane; });
            }
        }
    }
    TestTrue(TEXT("card_wave_after exercises Fire+Rot Methane AoE cleanly in sight world"), bSawMethane);
    return TestTrue(TEXT("card_wave_after triggers an exempted secondary reaction after Ferment leaves Rot"), bSawSecondaryReaction)
        && bSawMethane;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY07Test, "Lockdown.Rules.Combat.Cards.Y07",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY07Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_hard_skin"), ELDDemoEffectOp::TriggeredShield, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY08Test, "Lockdown.Rules.Combat.Cards.Y08",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY08Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_ball_kick"), ELDDemoEffectOp::KnockbackImpact, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY09Test, "Lockdown.Rules.Combat.Cards.Y09",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY09Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_skill_crit"), ELDDemoEffectOp::SkillCrit, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY10Test, "Lockdown.Rules.Combat.Cards.Y10",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY10Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_skill_drain"), ELDDemoEffectOp::LifestealSkills, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY13Test, "Lockdown.Rules.Combat.Cards.Y13",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY13Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_thick_hide"), ELDDemoEffectOp::ArmorToHp, ELDCardTargetKind::Body}, [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
{
    const FLDAttributeProjectionResult Plain = ProjectCards(*F.Catalog, 6, {});
    const FLDAttributeProjection& With = F.Body(Holder).AttributeProjection;
    if (!TestTrue(TEXT("Y13: the bare build projects"), Plain.IsSuccess())) { return false; }
    // Six max HP per armor point per copy (P2 units on both sides).
    const int64 Expected = Plain.Value->Final.MaxHPP2 + Plain.Value->Final.ArmorP2 * 6 * Copies;
    return TestTrue(FString::Printf(TEXT("Y13 x%d: max HP %lld -> %lld (want %lld)"), Copies, Plain.Value->Final.MaxHPP2,
        With.Final.MaxHPP2, Expected), FMath::Abs(With.Final.MaxHPP2 - Expected) <= Copies);
});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY14Test, "Lockdown.Rules.Combat.Cards.Y14",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY14Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_overfed"), ELDDemoEffectOp::OverhealShield, ELDCardTargetKind::Body},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
        {
            FLDBodyCombatState& Body = F.Body(Holder);
            Body.Shield.Reset();
            Body.ShieldLayers.Reset();
            Body.Resources.ShieldP2 = 0;
            Body.Resources.HpP2 = Body.Resources.MaxHpP2;
            const int64 CapP2 = (Body.Resources.MaxHpP2 / 10000) * (3000 * Copies)
                + ((Body.Resources.MaxHpP2 % 10000) * (3000 * Copies)) / 10000;
            F.Now(1000);
            // Repeated full-HP overheals must strictly cap card_overfed shield at 30% MaxHP per copy and refresh expiry.
            FAccess::Heal(*F.Driver, Body, CapP2 * 6 / 10);
            const int64 FirstShield = Body.Resources.ShieldP2;
            F.Now(2500);
            FAccess::Heal(*F.Driver, Body, CapP2);
            F.Now(4000);
            FAccess::Heal(*F.Driver, Body, CapP2);
            bool bGood = TestTrue(FString::Printf(TEXT("Y14 x%d: partial overheal grants %lld (< cap %lld)"), Copies, FirstShield, CapP2),
                FirstShield > 0 && FirstShield < CapP2);
            bGood &= TestEqual(FString::Printf(TEXT("Y14 x%d: repeated overheals strictly cap at 30%% MaxHP per copy"), Copies),
                Body.Resources.ShieldP2, CapP2);
            bGood &= TestTrue(TEXT("Y14: latest overheal refreshes shield expiry to Now + 5000 ms"),
                Body.Shield.IsSet() && Body.Shield->ExpiresAtMs == 9000);
            // Independent shield layers from another source stack freely without being eaten or inflating card_overfed's cap.
            FString Error;
            bGood &= TestTrue(TEXT("Y14: independent shield grants cleanly"), FAccess::GrantShield(*F.Driver, Body, 5000, 4000, Error));
            bGood &= TestEqual(TEXT("Y14: independent shield layer stacks on top of capped overheal shield"),
                Body.Resources.ShieldP2, CapP2 + 5000);
            F.Now(4500);
            FAccess::Heal(*F.Driver, Body, CapP2);
            bGood &= TestEqual(TEXT("Y14: overhealing at cap with another shield active adds 0 more shield"),
                Body.Resources.ShieldP2, CapP2 + 5000);
            return bGood;
        });
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY15Test, "Lockdown.Rules.Combat.Cards.Y15",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY15Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_berserk"), ELDDemoEffectOp::MissingHpAttackSpeed, ELDCardTargetKind::Body}, [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
{
    return TestEqual(TEXT("Y15: +1% attack speed per missing 1% HP per copy"),
        F.Body(Holder).AttributeProjection.MissingHPAttackSpeedBp, int64(100 * Copies));
});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY16Test, "Lockdown.Rules.Combat.Cards.Y16",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY16Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_quick_brain"), ELDDemoEffectOp::HasteMomentum, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY17Test, "Lockdown.Rules.Combat.Cards.Y17",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY17Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_punch_heal"), ELDDemoEffectOp::Lifesteal, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY19Test, "Lockdown.Rules.Combat.Cards.Y19",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY19Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_grow_fat"), ELDDemoEffectOp::HealGrowth, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY20Test, "Lockdown.Rules.Combat.Cards.Y20",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY20Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_kill_streak"), ELDDemoEffectOp::KillGrowth, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY21Test, "Lockdown.Rules.Combat.Cards.Y21",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY21Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_tough_skin"), ELDDemoEffectOp::ControlGrowth, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY22Test, "Lockdown.Rules.Combat.Cards.Y22",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY22Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_charge_up"), ELDDemoEffectOp::IdleCharge, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY25Test, "Lockdown.Rules.Combat.Cards.Y25",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY25Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    // Y25 carries the element chosen at install; the projection refuses it without one.
    bool bGood = RunCardRule(*this, {TEXT("card_live_wire"), ELDDemoEffectOp::ElementAura, ELDCardTargetKind::Body, ELDDemoElement::Water},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32)
        {
            TArray<FLDPassiveEffectRef> Refs;
            FString Error;
            FAccess::Collect(*F.Driver, F.Body(Holder).AttributeProjection, ELDDemoEffectOp::ElementAura, Refs, Error);
            return TestTrue(TEXT("Y25: the aura carries the chosen element"),
                Algo::AllOf(Refs, [](const FLDPassiveEffectRef& Ref) { return Ref.Element == ELDDemoElement::Water; }));
        });
    FFixture F;
    if (!F.Init(*this)) { return false; }
    bGood &= TestFalse(TEXT("Y25 without a chosen element is refused"),
        ProjectCards(*F.Catalog, 6, {{TEXT("card_live_wire"), ELDCardTargetKind::Body}}).IsSuccess());
    return bGood;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY26Test, "Lockdown.Rules.Combat.Cards.Y26",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY26Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_long_soak"), ELDDemoEffectOp::ElementDuration, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY27Test, "Lockdown.Rules.Combat.Cards.Y27",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY27Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_louder_blast"), ELDDemoEffectOp::ReactionFactor, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY28Test, "Lockdown.Rules.Combat.Cards.Y28",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY28Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_endless_burn"), ELDDemoEffectOp::BurnCap, ELDCardTargetKind::Body});
}

// ---- Spec §3.7 multiplicative damage and §3.8 chain guard ----
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageFactorProductTest, "Lockdown.Rules.Combat.Damage.FactorProduct",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageFactorProductTest::RunTest(const FString& Parameters)
{
    int64 Bp = 0;
    bool bCapped = false;
    FString Error;
    // Different sources multiply: x1.8 and x1.35 is x2.43.
    bool bGood = TestTrue(TEXT("Different keys multiply"), LDTactical::DamageFactorProduct({{TEXT("card_big_one"), 8000},
        {TEXT("card_setup_line"), 3500}}, 10000000, Bp, bCapped, Error) && Bp == 24300 && !bCapped);
    bGood &= TestTrue(TEXT("No factor is x1"), LDTactical::DamageFactorProduct({}, 10000000, Bp, bCapped, Error) && Bp == 10000);
    bGood &= TestFalse(TEXT("A negative factor is refused"), LDTactical::DamageFactorProduct({{TEXT("bad"), -1}}, 10000000, Bp, bCapped, Error));
    bGood &= TestFalse(TEXT("An unnamed factor is refused"), LDTactical::DamageFactorProduct({{NAME_None, 100}}, 10000000, Bp, bCapped, Error));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageSameCardAddsTest, "Lockdown.Rules.Combat.Damage.SameCardAdds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageSameCardAddsTest::RunTest(const FString& Parameters)
{
    int64 Bp = 0;
    bool bCapped = false;
    FString Error;
    // Two copies of one card add into one multiplier (1 + 0.8 + 0.8 = x2.6), not x1.8 x1.8 = x3.24.
    bool bGood = TestTrue(TEXT("Copies of one card add"), LDTactical::DamageFactorProduct({{TEXT("card_big_one"), 8000},
        {TEXT("card_big_one"), 8000}}, 10000000, Bp, bCapped, Error) && Bp == 26000);
    bGood &= TestTrue(TEXT("Grouping ignores order"), LDTactical::DamageFactorProduct({{TEXT("card_big_one"), 8000},
        {TEXT("card_setup_line"), 3500}, {TEXT("card_big_one"), 8000}}, 10000000, Bp, bCapped, Error) && Bp == 35100);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageTechCapTest, "Lockdown.Rules.Combat.Damage.TechCap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageTechCapTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const int64 Cap = Catalog->Get().Parameters.DamageFactorTechCapBp;
    bool bGood = TestEqual(TEXT("The technical cap is x1000"), Cap, int64(10000000));
    // Twenty x4 sources overflow any real hit: the product stops at the cap and reports it, never wraps.
    TArray<FLDDamageFactor> Many;
    for (int32 Index = 0; Index < 20; ++Index) { Many.Add({FName(*FString::Printf(TEXT("factor_%d"), Index)), 30000}); }
    int64 Bp = 0;
    bool bCapped = false;
    FString Error;
    bGood &= TestTrue(TEXT("An extreme product stops at the cap"), LDTactical::DamageFactorProduct(Many, Cap, Bp, bCapped, Error)
        && Bp == Cap && bCapped);
    bGood &= TestTrue(TEXT("Below the cap nothing is capped"), LDTactical::DamageFactorProduct({{TEXT("one"), 30000}}, Cap, Bp, bCapped, Error)
        && Bp == 40000 && !bCapped);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDChainGuardTest, "Lockdown.Rules.Combat.Chain.Guard",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDChainGuardTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoContentParameters& P = F.Catalog->Get().Parameters;
    const FLDCombatBodyRef Holder = F.AddBody(ELDVictimKind::Contender, 100000000);
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_spiky_hide"), ELDCardTargetKind::Body}})) { return false; }
    TArray<FLDCombatBodyRef> Attackers;
    // Each hit on the holder derives one reflection: more derived effects than one step allows.
    TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    Pending.Reset();
    const int32 Hits = P.ChainMaxEffectsPerStep + 4;
    for (int32 Index = 0; Index < Hits; ++Index)
    {
        const FLDCombatBodyRef Attacker = F.AddBody(ELDVictimKind::Contender, 100000000);
        Pending.Add(FFixture::Hit(Attacker, Holder, 1000));
        Pending.Last().HitId = FGuid::NewGuid();
    }
    bool bGood = Drain(*this, F);
    bGood &= TestEqual(TEXT("Past CHAIN.MaxEffectsPerStep the derived effects wait for the next step"), Pending.Num(), 4);
    bGood &= Drain(*this, F) && TestEqual(TEXT("The next step takes the rest"), Pending.Num(), 0);
    // A hit already at the depth limit derives nothing more.
    const FLDCombatBodyRef Deep = F.AddBody(ELDVictimKind::Contender, 100000000);
    FLDCombatHit AtLimit = FFixture::Hit(Deep, Holder, 1000);
    AtLimit.HitId = FGuid::NewGuid();
    AtLimit.ChainDepth = uint8(P.ChainMaxDepth);
    Pending.Add(AtLimit);
    bGood &= Drain(*this, F) && TestEqual(TEXT("Past CHAIN.MaxDepth nothing is derived"), Pending.Num(), 0)
        && TestTrue(TEXT("The deep hit itself still landed"), F.Body(Holder).Resources.HpP2 < 100000000);
    return bGood;
}


namespace LDBuildPrimitivesTests
{
// Issue #287 P4: one element of Kind from From on To (fire is one burn layer), and the applier record of a body.
FLDCombatHit ElementHit(const FLDCombatBodyRef& From, const FLDCombatBodyRef& To, ELDCombatElement Kind)
{
    FLDCombatHit Hit = FFixture::Hit(From, To, 0);
    if (Kind == ELDCombatElement::Fire) { Hit.BurnStacks = 1; }
    else { Hit.NativeElements = LDCombatElements::Bit(Kind); }
    return Hit;
}

FLDElementApplier ApplierOf(FFixture& F, const FLDCombatBodyRef& Ref)
{
    FLDElementApplier Out;
    Out.SourceEntity = Ref.Victim.EntityId;
    Out.SourceBody = Ref;
    Out.CreditOwner = Ref.Victim.EntityId;
    Out.Level = 1;
    return Out;
}

const FLDGroundState* GroundOf(FFixture& F, ELDGroundStateKind Kind)
{
    return FAccess::GroundStates(*F.Driver).FindByPredicate([Kind](const FLDGroundState& Row) { return Row.Kind == Kind; });
}

const FLDCombatHit* PendingOn(FFixture& F, const FLDCombatBodyRef& Target, TFunctionRef<bool(const FLDCombatHit&)> Match)
{
    return FAccess::PendingHits(*F.Driver).FindByPredicate([&](const FLDCombatHit& Hit) { return Hit.Target == Target && Match(Hit); });
}
}

// Spec §8.2: the 5 x 5 table (either order, the same element or none never reacts) and every one of the ten reactions
// committed on a real target: its kind and consumed element, the primary hit's multiple of R (R = 30 at
// level 1 without AP), its control or status, the splash around it, the ground state it leaves and the trigger's momentum.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDElementsMatrixTest, "Lockdown.Rules.Combat.Elements.Matrix",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDElementsMatrixTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    using E = ELDCombatElement;
    using R = ELDCombatReaction;
    using G = ELDGroundStateKind;
    struct FCase { E Held; E Incoming; R Kind; };
    const FCase Cases[] = {
        {E::Fire, E::Water, R::Fog}, {E::Fire, E::Shock, R::Overload}, {E::Fire, E::Chill, R::Melt}, {E::Fire, E::Rot, R::Methane},
        {E::Water, E::Shock, R::Conduct}, {E::Water, E::Chill, R::Freeze}, {E::Water, E::Rot, R::Ferment},
        {E::Shock, E::Chill, R::Shatter}, {E::Shock, E::Rot, R::Corrode}, {E::Chill, E::Rot, R::Frostbite}};
    for (const FCase& Case : Cases)
    {
        TestTrue(FString::Printf(TEXT("%s either way"), LDCombatElements::ReactionName(Case.Kind)),
            LDCombatElements::ReactionOf(Case.Held, Case.Incoming) == Case.Kind
            && LDCombatElements::ReactionOf(Case.Incoming, Case.Held) == Case.Kind);
    }
    TestTrue(TEXT("The same element or none never reacts"), LDCombatElements::ReactionOf(E::Rot, E::Rot) == R::None
        && LDCombatElements::ReactionOf(E::None, E::Chill) == R::None);
    for (const FCase& Case : Cases)
    {
        const FString Name = LDCombatElements::ReactionName(Case.Kind);
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef A = F.AddBody(), T = F.AddBody(), O = F.AddBody();
        F.Place(A, -400, 0);
        F.Place(T, 0, 0);
        F.Place(O, 150, 0);
        FString Error;
        if (!TestTrue(Name + TEXT(": the held element lands: ") + Error, F.Apply(ElementHit(A, T, Case.Held), Error))) { return false; }
        if (Case.Kind == R::Conduct && !TestTrue(TEXT("The bystander is wet"), F.Apply(ElementHit(A, O, E::Water), Error))) { return false; }
        FAccess::PendingHits(*F.Driver).Reset();
        FAccess::Reactions(*F.Driver).Reset();
        const int64 MomentumBefore = F.Body(A).Resources.MomentumP2;
        if (!TestTrue(Name + TEXT(": the incoming element lands: ") + Error, F.Apply(ElementHit(A, T, Case.Incoming), Error))) { return false; }
        const TArray<FLDCombatReactionFact>& Facts = FAccess::Reactions(*F.Driver);
        if (!TestTrue(Name + TEXT(": one reaction of this kind, consuming the held element, triggered by A"), Facts.Num() == 1
            && Facts[0].Kind == Case.Kind && Facts[0].Consumed == Case.Held && Facts[0].TriggerEntity == A.Victim.EntityId)) { continue; }
        TestEqual(Name + TEXT(": the trigger gains MOMENTUM.Reaction"), F.Body(A).Resources.MomentumP2 - MomentumBefore,
            F.Catalog->Get().Parameters.Momentum.ReactionP2);
        const FLDCombatHit* Main = PendingOn(F, T, [&Case](const FLDCombatHit& Hit) { return Hit.ReactionKind == Case.Kind && Hit.ReactionConsumed == Case.Held; });
        if (!TestNotNull(Name + TEXT(": the primary reaction hit"), Main)) { continue; }
        const FLDCombatHit* Splash = PendingOn(F, O, [&Case](const FLDCombatHit& Hit) { return Hit.ReactionKind == Case.Kind; });
        const FLDBodyCombatState& Body = F.Body(T);
        const int64 Now = F.Mode->GetAuthorityNowMs();
        switch (Case.Kind)
        {
        case R::Fog: TestTrue(Name + TEXT(": R and a fog"), Main->BaseP2 == 3000 && FAccess::Fogs(*F.Driver).Num() == 1); break;
        case R::Overload: TestTrue(Name + TEXT(": 1.5 R, two breach, R on the bystander"), Main->BaseP2 == 4500 && Main->BreachStacks == 2
            && Splash && Splash->BaseP2 == 3000); break;
        case R::Melt: TestTrue(Name + TEXT(": 2 R and a puddle at the foot"), Main->BaseP2 == 6000 && GroundOf(F, G::Puddle)
            && LDCombatElements::GroundContains(*GroundOf(F, G::Puddle), F.Foot(T))); break;
        case R::Methane: TestTrue(Name + TEXT(": 1.5 R, two new burn layers, R on the bystander"), Main->BaseP2 == 4500
            && Body.Burn.Layers.Num() == 2 && Splash && Splash->BaseP2 == 3000); break;
        case R::Conduct: TestTrue(Name + TEXT(": 1.5 R and a slow; the wet bystander pays R with its wet"), Main->BaseP2 == 4500
            && Main->SlowBp == 3000 && Main->SlowDurationMs == 1500 && Splash && Splash->BaseP2 == 3000
            && F.Body(O).ElementMark.Kind == E::None); break;
        case R::Freeze: TestTrue(Name + TEXT(": R and a 1.2 s root"), Main->RootDurationMs == 1200 && Main->BaseP2 == 3000); break;
        case R::Ferment: TestTrue(Name + TEXT(": R and an 8 s rot cutting 60%"), Main->BaseP2 == 3000 && Body.ElementMark.Kind == E::Rot
            && Body.ElementMark.HealCutBp == 6000 && Body.ElementMark.ExpiresAtMs == Now + 8000); break;
        case R::Shatter: TestTrue(Name + TEXT(": R and the next skill hit takes +50% within 4 s"), Main->BaseP2 == 3000
            && Body.ShatterBp == 5000 && Body.ShatterUntilMs == Now + 4000); break;
        case R::Corrode: TestTrue(Name + TEXT(": R and five breach for 6 s"), Main->BaseP2 == 3000 && Main->BreachStacks == 5
            && Main->BreachMs == 6000); break;
        case R::Frostbite: TestTrue(Name + TEXT(": R and attack speed -40% for 4 s"), Main->BaseP2 == 3000 && Main->AttackSlowBp == 4000
            && Main->AttackSlowMs == 4000); break;
        default: break;
        }
        if (Case.Kind != R::Overload && Case.Kind != R::Methane && Case.Kind != R::Conduct)
        { TestNull(Name + TEXT(": no splash"), Splash); }
    }
    return true;
}

// Spec §8.1 shock: the holder's every third direct hit strikes 0.5 R on it and on the applier's other enemies within 350 cm;
// status damage and the strikes themselves never count.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDElementsShockTest, "Lockdown.Rules.Combat.Elements.Shock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDElementsShockTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef A = F.AddBody(), T = F.AddBody(), O = F.AddBody(), B = F.AddBody();
    F.Place(A, -400, 0);
    F.Place(T, 0, 0);
    F.Place(O, 150, 0);
    F.Place(B, 0, 600);
    FString Error;
    FLDBodyCombatState& Body = F.Body(T);
    TestTrue(TEXT("A shocks T for 4 s"), F.Apply(ElementHit(A, T, ELDCombatElement::Shock), Error)
        && Body.ElementMark.Kind == ELDCombatElement::Shock && Body.ElementMark.ExpiresAtMs == 5000 && Body.ElementMark.ShockHits == 0);
    TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    Pending.Reset();
    const auto Strikes = [&Pending]() { return Pending.FilterByPredicate([](const FLDCombatHit& Hit) { return Hit.bOverchargeDischarge; }); };
    TestTrue(TEXT("Two direct hits only count"), F.Apply(FFixture::Hit(B, T, 1000), Error) && F.Apply(FFixture::Hit(B, T, 1000), Error)
        && Strikes().IsEmpty() && Body.ElementMark.ShockHits == 2);
    FLDCombatHit Settle = FFixture::Hit(B, T, 1000);
    Settle.bStatusSettle = true;
    TestTrue(TEXT("Status damage never counts"), F.Apply(Settle, Error) && Body.ElementMark.ShockHits == 2 && Strikes().IsEmpty());
    TestTrue(TEXT("The third direct hit strikes"), F.Apply(FFixture::Hit(B, T, 1000), Error));
    const TArray<FLDCombatHit> Struck = Strikes();
    TestTrue(TEXT("0.5 R on the holder and on A's other enemy within 350 cm, both A's status damage; the far enemy is spared"),
        Struck.Num() == 2 && Algo::AllOf(Struck, [&A](const FLDCombatHit& Hit)
        { return Hit.BaseP2 == 1500 && Hit.SourceEntity == A.Victim.EntityId && Hit.bStatusSettle; })
        && Struck.ContainsByPredicate([&T](const FLDCombatHit& Hit) { return Hit.Target == T; })
        && Struck.ContainsByPredicate([&O](const FLDCombatHit& Hit) { return Hit.Target == O; }));
    TestEqual(TEXT("The count starts again"), Body.ElementMark.ShockHits, 0);
    TestTrue(TEXT("The strikes land without counting"), F.Flush(Error) && Body.ElementMark.ShockHits == 0);
    Body.Branch.OverchargeUntilMs = 3000;
    TestTrue(TEXT("While overcharged (S10 B1) the count stands still"), F.Apply(FFixture::Hit(A, T, 0), Error) && Body.ElementMark.ShockHits == 0);
    return true;
}

// Spec §8.1 rot: new heals and shields are cut 25%; it ticks (3 + 0.03 AP) x 0.5 every 0.5 s for 4 s, credited to its
// applier; a refresh keeps the stronger cut and its rhythm; S21 carries rot instead of the retired grievous.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDElementsRotTest, "Lockdown.Rules.Combat.Elements.Rot",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDElementsRotTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef A = F.AddBody(), T = F.AddBody(ELDVictimKind::Contender, 1000000);
    FLDBodyCombatState& Body = F.Body(T);
    FString Error;
    TestTrue(TEXT("A rots T: a 25% cut for 4 s, its first tick 0.5 s later"), F.Apply(ElementHit(A, T, ELDCombatElement::Rot), Error)
        && Body.ElementMark.Kind == ELDCombatElement::Rot && Body.ElementMark.HealCutBp == 2500 && Body.ElementMark.ExpiresAtMs == 5000
        && Body.ElementMark.NextTickMs == 1500);
    TArray<FLDObservedStatus> Statuses;
    FAccess::KeywordStatuses(*F.Driver, Body, 1000, Statuses);
    TestNotNull(TEXT("Observers see the rot"), FFixture::FindStatus(Statuses, ELDDemoStatusId::Rotten));
    TestTrue(TEXT("A new 100 shield arrives as 75"), FAccess::GrantShield(*F.Driver, Body, 10000, 1000, Error) && Body.Resources.ShieldP2 == 7500);
    Body.Resources.HpP2 = 500000;
    TestTrue(TEXT("A 100 heal arrives as 75"), FAccess::Heal(*F.Driver, Body, 10000) && Body.Resources.HpP2 == 507500);
    TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
    Pending.Reset();
    F.Now(1500);
    TestTrue(TEXT("The first tick: 1.5 of A's periodic status damage"), FAccess::AdvanceElements(*F.Driver, 1500, Error)
        && Pending.Num() == 1 && Pending[0].BaseP2 == 150 && Pending[0].bPeriodic && Pending[0].bStatusSettle
        && Pending[0].SourceEntity == A.Victim.EntityId);
    FLDCombatHit Stronger = ElementHit(A, T, ELDCombatElement::Rot);
    Stronger.RotCutBp = 5000;
    TestTrue(TEXT("A stronger rot (S21 A1) keeps the cut and the rhythm"), F.Apply(Stronger, Error) && Body.ElementMark.HealCutBp == 5000
        && Body.ElementMark.NextTickMs == 2000 && Body.ElementMark.ExpiresAtMs == 5500);
    F.Now(5500);
    TestTrue(TEXT("Eight more ticks through its end, then it lapses"), FAccess::AdvanceElements(*F.Driver, 5500, Error)
        && Pending.Num() == 1 + 8 && Body.ElementMark.Kind == ELDCombatElement::None);
    const FLDDemoAbilityDefinition* Takeout = nullptr;
    TestTrue(TEXT("N3 carries rot, and its A2 branch leaves miasma"), F.Catalog->FindAbility(TEXT("active_stale_takeout"), Takeout, Error)
        && Takeout->Values.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == ELDDemoEffectOp::Rot; })
        && Takeout->Branches.ContainsByPredicate([](const FLDDemoAbilityBranch& Branch)
        {
            return Branch.Path == ELDSkillBranch::A2 && Branch.Values.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
            { return Effect.GetOp() == ELDDemoEffectOp::GroundState && Effect.GroundKind == uint8(ELDGroundStateKind::Miasma); });
        }));
    return true;
}

// Spec §8.3 "再加元素" and the standing effects: every conversion of the table (and two non-conversions), a conversion by an
// element hit on a body standing inside, each kind's tick on an enemy inside (never its owner) and ice as the authoritative
// movement parameter of an enemy on it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGroundStateTransitionsTest, "Lockdown.Rules.Combat.GroundState.Transitions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDGroundStateTransitionsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    using E = ELDCombatElement;
    using G = ELDGroundStateKind;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef A = F.AddBody(), B = F.AddBody(), Enemy = F.AddBody();
    F.Place(A, -500, -500);
    F.Place(B, -500, 500);
    F.Place(Enemy, 0, 0);
    const FVector At = F.Foot(Enemy);
    FString Error;
    TArray<FLDGroundState>& Live = FAccess::GroundStates(*F.Driver);
    const auto Reset = [&]()
    {
        Live.Reset();
        FAccess::Fogs(*F.Driver).Reset();
        FAccess::PendingHits(*F.Driver).Reset();
        F.Body(Enemy).ElementMark = FLDCombatElementMark();
        F.Body(Enemy).Burn = FLDCombatBurn();
    };
    struct FConversion { G From; E Element; G Into; bool bGone; bool bFog; int64 Burst; };
    const FConversion Conversions[] = {
        {G::Puddle, E::Shock, G::Field, false, false, 0}, {G::Puddle, E::Chill, G::Ice, false, false, 0},
        {G::Puddle, E::Fire, G::None, true, true, 0}, {G::Ice, E::Fire, G::Puddle, false, false, 0},
        {G::Fire, E::Water, G::None, true, true, 0}, {G::Miasma, E::Fire, G::None, true, false, 4500},
        {G::Puddle, E::Water, G::Puddle, false, false, 0}, {G::Field, E::Rot, G::Field, false, false, 0}};
    for (const FConversion& Row : Conversions)
    {
        Reset();
        const FString Name = FString::Printf(TEXT("%s + %s"), LDCombatElements::GroundName(Row.From), LDCombatElements::ElementName(Row.Element));
        if (!TestTrue(Name + TEXT(": A's state spawns: ") + Error, FAccess::SpawnGround(*F.Driver, Row.From, ApplierOf(F, A), At, 1000, Error))
            || !TestTrue(Name + TEXT(": B's element lands inside: ") + Error,
                FAccess::ConvertGround(*F.Driver, At, Row.Element, ApplierOf(F, B), 1000, Error))) { return false; }
        if (Row.bGone) { TestEqual(Name + TEXT(": it is gone"), Live.Num(), 0); }
        else if (TestEqual(Name + TEXT(": it stays"), Live.Num(), 1))
        {
            const bool bConverted = Row.Into != Row.From;
            TestTrue(Name + TEXT(": its kind and owner"), Live[0].Kind == Row.Into
                && Live[0].Owner.SourceEntity == (bConverted ? B : A).Victim.EntityId);
            TestTrue(Name + TEXT(": where it is"), Live[0].CentreCm.Equals(At, 0.01));
        }
        TestEqual(Name + TEXT(": a fog rises"), FAccess::Fogs(*F.Driver).Num(), Row.bFog ? 1 : 0);
        const FLDCombatHit* Burst = PendingOn(F, Enemy, [](const FLDCombatHit& Hit) { return true; });
        if (Row.Burst > 0) { TestTrue(Name + TEXT(": its burst strikes the enemy inside as B's damage"), Burst && Burst->BaseP2 == Row.Burst
            && Burst->SourceEntity == B.Victim.EntityId); }
        else { TestNull(Name + TEXT(": no burst"), Burst); }
    }
    // An element hit on a body standing in a puddle converts it.
    Reset();
    TestTrue(TEXT("A puddle under the enemy, then B shocks the enemy"), FAccess::SpawnGround(*F.Driver, G::Puddle, ApplierOf(F, A), At, 1000, Error)
        && F.Apply(ElementHit(B, Enemy, E::Shock), Error) && Live.Num() == 1 && Live[0].Kind == G::Field && Live[0].Owner.SourceEntity == B.Victim.EntityId);
    // Standing effects at the first tick, on enemies of the owner only.
    struct FTick { G Kind; int64 TickMs; E Element; int64 Damage; };
    const FTick Ticks[] = {{G::Puddle, 500, E::Water, 0}, {G::Fire, 1000, E::Fire, 0}, {G::Miasma, 500, E::Rot, 0},
        {G::Field, 500, E::Shock, 900}};
    for (const FTick& Tick : Ticks)
    {
        Reset();
        const FString Name = LDCombatElements::GroundName(Tick.Kind);
        FAccess::SpawnGround(*F.Driver, Tick.Kind, ApplierOf(F, A), At, 1000, Error);
        FAccess::SpawnGround(*F.Driver, Tick.Kind, ApplierOf(F, A), F.Foot(A), 1000, Error);
        F.Now(1000 + Tick.TickMs);
        if (!TestTrue(Name + TEXT(": the tick runs: ") + Error, FAccess::AdvanceGround(*F.Driver, 1000 + Tick.TickMs, Error))) { return false; }
        const E Taken = F.Body(Enemy).ElementMark.Kind == E::None && F.Body(Enemy).Burn.Layers.Num() > 0 ? E::Fire : F.Body(Enemy).ElementMark.Kind;
        TestTrue(Name + TEXT(": the enemy inside takes its element"), Taken == Tick.Element);
        TestTrue(Name + TEXT(": the owner standing in its own state takes nothing"), F.Body(A).ElementMark.Kind == E::None
            && F.Body(A).Burn.Layers.IsEmpty());
        if (Tick.Damage > 0)
        { TestNotNull(Name + TEXT(": its damage"), PendingOn(F, Enemy, [&Tick](const FLDCombatHit& Hit) { return Hit.BaseP2 == Tick.Damage; })); }
        F.Now(1000);
    }
    // Ice: an enemy on it accelerates and brakes at half; its owner on its own ice does not.
    Reset();
    FAccess::SpawnGround(*F.Driver, G::Ice, ApplierOf(F, A), At, 1000, Error);
    FAccess::SpawnGround(*F.Driver, G::Ice, ApplierOf(F, A), F.Foot(A), 1000, Error);
    TestTrue(TEXT("Ice contact is read at the advance"), FAccess::AdvanceGround(*F.Driver, 1000, Error));
    TestTrue(TEXT("The enemy on A's ice has the inertia, A on its own ice does not"), F.Body(Enemy).bOnEnemyIce && !F.Body(A).bOnEnemyIce
        && FMath::IsNearlyEqual(F.Driver->ReadMoveAccelScale(F.Actor(Enemy)), .5f) && F.Driver->ReadMoveAccelScale(F.Actor(A)) == 1.f);
    // Spec §11.1 cold day: a puddle turns to ice after DAILY.ColdFreezeSec, or at the end of its own life when that is sooner;
    // it never dries up unfrozen.
    Reset();
    FAccess::SetDaily(*F.Mode, {ELDDailyModifier::Cold});
    ON_SCOPE_EXIT { FAccess::SetDaily(*F.Mode, {}); };
    FAccess::SpawnGround(*F.Driver, G::Puddle, ApplierOf(F, A), At, 1000, Error);
    if (!TestEqual(TEXT("Cold day: one puddle"), Live.Num(), 1)) { return false; }
    const int64 PuddleEnd = Live[0].ExpiresAtMs;
    const int64 FreezeAt = FMath::Min<int64>(1000 + F.Catalog->Get().Parameters.Daily.ColdFreezeMs, PuddleEnd);
    // Walk the ground's own due instants: the freeze must be one of them, never skipped by an expiry.
    int64 At2 = 1000;
    for (int32 Guard = 0; Guard < 256 && At2 < FreezeAt; ++Guard)
    {
        At2 = FAccess::NextGroundDueMs(*F.Driver, At2);
        if (At2 > FreezeAt) { break; }
        F.Now(At2);
        if (!TestTrue(TEXT("Cold day: the ground advances: ") + Error, FAccess::AdvanceGround(*F.Driver, At2, Error))) { return false; }
        TestTrue(TEXT("Cold day: the puddle never dries up before it freezes"), Live.Num() == 1);
    }
    TestEqual(TEXT("Cold day: the freeze is a ground due instant"), At2, FreezeAt);
    TestTrue(TEXT("Cold day: the puddle became ice in place instead of drying up"), Live.Num() == 1 && Live[0].Kind == G::Ice
        && Live[0].CentreCm.Equals(At, 0.01) && Live[0].ExpiresAtMs > FreezeAt);
    return true;
}

// Spec §8.3 protection and §14 observation: at most 6 live states per owner and 40 per map (the oldest go first); a skill
// keeps one live instance of its own state; every live state is a public fact with its owner's seat, and its wire record
// is 16 bytes.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGroundStateCapsTest, "Lockdown.Rules.Combat.GroundState.Caps",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDGroundStateCapsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    TArray<FLDCombatBodyRef> Owners;
    for (int32 Index = 0; Index < 7; ++Index) { Owners.Add(F.AddBody()); }
    FString Error;
    TArray<FLDGroundState>& Live = FAccess::GroundStates(*F.Driver);
    for (int32 Index = 0; Index < 7; ++Index)
    { FAccess::SpawnGround(*F.Driver, ELDGroundStateKind::Puddle, ApplierOf(F, Owners[0]), FVector(Index * 10., 0, 0), 1000, Error); }
    TestTrue(TEXT("Six per owner: the seventh evicts the oldest"), Live.Num() == 6
        && !Live.ContainsByPredicate([](const FLDGroundState& Row) { return Row.CentreCm.X == 0; }));
    for (int32 Owner = 1; Owner < 7; ++Owner)
    {
        for (int32 Index = 0; Index < 6; ++Index)
        { FAccess::SpawnGround(*F.Driver, ELDGroundStateKind::Fire, ApplierOf(F, Owners[Owner]), FVector(Index * 10., Owner * 100., 0), 1000, Error); }
    }
    TestEqual(TEXT("Forty on the map at most"), Live.Num(), 40);
    Live.Reset();
    FLDElementApplier Skill = ApplierOf(F, Owners[0]);
    Skill.Source.Kind = ELDCombatSourceKind::Learned;
    Skill.Source.DefinitionId = FName(TEXT("active_stale_takeout"));
    Skill.EffectId = FGuid::NewGuid();
    FAccess::SpawnGround(*F.Driver, ELDGroundStateKind::Miasma, Skill, FVector::ZeroVector, 1000, Error);
    Skill.EffectId = FGuid::NewGuid();
    FAccess::SpawnGround(*F.Driver, ELDGroundStateKind::Miasma, Skill, FVector(500, 0, 0), 1000, Error);
    TestTrue(TEXT("A skill keeps one live instance of its own state (the newer)"), Live.Num() == 1 && Live[0].CentreCm.X == 500);
    TArray<FLDObservedGroundFact> Facts;
    TestTrue(TEXT("Every live state is a public fact"), F.Driver->ReadObservedGround(Facts, Error) && Facts.Num() == 1
        && Facts[0].Kind == uint8(ELDGroundStateKind::Miasma) && Facts[0].RemainingMs == 4000 && Facts[0].LifeMs == 4000);
    const FLDObservedGroundState View = LDObservation::GroundView(Facts[0]);
    TestTrue(TEXT("Its wire view is valid"), LDObservation::ValidateGround(View, Error));
    TestEqual(TEXT("Each ground state is sixteen bytes on the wire"), LDObservation::GroundStateWireBytes, 16);
    return true;
}

// Spec §5 N4 占座书包: a bag of 150 + 20 x (L - 1) life stands at its point; it stops enemy flights (not the owner's),
// takes their raw amount, and blows over its radius when it runs out or is knocked out; one skill keeps one live bag (two
// with A), and A1 joins two bags with a wall; bags and the wall are public obstacles.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillN4BagTest, "Lockdown.Rules.Combat.Skills.N4Bag",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillN4BagTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDDemoAbilityDefinition* Ability = nullptr;
    FString Error;
    if (!TestTrue(TEXT("N4 is approved"), F.Catalog->FindAbility(TEXT("active_school_bag"), Ability, Error) && Ability)) { return false; }
    const FLDDemoAbilityValues* Values = F.Catalog->FindValues(*Ability, 1, ELDSkillBranch::None);
    const FLDDemoEffectDefinition* BagDef = Values ? Values->Effects.FindByPredicate(
        [](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == ELDDemoEffectOp::Bag; }) : nullptr;
    if (!TestNotNull(TEXT("N4 carries its bag"), BagDef)) { return false; }
    const FLDCombatBodyRef Owner = F.AddBody(), Enemy = F.AddBody(), Far = F.AddBody();
    F.Place(Owner, 0, 0);
    F.Place(Enemy, 150, 0);
    F.Place(Far, 2000, 0);
    FLDCombatHit Payload = FFixture::Hit(Owner, Owner, 8000);
    Payload.Source.Kind = ELDCombatSourceKind::Learned;
    Payload.Source.DefinitionId = FName(TEXT("active_school_bag"));
    TArray<FLDCombatBag>& Bags = FAccess::Bags(*F.Driver);
    const FVector Point = F.Foot(Owner) + FVector(100, 0, 0);
    TestTrue(TEXT("A bag is placed: ") + Error, FAccess::PlaceBag(*F.Driver, F.Body(Owner), Payload, *BagDef, Point, 1000, Error));
    TestTrue(TEXT("It has 150 life at level 1 and lasts four seconds"), Bags.Num() == 1 && Bags[0].HpP2 == 15000
        && Bags[0].ExpiresAtMs == 5000 && Bags[0].BlastRadiusCm == 200 && Bags[0].Blocker.IsValid());
    double At = 0;
    TestTrue(TEXT("It stops an enemy's flight through it"),
        FAccess::BagOnSegment(*F.Driver, Enemy.Victim.EntityId, Point - FVector(500, 0, 0), Point + FVector(500, 0, 0), At) == 0 && At > 0 && At < .5);
    TestTrue(TEXT("The owner's own flight passes it"),
        FAccess::BagOnSegment(*F.Driver, Owner.Victim.EntityId, Point - FVector(500, 0, 0), Point + FVector(500, 0, 0), At) == INDEX_NONE);
    TArray<FLDObservedProjectileFact> Facts;
    TestTrue(TEXT("The bag is a public obstacle"), F.Driver->ReadObservedProjectiles(Facts, Error)
        && Facts.ContainsByPredicate([](const FLDObservedProjectileFact& Fact) { return Fact.Look == ELDObservedProjectileLook::Bag && Fact.RadiusCm == 40; }));
    // An enemy blast of raw 100 takes 100 of its life; the owner's own does nothing.
    const FLDCombatHit EnemyBlast = FFixture::Hit(Enemy, Owner, 10000);
    FAccess::HitBags(*F.Driver, Point, 50, EnemyBlast, 1500);
    FAccess::HitBags(*F.Driver, Point, 50, Payload, 1500);
    TestEqual(TEXT("Only enemies damage it, by their raw amount"), Bags[0].HpP2, int64(5000));
    // The package multiplier scales the raw amount too: a boost (a cordon, a third wave) and a reduced recast share, the
    // latter on top of a delivery share.
    FLDCombatHit Boosted = FFixture::Hit(Enemy, Owner, 2000);
    Boosted.PackageScaleBp = 12500;
    FAccess::HitBags(*F.Driver, Point, 50, Boosted, 1600);
    TestEqual(TEXT("A boosted package takes its boosted amount off the bag"), Bags.IsEmpty() ? int64(-1) : Bags[0].HpP2, int64(2500));
    FLDCombatHit Recast = FFixture::Hit(Enemy, Owner, 2000);
    Recast.PackageScaleBp = 5000;
    Recast.DeliveryScaleBp = 8000;
    FAccess::HitBags(*F.Driver, Point, 50, Recast, 1700);
    TestEqual(TEXT("A reduced recast share over a delivery share takes both off its amount"), Bags.IsEmpty() ? int64(-1) : Bags[0].HpP2, int64(1700));
    // It runs out: the blast hits the enemy within 200 cm and not the far body or the owner.
    const int64 EnemyBefore = F.Body(Enemy).Resources.HpP2, FarBefore = F.Body(Far).Resources.HpP2, OwnerBefore = F.Body(Owner).Resources.HpP2;
    F.Now(5000);
    TestTrue(TEXT("It blows when it runs out: ") + Error, FAccess::AdvanceBags(*F.Driver, 5000, Error) && Bags.IsEmpty() && F.Flush(Error));
    TestTrue(TEXT("The blast hurts the enemy in reach only"), F.Body(Enemy).Resources.HpP2 < EnemyBefore
        && F.Body(Far).Resources.HpP2 == FarBefore && F.Body(Owner).Resources.HpP2 == OwnerBefore);
    // Knocked out: it blows at once.
    F.Now(6000);
    TestTrue(TEXT("A second bag"), FAccess::PlaceBag(*F.Driver, F.Body(Owner), Payload, *BagDef, Point, 6000, Error));
    const FLDCombatHit Big = FFixture::Hit(Enemy, Owner, 100000);
    FAccess::HitBags(*F.Driver, Point, 50, Big, 6100);
    TestTrue(TEXT("Knocked out, it blows before its time"), FAccess::AdvanceBags(*F.Driver, 6100, Error) && Bags.IsEmpty());
    F.Flush(Error);
    // One live bag per skill; with A two, and A1 joins them with a wall.
    FAccess::PlaceBag(*F.Driver, F.Body(Owner), Payload, *BagDef, Point, 7000, Error);
    FAccess::PlaceBag(*F.Driver, F.Body(Owner), Payload, *BagDef, Point + FVector(0, 300, 0), 7000, Error);
    TestTrue(TEXT("A skill keeps one live bag (the newer)"), Bags.Num() == 1 && Bags[0].CentreCm.Y > Point.Y + 200);
    FLDDemoEffectDefinition Two = *BagDef;
    Two.Count = 2;
    Two.ExtraDistanceCm.Numerator = 60;
    Two.ExtraDistanceCm.Denominator = 1;
    FAccess::PlaceBag(*F.Driver, F.Body(Owner), Payload, Two, Point - FVector(0, 300, 0), 7000, Error);
    TestTrue(TEXT("With A two bags stand, and A1 walls them together"), Bags.Num() == 2 && Bags[1].WallKey.IsValid()
        && Bags[1].WallBlocker.IsValid() && Bags[1].WallHalfWidthCm == 30);
    Facts.Reset();
    TestTrue(TEXT("The wall is a public obstacle too"), F.Driver->ReadObservedProjectiles(Facts, Error)
        && Facts.ContainsByPredicate([](const FLDObservedProjectileFact& Fact) { return Fact.Look == ELDObservedProjectileLook::BagWall && Fact.LengthCm > 500; }));
    for (const FLDObservedProjectileFact& Fact : Facts)
    {
        if (Fact.Look != ELDObservedProjectileLook::Bag && Fact.Look != ELDObservedProjectileLook::BagWall) { continue; }
        FLDObservedProjectileView View;
        View.Handle = FGuid::NewGuid();
        View.PositionCm = Fact.PositionCm;
        View.Look = Fact.Look;
        View.RadiusCm = Fact.RadiusCm;
        View.LengthCm = Fact.LengthCm;
        TestTrue(TEXT("A bag record validates: ") + Error, LDObservation::ValidateProjectile(View, Error));
    }
    FAccess::HitBags(*F.Driver, Bags[0].CentreCm, 10, Big, 7100);
    TestTrue(TEXT("A wall goes with either of its bags"), FAccess::AdvanceBags(*F.Driver, 7100, Error) && Bags.Num() == 1
        && !Bags[0].WallKey.IsValid() && !Bags[0].WallBlocker.IsValid());
    return true;
}

// Spec §9 1v1: with nobody else near, the S10 bolt bounces back to its first target (70%, then 49%); with another enemy near
// it bounces there first and then back.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDOneVsOneBounceTest, "Lockdown.Rules.Combat.OneVsOne.Bounce",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDOneVsOneBounceTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FString Error;
    for (const bool bCrowd : {false, true})
    {
        FFixture F;
        if (!F.Init(*this, true)) { return false; }
        const FLDCombatBodyRef A = F.AddBody(), T = F.AddBody(), O = F.AddBody();
        F.Place(A, -400, 0);
        F.Place(T, 0, 0);
        F.Place(O, bCrowd ? 150 : 2000, 0);
        const FLDDemoAbilityDefinition* Zap = nullptr;
        if (!TestTrue(TEXT("S10 exists"), F.Catalog->FindAbility(TEXT("active_zap"), Zap, Error))) { return false; }
        const FLDDemoEffectDefinition* Bounce = Zap->Values.Effects.FindByPredicate([](const FLDDemoEffectDefinition& Effect)
        { return Effect.GetOp() == ELDDemoEffectOp::ChainBounce; });
        if (!TestTrue(TEXT("S10 bounces twice at 70% every 0.15 s"), Bounce && Bounce->Count == 2 && Bounce->RatioBp == 7000
            && Bounce->IntervalMs == 150)) { return false; }
        FLDCombatHit Payload = FFixture::Hit(A, T, 10000);
        if (!TestTrue(TEXT("The chain starts: ") + Error, FAccess::StartChain(*F.Driver, Payload, T, F.Foot(T), *Bounce, 1000, Error))) { return false; }
        TArray<FLDCombatHit>& Pending = FAccess::PendingHits(*F.Driver);
        F.Now(1150);
        TestTrue(TEXT("The first bounce"), FAccess::AdvanceElements(*F.Driver, 1150, Error) && Pending.Num() == 1
            && Pending[0].Target == (bCrowd ? O : T) && Pending[0].DeliveryScaleBp == 7000);
        F.Now(1300);
        TestTrue(TEXT("The second bounce returns to the first target"), FAccess::AdvanceElements(*F.Driver, 1300, Error) && Pending.Num() == 2
            && Pending[1].Target == T && Pending[1].DeliveryScaleBp == 4900 && FAccess::Chains(*F.Driver).IsEmpty());
    }
    return true;
}

// Spec §7 P4 cards (Lockdown.Rules.Combat.Cards.<code>), installed as one and two copies like the P2 cards.
namespace LDBuildPrimitivesTests
{
// A native direct hit of the card host skill from Holder on a fresh target 300 cm east of it.
bool HostHit(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Holder, FLDCombatBodyRef& OutTarget)
{
    OutTarget = F.AddBody();
    F.Place(Holder, 0, 0);
    F.Place(OutTarget, 300, 0);
    FLDCombatHit Hit = FFixture::Hit(Holder, OutTarget, 1000);
    Hit.Source.Kind = ELDCombatSourceKind::Learned;
    Hit.Source.DefinitionId = FName(CardHost);
    Hit.bDirectAbilityDamage = true;
    FString Error;
    return Test.TestTrue(TEXT("The host skill hits: ") + Error, F.Apply(Hit, Error));
}
}

// The element medals: in a skill's element slot the host's hits carry the element; in the body's, the third basic step does.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleMedalSkillTest, "Lockdown.Rules.Combat.Cards.MedalSkill",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleMedalSkillTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    bool bGood = RunCardRule(*this, {TEXT("medal_chill"), ELDDemoEffectOp::SkillElement, ELDCardTargetKind::Skill},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32)
        {
            FLDCombatBodyRef Target;
            return HostHit(*this, F, Holder, Target) && TestTrue(TEXT("The host's hit chills"), F.Body(Target).ElementMark.Kind == ELDCombatElement::Chill);
        });
    bGood &= RunCardRule(*this, {TEXT("medal_fire"), ELDDemoEffectOp::SkillElement, ELDCardTargetKind::Skill},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32)
        {
            FLDCombatBodyRef Target;
            return HostHit(*this, F, Holder, Target) && TestTrue(TEXT("The host's hit burns"), F.Body(Target).Burn.Layers.Num() >= 2);
        });
    return bGood;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleMedalBodyTest, "Lockdown.Rules.Combat.Cards.MedalBody",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleMedalBodyTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("medal_rot"), ELDDemoEffectOp::SkillElement, ELDCardTargetKind::Body},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32)
        {
            const FLDCombatBodyRef Target = F.AddBody();
            F.Place(Holder, 0, 0);
            F.Place(Target, 150, 0);
            FLDCombatHit Basic = FFixture::Hit(Holder, Target, 1000);
            Basic.HitClass = ELDCombatHitClass::BasicPrimary;
            Basic.DamageType = ELDDemoDamageType::Physical;
            FString Error;
            // The medal rides the last combo step only: the first step leaves the target unmarked.
            Basic.ComboStep = 1;
            const bool bEarly = F.Apply(Basic, Error) && F.Body(Target).ElementMark.Kind == ELDCombatElement::None;
            Basic.HitId = FGuid::NewGuid();
            Basic.ComboStep = 3;
            const bool bApplied = F.Apply(Basic, Error);
            return TestTrue(TEXT("A first-step basic applies no element"), bEarly) && TestTrue(TEXT("A primary basic lands: ") + Error, bApplied)
                && TestTrue(TEXT("A third-step basic rots its target"), bApplied && F.Body(Target).ElementMark.Kind == ELDCombatElement::Rot
                && F.Body(Target).ElementMark.Applier.Source.DefinitionId == FName(TEXT("medal_rot")));
        });
}
namespace LDBuildPrimitivesTests
{
// Holder's D dash from 400 cm west of its foot completes now.
bool CompleteDash(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Holder)
{
    FLDCombatVoluntaryDash Dash;
    Dash.EffectId = FGuid::NewGuid();
    Dash.Source.Kind = ELDCombatSourceKind::Innate;
    Dash.Source.DefinitionId = LDCombatSourceRules::InnateDashId();
    Dash.StartFootCm = F.Foot(Holder) - FVector(400, 0, 0);
    Dash.EndMs = F.Mode->GetAuthorityNowMs();
    F.Body(Holder).VoluntaryDash = Dash;
    FString Error;
    return Test.TestTrue(TEXT("The dash completes: ") + Error, FAccess::ResolveDashCompletions(*F.Driver, Dash.EndMs, Error));
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleD10Test, "Lockdown.Rules.Combat.Cards.D10",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleD10Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_ice_trail"), ELDDemoEffectOp::DashIce, ELDCardTargetKind::Dash},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
        {
            if (!CompleteDash(*this, F, Holder)) { return false; }
            const TArray<FLDGroundState>& Live = FAccess::GroundStates(*F.Driver);
            return TestTrue(TEXT("Each copy leaves a 160 cm wide, 5 s ice band along the path"), Live.Num() == Copies
                && Algo::AllOf(Live, [&](const FLDGroundState& Row)
                {
                    return Row.Kind == ELDGroundStateKind::Ice && FMath::IsNearlyEqual(Row.RadiusCm, 80.) && FMath::IsNearlyEqual(Row.HalfLengthCm, 200.)
                        && Row.ExpiresAtMs - Row.StartMs == 5000 && Row.Owner.SourceEntity == Holder.Victim.EntityId;
                }));
        });
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleD11Test, "Lockdown.Rules.Combat.Cards.D11",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleD11Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_move_turf"), ELDDemoEffectOp::GroundRelocate, ELDCardTargetKind::Dash},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32)
        {
            FString Error;
            FAccess::SpawnGround(*F.Driver, ELDGroundStateKind::Puddle, ApplierOf(F, Holder), FVector(2000, 0, 0), 1000, Error);
            if (!CompleteDash(*this, F, Holder)) { return false; }
            const TArray<FLDGroundState>& Live = FAccess::GroundStates(*F.Driver);
            const bool bMoved = Live.Num() == 1 && Live[0].CentreCm.Equals(F.Foot(Holder), 0.01) && Live[0].bRelocated;
            F.Place(Holder, 900, 0);
            return TestTrue(TEXT("The newest ground state moves to the dash end"), bMoved) && CompleteDash(*this, F, Holder)
                && TestFalse(TEXT("and never twice"), Live[0].CentreCm.Equals(F.Foot(Holder), 0.01));
        });
}
// D10 and D11 on one dash: D11 moves what was placed before the dash, and D10's band stays along the path.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardD10D11OrderTest, "Lockdown.Rules.Combat.Cards.D10D11Order",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardD10D11OrderTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody();
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_ice_trail"), ELDCardTargetKind::Dash}, {TEXT("card_move_turf"), ELDCardTargetKind::Dash}}))
    { return false; }
    FString Error;
    const FVector Placed(2000, 0, 0);
    FAccess::SpawnGround(*F.Driver, ELDGroundStateKind::Puddle, ApplierOf(F, Holder), Placed, 1000, Error);
    if (!CompleteDash(*this, F, Holder)) { return false; }
    const TArray<FLDGroundState>& Live = FAccess::GroundStates(*F.Driver);
    bool bGood = TestFalse(TEXT("The ground placed before the dash moved away"),
        Live.ContainsByPredicate([&Placed](const FLDGroundState& Row) { return Row.CentreCm.Equals(Placed, 0.01); }));
    const FVector Middle = F.Foot(Holder) - FVector(200, 0, 0);
    bGood &= TestTrue(TEXT("The ice band lies along the dash path"), Live.ContainsByPredicate([&Middle](const FLDGroundState& Row)
        { return Row.Kind == ELDGroundStateKind::Ice && Row.CentreCm.Equals(Middle, 0.01) && !Row.bRelocated; }));
    return bGood;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY12Test, "Lockdown.Rules.Combat.Cards.Y12",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY12Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_double_stall"), ELDDemoEffectOp::DoubleStall, ELDCardTargetKind::Body},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
        {
            FString Error;
            FLDElementApplier Skill = ApplierOf(F, Holder);
            Skill.Source.Kind = ELDCombatSourceKind::Learned;
            Skill.Source.DefinitionId = FName(TEXT("active_stale_takeout"));
            for (int32 Index = 0; Index < 4; ++Index)
            {
                Skill.EffectId = FGuid::NewGuid();
                FAccess::SpawnGround(*F.Driver, ELDGroundStateKind::Miasma, Skill, FVector(Index * 300., 0, 0), 1000, Error);
            }
            return TestEqual(TEXT("A skill keeps one more live state per copy"), FAccess::GroundStates(*F.Driver).Num(), 1 + Copies);
        });
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY23Test, "Lockdown.Rules.Combat.Cards.Y23",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY23Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_turf_growth"), ELDDemoEffectOp::GroundGrowth, ELDCardTargetKind::Body},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
        {
            FString Error;
            const FLDCombatBodyRef Target = F.AddBody();
            FAccess::SpawnGround(*F.Driver, ELDGroundStateKind::Puddle, ApplierOf(F, Holder), F.Foot(Holder), 1000, Error);
            if (!TestTrue(TEXT("Standing starts: ") + Error, FAccess::AdvanceGround(*F.Driver, 1000, Error))) { return false; }
            F.Now(3500);
            TArray<FLDDamageFactor> Factors;
            FAccess::GroundFactors(*F.Driver, F.Body(Holder), F.Body(Target), Factors);
            int64 Sum = 0;
            for (const FLDDamageFactor& Row : Factors) { if (Row.Key == FName(TEXT("card_turf_growth"))) { Sum += Row.Bp; } }
            const bool bGrown = Sum == 2 * 300 * Copies;
            FAccess::GroundStates(*F.Driver).Reset();
            return TestTrue(TEXT("Two full seconds on its own ground: +3% each, per copy"), bGrown)
                && TestTrue(TEXT("Leaving resets it"), FAccess::AdvanceGround(*F.Driver, 3500, Error) && F.Body(Holder).TurfSinceMs == 0);
        });
}


// Issue #292 P5 cards (Lockdown.Rules.Combat.Cards.<code>), installed as one and two copies like the P2 and P4 cards; the ones
// whose result Combat compiles without a match also check it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA07Test, "Lockdown.Rules.Combat.Cards.A07",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA07Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_wide_swing"), ELDDemoEffectOp::ComboSweep, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA08Test, "Lockdown.Rules.Combat.Cards.A08",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA08Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_fist_skill"), ELDDemoEffectOp::ComboCast, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA10Test, "Lockdown.Rules.Combat.Cards.A10",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA10Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_slow_craft"), ELDDemoEffectOp::SpeedFactor, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA13Test, "Lockdown.Rules.Combat.Cards.A13",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA13Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_muscle_memory"), ELDDemoEffectOp::HitGrowth, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK03Test, "Lockdown.Rules.Combat.Cards.K03",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK03Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_quick_takedown"), ELDDemoEffectOp::TakedownReset, ELDCardTargetKind::Skill});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK05Test, "Lockdown.Rules.Combat.Cards.K05",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK05Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_pin_amp"), ELDDemoEffectOp::ControlAmp, ELDCardTargetKind::Skill});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK07Test, "Lockdown.Rules.Combat.Cards.K07",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK07Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_crowd_hit"), ELDDemoEffectOp::Reshape, ELDCardTargetKind::Skill});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK11Test, "Lockdown.Rules.Combat.Cards.K11",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK11Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_hold_longer"), ELDDemoEffectOp::Reshape, ELDCardTargetKind::Skill});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK14Test, "Lockdown.Rules.Combat.Cards.K14",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK14Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_held_breath"), ELDDemoEffectOp::ShieldSpend, ELDCardTargetKind::Skill});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK18Test, "Lockdown.Rules.Combat.Cards.K18",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK18Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_combo_chain"), ELDDemoEffectOp::RecentCastAmp, ELDCardTargetKind::Skill});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY06Test, "Lockdown.Rules.Combat.Cards.Y06",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY06Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_shell_burst"), ELDDemoEffectOp::ShieldBurstBreak, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY18Test, "Lockdown.Rules.Combat.Cards.Y18",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY18Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_run_hit"), ELDDemoEffectOp::SpeedFactor, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY24Test, "Lockdown.Rules.Combat.Cards.Y24",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY24Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_tally"), ELDDemoEffectOp::Tally, ELDCardTargetKind::Body});
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleY29Test, "Lockdown.Rules.Combat.Cards.Y29",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleY29Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_burn_guard"), ELDDemoEffectOp::OverhealShield, ELDCardTargetKind::Body},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
        {
            // Spec: 30% of the burn dealt becomes shield, the card's own live shield capped at 30% max HP (copies add both).
            FLDBodyCombatState& Body = F.Body(Holder);
            const int64 CapP2 = Body.Resources.MaxHpP2 * 3000 * Copies / 10000;
            FString Error;
            bool bGood = true;
            for (int32 Burn = 0; Burn < 3; ++Burn)
            {
                bGood &= TestTrue(TEXT("A burn tick feeds the shield: ") + Error,
                    FAccess::BurnDealt(*F.Driver, Body, Body.Resources.MaxHpP2, F.Mode->GetAuthorityNowMs(), Error));
            }
            return bGood && TestEqual(FString::Printf(TEXT("%d copies hold at most %d%% max HP of shield"), Copies, 30 * Copies),
                Body.Resources.ShieldP2, CapP2);
        });
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleA05Test, "Lockdown.Rules.Combat.Cards.A05",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleA05Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_long_arm"), ELDDemoEffectOp::BasicProjectile, ELDCardTargetKind::Body},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
        {
            // Each copy adds its 330 cm to the basic range (the flight itself starts at the landing).
            const FLDDemoRational& Range = F.Body(Holder).AttributeProjection.Final.AttackRangeCm;
            const double Cm = Range.Denominator > 0 ? double(Range.Numerator) / double(Range.Denominator) : 0.;
            const FLDDemoRational& Approved = F.Catalog->Get().Parameters.AttackRangeCm.Base;
            const double Base = double(Approved.Numerator) / double(FMath::Max<int64>(Approved.Denominator, 1));
            return TestTrue(FString::Printf(TEXT("A05 x%d: range %.0f (base %.0f)"), Copies, Cm, Base),
                FMath::IsNearlyEqual(Cm, FMath::Min(Base + 330. * Copies, 1000.), 0.5));
        });
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleK10Test, "Lockdown.Rules.Combat.Cards.K10",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleK10Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_long_reach"), ELDDemoEffectOp::Reshape, ELDCardTargetKind::Skill},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
        {
            FLDCombatActiveTerms Plain, Terms;
            if (!ActiveTerms(*this, F, CardHost, Plain) || !HostTerms(*this, F, Holder, Terms)) { return false; }
            const auto Cm = [](const FLDDemoRational& V) { return V.Denominator > 0 ? double(V.Numerator) / double(V.Denominator) : 0.; };
            // Copies add +50% each to the cast range of a unit host.
            return TestTrue(FString::Printf(TEXT("K10 x%d: range %.1f -> %.1f"), Copies, Cm(Plain.Target.RangeCm), Cm(Terms.Target.RangeCm)),
                FMath::IsNearlyEqual(Cm(Terms.Target.RangeCm), Cm(Plain.Target.RangeCm) * (1. + .5 * Copies), .01));
        });
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleD07Test, "Lockdown.Rules.Combat.Cards.D07",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleD07Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_head_down"), ELDDemoEffectOp::DashRam, ELDCardTargetKind::Dash},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
        {
            FLDCombatActiveTerms Terms;
            FString Error;
            if (!TestTrue(TEXT("The D dash compiles: ") + Error, FAccess::Compile(*F.Driver, F.Body(Holder).AttributeProjection,
                SourceOf(ELDCombatSourceKind::Innate, TEXT("innate_dash")), Terms, Error))) { return false; }
            return TestEqual(FString::Printf(TEXT("D07 x%d: the dash runs +60%% per copy"), Copies), Terms.DashScaleBp, int64(10000 + 6000 * Copies));
        });
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleD08Test, "Lockdown.Rules.Combat.Cards.D08",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleD08Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_paid_dash"), ELDDemoEffectOp::CooldownCost, ELDCardTargetKind::Dash},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
        {
            FLDCombatActiveTerms Terms;
            FString Error;
            if (!TestTrue(TEXT("The D dash compiles: ") + Error, FAccess::Compile(*F.Driver, F.Body(Holder).AttributeProjection,
                SourceOf(ELDCombatSourceKind::Innate, TEXT("innate_dash")), Terms, Error))) { return false; }
            // Copies add their momentum and their cooldown deltas (x(1 - 0.6 n), never below zero).
            return TestTrue(FString::Printf(TEXT("D08 x%d: the D pays 15 momentum per copy, cooldown scale %lld"), Copies, Terms.CooldownScaleBp),
                Terms.DashMomentumCostP2 == 1500 * Copies && Terms.CooldownScaleBp == FMath::Max<int64>(10000 - 6000 * Copies, 0));
        });
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDAdaptiveAndKeystonesTest, "Lockdown.Rules.Combat.AdaptiveAndKeystones",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDAdaptiveAndKeystonesTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }

    // 1. Adaptive ratio chooses Physical BonusAD when BonusAD * 1.4 >= AP, else Magical AP.
    TestEqual(TEXT("BonusAD * 1.4 >= AP selects Physical adaptive scaling"),
        LDTactical::EffectiveDamageType(ELDDemoDamageType::Physical, 6000, 5000, 7000), ELDDemoDamageType::Physical);
    TestEqual(TEXT("AP > BonusAD * 1.4 selects Magical adaptive scaling"),
        LDTactical::EffectiveDamageType(ELDDemoDamageType::Physical, 6000, 5000, 7001), ELDDemoDamageType::Magical);

    FLDDamageEvaluationInput AdaptivePhys;
    AdaptivePhys.Definition.Emplace(5000, 0, 0, ELDDemoDamageType::Physical, 0, 6000);
    AdaptivePhys.HitClass = ELDCombatHitClass::Ability;
    AdaptivePhys.bCritical = false;
    AdaptivePhys.SourceBonusADP2 = 5000;
    AdaptivePhys.SourceAPP2 = 7000;
    AdaptivePhys.TargetResistanceP2 = 0;
    AdaptivePhys.TargetHPP2 = 50000;
    AdaptivePhys.TargetShieldP2 = 0;
    AdaptivePhys.bTargetProtected = false;
    const auto PhysEval = LDTactical::EvaluateDamage(AdaptivePhys, *F.Catalog);
    TestTrue(TEXT("Physical adaptive damage adds BonusAD * adaptive_ratio (50 + 30 = 80)"),
        PhysEval.IsSuccess() && PhysEval.Value->DamageP2 == 8000);

    FLDDamageEvaluationInput AdaptiveMag = AdaptivePhys;
    AdaptiveMag.SourceAPP2 = 10000;
    const auto MagEval = LDTactical::EvaluateDamage(AdaptiveMag, *F.Catalog);
    TestTrue(TEXT("Magical adaptive damage adds AP * adaptive_ratio (50 + 60 = 110)"),
        MagEval.IsSuccess() && MagEval.Value->DamageP2 == 11000);

    // 2. Y09 (card_skill_crit) projects +15% CritChanceBonusRatio per copy.
    const FLDCombatBodyRef Holder = F.AddBody();
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_skill_crit"), ELDCardTargetKind::Body}})) { return false; }
    TestEqual(TEXT("card_skill_crit adds +15% flat crit chance"), F.Body(Holder).AttributeProjection.Final.CritChanceBp, int64(1500));

    // 3. Thick Skin keystone reduces any post-mitigation hit >= 30 by Max(Flat, Damage * Ratio) and ignores hits < 30.
    FLDDamageEvaluationInput GuardInput = AdaptivePhys;
    GuardInput.Definition.Emplace(20000, 0, 0, ELDDemoDamageType::Magical);
    GuardInput.KeystoneGuardP2 = 1200;
    GuardInput.KeystoneGuardCapBp = 1500;
    const auto GuardedBig = LDTactical::EvaluateDamage(GuardInput, *F.Catalog);
    TestTrue(TEXT("Thick Skin cuts an ability hit >= 30 by Max(12, 15% of 200) = 30"),
        GuardedBig.IsSuccess() && GuardedBig.Value->KeystoneGuardCutP2 == 3000 && GuardedBig.Value->DamageP2 == 17000);
    GuardInput.Definition.Emplace(2500, 0, 0, ELDDemoDamageType::Magical);
    const auto GuardedSmall = LDTactical::EvaluateDamage(GuardInput, *F.Catalog);
    TestTrue(TEXT("Hits below 30 do not trigger Thick Skin's guard cut"),
        GuardedSmall.IsSuccess() && GuardedSmall.Value->KeystoneGuardCutP2 == 0 && GuardedSmall.Value->DamageP2 == 2500);

    // 4. card_muscle_memory (A13) grows AttackSpeedBonusRatio in CardGrowth without InputDomain rejection.
    FLDAttributeBuildValues BaseMuscleValues(6, {});
    BaseMuscleValues.Cards.Add({FName(TEXT("card_muscle_memory")), 1, ELDCardTargetKind::Body});
    FLDAttributeBuildValues GrownMuscleValues = BaseMuscleValues;
    FLDDemoStatBonus GrownAS;
    GrownAS.Stat = ELDDemoBonusStat::AttackSpeedBonusRatio;
    GrownAS.Amount = 400;
    GrownMuscleValues.CardGrowth.Add(GrownAS);
    const auto BaseMuscle = LDAttributeProjection::Project(BaseMuscleValues, *F.Catalog);
    const auto GrownMuscle = LDAttributeProjection::Project(GrownMuscleValues, *F.Catalog);
    TestTrue(TEXT("card_muscle_memory CardGrowth AttackSpeedBonusRatio projects cleanly and increases attack speed"),
        BaseMuscle.IsSuccess() && GrownMuscle.IsSuccess()
        && GrownMuscle.Value->Final.AttackSpeed.Numerator * BaseMuscle.Value->Final.AttackSpeed.Denominator
            > BaseMuscle.Value->Final.AttackSpeed.Numerator * GrownMuscle.Value->Final.AttackSpeed.Denominator);

    // 5. Physique keystone: combat regeneration never consumes KeystonePhysiqueReadyAtMs; effective healing grants 50% shield.
    const FLDCombatBodyRef PhysiqueRef = F.AddBody();
    const auto PhysiqueProj = LDAttributeProjection::Project(
        FLDAttributeBuildValues(16, {FLDStatPointsValue(TEXT("stat_physique"), 18)}), *F.Catalog);
    if (!TestTrue(TEXT("18-point Physique projection succeeds"), PhysiqueProj.IsSuccess())) { return false; }
    FLDBodyCombatState& PhysiqueBody = F.Body(PhysiqueRef);
    PhysiqueBody.BuildProjection = PhysiqueBody.AttributeProjection = PhysiqueProj.Value.GetValue();
    PhysiqueBody.Resources.MaxHpP2 = 200000;
    PhysiqueBody.Resources.HpP2 = 100000;
    PhysiqueBody.LastCombatAtMs = 1500;
    FAccess::SetNow(*F.Mode, 2000);
    FString RegenError;
    TestTrue(TEXT("Combat regeneration succeeds without granting unconditional Physique shield"),
        FAccess::Regenerate(*F.Driver, 2000, RegenError) && PhysiqueBody.Resources.ShieldP2 == 0
        && PhysiqueBody.KeystonePhysiqueReadyAtMs == 0);
    FString HealError;
    TestTrue(TEXT("Effective healing exclusively triggers Physique 50% heal-to-shield and advances its cooldown"),
        FAccess::HealSourced(*F.Driver, PhysiqueBody, 20000, SourceOf(ELDCombatSourceKind::Learned, TEXT("active_not_mad")), HealError)
        && PhysiqueBody.Resources.ShieldP2 == 10000 && PhysiqueBody.KeystonePhysiqueReadyAtMs == 6000);
    return true;
}

bool LDTestRunDashOrderRetention(FAutomationTestBase& Test)
{
    using namespace LDBuildPrimitivesTests;
    LDMatchProviders::FScopedTestTable Providers({});
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }

    const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
    uint32 Instance = 600;
    FString Short, PackageName;
    do
    {
        Short = FString::Printf(TEXT("UEDPIE_%u_%s"), Instance++, *FPackageName::GetShortName(LDDemoEntry::WorldMap));
        PackageName = FPackageName::GetLongPackagePath(LDDemoEntry::WorldMap) / Short;
    }
    while (FindPackage(nullptr, *PackageName));
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, FName(*Short), CreatePackage(*PackageName), true,
        ERHIFeatureLevel::Num, &Values);
    if (!Test.TestNotNull(TEXT("Dash-retention world"), World)) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };

    TSharedPtr<const FLDDemoContentSnapshot> Runtime;
    TSharedPtr<const FLDDemoWorldGeometry> Geometry;
    FString StepErr;
    const auto* Definition = LoadObject<ULDMapDefinition>(nullptr, *(FString(LDDemoEntry::WorldDefinition) + TEXT(".DA_DemoWorld")));
    if (!Definition || !LDDemoEntry::LoadRuntimeContent(Runtime, StepErr) || !Definition->Read(*Runtime, Geometry, StepErr))
    {
        Test.AddError(TEXT("Dash-retention world geometry: ") + StepErr);
        return false;
    }
    // Pick an open spawn anchor from the approved Demo world so sight between Self and Enemy is unobstructed.
    FVector OpenOrigin(0., 0., 0.);
    if (const FLDDemoWorldAnchor* SpawnAnchor = Geometry->Anchors.FindByPredicate(
        [](const FLDDemoWorldAnchor& Row) { return Row.Kind == ELDDemoWorldAnchorKind::RestSpawn; }))
    {
        SpawnAnchor->PositionCm.ToVector(OpenOrigin, StepErr);
    }

    auto* FloorActor = World->SpawnActor<AActor>();
    auto* FloorBox = NewObject<UBoxComponent>(FloorActor);
    FloorActor->SetRootComponent(FloorBox);
    FloorActor->AddInstanceComponent(FloorBox);
    FloorBox->SetWorldLocation(FVector(OpenOrigin.X, OpenOrigin.Y, OpenOrigin.Z - 20.));
    FloorBox->SetBoxExtent(FVector(4000., 4000., 20.));
    FloorBox->SetMobility(EComponentMobility::Static);
    FloorBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    FloorBox->SetCollisionObjectType(ECC_WorldStatic);
    FloorBox->SetCollisionResponseToAllChannels(ECR_Block);
    FloorBox->CanCharacterStepUpOn = ECB_Yes;
    FloorBox->SetCanEverAffectNavigation(false);
    FloorBox->RegisterComponentWithWorld(World);
    World->InitializeActorsForPlay(FURL(), false);

    auto* Mode = World->SpawnActor<ALDGameMode>();
    auto* Public = World->SpawnActor<ALDGameState>();
    auto* Driver = World->SpawnActor<ALDCombatDirector>();
    auto* PC = World->SpawnActor<ALDPlayerController>();
    auto* Body = World->SpawnActor<ALDCharacter>();
    auto* Enemy = World->SpawnActor<ALDCharacter>();
    if (!Mode || !Public || !Driver || !PC || !Body || !Enemy) { return false; }
    FLDBuildPrimitivesAccess::Bind(*Mode, *Driver, Catalog);
    Mode->GameState = Public;
    World->CopyGameState(Mode, Public);
    Mode->bDemoWorld = Mode->bEntryAccepted = Mode->bAuthorityInitialized = true;
    Mode->MatchPhase = ELDMatchPhase::Development;

    FLDWorldRevision Revision;
    Revision.MapId = FName(*Geometry->MapId);
    Revision.LayoutRevision = uint32(Geometry->LayoutRevision);
    Revision.GeometryRevision = uint32(Geometry->GeometryRevision);
    if (!FLDBuildPrimitivesAccess::GiveSight(*Mode, *World, *Geometry, Revision, Runtime->Get().Parameters.VisionRadiusCm, StepErr))
    {
        Test.AddError(TEXT("Dash-retention GiveSight: ") + StepErr);
        return false;
    }

    const float HalfH = Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    Body->SetActorLocation(FVector(OpenOrigin.X, OpenOrigin.Y, OpenOrigin.Z + HalfH + 2.0));
    Enemy->SetActorLocation(FVector(OpenOrigin.X + 380., OpenOrigin.Y, OpenOrigin.Z + HalfH + 2.0));
    PC->SetPawn(Body);
    Body->Controller = PC;

    auto* Move = Cast<ULDCharacterMovementComponent>(Body->GetCharacterMovement());
    if (!Test.TestNotNull(TEXT("Demo movement component"), Move)) { return false; }
    Move->SetComponentTickEnabled(false);
    FFindFloorResult FloorHit;
    Move->FindFloor(Body->GetActorLocation(), FloorHit, false);
    Move->CurrentFloor = FloorHit;
    Move->SetMovementMode(MOVE_Walking);
    Move->SetBaseFromFloor(Move->CurrentFloor);

    const FLDCombatBodyRef SelfRef{{ELDVictimKind::Contender, FGuid::NewGuid(), 1}, FGuid::NewGuid()};
    const FLDCombatBodyRef EnemyRef{{ELDVictimKind::Contender, FGuid::NewGuid(), 1}, FGuid::NewGuid()};
    FGuid EnemyHandle;
    uint32 EnemyEpoch = 0;
    if (!FLDBuildPrimitivesAccess::BindReactionObserver(*Mode, *PC, {{SelfRef, Body}, {EnemyRef, Enemy}}, StepErr)
        || !Mode->Vision->FindObservedHandle(*PC, EnemyRef, EnemyHandle, EnemyEpoch))
    {
        Test.AddError(TEXT("Dash-retention observer: ") + StepErr);
        return false;
    }
    Mode->AuthorityNowMs = 0;
    Mode->AuthorityNowSeconds = 0.;
    Mode->LastWorldClockSample = World->GetTimeSeconds();
    Mode->AuthorityStep = {Mode->MatchContext, 1, 0., 0.};

    for (const TPair<FLDCombatBodyRef, ALDCharacter*>& Pair : TArray<TPair<FLDCombatBodyRef, ALDCharacter*>>{{SelfRef, Body}, {EnemyRef, Enemy}})
    {
        auto* CharMove = Pair.Value->GetCharacterMovement();
        CharMove->SetComponentTickEnabled(false);
        FFindFloorResult PairFloor;
        CharMove->SetMovementMode(MOVE_Walking);
        CharMove->FindFloor(Pair.Value->GetActorLocation(), PairFloor, false);
        CharMove->CurrentFloor = PairFloor;
        CharMove->SetBaseFromFloor(CharMove->CurrentFloor);
        auto& Life = Mode->Lives.FindOrAdd(Pair.Key.Victim.EntityId);
        Life.Kind = ELDVictimKind::Contender;
        Life.Phase = ELDLifePhase::Alive;
        Life.Life = 1;
        Life.Revision = 1;
        Life.Body = Pair.Key;
        Life.Actor = Pair.Value;
        Life.MotionBody = Pair.Key;
        Life.MotionStreamId = FGuid::NewGuid();
        Life.MotionLastFoot = CharMove->GetActorFeetLocation();
        Life.MotionGrounded = CharMove->IsMovingOnGround() && CharMove->CurrentFloor.IsWalkableFloor();
        Life.MotionFloor = CharMove->CurrentFloor.HitResult.GetComponent();
        FLDBodyCombatState& BState = FLDBuildPrimitivesAccess::Bodies(*Driver).Add(Pair.Value);
        BState.Identity = Pair.Key.BodyIdentity;
        BState.Victim = Pair.Key.Victim;
        BState.Resources.HpP2 = BState.Resources.MaxHpP2 = 100000;
        BState.Resources.Revision = 1;
        BState.AttributeProjection = LDAttributeProjection::Project(FLDAttributeBuildValues(1, {}), *Catalog).Value.GetValue();
        FLDCombatEntityRecord& Rec = FLDBuildPrimitivesAccess::Records(*Driver).Add(Pair.Key.Victim.EntityId);
        Rec.Kind = ELDVictimKind::Contender;
        Rec.Entity = Pair.Key.Victim.EntityId;
        Rec.Projection = BState.AttributeProjection;
    }
    auto* Registry = World->GetSubsystem<ULDMapRegistry>();
    int64 EndMs = 0;
    auto StepAuthority = [&](int64 DeltaMs)
    {
        EndMs += DeltaMs;
        World->Tick(LEVELTICK_TimeOnly, float(DeltaMs + 5) / 1000.f);
        const ELDCommitReject Begun = Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, EndMs);
        if (Begun != ELDCommitReject::None)
        {
            StepErr = FString::Printf(TEXT("BeginAuthorityStep reject=%d"), int32(Begun));
            return false;
        }
        return Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [&](const FLDGameplayWritePermit& Permit)
            {
                Mode->Lives[SelfRef.Victim.EntityId].NativeMotion.Reset();
                Mode->Lives[EnemyRef.Victim.EntityId].NativeMotion.Reset();
                if (!PC->Navigation->AdvanceAuthorityMotion(Mode->AuthorityStep, SelfRef, Permit, StepErr)) { return false; }
                auto EnemyBatch = MakeShared<FLDNativeMotionBatch>();
                EnemyBatch->Step = Mode->AuthorityStep;
                EnemyBatch->Body = EnemyRef;
                EnemyBatch->StreamId = Mode->Lives[EnemyRef.Victim.EntityId].MotionStreamId;
                EnemyBatch->World = Registry->Revision();
                EnemyBatch->PreviousSequence = Mode->Lives[EnemyRef.Victim.EntityId].MotionThroughSequence;
                EnemyBatch->ThroughSequence = EnemyBatch->PreviousSequence;
                EnemyBatch->StartFootCm = EnemyBatch->EndFootCm = Enemy->GetCharacterMovement()->GetActorFeetLocation();
                EnemyBatch->InitialSupport = EnemyBatch->FinalSupport = {
                    Mode->Lives[EnemyRef.Victim.EntityId].MotionGrounded,
                    Mode->Lives[EnemyRef.Victim.EntityId].MotionFloor
                };
                return Mode->CompleteNativeMotion(Mode->AuthorityStep, EnemyRef, Permit, EnemyBatch) == ELDCommitReject::None;
            }, StepErr)
            && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Actions, [&](const FLDGameplayWritePermit& Permit)
            {
                return PC->Navigation->ProcessAuthorityOrders(Permit, StepErr);
            }, StepErr)
            && Mode->FinishAuthorityStep(*Driver, StepErr);
    };

    // 1) MoveGround active while IsDashing() stays retained across the entire 0.18s EaseOutCubic dash and resumes steering immediately!
    ULDNavigationComponent& Nav = *PC->Navigation;
    Nav.EnsureBook({Mode->MatchContext.Generation, SelfRef.Victim.Life, 1, 0});
    if (!Test.TestTrue(TEXT("Voluntary dash starts on server"), Move->StartDemoDash(FVector(1., 0., 0.), 450., .18, StepErr) && Move->IsDashing())
        || !Test.TestTrue(TEXT("First 30ms dash step runs: ") + StepErr, StepAuthority(30) && Move->IsDashing()))
    {
        return false;
    }
    ULDNavigationComponent::FActiveOrder MidDashMove;
    MidDashMove.Request.Identity = {Mode->MatchContext.Generation, SelfRef.Victim.Life, 1, 0};
    MidDashMove.Request.Kind = ELDSpatialOrderKind::MoveGround;
    MidDashMove.Request.GroundCm = OpenOrigin + FVector(700., 180., 0.);
    MidDashMove.Request.SurfaceHint = TEXT("ground_main");
    MidDashMove.Match = Mode->MatchContext;
    MidDashMove.Body = SelfRef;
    MidDashMove.Destination = MidDashMove.Goal = OpenOrigin + FVector(700., 180., 0.);
    MidDashMove.Points = {Body->GetNavAgentLocation(), OpenOrigin + FVector(700., 180., 0.)};
    MidDashMove.PointIndex = 1;
    MidDashMove.Acceptance = 40.f;
    MidDashMove.LastHeartbeat = Mode->GetAuthorityNowSeconds();
    Nav.ActiveOrder = MidDashMove;
    for (int32 Tick = 0; Tick < 7; ++Tick)
    {
        if (!Test.TestTrue(TEXT("Mid-dash MoveGround step succeeds: ") + StepErr, StepAuthority(30))) { return false; }
    }
    Test.TestFalse(TEXT("Dash completed after 0.18s"), Move->IsDashing());
    Test.TestTrue(TEXT("MoveGround issued during IsDashing() is retained and actively steers toward destination after dash"),
        Nav.ActiveOrder.IsSet() && Nav.ActiveOrder->Request.Kind == ELDSpatialOrderKind::MoveGround
        && !Nav.AuthoritySteering(*Body).IsNearlyZero());

    // 2) Out-of-range AttackUnit (Enemy +420cm > 250cm AttackRangeCm -> AdmitOrder Plan() maps to NoCompletePath mid-dash)
    // submitted mid-dash while IsDashing() is retained instead of rejected, then admits & starts StartNavAttack upon landing!
    Enemy->SetActorLocation(Body->GetActorLocation() + FVector(420., 0., 0.));
    Mode->Lives[EnemyRef.Victim.EntityId].MotionLastFoot = Enemy->GetCharacterMovement()->GetActorFeetLocation();
    FLDBuildPrimitivesAccess::Records(*Driver)[SelfRef.Victim.EntityId].NextAttackAtMs = Mode->GetAuthorityNowMs() + 180;
    if (!Test.TestTrue(TEXT("Second voluntary dash starts"), Move->StartDemoDash(FVector(1., 0., 0.), 260., .18, StepErr) && Move->IsDashing())
        || !Test.TestTrue(TEXT("First 30ms of second dash runs: ") + StepErr, StepAuthority(30) && Move->IsDashing()))
    {
        return false;
    }
    FLDSpatialOrderRequest AttackReq;
    AttackReq.Identity = {Mode->MatchContext.Generation, SelfRef.Victim.Life, 2, 0};
    AttackReq.Kind = ELDSpatialOrderKind::AttackUnit;
    AttackReq.Observed = EnemyHandle;
    AttackReq.ObservationEpoch = EnemyEpoch;
    const FLDOrderReceipt Submitted = Nav.SubmitOrder({Mode->MatchContext, SelfRef, PC}, AttackReq);
    Test.TestEqual(TEXT("Out-of-range AttackUnit submitted mid-dash queues cleanly"), Submitted.Status, ELDOrderStatus::Queued);
    for (int32 Tick = 0; Tick < 8; ++Tick)
    {
        if (!Test.TestTrue(TEXT("Mid-dash out-of-range AttackUnit step succeeds: ") + StepErr, StepAuthority(30))) { return false; }
    }
    Test.TestFalse(TEXT("Second dash completed"), Move->IsDashing());
    return Test.TestTrue(TEXT("Out-of-range AttackUnit retained across mid-dash NoCompletePath and starts basic attack upon landing"),
        Nav.ActiveOrder.IsSet() && Nav.ActiveOrder->Request.Kind == ELDSpatialOrderKind::AttackUnit
        && FLDBuildPrimitivesAccess::Bodies(*Driver)[Body].Action.IsSet()
        && FLDBuildPrimitivesAccess::Bodies(*Driver)[Body].Action->Entry == ELDCombatEntry::Basic);
}

// ---- Issue #345: 16 cross-axis synergy unlock cards (U01..U16) + Batch 2/3 frameworks & reworked/new skills ----

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU01Test, "Lockdown.Rules.Combat.Cards.U01",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU01Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_brain_speed"), ELDDemoEffectOp::BrainSpeed, ELDCardTargetKind::Body},
        [this](FFixture& F, const FLDCombatBodyRef&, int32 Copies)
        {
            FLDAttributeBuildValues PlainBuild(10, {FLDStatPointsValue(TEXT("stat_brains"), 10)});
            FLDAttributeBuildValues BrainBuild = PlainBuild;
            for (int32 I = 0; I < Copies; ++I)
            {
                BrainBuild.Cards.Add({FName(TEXT("card_brain_speed")), uint16(I + 1), ELDCardTargetKind::Body});
            }
            const auto Plain = LDAttributeProjection::Project(PlainBuild, *F.Catalog);
            const auto Boosted = LDAttributeProjection::Project(BrainBuild, *F.Catalog);
            return TestTrue(TEXT("card_brain_speed converts AP steps into projected attack speed"),
                Plain.IsSuccess() && Boosted.IsSuccess()
                && Boosted.Value->Final.AttackSpeed.Numerator * Plain.Value->Final.AttackSpeed.Denominator
                    > Plain.Value->Final.AttackSpeed.Numerator * Boosted.Value->Final.AttackSpeed.Denominator);
        });
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU02Test, "Lockdown.Rules.Combat.Cards.U02",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU02Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_spellblade_echo"), ELDDemoEffectOp::SpellbladeEcho, ELDCardTargetKind::Body});
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU03Test, "Lockdown.Rules.Combat.Cards.U03",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU03Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_heavy_mallet"), ELDDemoEffectOp::HeavyMallet, ELDCardTargetKind::Body},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32)
        {
            const FLDDemoRational& Cap = F.Body(Holder).AttributeProjection.Final.AttackSpeed;
            return TestTrue(TEXT("card_heavy_mallet clamps projected AttackSpeed at 0.75 attacks/s"),
                Cap.Numerator * 4 <= 3 * Cap.Denominator);
        });
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU04Test, "Lockdown.Rules.Combat.Cards.U04",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU04Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_let_bullets_fly"), ELDDemoEffectOp::ProjectileFlightAmp, ELDCardTargetKind::Body});
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU05Test, "Lockdown.Rules.Combat.Cards.U05",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU05Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_eagle_stance"), ELDDemoEffectOp::EagleStance, ELDCardTargetKind::Body},
        [this](FFixture& F, const FLDCombatBodyRef& Holder, int32 Copies)
        {
            FString Error;
            FLDCombatActiveTerms BoltTerms;
            if (!ActiveTerms(*this, F, TEXT("active_snark_bolt"), BoltTerms)) { return false; }
            const auto Cm = [](const FLDDemoRational& V) { return V.Denominator > 0 ? double(V.Numerator) / double(V.Denominator) : 0.; };
            const double BaseBasicRangeCm = Cm(F.Body(Holder).AttributeProjection.Final.AttackRangeCm);
            double BaseSkillRangeCm = 0., BoostedSkillRangeCm = 0.;
            if (!FAccess::CastRange(*F.Driver, F.Body(Holder), BoltTerms.Target, BaseSkillRangeCm, Error)) { AddError(Error); return false; }
            F.Body(Holder).StillSinceMs = 100;
            F.Body(Holder).LastStillFootCm = F.Foot(Holder);
            F.Body(Holder).bHasLastStillFoot = true;
            F.Now(1000);
            if (!FAccess::AdvanceSynergyStates(*F.Driver, 1000, Error)
                || !FAccess::CastRange(*F.Driver, F.Body(Holder), BoltTerms.Target, BoostedSkillRangeCm, Error))
            { AddError(Error); return false; }
            const double BoostedBasicRangeCm = Cm(F.Body(Holder).AttributeProjection.Final.AttackRangeCm);
            return TestTrue(TEXT("Standing 0.8s activates eagle stance and extends basic and skill range by 160cm per copy"),
                FMath::IsNearlyEqual(BoostedBasicRangeCm, BaseBasicRangeCm + 160. * Copies, 0.5)
                && FMath::IsNearlyEqual(BoostedSkillRangeCm, BaseSkillRangeCm + 160. * Copies, 0.5));
        });
}

// U05's extra reach is the release's own: a line skill strikes and a ground skill lands as far as the range the order
// approached with, not the authored reach.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardU05ReleaseRangeTest, "Lockdown.Rules.Combat.Cards.U05ReleaseRange",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardU05ReleaseRangeTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    FString Error;
    const FLDCombatBodyRef Holder = F.AddBody(), Far = F.AddBody(ELDVictimKind::Contender, 10000000);
    F.Place(Holder, -400, 0);
    F.Place(Far, 290, 0);
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_eagle_stance"), ELDCardTargetKind::Body}})) { return false; }
    F.Body(Holder).StillSinceMs = 100;
    F.Body(Holder).LastStillFootCm = F.Foot(Holder);
    F.Body(Holder).bHasLastStillFoot = true;
    F.Now(1000);
    if (!TestTrue(TEXT("Standing still takes the stance: ") + Error, FAccess::AdvanceSynergyStates(*F.Driver, 1000, Error))) { return false; }
    // S09's 600 cm line: the body 690 cm ahead is inside 600 + 160.
    FLDCombatActiveTerms LineTerms;
    FLDCombatHit LinePayload;
    if (!Released(*this, F, Holder, TEXT("active_hose_down"), LineTerms, LinePayload)) { return false; }
    double LineRange = 0;
    if (!TestTrue(TEXT("The line's release range: ") + Error, FAccess::CastRange(*F.Driver, F.Body(Holder), LineTerms.Target, LineRange, Error))
        || !TestTrue(FString::Printf(TEXT("The stance reaches the body (%.0f cm)"), LineRange), LineRange >= 690.))
    { return false; }
    FLDCombatAction LineAction;
    LineAction.Kind = ELDCombatActionKind::Ability;
    LineAction.Direction = FVector(1, 0, 0);
    FAccess::PendingHits(*F.Driver).Reset();
    if (!TestTrue(TEXT("The line releases: ") + Error, FAccess::DeliverPayload(*F.Driver, F.Actor(Holder), F.Body(Holder), LineTerms,
        LineAction, LinePayload, FLDCombatBodyRef(), FVector::ZeroVector, F.Foot(Holder), 1000, Error))) { return false; }
    TestTrue(TEXT("The line strikes the body within its release range"),
        FAccess::PendingHits(*F.Driver).ContainsByPredicate([&Far](const FLDCombatHit& Hit) { return Hit.Target == Far; }));
    // N6's 560 cm ground point: a point 680 cm away is inside 560 + 160.
    FLDCombatActiveTerms TapeTerms;
    FLDCombatHit TapePayload;
    if (!Released(*this, F, Holder, TEXT("active_cordon_tape"), TapeTerms, TapePayload)) { return false; }
    FLDCombatAction TapeAction;
    TapeAction.TargetPoint = F.Foot(Holder) + FVector(680, 0, 0);
    bool bHandled = false;
    if (!TestTrue(TEXT("The cordon places: ") + Error,
        FAccess::DeliverTerms(*F.Driver, F.Body(Holder), TapeTerms, TapeAction, TapePayload, 1000, bHandled, Error) && bHandled
            && FAccess::Cordons(*F.Driver).Num() == 1)) { return false; }
    TestTrue(TEXT("The cordon stands at the point within its release range"),
        FVector::Dist2D(FAccess::Cordons(*F.Driver)[0].CentreCm, TapeAction.TargetPoint) < 1.);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU06Test, "Lockdown.Rules.Combat.Cards.U06",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU06Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_runaway_train"), ELDDemoEffectOp::RunawayTrain, ELDCardTargetKind::Dash});
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU08Test, "Lockdown.Rules.Combat.Cards.U08",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU08Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_skate_blade"), ELDDemoEffectOp::SkateBlade, ELDCardTargetKind::Body});
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU09Test, "Lockdown.Rules.Combat.Cards.U09",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU09Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_tonnage_crush"), ELDDemoEffectOp::TonnageCrush, ELDCardTargetKind::Body});
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU10Test, "Lockdown.Rules.Combat.Cards.U10",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU10Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_hulking_presence"), ELDDemoEffectOp::HulkingPresence, ELDCardTargetKind::Body});
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU11Test, "Lockdown.Rules.Combat.Cards.U11",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU11Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_iron_hedgehog"), ELDDemoEffectOp::IronHedgehog, ELDCardTargetKind::Body});
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU12Test, "Lockdown.Rules.Combat.Cards.U12",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU12Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_reactive_plating"), ELDDemoEffectOp::ReactivePlating, ELDCardTargetKind::Body});
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU13Test, "Lockdown.Rules.Combat.Cards.U13",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU13Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_desperado"), ELDDemoEffectOp::Desperado, ELDCardTargetKind::Body});
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU14Test, "Lockdown.Rules.Combat.Cards.U14",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU14Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_fuel_the_fire"), ELDDemoEffectOp::FuelTheFire, ELDCardTargetKind::Skill});
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU15Test, "Lockdown.Rules.Combat.Cards.U15",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU15Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    bool bGood = RunCardRule(*this, {TEXT("card_rogue_works"), ELDDemoEffectOp::RogueWorks, ELDCardTargetKind::Body});
    // Exact wind-vs-ground footprint intersection (circle, capsule band, sector).
    FLDGroundState FireCircle;
    FireCircle.Kind = ELDGroundStateKind::Fire;
    FireCircle.RadiusCm = 180.;
    FireCircle.CentreCm = FVector(750., 250., 0.);
    bGood &= TestFalse(TEXT("Corner miss at (750, 250) (nearest ~212cm > 180cm) does not intersect 600x200 fan corridor"),
        LDCombatElements::WindIntersectsGround(FVector::ZeroVector, FVector(1., 0., 0.), 600., 100., FireCircle));
    FireCircle.CentreCm = FVector(650., 150., 0.);
    bGood &= TestTrue(TEXT("Corner overlap at (650, 150) (nearest ~71cm <= 180cm) intersects 600x200 fan corridor"),
        LDCombatElements::WindIntersectsGround(FVector::ZeroVector, FVector(1., 0., 0.), 600., 100., FireCircle));
    FLDGroundState Band = FireCircle;
    Band.CentreCm = FVector(300., 320., 0.);
    Band.RadiusCm = 90.;
    Band.HalfLengthCm = 200.;
    Band.Heading = FVector2D(0., 1.);
    bGood &= TestTrue(TEXT("Capsule band reaching y=120 with 90cm radius intersects y=[-100,100] fan corridor"),
        LDCombatElements::WindIntersectsGround(FVector::ZeroVector, FVector(1., 0., 0.), 600., 100., Band));
    Band.CentreCm = FVector(300., 420., 0.);
    bGood &= TestFalse(TEXT("Capsule band stopping at y=220 with 90cm radius misses y=[-100,100] fan corridor"),
        LDCombatElements::WindIntersectsGround(FVector::ZeroVector, FVector(1., 0., 0.), 600., 100., Band));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardRuleU16Test, "Lockdown.Rules.Combat.Cards.U16",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCardRuleU16Test::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    return RunCardRule(*this, {TEXT("card_martial_scholar"), ELDDemoEffectOp::MartialScholar, ELDCardTargetKind::Body});
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDIssue345SkillsAndFrameworksTest, "Lockdown.Rules.Combat.Skills.Issue345",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDIssue345SkillsAndFrameworksTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    FString Error;

    // An attacker's ability hit, the template of the hits below.
    const FLDCombatBodyRef Attacker = F.AddBody();
    F.Place(Attacker, 180, 0);
    F.Now(1080);
    FLDCombatHit AbilityHit;
    AbilityHit.SourceBody = Attacker;
    AbilityHit.SourceEntity = Attacker.Victim.EntityId;
    AbilityHit.CreditOwner = Attacker.Victim.EntityId;
    AbilityHit.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("active_elbow"));
    AbilityHit.HitClass = ELDCombatHitClass::Ability;
    AbilityHit.BaseP2 = 20000;
    AbilityHit.DamageType = ELDDemoDamageType::Physical;

    // 2. Thick Skin 18-point keystone 35% MaxHP stagger bleed gate.
    const FLDCombatBodyRef Tank = F.AddBody();
    const auto TankProj = LDAttributeProjection::Project(FLDAttributeBuildValues(10, {FLDStatPointsValue(TEXT("stat_thick_skin"), 18)}), *F.Catalog);
    if (!TestTrue(TEXT("Tank 18-pt Thick Skin projection succeeds"), TankProj.IsSuccess())) { return false; }
    F.Body(Tank).BuildProjection = F.Body(Tank).AttributeProjection = TankProj.Value.GetValue();
    F.Body(Tank).Resources.HpP2 = F.Body(Tank).Resources.MaxHpP2 = 100000; // 1000 HP -> 35% cap = 350 HP (35000 P2)
    F.Body(Tank).KeystoneThickSkinReadyAtMs = 99999; // isolate bleed gate from flat guard
    FLDCombatHit NukingHit = AbilityHit;
    NukingHit.HitId = FGuid::NewGuid();
    NukingHit.EffectId = FGuid::NewGuid();
    NukingHit.Target = Tank;
    NukingHit.BaseP2 = 80000;
    if (!TestTrue(TEXT("Heavy hit on 18-pt Thick Skin resolves: ") + Error, F.Apply(NukingHit, Error))) { return false; }
    TestTrue(TEXT("Immediate HP loss is capped at 35% MaxHP (650 HP left) with excess queued in StaggerBleeds"),
        F.Body(Tank).Resources.HpP2 == 65000 && F.Body(Tank).StaggerBleeds.Num() == 1 && F.Body(Tank).StaggerBleeds[0].TicksLeft == 4);
    F.Now(2600);
    if (!TestTrue(TEXT("First stagger bleed tick settles after 0.5s: ") + Error, FAccess::AdvanceStaggerBleeds(*F.Driver, 2600, Error) && Drain(*this, F)))
    { return false; }
    TestTrue(TEXT("Stagger bleed drains deferred damage tick by tick"), F.Body(Tank).Resources.HpP2 < 65000);

    // 3. active_unplug ParryStance: 65% cut, disarm counter-shock, and Combo 3 arm.
    const FLDCombatBodyRef Parrier = F.AddBody(), Striker = F.AddBody();
    F.Place(Parrier, 1000, 0);
    F.Place(Striker, 1180, 0);
    if (!InstallCards(*this, F, Parrier, 6, {})) { return false; }
    F.Now(3000);
    if (!ReleaseOnQ(*this, F, Parrier, TEXT("active_unplug"), 10000)) { return false; }
    FLDCombatHit Strike = AbilityHit;
    Strike.HitId = FGuid::NewGuid();
    Strike.EffectId = FGuid::NewGuid();
    Strike.Target = Parrier;
    Strike.SourceBody = Striker;
    Strike.SourceEntity = Striker.Victim.EntityId;
    Strike.CreditOwner = Striker.Victim.EntityId;
    Strike.HitClass = ELDCombatHitClass::BasicPrimary;
    Strike.BaseP2 = 10000;
    F.Now(3100);
    if (!TestTrue(TEXT("Melee hit into active_unplug parry resolves: ") + Error, F.Apply(Strike, Error) && Drain(*this, F)))
    { return false; }
    TestTrue(TEXT("Parry arms ForcedCombo3Charges, sets Parried cue flag, and disarms nearby striker"),
        F.Body(Parrier).ForcedCombo3Charges >= 1
        && (F.Body(Parrier).Cues.LastHitFlags & LDObservation::Parried) != 0
        && !F.Body(Striker).Disarms.IsEmpty());

    // 4. active_snark_bolt drops collectible slipper on hit; walking over it refunds cooldown.
    const FLDCombatBodyRef Thrower = F.AddBody(), ShoeVictim = F.AddBody();
    F.Place(Thrower, -1000, 0);
    F.Place(ShoeVictim, -700, 0);
    if (!InstallCards(*this, F, Thrower, 6, {})) { return false; }
    FLDCombatActiveTerms ShoeTerms;
    FLDCombatHit ShoePayload;
    if (!Released(*this, F, Thrower, TEXT("active_snark_bolt"), ShoeTerms, ShoePayload)) { return false; }
    FLDCombatAction ShoeAction;
    ShoeAction.Direction = FVector(1, 0, 0);
    F.Now(4000);
    if (!TestTrue(TEXT("active_snark_bolt launches: ") + Error,
        FAccess::DeliverPayload(*F.Driver, F.Actor(Thrower), F.Body(Thrower), ShoeTerms, ShoeAction, ShoePayload,
            FLDCombatBodyRef(), FVector::ZeroVector, F.Foot(Thrower), 4000, Error)))
    { return false; }
    F.Now(4300);
    if (!TestTrue(TEXT("active_snark_bolt hits and spawns slipper drop: ") + Error,
        FAccess::AdvanceProjectiles(*F.Driver, Error) && Drain(*this, F)))
    { return false; }
    TestEqual(TEXT("Slipper drop spawned at impact"), FAccess::SlipperDrops(*F.Driver).Num(), 1);
    if (!FAccess::SlipperDrops(*F.Driver).IsEmpty())
    {
        const FVector DropFoot = FAccess::SlipperDrops(*F.Driver)[0].FootCm - F.Origin;
        F.Place(Thrower, DropFoot.X, DropFoot.Y);
    }
    if (!TestTrue(TEXT("Thrower walks over slipper drop: ") + Error, FAccess::AdvanceSlipperDrops(*F.Driver, 4350, Error)))
    { return false; }
    TestTrue(TEXT("Slipper drop consumed and LastPickupAtMs recorded"),
        FAccess::SlipperDrops(*F.Driver).IsEmpty() && F.Body(Thrower).Cues.LastPickupAtMs == 4350);

    // 5. active_cordon_tape places elastic cordon that bounces & slows crossing enemy.
    const FLDCombatBodyRef Warden = F.AddBody(), Trespasser = F.AddBody();
    F.Place(Warden, 0, 1000);
    F.Place(Trespasser, 200, 1000);
    if (!InstallCards(*this, F, Warden, 6, {})) { return false; }
    FLDCombatActiveTerms CordonTerms;
    FLDCombatHit CordonPayload;
    if (!Released(*this, F, Warden, TEXT("active_cordon_tape"), CordonTerms, CordonPayload)) { return false; }
    FLDCombatAction CordonAction;
    CordonAction.TargetPoint = F.Origin + FVector(200, 1000, 0);
    F.Now(5000);
    bool bCordonHandled = false;
    if (!TestTrue(TEXT("active_cordon_tape places cordon: ") + Error,
        FAccess::DeliverTerms(*F.Driver, F.Body(Warden), CordonTerms, CordonAction, CordonPayload, 5000, bCordonHandled, Error)
            && bCordonHandled))
    { return false; }
    TestEqual(TEXT("One cordon line active"), FAccess::Cordons(*F.Driver).Num(), 1);
    if (!TestTrue(TEXT("Enemy touching cordon bounces and slows: ") + Error,
        FAccess::AdvanceCordons(*F.Driver, 5050, Error) && Drain(*this, F)))
    { return false; }
    TestTrue(TEXT("Trespasser slowed and marked vulnerable by cordon"), !F.Body(Trespasser).Slows.IsEmpty()
        && !F.Body(Trespasser).Branch.Vulnerabilities.IsEmpty());

    // 5b. Released cordon stays active across normal caster death/respawn and is cleared only on departure/phase close.
    const FLDCombatBodyRef SecondTrespasser = F.AddBody();
    F.Place(SecondTrespasser, 200, 1000);
    F.Body(Warden).bPendingDeath = true;
    if (!TestTrue(TEXT("Cordon persists after caster pending death: ") + Error,
        FAccess::AdvanceCordons(*F.Driver, 5200, Error) && Drain(*this, F)))
    { return false; }
    TestEqual(TEXT("Cordon remains active after caster death"), FAccess::Cordons(*F.Driver).Num(), 1);
    TestTrue(TEXT("Persisting cordon still slows a crossing enemy after caster death"), !F.Body(SecondTrespasser).Slows.IsEmpty());

    // 6. Dual-host hit (active_crotch_grab triggers both Body and Skill medals): winning Tier-I Fire medal does not inherit
    // Tier-III secondary element or reaction bonus from an unselected Tier-III Water medal on the other host.
    const FLDCombatBodyRef DualHolder = F.AddBody(), DualTarget = F.AddBody();
    F.Place(DualHolder, -2000, 1000);
    F.Place(DualTarget, -1850, 1000);
    if (!InstallCards(*this, F, DualHolder, 6, {
        {TEXT("medal_fire"), ELDCardTargetKind::Body, NAME_None, ELDDemoElement::None, 1},
        {TEXT("medal_water"), ELDCardTargetKind::Skill, FName(TEXT("active_crotch_grab")), ELDDemoElement::None, 3}}))
    { return false; }
    FLDCombatHit DualHit = AbilityHit;
    DualHit.HitId = FGuid::NewGuid();
    DualHit.EffectId = FGuid::NewGuid();
    DualHit.Target = DualTarget;
    DualHit.SourceBody = DualHolder;
    DualHit.SourceEntity = DualHolder.Victim.EntityId;
    DualHit.CreditOwner = DualHolder.Victim.EntityId;
    DualHit.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("active_crotch_grab"));
    DualHit.HitClass = ELDCombatHitClass::Ability;
    DualHit.bDirectAbilityDamage = true;
    DualHit.bTriggersBasicOnHit = true;
    DualHit.BaseP2 = 5000;
    F.Now(6000);
    if (!TestTrue(TEXT("Dual-medal hit resolves: ") + Error, F.Apply(DualHit, Error) && Drain(*this, F)))
    { return false; }
    TestTrue(TEXT("Winning Tier-I Fire medal applies burn without triggering unselected Tier-III Water secondary reaction"),
        LDCombatKeywords::BurnActive(F.Body(DualTarget).Burn, 6000)
        && F.Body(DualTarget).ElementMark.Kind == ELDCombatElement::None
        && F.Body(DualTarget).ReactionLockedUntilMs <= 6000);

    // 7. Ordinary fire-skill hit with medal_fire overrides native burn stacks instead of summing them.
    const FLDCombatBodyRef SeetheCaster = F.AddBody(), SeetheTarget = F.AddBody();
    F.Place(SeetheCaster, -2000, -1000);
    F.Place(SeetheTarget, -1880, -1000);
    if (!InstallCards(*this, F, SeetheCaster, 6, {
        {TEXT("medal_fire"), ELDCardTargetKind::Skill, FName(TEXT("active_seethe")), ELDDemoElement::None, 1}}))
    { return false; }
    FLDCombatActiveTerms SeetheTerms;
    FLDCombatHit SeetheHit;
    if (!Released(*this, F, SeetheCaster, TEXT("active_seethe"), SeetheTerms, SeetheHit)) { return false; }
    SeetheHit.HitId = FGuid::NewGuid();
    SeetheHit.Target = SeetheTarget;
    F.Now(7000);
    if (!TestTrue(TEXT("Ordinary active_seethe hit with medal_fire resolves: ") + Error, F.Apply(SeetheHit, Error) && Drain(*this, F)))
    { return false; }
    TestTrue(TEXT("active_seethe carries native burn stacks"), SeetheHit.BurnStacks > 0);
    TestEqual(TEXT("Ordinary fire-medal hit applies only the medal's 2 burn layers rather than summing native stacks"),
        F.Body(SeetheTarget).Burn.Layers.Num(), 2);
    return true;
}

// A Ⅲ medal's hit attaches its primary element and then the fixed secondary of that primary (CONTENT_AND_BALANCE: fire,
// water -> shock; shock, chill -> water; rot -> fire), so every hit of one medal triggers the same reaction.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatMedalTier3SecondaryTest, "Lockdown.Rules.Combat.Elements.MedalTier3Secondary",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatMedalTier3SecondaryTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    struct FCase { const TCHAR* Medal; ELDCombatElement Primary; ELDCombatElement Secondary; };
    const FCase Cases[] = {
        {TEXT("medal_fire"), ELDCombatElement::Fire, ELDCombatElement::Shock},
        {TEXT("medal_water"), ELDCombatElement::Water, ELDCombatElement::Shock},
        {TEXT("medal_electric"), ELDCombatElement::Shock, ELDCombatElement::Water},
        {TEXT("medal_chill"), ELDCombatElement::Chill, ELDCombatElement::Water},
        {TEXT("medal_rot"), ELDCombatElement::Rot, ELDCombatElement::Fire}};
    bool bGood = true;
    for (const FCase& Case : Cases)
    {
        const FLDCombatBodyRef Holder = F.AddBody();
        F.Place(Holder, -300, 0);
        if (!InstallCards(*this, F, Holder, 6, {{Case.Medal, ELDCardTargetKind::Skill, FName(TEXT("active_elbow")), ELDDemoElement::None, 3}}))
        { return false; }
        const ELDCombatReaction Expected = LDCombatElements::ReactionOf(Case.Primary, Case.Secondary);
        for (int32 Trial = 0; Trial < 6; ++Trial)
        {
            // A fresh body on clean ground each time: what an earlier reaction left behind never joins this one.
            FAccess::GroundStates(*F.Driver).Reset();
            FAccess::Fogs(*F.Driver).Reset();
            FAccess::Zones(*F.Driver).Reset();
            FAccess::PendingHits(*F.Driver).Reset();
            const FLDCombatBodyRef Target = F.AddBody(ELDVictimKind::Contender, 10000000);
            F.Place(Target, 0, 0);
            FLDCombatHit Hit = FFixture::Hit(Holder, Target, 2000);
            Hit.Source = SourceOf(ELDCombatSourceKind::Learned, TEXT("active_elbow"));
            Hit.DamageType = ELDDemoDamageType::Physical;
            Hit.bDirectAbilityDamage = true;
            FAccess::Reactions(*F.Driver).Reset();
            FString Error;
            if (!TestTrue(FString::Printf(TEXT("%s hit resolves: %s"), Case.Medal, *Error), F.Apply(Hit, Error))) { return false; }
            const FLDCombatReactionFact* Fact = FAccess::Reactions(*F.Driver).FindByPredicate([&Target](const FLDCombatReactionFact& Each)
            { return Each.Primary == Target; });
            bGood &= TestTrue(FString::Printf(TEXT("%s Ⅲ (trial %d) reacts with its fixed secondary"), Case.Medal, Trial),
                Fact && Fact->Kind == Expected);
            F.Body(Target).bPendingDeath = true;
        }
        F.Body(Holder).bPendingDeath = true;
    }
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatCordonBoostTest, "Lockdown.Rules.Combat.Skills.CordonBoost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatCordonBoostTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Warden = F.AddBody(), Target = F.AddBody();
    F.Place(Warden, 0, 0);
    F.Place(Target, 2000, 2000);
    if (!InstallCards(*this, F, Warden, 6, {})) { return false; }
    FString Error;
    FLDCombatActiveTerms CordonTerms;
    FLDCombatHit CordonPayload;
    if (!Released(*this, F, Warden, TEXT("active_cordon_tape"), CordonTerms, CordonPayload)) { return false; }
    FLDCombatAction CordonAction;
    CordonAction.TargetPoint = F.Origin + FVector(300, 0, 0);
    F.Now(1000);
    bool bHandled = false;
    if (!TestTrue(TEXT("active_cordon_tape places its cordon: ") + Error,
        FAccess::DeliverTerms(*F.Driver, F.Body(Warden), CordonTerms, CordonAction, CordonPayload, 1000, bHandled, Error) && bHandled)
        || !TestEqual(TEXT("One cordon"), FAccess::Cordons(*F.Driver).Num(), 1))
    { return false; }
    const auto& Cordon = FAccess::Cordons(*F.Driver)[0];
    const int64 RatioBp = Cordon.Terms.RatioBp;
    if (!TestTrue(TEXT("The approved cordon boosts its owner's flights"), RatioBp > 0)) { return false; }
    // Shoot straight across the cordon line, from one side of it to a target on the other.
    const FVector Normal(-Cordon.Tangent.Y, Cordon.Tangent.X, 0);
    const FVector Centre = Cordon.CentreCm - F.Origin;
    F.Place(Warden, Centre.X - Normal.X * 250, Centre.Y - Normal.Y * 250);
    F.Place(Target, Centre.X + Normal.X * 350, Centre.Y + Normal.Y * 350);
    FLDCombatActiveTerms BoltTerms;
    FLDCombatHit BoltPayload;
    if (!Released(*this, F, Warden, TEXT("active_snark_bolt"), BoltTerms, BoltPayload)) { return false; }
    FLDCombatAction BoltAction;
    BoltAction.Direction = Normal;
    if (!TestTrue(TEXT("The owner's bolt is released toward the cordon: ") + Error,
        FAccess::DeliverPayload(*F.Driver, F.Actor(Warden), F.Body(Warden), BoltTerms, BoltAction, BoltPayload,
            FLDCombatBodyRef(), FVector::ZeroVector, F.Foot(Warden), 1100, Error))) { return false; }
    TArray<FLDCombatHit> Contacts;
    for (int64 At = 1150; At <= 2600 && Contacts.IsEmpty(); At += 50)
    {
        F.Now(At);
        if (!TestTrue(TEXT("The bolt advances through the cordon: ") + Error, FAccess::AdvanceProjectiles(*F.Driver, Error))) { return false; }
        for (const FLDCombatHit& Hit : FAccess::PendingHits(*F.Driver)) { if (Hit.Target == Target) { Contacts.Add(Hit); } }
    }
    if (!TestEqual(TEXT("The boosted bolt reaches the target beyond the cordon"), Contacts.Num(), 1)) { return false; }
    const int64 Base = BoltPayload.PackageScaleBp;
    TestEqual(TEXT("The cordon's damage boost rides the package multiplier"), Contacts[0].PackageScaleBp,
        Base / 10000 * (10000 + RatioBp) + Base % 10000 * (10000 + RatioBp) / 10000);
    TestTrue(TEXT("The delivery share stays within its domain"), Contacts[0].DeliveryScaleBp >= 0 && Contacts[0].DeliveryScaleBp <= 10000);
    TestTrue(TEXT("The boosted hit evaluates without an authority fault"), Drain(*this, F));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatFrenzyThirdWaveTest, "Lockdown.Rules.Combat.Skills.FrenzyThirdWave",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatFrenzyThirdWaveTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Brawler = F.AddBody(), Target = F.AddBody();
    F.Place(Brawler, 0, 0);
    F.Place(Target, 150, 0);
    if (!InstallCards(*this, F, Brawler, 6, {})) { return false; }
    FString Error;
    FLDCombatActiveTerms Terms;
    if (!ActiveTerms(*this, F, TEXT("active_flurry_rush"), Terms)) { return false; }
    const FLDDemoEffectDefinition* Frenzy = FindEffect(Terms.Values, ELDDemoEffectOp::FrenzyWaves);
    if (!TestNotNull(TEXT("active_flurry_rush has its frenzy waves"), Frenzy)) { return false; }
    // The frenzy as its release leaves it, with branch 3B1 (content: frenzy_waves.third_multiplier 1.8) on the third wave.
    constexpr int64 ThirdBp = 18000;
    F.Body(Brawler).ActiveFrenzy = *Frenzy;
    F.Body(Brawler).ActiveFrenzy->MultiplierBp = ThirdBp;
    F.Body(Brawler).FrenzySource = SourceOf(ELDCombatSourceKind::Learned, TEXT("active_flurry_rush"));
    F.Body(Brawler).FrenzyUntilMs = 5000;
    // T02-14: the waves of one activation are its one cast.
    F.Body(Brawler).FrenzyEffectId = FGuid::NewGuid();
    F.Body(Brawler).FrenzyLedger = MakeShared<FLDCombatCastLedger>();
    FLDCombatAction Third = BasicAt(Target, 7);
    Third.ComboStep = 3;
    F.Now(1100);
    if (!TestTrue(TEXT("The third basic lands and throws its wave: ") + Error,
        FAccess::LandBasic(*F.Driver, F.Actor(Brawler), F.Body(Brawler), Third, Error))) { return false; }
    const FLDCombatProjectile* Wave = FAccess::Projectiles(*F.Driver).FindByPredicate([](const FLDCombatProjectile& P)
        { return P.Payload.Source.Kind == ELDCombatSourceKind::Learned; });
    if (!TestNotNull(TEXT("The frenzy wave flies"), Wave)) { return false; }
    TestTrue(TEXT("The wave carries its activation's effect and cast ledger"), Wave->EffectId == F.Body(Brawler).FrenzyEffectId
        && Wave->Payload.EffectId == F.Body(Brawler).FrenzyEffectId && Wave->Payload.CastLedger == F.Body(Brawler).FrenzyLedger);
    TestEqual(TEXT("The third wave's boost rides the package multiplier"), Wave->Payload.PackageScaleBp,
        int64(10000) / 10000 * ThirdBp + int64(10000) % 10000 * ThirdBp / 10000);
    TestTrue(TEXT("The wave's delivery share stays within its domain"), Wave->Payload.DeliveryScaleBp >= 0 && Wave->Payload.DeliveryScaleBp <= 10000);
    for (int64 At = 1150; At <= 1600; At += 50)
    {
        F.Now(At);
        if (!TestTrue(TEXT("The wave advances: ") + Error, FAccess::AdvanceProjectiles(*F.Driver, Error))) { return false; }
    }
    TestTrue(TEXT("The boosted wave's hits evaluate without an authority fault"), Drain(*this, F));
    return true;
}

// C-09: the committing branches wind up longer than their base forms (S03 2A, S13 2B 0.30 s, S02 2B 0.28 s, their rank 3
// forms too), and S17 2B's armed empowered basic winds up 1.6 times as long while it is live.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatCommitWindupsTest, "Lockdown.Rules.Combat.Skills.CommitWindups",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatCommitWindupsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    FString Error;
    struct FExpect { const TCHAR* Id; ELDSkillBranch Rank2; ELDSkillBranch Rank3; int64 Ms; };
    for (const FExpect& Row : {FExpect{TEXT("active_crotch_grab"), ELDSkillBranch::A, ELDSkillBranch::A1, 300},
        FExpect{TEXT("active_charged_ram"), ELDSkillBranch::B, ELDSkillBranch::B2, 300},
        FExpect{TEXT("active_pants_down"), ELDSkillBranch::B, ELDSkillBranch::B1, 280}})
    {
        const FLDDemoAbilityDefinition* Ability=nullptr;
        if (!TestTrue(Row.Id,F.Catalog->FindAbility(Row.Id,Ability,Error))) { return false; }
        const FLDDemoAbilityBranch* Two=Ability->FindBranch(Row.Rank2);
        const FLDDemoAbilityBranch* Three=Ability->FindBranch(Row.Rank3);
        TestTrue(FString::Printf(TEXT("%s's committing branch and its rank 3 wind up %lld ms, longer than the base"),Row.Id,Row.Ms),
            Two && Three && Two->WindupMs==Row.Ms && Three->WindupMs==Row.Ms && Ability->WindupMs<Row.Ms);
    }
    const FLDDemoAbilityDefinition* Triple=nullptr;
    if (!TestTrue(TEXT("S17"),F.Catalog->FindAbility(TEXT("active_triple_combo"),Triple,Error))) { return false; }
    const FLDDemoAbilityValues* Heavy=F.Catalog->FindValues(*Triple,1,ELDSkillBranch::B);
    const FLDDemoEffectDefinition* Empower=Heavy ? FindEffect(*Heavy,ELDDemoEffectOp::EmpowerBasic) : nullptr;
    TestTrue(TEXT("S17 2B's empowered basic winds up 1.6 times as long"),Empower && Empower->MultiplierBp==16000);
    FLDCombatEmpower Armed;
    Armed.WindupScaleBp=16000;
    Armed.ExpiresAtMs=5000;
    FLDCombatEmpower Plain;
    Plain.ExpiresAtMs=9000;
    TestEqual(TEXT("A live heavy package scales the next basic's windup"),LDCombatControl::EmpoweredWindupScaleBp({Plain,Armed},4999),int64(16000));
    TestEqual(TEXT("A lapsed one does not"),LDCombatControl::EmpoweredWindupScaleBp({Plain,Armed},5000),int64(10000));
    return true;
}
// C-11: control that stops a committing branch (S13 2B here) before its release puts half its hasted cooldown on the skill;
// cancelling it, a base form and a control after the release moment cost nothing.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatInterruptedCommitCooldownTest, "Lockdown.Rules.Combat.Skills.InterruptedCommitCooldown",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatInterruptedCommitCooldownTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    FString Error;
    const TCHAR* Ram=TEXT("active_charged_ram");
    const FLDCombatBodyRef Caster=F.AddBody();
    if (!InstallCards(*this,F,Caster,6,{})) { return false; }
    FLDBodyCombatState& Body=F.Body(Caster);
    FLDCombatEntityRecord& Record=FAccess::Records(*F.Driver).FindChecked(Caster.Victim.EntityId);
    Record.Projection=Body.AttributeProjection;
    const FLDDemoAbilityDefinition* Ability=nullptr;
    if (!TestTrue(TEXT("S13"),F.Catalog->FindAbility(Ram,Ability,Error) && Ability)) { return false; }
    for (const FLDDemoAbilityBranch& Branch : Ability->Branches)
    {
        TestEqual(TEXT("Only S13's committing B forms carry the interrupt cooldown"),Branch.InterruptCooldownBp,
            Branch.Path==ELDSkillBranch::B || Branch.Path==ELDSkillBranch::B1 || Branch.Path==ELDSkillBranch::B2 ? int64(5000) : int64(0));
    }
    const FLDDemoAbilityValues* Values=F.Catalog->FindValues(*Ability,6,ELDSkillBranch::B);
    int64 FullMs=0;
    if (!TestTrue(TEXT("S13 2B's hasted cooldown"),Values && LDTactical::CooldownDurationMs(Values->CooldownMs,
        Body.AttributeProjection.Final.CooldownHasteP2,F.Catalog->Get().Formulas.HasteScaleP2,FullMs,Error)))
    { return false; }
    FullMs=FMath::Max(FullMs,F.Catalog->Get().Parameters.SkillRanks.CooldownFloorMs);
    const auto Windup=[&](ELDSkillBranch Branch, int64 StartMs, int64 StopMs, ELDCombatReject Reason)
    {
        Record.Build.Actives={{FName(Ram),ELDCombatEntry::Q,Branch}};
        FLDCombatTrack& Track=TrackOf(F,Caster,Ram,0);
        Track.LastDurationMs=0;
        Body.Resources.MomentumP2=5000;
        F.Now(StartMs);
        FLDCombatAction Action;
        Action.Kind=ELDCombatActionKind::Ability;
        Action.Key.Origin=ELDCombatRequestOrigin::Nav;
        Action.Key.Entity=Caster.Victim.EntityId;
        Action.Entry=ELDCombatEntry::Q;
        Action.Source=SourceOf(ELDCombatSourceKind::Learned,Ram);
        Action.StartedAtMs=StartMs;
        Action.ReleaseAtMs=StartMs+300;
        Body.Action=Action;
        F.Now(StopMs);
        FAccess::AbandonAction(*F.Driver,Body,Reason);
        return Track.ReadyAtMs;
    };
    TestEqual(TEXT("A stun in the windup costs half the cooldown"),Windup(ELDSkillBranch::B,1000,1100,ELDCombatReject::ControlBlocked),
        1100+FullMs/2);
    TestEqual(TEXT("The skill shows that part as its cooldown"),TrackOf(F,Caster,Ram,1100+FullMs/2).LastDurationMs,FullMs/2);
    TestFalse(TEXT("The interrupted action ends"),Body.Action.IsSet());
    TestEqual(TEXT("Nothing is paid or refunded"),Body.Resources.MomentumP2,int64(5000));
    TestEqual(TEXT("Cancelling the committing windup is free"),Windup(ELDSkillBranch::B,5000,5100,ELDCombatReject::Cancelled),int64(0));
    TestEqual(TEXT("The base form's interrupt is free"),Windup(ELDSkillBranch::None,9000,9100,ELDCombatReject::ControlBlocked),int64(0));
    TestEqual(TEXT("Control at the release moment costs nothing extra"),
        Windup(ELDSkillBranch::B,13000,13300,ELDCombatReject::ControlBlocked),int64(0));
    return true;
}

// C-10 prototype on the single control path: off, nothing is recorded; on, a stun-locked contender triggers at 2 s of lost
// agency, V-Cut ends the stun, the guard refuses the next hard control and turns a knockback into a roll; V-Next keeps it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatAgencyPrototypeTest, "Lockdown.Rules.DemoBuildPrimitives.AgencyPrototype",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatAgencyPrototypeTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Caster=F.AddBody(), Victim=F.AddBody(), Other=F.AddBody();
    const auto Commit=[&](const FLDCombatBodyRef& Ref, ELDControlKind Kind, int64 AtMs, int64 DurationMs)
    {
        F.Now(AtMs);
        FLDControlApplication App;
        App.Kind=Kind;
        App.EffectId=FGuid::NewGuid();
        App.SourceEntity=App.CreditOwner=Caster.Victim.EntityId;
        App.SourceBody=Caster;
        App.DurationMs=DurationMs;
        FString Error;
        bool bApplied=false;
        if (!F.Driver->CommitControl(F.Body(Ref),App,AtMs,bApplied,Error)) { AddError(Error); }
        return bApplied;
    };
    FLDProtoSettings& Proto=FAccess::Proto(*F.Driver);
    Proto=FLDProtoSettings();
    TestTrue(TEXT("Off: a stun lands as before"),Commit(Victim,ELDControlKind::Stun,1000,2500));
    TestTrue(TEXT("and records no agency"),F.Body(Victim).Agency.Losses.IsEmpty());
    F.Body(Victim).Stuns.Reset();
    F.Body(Victim).HardControl=FLDHardControlChain();

    Proto.bAgency=true;
    TestTrue(TEXT("On: a 2.5 s stun lands"),Commit(Victim,ELDControlKind::Stun,10000,2500));
    TestEqual(TEXT("its 1.4 s of lost agency are due at 11.4 s"),
        LDCombatControl::AgencyDueMs(F.Body(Victim).Agency,10000,Proto.Agency),int64(11400));
    F.Now(11400);
    FAccess::AdvanceAgency(*F.Driver,11400);
    FLDBodyCombatState& Body=F.Body(Victim);
    TestTrue(TEXT("V-Cut ends the stun at the trigger"),Body.Stuns.IsEmpty() && Body.Agency.GuardUntilMs==12400);
    TestFalse(TEXT("The guard refuses a new hard control"),Commit(Victim,ELDControlKind::Stun,12000,1000));
    TestTrue(TEXT("A knockback in the guard still lands"),Commit(Victim,ELDControlKind::Knockback,12100,300));
    TestTrue(TEXT("as a roll that blocks nothing"),Body.Knockbacks.IsEmpty()
        && !F.Driver->IsActionBlocked(Body,ELDCombatControlAction::Basic));
    TestTrue(TEXT("After the guard a stun lands again"),Commit(Victim,ELDControlKind::Stun,12400,500));
    FAccess::AdvanceAgency(*F.Driver,12800);
    TestEqual(TEXT("No second trigger inside the cooldown"),Body.Agency.LastTriggerMs,int64(11400));

    Proto.Agency.bCut=false;
    TestTrue(TEXT("V-Next: a 2.5 s stun lands"),Commit(Other,ELDControlKind::Stun,20000,2500));
    FAccess::AdvanceAgency(*F.Driver,21400);
    TestTrue(TEXT("it triggers but keeps the stun"),F.Body(Other).Agency.LastTriggerMs==21400 && F.Body(Other).Stuns.Num()==1);
    TestFalse(TEXT("while the next hard control is refused"),Commit(Other,ELDControlKind::Root,21500,1000));
    return true;
}

// C-14 prototype: -LDProtoPotDelay retimes only S08's 2B ground impacts (2B, 3B1, 3B2); its 2A zone, its base form and
// every other skill keep their content, and without the switch 2B lands at once as authored.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatPotDelayPrototypeTest, "Lockdown.Rules.DemoBuildPrimitives.PotDelayPrototype",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatPotDelayPrototypeTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Caster=F.AddBody();
    if (!InstallCards(*this,F,Caster,6,{})) { return false; }
    FLDCombatEntityRecord& Record=FAccess::Records(*F.Driver).FindChecked(Caster.Victim.EntityId);
    Record.Projection=F.Body(Caster).AttributeProjection;
    const auto ImpactDelay=[&](const TCHAR* Id, ELDSkillBranch Branch)
    {
        Record.Build.Actives={{FName(Id),ELDCombatEntry::Q,Branch}};
        const FLDDemoAbilityDefinition* Ability=nullptr;
        FString Error;
        FLDCombatActiveTerms Terms;
        if (!F.Catalog->FindAbility(Id,Ability,Error)
            || !FAccess::ActiveOf(*F.Driver,Record,SourceOf(ELDCombatSourceKind::Learned,Id),Ability,Terms))
        { AddError(FString::Printf(TEXT("No terms for %s"),Id)); return int64(-2); }
        const FLDDemoEffectDefinition* Impact=FindEffect(Terms.Values,ELDDemoEffectOp::GroundImpact);
        return Impact ? Impact->DelayMs : int64(-1);
    };
    const TCHAR* Pot=TEXT("active_quick_meeting");
    FAccess::Proto(*F.Driver)=FLDProtoSettings();
    TestEqual(TEXT("Off: 2B lands at once as authored"),ImpactDelay(Pot,ELDSkillBranch::B),int64(0));
    FAccess::Proto(*F.Driver).PotDelayMs=450;
    for (const ELDSkillBranch Branch : {ELDSkillBranch::B,ELDSkillBranch::B1,ELDSkillBranch::B2})
    { TestEqual(TEXT("On: every 2B form lands after the switch's delay"),ImpactDelay(Pot,Branch),int64(450)); }
    TestEqual(TEXT("2A keeps its zone and no impact"),ImpactDelay(Pot,ELDSkillBranch::A),int64(-1));
    TestEqual(TEXT("The base form has no impact"),ImpactDelay(Pot,ELDSkillBranch::None),int64(-1));
    const FLDDemoAbilityDefinition* Brick=nullptr;
    FString Error;
    const FLDDemoAbilityValues* BrickValues=F.Catalog->FindAbility(TEXT("active_calculus_drop"),Brick,Error) && Brick
        ? F.Catalog->FindValues(*Brick,6,ELDSkillBranch::None) : nullptr;
    const FLDDemoEffectDefinition* BrickImpact=BrickValues ? FindEffect(*BrickValues,ELDDemoEffectOp::GroundImpact) : nullptr;
    TestTrue(TEXT("Another impact skill keeps its content delay"),BrickImpact
        && ImpactDelay(TEXT("active_calculus_drop"),ELDSkillBranch::None)==BrickImpact->DelayMs);
    return true;
}

// C-09 commit tell: a committing branch (S13 2B) winding up is public until its release, a plain one never; the C-10
// prototype guard is public only while -LDProtoAgency is on.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatCommitTellTest, "Lockdown.Rules.DemoSkillExpansion.CommitTell",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatCommitTellTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const TCHAR* Ram=TEXT("active_charged_ram");
    const FLDCombatBodyRef Caster=F.AddBody();
    if (!InstallCards(*this,F,Caster,6,{})) { return false; }
    FLDCombatEntityRecord& Record=FAccess::Records(*F.Driver).FindChecked(Caster.Victim.EntityId);
    Record.Projection=F.Body(Caster).AttributeProjection;
    const FLDDemoAbilityDefinition* Ability=nullptr;
    FString Error;
    if (!TestTrue(TEXT("S13"),F.Catalog->FindAbility(Ram,Ability,Error) && Ability)) { return false; }
    const auto Committing=[&](ELDSkillBranch Branch)
    {
        Record.Build.Actives={{FName(Ram),ELDCombatEntry::Q,Branch}};
        FLDCombatActiveTerms Terms;
        return FAccess::ActiveOf(*F.Driver,Record,SourceOf(ELDCombatSourceKind::Learned,Ram),Ability,Terms) && Terms.bCommitWindup;
    };
    TestTrue(TEXT("S13 2B starts committing"),Committing(ELDSkillBranch::B));
    TestTrue(TEXT("and so does its rank 3"),Committing(ELDSkillBranch::B2));
    TestFalse(TEXT("the base form does not"),Committing(ELDSkillBranch::None));
    TestFalse(TEXT("nor 2A"),Committing(ELDSkillBranch::A));
    FLDBodyCombatState& Body=F.Body(Caster);
    const auto Flags=[&](bool bCommit, int64 NowMs)
    {
        FLDCombatAction Action;
        Action.Kind=ELDCombatActionKind::Ability;
        Action.Entry=ELDCombatEntry::Q;
        Action.Source=SourceOf(ELDCombatSourceKind::Learned,Ram);
        Action.StartedAtMs=1000;
        Action.ReleaseAtMs=1300;
        Action.bCommitWindup=bCommit;
        Body.Action=Action;
        F.Now(NowMs);
        FLDObservedPublicFacts Facts;
        FString ReadError;
        if (!F.Driver->AppendObservedAction(F.Actor(Caster),NowMs,Facts,ReadError)) { AddError(ReadError); }
        return Facts.CueFlags;
    };
    TestEqual(TEXT("A committing windup shows its tell"),Flags(true,1100),uint8(LDObservation::CommitWindup));
    TestEqual(TEXT("A plain windup shows none"),Flags(false,1100),uint8(0));
    TestEqual(TEXT("The tell ends at the release moment"),Flags(true,1300),uint8(0));
    Body.Action.Reset();
    Body.Agency.GuardUntilMs=3000;
    FAccess::Proto(*F.Driver)=FLDProtoSettings();
    F.Now(2000);
    FLDObservedPublicFacts Facts;
    TestTrue(TEXT("Without the switch no guard is public"),F.Driver->AppendObservedAction(F.Actor(Caster),2000,Facts,Error)
        && Facts.CueFlags==0 && !F.Driver->IsProtoAgencyGuarded(Caster.Victim.EntityId));
    FAccess::Proto(*F.Driver).bAgency=true;
    TestTrue(TEXT("With it the guard is public and the owner's own"),F.Driver->AppendObservedAction(F.Actor(Caster),2000,Facts,Error)
        && Facts.CueFlags==LDObservation::ProtoAgencyGuard && F.Driver->IsProtoAgencyGuarded(Caster.Victim.EntityId));
    return true;
}

// ---- C-10 prototype criteria probe (S3b spec §C1): not a rule test, run by Scripts/RunAgencyProbe.ps1.
// The native counterpart of the L2 control_chain_model.py: the same scripted attackers (perfect chaining, controls only, no
// damage or motion) commit their controls through the authority's single control path, so diminishing returns, the agency
// meter, guard, roll and V-Cut/V-Next are the production code. Each scenario runs with the prototype off, V-Cut and V-Next;
// the victim cannot escape while IsActionBlocked(Move) or taunted, sampled every 10 ms. Writes Artifacts/ProtoAgency/agency-probe-*.json.
namespace LDAgencyProbe
{
struct FSkill
{
    const TCHAR* Name;
    ELDControlKind Kind;
    int64 DurMs, CdMs, WindupMs;
    int64 WallStunMs = 0;
    ELDControlKind ExtraKind = ELDControlKind::Slow;
    int64 ExtraMs = 0;
};
struct FAttacker { TArray<FSkill> Skills; int64 Haste = 0; int64 ReactMs = 0; };
struct FScenario { const TCHAR* Name; TArray<FAttacker> Attackers; bool bWalls = true; };
struct FPending { int64 LandMs; int32 Attacker; FSkill Skill; };
struct FSpan { int64 Start, End; };
struct FResult
{
    double NoMoveS = 0, Worst4S = 0, LongestS = 0, Combo3S = 0;
    double FirstEscapeS = -1;
    int32 Windows = 0, Triggers = 0, Guarded = 0, Rolls = 0;
    double FirstTriggerS = -1;
};

// Rank values mirrored from control_chain_model.py (content.json ranks 1-3; 2B/3B1 from the branch patches).
const FSkill S02{TEXT("S02_root"), ELDControlKind::Root, 1100, 6000, 140};
const FSkill N1{TEXT("N1_push"), ELDControlKind::Knockback, 120, 4200, 150};
const FSkill N1_3B1{TEXT("N1_3B1_root"), ELDControlKind::Root, 600, 4200, 650};
const FSkill S01{TEXT("S01_kick"), ELDControlKind::Knockback, 250, 4200, 150};
const FSkill S01Wall{TEXT("S01_2B3B1"), ELDControlKind::Knockback, 250, 4200, 150, 800};
const FSkill S09Wall{TEXT("S09_2B3B1"), ELDControlKind::Knockback, 150, 4900, 200, 800};
const FSkill S22Silence{TEXT("S22_2B3B1"), ELDControlKind::Knockback, 150, 5600, 150, 0, ELDControlKind::Silence, 1000};
const FSkill S03Stun{TEXT("S03_backstab"), ELDControlKind::Stun, 1100, 6300, 120};
const FSkill S15_2A{TEXT("S15_2A"), ELDControlKind::Taunt, 1400, 8400, 200};
const FSkill ThirdShove{TEXT("card_third_shove"), ELDControlKind::Knockback, 120, 2600, 150, 800};
const FSkill Freeze{TEXT("freeze_reaction"), ELDControlKind::Root, 1200, 4200, 150};

TArray<FScenario> Scenarios()
{
    return {
        {TEXT("A_control_solo_L10"), {{{S02, N1, S01}, 18}}},
        {TEXT("B_knockback_wall_solo"), {{{S01Wall, S09Wall, ThirdShove}, 0}}},
        {TEXT("B_knockback_open_field"), {{{S01Wall, S09Wall, ThirdShove}, 0}}, false},
        {TEXT("C_control_haste150"), {{{S02, N1_3B1, S01}, 150}}},
        {TEXT("C_control_haste400_cap"), {{{S02, N1_3B1, S01}, 400}}},
        {TEXT("D_gank_3v1"), {{{S02}}, {{S03Stun, S01}}, {{S15_2A, N1}}}},
        {TEXT("D_gank_3v1_reactive"), {{{S02}, 0, 250}, {{S03Stun, S01}, 0, 250}, {{S15_2A, N1}, 0, 250}}},
        {TEXT("F_gank_haste100_wall"), {{{S01Wall, S02}, 100}, {{S09Wall, S03Stun}, 100}, {{S15_2A, ThirdShove}, 100}}},
        {TEXT("E_freeze_plus_root"), {{{Freeze, S02, S22Silence}, 40}}},
    };
}

constexpr int64 TickMs = 10, HorizonMs = 8000, ActionWindowMs = 350, T0 = 10000;

bool IsNoMove(ELDControlKind Kind)
{ return Kind == ELDControlKind::Root || Kind == ELDControlKind::Stun || Kind == ELDControlKind::Knockback || Kind == ELDControlKind::Taunt; }

// The expiry of the instance EffectId committed on Body, -1 when none landed (refused, rolled or absent).
int64 ExpiryOf(const FLDBodyCombatState& Body, const FGuid& EffectId)
{
    for (const TArray<FLDCombatRoot>* Rows : {&Body.Roots, &Body.Stuns, &Body.Knockbacks, &Body.Disarms, &Body.Silences})
    {
        if (const FLDCombatRoot* Row = Rows->FindByPredicate([&EffectId](const FLDCombatRoot& R) { return R.EffectId == EffectId; }))
        { return Row->ExpiresAtMs; }
    }
    return Body.Taunt.IsSet() && Body.Taunt->EffectId == EffectId ? Body.Taunt->ExpiresAtMs : -1;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDAgencyCriteriaProbe, "Lockdown.Probe.AgencyCriteria",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDAgencyCriteriaProbe::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    using namespace LDAgencyProbe;
    // The prototype's parameters come from this process's own switches (-LDProtoAgencyThreshold=... and so on).
    FLDProtoSettings Base;
    FString Error;
    if (!TestTrue(TEXT("Probe switches: ") + Error, LDProto::Parse(FCommandLine::Get(), Base, Error))) { return false; }
    struct FVariant { const TCHAR* Name; bool bAgency; bool bCut; };
    const FVariant Variants[] = {{TEXT("Off"), false, true}, {TEXT("VCut"), true, true}, {TEXT("VNext"), true, false}};
    TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(TEXT("schema"), TEXT("lockdown.agency-probe"));
    Root->SetNumberField(TEXT("schema_version"), 1);
    Root->SetStringField(TEXT("params"), LDProto::Describe([&Base] { FLDProtoSettings S = Base; S.bAgency = true; return S; }()));
    TSharedRef<FJsonObject> Results = MakeShared<FJsonObject>();
    TMap<FString, FResult> All;
    for (const FScenario& Scenario : Scenarios())
    {
        TSharedRef<FJsonObject> PerScenario = MakeShared<FJsonObject>();
        for (const FVariant& Variant : Variants)
        {
            FFixture F;
            if (!F.Init(*this)) { return false; }
            FLDProtoSettings& Proto = FAccess::Proto(*F.Driver);
            Proto = Base;
            Proto.bAgency = Variant.bAgency;
            Proto.Agency.bCut = Variant.bCut;
            const FLDCombatBodyRef Victim = F.AddBody();
            TArray<FLDCombatBodyRef> Refs;
            TArray<FAttacker> Attackers = Scenario.Attackers;
            for (int32 Index = 0; Index < Attackers.Num(); ++Index) { Refs.Add(F.AddBody()); }
            TArray<TMap<FString, int64>> Ready;
            TArray<int64> Busy;
            Ready.SetNum(Attackers.Num());
            Busy.Init(T0, Attackers.Num());
            TArray<FPending> Pending;
            TArray<FSpan> Spans;
            TArray<bool> NoMove;
            int64 LastNoMoveEnd = MIN_int64, LastTrigger = MIN_int64, KnockEnd = MIN_int64;
            FResult R;
            const auto Commit = [&](int32 AttackerIndex, ELDControlKind Kind, int64 DurMs, int64 NowMs)
            {
                FLDBodyCombatState& Body = F.Body(Victim);
                FLDControlApplication App;
                App.Kind = Kind;
                App.EffectId = FGuid::NewGuid();
                App.SourceEntity = App.CreditOwner = Refs[AttackerIndex].Victim.EntityId;
                App.SourceBody = Refs[AttackerIndex];
                App.DurationMs = DurMs;
                const int64 GuardBefore = Body.Agency.GuardUntilMs;
                bool bApplied = false;
                FString CommitError;
                if (!F.Driver->CommitControl(Body, App, NowMs, bApplied, CommitError)) { AddError(CommitError); return; }
                const int64 End = ExpiryOf(Body, App.EffectId);
                if (End > NowMs)
                {
                    Spans.Add({NowMs, End});
                    if (IsNoMove(Kind)) { LastNoMoveEnd = FMath::Max(LastNoMoveEnd, End); }
                }
                else if (Variant.bAgency && !bApplied && NowMs < GuardBefore) { ++R.Guarded; }
                else if (Variant.bAgency && bApplied && Kind == ELDControlKind::Knockback) { ++R.Rolls; }
            };
            for (int64 Now = T0; Now < T0 + HorizonMs; Now += TickMs)
            {
                F.Now(Now);
                if (Variant.bAgency) { FAccess::AdvanceAgency(*F.Driver, Now); }
                FAccess::ExpireStatuses(*F.Driver, Now);
                const FLDBodyCombatState& Body = F.Body(Victim);
                if (Body.Agency.LastTriggerMs != LastTrigger && Body.Agency.LastTriggerMs == Now)
                {
                    LastTrigger = Now;
                    ++R.Triggers;
                    if (R.FirstTriggerS < 0) { R.FirstTriggerS = double(Now - T0) / 1000.; }
                    if (Variant.bCut)
                    {
                        for (FSpan& Span : Spans) { Span.End = FMath::Min(Span.End, Now); }
                        LastNoMoveEnd = FMath::Min(LastNoMoveEnd, Now);
                    }
                }
                for (int32 Index = Pending.Num() - 1; Index >= 0; --Index)
                {
                    if (Pending[Index].LandMs > Now) { continue; }
                    const FPending Land = Pending[Index];
                    Pending.RemoveAt(Index);
                    Commit(Land.Attacker, Land.Skill.Kind, Land.Skill.DurMs, Now);
                    if (Land.Skill.ExtraMs > 0) { Commit(Land.Attacker, Land.Skill.ExtraKind, Land.Skill.ExtraMs, Now); }
                    if (Land.Skill.WallStunMs > 0 && Scenario.bWalls && Land.Skill.Kind == ELDControlKind::Knockback)
                    { Pending.Add({Now + Land.Skill.DurMs, Land.Attacker, FSkill{TEXT("wall"), ELDControlKind::Stun, Land.Skill.WallStunMs, 0, 0}}); }
                }
                // The no-move lock now running (every live root, stun, knockback or taunt ends by its latest expiry).
                int64 LockEnd = Now;
                for (const TArray<FLDCombatRoot>* Rows : {&Body.Roots, &Body.Stuns, &Body.Knockbacks})
                { for (const FLDCombatRoot& Row : *Rows) { if (Row.ExpiresAtMs > Now) { LockEnd = FMath::Max(LockEnd, Row.ExpiresAtMs); } } }
                if (Body.Taunt.IsSet() && Body.Taunt->ExpiresAtMs > Now) { LockEnd = FMath::Max(LockEnd, Body.Taunt->ExpiresAtMs); }
                for (int32 A = 0; A < Attackers.Num(); ++A)
                {
                    if (Now < Busy[A]) { continue; }
                    for (const FSkill& Skill : Attackers[A].Skills)
                    {
                        if (Now < Ready[A].FindOrAdd(Skill.Name, T0)) { continue; }
                        const int64 SeenEnd = LastNoMoveEnd == MIN_int64 ? MIN_int64 : LastNoMoveEnd + Attackers[A].ReactMs;
                        if (Now + Skill.WindupMs < FMath::Max(LockEnd, SeenEnd)) { continue; }
                        Pending.Add({Now + Skill.WindupMs, A, Skill});
                        Ready[A].Add(Skill.Name, Now + FMath::Max<int64>(300, Skill.CdMs * 100 / (100 + Attackers[A].Haste)));
                        Busy[A] = Now + Skill.WindupMs;
                        break;
                    }
                }
                // A taunted body walks only at its taunter (forced), so it cannot escape either: the L2 model's no-move set.
                const FLDBodyCombatState& Sampled = F.Body(Victim);
                NoMove.Add(F.Driver->IsActionBlocked(Sampled, ELDCombatControlAction::Move)
                    || (Sampled.Taunt.IsSet() && Sampled.Taunt->ExpiresAtMs > Now));
            }
            // The L2 measures: no-move total, worst 4 s, longest run, the first 0.35 s window and the first three controls.
            int64 Run = 0, Cur = 0, Longest = 0, Total = 0;
            for (int32 Tick = 0; Tick < NoMove.Num(); ++Tick)
            {
                if (NoMove[Tick])
                {
                    Total += TickMs; Cur += TickMs; Longest = FMath::Max(Longest, Cur);
                    if (Run >= ActionWindowMs) { ++R.Windows; }
                    Run = 0;
                }
                else
                {
                    Cur = 0; Run += TickMs;
                    if (Run >= ActionWindowMs && R.FirstEscapeS < 0) { R.FirstEscapeS = double(Tick * TickMs - ActionWindowMs + TickMs) / 1000.; }
                }
            }
            if (Run >= ActionWindowMs) { ++R.Windows; }
            const int32 Span4 = int32(4000 / TickMs);
            int32 Acc = 0, Worst = 0;
            for (int32 Tick = 0; Tick < NoMove.Num(); ++Tick)
            {
                Acc += NoMove[Tick] ? 1 : 0;
                if (Tick >= Span4) { Acc -= NoMove[Tick - Span4] ? 1 : 0; }
                Worst = FMath::Max(Worst, Acc);
            }
            Spans.Sort([](const FSpan& A, const FSpan& B) { return A.Start != B.Start ? A.Start < B.Start : A.End < B.End; });
            for (int32 Index = 0; Index < FMath::Min(3, Spans.Num()); ++Index) { R.Combo3S += double(Spans[Index].End - Spans[Index].Start) / 1000.; }
            R.NoMoveS = double(Total) / 1000.;
            R.Worst4S = double(Worst * TickMs) / 1000.;
            R.LongestS = double(Longest) / 1000.;
            const double BaseCombo = Variant.bAgency ? All.FindRef(FString(Scenario.Name) + TEXT("/Off")).Combo3S : R.Combo3S;
            All.Add(FString(Scenario.Name) + TEXT("/") + Variant.Name, R);
            TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
            Out->SetNumberField(TEXT("no_move_s"), R.NoMoveS);
            Out->SetNumberField(TEXT("worst_4s_no_move_s"), R.Worst4S);
            Out->SetNumberField(TEXT("longest_no_move_s"), R.LongestS);
            Out->SetNumberField(TEXT("first_escape_s"), R.FirstEscapeS);
            Out->SetNumberField(TEXT("escape_windows"), R.Windows);
            Out->SetNumberField(TEXT("combo3_s"), R.Combo3S);
            Out->SetNumberField(TEXT("combo3_retained"), BaseCombo > 0 ? R.Combo3S / BaseCombo : 0.);
            Out->SetNumberField(TEXT("triggers"), R.Triggers);
            Out->SetNumberField(TEXT("first_trigger_s"), R.FirstTriggerS);
            Out->SetNumberField(TEXT("guarded_hard_controls"), R.Guarded);
            Out->SetNumberField(TEXT("rolled_knockbacks"), R.Rolls);
            PerScenario->SetObjectField(Variant.Name, Out);
            UE_LOG(LogLDCombat, Display, TEXT("LD_PROTO_AGENCY_PROBE scenario=%s variant=%s no_move=%.2f worst4=%.2f longest=%.2f first_escape=%.2f windows=%d combo3=%.2f retained=%.2f triggers=%d first_trigger=%.2f guarded=%d rolls=%d"),
                Scenario.Name, Variant.Name, R.NoMoveS, R.Worst4S, R.LongestS, R.FirstEscapeS, R.Windows, R.Combo3S,
                BaseCombo > 0 ? R.Combo3S / BaseCombo : 0., R.Triggers, R.FirstTriggerS, R.Guarded, R.Rolls);
        }
        Results->SetObjectField(Scenario.Name, PerScenario);
    }
    Root->SetObjectField(TEXT("results"), Results);
    // S3b spec §C1 criteria answerable here (the 7-AI match and the human ones are not): per prototype variant.
    TSharedRef<FJsonObject> Criteria = MakeShared<FJsonObject>();
    for (const TCHAR* Variant : {TEXT("VCut"), TEXT("VNext")})
    {
        const FString V(Variant);
        const int32 SoloTriggers = All.FindRef(TEXT("A_control_solo_L10/") + V).Triggers + All.FindRef(TEXT("B_knockback_open_field/") + V).Triggers;
        const double Off3 = All.FindRef(TEXT("D_gank_3v1/Off")).Combo3S;
        const double Kept = Off3 > 0 ? All.FindRef(TEXT("D_gank_3v1/") + V).Combo3S / Off3 : 0.;
        const double Escape = All.FindRef(TEXT("F_gank_haste100_wall/") + V).FirstEscapeS;
        const auto Verdict = [](bool bPass, bool bFail) { return bPass ? TEXT("pass") : bFail ? TEXT("fail") : TEXT("between"); };
        TSharedRef<FJsonObject> C = MakeShared<FJsonObject>();
        C->SetNumberField(TEXT("solo_combo_triggers"), SoloTriggers);
        C->SetStringField(TEXT("solo_combo"), Verdict(SoloTriggers == 0, SoloTriggers > 0));
        C->SetNumberField(TEXT("gank_first_round_retained"), Kept);
        C->SetStringField(TEXT("gank_first_round"), Verdict(Kept >= .85, Kept < .75));
        C->SetNumberField(TEXT("wall_gank_haste100_first_escape_s"), Escape);
        C->SetStringField(TEXT("wall_gank_haste100_first_escape"), Verdict(Escape >= 0 && Escape <= 1.5, Escape < 0 || Escape > 2.0));
        Criteria->SetObjectField(V, C);
        UE_LOG(LogLDCombat, Display, TEXT("LD_PROTO_AGENCY_CRITERIA variant=%s solo_triggers=%d (%s) gank_retained=%.2f (%s) wall_first_escape=%.2f (%s)"),
            *V, SoloTriggers, Verdict(SoloTriggers == 0, SoloTriggers > 0), Kept, Verdict(Kept >= .85, Kept < .75),
            Escape, Verdict(Escape >= 0 && Escape <= 1.5, Escape < 0 || Escape > 2.0));
    }
    Root->SetObjectField(TEXT("criteria"), Criteria);
    FString Text;
    const auto Writer = TJsonWriterFactory<>::Create(&Text);
    if (!TestTrue(TEXT("Probe report serializes"), FJsonSerializer::Serialize(Root, Writer))) { return false; }
    const FString Path = FPaths::ProjectDir() / TEXT("Artifacts/ProtoAgency") / FString::Printf(TEXT("agency-probe-%s.json"),
        *FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")));
    if (!TestTrue(TEXT("Probe report written: ") + Path, FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)))
    { return false; }
    UE_LOG(LogLDCombat, Display, TEXT("LD_PROTO_AGENCY_PROBE_REPORT %s"), *FPaths::ConvertRelativePathToFull(Path));
    return true;
}

// N6's tape is 70 cm across (spec 500 x 70 cm): a body touches it when the band reaches its collision, never 70 cm to each side.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatCordonWidthTest, "Lockdown.Rules.Combat.Skills.CordonWidth",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatCordonWidthTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    FString Error;
    const FLDCombatBodyRef Warden = F.AddBody(), Near = F.AddBody(), Far = F.AddBody();
    F.Place(Warden, 0, 0);
    F.Place(Near, 360, 200);
    F.Place(Far, 400, -200);
    if (!InstallCards(*this, F, Warden, 6, {})) { return false; }
    FLDCombatActiveTerms Terms;
    FLDCombatHit Payload;
    if (!Released(*this, F, Warden, TEXT("active_cordon_tape"), Terms, Payload)) { return false; }
    FLDCombatAction Action;
    Action.TargetPoint = F.Origin + FVector(300, 0, 0);
    F.Now(1000);
    bool bHandled = false;
    if (!TestTrue(TEXT("The tapped cordon places across the cast: ") + Error,
        FAccess::DeliverTerms(*F.Driver, F.Body(Warden), Terms, Action, Payload, 1000, bHandled, Error) && bHandled
            && FAccess::Cordons(*F.Driver).Num() == 1))
    { return false; }
    TestEqual(TEXT("Half the authored 70 cm on each side of the tape"), FAccess::Cordons(*F.Driver)[0].HalfWidthCm, 35.);
    if (!TestTrue(TEXT("The cordon steps: ") + Error, FAccess::AdvanceCordons(*F.Driver, 1050, Error) && Drain(*this, F))) { return false; }
    TestTrue(TEXT("A body 60 cm from the tape touches it"), !F.Body(Near).Slows.IsEmpty());
    TestTrue(TEXT("A body 100 cm from the tape does not"), F.Body(Far).Slows.IsEmpty() && F.Body(Far).Branch.Vulnerabilities.IsEmpty());
    return true;
}

// Vector cast (LoL-style press, drag, release): the cordon tape and the desk fan take a dragged facing with their ground
// point; every other ground-point skill keeps a plain point. A tap (no facing) keeps the default: the cordon centred on the
// point across the cast, the fan blowing away from the caster.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDVectorCastTest, "Lockdown.Rules.Combat.Skills.VectorCast",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDVectorCastTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDDemoContentDefinitions& Content = F.Catalog->Get();
    for (const FLDDemoAbilityDefinition& Ability : Content.Abilities)
    {
        if (Ability.Target.Mode != ELDDemoTargetMode::GroundPoint) { continue; }
        const bool bExpected = Ability.Id == TEXT("active_cordon_tape") || Ability.Id == TEXT("active_desk_fan");
        TestEqual(FString::Printf(TEXT("%s is vector-aimed"), *Ability.Id), LDCombatSourceRules::VectorAimed(Ability.Values), bExpected);
        for (const FLDDemoAbilityBranch& Branch : Ability.Branches)
        {
            TestEqual(FString::Printf(TEXT("%s branch keeps its vector aim"), *Ability.Id), LDCombatSourceRules::VectorAimed(Branch.Values), bExpected);
        }
    }
    FString Error;
    const FLDCombatBodyRef Warden = F.AddBody();
    F.Place(Warden, 0, 0);
    if (!InstallCards(*this, F, Warden, 6, {})) { return false; }
    FLDCombatActiveTerms CordonTerms;
    FLDCombatHit CordonPayload;
    if (!Released(*this, F, Warden, TEXT("active_cordon_tape"), CordonTerms, CordonPayload)) { return false; }
    const auto Place = [&](const FVector& Facing, int64 NowMs)
    {
        FLDCombatAction Action;
        Action.TargetPoint = F.Origin + FVector(300, 0, 0);
        Action.Direction = Facing;
        bool bHandled = false;
        F.Now(NowMs);
        return FAccess::DeliverTerms(*F.Driver, F.Body(Warden), CordonTerms, Action, CordonPayload, NowMs, bHandled, Error) && bHandled
            && !FAccess::Cordons(*F.Driver).IsEmpty();
    };
    if (!TestTrue(TEXT("A tapped cordon places: ") + Error, Place(FVector::ZeroVector, 1000))) { return false; }
    {
        const auto& Line = FAccess::Cordons(*F.Driver).Last();
        TestTrue(TEXT("A tapped cordon is centred on its point, across the cast"),
            FVector::Dist2D(Line.CentreCm, F.Origin + FVector(300, 0, 0)) < 1. && FMath::Abs(Line.Tangent.X) < .001 && FMath::Abs(Line.Tangent.Y) > .999);
    }
    if (!TestTrue(TEXT("A dragged cordon places: ") + Error, Place(FVector(0, 1, 0), 2000))) { return false; }
    {
        const auto& Line = FAccess::Cordons(*F.Driver).Last();
        TestTrue(TEXT("A dragged cordon starts at its point and runs along the drag"),
            Line.Tangent.Equals(FVector(0, 1, 0), .001) && FVector::Dist2D(Line.CentreCm - Line.Tangent * Line.HalfLengthCm, F.Origin + FVector(300, 0, 0)) < 1.);
    }
    FLDCombatActiveTerms FanTerms;
    FLDCombatHit FanPayload;
    if (!Released(*this, F, Warden, TEXT("active_desk_fan"), FanTerms, FanPayload)) { return false; }
    for (const FVector& Facing : {FVector::ZeroVector, FVector(0, -1, 0)})
    {
        FLDCombatAction Action;
        Action.TargetPoint = F.Origin + FVector(300, 0, 0);
        Action.Direction = Facing;
        bool bHandled = false;
        F.Now(3000);
        if (!TestTrue(TEXT("The fan places: ") + Error,
            FAccess::DeliverTerms(*F.Driver, F.Body(Warden), FanTerms, Action, FanPayload, 3000, bHandled, Error) && bHandled
                && !FAccess::Fans(*F.Driver).IsEmpty())) { return false; }
        const auto& Fan = FAccess::Fans(*F.Driver).Last();
        TestTrue(Facing.IsZero() ? TEXT("A tapped fan blows away from its caster") : TEXT("A dragged fan blows along the drag"),
            Fan.Direction.Equals(Facing.IsZero() ? FVector(1, 0, 0) : Facing, .001)
            && FVector::Dist2D(Fan.OriginCm, F.Origin + FVector(300, 0, 0)) < 1.);
    }
    return true;
}

// The owner view's growth card counts (FLDCombatCardStackView): K16 and Y22 count whole idle seconds of the fight, K17 the
// match's contender hits, K18 other skills inside its window, Y23 whole seconds on the own ground, Y24 the open marks; a
// count of 0 has no row, a dead contender keeps only K17's match hits.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDOwnerCardStacksTest, "Lockdown.Rules.Combat.Cards.OwnerStacks",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDOwnerCardStacksTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody();
    F.Place(Holder, 0, 0);
    const FName Skill(TEXT("active_elbow"));
    if (!InstallCards(*this, F, Holder, 9, {
        {TEXT("card_held_shot"), ELDCardTargetKind::Skill, Skill}, {TEXT("card_practice"), ELDCardTargetKind::Skill, Skill},
        {TEXT("card_combo_chain"), ELDCardTargetKind::Skill, Skill}, {TEXT("card_charge_up"), ELDCardTargetKind::Body},
        {TEXT("card_turf_growth"), ELDCardTargetKind::Body}, {TEXT("card_tally"), ELDCardTargetKind::Body}}))
    { return false; }
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    FLDCombatTrack& Track = Record.Tracks.AddDefaulted_GetRef();
    Track.Kind = ELDCombatSourceKind::Learned;
    Track.DefinitionId = Skill;
    Track.ReadyAtMs = 1000;
    Record.CardGrowth.SkillHits.Add(2, 4);
    FLDBodyCombatState& Body = F.Body(Holder);
    // In a fight since 2 s (engaged 0.5 s ago): the idle counts start at their own instants.
    Body.FightStartedAtMs = 2000;
    Body.MomentumEngagedAtMs = 9500;
    Body.IdleSinceMs = 4000;
    Body.TurfSinceMs = 7000;
    Body.TallyMarks = 3;
    Body.TallyAtMs = 9000;
    Body.RecentCasts = {{FName(TEXT("active_seethe")), 8000}, {FName(TEXT("active_not_mad")), 5000}, {Skill, 9000}};
    TArray<FLDCombatCardStackView> Stacks;
    if (!TestTrue(TEXT("The owner card stacks build"),
        FAccess::OwnerCardStacks(*F.Driver, Record, &Body, Body.AttributeProjection, 10000, Stacks))) { return false; }
    const auto Count = [&Stacks](const TCHAR* Card)
    {
        const FLDCombatCardStackView* Row = Stacks.FindByPredicate([Card](const FLDCombatCardStackView& R) { return R.CardId == FName(Card); });
        return Row ? Row->Count : 0;
    };
    TestEqual(TEXT("K16: 9 whole seconds ready and idle"), Count(TEXT("card_held_shot")), 9);
    TestEqual(TEXT("K17: 4 contender hits this match"), Count(TEXT("card_practice")), 4);
    TestEqual(TEXT("K18: 1 other skill inside 4 s"), Count(TEXT("card_combo_chain")), 1);
    TestEqual(TEXT("Y22: 6 whole seconds without damage"), Count(TEXT("card_charge_up")), 6);
    TestEqual(TEXT("Y23: 3 whole seconds on the own ground"), Count(TEXT("card_turf_growth")), 3);
    TestEqual(TEXT("Y24: 3 open marks"), Count(TEXT("card_tally")), 3);
    const FLDCombatCardStackView* Practice = Stacks.FindByPredicate([](const FLDCombatCardStackView& R) { return R.CardId == FName(TEXT("card_practice")); });
    TestTrue(TEXT("A row names its installed copy"), Practice && Practice->Serial == 2);
    if (!TestTrue(TEXT("The stacks build after the tally window"),
        FAccess::OwnerCardStacks(*F.Driver, Record, &Body, Body.AttributeProjection, 15001, Stacks))) { return false; }
    TestEqual(TEXT("Y24: a pause past 6 s leaves no open mark"), Count(TEXT("card_tally")), 0);
    TestEqual(TEXT("K18: the window has passed"), Count(TEXT("card_combo_chain")), 0);
    if (!TestTrue(TEXT("The stacks build for a dead contender"),
        FAccess::OwnerCardStacks(*F.Driver, Record, nullptr, Body.AttributeProjection, 10000, Stacks))) { return false; }
    TestTrue(TEXT("Dead: only the match's skill hits remain"), Stacks.Num() == 1 && Count(TEXT("card_practice")) == 4);
    return true;
}

// ---- The auto-empower experiment (EMPOWER.*, docs/systems/COMBAT_AND_GROWTH.md "自动强化实验") ----

namespace LDBuildPrimitivesTests
{
// One real ReleaseAbility of Active on Q admitted as an empowered action of Processor from a bar of StartMomentumP2; the bar
// is AtReleaseP2 when the release comes (a steal during the windup), unchanged when negative.
bool ReleaseEmpoweredOnQ(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Ref, const TCHAR* Active,
    ELDEmpowerProcessor Processor, int64 StartMomentumP2, int64 AtReleaseP2 = -1, bool bAutoRecast = false)
{
    FLDBodyCombatState& Body = F.Body(Ref);
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Ref.Victim.EntityId);
    Record.Projection = Body.AttributeProjection;
    Record.Build.Actives.Reset();
    Record.Build.Actives.Add({FName(Active), ELDCombatEntry::Q});
    TrackOf(F, Ref, Active, 0);
    Body.Resources.MomentumP2 = AtReleaseP2 >= 0 ? AtReleaseP2 : StartMomentumP2;
    FLDCombatAction Action;
    Action.Kind = ELDCombatActionKind::Ability;
    Action.Entry = ELDCombatEntry::Q;
    Action.Source = SourceOf(ELDCombatSourceKind::Learned, Active);
    Action.Direction = FVector(1, 0, 0);
    Action.bEmpowered = Processor != ELDEmpowerProcessor::None;
    Action.EmpowerProcessor = Processor;
    Action.bAutoRecast = bAutoRecast;
    ELDCombatReject Reject = ELDCombatReject::None;
    FString Error;
    if (!FAccess::ReleaseAbility(*F.Driver, F.Actor(Ref), Body, Action, Reject, Error) || Reject != ELDCombatReject::None)
    {
        Test.AddError(FString::Printf(TEXT("Release of %s: reject %d: %s"), Active, int32(Reject), *Error));
        return false;
    }
    return true;
}

// The level-1 release terms of Active with Apply's empowered changes.
bool EmpoweredTerms(FAutomationTestBase& Test, FFixture& F, const TCHAR* Active, FLDCombatActiveTerms& Plain, FLDCombatActiveTerms& Empowered,
    TFunctionRef<void(const FLDDemoEmpowerParameters&, FLDCombatActiveTerms&)> Apply)
{
    if (!ActiveTerms(Test, F, Active, Plain)) { return false; }
    Empowered = Plain;
    Apply(F.Catalog->Get().Parameters.Empower, Empowered);
    return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerProcessorsTest, "Lockdown.Rules.Combat.Empower.Processors",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerProcessorsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    // The five processors follow what each active does (the build-integration study's table).
    const TPair<const TCHAR*, ELDEmpowerProcessor> Expected[] = {
        {TEXT("active_elbow"), ELDEmpowerProcessor::Strike}, {TEXT("active_pants_down"), ELDEmpowerProcessor::Strike},
        {TEXT("active_crotch_grab"), ELDEmpowerProcessor::Move}, {TEXT("active_unplug"), ELDEmpowerProcessor::Guard},
        {TEXT("active_snark_bolt"), ELDEmpowerProcessor::Strike}, {TEXT("active_seethe"), ELDEmpowerProcessor::Strike},
        {TEXT("active_quick_meeting"), ELDEmpowerProcessor::Ward}, {TEXT("active_bail_out"), ELDEmpowerProcessor::Fist},
        {TEXT("active_not_mad"), ELDEmpowerProcessor::Guard}, {TEXT("active_stare_down"), ELDEmpowerProcessor::Guard},
        {TEXT("active_triple_combo"), ELDEmpowerProcessor::Fist}, {TEXT("active_calculus_drop"), ELDEmpowerProcessor::Strike},
        {TEXT("active_flyer_trap"), ELDEmpowerProcessor::Ward}, {TEXT("active_open_mic"), ELDEmpowerProcessor::Guard},
        {TEXT("active_hose_down"), ELDEmpowerProcessor::Strike}, {TEXT("active_zap"), ELDEmpowerProcessor::Strike},
        {TEXT("active_charged_ram"), ELDEmpowerProcessor::Move}, {TEXT("active_brace"), ELDEmpowerProcessor::Guard},
        {TEXT("active_cola_shake"), ELDEmpowerProcessor::Strike}, {TEXT("active_desk_fan"), ELDEmpowerProcessor::Ward},
        {TEXT("active_stale_takeout"), ELDEmpowerProcessor::Strike}, {TEXT("active_school_bag"), ELDEmpowerProcessor::Ward},
        {TEXT("active_flurry_rush"), ELDEmpowerProcessor::Fist}, {TEXT("active_cordon_tape"), ELDEmpowerProcessor::Ward}};
    for (const auto& Row : Expected)
    {
        FLDCombatActiveTerms Terms;
        if (!ActiveTerms(*this, F, Row.Key, Terms)) { return false; }
        TestEqual(FString::Printf(TEXT("%s's processor"), Row.Key),
            int32(LDAutoEmpower::ProcessorOf(ELDCombatEntry::Q, &Terms.Target, &Terms.Values)), int32(Row.Value));
    }
    TestTrue(TEXT("The basic is a fist and D a move"),
        LDAutoEmpower::ProcessorOf(ELDCombatEntry::Basic, nullptr, nullptr) == ELDEmpowerProcessor::Fist
        && LDAutoEmpower::ProcessorOf(ELDCombatEntry::Dash, nullptr, nullptr) == ELDEmpowerProcessor::Move);
    // An AI's automatic host: its best-invested entry, ties to Q, W, E, the basic, D; the basic without any skill.
    using FRow = LDAutoEmpower::FHostCandidate;
    TestEqual(TEXT("The best-invested held entry hosts"), int32(LDAutoEmpower::AutoHost({FRow{ELDCombatEntry::Q, true, 1},
        FRow{ELDCombatEntry::W, true, 3}, FRow{ELDCombatEntry::Basic, true, 2}, FRow{ELDCombatEntry::Dash, true, 3}})), int32(ELDCombatEntry::W));
    TestEqual(TEXT("A tie goes to the earlier entry"), int32(LDAutoEmpower::AutoHost({FRow{ELDCombatEntry::E, true, 2},
        FRow{ELDCombatEntry::Basic, true, 2}, FRow{ELDCombatEntry::Dash, true, 2}})), int32(ELDCombatEntry::E));
    TestEqual(TEXT("An empty slot never hosts"), int32(LDAutoEmpower::AutoHost({FRow{ELDCombatEntry::Q, false, 9},
        FRow{ELDCombatEntry::Basic, true, 0}, FRow{ELDCombatEntry::Dash, true, 0}})), int32(ELDCombatEntry::Basic));
    // B01 M-12: investment decides; a tie goes to a learned active, then to the medal tiers: a bare rank-1 Q outscores a basic
    // carrying a tier-3 medal, two cards in the basic's family outscore it, and between equal skills the medal decides.
    TestEqual(TEXT("A learned Q outweighs a medal on the basic"), int32(LDAutoEmpower::AutoHost({
        FRow{ELDCombatEntry::Q, true, LDAutoEmpower::HostScore(0, true, 0)}, FRow{ELDCombatEntry::Basic, true, LDAutoEmpower::HostScore(0, false, 3)}})),
        int32(ELDCombatEntry::Q));
    TestEqual(TEXT("Two cards for the basic outweigh a bare Q"), int32(LDAutoEmpower::AutoHost({
        FRow{ELDCombatEntry::Q, true, LDAutoEmpower::HostScore(0, true, 0)}, FRow{ELDCombatEntry::Basic, true, LDAutoEmpower::HostScore(2, false, 0)}})),
        int32(ELDCombatEntry::Basic));
    TestEqual(TEXT("A medal breaks a tie of investment"), int32(LDAutoEmpower::AutoHost({
        FRow{ELDCombatEntry::Q, true, LDAutoEmpower::HostScore(2, true, 0)}, FRow{ELDCombatEntry::W, true, LDAutoEmpower::HostScore(2, true, 1)}})),
        int32(ELDCombatEntry::W));
    // The approved terms keep the experiment off and its price under its threshold.
    const FLDDemoEmpowerParameters& P = F.Catalog->Get().Parameters.Empower;
    TestTrue(TEXT("The approved content leaves the experiment off"), !P.bEnabled && P.CostP2 > 0 && P.CostP2 <= P.ThresholdP2);
    TestTrue(TEXT("A switched-off experiment empowers nothing"), F.Driver->EmpowerTerms() == nullptr || LDAutoEmpower::Enabled(P));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerThresholdAndCostTest, "Lockdown.Rules.Combat.Empower.ThresholdAndCost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerThresholdAndCostTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody();
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    const FLDDemoEmpowerParameters& P = F.Catalog->Get().Parameters.Empower;
    // Off: S06 costs its momentum as before.
    if (!ReleaseOnQ(*this, F, Holder, TEXT("active_snark_bolt"), 10000)) { return false; }
    TestEqual(TEXT("Off, a Q release pays its momentum cost"), F.Body(Holder).Resources.MomentumP2, int64(7500));
    F.Driver->bEmpowerTestOverride = true;
    Record.EmpowerHost = ELDCombatEntry::Q;
    Record.Build.Actives.Reset();
    Record.Build.Actives.Add({FName(TEXT("active_snark_bolt")), ELDCombatEntry::Q});
    FLDBodyCombatState& Body = F.Body(Holder);
    Body.Resources.MomentumP2 = P.ThresholdP2 - 1;
    TestEqual(TEXT("Below the threshold the host's action is ordinary"),
        int32(FAccess::AdmitEmpower(*F.Driver, Body, ELDCombatEntry::Q, nullptr, 1000)), int32(ELDEmpowerProcessor::None));
    Body.Resources.MomentumP2 = P.ThresholdP2;
    TestEqual(TEXT("At the threshold the host's action is empowered by its processor"),
        int32(FAccess::AdmitEmpower(*F.Driver, Body, ELDCombatEntry::Q, nullptr, 1000)), int32(ELDEmpowerProcessor::Strike));
    TestEqual(TEXT("A non-host action is never empowered"),
        int32(FAccess::AdmitEmpower(*F.Driver, Body, ELDCombatEntry::W, nullptr, 1000)), int32(ELDEmpowerProcessor::None));
    // On: an ordinary Q costs nothing; an empowered one pays the cost once and keeps the rest of the bar.
    if (!ReleaseEmpoweredOnQ(*this, F, Holder, TEXT("active_snark_bolt"), ELDEmpowerProcessor::None, 3000)) { return false; }
    TestEqual(TEXT("On, a Q release costs no momentum"), F.Body(Holder).Resources.MomentumP2, int64(3000));
    if (!ReleaseEmpoweredOnQ(*this, F, Holder, TEXT("active_snark_bolt"), ELDEmpowerProcessor::Strike, P.ThresholdP2)) { return false; }
    TestTrue(TEXT("The empowered release pays EMPOWER.Cost and is counted"),
        F.Body(Holder).Resources.MomentumP2 == P.ThresholdP2 - P.CostP2 && F.Body(Holder).Empowerments == 1
        && F.Body(Holder).EmpowerSpentP2 == P.CostP2);
    // A bar that fell below the cost during the windup releases normally and pays nothing.
    if (!ReleaseEmpoweredOnQ(*this, F, Holder, TEXT("active_snark_bolt"), ELDEmpowerProcessor::Strike, P.ThresholdP2, P.CostP2 - 1)) { return false; }
    TestTrue(TEXT("Short at the release: an ordinary release, nothing paid"),
        F.Body(Holder).Resources.MomentumP2 == P.CostP2 - 1 && F.Body(Holder).Empowerments == 1);
    // A free repeat is derived: never empowered, never paying.
    if (!ReleaseEmpoweredOnQ(*this, F, Holder, TEXT("active_snark_bolt"), ELDEmpowerProcessor::Strike, 10000, -1, true)) { return false; }
    TestTrue(TEXT("A repeat neither empowers nor pays"), F.Body(Holder).Resources.MomentumP2 == 10000 && F.Body(Holder).Empowerments == 1);
    return true;
}

// M-13 prototype (-LDEmpowerSkillsPay, -LDEmpowerThreshold/Cost, -LDEmpowerSkillHostCost): skills keep their cost and an
// empowered host pays its price on top (E: 0 for a skill host; D: a surcharge, short when the bar cannot hold both).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerSkillsPayTest, "Lockdown.Rules.Combat.Empower.SkillsPay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerSkillsPayTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FLDEmpowerProtoSettings Parsed;
    FString Error;
    TestTrue(TEXT("The switches parse"), LDAutoEmpower::ParseProto(
        TEXT("-LDEmpower -LDEmpowerSkillsPay -LDEmpowerThreshold=70 -LDEmpowerCost=15 -LDEmpowerSkillHostCost=0 -LDEmpowerBlockToPrice"), Parsed, Error)
        && Parsed.bSkillsPay && Parsed.ThresholdP2 == 7000 && Parsed.CostP2 == 1500 && Parsed.SkillHostCostP2 == 0 && Parsed.bBlockToPrice);
    TestFalse(TEXT("A threshold without a cost is refused"), LDAutoEmpower::ParseProto(TEXT("-LDEmpowerThreshold=70"), Parsed, Error));
    TestFalse(TEXT("A cost above the threshold is refused"),
        LDAutoEmpower::ParseProto(TEXT("-LDEmpowerThreshold=40 -LDEmpowerCost=50"), Parsed, Error));
    TestFalse(TEXT("An amount out of range is refused"), LDAutoEmpower::ParseProto(TEXT("-LDEmpowerSkillHostCost=150"), Parsed, Error));
    TestFalse(TEXT("A malformed amount is refused"), LDAutoEmpower::ParseProto(TEXT("-LDEmpowerSkillHostCost=abc"), Parsed, Error));

    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody();
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    F.Driver->bEmpowerTestOverride = true;
    FLDEmpowerProtoSettings& Proto = FAccess::EmpowerProto(*F.Driver);
    Proto.bSkillsPay = true;
    Proto.ThresholdP2 = 7000;
    Proto.CostP2 = 1500;
    Proto.SkillHostCostP2 = 0;
    Record.EmpowerHost = ELDCombatEntry::Q;
    const FLDDemoEmpowerParameters* Terms = F.Driver->EmpowerTerms();
    TestTrue(TEXT("The switches replace the threshold and cost"), Terms && Terms->ThresholdP2 == 7000 && Terms->CostP2 == 1500);
    TestTrue(TEXT("Under SkillsPay the experiment's own economy is off"), F.Driver->EmpowerEconomy() == nullptr);
    FLDBodyCombatState& Body = F.Body(Holder);
    Body.Resources.MomentumP2 = 6999;
    TestEqual(TEXT("Below the switched threshold the host's action is ordinary"),
        int32(FAccess::AdmitEmpower(*F.Driver, Body, ELDCombatEntry::Q, nullptr, 1000)), int32(ELDEmpowerProcessor::None));
    // An ordinary Q pays its own cost again.
    if (!ReleaseEmpoweredOnQ(*this, F, Holder, TEXT("active_snark_bolt"), ELDEmpowerProcessor::None, 3000)) { return false; }
    TestEqual(TEXT("A Q release pays its momentum cost"), F.Body(Holder).Resources.MomentumP2, int64(500));
    // E: the empowered skill host pays only its own cost.
    if (!ReleaseEmpoweredOnQ(*this, F, Holder, TEXT("active_snark_bolt"), ELDEmpowerProcessor::Strike, 7000)) { return false; }
    TestTrue(TEXT("E: an empowered skill host pays its own cost and no price"),
        F.Body(Holder).Resources.MomentumP2 == 4500 && F.Body(Holder).Empowerments == 1 && F.Body(Holder).EmpowerSpentP2 == 0);
    // D: a surcharge on top; a bar holding the cost but not both releases normally.
    Proto.SkillHostCostP2 = 2000;
    if (!ReleaseEmpoweredOnQ(*this, F, Holder, TEXT("active_snark_bolt"), ELDEmpowerProcessor::Strike, 7000, 4499)) { return false; }
    TestTrue(TEXT("D: short of cost plus surcharge, an ordinary release paying its cost"),
        F.Body(Holder).Resources.MomentumP2 == 1999 && F.Body(Holder).Empowerments == 1);
    if (!ReleaseEmpoweredOnQ(*this, F, Holder, TEXT("active_snark_bolt"), ELDEmpowerProcessor::Strike, 8000)) { return false; }
    TestTrue(TEXT("D: an empowered skill host pays its cost and the surcharge"),
        F.Body(Holder).Resources.MomentumP2 == 3500 && F.Body(Holder).Empowerments == 2 && F.Body(Holder).EmpowerSpentP2 == 2000);
    return true;
}

// B01 M-12: an AI's automatic host follows its build's identity. Every P2/P4 sample's skills and cards on a record: the dash
// ghost (three cards on D) hosts on D, the hedgehog (defensive body cards) on a guard skill; a lone learned Q outweighs a
// medal on the basic. Each sample's pick is reported.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerAutoHostTest, "Lockdown.Rules.Combat.Empower.AutoHost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerAutoHostTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody();
    F.Driver->bEmpowerTestOverride = true;
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    static const ELDCombatEntry Slots[] = {ELDCombatEntry::Q, ELDCombatEntry::W, ELDCombatEntry::E};
    TMap<FString, TPair<ELDCombatEntry, ELDEmpowerProcessor>> Picks;
    for (const FLDBreakoutPreset& Preset : LDBreakoutPresets::All())
    {
        Record.Build.Actives.Reset();
        Record.Build.Cards.Reset();
        for (int32 Index = 0; Index < Preset.Skills.Num() && Index < 3; ++Index)
        {
            Record.Build.Actives.Add({FName(Preset.Skills[Index].Ability), Slots[Index], Preset.Skills[Index].Branch});
        }
        uint16 Serial = 0;
        for (const FLDBreakoutCard& Card : Preset.Cards)
        {
            FLDInstalledCardValue& Row = Record.Build.Cards.AddDefaulted_GetRef();
            Row.CardId = FName(Card.Card);
            Row.Serial = ++Serial;
            Row.TargetKind = Card.Target;
            if (Card.Target == ELDCardTargetKind::Skill && Preset.Skills.IsValidIndex(Card.Skill)) { Row.Active = FName(Preset.Skills[Card.Skill].Ability); }
        }
        const ELDCombatEntry Host = FAccess::AutoHostOf(*F.Driver, Record);
        const ELDEmpowerProcessor Processor = FAccess::EmpowerProcessorOf(*F.Driver, Record, Host);
        Picks.Add(Preset.Id, {Host, Processor});
        AddInfo(FString::Printf(TEXT("%s hosts on %s (%s)"), Preset.Id, LDAutoEmpower::EntryName(Host), LDAutoEmpower::ProcessorName(Processor)));
    }
    const auto* Dash = Picks.Find(TEXT("breakout_dash_ghost"));
    const auto* Hedgehog = Picks.Find(TEXT("breakout_hedgehog"));
    TestTrue(TEXT("The dash ghost hosts on D"), Dash && Dash->Key == ELDCombatEntry::Dash);
    TestTrue(TEXT("The hedgehog hosts on a guard skill"), Hedgehog && Hedgehog->Value == ELDEmpowerProcessor::Guard
        && Hedgehog->Key != ELDCombatEntry::Basic);
    // A level-1 elbow with a fire medal on the body: the learned Q, not the medal, decides.
    Record.Build.Actives.Reset();
    Record.Build.Cards.Reset();
    Record.Build.Actives.Add({FName(TEXT("active_elbow")), ELDCombatEntry::Q});
    FLDInstalledCardValue& Medal = Record.Build.Cards.AddDefaulted_GetRef();
    Medal.CardId = FName(TEXT("medal_fire"));
    Medal.Serial = 1;
    Medal.TargetKind = ELDCardTargetKind::Body;
    TestEqual(TEXT("A learned Q outweighs a medal on the basic"), int32(FAccess::AutoHostOf(*F.Driver, Record)), int32(ELDCombatEntry::Q));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerHostCommandTest, "Lockdown.Rules.Combat.Empower.HostCommand",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerHostCommandTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDCombatBodyRef Holder = F.AddBody();
    FAccess::SetMatch(*F.Mode);
    FLDCombatCaller Caller;
    Caller.Match = F.Mode->GetMatchContext();
    Caller.EntityId = Holder.Victim.EntityId;
    FString Reason;
    TestFalse(TEXT("Off, a host request is refused with its reason"), F.Driver->SubmitEmpowerHost(Caller, 1, ELDCombatEntry::Q, Reason) || Reason.IsEmpty());
    F.Driver->bEmpowerTestOverride = true;
    FLDCombatEntityRecord& Record = FAccess::Records(*F.Driver).FindChecked(Holder.Victim.EntityId);
    TestTrue(TEXT("A request chooses the host"), F.Driver->SubmitEmpowerHost(Caller, 1, ELDCombatEntry::W, Reason) && Record.EmpowerHost == ELDCombatEntry::W);
    TestTrue(TEXT("A repeated or older sequence changes nothing"), F.Driver->SubmitEmpowerHost(Caller, 1, ELDCombatEntry::E, Reason)
        && F.Driver->SubmitEmpowerHost(Caller, 0, ELDCombatEntry::E, Reason) && Record.EmpowerHost == ELDCombatEntry::W);
    TestFalse(TEXT("Only the basic, Q, W, E and D can host"), F.Driver->SubmitEmpowerHost(Caller, 2, ELDCombatEntry::None, Reason));
    TestTrue(TEXT("A newer request moves it"), F.Driver->SubmitEmpowerHost(Caller, 3, ELDCombatEntry::Dash, Reason) && Record.EmpowerHost == ELDCombatEntry::Dash);
    FLDCombatCaller Stale = Caller;
    Stale.Match.Generation = 9;
    TestFalse(TEXT("A stale match is refused"), F.Driver->SubmitEmpowerHost(Stale, 4, ELDCombatEntry::Q, Reason));
    FLDCombatOwnerView View;
    TestTrue(TEXT("The owner view names the host, its kind, its bar and price"), F.Driver->BuildOwnerView(Caller, View)
        && View.bEmpowerEnabled && View.EmpowerHost == ELDCombatEntry::Dash && View.bEmpowerHostChosen
        && View.EmpowerProcessor == uint8(ELDEmpowerProcessor::Move) && View.EmpowerHostSequence == 3
        && View.EmpowerThresholdP2 == F.Catalog->Get().Parameters.Empower.ThresholdP2);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerChainNoMomentumTest, "Lockdown.Rules.Combat.Empower.ChainNoMomentum",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerChainNoMomentumTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    F.Driver->bEmpowerTestOverride = true;
    const FLDCombatBodyRef Caster = F.AddBody(), Victim = F.AddBody();
    FString Error;
    // E1: a primary basic of an empowered punch gains its caster nothing; an ordinary one gains its interval's share.
    FLDCombatHit Punch = FFixture::Hit(Caster, Victim, 100);
    Punch.HitClass = ELDCombatHitClass::BasicPrimary;
    Punch.DamageType = ELDDemoDamageType::Physical;
    Punch.BasicIntervalMs = 1334;
    Punch.EmpowerSerial = 1;
    F.Body(Caster).Resources.MomentumP2 = 1000;
    if (!F.Apply(Punch, Error)) { AddError(Error); return false; }
    TestTrue(TEXT("An empowered hit gives its caster no momentum"), F.Body(Caster).Resources.MomentumP2 == 1000 && F.Body(Caster).EmpowerBlockedP2 > 0);
    Punch.EmpowerSerial = 0;
    if (!F.Apply(Punch, Error)) { AddError(Error); return false; }
    TestTrue(TEXT("An ordinary hit still does"), F.Body(Caster).Resources.MomentumP2 > 1000);
    // Inside an empowered chain the caster gains nothing; another body's change is untouched; a spend still pays.
    FAccess::OpenEmpoweredChain(*F.Driver, F.Body(Caster), 1000);
    const int64 Before = F.Body(Caster).Resources.MomentumP2;
    TestEqual(TEXT("The chain's owner gains nothing"), FAccess::GrantMomentum(*F.Driver, F.Body(Caster), 2000), int64(0));
    TestEqual(TEXT("Another body still gains"), FAccess::GrantMomentum(*F.Driver, F.Body(Victim), 2000), int64(2000));
    TestEqual(TEXT("A spend still applies"), FAccess::GrantMomentum(*F.Driver, F.Body(Caster), -500), int64(-500));
    TestEqual(TEXT("The bar only lost the spend"), F.Body(Caster).Resources.MomentumP2, Before - 500);
    FAccess::SetChain(*F.Driver, FGuid());
    TestEqual(TEXT("Outside the chain it gains again"), FAccess::GrantMomentum(*F.Driver, F.Body(Caster), 100), int64(100));
    // M-13 prototype -LDEmpowerBlockToPrice: the chain keeps only as much as the price paid, the rest reaches the caster.
    FAccess::EmpowerProto(*F.Driver).bBlockToPrice = true;
    F.Body(Caster).EmpowerBlockLeftP2 = 1500;
    FAccess::OpenEmpoweredChain(*F.Driver, F.Body(Caster), 1000);
    TestEqual(TEXT("Block to price: the first gain is kept up to the price"), FAccess::GrantMomentum(*F.Driver, F.Body(Caster), 1000), int64(0));
    TestEqual(TEXT("Block to price: past the price the rest arrives"), FAccess::GrantMomentum(*F.Driver, F.Body(Caster), 1000), int64(500));
    TestEqual(TEXT("Block to price: after the price everything arrives"), FAccess::GrantMomentum(*F.Driver, F.Body(Caster), 300), int64(300));
    FAccess::SetChain(*F.Driver, FGuid());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerShapesTest, "Lockdown.Rules.Combat.Empower.Shapes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerShapesTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoEmpowerParameters& P = F.Catalog->Get().Parameters.Empower;
    const auto Grown = [&P](const FLDDemoRational& Plain, const FLDDemoRational& Empowered)
    { return FMath::IsNearlyEqual(CmOf(Empowered), CmOf(Plain) * double(P.ShapeScaleBp) / 10000., 0.01); };
    FLDCombatActiveTerms Plain, Empowered;
    const auto Strike = [](const FLDDemoEmpowerParameters& E, FLDCombatActiveTerms& T) { LDAutoEmpower::ApplyStrike(E, T.Target, T.Values); };
    const auto Ward = [](const FLDDemoEmpowerParameters& E, FLDCombatActiveTerms& T) { LDAutoEmpower::ApplyWard(E, T.Values); };
    const auto Guard = [](const FLDDemoEmpowerParameters& E, FLDCombatActiveTerms& T) { LDAutoEmpower::ApplyGuard(E, T.Values); };
    const auto Fist = [](const FLDDemoEmpowerParameters& E, FLDCombatActiveTerms& T) { LDAutoEmpower::ApplyFistSkill(E, T.Values); };
    if (!EmpoweredTerms(*this, F, TEXT("active_seethe"), Plain, Empowered, Strike)) { return false; }
    TestTrue(TEXT("S07's area reaches further"), Grown(FindEffect(Plain.Values, ELDDemoEffectOp::SelfArea)->RadiusCm,
        FindEffect(Empowered.Values, ELDDemoEffectOp::SelfArea)->RadiusCm));
    if (!EmpoweredTerms(*this, F, TEXT("active_hose_down"), Plain, Empowered, Strike)) { return false; }
    TestTrue(TEXT("S09's line is longer and wider"), Grown(Plain.Target.RangeCm, Empowered.Target.RangeCm)
        && Grown(Plain.Target.LineHalfWidthCm, Empowered.Target.LineHalfWidthCm));
    if (!EmpoweredTerms(*this, F, TEXT("active_zap"), Plain, Empowered, Strike)) { return false; }
    TestEqual(TEXT("S10 bounces more"), FindEffect(Empowered.Values, ELDDemoEffectOp::ChainBounce)->Count,
        FindEffect(Plain.Values, ELDDemoEffectOp::ChainBounce)->Count + P.ExtraCount);
    if (!EmpoweredTerms(*this, F, TEXT("active_elbow"), Plain, Empowered, Strike)) { return false; }
    TestTrue(TEXT("S01 pushes further; its damage is not multiplied"), Grown(FindEffect(Plain.Values, ELDDemoEffectOp::Knockback)->DistanceCm,
        FindEffect(Empowered.Values, ELDDemoEffectOp::Knockback)->DistanceCm)
        && FindEffect(Empowered.Values, ELDDemoEffectOp::Damage)->BaseP2 == FindEffect(Plain.Values, ELDDemoEffectOp::Damage)->BaseP2);
    if (!EmpoweredTerms(*this, F, TEXT("active_quick_meeting"), Plain, Empowered, Ward)) { return false; }
    const FLDDemoEffectDefinition* Zone = FindEffect(Empowered.Values, ELDDemoEffectOp::Zone);
    TestTrue(TEXT("S08's zone lasts longer with more pulses, still spanning its life, and a wider radius"), Zone
        && Zone->DurationMs >= LDAutoEmpower::Share(FindEffect(Plain.Values, ELDDemoEffectOp::Zone)->DurationMs, P.ShapeScaleBp)
        && Zone->DurationMs == int64(Zone->Count) * Zone->IntervalMs
        && Zone->Count > FindEffect(Plain.Values, ELDDemoEffectOp::Zone)->Count
        && Grown(FindEffect(Plain.Values, ELDDemoEffectOp::Zone)->RadiusCm, Zone->RadiusCm));
    if (!EmpoweredTerms(*this, F, TEXT("active_flyer_trap"), Plain, Empowered, Ward)) { return false; }
    TestEqual(TEXT("S19's fuse is short"), FindEffect(Empowered.Values, ELDDemoEffectOp::ContactTrap)->DelayMs,
        FMath::Min(FindEffect(Plain.Values, ELDDemoEffectOp::ContactTrap)->DelayMs, P.WardFuseMs));
    if (!EmpoweredTerms(*this, F, TEXT("active_school_bag"), Plain, Empowered, Ward)) { return false; }
    TestTrue(TEXT("N4's bag lives longer and blows wider"), FindEffect(Empowered.Values, ELDDemoEffectOp::Bag)->BaseP2
        == LDAutoEmpower::Share(FindEffect(Plain.Values, ELDDemoEffectOp::Bag)->BaseP2, P.ShapeScaleBp)
        && Grown(FindEffect(Plain.Values, ELDDemoEffectOp::Bag)->RadiusCm, FindEffect(Empowered.Values, ELDDemoEffectOp::Bag)->RadiusCm));
    if (!EmpoweredTerms(*this, F, TEXT("active_unplug"), Plain, Empowered, Guard)) { return false; }
    TestEqual(TEXT("S05's parry window is longer"), FindEffect(Empowered.Values, ELDDemoEffectOp::ParryStance)->DurationMs,
        LDAutoEmpower::Share(FindEffect(Plain.Values, ELDDemoEffectOp::ParryStance)->DurationMs, P.ShapeScaleBp));
    if (!EmpoweredTerms(*this, F, TEXT("active_stare_down"), Plain, Empowered, Guard)) { return false; }
    TestTrue(TEXT("S15's taunt reaches further but holds no longer"), Grown(FindEffect(Plain.Values, ELDDemoEffectOp::Taunt)->RadiusCm,
        FindEffect(Empowered.Values, ELDDemoEffectOp::Taunt)->RadiusCm)
        && FindEffect(Empowered.Values, ELDDemoEffectOp::Taunt)->DurationMs == FindEffect(Plain.Values, ELDDemoEffectOp::Taunt)->DurationMs);
    if (!EmpoweredTerms(*this, F, TEXT("active_triple_combo"), Plain, Empowered, Fist)) { return false; }
    TestEqual(TEXT("S17 gains charges"), FindEffect(Empowered.Values, ELDDemoEffectOp::EmpowerBasic)->Count,
        FindEffect(Plain.Values, ELDDemoEffectOp::EmpowerBasic)->Count + P.ExtraCount);
    // The element layer: water slows, chill roots, rot lasts longer, fire adds layers to a zone's pulses.
    FLDCombatActiveTerms Water;
    if (!ActiveTerms(*this, F, TEXT("active_hose_down"), Water)) { return false; }
    LDAutoEmpower::ApplyElement(P, ELDDemoSkillElement::Water, true, 0, F.Catalog->Get().Parameters.Elements.RotMs, Water.Values);
    const FLDDemoEffectDefinition* Slow = FindEffect(Water.Values, ELDDemoEffectOp::Slow);
    TestTrue(TEXT("Water slows by EMPOWER.ElementWaterSlow"), Slow && Slow->RatioBp == P.WaterSlowBp && Slow->DurationMs == P.WaterSlowMs);
    FLDCombatActiveTerms Chill;
    if (!ActiveTerms(*this, F, TEXT("active_cola_shake"), Chill)) { return false; }
    LDAutoEmpower::ApplyElement(P, ELDDemoSkillElement::Chill, true, 0, F.Catalog->Get().Parameters.Elements.RotMs, Chill.Values);
    TestTrue(TEXT("Chill roots"), FindEffect(Chill.Values, ELDDemoEffectOp::Root) && FindEffect(Chill.Values, ELDDemoEffectOp::Root)->DurationMs == P.ChillRootMs);
    FLDCombatActiveTerms Fire;
    if (!ActiveTerms(*this, F, TEXT("active_quick_meeting"), Fire)) { return false; }
    const int32 BurnBefore = FindEffect(Fire.Values, ELDDemoEffectOp::ZoneBurn)->Count;
    LDAutoEmpower::ApplyElement(P, ELDDemoSkillElement::Fire, true, 0, F.Catalog->Get().Parameters.Elements.RotMs, Fire.Values);
    TestTrue(TEXT("Fire spreads more layers over the zone's pulses"), FindEffect(Fire.Values, ELDDemoEffectOp::ZoneBurn)->Count > BurnBefore);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerPunchTest, "Lockdown.Rules.Combat.Empower.Punch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerPunchTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    F.Driver->bEmpowerTestOverride = true;
    const FLDDemoEmpowerParameters& P = F.Catalog->Get().Parameters.Empower;
    const FLDCombatBodyRef Puncher = F.AddBody(), Target = F.AddBody(), Beside = F.AddBody(), Behind = F.AddBody();
    F.Place(Puncher, 0, 0);
    F.Place(Target, 150, 0);
    F.Place(Beside, 220, 40);
    F.Place(Behind, -150, 0);
    FAccess::Records(*F.Driver).FindChecked(Puncher.Victim.EntityId).EmpowerHost = ELDCombatEntry::Basic;
    FLDBodyCombatState& Body = F.Body(Puncher);
    Body.Resources.MomentumP2 = P.ThresholdP2;
    Body.ComboStep = 1;
    Body.ComboStartMs = 900;
    TestEqual(TEXT("The basic host's punch at a contender is empowered"),
        int32(FAccess::AdmitEmpower(*F.Driver, Body, ELDCombatEntry::Basic, &Target, 1000)), int32(ELDEmpowerProcessor::Fist));
    FLDCombatAction Action = BasicAt(Target, 1);
    Action.StartedAtMs = 1000;
    Action.ComboStep = 3;
    Action.bEmpowered = true;
    Action.EmpowerProcessor = ELDEmpowerProcessor::Fist;
    FString Error;
    if (!FAccess::LandBasic(*F.Driver, F.Actor(Puncher), Body, Action, Error)) { AddError(Error); return false; }
    const FLDCombatHit* Primary = PendingOn(F, Target);
    const FLDCombatHit* Wave = PendingOn(F, Beside);
    TestTrue(TEXT("The punch pays and lands as a third step that pushes"), Primary && Primary->ComboStep == 3 && Primary->EmpowerSerial == 1
        && Primary->KnockbackCm >= CmOf(P.FistPushCm) - 0.01 && Body.Resources.MomentumP2 == P.ThresholdP2 - P.CostP2);
    TestTrue(TEXT("The combo neither advances nor restarts"), Body.ComboStep == 1 && Body.ComboStartMs == 900);
    TestTrue(TEXT("The cone ahead takes its share; nothing behind does"), Wave && Wave->DeliveryScaleBp == P.FistConeRatioBp
        && Wave->bAddedDamage && !PendingOn(F, Behind));
    return true;
}

// ---- Form changes of an empowered release (AUTO_EMPOWER_SPEC §2.3): one rule per mechanism a skill row reuses ----

namespace LDBuildPrimitivesTests
{
// The level-1 terms of Active with its processor's shape and the form changes (Element: its native element).
bool FormTerms(FAutomationTestBase& Test, FFixture& F, const TCHAR* Active, ELDEmpowerProcessor Processor, FLDCombatActiveTerms& Plain,
    FLDCombatActiveTerms& Empowered)
{
    const FLDDemoAbilityDefinition* Ability = nullptr;
    FString Error;
    if (!F.Catalog->FindAbility(Active, Ability, Error) || !Ability) { Test.AddError(FString(TEXT("Missing active ")) + Active); return false; }
    const ELDDemoSkillElement Element = Ability->Element;
    return EmpoweredTerms(Test, F, Active, Plain, Empowered, [Processor, Element](const FLDDemoEmpowerParameters& E, FLDCombatActiveTerms& T)
    {
        if (Processor == ELDEmpowerProcessor::Strike) { LDAutoEmpower::ApplyStrike(E, T.Target, T.Values); }
        if (Processor == ELDEmpowerProcessor::Guard) { LDAutoEmpower::ApplyGuard(E, T.Values); }
        if (Processor == ELDEmpowerProcessor::Ward) { LDAutoEmpower::ApplyWard(E, T.Values); }
        LDAutoEmpower::ApplyForms(E, Processor, Element, T.Target, T.Values, T.EmpowerShape);
    });
}

// A real empowered release of Active on Q by Caster (its host Q, the bar at the threshold).
bool ReleaseEmpoweredHost(FAutomationTestBase& Test, FFixture& F, const FLDCombatBodyRef& Caster, const TCHAR* Active,
    ELDEmpowerProcessor Processor)
{
    FAccess::Records(*F.Driver).FindChecked(Caster.Victim.EntityId).EmpowerHost = ELDCombatEntry::Q;
    return ReleaseEmpoweredOnQ(Test, F, Caster, Active, Processor, F.Catalog->Get().Parameters.Empower.ThresholdP2);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerFormsTest, "Lockdown.Rules.Combat.Empower.Forms",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerFormsTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this)) { return false; }
    const FLDDemoEmpowerParameters& P = F.Catalog->Get().Parameters.Empower;
    FLDCombatActiveTerms Plain, Empowered;
    // S01: the push onto its one target stuns on a wall; its damage is not multiplied.
    if (!FormTerms(*this, F, TEXT("active_elbow"), ELDEmpowerProcessor::Strike, Plain, Empowered)) { return false; }
    TestTrue(TEXT("S01's push stuns on a wall"), FindEffect(Empowered.Values, ELDDemoEffectOp::Knockback)->ExtraDurationMs >= P.WallStunMs
        && FindEffect(Plain.Values, ELDDemoEffectOp::Knockback)->ExtraDurationMs < P.WallStunMs
        && FindEffect(Empowered.Values, ELDDemoEffectOp::Damage)->BaseP2 == FindEffect(Plain.Values, ELDDemoEffectOp::Damage)->BaseP2);
    // S05: the parry stuns its attacker.
    if (!FormTerms(*this, F, TEXT("active_unplug"), ELDEmpowerProcessor::Guard, Plain, Empowered)) { return false; }
    TestTrue(TEXT("S05's parry stuns its attacker"), FindEffect(Empowered.Values, ELDDemoEffectOp::ParryStance)->ExtraDurationMs >= P.CounterStunMs);
    // N1: the cone opens ConeAngleScale wider (no longer) and leaves ice over itself.
    if (!FormTerms(*this, F, TEXT("active_cola_shake"), ELDEmpowerProcessor::Strike, Plain, Empowered)) { return false; }
    const FLDDemoEffectDefinition* Ice = FindEffect(Empowered.Values, ELDDemoEffectOp::GroundState);
    TestTrue(TEXT("N1's cone is twice as wide, as long as before"),
        FMath::IsNearlyEqual(CmOf(Empowered.Target.AngleDegrees), CmOf(Plain.Target.AngleDegrees) * double(P.ConeAngleScaleBp) / 10000., 0.01)
        && FMath::IsNearlyEqual(CmOf(Empowered.Target.RangeCm), CmOf(Plain.Target.RangeCm), 0.01));
    TestTrue(TEXT("N1 leaves its ice over the cone"), !FindEffect(Plain.Values, ELDDemoEffectOp::GroundState) && Ice
        && Ice->GroundKind == uint8(ELDGroundStateKind::Ice) && Ice->DurationMs >= P.GroundLifeMs);
    // S02 grabs the whole line; S06 and N3 fly through every body.
    if (!FormTerms(*this, F, TEXT("active_pants_down"), ELDEmpowerProcessor::Strike, Plain, Empowered)) { return false; }
    TestTrue(TEXT("S02 grabs every body on its line"), Empowered.EmpowerShape.bGrabAll && !Plain.EmpowerShape.bGrabAll);
    for (const TCHAR* Flight : {TEXT("active_snark_bolt"), TEXT("active_stale_takeout")})
    {
        if (!FormTerms(*this, F, Flight, ELDEmpowerProcessor::Strike, Plain, Empowered)) { return false; }
        TestTrue(FString::Printf(TEXT("%s pierces every body at its full package"), Flight),
            Empowered.EmpowerShape.PierceCount > 0 && Empowered.EmpowerShape.PierceScaleBp == 10000);
    }
    // S07 leaves fire under the caster as wide as its area; S09 a puddle where its line ends; S10 (shock) leaves nothing.
    if (!FormTerms(*this, F, TEXT("active_seethe"), ELDEmpowerProcessor::Strike, Plain, Empowered)) { return false; }
    TestTrue(TEXT("S07 leaves a fire field as wide as its area"), Empowered.EmpowerShape.GroundKind == uint8(ELDGroundStateKind::Fire)
        && Empowered.EmpowerShape.GroundLifeMs == P.GroundLifeMs
        && FMath::IsNearlyEqual(CmOf(Empowered.EmpowerShape.GroundRadiusCm), CmOf(FindEffect(Empowered.Values, ELDDemoEffectOp::SelfArea)->RadiusCm), 0.01));
    if (!FormTerms(*this, F, TEXT("active_hose_down"), ELDEmpowerProcessor::Strike, Plain, Empowered)) { return false; }
    TestEqual(TEXT("S09 leaves a puddle"), Empowered.EmpowerShape.GroundKind, uint8(ELDGroundStateKind::Puddle));
    if (!FormTerms(*this, F, TEXT("active_zap"), ELDEmpowerProcessor::Strike, Plain, Empowered)) { return false; }
    TestTrue(TEXT("S10 leaves no ground and pierces nothing"), Empowered.EmpowerShape.GroundKind == 0 && Empowered.EmpowerShape.PierceCount == 0);
    // N6 stuns at the first touch.
    if (!FormTerms(*this, F, TEXT("active_cordon_tape"), ELDEmpowerProcessor::Ward, Plain, Empowered)) { return false; }
    TestEqual(TEXT("N6 stuns at the first touch"), Empowered.EmpowerShape.TouchStunMs, P.TouchStunMs);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerGrabAllTest, "Lockdown.Rules.Combat.Empower.GrabAll",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerGrabAllTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDCombatBodyRef Grabber = F.AddBody(), Near = F.AddBody(), Far = F.AddBody();
    F.Place(Grabber, 0, 0);
    F.Place(Near, 150, 0);
    F.Place(Far, 300, 0);
    FLDCombatActiveTerms Terms;
    FLDCombatHit Payload;
    FLDCombatAction Action;
    Action.Kind = ELDCombatActionKind::Ability;
    Action.Direction = FVector(1, 0, 0);
    FString Error;
    for (const bool bEmpowered : {false, true})
    {
        FAccess::PendingHits(*F.Driver).Reset();
        if (!Released(*this, F, Grabber, TEXT("active_pants_down"), Terms, Payload)) { return false; }
        Terms.EmpowerShape.bGrabAll = bEmpowered;
        if (!TestTrue(TEXT("The grab delivers: ") + Error, FAccess::DeliverPayload(*F.Driver, F.Actor(Grabber), F.Body(Grabber), Terms,
            Action, Payload, FLDCombatBodyRef(), FVector::ZeroVector, F.Foot(Grabber), 1000, Error))) { return false; }
        TestTrue(bEmpowered ? TEXT("An empowered grab takes both bodies on its line") : TEXT("An ordinary grab takes only the first"),
            PendingOn(F, Near) && (PendingOn(F, Far) != nullptr) == bEmpowered);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerPierceTest, "Lockdown.Rules.Combat.Empower.Pierce",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerPierceTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    F.Driver->bEmpowerTestOverride = true;
    const FLDDemoEmpowerParameters& P = F.Catalog->Get().Parameters.Empower;
    const FLDCombatBodyRef Thrower = F.AddBody(), First = F.AddBody(), Second = F.AddBody();
    F.Place(Thrower, 0, 0);
    F.Place(First, 200, 0);
    F.Place(Second, 400, 0);
    FString Error;
    const auto Fly = [&](int64 From)
    {
        for (int64 At = From; At <= From + 800; At += 50)
        {
            F.Now(At);
            if (!FAccess::AdvanceProjectiles(*F.Driver, Error)) { return false; }
        }
        return true;
    };
    // S06: an empowered shoe flies through both bodies at its full package.
    FLDCombatActiveTerms Terms;
    FLDCombatHit Payload;
    if (!Released(*this, F, Thrower, TEXT("active_snark_bolt"), Terms, Payload)) { return false; }
    LDAutoEmpower::ApplyForms(P, ELDEmpowerProcessor::Strike, ELDDemoSkillElement::None, Terms.Target, Terms.Values, Terms.EmpowerShape);
    FLDCombatAction Action;
    Action.Kind = ELDCombatActionKind::Ability;
    Action.Direction = FVector(1, 0, 0);
    F.Now(1000);
    if (!TestTrue(TEXT("The shoe flies: ") + Error, FAccess::DeliverPayload(*F.Driver, F.Actor(Thrower), F.Body(Thrower), Terms, Action,
        Payload, FLDCombatBodyRef(), FVector::ZeroVector, F.Foot(Thrower), 1000, Error) && Fly(1050))) { return false; }
    const FLDCombatHit* OnFirst = PendingOn(F, First);
    const FLDCombatHit* OnSecond = PendingOn(F, Second);
    TestTrue(TEXT("S06 strikes both bodies on its way, the second at its full package"), OnFirst && OnSecond
        && OnSecond->DeliveryScaleBp == OnFirst->DeliveryScaleBp);
    // A05: an empowered flying punch strikes no cone; its flight pierces, the bodies past the first taking the cone share as
    // added damage.
    FAccess::PendingHits(*F.Driver).Reset();
    FAccess::Projectiles(*F.Driver).Reset();
    if (!InstallCards(*this, F, Thrower, 6, {{TEXT("card_long_arm")}})) { return false; }
    FAccess::Records(*F.Driver).FindChecked(Thrower.Victim.EntityId).EmpowerHost = ELDCombatEntry::Basic;
    FLDBodyCombatState& Body = F.Body(Thrower);
    Body.Resources.MomentumP2 = P.ThresholdP2;
    FLDCombatAction Punch = BasicAt(First, 2);
    Punch.StartedAtMs = 2000;
    Punch.ComboStep = 3;
    Punch.bEmpowered = true;
    Punch.EmpowerProcessor = ELDEmpowerProcessor::Fist;
    F.Now(2000);
    if (!FAccess::LandBasic(*F.Driver, F.Actor(Thrower), Body, Punch, Error)) { AddError(Error); return false; }
    const TArray<FLDCombatProjectile>& Flights = FAccess::Projectiles(*F.Driver);
    TestTrue(TEXT("The empowered punch flies as a piercing flight and strikes no cone"), Flights.Num() == 1 && Flights[0].bEmpowerPunch
        && Flights[0].PierceRemaining > 0 && Flights[0].PierceScaleBp == P.FistConeRatioBp && FAccess::PendingHits(*F.Driver).IsEmpty());
    if (!TestTrue(TEXT("The punch flies: ") + Error, Fly(2050))) { return false; }
    const FLDCombatHit* Struck = PendingOn(F, First);
    const FLDCombatHit* Pierced = PendingOn(F, Second);
    TestTrue(TEXT("The first body takes the punch; the one behind takes the cone share as added damage"), Struck && Pierced
        && Struck->EmpowerSerial > 0 && Pierced->bAddedDamage && Pierced->OnHitScaleBp == 0 && Pierced->ComboStep == 0
        && Pierced->DeliveryScaleBp == LDAutoEmpower::Share(Struck->DeliveryScaleBp, P.FistConeRatioBp));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerGroundTest, "Lockdown.Rules.Combat.Empower.Ground",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerGroundTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    F.Driver->bEmpowerTestOverride = true;
    const FLDDemoEmpowerParameters& P = F.Catalog->Get().Parameters.Empower;
    const FLDCombatBodyRef Burner = F.AddBody(), Hoser = F.AddBody();
    F.Place(Burner, 0, 0);
    F.Place(Hoser, 0, 2000);
    const auto GroundOf = [&F](const FLDCombatBodyRef& Owner) -> const FLDGroundState*
    {
        return FAccess::GroundStates(*F.Driver).FindByPredicate([&Owner](const FLDGroundState& State)
            { return State.Owner.SourceEntity == Owner.Victim.EntityId; });
    };
    // An ordinary S07 leaves nothing; an empowered one leaves fire under its caster for EMPOWER.GroundSec.
    if (!ReleaseEmpoweredOnQ(*this, F, Burner, TEXT("active_seethe"), ELDEmpowerProcessor::None, 1000)) { return false; }
    TestNull(TEXT("An ordinary S07 leaves no ground"), GroundOf(Burner));
    if (!ReleaseEmpoweredHost(*this, F, Burner, TEXT("active_seethe"), ELDEmpowerProcessor::Strike)) { return false; }
    const FLDGroundState* Fire = GroundOf(Burner);
    TestTrue(TEXT("An empowered S07 leaves fire under its caster"), Fire && Fire->Kind == ELDGroundStateKind::Fire
        && FVector::Dist2D(Fire->CentreCm, F.Foot(Burner)) < 1. && Fire->ExpiresAtMs - Fire->StartMs == P.GroundLifeMs);
    // An empowered S09 leaves a puddle where its (longer) line ends.
    FLDCombatActiveTerms Plain;
    if (!ActiveTerms(*this, F, TEXT("active_hose_down"), Plain)) { return false; }
    if (!ReleaseEmpoweredHost(*this, F, Hoser, TEXT("active_hose_down"), ELDEmpowerProcessor::Strike)) { return false; }
    const FLDGroundState* Puddle = GroundOf(Hoser);
    const double Reach = CmOf(Plain.Target.RangeCm) * double(P.ShapeScaleBp) / 10000.;
    TestTrue(TEXT("An empowered S09 leaves a puddle where its line ends"), Puddle && Puddle->Kind == ELDGroundStateKind::Puddle
        && FMath::IsNearlyEqual(FVector::Dist2D(Puddle->CentreCm, F.Foot(Hoser)), Reach, 1.));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerCardFireKeepsEmpowerBurnTest, "Lockdown.Rules.Combat.Empower.CardFireKeepsEmpowerBurn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerCardFireKeepsEmpowerBurnTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    F.Driver->bEmpowerTestOverride = true;
    const FLDDemoEmpowerParameters& P = F.Catalog->Get().Parameters.Empower;
    const FLDCombatBodyRef Burner = F.AddBody(), Target = F.AddBody();
    F.Place(Burner, 0, 0);
    F.Place(Target, 120, 0);
    if (!InstallCards(*this, F, Burner, 6, {
        {TEXT("medal_fire"), ELDCardTargetKind::Skill, FName(TEXT("active_seethe")), ELDDemoElement::None, 1}}))
    { return false; }
    // The fire medal replaces S07's own burn layers (a default rule, Elements.MedalSkill case 7); the empowered element's
    // layers ride with the medal's fire in one application.
    if (!ReleaseEmpoweredHost(*this, F, Burner, TEXT("active_seethe"), ELDEmpowerProcessor::Strike)) { return false; }
    const FLDCombatHit* Hit = PendingOn(F, Target);
    if (!TestNotNull(TEXT("The empowered S07 hits the body beside it"), Hit)) { return false; }
    TestEqual(TEXT("The hit keeps apart the layers the empowered element added"), int64(Hit->EmpowerBurnStacks), P.FireBurnStacks);
    TestTrue(TEXT("Those layers are part of the hit's own burn"), Hit->BurnStacks > Hit->EmpowerBurnStacks);
    if (!Drain(*this, F)) { return false; }
    TestEqual(TEXT("Medal fire (2) plus the empowered layers (3) reach the burn cap"), F.Body(Target).Burn.Layers.Num(), 5);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerWardZoneReleaseTest, "Lockdown.Rules.Combat.Empower.WardZoneRelease",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerWardZoneReleaseTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    F.Driver->bEmpowerTestOverride = true;
    const FLDCombatBodyRef Warden = F.AddBody();
    F.Place(Warden, 0, 0);
    // S08's damaging zone burns with its pulses; an empowered ward release keeps that rhythm instead of faulting the authority.
    return ReleaseEmpoweredHost(*this, F, Warden, TEXT("active_quick_meeting"), ELDEmpowerProcessor::Ward);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerCordonTouchTest, "Lockdown.Rules.Combat.Empower.CordonTouch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerCordonTouchTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    const FLDDemoEmpowerParameters& P = F.Catalog->Get().Parameters.Empower;
    const FLDCombatBodyRef Warden = F.AddBody(), Walker = F.AddBody();
    F.Place(Warden, 0, 0);
    F.Place(Walker, 300, 100);
    FString Error;
    for (const bool bEmpowered : {false, true})
    {
        FAccess::Cordons(*F.Driver).Reset();
        FAccess::PendingHits(*F.Driver).Reset();
        FLDCombatActiveTerms Terms;
        FLDCombatHit Payload;
        if (!Released(*this, F, Warden, TEXT("active_cordon_tape"), Terms, Payload)) { return false; }
        if (bEmpowered) { LDAutoEmpower::ApplyForms(P, ELDEmpowerProcessor::Ward, ELDDemoSkillElement::None, Terms.Target, Terms.Values, Terms.EmpowerShape); }
        FLDCombatAction Action;
        Action.TargetPoint = F.Origin + FVector(300, 0, 0);
        F.Now(1000);
        bool bHandled = false;
        if (!TestTrue(TEXT("The cordon is placed: ") + Error, FAccess::DeliverTerms(*F.Driver, F.Body(Warden), Terms, Action, Payload, 1000,
            bHandled, Error) && bHandled && FAccess::AdvanceCordons(*F.Driver, 1050, Error))) { return false; }
        const FLDCombatHit* Touch = PendingOn(F, Walker);
        TestTrue(bEmpowered ? TEXT("An empowered cordon stuns at the first touch") : TEXT("An ordinary cordon's first touch only pushes"),
            Touch && Touch->StunDurationMs == (bEmpowered ? P.TouchStunMs : 0));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEmpowerShieldBurstSerialTest, "Lockdown.Rules.Combat.Empower.ShieldBurstSerial",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDEmpowerShieldBurstSerialTest::RunTest(const FString& Parameters)
{
    using namespace LDBuildPrimitivesTests;
    FFixture F;
    if (!F.Init(*this, true)) { return false; }
    F.Driver->bEmpowerTestOverride = true;
    const FLDCombatBodyRef Holder = F.AddBody(), Enemy = F.AddBody();
    F.Place(Holder, 0, 0);
    F.Place(Enemy, 120, 0);
    // Y06 bursts again on every broken layer; with an empowered S14 shield both bursts are part of that empowered action.
    if (!InstallCards(*this, F, Holder, 6, {{TEXT("card_shell_burst")}})) { return false; }
    if (!ReleaseEmpoweredHost(*this, F, Holder, TEXT("active_not_mad"), ELDEmpowerProcessor::Guard)) { return false; }
    if (!TestTrue(TEXT("The empowered guard holds a shield"), !F.Body(Holder).ShieldLayers.IsEmpty())) { return false; }
    FAccess::PendingHits(*F.Driver).Reset();
    // Enough to empty the shield through the holder's resistance, far short of its health.
    int64 ShieldP2 = 0;
    for (const FLDBodyCombatState::FShieldLayer& Layer : F.Body(Holder).ShieldLayers) { ShieldP2 += Layer.AmountP2; }
    FLDCombatHit Break = FFixture::Hit(Enemy, Holder, 3 * ShieldP2);
    FString Error;
    if (!F.Apply(Break, Error)) { AddError(Error); return false; }
    int32 Bursts = 0, Marked = 0;
    for (const FLDCombatHit& Hit : FAccess::PendingHits(*F.Driver))
    {
        if (!Hit.bFromShieldTrigger || Hit.Target.Victim.EntityId != Enemy.Victim.EntityId) { continue; }
        ++Bursts;
        Marked += Hit.EmpowerSerial == F.Body(Holder).Empowerments ? 1 : 0;
    }
    TestTrue(FString::Printf(TEXT("The guard's burst and Y06's both carry the empowered serial (%d of %d)"), Marked, Bursts),
        Bursts == 2 && Marked == 2 && F.Body(Holder).Empowerments == 1);
    return true;
}

#endif
