#include "World/LDCampLifecycle.h"
#include "World/LDCampDirector.h"
#include "Development/LDCampGrowth.h"
#include "Development/LDDemoContentIds.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Region/LDMapGeometry.h"
#include "Vision/LDViewTypes.h"
#include "Misc/AutomationTest.h"
#include "LDTestApprovedFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace LDCampLifecycleTests
{
FLDDemoRational Cm(int64 Value) { FLDDemoRational Out; Out.Numerator = Value; Out.Denominator = 1; return Out; }

FLDDemoWorldPoint Point(int64 X, int64 Y)
{
    FLDDemoWorldPoint Out;
    Out.X = Cm(X); Out.Y = Cm(Y); Out.Z = Cm(0);
    return Out;
}

struct FFixture
{
    FLDDemoContentDefinitions Content;
    FLDDemoWorldGeometry World;
};

FFixture MakeFixture()
{
    FFixture F;
    FLDDemoMonsterDefinition Low;
    Low.Id = TEXT("monster_scavenger"); Low.NativeId = uint8(ELDDemoMonsterId::MonsterScavenger);
    Low.Tier = ELDDemoCampTier::Low; Low.CountPerCamp = 2;
    FLDDemoMonsterDefinition High;
    High.Id = TEXT("monster_guardian"); High.NativeId = uint8(ELDDemoMonsterId::MonsterGuardian);
    High.Tier = ELDDemoCampTier::High; High.CountPerCamp = 1;
    F.Content.Monsters = {Low, High};
    const TCHAR* Ids[] = {TEXT("l1"), TEXT("h1"), TEXT("l2"), TEXT("h2"), TEXT("l3")};
    const int64 Xy[5][2] = {{2473, 803}, {0, 2600}, {-2473, 803}, {-1528, -2103}, {1528, -2103}};
    for (int32 I = 0; I < 5; ++I)
    {
        const bool bHigh = Ids[I][0] == TEXT('h');
        F.Content.World.CampIds.Add(Ids[I]);
        FLDDemoCampPlacement Placement;
        Placement.AnchorId = Ids[I];
        Placement.MonsterId = bHigh ? High.Id : Low.Id;
        F.Content.Camps.Add(Placement);
        FLDDemoWorldAnchor Anchor;
        Anchor.Id = Ids[I]; Anchor.Kind = ELDDemoWorldAnchorKind::Camp; Anchor.SurfaceId = TEXT("ground");
        Anchor.PositionCm = Point(Xy[I][0], Xy[I][1]);
        for (int32 Slot = 0; Slot < (bHigh ? 1 : 2); ++Slot)
        {
            FLDDemoWorldMemberHome Home;
            Home.Id = FString::Printf(TEXT("%s_%d"), Ids[I], Slot);
            Home.PositionCm = Point(Xy[I][0] + 75 * Slot, Xy[I][1]);
            Anchor.Members.Add(Home);
        }
        F.World.Anchors.Add(Anchor);
    }
    return F;
}

TSharedRef<const FLDCampRoster> Roster(FAutomationTestBase& Test)
{
    const FFixture F = MakeFixture();
    FLDCampRoster Out;
    FString Error;
    Test.TestTrue(TEXT("Approved fixture roster builds"), LDCamp::BuildRoster(F.Content, F.World, Out, Error));
    return MakeShared<const FLDCampRoster>(MoveTemp(Out));
}

FLDCombatBodyRef Body(const FGuid& Entity, uint32 Life, uint32 Salt = 0)
{
    return {{ELDVictimKind::CampMember, Entity, Life}, FGuid(Life, Salt, Entity.A, Entity.B)};
}

FLDCombatBodyRef Contender(uint32 Id, uint32 Life = 1)
{
    return {{ELDVictimKind::Contender, FGuid(Id, 0, 0, 0), Life}, FGuid(Id, Life, 7, 7)};
}

TArray<FLDCombatBodyRef> Spawned(const FLDCampMatchState& State, int32 Camp, uint32 Salt = 0)
{
    TArray<FLDCombatBodyRef> Out;
    for (const auto& Member : State.FindCamp(Camp)->Members) { Out.Add(Body(Member.EntityId, Member.Life + 1, Salt)); }
    return Out;
}

FLDCampDecision Brain(ELDCampBrainPhase Phase)
{
    FLDCampDecision Out;
    Out.NextBrain.Phase = Phase;
    return Out;
}

// Every approved camp in a row at test positions, each with its approved member count.
FLDDemoWorldGeometry ApprovedCampRow(const FLDDemoContentDefinitions& Content)
{
    FLDDemoWorldGeometry World;
    for (int32 Index = 0; Index < Content.Camps.Num(); ++Index)
    {
        const FLDDemoCampPlacement& Placement = Content.Camps[Index];
        const FLDDemoMonsterDefinition* Monster = Content.Monsters.FindByPredicate(
            [&Placement](const FLDDemoMonsterDefinition& Row) { return Row.Id == Placement.MonsterId; });
        FLDDemoWorldAnchor Anchor;
        Anchor.Id = Placement.AnchorId; Anchor.Kind = ELDDemoWorldAnchorKind::Camp; Anchor.SurfaceId = TEXT("ground");
        Anchor.PositionCm = Point(600 * Index, 1000);
        for (int32 Slot = 0; Monster && Slot < Monster->CountPerCamp; ++Slot)
        {
            FLDDemoWorldMemberHome Home;
            Home.Id = FString::Printf(TEXT("%s_%d"), *Placement.AnchorId, Slot);
            Home.PositionCm = Point(600 * Index + 75 * Slot, 1000);
            Anchor.Members.Add(Home);
        }
        World.Anchors.Add(Anchor);
    }
    return World;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCampRosterTest, "Lockdown.Rules.DemoCamp.Roster",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCampRosterTest::RunTest(const FString& Parameters)
{
    using namespace LDCampLifecycleTests;
    FString Error;
    FLDCampRoster Out;
    const FFixture Good = MakeFixture();
    if (!TestTrue(TEXT("Five approved camps compile"), LDCamp::BuildRoster(Good.Content, Good.World, Out, Error))) { return false; }
    TestEqual(TEXT("Five camps in content order"), Out.Camps.Num(), 5);
    TestEqual(TEXT("Low camp keeps both member homes"), Out.Camps[0].Members.Num(), 2);
    TestTrue(TEXT("Low camp reserves no teambuild slot"), !Out.Camps[0].Members.Last().bTeambuild && Out.Camps[0].TeambuildMonsterId.IsNone());
    TestEqual(TEXT("High camp keeps its single member home and reserves a teambuild slot"), Out.Camps[1].Members.Num(), 2);
    TestTrue(TEXT("The teambuild slot is last, homed at the anchor and follows each spawn's selected High species"),
        Out.Camps[1].Members.Last().bTeambuild && !Out.Camps[1].Members[0].bTeambuild
        && Out.Camps[1].Members.Last().HomeCm == Out.Camps[1].AnchorCm && Out.Camps[1].TeambuildMonsterId.IsNone()
        && Out.Camps[1].TeambuildCreatureId == 0);
    TestEqual(TEXT("Native creature identity is the approved monster"), Out.Camps[1].CreatureId, uint8(ELDDemoMonsterId::MonsterGuardian));
    TestEqual(TEXT("Anchor coordinate is exact"), Out.Camps[3].AnchorCm, FVector(-1528, -2103, 0));
    TestEqual(TEXT("Lookup by stable camp id"), Out.FindCamp(TEXT("h2")), 3);
    {
        // The content names six camp tiers exactly; anything else, the Boss included, is refused.
        ELDDemoCampTier Parsed = ELDDemoCampTier::Low;
        const bool bMid = LDCampGrowth::ParseTier(TEXT("Mid"), Parsed) && Parsed == ELDDemoCampTier::Mid;
        const bool bUpper = LDCampGrowth::ParseTier(TEXT("Upper"), Parsed) && Parsed == ELDDemoCampTier::Upper;
        TestTrue(TEXT("Mid and Upper parse; unknown, miscased and Boss tier names are refused"), bMid && bUpper
            && !LDCampGrowth::ParseTier(TEXT("upper"), Parsed) && !LDCampGrowth::ParseTier(TEXT("Middle"), Parsed)
            && !LDCampGrowth::ParseTier(TEXT("Boss"), Parsed) && !LDCampGrowth::ParseTier(FString(), Parsed) && Parsed == ELDDemoCampTier::Upper);
        TestTrue(TEXT("Difficulty rank orders Low < Mid < High < Upper < Elite < Ancient, whatever the enum values"),
            LDCampGrowth::TierRank(ELDDemoCampTier::Low) < LDCampGrowth::TierRank(ELDDemoCampTier::Mid)
            && LDCampGrowth::TierRank(ELDDemoCampTier::Mid) < LDCampGrowth::TierRank(ELDDemoCampTier::High)
            && LDCampGrowth::TierRank(ELDDemoCampTier::High) < LDCampGrowth::TierRank(ELDDemoCampTier::Upper)
            && LDCampGrowth::TierRank(ELDDemoCampTier::Upper) < LDCampGrowth::TierRank(ELDDemoCampTier::Elite)
            && LDCampGrowth::TierRank(ELDDemoCampTier::Elite) < LDCampGrowth::TierRank(ELDDemoCampTier::Ancient)
            && LDCampGrowth::TierRank(ELDDemoCampTier::Boss) == INDEX_NONE);
        FLDDemoContentParameters Openings;
        Openings.CampUpperOpenSegment = 2;
        TestTrue(TEXT("An Upper camp stands in as Low in F1 and as itself from F2; Mid never waits"),
            !LDCampGrowth::TierOpen(Openings, ELDDemoCampTier::Upper, 0) && LDCampGrowth::TierOpen(Openings, ELDDemoCampTier::Upper, 1)
            && LDCampGrowth::TierOpen(Openings, ELDDemoCampTier::Mid, 0) && !LDCampGrowth::Gated(ELDDemoCampTier::Mid)
            && LDCampGrowth::Gated(ELDDemoCampTier::Upper));
    }
    {
        // An Elite camp brings one fixed High-tier species as its teambuild member.
        FFixture Elite = MakeFixture();
        FLDDemoMonsterDefinition Monster = Elite.Content.Monsters[1];
        Monster.Id = TEXT("monster_elite_fixture"); Monster.NativeId = 250; Monster.Tier = ELDDemoCampTier::Elite;
        Elite.Content.Monsters.Add(Monster);
        // Before its tier opens an Elite camp stands in as Mid (LDCampGrowth::StandInTier), so the content needs a Mid species.
        FLDDemoMonsterDefinition MidStandIn = Elite.Content.Monsters[0];
        MidStandIn.Id = TEXT("monster_mid_fixture"); MidStandIn.NativeId = 251; MidStandIn.Tier = ELDDemoCampTier::Mid;
        Elite.Content.Monsters.Add(MidStandIn);
        Elite.Content.Camps[3].MonsterId = Monster.Id;
        FLDCampRoster Ungated;
        TestFalse(TEXT("An Elite camp needs its approved opening segment"), LDCamp::BuildRoster(Elite.Content, Elite.World, Ungated, Error));
        Elite.Content.Parameters.CampUpperOpenSegment = 2;
        Elite.Content.Parameters.CampEliteOpenSegment = 2;
        Elite.Content.Parameters.CampAncientOpenSegment = 3;
        FLDCampRoster WithElite;
        TestTrue(TEXT("An Elite camp compiles with its teambuild slot"), LDCamp::BuildRoster(Elite.Content, Elite.World, WithElite, Error)
            && WithElite.Camps[3].Members.Last().bTeambuild && WithElite.Camps[3].TeambuildMonsterId == TEXT("monster_guardian")
            && WithElite.Camps[3].TeambuildCreatureId == uint8(ELDDemoMonsterId::MonsterGuardian));
    }
    const FLDCampRoster Before = Out;
    auto Reject = [&](const TCHAR* Name, TFunctionRef<void(FFixture&)> Mutate)
    {
        FFixture Bad = MakeFixture();
        Mutate(Bad);
        Error.Reset();
        TestFalse(Name, LDCamp::BuildRoster(Bad.Content, Bad.World, Out, Error));
        TestTrue(TEXT("Rejection is explicit and leaves the previous roster"), !Error.IsEmpty() && Out.Camps.Num() == Before.Camps.Num());
    };
    Reject(TEXT("Missing placement refused"), [](FFixture& F) { F.Content.Camps.RemoveAt(2); });
    Reject(TEXT("Unknown monster refused"), [](FFixture& F) { F.Content.Camps[0].MonsterId = TEXT("monster_unknown"); });
    Reject(TEXT("Missing world anchor refused"), [](FFixture& F) { F.World.Anchors.RemoveAt(4); });
    Reject(TEXT("Wrong anchor kind refused"), [](FFixture& F) { F.World.Anchors[0].Kind = ELDDemoWorldAnchorKind::Spawn; });
    Reject(TEXT("Fewer member homes than the definition refused"), [](FFixture& F) { F.World.Anchors[0].Members.RemoveAt(1); });
    {
        // A smaller tier on an anchor drawn for a larger one uses its first homes; the surplus home stays unused.
        FFixture Surplus = MakeFixture();
        FLDDemoWorldMemberHome Extra = Surplus.World.Anchors[0].Members[0];
        Extra.Id = TEXT("l1_2");
        Surplus.World.Anchors[0].Members.Add(Extra);
        FLDCampRoster Wide;
        TestTrue(TEXT("Surplus member homes are allowed and left unused"), LDCamp::BuildRoster(Surplus.Content, Surplus.World, Wide, Error)
            && Wide.Camps[0].Members.Num() == 2 && Wide.Camps[0].Members[1].MemberId == TEXT("l1_1"));
    }
    Reject(TEXT("Repeated member home refused"), [](FFixture& F) { F.World.Anchors[2].Members[0].Id = TEXT("l1_0"); });
    {
        // A member placed beyond its leash would reset at full health on every engagement.
        FFixture Leashed = MakeFixture();
        Leashed.Content.Monsters[0].LeashRadiusCm = Cm(75);
        FLDCampRoster OnLeash;
        TestTrue(TEXT("A member home on its leash compiles"), LDCamp::BuildRoster(Leashed.Content, Leashed.World, OnLeash, Error));
    }
    Reject(TEXT("A member home beyond its tier's leash refused"), [](FFixture& F) { F.Content.Monsters[0].LeashRadiusCm = Cm(74); });
    Reject(TEXT("Repeated camp refused"), [](FFixture& F) { F.Content.World.CampIds[4] = TEXT("l1"); });
    Reject(TEXT("Both tiers are required"), [](FFixture& F)
    {
        for (auto& Camp : F.Content.Camps) { Camp.MonsterId = TEXT("monster_scavenger"); }
        for (auto& Anchor : F.World.Anchors)
        {
            if (Anchor.Members.Num() != 1) { continue; }
            FLDDemoWorldMemberHome Extra = Anchor.Members[0];
            Extra.Id += TEXT("x");
            Anchor.Members.Add(MoveTemp(Extra));
        }
    });
    Reject(TEXT("Unplaced extra placement refused"), [](FFixture& F)
    {
        FLDDemoCampPlacement Extra = F.Content.Camps[0];
        Extra.AnchorId = TEXT("x9");
        F.Content.Camps.Add(MoveTemp(Extra));
    });
    Reject(TEXT("Invalid coordinate denominator refused"), [](FFixture& F) { F.World.Anchors[1].PositionCm.X.Denominator = 0; });
    FFixture Scene = MakeFixture();
    Scene.World.bSceneLayout = true;
    Scene.World.Anchors.RemoveAt(4);
    auto Copy = Scene.World.Anchors[0];
    Copy.PrototypeId = Copy.Id;
    Copy.Id = TEXT("l23");
    for (int32 Slot=0; Slot<Copy.Members.Num(); ++Slot)
    { Copy.Members[Slot].Id = FString::Printf(TEXT("l23_%d"), Slot); }
    Scene.World.Anchors.Add(Copy);
    TestTrue(TEXT("Authored deletion and independent copied camp compile"),LDCamp::BuildRoster(Scene.Content,Scene.World,Out,Error));
    TestTrue(TEXT("The copied camp is real and retains its approved creature"),Out.FindCamp(TEXT("l23"))!=INDEX_NONE
        && Out.Camps[Out.FindCamp(TEXT("l23"))].CreatureId==Good.Content.Monsters[0].NativeId);
    TestEqual(TEXT("Copied AI uses its approved definition independently of the instance id"),
        Out.Camps[Out.FindCamp(TEXT("l23"))].DefinitionId,FName(TEXT("l1")));
    auto& Mixed=Scene.World.Anchors.Last();
    Mixed.Members[0].PrototypeId=TEXT("l1");
    Mixed.Members[1].PrototypeId=TEXT("h1");
    auto Third=Mixed.Members[0];Third.Id=TEXT("l23_2");Mixed.Members.Add(Third);
    TestTrue(TEXT("Saved authored groups retain three members instead of the two-member template count"),LDCamp::BuildRoster(Scene.Content,Scene.World,Out,Error));
    const auto& Group=Out.Camps[Out.FindCamp(TEXT("l23"))];
    TestEqual(TEXT("Every authored member is retained"),Group.Members.Num(),3);
    TestTrue(TEXT("Mixed member keeps its approved tier"),Group.Pools.Num()==2 && Group.Members[1].Pool==1
        && Group.Pools[1].Tier==ELDDemoCampTier::High && Group.Members[0].Pool==0 && Group.Members[2].Pool==0);
    TestEqual(TEXT("Mixed member keeps its own AI definition"),Group.Members[1].DefinitionId,FName(TEXT("h1")));
    Mixed.PrototypeId=TEXT("h1");
    TestTrue(TEXT("A high-tier authored centre preserves fixed mixed slots without adding a generated teambuild home"),
        LDCamp::BuildRoster(Scene.Content,Scene.World,Out,Error) && Out.Camps[Out.FindCamp(TEXT("l23"))].Members.Num()==3
        && Out.Camps[Out.FindCamp(TEXT("l23"))].bAuthoredMembers);
    Mixed.PrototypeId=TEXT("l1");
    Mixed.Members[1].PrototypeId=TEXT("unknown");
    TestFalse(TEXT("An unknown member prototype is rejected"),LDCamp::BuildRoster(Scene.Content,Scene.World,Out,Error));
    Mixed.Members[1].PrototypeId=TEXT("h1");
    Scene.World.Anchors.Last().PrototypeId=TEXT("unknown");
    TestFalse(TEXT("An unknown scene template is rejected"),LDCamp::BuildRoster(Scene.Content,Scene.World,Out,Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCampLifecycleTest, "Lockdown.Rules.DemoCamp.Lifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCampLifecycleTest::RunTest(const FString& Parameters)
{
    using namespace LDCampLifecycleTests;
    FString Error;
    FLDCampMatchState State;
    const FLDMatchContext Match{3, FGuid(9, 9, 9, 9)};
    if (!TestTrue(TEXT("Match begins"), State.Begin(Match, Roster(*this), Error))) { return false; }
    TestFalse(TEXT("An active match cannot be silently replaced"), State.Begin({4, FGuid(8, 8, 8, 8)}, Roster(*this), Error));
    TSet<FGuid> Entities;
    for (int32 Camp = 0; Camp < State.NumCamps(); ++Camp)
    {
        for (const auto& Member : State.FindCamp(Camp)->Members) { Entities.Add(Member.EntityId); }
    }
    TestEqual(TEXT("Ten fixed members (two of them teambuild slots) get distinct match-local entity ids"), Entities.Num(), 10);
    const FGuid FirstEntity = State.FindCamp(0)->Members[0].EntityId;

    TestTrue(TEXT("Unspawned camp can start"), State.CanSpawnInitial(0, Error));
    TArray<FLDCombatBodyRef> Bodies = Spawned(State, 0);
    Bodies[1].Victim.Life = 2;
    TestFalse(TEXT("A skipped core life is refused"), State.CommitSpawn(0, Bodies, 0, Error));
    Bodies = Spawned(State, 0);
    Bodies[1].BodyIdentity = Bodies[0].BodyIdentity;
    TestFalse(TEXT("One physical body cannot serve two slots"), State.CommitSpawn(0, Bodies, 0, Error));
    TestFalse(TEXT("Half a group cannot spawn"), State.CommitSpawn(0, MakeArrayView(Spawned(State, 0).GetData(), 1), 0, Error));
    TestTrue(TEXT("The whole group commits at once"), State.CommitSpawn(0, Spawned(State, 0), 0, Error));
    TestFalse(TEXT("An occupied camp cannot spawn again"), State.CanSpawnInitial(0, Error));
    TestFalse(TEXT("A living camp cannot respawn"), State.CommitSpawn(0, Spawned(State, 0), 1, Error));
    const FLDCombatBodyRef A = State.FindCamp(0)->Members[0].Body, B = State.FindCamp(0)->Members[1].Body;
    TestTrue(TEXT("Both members alive on life one"), A.Victim.Life == 1 && State.FindLiving(A) && State.FindLiving(B));
    TestEqual(TEXT("No refresh deadline exists before any camp clears"), State.NextRespawnDueMs(), MAX_int64);

    TestEqual(TEXT("Death in another match is refused"),
        State.RecordDeath({FGuid(1, 1, 1, 1), A.Victim}, 5000, Error), ELDCampDeathResult::Rejected);
    TestEqual(TEXT("An unknown future life is refused"),
        State.RecordDeath({Match.LedgerMatch, {ELDVictimKind::CampMember, A.Victim.EntityId, 2}}, 5000, Error), ELDCampDeathResult::Rejected);
    TestEqual(TEXT("A negative death time is refused"),
        State.RecordDeath({Match.LedgerMatch, A.Victim}, -1, Error), ELDCampDeathResult::Rejected);
    TestEqual(TEXT("First low member death keeps the camp occupied"),
        State.RecordDeath({Match.LedgerMatch, A.Victim}, 5000, Error), ELDCampDeathResult::MemberDead);
    TestEqual(TEXT("Repeated death of the same life is a no-op"),
        State.RecordDeath({Match.LedgerMatch, A.Victim}, 6000, Error), ELDCampDeathResult::Duplicate);
    TestFalse(TEXT("No refresh while a member lives"), State.IsRespawnDue(0, 1000000));
    TestEqual(TEXT("A partly dead camp sets no refresh deadline"), State.NextRespawnDueMs(), MAX_int64);
    TestTrue(TEXT("Dead member no longer resolves"), !State.FindLiving(A) && State.FindMember(FirstEntity)->Life == 1);

    FLDCampDecision Returning = Brain(ELDCampBrainPhase::Returning);
    bool bBegan = false;
    FLDCampResetKey Key;
    TestTrue(TEXT("Survivor starts returning"), State.ApplyDecision(B, Returning, bBegan, Error) && bBegan);
    TestTrue(TEXT("Survivor reset key"), State.ReadResetKey(B, Key, Error));
    TestTrue(TEXT("Survivor resets at home"), State.CompleteReset(Key, 8, Error));
    TestTrue(TEXT("Reset keeps the same life and body; it is not a new life"),
        State.FindLiving(B) && State.FindLiving(B)->Life == 1 && !State.FindCamp(0)->bRespawnPending);
    TestFalse(TEXT("Reset cannot revive the dead member"), State.FindLiving(A) != nullptr);

    TestEqual(TEXT("Last member death clears the camp"),
        State.RecordDeath({Match.LedgerMatch, B.Victim}, 10000, Error), ELDCampDeathResult::CampCleared);
    const FLDCampGroupState* Group = State.FindCamp(0);
    TestTrue(TEXT("Clearing a camp marks it empty without a pending refresh"),
        !Group->bRespawnPending && Group->ClearedAtMs == 10000);
    TestFalse(TEXT("The camp is still empty 120 seconds later"), State.IsRespawnDue(0, 130000));
    TestEqual(TEXT("A clear does not add a driver deadline"), State.NextRespawnDueMs(), MAX_int64);
    TestEqual(TEXT("A cleared camp does not rearm on repeated deaths"),
        State.RecordDeath({Match.LedgerMatch, B.Victim}, 11000, Error), ELDCampDeathResult::Duplicate);

    TArray<FLDCombatBodyRef> HighBodies = Spawned(State, 1);
    {
        // With the teambuild affix (on a copy) the reserved member spawns too and holds the camp until it falls.
        FLDCampMatchState Team = State;
        TestTrue(TEXT("A teambuild spawn fills the reserved slot"), Team.CommitSpawn(1, HighBodies, 0, Error) && Team.FindCamp(1)->Members[1].bAlive);
        TestEqual(TEXT("The teambuild member keeps the camp occupied"),
            Team.RecordDeath({Match.LedgerMatch, HighBodies[0].Victim}, 1001, Error), ELDCampDeathResult::MemberDead);
        TestEqual(TEXT("The camp clears when the teambuild member falls"),
            Team.RecordDeath({Match.LedgerMatch, HighBodies[1].Victim}, 1002, Error), ELDCampDeathResult::CampCleared);
    }
    TestFalse(TEXT("Only the teambuild slot may stay empty"), State.CommitSpawn(1, MakeArrayView(HighBodies.GetData() + 1, 1), 0, Error));
    TestTrue(TEXT("A High spawn without the teambuild affix leaves its reserved slot empty"),
        State.CommitSpawn(1, MakeArrayView(HighBodies.GetData(), 1), 0, Error) && !State.FindCamp(1)->Members[1].bAlive);
    TestEqual(TEXT("High camp clears with its single member"),
        State.RecordDeath({Match.LedgerMatch, State.FindCamp(1)->Members[0].Body.Victim}, 1001, Error), ELDCampDeathResult::CampCleared);
    TestTrue(TEXT("The High camp records the clear without arming a timer"),
        State.FindCamp(1)->ClearedAtMs == 1001 && !State.FindCamp(1)->bRespawnPending);
    // DEV test refresh (on a copy): both cleared camps become due at the DEV boundary, never-spawned camps stay untouched.
    FLDCampMatchState DevState = State;
    TestEqual(TEXT("A DEV refresh counts exactly the cleared camps"), DevState.DevRefreshNow(20000), 2);
    TestTrue(TEXT("Both cleared camps are due at the DEV boundary and the driver stops there"),
        DevState.IsRespawnDue(0, 20000) && DevState.IsRespawnDue(1, 20000) && DevState.NextRespawnDueMs() == 20000
        && !DevState.IsRespawnDue(2, 20000));
    State.QueueFieldReset(0);
    State.QueueFieldReset(1);
    FLDCampMatchState Held = State;
    Held.DevHoldEmpty(0);
    TestTrue(TEXT("An evaluation hold keeps a queued camp empty while the others refresh"),
        !Held.IsRespawnDue(0, MAX_int64 - 1) && Held.IsRespawnDue(1, 160) && Held.NextRespawnDueMs() == 0);
    TestTrue(TEXT("Field reset commits the next life for every slot"), State.CommitSpawn(0, Spawned(State, 0, 1), 160, Error));
    TestTrue(TEXT("The other group is still queued for the boundary"),
        !State.FindCamp(0)->bRespawnPending && State.FindCamp(1)->bRespawnPending);
    Group = State.FindCamp(0);
    TestTrue(TEXT("Second generation lives"), Group->Generation == 2 && Group->Members[0].Life == 2 && Group->Members[1].Life == 2
        && !Group->bRespawnPending && Group->Members[0].EntityId == FirstEntity);
    TestEqual(TEXT("An old life's death cannot touch the refreshed member"),
        State.RecordDeath({Match.LedgerMatch, A.Victim}, 51000, Error), ELDCampDeathResult::Duplicate);
    TestTrue(TEXT("Refreshed member still alive"), State.FindLiving(Group->Members[0].Body) != nullptr);

    const auto Views = State.BuildPublicViews();
    TestTrue(TEXT("Public camp views carry only fixed facts"), Views.Num() == 5 && Views[1].MonsterId == TEXT("monster_guardian")
        && Views[1].Tier == ELDDemoCampTier::High && Views[1].AnchorCm == FVector2D(0, 2600));
    State.End();
    TestTrue(TEXT("New match after End allocates new identities"), State.Begin({4, FGuid(8, 8, 8, 8)}, Roster(*this), Error)
        && State.FindMember(FirstEntity) == nullptr && State.FindCamp(0)->Generation == 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCampContactTest, "Lockdown.Rules.DemoCamp.Retaliation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCampContactTest::RunTest(const FString& Parameters)
{
    using namespace LDCampLifecycleTests;
    FString Error;
    FLDCampMatchState State;
    const FLDMatchContext Match{3, FGuid(9, 9, 9, 9)};
    if (!State.Begin(Match, Roster(*this), Error) || !State.CommitSpawn(0, Spawned(State, 0), 1, Error)
        || !State.CommitSpawn(2, Spawned(State, 2), 1, Error))
    {
        AddError(Error);
        return false;
    }
    const FLDCombatBodyRef A = State.FindCamp(0)->Members[0].Body, B = State.FindCamp(0)->Members[1].Body;
    const FLDCombatBodyRef Neighbor = State.FindCamp(2)->Members[0].Body;
    auto Phase = [&](const FLDCombatBodyRef& Member) { return State.FindLiving(Member)->Brain.Phase; };
    auto Sources = [&](const FLDCombatBodyRef& Member) { return State.FindLiving(Member)->HostileSources; };

    TestEqual(TEXT("A contact on a contender is not camp business"),
        State.ApplyContact({Contender(5), Contender(1), 2}, Error), ELDCampContactResult::NotCampMember);
    TestEqual(TEXT("A contact without a contender source cannot assign blame"),
        State.ApplyContact({A, FLDCombatBodyRef(), 2}, Error), ELDCampContactResult::NoContenderSource);
    TestEqual(TEXT("A camp member cannot be blamed"), State.ApplyContact({A, B, 2}, Error), ELDCampContactResult::NoContenderSource);
    TestEqual(TEXT("A stale victim body is refused"),
        State.ApplyContact({Body(A.Victim.EntityId, 1, 99), Contender(1), 2}, Error), ELDCampContactResult::StaleVictim);
    TestTrue(TEXT("Untouched camp stays idle"), Phase(A) == ELDCampBrainPhase::Idle && Phase(B) == ELDCampBrainPhase::Idle);

    TestEqual(TEXT("A confirmed hit wakes the whole camp"),
        State.ApplyContact({A, Contender(1), 2}, Error), ELDCampContactResult::Retaliating);
    TestTrue(TEXT("Both members engage the same recorded attacker body"), Phase(A) == ELDCampBrainPhase::Engaged
        && Phase(B) == ELDCampBrainPhase::Engaged && Sources(B).Num() == 1 && Sources(B)[0] == Contender(1));
    TestTrue(TEXT("The neighboring camp is not chained"), Phase(Neighbor) == ELDCampBrainPhase::Idle && Sources(Neighbor).IsEmpty());
    TestEqual(TEXT("Duplicate contact is idempotent"),
        State.ApplyContact({A, Contender(1), 3}, Error), ELDCampContactResult::Unchanged);
    FLDCombatBodyRef Twin = Contender(1);
    Twin.BodyIdentity = FGuid(42, 0, 0, 0);
    TestEqual(TEXT("Two bodies for one contender life are refused"),
        State.ApplyContact({B, Twin, 3}, Error), ELDCampContactResult::Rejected);
    TestEqual(TEXT("A second attacker is recorded by both"),
        State.ApplyContact({B, Contender(2), 3}, Error), ELDCampContactResult::Retaliating);
    TestEqual(TEXT("Attacker's later life replaces its dead earlier life"),
        State.ApplyContact({A, Contender(1, 2), 4}, Error), ELDCampContactResult::Retaliating);
    TestTrue(TEXT("Only the current life remains blamed"), Sources(A).Num() == 2 && Sources(A).Contains(Contender(1, 2))
        && !Sources(A).Contains(Contender(1)));
    TestEqual(TEXT("A late effect from the dead earlier life is not re-added"),
        State.ApplyContact({A, Contender(1), 5}, Error), ELDCampContactResult::Unchanged);
    for (uint32 Id = 3; Id <= uint32(FLDCampMatchState::MaxHostileSources); ++Id) { State.ApplyContact({A, Contender(Id), 5}, Error); }
    TestEqual(TEXT("The bound covers the full contender roster"), Sources(A).Num(), FLDCampMatchState::MaxHostileSources);
    TestEqual(TEXT("A contender identity beyond the roster exceeds the bound"),
        State.ApplyContact({A, Contender(uint32(FLDCampMatchState::MaxHostileSources) + 1), 6}, Error), ELDCampContactResult::Rejected);
    TestTrue(TEXT("Refused contact is all-or-nothing"), Sources(A).Num() == FLDCampMatchState::MaxHostileSources && Sources(B).Num() == FLDCampMatchState::MaxHostileSources && !Error.IsEmpty());

    bool bBegan = false;
    TestTrue(TEXT("Member A starts returning"), State.ApplyDecision(A, Brain(ELDCampBrainPhase::Returning), bBegan, Error) && bBegan);
    TestEqual(TEXT("Returning member ignores hits while its partner still retaliates"),
        State.ApplyContact({A, Contender(1, 2), 7}, Error), ELDCampContactResult::Unchanged);
    TestTrue(TEXT("Returning never turns back"), Phase(A) == ELDCampBrainPhase::Returning);
    FLDCampResetKey Key;
    TestTrue(TEXT("A resets at home"), State.ReadResetKey(A, Key, Error) && State.CompleteReset(Key, 9, Error));
    TestTrue(TEXT("Reset clears aggro"), Phase(A) == ELDCampBrainPhase::Idle && Sources(A).IsEmpty());
    TestEqual(TEXT("Contacts from before the reset cannot reopen aggro"),
        State.ApplyContact({A, Contender(4), 9}, Error), ELDCampContactResult::Unchanged);
    TestTrue(TEXT("Reset member stays idle"), Phase(A) == ELDCampBrainPhase::Idle && Sources(A).IsEmpty());
    TestEqual(TEXT("A later contact wakes the reset member again"),
        State.ApplyContact({B, Contender(4), 10}, Error), ELDCampContactResult::Retaliating);
    TestTrue(TEXT("Group retaliation after reset"), Phase(A) == ELDCampBrainPhase::Engaged && Sources(A) == TArray<FLDCombatBodyRef>{Contender(4)});

    State.RecordDeath({Match.LedgerMatch, B.Victim}, 11000, Error);
    TestEqual(TEXT("A dead victim body no longer accepts contacts"),
        State.ApplyContact({B, Contender(4), 12}, Error), ELDCampContactResult::StaleVictim);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCampResetTest, "Lockdown.Rules.DemoCamp.ReturnReset",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCampResetTest::RunTest(const FString& Parameters)
{
    using namespace LDCampLifecycleTests;
    FString Error;
    FLDCampMatchState State;
    const FLDMatchContext Match{3, FGuid(9, 9, 9, 9)};
    // Camp 1 is a High camp: without a teambuild affix only its first member spawns and the reserved slot stays empty.
    if (!State.Begin(Match, Roster(*this), Error)
        || !State.CommitSpawn(1, MakeArrayView(Spawned(State, 1).GetData(), 1), 1, Error))
    {
        AddError(Error);
        return false;
    }
    const FLDCombatBodyRef G = State.FindCamp(1)->Members[0].Body;
    auto RestPreservesCycle = [&](double NowSeconds)
    {
        const FLDCampMemberState Before = *State.FindLiving(G);
        State.ForgetTargetsForRest(NowSeconds);
        const FLDCampMemberState* After = State.FindLiving(G);
        return After && After->Body == Before.Body && After->Life == Before.Life
            && After->Brain.Phase == Before.Brain.Phase && !After->Brain.LostTargetSinceSeconds.IsSet()
            && After->HostileSources.IsEmpty() && After->ReturnEpoch == Before.ReturnEpoch
            && After->ResetThroughEpoch == Before.ResetThroughEpoch
            && After->AggroFloorSeconds == FMath::Max(Before.AggroFloorSeconds, NowSeconds);
    };
    bool bBegan = false;
    FLDCampResetKey Key;
    TestFalse(TEXT("Idle cannot jump to Engaged by decision"), State.ApplyDecision(G, Brain(ELDCampBrainPhase::Engaged), bBegan, Error));
    TestFalse(TEXT("Idle has no reset key"), State.ReadResetKey(G, Key, Error));
    State.ApplyContact({G, Contender(1), 2}, Error);
    FLDCampDecision Lost = Brain(ELDCampBrainPhase::Engaged);
    Lost.NextBrain.LostTargetSinceSeconds = 2.5;
    TestTrue(TEXT("Engaged may record loss time"), State.ApplyDecision(G, Lost, bBegan, Error) && !bBegan);
    TestTrue(TEXT("Rest preserves Engaged and its life/epochs while clearing loss time and hostile sources"), RestPreservesCycle(3));
    TestEqual(TEXT("A pre-rest contact cannot restore an Engaged member's targets"),
        State.ApplyContact({G, Contender(1), 2.5}, Error), ELDCampContactResult::StaleEvent);
    TestEqual(TEXT("A contact at the rest floor cannot restore targets"),
        State.ApplyContact({G, Contender(1), 3}, Error), ELDCampContactResult::StaleEvent);
    TestTrue(TEXT("Stale contacts leave the resumed member engaged without targets"),
        State.FindLiving(G)->Brain.Phase == ELDCampBrainPhase::Engaged && State.FindLiving(G)->HostileSources.IsEmpty()
        && !State.FindLiving(G)->Brain.LostTargetSinceSeconds.IsSet());
    TestEqual(TEXT("A fresh contact can be reacquired after rest"),
        State.ApplyContact({G, Contender(1), 3.25}, Error), ELDCampContactResult::Retaliating);
    Lost.NextBrain.LostTargetSinceSeconds = 3.5;
    TestTrue(TEXT("Resumed Engaged may begin a fresh loss grace"), State.ApplyDecision(G, Lost, bBegan, Error) && !bBegan
        && State.FindLiving(G)->Brain.LostTargetSinceSeconds.IsSet()
        && State.FindLiving(G)->Brain.LostTargetSinceSeconds.GetValue() == 3.5);
    TestFalse(TEXT("Engaged cannot drop to Idle without a reset"), State.ApplyDecision(G, Brain(ELDCampBrainPhase::Idle), bBegan, Error));
    FLDCampDecision BadReturn = Brain(ELDCampBrainPhase::Returning);
    BadReturn.NextBrain.LostTargetSinceSeconds = 2.5;
    TestFalse(TEXT("Returning carries no loss history"), State.ApplyDecision(G, BadReturn, bBegan, Error));
    TestTrue(TEXT("Leash or grace begins return epoch one"), State.ApplyDecision(G, Brain(ELDCampBrainPhase::Returning), bBegan, Error)
        && bBegan && State.FindLiving(G)->ReturnEpoch == 1);
    TestTrue(TEXT("Reset key binds match, full life and epoch"), State.ReadResetKey(G, Key, Error)
        && Key.LedgerMatch == Match.LedgerMatch && Key.Victim == G.Victim && Key.ReturnEpoch == 1);
    TestTrue(TEXT("Rest preserves Returning and its life/epochs while clearing hostile sources"), RestPreservesCycle(3.75));
    FLDCampResetKey ResumedKey;
    TestTrue(TEXT("Rest retains the current return's reset key"), State.ReadResetKey(G, ResumedKey, Error) && ResumedKey == Key);
    TestTrue(TEXT("Resumed return keeps the epoch"), State.ApplyDecision(G, Brain(ELDCampBrainPhase::Returning), bBegan, Error)
        && !bBegan && State.FindLiving(G)->ReturnEpoch == 1);
    TestEqual(TEXT("Returning still ignores fresh contacts after rest"),
        int32(State.ApplyContact({G, Contender(2), 3.875}, Error)), int32(ELDCampContactResult::StaleEvent));
    TestFalse(TEXT("Returning cannot turn back to Engaged"), State.ApplyDecision(G, Brain(ELDCampBrainPhase::Engaged), bBegan, Error));
    FLDCampResetKey Wrong = Key;
    Wrong.ReturnEpoch = 2;
    TestFalse(TEXT("Future epoch cannot reset"), State.CompleteReset(Wrong, 4, Error));
    Wrong = Key;
    Wrong.Victim.Life = 2;
    TestFalse(TEXT("Another life cannot reset"), State.CompleteReset(Wrong, 4, Error));
    TestFalse(TEXT("Reset cannot predate the current spawn"), State.CompleteReset(Key, .5, Error));
    TestTrue(TEXT("Arrived member resets"), State.CompleteReset(Key, 4, Error));
    const FLDCampMemberState* Member = State.FindLiving(G);
    TestTrue(TEXT("Reset returns to idle without a new life or body"), Member && Member->Brain.Phase == ELDCampBrainPhase::Idle
        && Member->Life == 1 && Member->Body == G && Member->ResetThroughEpoch == 1 && Member->HostileSources.IsEmpty());
    TestFalse(TEXT("A replayed reset key cannot apply twice"), State.CompleteReset(Key, 5, Error));
    TestTrue(TEXT("Rest preserves Idle and its completed return/reset epochs"), RestPreservesCycle(5));
    TestTrue(TEXT("Forgetting targets never lowers the hostile-event floor"), RestPreservesCycle(4.5));
    TestEqual(TEXT("A pre-rest contact cannot wake the idle member"),
        State.ApplyContact({G, Contender(2), 4.5}, Error), ELDCampContactResult::StaleEvent);
    TestEqual(TEXT("A contact at the rest floor cannot wake the idle member"),
        State.ApplyContact({G, Contender(2), 5}, Error), ELDCampContactResult::StaleEvent);
    TestTrue(TEXT("Stale contacts leave the idle member without hostile sources"),
        State.FindLiving(G)->Brain.Phase == ELDCampBrainPhase::Idle && State.FindLiving(G)->HostileSources.IsEmpty());
    TestEqual(TEXT("A later contact wakes the idle member normally"),
        State.ApplyContact({G, Contender(2), 6}, Error), ELDCampContactResult::Retaliating);
    TestTrue(TEXT("Next encounter returns with a new epoch"), State.ApplyDecision(G, Brain(ELDCampBrainPhase::Returning), bBegan, Error)
        && bBegan && State.FindLiving(G)->ReturnEpoch == 2);
    TestFalse(TEXT("An old key cannot reset the new return"), State.CompleteReset(Key, 7, Error));
    TestEqual(TEXT("Death while returning is an ordinary single death"),
        int32(State.RecordDeath({Match.LedgerMatch, G.Victim}, 8000, Error)), int32(ELDCampDeathResult::CampCleared));
    FLDCampResetKey Current;
    Current = {Match.LedgerMatch, G.Victim, 2};
    TestFalse(TEXT("A dead member cannot be reset"), State.CompleteReset(Current, 9, Error));
    uint64 Sequence = 0;
    TestFalse(TEXT("A dead member issues no action sequence"), State.NextDirectSequence(G, Sequence, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCampObservedFactsTest, "Lockdown.Rules.DemoCamp.ObservedFacts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCampObservedFactsTest::RunTest(const FString& Parameters)
{
    using namespace LDCampLifecycleTests;
    FString Error;
    FLDCampMatchState State;
    if (!State.Begin({3, FGuid(9, 9, 9, 9)}, Roster(*this), Error) || !State.CommitSpawn(0, Spawned(State, 0), 1, Error))
    {
        AddError(Error);
        return false;
    }
    const FLDCombatBodyRef A = State.FindCamp(0)->Members[0].Body;
    FLDObservedPublicFacts Facts;
    Facts.Statuses.Add({uint8(ELDDemoStatusId::Root), 1, 2500});
    TestTrue(TEXT("Idle member publishes identity only"), State.AppendObservedFacts(A, Facts, Error)
        && Facts.CreatureId == uint8(ELDDemoMonsterId::MonsterScavenger) && Facts.Statuses.Num() == 1);
    bool bBegan = false;
    State.ApplyContact({A, Contender(1), 2}, Error);
    State.ApplyDecision(A, Brain(ELDCampBrainPhase::Returning), bBegan, Error);
    FLDObservedPublicFacts Returning;
    Returning.Statuses.Add({uint8(ELDDemoStatusId::Root), 1, 2500});
    TestTrue(TEXT("Returning adds the untimed single-stack cue and keeps control state"), State.AppendObservedFacts(A, Returning, Error)
        && Returning.Statuses.Num() == 2 && Returning.Statuses[1].StatusId == uint8(ELDDemoStatusId::CampReturning)
        && Returning.Statuses[1].Stacks == 1 && Returning.Statuses[1].ExpiresAtServerMs == 0);
    TestFalse(TEXT("A second producer of the cue is refused"), State.AppendObservedFacts(A, Returning, Error));
    FLDObservedPublicFacts Conflict;
    Conflict.CreatureId = uint8(ELDDemoMonsterId::MonsterGuardian);
    TestFalse(TEXT("Conflicting creature identity is refused"), State.AppendObservedFacts(A, Conflict, Error));
    FLDObservedPublicFacts Full;
    for (int32 I = 0; I < LDObservation::MaxStatuses; ++I) { Full.Statuses.Add({uint8(ELDDemoStatusId::Shield), 1, 0}); }
    TestFalse(TEXT("The cue never overflows the status bound"), State.AppendObservedFacts(A, Full, Error));
    FLDCampResetKey Key;
    State.ReadResetKey(A, Key, Error);
    State.CompleteReset(Key, 3, Error);
    FLDObservedPublicFacts After;
    TestTrue(TEXT("Leaving Returning withdraws the cue"), State.AppendObservedFacts(A, After, Error) && After.Statuses.IsEmpty());
    State.RecordDeath({FGuid(9, 9, 9, 9), A.Victim}, 4000, Error);
    FLDObservedPublicFacts Dead;
    TestFalse(TEXT("A dead member has no observed facts"), State.AppendObservedFacts(A, Dead, Error));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCampSpeciesTest,"Lockdown.Rules.DemoCamp.Species",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDCampSpeciesTest::RunTest(const FString& Parameters)
{
    using namespace LDCampLifecycleTests;
    auto Fixture=MakeFixture();
    for(int32 I=0;I<2;++I)
    {auto M=Fixture.Content.Monsters[0];M.Id=FString::Printf(TEXT("monster_variant_%d"),I);M.NativeId=uint8(5+I);Fixture.Content.Monsters.Add(M);}
    {auto M=Fixture.Content.Monsters[1];M.Id=TEXT("monster_variant_high");M.NativeId=uint8(7);Fixture.Content.Monsters.Add(M);}
    FLDCampRoster Roster;FString Error;
    if(!TestTrue(TEXT("A common tier pool projects into each fixed camp"),LDCamp::BuildRoster(Fixture.Content,Fixture.World,Roster,Error))){AddError(Error);return false;}
    TestTrue(TEXT("A default camp has only its own tier pool"),Roster.Camps[0].Pools.Num()==1 && Roster.Camps[0].Pools[0].Species.Num()==3
        && Roster.Camps[1].Pools.Num()==1 && Roster.Camps[1].Pools[0].Species.Num()==2);
    FLDMatchContext Match;Match.Generation=31;Match.LedgerMatch=FGuid(31,32,33,34);
    FLDCampMatchState State;
    if(!TestTrue(TEXT("Begin private match"),State.Begin(Match,MakeShared<const FLDCampRoster>(MoveTemp(Roster)),Error))){return false;}
    const auto Public=State.BuildPublicViews();
    TArray<FName> Choice;
    TestFalse(TEXT("Outside-tier draw is rejected"),State.SelectSpecies(0,0,{3},Choice,Error));
    TestFalse(TEXT("A draw needs one choice per pool"),State.SelectSpecies(0,0,{0,0},Choice,Error));
    TestTrue(TEXT("Third species can be selected"),State.SelectSpecies(0,0,{2},Choice,Error));
    const TArray<FName> Selected=Choice;
    TestTrue(TEXT("A blocked placement retry can reuse its selection"),State.SelectSpecies(0,0,{0},Choice,Error));
    TestTrue(TEXT("A retry never rerolls"),Choice==Selected);
    auto Bodies=Spawned(State,0);
    TestTrue(TEXT("Commit the selected whole group"),State.CommitSpawn(0,Bodies,1.,Error));
    TestEqual(TEXT("Selected creature id belongs to the third species"),State.FindCamp(0)->CreatureIds[0],uint8(6));
    TestEqual(TEXT("The public tier representative does not reveal the random species"),State.BuildPublicViews()[0].MonsterId,Public[0].MonsterId);
    TestFalse(TEXT("A living or partly cleared camp cannot reroll"),State.SelectSpecies(0,0,{1},Choice,Error));
    TestEqual(TEXT("Only the first member dies"),State.RecordDeath({Match.LedgerMatch,Bodies[0].Victim},2000,Error),ELDCampDeathResult::MemberDead);
    TestFalse(TEXT("A surviving member still pins the species"),State.SelectSpecies(0,0,{1},Choice,Error));
    TestEqual(TEXT("The last member clears the camp"),State.RecordDeath({Match.LedgerMatch,Bodies[1].Victim},2100,Error),ELDCampDeathResult::CampCleared);
    TestFalse(TEXT("A cleared camp cannot reroll during the segment"),State.SelectSpecies(0,0,{1},Choice,Error));
    State.QueueFieldReset(0);
    TestTrue(TEXT("A new generation can choose another species"),State.SelectSpecies(0,0,{1},Choice,Error));
    auto Fresh=Spawned(State,0,9);
    TestTrue(TEXT("New bodies commit under the next selected species"),State.CommitSpawn(0,Fresh,43.,Error));
    TestEqual(TEXT("New generation uses the second species"),State.FindCamp(0)->CreatureIds[0],uint8(5));
    TestEqual(TEXT("A delayed death cannot clear a new generation"),State.RecordDeath({Match.LedgerMatch,Bodies[0].Victim},44000,Error),ELDCampDeathResult::Duplicate);
    State.End();TestFalse(TEXT("Old match cannot select after end"),State.SelectSpecies(0,0,{0},Choice,Error));

    // A saved authored group draws one species per tier its members name; same-tier members always match.
    Fixture.World.bSceneLayout=true;
    auto Mixed=Fixture.World.Anchors[0];
    Mixed.PrototypeId=Mixed.Id;Mixed.Id=TEXT("l23");
    Mixed.Members.SetNum(3);
    const TCHAR* Prototypes[]={TEXT("l1"),TEXT("h1"),TEXT("l1")};
    for(int32 Slot=0;Slot<3;++Slot)
    {
        Mixed.Members[Slot].Id=FString::Printf(TEXT("l23_%d"),Slot);
        Mixed.Members[Slot].PositionCm=Point(2473+75*Slot,-803);
        Mixed.Members[Slot].PrototypeId=Prototypes[Slot];
    }
    Fixture.World.Anchors.Add(Mixed);
    FLDCampRoster Authored;
    if(!TestTrue(TEXT("An authored mixed-tier camp compiles"),LDCamp::BuildRoster(Fixture.Content,Fixture.World,Authored,Error))){AddError(Error);return false;}
    const int32 Camp=Authored.FindCamp(TEXT("l23"));
    if(!TestTrue(TEXT("The mixed camp has a Low and a High pool"),Camp!=INDEX_NONE && Authored.Camps[Camp].Pools.Num()==2
        && Authored.Camps[Camp].Pools[0].Tier==ELDDemoCampTier::Low && Authored.Camps[Camp].Pools[1].Tier==ELDDemoCampTier::High)){return false;}
    const FLDCampSpec Spec=Authored.Camps[Camp];
    FLDCampMatchState Scene;
    if(!TestTrue(TEXT("Begin authored match"),Scene.Begin(Match,MakeShared<const FLDCampRoster>(MoveTemp(Authored)),Error))){return false;}
    TestTrue(TEXT("Each tier pool draws independently"),Scene.SelectSpecies(Camp,0,{2,1},Choice,Error)
        && Choice==TArray<FName>({TEXT("monster_variant_1"),TEXT("monster_variant_high")}));
    TestTrue(TEXT("Same-tier members share their pool's draw and the other tier wears its own"),
        Spec.MemberSpecies(0,Choice)==TEXT("monster_variant_1") && Spec.MemberSpecies(1,Choice)==TEXT("monster_variant_high")
        && Spec.MemberSpecies(2,Choice)==TEXT("monster_variant_1"));
    auto Group=Spawned(Scene,Camp);
    if(!TestTrue(TEXT("Commit the authored group"),Scene.CommitSpawn(Camp,Group,1.,Error))){AddError(Error);return false;}
    const uint8 Expected[]={6,7,6};
    for(int32 Slot=0;Slot<3;++Slot)
    {
        FLDObservedPublicFacts Facts;
        TestTrue(FString::Printf(TEXT("Authored slot %d is observed as its tier's drawn species"),Slot),
            Scene.AppendObservedFacts(Group[Slot],Facts,Error) && Facts.CreatureId==Expected[Slot]);
    }
    return true;
}

// App Spec §5 tier opening (Review1-C 错峰解锁): Upper camps first stand in F2, Elite and Ancient camps in F3; before that their anchors stand in
// as a lower tier (camp rebalance v2, LDCampGrowth::StandInTier): an Upper anchor as a full Low camp, an Elite or Ancient anchor
// as a full Mid camp (a species drawn from that tier, its member count on the anchor's homes, no teambuild slot).
// A whole-group life stands as the lineup of the segment its draw was made in.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCampTierOpeningTest, "Lockdown.Rules.DemoCamp.TierOpening",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCampTierOpeningTest::RunTest(const FString& Parameters)
{
    using namespace LDCampLifecycleTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    bool bGood = TestTrue(TEXT("Upper camps open in F2, Elite and Ancient camps in F3"), Content.Parameters.CampUpperOpenSegment == 2
        && Content.Parameters.CampEliteOpenSegment == 3 && Content.Parameters.CampAncientOpenSegment == 3);
    bGood &= TestTrue(TEXT("Upper stands in as Low, Elite and Ancient as Mid, every other tier as itself"),
        LDCampGrowth::StandInTier(ELDDemoCampTier::Upper) == ELDDemoCampTier::Low
        && LDCampGrowth::StandInTier(ELDDemoCampTier::Elite) == ELDDemoCampTier::Mid
        && LDCampGrowth::StandInTier(ELDDemoCampTier::Ancient) == ELDDemoCampTier::Mid
        && LDCampGrowth::StandInTier(ELDDemoCampTier::High) == ELDDemoCampTier::High);
    FLDCampRoster Roster;
    FString Error;
    if (!TestTrue(TEXT("The approved camps compile: ") + Error, LDCamp::BuildRoster(Content, ApprovedCampRow(Content), Roster, Error))) { return false; }
    const int32 EliteCamp = Roster.FindCamp(TEXT("e01")), AncientCamp = Roster.FindCamp(TEXT("h09")), HighCamp = Roster.FindCamp(TEXT("h05"));
    const int32 UpperCamp = Roster.FindCamp(TEXT("h01")), MidCamp = Roster.FindCamp(TEXT("l21"));
    const auto FirstOf = [&Content](ELDDemoCampTier Tier)
    { return Content.Monsters.FindByPredicate([Tier](const FLDDemoMonsterDefinition& M) { return M.Tier == Tier; }); };
    const FLDDemoMonsterDefinition* Low = FirstOf(ELDDemoCampTier::Low);
    const FLDDemoMonsterDefinition* Mid = FirstOf(ELDDemoCampTier::Mid);
    if (!TestTrue(TEXT("The approved roster has Elite, Ancient, Upper, High and Mid anchors and a lineup per timed segment"),
        EliteCamp != INDEX_NONE && AncientCamp != INDEX_NONE && HighCamp != INDEX_NONE && UpperCamp != INDEX_NONE && MidCamp != INDEX_NONE
        && Low && Mid && Roster.Segments.Num() == 3 && Roster.Camps[EliteCamp].Tier == ELDDemoCampTier::Elite
        && Roster.Camps[AncientCamp].Tier == ELDDemoCampTier::Ancient && Roster.Camps[HighCamp].Tier == ELDDemoCampTier::High
        && Roster.Camps[UpperCamp].Tier == ELDDemoCampTier::Upper && Roster.Camps[MidCamp].Tier == ELDDemoCampTier::Mid)) { return false; }
    // A stand-in is a full camp of the stand-in tier on the anchor's own homes, without a teambuild slot (Low and Mid carry none).
    const auto StandsAs = [&Roster](const FLDCampSpec& Spec, int32 Camp, const FLDDemoMonsterDefinition& Lead)
    {
        const FLDCampSpec& Own = Roster.Camps[Camp];
        return Spec.CampId == Own.CampId && Spec.AnchorCm == Own.AnchorCm && Spec.Tier == Lead.Tier
            && Spec.MonsterId == FName(*Lead.Id) && Spec.Pools.Num() == 1 && Spec.Pools[0].Tier == Lead.Tier
            && Spec.Pools[0].Species.Num() == 3 && Spec.Members.Num() == Lead.CountPerCamp && !Spec.Members.Last().bTeambuild
            && Spec.TeambuildMonsterId.IsNone() && Spec.Members[0].HomeCm == Own.Members[0].HomeCm;
    };
    const auto StandsOwn = [&Roster](int32 Camp, uint8 Segment)
    {
        const FLDCampSpec& Spec = Roster.Lineup(Camp, Segment);
        const FLDCampSpec& Own = Roster.Camps[Camp];
        return Spec.Tier == Own.Tier && Spec.MonsterId == Own.MonsterId && Spec.Members.Num() == Own.Members.Num()
            && Spec.TeambuildMonsterId == Own.TeambuildMonsterId;
    };
    bGood &= TestTrue(TEXT("F1: Upper anchors stand as Low camps, Elite and Ancient anchors as Mid camps, the rest as themselves"),
        StandsAs(Roster.Lineup(UpperCamp, 0), UpperCamp, *Low) && StandsAs(Roster.Lineup(EliteCamp, 0), EliteCamp, *Mid)
        && StandsAs(Roster.Lineup(AncientCamp, 0), AncientCamp, *Mid) && StandsOwn(HighCamp, 0) && StandsOwn(MidCamp, 0));
    bGood &= TestTrue(TEXT("F2: the Upper tier opens while the Elite and Ancient anchors still stand as Mid"),
        StandsOwn(UpperCamp, 1) && StandsAs(Roster.Lineup(EliteCamp, 1), EliteCamp, *Mid)
        && StandsAs(Roster.Lineup(AncientCamp, 1), AncientCamp, *Mid));
    // A Mid camp reserves no teambuild slot and places its pair on the first two of its anchor's homes; an open Upper camp's
    // teambuild member follows its own draw.
    bGood &= TestTrue(TEXT("Mid camps carry no teambuild slot; Upper camps take theirs from their own draw"),
        Roster.Camps[MidCamp].Members.Num() == 2 && !Roster.Camps[MidCamp].Members.Last().bTeambuild
        && Roster.Camps[UpperCamp].Members.Last().bTeambuild && Roster.Camps[UpperCamp].TeambuildMonsterId.IsNone()
        && Roster.Camps[UpperCamp].Pools[0].Species.Num() == 3);
    bool bAllOwn = true;
    for (int32 Camp = 0; Camp < Roster.Camps.Num(); ++Camp) { bAllOwn &= StandsOwn(Camp, 2); }
    bGood &= TestTrue(TEXT("F3: every camp stands as its own tier"), bAllOwn);
    bGood &= TestEqual(TEXT("A gated camp keeps member identities for either lineup"), Roster.SlotCount(EliteCamp),
        FMath::Max(Roster.Camps[EliteCamp].Members.Num(), int32(Mid->CountPerCamp)));

    // The match: an F1 life of the Elite anchor is a Mid group; the F3 field reset draws it as Elite.
    FLDMatchContext Match;
    Match.Generation = 41;
    Match.LedgerMatch = FGuid(41, 42, 43, 44);
    FLDCampMatchState State;
    if (!TestTrue(TEXT("Match begins"), State.Begin(Match, MakeShared<const FLDCampRoster>(Roster), Error))) { return false; }
    TArray<FName> Choice;
    bGood &= TestTrue(TEXT("An F1 draw of the Elite anchor comes from the Mid tier"), State.SelectSpecies(EliteCamp, 0, {1}, Choice, Error)
        && State.Lineup(EliteCamp).Tier == ELDDemoCampTier::Mid && Roster.Lineup(EliteCamp, 0).Pools[0].Species.Contains(Choice[0]));
    TArray<FLDCombatBodyRef> Mids;
    for (int32 Slot = 0; Slot < Mid->CountPerCamp; ++Slot) { Mids.Add(Body(State.FindCamp(EliteCamp)->Members[Slot].EntityId, 1)); }
    FLDObservedPublicFacts Facts;
    bGood &= TestTrue(TEXT("The Mid members commit and are observed as the drawn Mid species: ") + Error,
        State.CommitSpawn(EliteCamp, Mids, 1., Error) && State.AppendObservedFacts(Mids.Last(), Facts, Error)
        && Facts.CreatureId == State.FindCamp(EliteCamp)->CreatureIds[0] && State.BuildPublicViews()[EliteCamp].Tier == ELDDemoCampTier::Mid);
    State.QueueFieldReset(EliteCamp);
    bGood &= TestTrue(TEXT("The F3 draw stands the anchor as Elite"), State.SelectSpecies(EliteCamp, 2, {0}, Choice, Error)
        && State.Lineup(EliteCamp).Tier == ELDDemoCampTier::Elite && Roster.Camps[EliteCamp].Pools[0].Species.Contains(Choice[0]));
    const TArray<FLDCombatBodyRef> Elites = {Body(State.FindCamp(EliteCamp)->Members[0].EntityId, 2)};
    bGood &= TestTrue(TEXT("The Elite member takes the next life of the first slot; the Mid stand-in's extra slot stays empty: ") + Error,
        State.CommitSpawn(EliteCamp, Elites, 200., Error) && !State.FindCamp(EliteCamp)->Members[1].bAlive
        && State.BuildPublicViews()[EliteCamp].Tier == ELDDemoCampTier::Elite);
    return bGood;
}

// App Spec §8 effects test field: one monster dummy per approved camp species in a readable grid beside the host's start,
// only in the test field, and a cleared dummy stands again after the test dummies' wait.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCampTestFieldRosterTest, "Lockdown.Rules.DemoCamp.TestFieldDummies",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCampTestFieldRosterTest::RunTest(const FString& Parameters)
{
    using namespace LDCampLifecycleTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    FLDDemoWorldGeometry World = ApprovedCampRow(Content);
    FLDDemoWorldAnchor Start;
    Start.Id = LDCamp::TestFieldOriginAnchor; Start.Kind = ELDDemoWorldAnchorKind::Spawn; Start.SurfaceId = TEXT("vfx_floor");
    Start.PositionCm = Point(-3650, 36600);
    World.Anchors.Add(Start);
    FString Error;
    FLDCampRoster Field, Test;
    if (!TestTrue(TEXT("The ordinary roster compiles: ") + Error, LDCamp::BuildMatchRoster(Content, World, false, Field, Error))
        || !TestTrue(TEXT("The test field roster compiles: ") + Error, LDCamp::BuildMatchRoster(Content, World, true, Test, Error)))
    { return false; }
    bool bGood = TestTrue(TEXT("An ordinary match stands the approved camps and no test dummy"), Field.Camps.Num() == Content.Camps.Num()
        && !Field.Camps.ContainsByPredicate([](const FLDCampSpec& Spec) { return Spec.CampId.ToString().StartsWith(TEXT("vfx_")); }));
    const int32 Species = Content.Monsters.FilterByPredicate([](const FLDDemoMonsterDefinition& M) { return M.Tier != ELDDemoCampTier::Boss; }).Num();
    bGood &= TestTrue(TEXT("The approved content has eighteen camp species"), Species == 18);
    bGood &= TestTrue(TEXT("The test field stands one camp per camp species and no field segment lineups"),
        Test.Camps.Num() == Species && Test.Segments.IsEmpty());
    const ELDDemoCampTier Order[] = {ELDDemoCampTier::Low, ELDDemoCampTier::Mid, ELDDemoCampTier::High, ELDDemoCampTier::Upper,
        ELDDemoCampTier::Elite, ELDDemoCampTier::Ancient};
    TSet<FName> Seen;
    bool bShape = true, bGrid = true;
    for (const FLDCampSpec& Spec : Test.Camps)
    {
        const FLDDemoMonsterDefinition* Monster = Content.Monsters.FindByPredicate(
            [&Spec](const FLDDemoMonsterDefinition& M) { return FName(*M.Id) == Spec.MonsterId; });
        const FLDDemoCampPlacement* Placement = Content.Camps.FindByPredicate(
            [&Spec](const FLDDemoCampPlacement& Row) { return FName(*Row.AnchorId) == Spec.DefinitionId; });
        Seen.Add(Spec.MonsterId);
        // A single member of exactly its species at its anchor: no teambuild slot, so a whole clear is one death.
        bShape &= Monster && Placement && Monster->Tier == Spec.Tier && Spec.CreatureId == Monster->NativeId
            && Spec.SurfaceId == TEXT("vfx_floor") && Spec.Members.Num() == 1 && !Spec.Members[0].bTeambuild
            && Spec.Members[0].HomeCm == Spec.AnchorCm && Spec.Members[0].DefinitionId == Spec.DefinitionId
            && Spec.Pools.Num() == 1 && Spec.Pools[0].Species == TArray<FName>{Spec.MonsterId}
            && Spec.MemberSpecies(0, {Spec.MonsterId}) == Spec.MonsterId && Test.SlotCount(Test.FindCamp(Spec.CampId)) == 1;
        // A column per tier from Low to Ancient beside the host's start, three species rows centred on it.
        int32 TierIndex = INDEX_NONE;
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Order); ++Index) { if (Order[Index] == Spec.Tier) { TierIndex = Index; } }
        bGrid &= TierIndex != INDEX_NONE
            && FMath::IsNearlyEqual(Spec.AnchorCm.X, -3650. + LDCamp::TestFieldFirstColumnCm + TierIndex * LDCamp::TestFieldColumnSpacingCm)
            && FMath::Abs(Spec.AnchorCm.Y - 36600.) <= LDCamp::TestFieldRowSpacingCm;
    }
    bGood &= TestTrue(TEXT("Every dummy is a single member of its own species and tier with an approved decision row"), bShape);
    bGood &= TestTrue(TEXT("Every camp species has exactly one dummy"), Seen.Num() == Species);
    bGood &= TestTrue(TEXT("The dummies stand in a tier-by-column grid beside the host's start"), bGrid);
    bool bApart = true;
    for (int32 A = 0; A < Test.Camps.Num(); ++A)
    {
        for (int32 B = A + 1; B < Test.Camps.Num(); ++B)
        { bApart &= FVector::Dist2D(Test.Camps[A].AnchorCm, Test.Camps[B].AnchorCm) >= LDCamp::TestFieldColumnSpacingCm; }
    }
    bGood &= TestTrue(TEXT("Neighbouring dummies stand at least a column apart"), bApart);
    World.Anchors.Pop();
    FLDCampRoster Missing;
    bGood &= TestFalse(TEXT("The test field roster needs the host's start"), LDCamp::BuildMatchRoster(Content, World, true, Missing, Error));

    FLDCampMatchState State;
    const FLDMatchContext Match{5, FGuid(5, 5, 5, 5)};
    if (!TestTrue(TEXT("A test field match begins"), State.Begin(Match, MakeShared<const FLDCampRoster>(Test), Error))) { return false; }
    TArray<FName> Draw;
    bGood &= TestTrue(TEXT("The single-species pool draws its species"), State.SelectSpecies(0, 0, {0}, Draw, Error) && Draw == TArray<FName>{Test.Camps[0].MonsterId});
    bGood &= TestFalse(TEXT("An unspawned dummy schedules no refresh"), State.ScheduleRefresh(0, 3000));
    TArray<FLDCombatBodyRef> First = Spawned(State, 0);
    bGood &= TestTrue(TEXT("The dummy stands"), State.CommitSpawn(0, First, 0, Error));
    bGood &= TestFalse(TEXT("A living dummy schedules no refresh"), State.ScheduleRefresh(0, 3000));
    bGood &= TestEqual(TEXT("Its single death clears it"), State.RecordDeath({Match.LedgerMatch, First[0].Victim}, 10000, Error),
        ELDCampDeathResult::CampCleared);
    bGood &= TestFalse(TEXT("A refresh before the clear is refused"), State.ScheduleRefresh(0, 9999));
    const int64 Due = 10000 + ALDVFXTestGameMode::DummyRespawnWaitMs;
    bGood &= TestTrue(TEXT("The cleared dummy waits the test dummies' respawn"), State.ScheduleRefresh(0, Due)
        && !State.IsRespawnDue(0, Due - 1) && State.IsRespawnDue(0, Due) && State.NextRespawnDueMs() == Due);
    bGood &= TestFalse(TEXT("A waiting dummy is not scheduled twice"), State.ScheduleRefresh(0, Due + 1));
    bGood &= TestTrue(TEXT("It stands again as its next life of the same species"), State.SelectSpecies(0, 0, {0}, Draw, Error)
        && State.CommitSpawn(0, Spawned(State, 0), 13., Error) && State.FindCamp(0)->Members[0].Life == 2
        && State.FindCamp(0)->SelectedSpecies == TArray<FName>{Test.Camps[0].MonsterId} && !State.FindCamp(0)->bRespawnPending);
    return bGood;
}

namespace LDCampLifecycleTests
{
// Drives one transition of Costs.Num() units (each costing its seconds) from frame Start with three authority steps per
// frame; returns the frame its barrier opens (MAX_uint64 when it never does) and the frame each unit ran on.
uint64 DriveTransition(const TArray<double>& Costs, uint64 Start, TArray<uint64>& RanOn, bool& bReleasedEarly)
{
    FLDCampTransitionSlices Slices;
    Slices.Begin(Costs.Num(), Start);
    RanOn.Reset();
    bReleasedEarly = false;
    for (uint64 Frame = Start; Frame <= Start + uint64(Costs.Num()) + 4; ++Frame)
    {
        for (int32 Step = 0; Step < 3; ++Step)
        {
            while (Slices.MayRun(Frame))
            {
                RanOn.Add(Frame);
                Slices.Ran(Frame, Costs[Slices.NextUnit()]);
            }
            if (Slices.MayRelease(Frame))
            {
                bReleasedEarly = RanOn.Num() != Costs.Num() || !Slices.IsDone();
                return Frame;
            }
        }
    }
    return MAX_uint64;
}
}

// P3-F: a rest transition's camp work runs in roster order across frames within the per-frame budget, makes progress on
// every frame after its start, and opens its barrier (the release of every group together) only on a frame after the last
// unit: N units finish within N frames and release on the next.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCampTransitionSlicesTest, "Lockdown.Rules.DemoCamp.TransitionSlices",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCampTransitionSlicesTest::RunTest(const FString& Parameters)
{
    using namespace LDCampLifecycleTests;
    constexpr uint64 Start = 100;
    TArray<uint64> RanOn;
    bool bEarly = false;
    TArray<double> Heavy;
    Heavy.Init(.010, 32);
    uint64 Release = DriveTransition(Heavy, Start, RanOn, bEarly);
    bool bOneEach = RanOn.Num() == Heavy.Num();
    for (int32 Unit = 0; bOneEach && Unit < RanOn.Num(); ++Unit) { bOneEach = RanOn[Unit] == Start + 1 + Unit; }
    bool bGood = TestTrue(TEXT("Units over the budget still progress one per frame, none on the boundary's own frame"), bOneEach);
    bGood &= TestTrue(TEXT("The barrier opens on the frame after the last of N heavy units (N + 1 frames after the start)"),
        !bEarly && Release == Start + Heavy.Num() + 1);

    TArray<double> Light;
    Light.Init(.0015, 64);
    Release = DriveTransition(Light, Start, RanOn, bEarly);
    bool bBudgeted = RanOn.Num() == Light.Num();
    for (int32 Unit = 0; bBudgeted && Unit < RanOn.Num(); ++Unit) { bBudgeted = RanOn[Unit] == Start + 1 + Unit / 3; }
    bGood &= TestTrue(TEXT("Light units share a frame until its measured cost reaches the budget, even across its steps"), bBudgeted);
    bGood &= TestTrue(TEXT("Light units release well inside N frames"), !bEarly && Release == Start + 1 + (Light.Num() + 2) / 3);

    TArray<double> Mixed;
    for (int32 Unit = 0; Unit < 96; ++Unit) { Mixed.Add(Unit % 7 == 0 ? .020 : (Unit % 3 == 0 ? .003 : .0001)); }
    Release = DriveTransition(Mixed, Start, RanOn, bEarly);
    bool bOrdered = RanOn.Num() == Mixed.Num() && RanOn[0] > Start;
    for (int32 Unit = 1; bOrdered && Unit < RanOn.Num(); ++Unit) { bOrdered = RanOn[Unit] >= RanOn[Unit - 1]; }
    bGood &= TestTrue(TEXT("Every unit runs exactly once, in order"), bOrdered);
    bGood &= TestTrue(TEXT("Nothing is released before every unit ran, and never on a frame that ran one"),
        !bEarly && Release != MAX_uint64 && Release > RanOn.Last() && Release <= Start + Mixed.Num() + 1);

    Release = DriveTransition({}, Start, RanOn, bEarly);
    bGood &= TestTrue(TEXT("An empty transition still releases on the next frame, never on its own"),
        RanOn.IsEmpty() && !bEarly && Release == Start + 1);

    FLDCampTransitionSlices Slices;
    bGood &= TestFalse(TEXT("No transition runs or releases before it begins"), Slices.IsActive() || Slices.MayRun(Start)
        || Slices.MayRelease(Start));
    Slices.Begin(2, Start);
    Slices.End();
    bGood &= TestFalse(TEXT("An ended transition neither runs nor releases"), Slices.IsActive() || Slices.MayRun(Start + 1)
        || Slices.MayRelease(Start + 1));
    // P4 A5: a barrier held for a blocked group counts its wait from the first release frame and expires only at the bound.
    Slices.Begin(1, Start);
    bGood &= TestFalse(TEXT("A transition with work left never counts a hold"), Slices.HoldExpired(Start + 500)
        || Slices.HeldFrames(Start + 500) != 0);
    Slices.Ran(Start + 1, 0);
    const uint64 FirstRelease = Start + 2;
    bGood &= TestTrue(TEXT("The hold starts at zero on the first release frame"), Slices.MayRelease(FirstRelease)
        && Slices.HeldFrames(FirstRelease) == 0 && !Slices.HoldExpired(FirstRelease));
    bGood &= TestFalse(TEXT("One frame short of the bound the barrier still holds"),
        Slices.HoldExpired(FirstRelease + FLDCampTransitionSlices::MaxBarrierHoldFrames - 1));
    bGood &= TestTrue(TEXT("At the bound the hold expires"),
        Slices.HoldExpired(FirstRelease + FLDCampTransitionSlices::MaxBarrierHoldFrames)
        && Slices.HeldFrames(FirstRelease + FLDCampTransitionSlices::MaxBarrierHoldFrames)
            == FLDCampTransitionSlices::MaxBarrierHoldFrames);
    return bGood;
}

#endif
