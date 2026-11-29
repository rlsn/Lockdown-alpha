#include "Development/LDProgressionRules.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/AllOf.h"
#include "Algo/Count.h"
#include "Character/LDCharacter.h"
#include "Combat/LDCombatSourceRules.h"
#include "Development/LDBreakoutPresets.h"
#include "Combat/LDCombatDirector.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDevGrowthFixture.h"
#include "Development/LDDevTestProtocol.h"
#include "Development/LDDevelopmentDirector.h"
#include "Development/LDGrowthDirector.h"
#include "Development/LDGrowthProtocol.h"
#include "Development/LDGrowthRequests.h"
#include "Development/LDSkillGrowth.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDPlayerController.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "UObject/Class.h"
#include "LDTestApprovedFixture.h"
#include "UObject/UnrealType.h"
#include "Vision/LDViewTypes.h"
#include "Framework/LDPacingTypes.h"

namespace
{
bool GrowthTestReason(FAutomationTestBase& Test, const FString& What, ELDGrowthReason Actual, ELDGrowthReason Expected)
{
    return Test.TestEqual(What, LDGrowthWire::ReasonName(Actual), LDGrowthWire::ReasonName(Expected));
}

template <typename TEnum>
bool GrowthTestEnum(FAutomationTestBase& Test, const FString& What, TEnum Actual, TEnum Expected)
{
    return Test.TestEqual(What, UEnum::GetValueAsString(Actual), UEnum::GetValueAsString(Expected));
}

// ---- Wire identities and command terms --------------------------------------------------------

// Raw bytes exactly as a client could send them: ASCII test text, at most 64 bytes, no terminator appended.
FLDDefinitionWire GrowthTestRawWire(const TCHAR* Text)
{
    FLDDefinitionWire RawBytes;
    for (int32 Index = 0; Index < int32(sizeof(RawBytes.Bytes)) && Text[Index] != 0; ++Index)
    {
        RawBytes.Bytes[Index] = uint8(Text[Index]);
    }
    return RawBytes;
}

template <typename TCommand, typename TMutation>
bool GrowthTestTermsDiffer(FAutomationTestBase& Test, const TCHAR* Family, const TCHAR* Field, const TCommand& Base, TMutation Mutate)
{
    TCommand Changed = Base;
    Mutate(Changed);
    return Test.TestFalse(FString::Printf(TEXT("%s SameTerms notices a different %s"), Family, Field),
        Base.SameTerms(Changed) || Changed.SameTerms(Base));
}

bool GrowthTestRunWire(FAutomationTestBase& Test)
{
    bool bGood = true;
    for (const TCHAR* IdText : {TEXT("active_elbow"), TEXT("camp"), TEXT("anchor_2")})
    {
        FLDDefinitionWire Encoded;
        FName Decoded;
        const bool bRoundTrip = FLDDefinitionWire::Encode(FName(IdText), Encoded) && Encoded.Decode(Decoded);
        bGood &= Test.TestTrue(FString::Printf(TEXT("%s encodes and decodes"), IdText), bRoundTrip);
        bGood &= Test.TestTrue(FString::Printf(TEXT("%s travels as its ASCII bytes, a terminator and zero padding"), IdText),
            Encoded == GrowthTestRawWire(IdText));
        bGood &= Test.TestTrue(FString::Printf(TEXT("%s decodes to the identical name"), IdText),
            Decoded == FName(IdText) && Decoded.ToString().Equals(IdText, ESearchCase::CaseSensitive));
    }

    const FString Longest = FString::ChrN(63, TEXT('a'));
    FLDDefinitionWire LongestWire;
    FName LongestName;
    bGood &= Test.TestTrue(TEXT("A 63-byte id is the longest that still fits before its terminator"),
        FLDDefinitionWire::Encode(FName(*Longest), LongestWire) && LongestWire.Bytes[62] == uint8('a') && LongestWire.Bytes[63] == 0
        && LongestWire.Decode(LongestName) && LongestName.ToString().Equals(Longest, ESearchCase::CaseSensitive));

    // FName identity ignores case and a packaged build returns the first registered casing ("Camp" for "camp");
    // the editor keeps each casing, so these variants reproduce that here.
    const TPair<const TCHAR*, const TCHAR*> CasedIds[] = {
        {TEXT("Camp"), TEXT("camp")},
        {TEXT("Growthtest_Upper"), TEXT("growthtest_upper")}};
    for (const TPair<const TCHAR*, const TCHAR*>& CasedId : CasedIds)
    {
        FLDDefinitionWire Canonical;
        FName CanonicalName;
        bGood &= Test.TestTrue(FString::Printf(TEXT("%s travels as the canonical bytes %s of the same name"), CasedId.Key, CasedId.Value),
            FLDDefinitionWire::Encode(FName(CasedId.Key), Canonical) && Canonical == GrowthTestRawWire(CasedId.Value)
            && Canonical.Decode(CanonicalName) && CanonicalName == FName(CasedId.Value)
            && CanonicalName.ToString().Equals(CasedId.Value, ESearchCase::CaseSensitive));
    }

    const TPair<const TCHAR*, FName> BadIds[] = {
        {TEXT("a leading digit"), FName(TEXT("2nd_card"))},
        {TEXT("a hyphen"), FName(TEXT("active-elbow"))},
        {TEXT("an empty name"), FName(TEXT(""))},
        {TEXT("NAME_None"), FName(NAME_None)},
        {TEXT("a 64-byte id"), FName(*FString::ChrN(64, TEXT('a')))}};
    for (const TPair<const TCHAR*, FName>& BadId : BadIds)
    {
        FLDDefinitionWire Cleared = GrowthTestRawWire(TEXT("stale_bytes"));
        bGood &= Test.TestFalse(FString::Printf(TEXT("Encode rejects %s"), BadId.Key), FLDDefinitionWire::Encode(BadId.Value, Cleared));
        bGood &= Test.TestTrue(FString::Printf(TEXT("A rejected encode of %s leaves only zero bytes"), BadId.Key),
            Cleared == FLDDefinitionWire());
    }

    FLDDefinitionWire Unterminated;
    FMemory::Memset(Unterminated.Bytes, uint8('a'), sizeof(Unterminated.Bytes));
    FLDDefinitionWire DirtyPadding = GrowthTestRawWire(TEXT("camp"));
    DirtyPadding.Bytes[5] = uint8('x');
    FLDDefinitionWire DirtyTail = GrowthTestRawWire(TEXT("camp"));
    DirtyTail.Bytes[63] = 1;
    const TPair<const TCHAR*, FLDDefinitionWire> BadWires[] = {
        {TEXT("64 non-zero bytes without a terminator"), Unterminated},
        {TEXT("a non-zero byte right after the terminator"), DirtyPadding},
        {TEXT("a non-zero last padding byte"), DirtyTail},
        {TEXT("an uppercase byte"), GrowthTestRawWire(TEXT("cAmp"))},
        {TEXT("a leading digit"), GrowthTestRawWire(TEXT("9camp"))},
        {TEXT("an empty buffer"), FLDDefinitionWire()}};
    for (const TPair<const TCHAR*, FLDDefinitionWire>& BadWire : BadWires)
    {
        FName Leftover(TEXT("camp"));
        bGood &= Test.TestFalse(FString::Printf(TEXT("Decode rejects %s"), BadWire.Key), BadWire.Value.Decode(Leftover));
        bGood &= Test.TestTrue(FString::Printf(TEXT("A rejected decode of %s yields NAME_None"), BadWire.Key), Leftover.IsNone());
    }

    bGood &= Test.TestFalse(TEXT("Unspawned cannot send a build command"), LDGrowthWire::IsBuildLifePhase(ELDLifePhase::Unspawned));
    bGood &= Test.TestTrue(TEXT("Alive can send a build command"), LDGrowthWire::IsBuildLifePhase(ELDLifePhase::Alive));
    bGood &= Test.TestTrue(TEXT("Dead can send a build command"), LDGrowthWire::IsBuildLifePhase(ELDLifePhase::Dead));
    bGood &= Test.TestFalse(TEXT("Left cannot send a build command"), LDGrowthWire::IsBuildLifePhase(ELDLifePhase::Left));

    FLDBuildCommand Build;
    Build.Generation = 3;
    Build.Life = 2;
    Build.ExpectedLifePhase = ELDLifePhase::Dead;
    Build.RequestId = 7;
    Build.ExpectedBuildRevision = 9;
    Build.CatalogDigest.Bytes[0] = 0xAB;
    Build.Kind = ELDBuildCommandKind::ActiveChoice;
    Build.OfferId = FGuid(0x0FFE4000, 1, 2, 3);
    Build.OfferRevision = 5;
    Build.Option = GrowthTestRawWire(TEXT("active_snark_bolt"));
    Build.bLearnIfPossible = true;
    Build.Slot = 1;
    Build.Blueprint = GrowthTestRawWire(TEXT("active_seethe"));
    Build.PointCounts = {1, 0, 2, 0, 0};
    const TCHAR* BuildFamily = TEXT("Build");
    bGood &= Test.TestTrue(TEXT("A copied build command keeps its terms"), Build.SameTerms(FLDBuildCommand(Build)));
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("Generation"), Build, [](FLDBuildCommand& Mutated) { ++Mutated.Generation; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("Life"), Build, [](FLDBuildCommand& Mutated) { ++Mutated.Life; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("ExpectedLifePhase"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.ExpectedLifePhase = ELDLifePhase::Alive; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("RequestId"), Build, [](FLDBuildCommand& Mutated) { ++Mutated.RequestId; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("ExpectedBuildRevision"), Build,
        [](FLDBuildCommand& Mutated) { ++Mutated.ExpectedBuildRevision; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("CatalogDigest"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.CatalogDigest.Bytes[31] = 0x5A; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("Kind"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.Kind = ELDBuildCommandKind::LearnBlueprint; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("OfferId"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.OfferId = FGuid(0x0FFE4000, 1, 2, 4); });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("OfferRevision"), Build, [](FLDBuildCommand& Mutated) { ++Mutated.OfferRevision; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("Option"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.Option = GrowthTestRawWire(TEXT("active_elbow")); });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("bLearnIfPossible"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.bLearnIfPossible = false; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("Slot"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.Slot = FLDBuildCommand::AnySlot; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("Blueprint"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.Blueprint = GrowthTestRawWire(TEXT("active_unplug")); });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("PointCounts"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.PointCounts[4] = 1; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("PointCounts length"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.PointCounts.Pop(); });
    // Spec §6.4 card terms.
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("bInstallIfPossible"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.bInstallIfPossible = true; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("CardSerial"), Build, [](FLDBuildCommand& Mutated) { Mutated.CardSerial = 3; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("CardTarget"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.CardTarget = ELDCardTargetKind::Dash; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("TargetDefinition"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.TargetDefinition = GrowthTestRawWire(TEXT("active_elbow")); });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("Element"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.Element = ELDDemoElement::Fire; });
    bGood &= GrowthTestTermsDiffer(Test, BuildFamily, TEXT("ReplacingSerial"), Build,
        [](FLDBuildCommand& Mutated) { Mutated.ReplacingSerial = 2; });
    // Client-sent enums are whitelisted, never mapped to a neighbour.
    for (const ELDBuildCommandKind Kind : {ELDBuildCommandKind::ActiveChoice, ELDBuildCommandKind::LearnBlueprint,
        ELDBuildCommandKind::AllocatePoints, ELDBuildCommandKind::ShopBuy, ELDBuildCommandKind::ShopRefresh,
        ELDBuildCommandKind::Respec,
        ELDBuildCommandKind::ReplaceActive, ELDBuildCommandKind::ForgetActive, ELDBuildCommandKind::SkipActiveOffer,
        ELDBuildCommandKind::FinalMod, ELDBuildCommandKind::RankUpSkill, ELDBuildCommandKind::PickCard, ELDBuildCommandKind::SkipCards,
        ELDBuildCommandKind::RerollCards, ELDBuildCommandKind::InstallCard, ELDBuildCommandKind::UninstallCard,
        ELDBuildCommandKind::SellBlueprint})
    {
        bGood &= Test.TestTrue(FString::Printf(TEXT("Build kind %u is known"), uint32(Kind)), LDGrowthWire::IsKnownBuildKind(Kind));
    }
    // 10-13, 24 and 25 are the retired component commands, 20 the retired skill merchant; 36-39 are the shop's, 40 is unused.
    for (const uint8 Unknown : {uint8(0), uint8(4), uint8(9), uint8(10), uint8(13), uint8(20), uint8(24), uint8(25), uint8(40), uint8(255)})
    {
        bGood &= Test.TestFalse(FString::Printf(TEXT("Build kind %u is refused"), uint32(Unknown)),
            LDGrowthWire::IsKnownBuildKind(static_cast<ELDBuildCommandKind>(Unknown)));
    }
    bGood &= Test.TestTrue(TEXT("Card targets 0..4 are known, 5 is refused"),
        LDGrowthWire::IsKnownCardTarget(ELDCardTargetKind::Body) && LDGrowthWire::IsKnownCardTarget(ELDCardTargetKind::None)
        && !LDGrowthWire::IsKnownCardTarget(static_cast<ELDCardTargetKind>(5)));
    bGood &= Test.TestTrue(TEXT("Elements 0..5 are known, 6 is refused"),
        LDGrowthWire::IsKnownElement(ELDDemoElement::Electric) && LDGrowthWire::IsKnownElement(ELDDemoElement::None)
        && LDGrowthWire::IsKnownElement(ELDDemoElement::Rot) && !LDGrowthWire::IsKnownElement(static_cast<ELDDemoElement>(6)));
    FName Optional(TEXT("stale"));
    bGood &= Test.TestTrue(TEXT("An all-zero optional definition decodes to None"),
        LDGrowthWire::DecodeOptional(FLDDefinitionWire(), Optional) && Optional.IsNone());
    bGood &= Test.TestTrue(TEXT("A malformed optional definition is refused"),
        !LDGrowthWire::DecodeOptional(GrowthTestRawWire(TEXT("9camp")), Optional) && Optional.IsNone());

    // #198: Build is the only request family; the retired choice (1) and shop (2) family numbers decode to nothing.
    bGood &= Test.TestTrue(TEXT("Build is a known growth family"), LDGrowthWire::IsKnownFamily(ELDGrowthFamily::Build));
    bGood &= Test.TestFalse(TEXT("None is no growth family"), LDGrowthWire::IsKnownFamily(ELDGrowthFamily::None));
    for (const uint8 Retired : {uint8(1), uint8(2)})
    {
        bGood &= Test.TestFalse(FString::Printf(TEXT("The retired family %u is refused, not mapped to a neighbour"), uint32(Retired)),
            LDGrowthWire::IsKnownFamily(static_cast<ELDGrowthFamily>(Retired)));
    }
    // Retired reasons keep their numbers reserved: none of them names a reason any more.
    for (const uint16 Retired : {uint16(40), uint16(46), uint16(47), uint16(49), uint16(50), uint16(51), uint16(52), uint16(63), uint16(65), uint16(66), uint16(67), uint16(68)})
    {
        bGood &= Test.TestEqual(FString::Printf(TEXT("Retired growth reason %u has no name"), uint32(Retired)),
            FString(LDGrowthWire::ReasonName(LDGrowthWire::Reason(Retired))), FString(TEXT("Unknown")));
    }
    const TPair<ELDGrowthReason, uint16> NewReasons[] = {{ELDGrowthReason::NoEmptySlot, 53},
        {ELDGrowthReason::SlotOccupied, 54}, {ELDGrowthReason::NoBlueprint, 55}, {ELDGrowthReason::NotEnoughPoints, 56},
        {ELDGrowthReason::NoActiveOffer, 57}, {ELDGrowthReason::PhaseClosed, 58}, {ELDGrowthReason::NotOwned, 60},
        {ELDGrowthReason::AlreadyInstalled, 61}, {ELDGrowthReason::NotInstalled, 62},
        {ELDGrowthReason::InvalidTarget, 64}, {ELDGrowthReason::WorkshopFull, 151}, {ELDGrowthReason::NoCardOffer, 190},
        {ELDGrowthReason::NoReroll, 191}, {ELDGrowthReason::NotInOffer, 192}};
    for (const TPair<ELDGrowthReason, uint16>& Row : NewReasons)
    {
        bGood &= Test.TestTrue(FString::Printf(TEXT("%s travels as %u"), LDGrowthWire::ReasonName(Row.Key), uint32(Row.Value)),
            LDGrowthWire::Raw(Row.Key) == Row.Value && FString(LDGrowthWire::ReasonName(Row.Key)) != TEXT("Unknown"));
    }
    return bGood;
}

// ---- Request streams --------------------------------------------------------------------------

using FGrowthTestStream = TLDGrowthRequestStream<FLDBuildCommand, FLDBuildReceipt>;

FLDBuildCommand GrowthTestBuildCommand(uint64 RequestId)
{
    FLDBuildCommand Command;
    Command.Generation = 4;
    Command.Life = 2;
    Command.ExpectedLifePhase = ELDLifePhase::Alive;
    Command.RequestId = RequestId;
    Command.ExpectedBuildRevision = 1;
    Command.Kind = ELDBuildCommandKind::ActiveChoice;
    Command.OfferId = FGuid(0x0FFE4000, 0, 0, uint32(RequestId));
    Command.OfferRevision = RequestId;
    Command.Option = GrowthTestRawWire(TEXT("active_elbow"));
    return Command;
}

FLDBuildReceipt GrowthTestBuildReceipt(const FLDBuildCommand& Command, ELDReceiptOutcome Outcome, ELDGrowthReason Reason)
{
    FLDBuildReceipt Receipt;
    Receipt.Header.Generation = Command.Generation;
    Receipt.Header.Family = ELDGrowthFamily::Build;
    Receipt.Header.RequestId = Command.RequestId;
    Receipt.Header.OriginalLife = Command.Life;
    Receipt.Header.OriginalLifePhase = Command.ExpectedLifePhase;
    Receipt.Header.Outcome = Outcome;
    Receipt.Header.Reason = LDGrowthWire::Raw(Reason);
    Receipt.Kind = Command.Kind;
    Receipt.OfferId = Command.OfferId;
    Command.Option.Decode(Receipt.DefinitionId);
    return Receipt;
}

struct FGrowthTestAdmission
{
    ELDAdmissionStatus Status = ELDAdmissionStatus::None;
    ELDGrowthReason Reason = ELDGrowthReason::None;
    const FLDBuildReceipt* Final = nullptr;
    bool bReserved = false;
};

FGrowthTestAdmission GrowthTestAdmit(FGrowthTestStream& Stream, const FLDBuildCommand& Command, uint64 Arrival)
{
    FLDPendingReceiptInfo Info;
    Info.OriginalLife = Command.Life;
    Info.OriginalLifePhase = Command.ExpectedLifePhase;
    FGrowthTestAdmission Result;
    Result.Status = Stream.Admit(Command, Command.RequestId, Info, Arrival, Result.Reason, Result.Final, Result.bReserved);
    return Result;
}

bool GrowthTestExpectAdmission(FAutomationTestBase& Test, const FGrowthTestAdmission& Actual, ELDAdmissionStatus Status,
    ELDGrowthReason Reason, bool bReserved, const TCHAR* What)
{
    bool bGood = GrowthTestEnum(Test, FString::Printf(TEXT("%s: admission"), What), Actual.Status, Status);
    bGood &= GrowthTestReason(Test, FString::Printf(TEXT("%s: reason"), What), Actual.Reason, Reason);
    bGood &= Test.TestTrue(FString::Printf(TEXT("%s: sequence %s"), What, bReserved ? TEXT("reserved") : TEXT("not reserved")),
        Actual.bReserved == bReserved);
    bGood &= Test.TestTrue(FString::Printf(TEXT("%s: a receipt is returned only for a Final admission"), What),
        (Actual.Final != nullptr) == (Status == ELDAdmissionStatus::Final));
    return bGood;
}

bool GrowthTestPendingIs(FAutomationTestBase& Test, const FGrowthTestStream& Stream, const FLDBuildCommand& Command, uint64 Arrival,
    const TCHAR* What)
{
    const FGrowthTestStream::FPending* Pending = Stream.GetPending();
    if (!Test.TestNotNull(FString::Printf(TEXT("%s: a request is pending"), What), Pending))
    {
        return false;
    }
    bool bGood = Test.TestEqual(FString::Printf(TEXT("%s: pending request id"), What), Stream.PendingRequestId(), Command.RequestId);
    bGood &= Test.TestTrue(FString::Printf(TEXT("%s: the pending terms are the admitted ones"), What), Pending->Command.SameTerms(Command));
    bGood &= Test.TestEqual(FString::Printf(TEXT("%s: pending arrival"), What), Pending->Arrival, Arrival);
    bGood &= Test.TestTrue(FString::Printf(TEXT("%s: pending original life and phase"), What),
        Pending->Info.OriginalLife == Command.Life && Pending->Info.OriginalLifePhase == Command.ExpectedLifePhase);
    return bGood;
}

bool GrowthTestRunRequests(FAutomationTestBase& Test)
{
    FGrowthTestStream Stream;
    const FLDBuildReceipt* Final = nullptr;
    const FLDPendingReceiptInfo* Info = nullptr;
    bool bGood = true;

    FGrowthTestAdmission Admission = GrowthTestAdmit(Stream, GrowthTestBuildCommand(0), 100);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::InvalidRequest, false,
        TEXT("Request id 0"));
    bGood &= Test.TestNull(TEXT("Request id 0 leaves nothing pending"), Stream.GetPending());

    const FLDBuildCommand First = GrowthTestBuildCommand(1);
    Admission = GrowthTestAdmit(Stream, First, 101);
    if (!GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None, true, TEXT("Request 1"))
        || !GrowthTestPendingIs(Test, Stream, First, 101, TEXT("After admitting request 1")))
    {
        return false;
    }
    Admission = GrowthTestAdmit(Stream, First, 102);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None, true,
        TEXT("Request 1 resent with the same terms"));
    bGood &= GrowthTestPendingIs(Test, Stream, First, 101, TEXT("After the identical resend"));
    FLDBuildCommand ChangedFirst = First;
    ChangedFirst.Option = GrowthTestRawWire(TEXT("active_seethe"));
    Admission = GrowthTestAdmit(Stream, ChangedFirst, 103);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::RequestConflict, false,
        TEXT("Request 1 resent with another option"));
    bGood &= GrowthTestPendingIs(Test, Stream, First, 101, TEXT("After the conflicting resend"));
    Admission = GrowthTestAdmit(Stream, GrowthTestBuildCommand(2), 104);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::RequestInFlight, false,
        TEXT("Request 2 while request 1 is pending"));
    bGood &= GrowthTestPendingIs(Test, Stream, First, 101, TEXT("After the in-flight refusal"));
    bGood &= GrowthTestEnum(Test, TEXT("Lookup of pending request 1"), Stream.Lookup(1, Final, Info), ELDReceiptLookup::Pending);
    bGood &= Test.TestTrue(TEXT("A pending lookup reports only the original life and phase"),
        Info && !Final && Info->OriginalLife == First.Life && Info->OriginalLifePhase == First.ExpectedLifePhase);

    if (!Test.TestEqual(TEXT("Request 1 is pending before it finalizes"), Stream.PendingRequestId(), uint64(1)))
    {
        return false;
    }
    Stream.Finalize(GrowthTestBuildReceipt(First, ELDReceiptOutcome::Rejected, ELDGrowthReason::OfferGuardStale));
    bGood &= Test.TestNull(TEXT("Finalizing request 1 clears the pending slot"), Stream.GetPending());
    bGood &= Test.TestEqual(TEXT("Request 1 is finalized"), Stream.GetFinalizedThrough(), uint64(1));
    Admission = GrowthTestAdmit(Stream, GrowthTestBuildCommand(3), 105);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::OutOfOrder, false,
        TEXT("Request 3 skipping request 2"));
    Admission = GrowthTestAdmit(Stream, First, 106);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::Final, ELDGrowthReason::None, true,
        TEXT("Replaying finalized request 1"));
    bGood &= Test.TestTrue(TEXT("The replay returns the stored rejected receipt instead of executing again"),
        Admission.Final && Admission.Final->Header.RequestId == 1 && Admission.Final->Header.Outcome == ELDReceiptOutcome::Rejected
        && LDGrowthWire::Reason(Admission.Final->Header.Reason) == ELDGrowthReason::OfferGuardStale
        && Admission.Final->DefinitionId == FName(TEXT("active_elbow")));
    bGood &= Test.TestNull(TEXT("A replay does not reopen the request"), Stream.GetPending());
    Admission = GrowthTestAdmit(Stream, ChangedFirst, 107);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::RequestConflict, false,
        TEXT("Finalized request 1 with another option"));
    bGood &= GrowthTestEnum(Test, TEXT("Lookup of finalized request 1"), Stream.Lookup(1, Final, Info), ELDReceiptLookup::Final);
    bGood &= Test.TestTrue(TEXT("A final lookup returns the stored receipt"),
        Final && !Info && Final->Header.RequestId == 1 && Final->OfferId == First.OfferId);
    bGood &= GrowthTestEnum(Test, TEXT("Lookup of request 2 before it is admitted"), Stream.Lookup(2, Final, Info),
        ELDReceiptLookup::NotFound);
    bGood &= GrowthTestEnum(Test, TEXT("Lookup of request id 0"), Stream.Lookup(0, Final, Info), ELDReceiptLookup::NotFound);
    bGood &= Test.TestTrue(TEXT("A NotFound lookup carries nothing"), !Final && !Info);

    const int32 Capacity = FGrowthTestStream::WindowCapacity;
    for (uint64 RequestId = 2; RequestId <= uint64(Capacity) + 1; ++RequestId)
    {
        const FLDBuildCommand Ordered = GrowthTestBuildCommand(RequestId);
        const FGrowthTestAdmission InOrder = GrowthTestAdmit(Stream, Ordered, 200 + RequestId);
        if (!Test.TestTrue(FString::Printf(TEXT("Request %llu is admitted in order"), RequestId),
            InOrder.Status == ELDAdmissionStatus::AcceptedPending && Stream.PendingRequestId() == RequestId))
        {
            return false;
        }
        Stream.Finalize(GrowthTestBuildReceipt(Ordered, ELDReceiptOutcome::Applied, ELDGrowthReason::None));
    }
    bGood &= Test.TestEqual(TEXT("65 requests are finalized"), Stream.GetFinalizedThrough(), uint64(Capacity) + 1);
    Admission = GrowthTestAdmit(Stream, First, 300);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::ReceiptExpired, false,
        TEXT("Request 1 after 65 finalized requests"));
    bGood &= GrowthTestEnum(Test, TEXT("Lookup of request 1 outside the 64-receipt window"), Stream.Lookup(1, Final, Info),
        ELDReceiptLookup::ReceiptExpired);
    bGood &= Test.TestTrue(TEXT("An expired lookup carries no receipt"), !Final && !Info);
    bGood &= GrowthTestEnum(Test, TEXT("Lookup of request 2, the oldest receipt still in the window"), Stream.Lookup(2, Final, Info),
        ELDReceiptLookup::Final);
    Admission = GrowthTestAdmit(Stream, GrowthTestBuildCommand(2), 301);
    bGood &= GrowthTestExpectAdmission(Test, Admission, ELDAdmissionStatus::Final, ELDGrowthReason::None, true,
        TEXT("Replaying request 2 inside the window"));
    bGood &= GrowthTestEnum(Test, TEXT("Lookup of request 66 before it is admitted"), Stream.Lookup(66, Final, Info),
        ELDReceiptLookup::NotFound);
    return bGood;
}

// ---- Progression rules ------------------------------------------------------------------------

// Reads the producer-exported approved_base only; there is no live-data fallback.
bool GrowthTestReadFixture(FAutomationTestBase& Test, TSharedPtr<const FLDDemoContentSnapshot>& OutCatalog)
{
    if (!LDTestApprovedFixture::Read(Test, OutCatalog))
    {
        return false;
    }
    const FLDDemoContentParameters& Tuning = OutCatalog->Get().Parameters;
    const FLDDemoProgressionDefinition& Curve = OutCatalog->Get().Progression;
    const TArray<int64> ApprovedThresholds = {0, 60, 140, 240, 390, 590, 840, 1140, 1490, 1890,
        2340, 2840, 3390, 3990, 4640, 5340};
    bool bApproved = Test.TestTrue(TEXT("Fixture carries the approved 16-level cumulative XP thresholds"),
        Curve.XPStart == 0 && Curve.XPThresholds == ApprovedThresholds);
    bApproved &= Test.TestTrue(TEXT("Fixture carries MaxLevel 16, three active slots and active opportunities at levels 2, 5 and 9"),
        Curve.MaxLevel == 16 && Curve.ActiveSlots == 3 && Curve.ActiveOfferLevels == TArray<int32>({2, 5, 9}));
    bApproved &= Test.TestTrue(TEXT("Fixture carries REWARD.PlayerXP 70 + 20/level and the level-gap factor 12% per level in [0.4, 1.6]"),
        Tuning.PlayerXPBase == 70 && Tuning.PlayerXPPerLevel == 20 && Tuning.LevelGapXPStepBp == 1200
        && Tuning.LevelGapXPMinBp == 4000 && Tuning.LevelGapXPMaxBp == 16000);
    bApproved &= Test.TestTrue(TEXT("Fixture carries 3 opening points, 3 per level, 2 per 400 XP past level 16 and a 4 s safe window"),
        Tuning.OpeningPoints == 3 && Tuning.PointsPerLevel == 3 && Tuning.MaxLevelPoints == 2 && Tuning.MaxLevelPointsXP == 400
        && Tuning.BuildSafeWindowMs == 4000);
    bApproved &= Test.TestTrue(TEXT("Fixture carries the five point-bought stats"), OutCatalog->Get().Stats.Num() == 5);
    return bApproved;
}

bool GrowthTestPlan(FAutomationTestBase& Test, const FLDDemoProgressionDefinition& Curve, int64 CurrentXP, uint8 CurrentLevel, int64 Grant,
    int32 ExpectedLevel, int32 ExpectedActiveEarned, const TCHAR* What)
{
    LDProgression::FExperienceChange Change;
    const ELDGrowthReason Outcome = LDProgression::PlanExperience(Curve, CurrentXP, CurrentLevel,
        LDProgression::ActiveOpportunitiesAt(Curve, CurrentLevel), Grant, Change);
    bool bGood = GrowthTestReason(Test, FString::Printf(TEXT("%s: outcome"), What), Outcome, ELDGrowthReason::None);
    bGood &= Test.TestEqual(FString::Printf(TEXT("%s: cumulative XP"), What), Change.NewXP, CurrentXP + Grant);
    bGood &= Test.TestEqual(FString::Printf(TEXT("%s: level before"), What), int32(Change.LevelBefore), int32(CurrentLevel));
    bGood &= Test.TestEqual(FString::Printf(TEXT("%s: level after"), What), int32(Change.LevelAfter), ExpectedLevel);
    bGood &= Test.TestEqual(FString::Printf(TEXT("%s: active opportunities earned"), What), int32(Change.ActiveEarnedAfter),
        ExpectedActiveEarned);
    return bGood;
}

FLDGrowthBuild GrowthTestBuild(const FLDDemoContentDefinitions& Content, uint8 Level, TArray<FLDLearnedActive> Actives = {},
    TArray<FName> Blueprints = {}, TArray<int32> Points = {})
{
    FLDGrowthBuild Build = LDProgression::StartBuild(Content);
    Build.Level = Level;
    Build.Actives = MoveTemp(Actives);
    Build.PendingBlueprints = MoveTemp(Blueprints);
    if (!Points.IsEmpty())
    {
        Build.StatPoints = MoveTemp(Points);
    }
    LDProgression::NormalizeBuild(Build);
    return Build;
}

bool GrowthTestPoints(FAutomationTestBase& Test, const FLDDemoContentDefinitions& Content, uint8 Level, int64 XP, int64 Expected,
    const TCHAR* What)
{
    int64 Earned = -1;
    const ELDGrowthReason Reason = LDProgression::EarnedPoints(Content, Level, XP, Earned);
    return GrowthTestReason(Test, FString::Printf(TEXT("%s: outcome"), What), Reason, ELDGrowthReason::None)
        && Test.TestEqual(FString::Printf(TEXT("%s: earned points"), What), Earned, Expected);
}

bool GrowthTestRunProgression(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!GrowthTestReadFixture(Test, Catalog))
    {
        return false;
    }
    const FLDDemoContentDefinitions& Approved = Catalog->Get();
    const FLDDemoProgressionDefinition& Curve = Approved.Progression;
    bool bGood = true;

    const TPair<int64, int32> LevelCases[] = {{0, 1}, {59, 1}, {60, 2}, {239, 3}, {240, 4}, {1889, 9},
        {1890, 10}, {5339, 15}, {5340, 16}, {MAX_int64, 16}};
    for (const TPair<int64, int32>& LevelCase : LevelCases)
    {
        uint8 Level = 0;
        const ELDGrowthReason Outcome = LDProgression::LevelForXP(Curve, LevelCase.Key, Level);
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("LevelForXP(%lld) outcome"), LevelCase.Key), Outcome, ELDGrowthReason::None);
        bGood &= Test.TestEqual(FString::Printf(TEXT("Level at %lld cumulative XP"), LevelCase.Key), int32(Level), LevelCase.Value);
    }
    uint8 RefusedLevel = 5;
    bGood &= GrowthTestReason(Test, TEXT("LevelForXP(-1)"), LDProgression::LevelForXP(Curve, -1, RefusedLevel),
        ELDGrowthReason::DataInvalid);
    bGood &= Test.TestEqual(TEXT("A refused LevelForXP reports no level"), int32(RefusedLevel), 0);
    // The extra active opportunities are reached at strictly increasing levels 2..MaxLevel; any other table is refused.
    for (const TArray<int32>& Broken : {TArray<int32>({6, 3}), TArray<int32>({3, 3}), TArray<int32>({1}), TArray<int32>({17})})
    {
        FLDDemoProgressionDefinition BrokenCurve = Curve;
        BrokenCurve.ActiveOfferLevels = Broken;
        uint8 Level = 0;
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Active offer levels [%s] are refused"),
            *FString::JoinBy(Broken, TEXT(","), [](int32 Value) { return FString::FromInt(Value); })),
            LDProgression::LevelForXP(BrokenCurve, 0, Level), ELDGrowthReason::DataInvalid);
    }

    // The opening opportunity is ordinal 1; reaching levels 2, 5 and 9 each add one more.
    const TPair<int32, int32> OpportunityCases[] = {{1, 1}, {2, 2}, {3, 2}, {4, 2}, {5, 3}, {6, 3}, {8, 3}, {9, 4}, {10, 4}, {16, 4}};
    for (const TPair<int32, int32>& Row : OpportunityCases)
    {
        bGood &= Test.TestEqual(FString::Printf(TEXT("Active opportunities held at level %d"), Row.Key),
            int32(LDProgression::ActiveOpportunitiesAt(Curve, uint8(Row.Key))), Row.Value);
    }
    bGood &= GrowthTestPlan(Test, Curve, 0, 1, 59, 1, 1, TEXT("59 XP at level 1 keeps only the opening opportunity"));
    bGood &= GrowthTestPlan(Test, Curve, 0, 1, 60, 2, 2, TEXT("Level 2 adds the first extra active opportunity"));
    bGood &= GrowthTestPlan(Test, Curve, 60, 2, 80, 3, 2, TEXT("Level 3 adds no active opportunity"));
    bGood &= GrowthTestPlan(Test, Curve, 0, 1, 590, 6, 3, TEXT("Crossing levels 2 and 5 at once adds both"));
    bGood &= GrowthTestPlan(Test, Curve, 1890, 10, 1500, 13, 4, TEXT("1500 XP at level 10 reaches level 13 without another"));
    bGood &= GrowthTestPlan(Test, Curve, 5340, 16, 5000, 16, 4, TEXT("XP keeps accumulating at the top level"));
    LDProgression::FExperienceChange Change;
    bGood &= GrowthTestReason(Test, TEXT("1 XP past the int64 bound"), LDProgression::PlanExperience(Curve, MAX_int64, 16, 4, 1, Change),
        ELDGrowthReason::ArithmeticOverflow);
    bGood &= Test.TestTrue(TEXT("An overflowing plan carries no partial result"), Change.NewXP == 0 && Change.LevelAfter == 0);
    bGood &= GrowthTestReason(Test, TEXT("60 XP recorded as level 1"), LDProgression::PlanExperience(Curve, 60, 1, 1, 20, Change),
        ELDGrowthReason::DataInvalid);
    bGood &= GrowthTestReason(Test, TEXT("Level 1 without its opening opportunity"),
        LDProgression::PlanExperience(Curve, 0, 1, 0, 80, Change), ELDGrowthReason::DataInvalid);
    bGood &= GrowthTestReason(Test, TEXT("Level 3 without its earned opportunity"),
        LDProgression::PlanExperience(Curve, 140, 3, 1, 20, Change), ELDGrowthReason::DataInvalid);
    bGood &= GrowthTestReason(Test, TEXT("A negative XP grant"), LDProgression::PlanExperience(Curve, 0, 1, 1, -1, Change),
        ELDGrowthReason::DataInvalid);

    const uint8 MaxLevel = uint8(Curve.MaxLevel);
    LDProgression::FRewardAmounts Reward;
    bGood &= GrowthTestReason(Test, TEXT("A level 1 contender kill"),
        LDProgression::ContenderKillReward(Approved.Parameters, MaxLevel, 1, Reward), ELDGrowthReason::None);
    bGood &= Test.TestEqual(TEXT("Level 1 contender kill XP"), Reward.XP, int64(70));
    bGood &= GrowthTestReason(Test, TEXT("A level 10 contender kill"),
        LDProgression::ContenderKillReward(Approved.Parameters, MaxLevel, 10, Reward), ELDGrowthReason::None);
    bGood &= Test.TestEqual(TEXT("Level 10 contender kill XP"), Reward.XP, int64(250));
    bGood &= GrowthTestReason(Test, TEXT("A level 16 contender kill"),
        LDProgression::ContenderKillReward(Approved.Parameters, MaxLevel, 16, Reward), ELDGrowthReason::None);
    bGood &= Test.TestEqual(TEXT("Level 16 contender kill XP"), Reward.XP, int64(370));
    // REWARD.LevelGapXP: 12% per level of gap, clamped to [0.4, 1.6], rounded down.
    int64 Scaled = 0;
    const auto Gap = [&](int64 Base, uint8 Killer, uint8 Victim, int64 Expected)
    {
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Level %d kills level %d"), Killer, Victim),
            LDProgression::LevelGapXP(Approved.Parameters, Base, Killer, Victim, Scaled), ELDGrowthReason::None);
        bGood &= Test.TestEqual(FString::Printf(TEXT("Level %d kills level %d XP"), Killer, Victim), Scaled, Expected);
    };
    Gap(150, 5, 5, 150);
    Gap(150, 12, 5, 60);
    Gap(170, 16, 6, 68);
    Gap(290, 5, 12, 464);
    Gap(110, 8, 6, 83);
    bGood &= GrowthTestReason(Test, TEXT("A level 0 killer"),
        LDProgression::LevelGapXP(Approved.Parameters, 150, 0, 5, Scaled), ELDGrowthReason::DataInvalid);
    for (const uint8 VictimLevel : {uint8(0), uint8(17)})
    {
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("A level %d contender kill"), VictimLevel),
            LDProgression::ContenderKillReward(Approved.Parameters, MaxLevel, VictimLevel, Reward), ELDGrowthReason::DataInvalid);
        bGood &= Test.TestTrue(FString::Printf(TEXT("A refused level %d kill grants nothing"), VictimLevel),
            Reward.XP == 0);
    }
    bGood &= GrowthTestReason(Test, TEXT("A monster_scavenger kill"),
        LDProgression::MonsterKillReward(*Catalog, FName(TEXT("monster_scavenger")), 0, Reward), ELDGrowthReason::None);
    bGood &= Test.TestEqual(TEXT("monster_scavenger XP"), Reward.XP, int64(15));
    bGood &= GrowthTestReason(Test, TEXT("A monster_guardian kill"),
        LDProgression::MonsterKillReward(*Catalog, FName(TEXT("monster_guardian")), 0, Reward), ELDGrowthReason::None);
    bGood &= Test.TestEqual(TEXT("monster_guardian XP"), Reward.XP, int64(44));
    bGood &= GrowthTestReason(Test, TEXT("A monster_advisor kill"),
        LDProgression::MonsterKillReward(*Catalog, FName(TEXT("monster_advisor")), 0, Reward), ELDGrowthReason::None);
    bGood &= Test.TestEqual(TEXT("monster_advisor XP"), Reward.XP, int64(196));
    // #97/#345 camp growth: +6% of the base XP per stage that life spawned with, floored.
    for (const auto& [Monster, Stage, XP] : TArray<TTuple<const TCHAR*, uint8, int64>>{
        {TEXT("monster_scavenger"), 3, 17}, {TEXT("monster_guardian"), 5, 57},
        {TEXT("monster_advisor"), 10, 313}, {TEXT("monster_scavenger"), 10, 24},
        {TEXT("monster_director"), 0, 405}, {TEXT("monster_director"), 6, 550}, {TEXT("monster_property"), 10, 648}})
    {
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("A stage %u %s kill"), Stage, Monster),
            LDProgression::MonsterKillReward(*Catalog, FName(Monster), Stage, Reward), ELDGrowthReason::None);
        bGood &= Test.TestEqual(FString::Printf(TEXT("Stage %u %s pays %lld XP"), Stage, Monster, XP), Reward.XP, XP);
    }
    bGood &= GrowthTestReason(Test, TEXT("A camp kill past the growth cap"),
        LDProgression::MonsterKillReward(*Catalog, FName(TEXT("monster_guardian")), 11, Reward), ELDGrowthReason::DataInvalid);
    bGood &= GrowthTestReason(Test, TEXT("An unknown monster kill"),
        LDProgression::MonsterKillReward(*Catalog, FName(TEXT("monster_unknown")), 0, Reward), ELDGrowthReason::DataInvalid);

    // ---- #198 points: derived from the level and XP, never stored ----
    bGood &= GrowthTestPoints(Test, Approved, 1, 0, 3, TEXT("The opening grants 3 points"));
    bGood &= GrowthTestPoints(Test, Approved, 2, 60, 6, TEXT("Level 2 adds 3"));
    bGood &= GrowthTestPoints(Test, Approved, 10, 1890, 30, TEXT("Level 10 holds 3 + 9 x 3"));
    bGood &= GrowthTestPoints(Test, Approved, 15, 5339, 45, TEXT("Level 15 one XP short of the top earns no XP grant"));
    bGood &= GrowthTestPoints(Test, Approved, 16, 5340, 48, TEXT("Level 16 at its threshold holds 3 + 15 x 3"));
    bGood &= GrowthTestPoints(Test, Approved, 16, 5739, 48, TEXT("399 XP past level 16 grants nothing yet"));
    bGood &= GrowthTestPoints(Test, Approved, 16, 5740, 50, TEXT("Every full 400 XP past level 16 grants 2"));
    bGood &= GrowthTestPoints(Test, Approved, 16, 6139, 50, TEXT("A partial second 400 XP grants nothing more"));
    bGood &= GrowthTestPoints(Test, Approved, 16, 6140, 52, TEXT("The second full 400 XP grants 2 more"));
    bGood &= GrowthTestPoints(Test, Approved, 16, 9340, 68, TEXT("Ten full 400 XP past level 16"));
    int64 Earned = -1;
    bGood &= GrowthTestReason(Test, TEXT("A level that does not match its XP"), LDProgression::EarnedPoints(Approved, 2, 0, Earned),
        ELDGrowthReason::DataInvalid);
    bGood &= GrowthTestReason(Test, TEXT("Negative XP"), LDProgression::EarnedPoints(Approved, 1, -1, Earned), ELDGrowthReason::DataInvalid);
    bGood &= Test.TestEqual(TEXT("A refused derivation reports no points"), Earned, int64(0));
    {
        FLDDemoContentDefinitions Broken = Approved;
        Broken.Parameters.MaxLevelPointsXP = 0;
        bGood &= GrowthTestReason(Test, TEXT("A zero max-level XP step"), LDProgression::EarnedPoints(Broken, 16, 3700, Earned),
            ELDGrowthReason::DataInvalid);
        Broken.Parameters.MaxLevelPointsXP = 400;
        Broken.Parameters.PointsPerLevel = -1;
        bGood &= GrowthTestReason(Test, TEXT("Negative points per level"), LDProgression::EarnedPoints(Broken, 2, 60, Earned),
            ELDGrowthReason::DataInvalid);
        Broken.Parameters.PointsPerLevel = 3;
        Broken.Parameters.MaxLevelPoints = MAX_int64 / 2;
        bGood &= GrowthTestReason(Test, TEXT("Max-level grants past the int64 bound"), LDProgression::EarnedPoints(Broken, 16, 6200, Earned),
            ELDGrowthReason::ArithmeticOverflow);
    }

    const FLDGrowthBuild Start = LDProgression::StartBuild(Approved);
    bGood &= Test.TestTrue(TEXT("The match-start build is level 1 at revision 1 with one zero count per stat and nothing learned"),
        Start.Level == 1 && Start.Revision == 1 && Start.StatPoints == TArray<int32>({0, 0, 0, 0, 0}) && Start.Actives.IsEmpty()
        && Start.PendingBlueprints.IsEmpty());
    int64 Unspent = -1;
    bGood &= Test.TestTrue(TEXT("The match-start build holds the 3 opening points unspent"),
        LDProgression::UnspentPoints(Approved, Start, 0, Unspent) == ELDGrowthReason::None && Unspent == 3);
    bGood &= Test.TestTrue(TEXT("Allocated points are subtracted"),
        LDProgression::UnspentPoints(Approved, GrowthTestBuild(Approved, 1, {}, {}, {1, 0, 2, 0, 0}), 0, Unspent)
            == ELDGrowthReason::None && Unspent == 0);
    bGood &= Test.TestTrue(TEXT("Points earned past level 16 are unspent until allocated"),
        LDProgression::UnspentPoints(Approved, GrowthTestBuild(Approved, 16, {}, {}, {40, 0, 0, 0, 8}), 5740, Unspent)
            == ELDGrowthReason::None && Unspent == 2);
    bGood &= GrowthTestReason(Test, TEXT("More allocated than earned is a broken authority record"),
        LDProgression::UnspentPoints(Approved, GrowthTestBuild(Approved, 1, {}, {}, {2, 0, 2, 0, 0}), 0, Unspent),
        ELDGrowthReason::AuthorityFault);
    bGood &= GrowthTestReason(Test, TEXT("A point row per stat is required"),
        LDProgression::UnspentPoints(Approved, GrowthTestBuild(Approved, 1, {}, {}, {1, 0, 0, 0}), 0, Unspent), ELDGrowthReason::DataInvalid);
    bGood &= GrowthTestReason(Test, TEXT("A negative point count is refused"),
        LDProgression::UnspentPoints(Approved, GrowthTestBuild(Approved, 1, {}, {}, {-1, 0, 0, 0, 0}), 0, Unspent),
        ELDGrowthReason::DataInvalid);

    // ---- Build shape ----
    const FName Elbow(TEXT("active_elbow")), Seethe(TEXT("active_seethe")), Unplug(TEXT("active_unplug")), NotMad(TEXT("active_not_mad"));
    bGood &= GrowthTestReason(Test, TEXT("Three distinct actives in Q/W/E and a sorted blueprint"),
        LDProgression::ValidateBuild(Approved, GrowthTestBuild(Approved, 3, {{Seethe, 2}, {Elbow, 0}, {Unplug, 1}}, {NotMad})),
        ELDGrowthReason::None);
    FLDGrowthBuild Unsorted = GrowthTestBuild(Approved, 3, {{Elbow, 1}, {Seethe, 0}});
    bGood &= Test.TestTrue(TEXT("NormalizeBuild orders actives by slot"), Unsorted.Actives[0].Id == Seethe && Unsorted.Actives[1].Id == Elbow);
    Unsorted.Actives.Swap(0, 1);
    const TPair<const TCHAR*, FLDGrowthBuild> BadBuilds[] = {
        {TEXT("actives out of slot order"), Unsorted},
        {TEXT("one active twice"), GrowthTestBuild(Approved, 3, {{Elbow, 0}, {Elbow, 1}})},
        {TEXT("two actives in one slot"), GrowthTestBuild(Approved, 3, {{Elbow, 0}, {Seethe, 0}})},
        {TEXT("a slot past E"), GrowthTestBuild(Approved, 3, {{Elbow, 3}})},
        {TEXT("an unknown active"), GrowthTestBuild(Approved, 3, {{FName(TEXT("active_unknown")), 0}})},
        {TEXT("a blueprint of a learned active"), GrowthTestBuild(Approved, 3, {{Elbow, 0}}, {Elbow})},
        {TEXT("an unknown blueprint"), GrowthTestBuild(Approved, 3, {}, {FName(TEXT("active_unknown"))})},
        {TEXT("a blueprint twice"), GrowthTestBuild(Approved, 3, {}, {Seethe, Seethe})},
        {TEXT("a missing point row"), GrowthTestBuild(Approved, 3, {}, {}, {0, 0, 0, 0})}};
    for (const TPair<const TCHAR*, FLDGrowthBuild>& Bad : BadBuilds)
    {
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("A build with %s"), Bad.Key), LDProgression::ValidateBuild(Approved, Bad.Value),
            ELDGrowthReason::DataInvalid);
    }

    const FGuid MatchSecret(0x5EC2E700, 1, 2, 3);
    const FGuid Contender(0x0000A001, 0, 0, 1);
    const uint64 Seed = LDProgression::OfferSeed(MatchSecret, Contender, 1);
    bGood &= Test.TestTrue(TEXT("Retrying opportunity 1 reuses its seed"), Seed == LDProgression::OfferSeed(MatchSecret, Contender, 1));
    bGood &= Test.TestTrue(TEXT("Opportunity 2 draws from another seed"), Seed != LDProgression::OfferSeed(MatchSecret, Contender, 2));
    bGood &= Test.TestTrue(TEXT("Another contender's opportunity 1 draws from another seed"),
        Seed != LDProgression::OfferSeed(MatchSecret, FGuid(0x0000A002, 0, 0, 2), 1));
    bGood &= Test.TestTrue(TEXT("Another match secret draws from another seed"),
        Seed != LDProgression::OfferSeed(FGuid(0x5EC2E700, 1, 2, 4), Contender, 1));
    return bGood;
}

// ---- DEV growth fixture ------------------------------------------------------------------------

struct FGrowthTestPreset
{
    const TCHAR* What;
    TArray<FName> Actives;
};

// Off without -LDDevGrowthFixture; a preset resolves only to one to three distinct actives the build neither holds nor keeps
// as a blueprint; each preset shapes exactly one head draw and the next head is the ordinary seeded draw again.
bool GrowthTestRunDevFixture(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!GrowthTestReadFixture(Test, Catalog))
    {
        return false;
    }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const FName Snark(TEXT("active_snark_bolt"));
    const FName PantsDown(TEXT("active_pants_down"));
    const FName NotMad(TEXT("active_not_mad"));
    const FName Seethe(TEXT("active_seethe"));
    const FName Elbow(TEXT("active_elbow"));
    FString Error;
    bool bGood = Test.TestFalse(TEXT("The rules run carries no -LDDevGrowthFixture switch"), LDDevGrowthFixture::IsSwitchPresent());
    bGood &= Test.TestTrue(TEXT("Without the switch the fixture admits no caller and says why"),
        !LDDevGrowthFixture::Admit(nullptr, Error) && Error.Contains(TEXT("-LDDevGrowthFixture")));
    {
        const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
            .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
        if (!Test.TestNotNull(TEXT("An isolated world for the fixture entries"), World))
        {
            return false;
        }
        GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
        ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };
        ALDDevelopmentDirector* Development = World->SpawnActor<ALDDevelopmentDirector>();
        ALDGrowthDirector* Growth = World->SpawnActor<ALDGrowthDirector>();
        if (!Test.TestNotNull(TEXT("A development director"), Development) || !Test.TestNotNull(TEXT("A growth director"), Growth))
        {
            return false;
        }
        const FGuid Contender(0xE3, 0, 0, 1);
        FString QueueError;
        FString GrantError;
        FString Detail;
        bGood &= Test.TestTrue(TEXT("DevQueueOffer is refused without the switch and names it"),
            !Development->DevQueueOffer(Contender, {Snark, PantsDown, NotMad}, QueueError) && QueueError.Contains(TEXT("-LDDevGrowthFixture")));
        FString StageError;
        bGood &= Test.TestTrue(TEXT("StageOffer (the Lobby entry) is refused without the switch and names it"),
            !LDDevGrowthFixture::StageOffer(World, Contender, {Snark, PantsDown, NotMad}, StageError)
            && StageError.Contains(TEXT("-LDDevGrowthFixture")));
        bGood &= Test.TestTrue(TEXT("Evaluation opening staging is also refused without the DEV switch"),
            !LDDevGrowthFixture::StageEvaluationOpening(World, Contender, {Elbow}, StageError)
            && StageError.Contains(TEXT("-LDDevGrowthFixture")));
        bGood &= Test.TestTrue(TEXT("DevGrantReward is refused without the switch and issues no ticket"),
            Growth->DevGrantReward(Contender, 80, GrantError) == 0 && GrantError.Contains(TEXT("-LDDevGrowthFixture")));
        bGood &= Test.TestTrue(TEXT("Evaluation level cards are refused without the switch and issue no ticket"),
            Growth->DevGrantEvaluationReward(Contender, 80, {FName(TEXT("card_punch_heal"))}, GrantError) == 0
            && GrantError.Contains(TEXT("-LDDevGrowthFixture")));
        bGood &= Test.TestTrue(TEXT("No ticket exists to poll after a refused grant"),
            Growth->DevGrantStatus(1, Detail) == ELDDevGrantStatus::Unknown);
    }

    const FLDGrowthBuild Fresh = LDProgression::StartBuild(Content);
    bGood &= Test.TestTrue(TEXT("A diagnostic opening can use a normal opening active"),
        LDDevGrowthFixture::ResolveEvaluationOpening(Content, {Elbow}, Error));
    bGood &= Test.TestTrue(TEXT("A diagnostic opening refuses an active outside the opening pool"),
        !LDDevGrowthFixture::ResolveEvaluationOpening(Content, {FName(TEXT("active_unplug"))}, Error) && Error.Contains(TEXT("opening")));
    bGood &= Test.TestTrue(TEXT("A diagnostic opening refuses duplicates"),
        !LDDevGrowthFixture::ResolveEvaluationOpening(Content, {Elbow, Elbow}, Error) && !Error.IsEmpty());
    bGood &= Test.TestTrue(FString::Printf(TEXT("One to three distinct actives resolve, also one outside the opening pool (%s)"), *Error),
        LDDevGrowthFixture::ResolvePreset(Content, Fresh, {NotMad}, Error)
        && LDDevGrowthFixture::ResolvePreset(Content, Fresh, {Snark, NotMad}, Error)
        && LDDevGrowthFixture::ResolvePreset(Content, Fresh, {Snark, PantsDown, NotMad}, Error));
    const FLDGrowthBuild Held = GrowthTestBuild(Content, 6, {{Snark, 0}}, {Seethe});
    const FGrowthTestPreset BadPresets[] = {
        {TEXT("no active"), {}},
        {TEXT("four actives"), {Snark, PantsDown, NotMad, Elbow}},
        {TEXT("a repeated active"), {PantsDown, Elbow, PantsDown}},
        {TEXT("an unknown definition"), {PantsDown, FName(TEXT("active_unknown"))}},
        {TEXT("a stat id"), {PantsDown, FName(TEXT("stat_physique"))}},
        {TEXT("NAME_None"), {PantsDown, FName()}},
        {TEXT("a learned active"), {PantsDown, Snark}},
        {TEXT("a pending blueprint"), {PantsDown, Seethe}}};
    for (const FGrowthTestPreset& Bad : BadPresets)
    {
        bGood &= Test.TestTrue(FString::Printf(TEXT("A preset with %s is refused with a reason"), Bad.What),
            !LDDevGrowthFixture::ResolvePreset(Content, Held, Bad.Actives, Error) && !Error.IsEmpty());
    }

    const uint64 Seed = LDProgression::OfferSeed(FGuid(1, 2, 3, 4), FGuid(0xE3, 0, 0, 1), 2);
    TArray<FName> Ordinary;
    bGood &= GrowthTestReason(Test, TEXT("The ordinary seeded draw"), LDProgression::DrawActiveOffer(Content, Held, 2, Seed, Ordinary),
        ELDGrowthReason::None);
    TArray<TArray<FName>> Queue = {{PantsDown, NotMad}, {Snark, Elbow}, {Elbow}};
    TArray<FName> Picked;
    bool bPreset = false;
    FString PresetError;
    bGood &= Test.TestTrue(TEXT("The first head draw takes the oldest preset, in its order"),
        LDDevGrowthFixture::PickHead(Content, Held, 2, Seed, Queue, Picked, bPreset, PresetError) == ELDGrowthReason::None && bPreset
        && PresetError.IsEmpty() && Picked == TArray<FName>({PantsDown, NotMad}) && Queue.Num() == 2);
    bGood &= Test.TestTrue(TEXT("A preset that no longer resolves is consumed with an explicit error and the ordinary draw runs"),
        LDDevGrowthFixture::PickHead(Content, Held, 2, Seed, Queue, Picked, bPreset, PresetError) == ELDGrowthReason::None && !bPreset
        && !PresetError.IsEmpty() && Picked == Ordinary && Queue.Num() == 1);
    bGood &= Test.TestTrue(TEXT("The next head draw takes the next preset, a single active included"),
        LDDevGrowthFixture::PickHead(Content, Held, 2, Seed, Queue, Picked, bPreset, PresetError) == ELDGrowthReason::None && bPreset
        && Picked == TArray<FName>({Elbow}) && Queue.IsEmpty());
    bGood &= Test.TestTrue(TEXT("With no preset left the head is the ordinary seeded draw: a preset shapes one offer only"),
        LDDevGrowthFixture::PickHead(Content, Held, 2, Seed, Queue, Picked, bPreset, PresetError) == ELDGrowthReason::None && !bPreset
        && PresetError.IsEmpty() && Picked == Ordinary);
    return bGood;
}

// ---- Private owner view schema ----------------------------------------------------------------

void GrowthTestReachableStructs(const FProperty* Property, TSet<const UScriptStruct*>& Out)
{
    if (const FStructProperty* AsStruct = CastField<FStructProperty>(Property))
    {
        bool bSeen = false;
        Out.Add(AsStruct->Struct, &bSeen);
        if (!bSeen)
        {
            for (TFieldIterator<FProperty> It(AsStruct->Struct); It; ++It)
            {
                GrowthTestReachableStructs(*It, Out);
            }
        }
    }
    else if (const FArrayProperty* AsArray = CastField<FArrayProperty>(Property))
    {
        GrowthTestReachableStructs(AsArray->Inner, Out);
    }
    else if (const FSetProperty* AsSet = CastField<FSetProperty>(Property))
    {
        GrowthTestReachableStructs(AsSet->ElementProp, Out);
    }
    else if (const FMapProperty* AsMap = CastField<FMapProperty>(Property))
    {
        GrowthTestReachableStructs(AsMap->KeyProp, Out);
        GrowthTestReachableStructs(AsMap->ValueProp, Out);
    }
}

bool GrowthTestCarriesReference(const UStruct* Struct)
{
    for (TFieldIterator<FProperty> It(Struct); It; ++It)
    {
        const FProperty* Leaf = *It;
        if (const FArrayProperty* AsArray = CastField<FArrayProperty>(Leaf))
        {
            Leaf = AsArray->Inner;
        }
        if (CastField<FObjectPropertyBase>(Leaf) || CastField<FInterfaceProperty>(Leaf) || CastField<FDelegateProperty>(Leaf)
            || CastField<FMulticastDelegateProperty>(Leaf) || CastField<FSetProperty>(Leaf) || CastField<FMapProperty>(Leaf))
        {
            return true;
        }
        if (const FStructProperty* AsStruct = CastField<FStructProperty>(Leaf); AsStruct && GrowthTestCarriesReference(AsStruct->Struct))
        {
            return true;
        }
    }
    return false;
}

bool GrowthTestExactFields(FAutomationTestBase& Test, const UScriptStruct* Struct, std::initializer_list<const TCHAR*> Names)
{
    TSet<FName> Expected;
    for (const TCHAR* Name : Names)
    {
        Expected.Add(FName(Name));
    }
    TSet<FName> Actual;
    for (TFieldIterator<FProperty> It(Struct); It; ++It)
    {
        Actual.Add(It->GetFName());
    }
    FString Extra;
    for (const FName& Name : Actual.Difference(Expected))
    {
        Extra += Name.ToString() + TEXT(" ");
    }
    FString Missing;
    for (const FName& Name : Expected.Difference(Actual))
    {
        Missing += Name.ToString() + TEXT(" ");
    }
    return Test.TestTrue(FString::Printf(TEXT("%s has exactly its approved owner fields (extra: %s; missing: %s)"),
        *Struct->GetName(), *Extra, *Missing), Extra.IsEmpty() && Missing.IsEmpty());
}

bool GrowthTestRunPrivacy(FAutomationTestBase& Test)
{
    // Any field added to the private growth views must be added here deliberately (and told to UI).
    bool bGood = GrowthTestExactFields(Test, FLDGrowthOwnerView::StaticStruct(),
        {TEXT("Generation"), TEXT("PublishRevision"), TEXT("Progression"), TEXT("AirdropClaimedSerial")});
    bGood &= GrowthTestExactFields(Test, FLDProgressionView::StaticStruct(),
        {TEXT("bValid"), TEXT("Generation"), TEXT("Life"), TEXT("LifePhase"), TEXT("Level"), TEXT("MaxLevel"),
         TEXT("CumulativeXP"), TEXT("LevelThresholdXP"), TEXT("bHasNextThreshold"), TEXT("NextThresholdXP"),
         TEXT("ProgressionRevision"), TEXT("BuildRevision"), TEXT("CombatInstalledRevision"), TEXT("UnspentPoints"), TEXT("ShopSpentPoints"),
         TEXT("StatPoints"), TEXT("Actives"), TEXT("SkillPoints"),
         TEXT("PendingBlueprints"), TEXT("ActiveOpportunitiesEarned"), TEXT("ActiveOpportunitiesConsumed"),
         TEXT("QueuedActiveOpportunities"), TEXT("bHasActiveOffer"), TEXT("ActiveOffer"), TEXT("Cards"), TEXT("CardCapacity"),
         TEXT("QueuedCardOffers"), TEXT("bHasCardOffer"), TEXT("CardOffer"), TEXT("CardRerolls"), TEXT("CatalogDigest"),
         TEXT("Shop"), TEXT("AffixSkillPoints"), TEXT("HeldBlueprints"), TEXT("FieldRewards"),
         TEXT("bFinalModPending"), TEXT("bExtraFinalModCard"), TEXT("FinalModOfferId"), TEXT("FinalModOptions"), TEXT("FinalModChosen"), TEXT("FinalMod"),
         TEXT("bBuildLocked")});
    bGood &= GrowthTestExactFields(Test, FLDActiveOfferView::StaticStruct(),
        {TEXT("OfferId"), TEXT("OpportunityOrdinal"), TEXT("OfferRevision"), TEXT("Options"), TEXT("SkipPoints")});
    bGood &= GrowthTestExactFields(Test, FLDShopView::StaticStruct(), {TEXT("bStocked"), TEXT("Revision"), TEXT("Slots"),
        TEXT("RefreshPrice"), TEXT("SkillPointPrice"), TEXT("SkillPointsBought"), TEXT("SkillPointsMax"),
        TEXT("MedalPrice"), TEXT("MedalsBought"), TEXT("MedalsMax")});
    bGood &= GrowthTestExactFields(Test, FLDShopSlotView::StaticStruct(), {TEXT("Kind"), TEXT("DefinitionId"), TEXT("Price"), TEXT("bSold")});
    bGood &= GrowthTestExactFields(Test, FLDActiveSlotView::StaticStruct(), {TEXT("DefinitionId"), TEXT("Slot"), TEXT("Branch")});
    bGood &= GrowthTestExactFields(Test, FLDStatPointsView::StaticStruct(), {TEXT("StatId"), TEXT("Points")});
    bGood &= GrowthTestExactFields(Test, FLDCardInstanceView::StaticStruct(),
        {TEXT("Serial"), TEXT("DefinitionId"), TEXT("OfferOrdinal"), TEXT("Target"), TEXT("Tier")});
    bGood &= GrowthTestExactFields(Test, FLDCardTargetView::StaticStruct(), {TEXT("Kind"), TEXT("Active"), TEXT("Element")});
    bGood &= GrowthTestExactFields(Test, FLDCardOfferView::StaticStruct(),
        {TEXT("OfferId"), TEXT("Ordinal"), TEXT("OfferRevision"), TEXT("Source"), TEXT("Options")});
    bGood &= GrowthTestExactFields(Test, FLDFieldRewardView::StaticStruct(),
        {TEXT("Event"), TEXT("Serial"), TEXT("XP"), TEXT("Result"), TEXT("Definition")});
    bGood &= GrowthTestExactFields(Test, FLDFinalModSelection::StaticStruct(), {TEXT("DefinitionId")});
    bGood &= Test.TestFalse(TEXT("The owner growth view carries no object, delegate or unordered container"),
        GrowthTestCarriesReference(FLDGrowthOwnerView::StaticStruct()));

    const TSet<const UScriptStruct*> GrowthPrivateViews = {FLDGrowthOwnerView::StaticStruct(), FLDProgressionView::StaticStruct(),
        FLDActiveOfferView::StaticStruct(), FLDActiveSlotView::StaticStruct(), FLDStatPointsView::StaticStruct(),
        FLDCardInstanceView::StaticStruct(), FLDCardTargetView::StaticStruct(), FLDCardOfferView::StaticStruct(),
        FLDFieldRewardView::StaticStruct(), FLDFinalModSelection::StaticStruct(),
        FLDShopView::StaticStruct(), FLDShopSlotView::StaticStruct()};
    TSet<const UScriptStruct*> Nested;
    for (TFieldIterator<FProperty> It(FLDGrowthOwnerView::StaticStruct()); It; ++It)
    {
        GrowthTestReachableStructs(*It, Nested);
    }
    Nested = Nested.Difference(GrowthPrivateViews);
    Nested.Remove(TBaseStructure<FGuid>::Get());
    Nested.Remove(FLDDemoContentDigest::StaticStruct());
    bGood &= Test.TestEqual(TEXT("The owner growth view nests only its approved structs, FGuid and the catalog digest"), Nested.Num(), 0);

    int32 GrowthMembers = 0;
    bool bOnlyGrowth = false;
    for (TFieldIterator<FProperty> It(FLDOwnerState::StaticStruct()); It; ++It)
    {
        TSet<const UScriptStruct*> Reached;
        GrowthTestReachableStructs(*It, Reached);
        if (Reached.Intersect(GrowthPrivateViews).Num() > 0)
        {
            ++GrowthMembers;
            const FStructProperty* AsStruct = CastField<FStructProperty>(*It);
            bOnlyGrowth = It->GetFName() == FName(TEXT("Growth")) && AsStruct && AsStruct->Struct == FLDGrowthOwnerView::StaticStruct();
        }
    }
    bGood &= Test.TestEqual(TEXT("FLDOwnerState carries growth through exactly one member"), GrowthMembers, 1);
    bGood &= Test.TestTrue(TEXT("That member is FLDOwnerState.Growth"), bOnlyGrowth);
    bGood &= Test.TestTrue(TEXT("The owner state replicates only through the owning controller"),
        GetDefault<ALDPlayerController>()->bOnlyRelevantToOwner);

    for (const UClass* PublicClass : {ALDGameState::StaticClass(), ALDPlayerState::StaticClass(), ALDCharacter::StaticClass()})
    {
        for (TFieldIterator<FProperty> It(PublicClass, EFieldIteratorFlags::ExcludeSuper); It; ++It)
        {
            TSet<const UScriptStruct*> Reached;
            GrowthTestReachableStructs(*It, Reached);
            bGood &= Test.TestEqual(FString::Printf(TEXT("%s.%s exposes no private growth view"), *PublicClass->GetName(), *It->GetName()),
                Reached.Intersect(GrowthPrivateViews).Num(), 0);
        }
    }
    TSet<const UScriptStruct*> Observed;
    for (TFieldIterator<FProperty> It(FLDWorldView::StaticStruct()); It; ++It)
    {
        GrowthTestReachableStructs(*It, Observed);
    }
    bGood &= Test.TestEqual(TEXT("Observed world views expose no private growth view"), Observed.Intersect(GrowthPrivateViews).Num(), 0);
    return bGood;
}

// ---- Opening: BeginMatch, the opening offer and the queue at levels 3 and 6 ---------------------

bool GrowthTestOpeningFlag(const FLDDemoContentDefinitions& Content, FName Id)
{
    const FLDDemoAbilityDefinition* Ability = Content.Abilities.FindByPredicate(
        [Id](const FLDDemoAbilityDefinition& Row) { return FName(*Row.Id) == Id; });
    return Ability && Ability->Opening;
}

bool GrowthTestDistinct(const TArray<FName>& Ids)
{
    for (int32 Index = 0; Index < Ids.Num(); ++Index)
    {
        for (int32 Other = Index + 1; Other < Ids.Num(); ++Other)
        {
            if (Ids[Index] == Ids[Other])
            {
                return false;
            }
        }
    }
    return true;
}

// BeginMatch hands every roster contender, human or AI, the opening opportunity with its kept offer of three distinct
// opening actives and the opening points. Only levels 3 and 6 add active opportunities (a death or respawn has no growth
// entry), and a new match starts over.
bool GrowthTestRunOpening(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!GrowthTestReadFixture(Test, Catalog))
    {
        return false;
    }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
    if (!Test.TestNotNull(TEXT("An isolated world for the growth director"), World))
    {
        return false;
    }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };
    ALDDevelopmentDirector* Development = World->SpawnActor<ALDDevelopmentDirector>();
    if (!Test.TestNotNull(TEXT("A growth director"), Development))
    {
        return false;
    }
    const FGuid Human(0xD10, 0, 0, 1);
    const FGuid Bot(0xD10, 0, 0, 2);
    const FGuid Late(0xD10, 0, 0, 3);
    FLDMatchContext First;
    First.Generation = 1;
    First.LedgerMatch = FGuid(0xD10, 1, 0, 0);
    FString Error;
    bool bGood = Test.TestTrue(TEXT("A match without a roster is refused"), !Development->BeginMatch(First, {}, Catalog, Error) && !Error.IsEmpty());
    bGood &= Test.TestTrue(TEXT("A roster naming one contender twice is refused"),
        !Development->BeginMatch(First, {Human, Human}, Catalog, Error) && !Error.IsEmpty());
    bGood &= Test.TestTrue(TEXT("A roster with an invalid contender is refused"),
        !Development->BeginMatch(First, {Human, FGuid()}, Catalog, Error) && !Error.IsEmpty());
    bGood &= Test.TestTrue(TEXT("A match without the catalog is refused"),
        !Development->BeginMatch(First, {Human}, nullptr, Error) && !Error.IsEmpty());
    if (!Test.TestTrue(FString::Printf(TEXT("The first match begins (%s)"), *Error), Development->BeginMatch(First, {Human, Bot}, Catalog, Error)))
    {
        return false;
    }
    const auto CheckOpening = [&Test, &Content](const FLDProgressionView& View, uint32 Generation, const FString& Who)
    {
        bool bOpening = Test.TestTrue(Who + TEXT(": level 1 at the opening XP holds exactly the opening opportunity"),
            View.bValid && View.Generation == Generation && View.Level == 1 && View.MaxLevel == 16 && View.CumulativeXP == 0
            && View.ActiveOpportunitiesEarned == 1 && View.ActiveOpportunitiesConsumed == 0 && View.QueuedActiveOpportunities == 1);
        bOpening &= Test.TestTrue(Who + TEXT(": the opening points are unspent, one row per stat in design order, nothing learned"),
            View.UnspentPoints == 3 && View.StatPoints.Num() == Content.Stats.Num() && View.Actives.IsEmpty()
            && View.PendingBlueprints.IsEmpty() && View.BuildRevision == 1);
        const TArray<const FLDDemoStatDefinition*> StatOrder = Content.StatsInDesignOrder();
        for (int32 Index = 0; Index < View.StatPoints.Num() && Index < StatOrder.Num(); ++Index)
        {
            bOpening &= Test.TestTrue(FString::Printf(TEXT("%s: stat row %d is %s with no point"), *Who, Index, *StatOrder[Index]->Id),
                View.StatPoints[Index].StatId == FName(*StatOrder[Index]->Id) && View.StatPoints[Index].Points == 0);
        }
        bOpening &= Test.TestTrue(Who + TEXT(": the opening offer is kept as opportunity 1 with three distinct actives"),
            View.bHasActiveOffer && View.ActiveOffer.OpportunityOrdinal == 1 && View.ActiveOffer.OfferId.IsValid()
            && View.ActiveOffer.OfferRevision > 0 && View.ActiveOffer.Options.Num() == 3 && GrowthTestDistinct(View.ActiveOffer.Options));
        for (const FName Option : View.ActiveOffer.Options)
        {
            bOpening &= Test.TestTrue(FString::Printf(TEXT("%s: opening option %s is flagged for the opening pool"), *Who, *Option.ToString()),
                GrowthTestOpeningFlag(Content, Option));
        }
        bOpening &= Test.TestTrue(Who + TEXT(": the view names the catalog it was drawn from"), View.CatalogDigest == Content.Identity.Root);
        return bOpening;
    };
    TMap<FGuid, FGuid> FirstOffers;
    for (const FGuid& Id : {Human, Bot})
    {
        const FString Who = Id == Human ? TEXT("Human") : TEXT("AI");
        const FLDProgressionView View = Development->ReadProgression(Id);
        bGood &= CheckOpening(View, First.Generation, Who);
        FirstOffers.Add(Id, View.ActiveOffer.OfferId);
        const FLDProgressionView Again = Development->ReadProgression(Id);
        bGood &= Test.TestTrue(Who + TEXT(": a later read (as after a death or respawn) neither grants nor redraws"),
            Again.ActiveOpportunitiesEarned == 1 && Again.QueuedActiveOpportunities == 1 && Again.ActiveOffer.OfferId == View.ActiveOffer.OfferId
            && Again.ActiveOffer.OfferRevision == View.ActiveOffer.OfferRevision && Again.ProgressionRevision == View.ProgressionRevision);
    }
    bGood &= Test.TestNotEqual(TEXT("Each contender draws its own opening offer"), FirstOffers[Human], FirstOffers[Bot]);

    // XP only moves the level; levels 2 and 4 queue one active opportunity each behind the kept opening offer.
    const FLDPrepareGrowthResult Zero = Development->PrepareExperience(Human, 0);
    bGood &= Test.TestTrue(TEXT("A zero grant changes nothing and advances no revision"), Zero.IsSuccess() && !Zero.Value->ChangesBuild()
        && Zero.Value->Progression().Revision == Development->FindProgression(Human)->Revision);
    const FLDPrepareGrowthResult Short = Development->PrepareExperience(Human, 59);
    bGood &= Test.TestTrue(TEXT("59 XP keeps only the opening opportunity and its offer"), Short.IsSuccess()
        && Short.Value->Build().Level == 1 && Short.Value->Progression().ActiveEarned == 1 && !Short.Value->ChangesBuild()
        && Short.Value->Progression().Offer.IsSet() && Short.Value->Progression().Offer->OfferId == FirstOffers[Human]);
    const FLDPrepareGrowthResult Two = Development->PrepareExperience(Human, 60);
    bGood &= Test.TestTrue(TEXT("Level 2 changes the build and queues opportunity 2"), Two.IsSuccess()
        && Two.Value->Build().Level == 2 && Two.Value->ChangesBuild() && Two.Value->Progression().ActiveEarned == 2
        && Two.Value->Build().StatPoints == Development->FindBuild(Human)->StatPoints);
    const FLDPrepareGrowthResult Three = Development->PrepareExperience(Human, 140);
    bGood &= Test.TestTrue(TEXT("Level 3 keeps opportunity 2 queued behind the unchanged opening offer"), Three.IsSuccess()
        && Three.Value->Build().Level == 3 && Three.Value->Progression().ActiveEarned == 2
        && Three.Value->Progression().QueuedActiveOpportunities() == 2
        && Three.Value->Progression().Offer.IsSet() && Three.Value->Progression().Offer->OfferId == FirstOffers[Human]);
    const FLDPrepareGrowthResult Six = Development->PrepareExperience(Human, 590);
    bGood &= Test.TestTrue(TEXT("By level 6 opportunity 3 (level 6) is queued"), Six.IsSuccess() && Six.Value->Build().Level == 6
        && Six.Value->Progression().ActiveEarned == 3 && Six.Value->Progression().QueuedActiveOpportunities() == 3);
    // The card-offer levels 3 and 6 each receive their named card instead of a level-up offer.
    const TArray<FName> FixedCards = {FName(TEXT("card_third_breath")), FName(TEXT("card_hard_skin"))};
    // Both preparations can roll the same medals from the match secret. The preset keeps those drops.
    TArray<FName> ExpectedCards;
    if (Six.IsSuccess())
    {
        for (const FLDCardInstance& Card : Six.Value->Build().Cards) { ExpectedCards.Add(Card.Id); }
    }
    ExpectedCards.Append(FixedCards);
    const FLDPrepareGrowthResult Fixed = Development->DevPrepareEvaluationExperience(Human, 590, FixedCards);
    TArray<FName> ActualCards;
    if (Fixed.IsSuccess())
    {
        for (const FLDCardInstance& Card : Fixed.Value->Build().Cards) { ActualCards.Add(Card.Id); }
    }
    bGood &= Test.TestTrue(TEXT("The evaluation XP preparation replaces exactly the earned level-up offers without committing"),
        Six.IsSuccess() && Fixed.IsSuccess() && Fixed.Value->Build().Level == 6 && ActualCards == ExpectedCards
        && Fixed.Value->CardOfferLast() < Fixed.Value->CardOfferFirst()
        && Development->FindBuild(Human)->Level == 1 && Development->FindBuild(Human)->Cards.IsEmpty());
    bGood &= Test.TestTrue(TEXT("An incomplete evaluation level preset is refused without changing the existing build"),
        !Development->DevPrepareEvaluationExperience(Human, 590, {FixedCards[0]}).IsSuccess()
        && Development->FindBuild(Human)->Level == 1 && Development->FindBuild(Human)->Cards.IsEmpty());
    const FLDPrepareGrowthResult Top = Development->PrepareExperience(Human, 7300);
    bGood &= Test.TestTrue(TEXT("Level 16 holds the opening opportunity and one per active offer level"), Top.IsSuccess()
        && Top.Value->Build().Level == 16 && Top.Value->Progression().CumulativeXP == 7300
        && int32(Top.Value->Progression().ActiveEarned) == 1 + Content.Progression.ActiveOfferLevels.Num());
    bGood &= Test.TestTrue(TEXT("A grant that does not fit the progression is refused"),
        !Development->PrepareExperience(Human, -1).IsSuccess() && !Development->PrepareExperience(FGuid(0xD10, 9, 9, 9), 80).IsSuccess());

    FLDMatchContext Second;
    Second.Generation = 2;
    Second.LedgerMatch = FGuid(0xD10, 2, 0, 0);
    if (!Test.TestTrue(FString::Printf(TEXT("A new match begins (%s)"), *Error), Development->BeginMatch(Second, {Human, Late}, Catalog, Error)))
    {
        return false;
    }
    const FLDProgressionView Again = Development->ReadProgression(Human);
    bGood &= CheckOpening(Again, Second.Generation, TEXT("Human in the new match"));
    bGood &= Test.TestNotEqual(TEXT("The new match draws a new opening offer"), Again.ActiveOffer.OfferId, FirstOffers[Human]);
    bGood &= CheckOpening(Development->ReadProgression(Late), Second.Generation, TEXT("A contender new to the second match"));
    bGood &= Test.TestFalse(TEXT("A contender outside the new roster has no growth record"), Development->ReadProgression(Bot).bValid);
    return bGood;
}

// ---- Active pools: the opening flag, exclusions, uniform distinct draws ------------------------

bool GrowthTestRunOpeningPool(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!GrowthTestReadFixture(Test, Catalog))
    {
        return false;
    }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    // The crafted delivery rows are placed by SetDelivery and never offered, so the pools hold only the fixed actives.
    TArray<FName> All, Opening;
    int32 Crafted = 0;
    for (const FLDDemoAbilityDefinition& Ability : Content.Abilities)
    {
        if (Ability.bCrafted)
        {
            ++Crafted;
            continue;
        }
        All.Add(FName(*Ability.Id));
        if (Ability.Opening)
        {
            Opening.Add(FName(*Ability.Id));
        }
    }
    const FName NotMad(TEXT("active_not_mad")), StareDown(TEXT("active_stare_down")), FlyerTrap(TEXT("active_flyer_trap")),
        Brace(TEXT("active_brace")), DeskFan(TEXT("active_desk_fan")), SchoolBag(TEXT("active_school_bag")),
        CrotchGrab(TEXT("active_crotch_grab")), Unplug(TEXT("active_unplug")), StaleTakeout(TEXT("active_stale_takeout")),
        FlurryRush(TEXT("active_flurry_rush")), CordonTape(TEXT("active_cordon_tape"));
    bool bGood = Test.TestTrue(TEXT("The approved catalog holds 24 fixed actives (15 in the opening pool) and 12 crafted delivery rows"),
        All.Num() == 24 && Opening.Num() == 15 && Crafted == 12);
    bGood &= Test.TestTrue(TEXT("Nine specialized actives stay out of the opening pool while NotMad and SchoolBag join it"),
        Opening.Contains(NotMad) && Opening.Contains(SchoolBag)
        && !Opening.Contains(CrotchGrab) && !Opening.Contains(Unplug) && !Opening.Contains(StareDown)
        && !Opening.Contains(FlyerTrap) && !Opening.Contains(Brace) && !Opening.Contains(DeskFan)
        && !Opening.Contains(StaleTakeout) && !Opening.Contains(FlurryRush) && !Opening.Contains(CordonTape)
        && All.Contains(CrotchGrab) && All.Contains(Unplug) && All.Contains(StareDown) && All.Contains(FlyerTrap)
        && All.Contains(Brace) && All.Contains(DeskFan) && All.Contains(StaleTakeout)
        && All.Contains(FlurryRush) && All.Contains(CordonTape));

    const FLDGrowthBuild Fresh = LDProgression::StartBuild(Content);
    TArray<FName> Eligible;
    bGood &= Test.TestTrue(TEXT("The opening opportunity draws from exactly the opening-flagged actives, in catalog order"),
        LDProgression::EligibleActives(Content, Fresh, 1, Eligible) == ELDGrowthReason::None && Eligible == Opening);
    bGood &= Test.TestTrue(TEXT("Every later opportunity draws from every fixed active, never a crafted delivery"),
        LDProgression::EligibleActives(Content, Fresh, 2, Eligible) == ELDGrowthReason::None && Eligible == All
        && LDProgression::EligibleActives(Content, Fresh, 3, Eligible) == ELDGrowthReason::None && Eligible == All);
    bGood &= GrowthTestReason(Test, TEXT("Ordinal 0 names no opportunity"), LDProgression::EligibleActives(Content, Fresh, 0, Eligible),
        ELDGrowthReason::DataInvalid);
    const FName Elbow(TEXT("active_elbow")), Seethe(TEXT("active_seethe"));
    const FLDGrowthBuild Held = GrowthTestBuild(Content, 3, {{Elbow, 0}}, {Seethe, StareDown});
    bGood &= Test.TestTrue(TEXT("A learned active and pending blueprints are never eligible again"),
        LDProgression::EligibleActives(Content, Held, 1, Eligible) == ELDGrowthReason::None && Eligible.Num() == Opening.Num() - 2
        && !Eligible.Contains(Elbow) && !Eligible.Contains(Seethe)
        && LDProgression::EligibleActives(Content, Held, 2, Eligible) == ELDGrowthReason::None && Eligible.Num() == All.Num() - 3
        && !Eligible.Contains(Elbow) && !Eligible.Contains(Seethe) && !Eligible.Contains(StareDown) && Eligible.Contains(NotMad));
    bGood &= GrowthTestReason(Test, TEXT("An invalid build has no pool"),
        LDProgression::EligibleActives(Content, GrowthTestBuild(Content, 3, {{Elbow, 0}}, {Elbow}), 2, Eligible), ELDGrowthReason::DataInvalid);

    // Uniform without replacement and deterministic in the seed: every pool member shows up about equally often.
    const auto Draws = [&](const FLDGrowthBuild& Build, uint8 Ordinal, const TArray<FName>& Pool, const TCHAR* What, bool bUniform = true)
    {
        TMap<FName, int32> Counts;
        constexpr int32 Rounds = 1300;
        bool bShape = true;
        for (int32 Round = 0; Round < Rounds; ++Round)
        {
            const uint64 Seed = LDProgression::OfferSeed(FGuid(1, 2, 3, 4), FGuid(0xE3, 0, 0, uint32(Round)), Ordinal);
            TArray<FName> Offer, Replay;
            const bool bDrawn = LDProgression::DrawActiveOffer(Content, Build, Ordinal, Seed, Offer) == ELDGrowthReason::None
                && LDProgression::DrawActiveOffer(Content, Build, Ordinal, Seed, Replay) == ELDGrowthReason::None;
            bShape &= bDrawn && Offer == Replay && Offer.Num() == FMath::Min(3, Pool.Num()) && GrowthTestDistinct(Offer);
            for (const FName Id : Offer)
            {
                bShape &= Pool.Contains(Id);
                ++Counts.FindOrAdd(Id);
            }
        }
        bool bGoodDraws = Test.TestTrue(FString::Printf(TEXT("%s: every draw replays, holds min(3, pool) distinct pool members"), What),
            bShape);
        // Each member's expectation is Rounds x 3 / pool; a member far outside half to one and a half of it is no uniform draw.
        // The bucketed opening draw is not uniform, but it never leaves a pool member out.
        const double Expected = double(Rounds) * FMath::Min(3, Pool.Num()) / Pool.Num();
        for (const FName Id : Pool)
        {
            const int32 Count = Counts.FindRef(Id);
            bGoodDraws &= Test.TestTrue(FString::Printf(TEXT("%s: %s drawn %d times of about %.0f"), What, *Id.ToString(), Count, Expected),
                bUniform ? Count > Expected * 0.5 && Count < Expected * 1.5 : Count > 0);
        }
        return bGoodDraws;
    };
    bGood &= Draws(Fresh, 1, Opening, TEXT("The opening offer"), false);
    bGood &= Draws(Fresh, 2, All, TEXT("A level 3 offer of an empty build"));
    TArray<FName> HeldPool;
    LDProgression::EligibleActives(Content, Held, 2, HeldPool);
    bGood &= Draws(Held, 2, HeldPool, TEXT("A later offer of a build with a learned active and blueprints"));

    // Fewer eligible actives show fewer options; none leaves the opportunity without an offer.
    TArray<FLDLearnedActive> ThreeLearned = {{All[0], 0}, {All[1], 1}, {All[2], 2}};
    TArray<FName> Rest;
    for (int32 Index = 3; Index < All.Num(); ++Index)
    {
        Rest.Add(All[Index]);
    }
    TArray<FName> AllButTwo = Rest;
    const FName LeftA = AllButTwo.Pop();
    const FName LeftB = AllButTwo.Pop();
    TArray<FName> Offer;
    bGood &= Test.TestTrue(TEXT("Two eligible actives make an offer of exactly those two"),
        LDProgression::DrawActiveOffer(Content, GrowthTestBuild(Content, 6, ThreeLearned, AllButTwo), 3, 7, Offer) == ELDGrowthReason::None
        && Offer.Num() == 2 && Offer.Contains(LeftA) && Offer.Contains(LeftB));
    bGood &= Test.TestTrue(TEXT("No eligible active makes no offer, without an error"),
        LDProgression::DrawActiveOffer(Content, GrowthTestBuild(Content, 6, ThreeLearned, Rest), 3, 7, Offer) == ELDGrowthReason::None
        && Offer.IsEmpty());
    TArray<FName> OpeningBlueprints;
    TArray<FLDLearnedActive> OpeningLearned;
    for (const FName Id : Opening)
    {
        if (OpeningLearned.Num() < 3)
        {
            OpeningLearned.Add({Id, uint8(OpeningLearned.Num())});
        }
        else
        {
            OpeningBlueprints.Add(Id);
        }
    }
    const FLDGrowthBuild OpeningSpent = GrowthTestBuild(Content, 6, OpeningLearned, OpeningBlueprints);
    bGood &= Test.TestTrue(TEXT("With the opening pool exhausted ordinal 1 draws nothing while a later ordinal draws the rest"),
        LDProgression::DrawActiveOffer(Content, OpeningSpent, 1, 7, Offer) == ELDGrowthReason::None && Offer.IsEmpty()
        && LDProgression::DrawActiveOffer(Content, OpeningSpent, 2, 7, Offer) == ELDGrowthReason::None && Offer.Num() == 3
        && !Offer.ContainsByPredicate([&](FName Id)
            { return Id != NotMad && Id != StareDown && Id != FlyerTrap && Id != Brace && Id != DeskFan && Id != SchoolBag; }));
    return bGood;
}

// ---- Legality matrix and the three build changes (pure) ----------------------------------------

LDProgression::FBuildContext GrowthTestContext(LDProgression::EMatchStage Stage, ELDLifePhase Phase)
{
    LDProgression::FBuildContext Context;
    Context.Stage = Stage;
    Context.LifePhase = Phase;
    return Context;
}

bool GrowthTestRunBuildRules(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!GrowthTestReadFixture(Test, Catalog))
    {
        return false;
    }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    using EStage = LDProgression::EMatchStage;
    using EKind = ELDBuildCommandKind;
    // #222: the build safe window is gone, so a field contender in combat is just Live and alive.
    const LDProgression::FBuildContext RestAlive = GrowthTestContext(EStage::Rest, ELDLifePhase::Alive);
    const LDProgression::FBuildContext RestLocked = GrowthTestContext(EStage::RestLocked, ELDLifePhase::Alive);
    const LDProgression::FBuildContext RestLockedDead = GrowthTestContext(EStage::RestLocked, ELDLifePhase::Dead);
    const LDProgression::FBuildContext Safe = GrowthTestContext(EStage::Live, ELDLifePhase::Alive);
    const LDProgression::FBuildContext Dead = GrowthTestContext(EStage::Live, ELDLifePhase::Dead);
    const LDProgression::FBuildContext Closed = GrowthTestContext(EStage::Closed, ELDLifePhase::Alive);
    const LDProgression::FBuildContext Unspawned = GrowthTestContext(EStage::Live, ELDLifePhase::Unspawned);
    const LDProgression::FBuildContext Left = GrowthTestContext(EStage::Live, ELDLifePhase::Left);
    struct FGateRow
    {
        const TCHAR* What;
        const LDProgression::FBuildContext* Context;
        ELDGrowthReason Learn;
        ELDGrowthReason Choice;
        ELDGrowthReason Allocate;
    };
    const FGateRow Matrix[] = {
        {TEXT("rest build window, alive"), &RestAlive, ELDGrowthReason::None, ELDGrowthReason::None, ELDGrowthReason::None},
        {TEXT("rest return step, alive"), &RestLocked, ELDGrowthReason::None, ELDGrowthReason::None, ELDGrowthReason::None},
        {TEXT("rest return step, dead"), &RestLockedDead, ELDGrowthReason::None, ELDGrowthReason::None, ELDGrowthReason::None},
        {TEXT("live, alive (in combat or not)"), &Safe, ELDGrowthReason::None, ELDGrowthReason::None, ELDGrowthReason::None},
        {TEXT("live, dead"), &Dead, ELDGrowthReason::None, ELDGrowthReason::None, ELDGrowthReason::None},
        {TEXT("closed"), &Closed, ELDGrowthReason::PhaseClosed, ELDGrowthReason::PhaseClosed, ELDGrowthReason::PhaseClosed},
        {TEXT("unspawned"), &Unspawned, ELDGrowthReason::LifePhaseChanged, ELDGrowthReason::LifePhaseChanged, ELDGrowthReason::LifePhaseChanged},
        {TEXT("left"), &Left, ELDGrowthReason::LifePhaseChanged, ELDGrowthReason::LifePhaseChanged, ELDGrowthReason::LifePhaseChanged}};
    bool bGood = true;
    for (const FGateRow& Row : Matrix)
    {
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Learning, %s"), Row.What), LDProgression::LearnGate(*Row.Context), Row.Learn);
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("LearnBlueprint, %s"), Row.What),
            LDProgression::CommandGate(EKind::LearnBlueprint, *Row.Context), Row.Learn);
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("ActiveChoice, %s"), Row.What),
            LDProgression::CommandGate(EKind::ActiveChoice, *Row.Context), Row.Choice);
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("AllocatePoints, %s"), Row.What),
            LDProgression::CommandGate(EKind::AllocatePoints, *Row.Context), Row.Allocate);
    }
    // The rest shop and the respec keep the rest build window (#222: "NPC 服务仍受原有阶段、位置与费用约束").
    for (const EKind Kind : {EKind::ShopBuy, EKind::ShopRefresh, EKind::Respec})
    {
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Rest kind %d on the field"), int32(Kind)), LDProgression::CommandGate(Kind, Safe),
            ELDGrowthReason::NotRestWindow);
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Rest kind %d in the return step"), int32(Kind)),
            LDProgression::CommandGate(Kind, RestLocked), ELDGrowthReason::BuildLocked);
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Rest kind %d in the build window"), int32(Kind)),
            LDProgression::CommandGate(Kind, RestAlive), ELDGrowthReason::None);
    }
    bGood &= GrowthTestReason(Test, TEXT("Forgetting on the field"), LDProgression::CommandGate(EKind::ForgetActive, Safe),
        ELDGrowthReason::ReplacementNotAllowed);
    bGood &= GrowthTestReason(Test, TEXT("Forgetting in the return step"), LDProgression::CommandGate(EKind::ForgetActive, RestLocked),
        ELDGrowthReason::BuildLocked);
    // A blueprint replaces or sells whenever it could be learned.
    for (const EKind Kind : {EKind::ReplaceActive, EKind::SellBlueprint})
    {
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Blueprint kind %d on the field"), int32(Kind)), LDProgression::CommandGate(Kind, Safe),
            ELDGrowthReason::None);
        bGood &= GrowthTestReason(Test, FString::Printf(TEXT("Blueprint kind %d in the return step"), int32(Kind)),
            LDProgression::CommandGate(Kind, RestLocked), ELDGrowthReason::None);
    }
    bGood &= GrowthTestReason(Test, TEXT("No command kind"), LDProgression::CommandGate(EKind::None, Safe), ELDGrowthReason::InvalidRequest);
    bGood &= GrowthTestReason(Test, TEXT("An unknown command kind is refused, not mapped to a neighbour"),
        LDProgression::CommandGate(static_cast<EKind>(4), Safe), ELDGrowthReason::InvalidRequest);

    const FName Elbow(TEXT("active_elbow")), Seethe(TEXT("active_seethe")), Unplug(TEXT("active_unplug")), NotMad(TEXT("active_not_mad"));
    uint8 Slot = 9;
    bGood &= Test.TestTrue(TEXT("An empty preferred slot is taken"),
        LDProgression::PickLearnSlot(GrowthTestBuild(Content, 1), 1, Slot) && Slot == 1);
    bGood &= Test.TestTrue(TEXT("Without a preference the lowest empty slot is taken"),
        LDProgression::PickLearnSlot(GrowthTestBuild(Content, 1, {{Elbow, 0}}), FLDBuildCommand::AnySlot, Slot) && Slot == 1);
    bGood &= Test.TestTrue(TEXT("An occupied preferred slot falls back to the lowest empty one"),
        LDProgression::PickLearnSlot(GrowthTestBuild(Content, 1, {{Elbow, 0}, {Seethe, 2}}), 2, Slot) && Slot == 1);
    bGood &= Test.TestFalse(TEXT("Three learned actives leave no slot"),
        LDProgression::PickLearnSlot(GrowthTestBuild(Content, 1, {{Elbow, 0}, {Seethe, 1}, {Unplug, 2}}), FLDBuildCommand::AnySlot, Slot));

    // ---- ActiveChoice: learned in the same commit when allowed, otherwise stored with the reason ----
    const FLDGrowthBuild Empty = GrowthTestBuild(Content, 1);
    const FLDGrowthBuild Full = GrowthTestBuild(Content, 6, {{Elbow, 0}, {Seethe, 1}, {Unplug, 2}});
    FLDGrowthBuild Out;
    LDProgression::FChoiceOutcome Outcome;
    const auto Choose = [&](const FLDGrowthBuild& From, FName Option, bool bLearn, uint8 Preferred, const LDProgression::FBuildContext& Context)
    {
        return LDProgression::ApplyActiveChoice(Content, From, Option, bLearn, Preferred, Context, Out, Outcome);
    };
    bGood &= Test.TestTrue(TEXT("The opening choice in the opening rest is learned into Q"),
        Choose(Empty, Elbow, true, FLDBuildCommand::AnySlot, RestAlive) == ELDGrowthReason::None
        && Outcome.Result == ELDBuildChoiceResult::Learned && Outcome.Slot == 0 && Outcome.StoredReason == ELDGrowthReason::None
        && Out.Actives.Num() == 1 && Out.Actives[0].Id == Elbow && Out.Actives[0].Slot == 0 && Out.PendingBlueprints.IsEmpty()
        && Out.Revision == Empty.Revision);
    bGood &= Test.TestTrue(TEXT("A preferred empty slot is honoured"),
        Choose(Empty, Elbow, true, 2, Safe) == ELDGrowthReason::None && Outcome.Result == ELDBuildChoiceResult::Learned
        && Outcome.Slot == 2 && Out.Actives[0].Slot == 2);
    bGood &= Test.TestTrue(TEXT("While dead the choice is learned into the empty slot (#222)"),
        Choose(Empty, Elbow, true, FLDBuildCommand::AnySlot, Dead) == ELDGrowthReason::None
        && Outcome.Result == ELDBuildChoiceResult::Learned && Outcome.StoredReason == ELDGrowthReason::None
        && Out.Actives.Num() == 1 && Out.PendingBlueprints.IsEmpty());
    bGood &= Test.TestTrue(TEXT("In the return step the choice is learned into the empty slot (#222)"),
        Choose(Empty, Elbow, true, FLDBuildCommand::AnySlot, RestLocked) == ELDGrowthReason::None
        && Outcome.Result == ELDBuildChoiceResult::Learned && Out.Actives.Num() == 1);
    bGood &= Test.TestTrue(TEXT("With Q, W and E learned the choice is stored, saying NoEmptySlot"),
        Choose(Full, NotMad, true, FLDBuildCommand::AnySlot, Safe) == ELDGrowthReason::None
        && Outcome.Result == ELDBuildChoiceResult::StoredAsBlueprint && Outcome.StoredReason == ELDGrowthReason::NoEmptySlot
        && Out.Actives.Num() == 3 && Out.PendingBlueprints == TArray<FName>({NotMad}));
    bGood &= Test.TestTrue(TEXT("A choice that does not ask to learn is stored without a reason"),
        Choose(Empty, Elbow, false, FLDBuildCommand::AnySlot, Safe) == ELDGrowthReason::None
        && Outcome.Result == ELDBuildChoiceResult::StoredAsBlueprint && Outcome.StoredReason == ELDGrowthReason::None);
    const FLDGrowthBuild Holding = GrowthTestBuild(Content, 3, {{Elbow, 0}}, {Seethe});
    const auto Refused = [&](const TCHAR* What, ELDGrowthReason Actual, ELDGrowthReason Expected, const FLDGrowthBuild& From) -> bool
    {
        const bool bReason = GrowthTestReason(Test, What, Actual, Expected);
        const bool bUnchanged = Test.TestTrue(FString::Printf(TEXT("%s changes nothing"), What), Out.Actives.Num() == From.Actives.Num()
            && Out.PendingBlueprints == From.PendingBlueprints && Out.StatPoints == From.StatPoints && Out.Level == From.Level);
        return bReason && bUnchanged;
    };
    bGood &= Refused(TEXT("Choosing a learned active"), Choose(Holding, Elbow, true, FLDBuildCommand::AnySlot, Safe),
        ELDGrowthReason::InvalidOption, Holding);
    bGood &= Refused(TEXT("Choosing a pending blueprint"), Choose(Holding, Seethe, true, FLDBuildCommand::AnySlot, Safe),
        ELDGrowthReason::InvalidOption, Holding);
    bGood &= Refused(TEXT("Choosing an unknown active"), Choose(Holding, FName(TEXT("active_unknown")), true, FLDBuildCommand::AnySlot, Safe),
        ELDGrowthReason::InvalidOption, Holding);
    bGood &= Refused(TEXT("A preferred slot past E"), Choose(Holding, Unplug, true, 3, Safe), ELDGrowthReason::InvalidRequest, Holding);
    bGood &= Refused(TEXT("A preferred slot without asking to learn"), Choose(Holding, Unplug, false, 1, Safe),
        ELDGrowthReason::InvalidRequest, Holding);
    bGood &= Refused(TEXT("A choice after the match closed"), Choose(Holding, Unplug, true, FLDBuildCommand::AnySlot, Closed),
        ELDGrowthReason::PhaseClosed, Holding);
    bGood &= Refused(TEXT("A choice before the first life"), Choose(Holding, Unplug, true, FLDBuildCommand::AnySlot, Unspawned),
        ELDGrowthReason::LifePhaseChanged, Holding);

    // ---- LearnBlueprint: into a named empty slot, never a replacement before PR5 ----
    const auto Learn = [&](const FLDGrowthBuild& From, FName Blueprint, uint8 Target, const LDProgression::FBuildContext& Context)
    {
        return LDProgression::ApplyLearnBlueprint(Content, From, Blueprint, Target, Context, Out);
    };
    bGood &= Test.TestTrue(TEXT("A pending blueprint is learned into the named empty slot and leaves the blueprints"),
        Learn(Holding, Seethe, 2, Safe) == ELDGrowthReason::None && Out.Actives.Num() == 2 && Out.Actives[1].Id == Seethe
        && Out.Actives[1].Slot == 2 && Out.PendingBlueprints.IsEmpty());
    bGood &= Test.TestTrue(TEXT("The rest window allows learning whatever the safe window"), Learn(Holding, Seethe, 1, RestAlive) == ELDGrowthReason::None
        && Out.Actives.Num() == 2);
    bGood &= Test.TestTrue(TEXT("Learning while dead (#222)"), Learn(Holding, Seethe, 1, Dead) == ELDGrowthReason::None
        && Out.Actives.Num() == 2 && Out.PendingBlueprints.IsEmpty());
    bGood &= Test.TestTrue(TEXT("Learning in the return step (#222)"), Learn(Holding, Seethe, 1, RestLocked) == ELDGrowthReason::None
        && Out.Actives.Num() == 2);
    bGood &= Refused(TEXT("Learning into an occupied slot"), Learn(Holding, Seethe, 0, Safe), ELDGrowthReason::SlotOccupied, Holding);
    bGood &= Refused(TEXT("Learning an active that is no pending blueprint"), Learn(Holding, Unplug, 1, Safe), ELDGrowthReason::NoBlueprint,
        Holding);
    bGood &= Refused(TEXT("Learning into a slot past E"), Learn(Holding, Seethe, 3, Safe), ELDGrowthReason::InvalidRequest, Holding);
    bGood &= Refused(TEXT("Learning after the match closed"), Learn(Holding, Seethe, 1, Closed), ELDGrowthReason::PhaseClosed, Holding);

    // ---- AllocatePoints: one atomic step within the unspent points ----
    const auto Allocate = [&](const FLDGrowthBuild& From, int64 XP, const TArray<uint8>& Counts, const LDProgression::FBuildContext& Context)
    {
        return LDProgression::ApplyAllocation(Content, From, XP, Counts, Context, Out);
    };
    bGood &= Test.TestTrue(TEXT("The three opening points are allocated across two stats in one step"),
        Allocate(Empty, 0, {1, 0, 2, 0, 0}, RestAlive) == ELDGrowthReason::None && Out.StatPoints == TArray<int32>({1, 0, 2, 0, 0}));
    const FLDGrowthBuild Spent = Out;
    bGood &= Refused(TEXT("One point more than the unspent ones"), Allocate(Empty, 0, {2, 0, 2, 0, 0}, Safe),
        ELDGrowthReason::NotEnoughPoints, Empty);
    bGood &= Refused(TEXT("Any point once none is left"), Allocate(Spent, 0, {0, 0, 0, 0, 1}, Safe), ELDGrowthReason::NotEnoughPoints, Spent);
    bGood &= Refused(TEXT("An allocation of no point"), Allocate(Empty, 0, {0, 0, 0, 0, 0}, Safe), ELDGrowthReason::InvalidRequest, Empty);
    bGood &= Refused(TEXT("An allocation without a count per stat"), Allocate(Empty, 0, {1, 0, 0, 0}, Safe), ELDGrowthReason::InvalidRequest,
        Empty);
    bGood &= Test.TestTrue(TEXT("Allocating in the return step (#222)"),
        Allocate(Empty, 0, {1, 0, 0, 0, 0}, RestLocked) == ELDGrowthReason::None && Out.StatPoints == TArray<int32>({1, 0, 0, 0, 0}));
    bGood &= Refused(TEXT("Allocating after the match closed"), Allocate(Empty, 0, {1, 0, 0, 0, 0}, Closed), ELDGrowthReason::PhaseClosed,
        Empty);
    bGood &= Test.TestTrue(TEXT("A dead contender allocates during the death wait"),
        Allocate(Empty, 0, {0, 0, 0, 3, 0}, Dead) == ELDGrowthReason::None && Out.StatPoints == TArray<int32>({0, 0, 0, 3, 0}));
    const FLDGrowthBuild Top = GrowthTestBuild(Content, 16, {}, {}, {40, 0, 0, 0, 8});
    bGood &= Test.TestTrue(TEXT("The XP grant past level 16 is allocated like any other point"),
        Allocate(Top, 6140, {0, 3, 0, 0, 0}, Safe) == ELDGrowthReason::None && Out.StatPoints == TArray<int32>({40, 3, 0, 0, 8}));
    bGood &= Refused(TEXT("Points not yet granted past level 16"), Allocate(Top, 5739, {0, 1, 0, 0, 0}, Safe),
        ELDGrowthReason::NotEnoughPoints, Top);
    bGood &= Refused(TEXT("An allocation on a build that spent more than it earned"),
        Allocate(GrowthTestBuild(Content, 1, {}, {}, {4, 0, 0, 0, 0}), 0, {0, 1, 0, 0, 0}, Safe), ELDGrowthReason::AuthorityFault,
        GrowthTestBuild(Content, 1, {}, {}, {4, 0, 0, 0, 0}));
    return bGood;
}

// ---- Skill growth: G(L) and the rank scales on an active's fixed amounts and ratios, never on momentum or durations ----
bool GrowthTestRunSkillGrowth(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!GrowthTestReadFixture(Test, Catalog))
    {
        return false;
    }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const int64 Step = Content.Parameters.SkillGrowthPerLevelBp;
    const FLDDemoSkillRankParameters& Ranks = Content.Parameters.SkillRanks;
    bool bGood = Test.TestTrue(TEXT("The approved growth step is 4% per level"), Step == 400);
    bGood &= Test.TestTrue(TEXT("G(1)=1.0, G(5)=1.16, G(10)=1.36, G(16)=1.6; no level 0"),
        LDSkillGrowth::FactorBp(Step, 1) == 10000
        && LDSkillGrowth::FactorBp(Step, 5) == 11600
        && LDSkillGrowth::FactorBp(Step, 10) == 13600
        && LDSkillGrowth::FactorBp(Step, 16) == 16000
        && LDSkillGrowth::FactorBp(Step, 0) == 0);
    int64 Grown = 0;
    bGood &= Test.TestTrue(TEXT("A grown amount floors to P2"), LDSkillGrowth::GrowP2(6001, 16000, Grown) && Grown == 9601);
    bGood &= Test.TestFalse(TEXT("Overflow is refused"), LDSkillGrowth::GrowP2(MAX_int64 / 2, 23500, Grown));

    FLDDemoEffectDefinition Damage;
    Damage.Opcode = uint8(ELDDemoEffectOp::Damage);
    Damage.BaseP2 = 6000; Damage.ADRatioBp = 5000; Damage.DurationMs = 1000; Damage.RatioBp = 2500;
    FLDDemoEffectDefinition Grant;
    Grant.Opcode = uint8(ELDDemoEffectOp::MomentumGain);
    Grant.BaseP2 = 1200;
    Grant.LimitP2 = 1200;
    FLDDemoEffectDefinition Timed;
    Timed.Opcode = uint8(ELDDemoEffectOp::TimedStatBonus);
    Timed.DurationMs = 3000;
    Timed.Stats = {{ELDDemoBonusStat::ArmorFlat, 1200, {}}, {ELDDemoBonusStat::AttackSpeedBonusRatio, 3500, {}}};
    FLDDemoAbilityValues Authored;
    Authored.MomentumCostP2 = 6000; Authored.CooldownMs = 12000;
    Authored.Effects = {Damage, Grant, Timed};
    FLDDemoAbilityValues At5;
    if (!Test.TestTrue(TEXT("A value set grows at level 5"), LDSkillGrowth::GrowValues(Authored, Ranks, Step, 5, 1, At5)))
    {
        return false;
    }
    bGood &= Test.TestTrue(TEXT("The base amount grows 1.16x; coefficients, ratios and durations do not at rank 1"),
        At5.Effects[0].BaseP2 == 6960 && At5.Effects[0].ADRatioBp == 5000 && At5.Effects[0].DurationMs == 1000 && At5.Effects[0].RatioBp == 2500);
    bGood &= Test.TestEqual(TEXT("A momentum grant does not grow"), At5.Effects[1].BaseP2, int64(1200));
    bGood &= Test.TestTrue(TEXT("A timed bonus grows its points, not its ratios or duration"), At5.Effects[2].Stats[0].Amount == 1392
        && At5.Effects[2].Stats[1].Amount == 3500 && At5.Effects[2].DurationMs == 3000);
    bGood &= Test.TestTrue(TEXT("Momentum cost and cooldown never grow"), At5.MomentumCostP2 == 6000 && At5.CooldownMs == 12000);
    FLDDemoAbilityValues Rank3;
    bGood &= Test.TestTrue(TEXT("Rank 3 at level 5: base x G x 1.7, ratio x 1.5, momentum and durations unchanged"),
        LDSkillGrowth::GrowValues(Authored, Ranks, Step, 5, 3, Rank3) && Rank3.Effects[0].BaseP2 == 11832
        && Rank3.Effects[0].ADRatioBp == 7500 && Rank3.Effects[0].DurationMs == 1000 && Rank3.Effects[1].BaseP2 == 1200
        && Rank3.MomentumCostP2 == 6000 && Rank3.CooldownMs == 12000);
    bGood &= Test.TestFalse(TEXT("Rank 0 and rank 4 are no ranks"), LDSkillGrowth::GrowValues(Authored, Ranks, Step, 5, 0, Rank3)
        || LDSkillGrowth::GrowValues(Authored, Ranks, Step, 5, 4, Rank3));

    // The snapshot serves every active's one value set for every level, grown by the approved step, and refuses anything else.
    for (const FLDDemoAbilityDefinition& Ability : Content.Abilities)
    {
        for (int32 Level = 1; Level <= Content.Progression.MaxLevel; ++Level)
        {
            const FLDDemoAbilityValues* Served = Catalog->FindValues(Ability, uint8(Level), ELDSkillBranch::None);
            FLDDemoAbilityValues Expected;
            const bool bExpected = LDSkillGrowth::GrowValues(Ability.Values, Ranks, Step, uint8(Level), 1, Expected);
            bool bSame = Served && bExpected && Served->Effects.Num() == Expected.Effects.Num()
                && Served->MomentumCostP2 == Ability.Values.MomentumCostP2 && Served->CooldownMs == Ability.Values.CooldownMs;
            for (int32 Index = 0; bSame && Index < Expected.Effects.Num(); ++Index)
            {
                bSame = Served->Effects[Index].BaseP2 == Expected.Effects[Index].BaseP2;
            }
            if (!bSame)
            {
                bGood &= Test.TestTrue(FString::Printf(TEXT("%s at level %d is served grown"), *Ability.Id, Level), false);
            }
        }
        bGood &= Test.TestNull(Ability.Id + TEXT(" has no level 0 values"), Catalog->FindValues(Ability, 0, ELDSkillBranch::None));
        bGood &= Test.TestNull(Ability.Id + TEXT(" has no values past the top level"),
            Catalog->FindValues(Ability, uint8(Content.Progression.MaxLevel + 1), ELDSkillBranch::None));
    }
    FLDDemoAbilityDefinition Stranger;
    Stranger.Values = Authored;
    bGood &= Test.TestNull(TEXT("An ability outside the snapshot is refused"), Catalog->FindValues(Stranger, 1, ELDSkillBranch::None));
    return bGood;
}

}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoGrowthWireTest, "Lockdown.Rules.DemoGrowthWire",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoGrowthWireTest::RunTest(const FString& Parameters)
{
    return GrowthTestRunWire(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoGrowthRequestsTest, "Lockdown.Rules.DemoGrowthRequests",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoGrowthRequestsTest::RunTest(const FString& Parameters)
{
    return GrowthTestRunRequests(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoGrowthProgressionTest, "Lockdown.Rules.DemoGrowthProgression",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoGrowthProgressionTest::RunTest(const FString& Parameters)
{
    const bool bProgression = GrowthTestRunProgression(*this);
    const bool bFixture = GrowthTestRunDevFixture(*this);
    return bProgression && bFixture;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoGrowthOpeningTest, "Lockdown.Rules.DemoGrowthOpening",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoGrowthOpeningTest::RunTest(const FString& Parameters)
{
    return GrowthTestRunOpening(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoGrowthOpeningPoolTest, "Lockdown.Rules.DemoGrowthOpeningPool",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoGrowthOpeningPoolTest::RunTest(const FString& Parameters)
{
    return GrowthTestRunOpeningPool(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoGrowthPrivacySchemaTest, "Lockdown.Rules.DemoGrowthPrivacySchema",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoGrowthPrivacySchemaTest::RunTest(const FString& Parameters)
{
    return GrowthTestRunPrivacy(*this);
}

// #198: the legality matrix (rest window, rest steps with builds locked, field alive inside or past the safe window, dead,
// closed) and the atomic build changes behind ActiveChoice, LearnBlueprint and AllocatePoints.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoGrowthBuildRulesTest, "Lockdown.Rules.DemoGrowthBuildRules",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoGrowthBuildRulesTest::RunTest(const FString& Parameters)
{
    return GrowthTestRunBuildRules(*this);
}

// #198: an active's fixed amounts grow with its owner's level, G(L) = 1 + 0.15 x min(L-1, 9) + 0.075 x max(L-10, 0).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoGrowthSkillGrowthTest, "Lockdown.Rules.DemoGrowthSkillGrowth",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoGrowthSkillGrowthTest::RunTest(const FString& Parameters)
{
    return GrowthTestRunSkillGrowth(*this);
}

// DEV test commands (#78): shape, the fixture gate, admission through the growth request stream, the Transactions commit
// of XP grants through the reward composite, stale match/life and Left refusals, replay without a second commit, cooldown
// reset on the persistent tracks, the #198 build ops and the pure refill/reset parts; then the map-event reward identity
// (D26) and a reward to a contender who left after the locked fact, on the same growth domain.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoDevTestCommandsTest, "Lockdown.Rules.DemoDevTestCommands",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoDevTestCommandsTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!GrowthTestReadFixture(*this, Catalog))
    {
        return false;
    }
    const FLDDemoProgressionDefinition& Progression = Catalog->Get().Progression;
    if (!TestTrue(TEXT("The catalog has a level-2 threshold that two positive grants can stay below"),
        Progression.XPThresholds.Num() >= 2 && Progression.XPThresholds[1] > 2))
    {
        return false;
    }
    // Two DEV grants that together stay one XP below level 2: request 1, then request 2 up to SubLevelXP.
    const int64 SubLevelXP = Progression.XPThresholds[1] - 1;
    const int64 FirstGrantXP = SubLevelXP / 2;

    // ---- Shape ----
    const auto Command = [](uint32 Generation, uint32 Life, uint64 RequestId, ELDDevTestOp Op, int64 Amount)
    {
        FLDDevTestCommand Out;
        Out.Generation = Generation;
        Out.Life = Life;
        Out.RequestId = RequestId;
        Out.Op = Op;
        Out.Amount = Amount;
        return Out;
    };
    const auto Named = [&Command](uint32 Generation, uint64 RequestId, ELDDevTestOp Op, const TCHAR* Id, int64 Amount = 0, uint8 Slot = 0)
    {
        FLDDevTestCommand Out = Command(Generation, 1, RequestId, Op, Amount);
        FLDDefinitionWire::Encode(FName(Id), Out.Definition);
        Out.Slot = Slot;
        return Out;
    };
    for (int64 Enabled : {int64(0), int64(1)})
    {
        GrowthTestReason(*this, TEXT("Peaceful mode accepts an explicit on/off state"),
            LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::SetPeaceful, Enabled)), ELDGrowthReason::None);
    }
    GrowthTestReason(*this, TEXT("Peaceful mode rejects values outside the boolean domain"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::SetPeaceful, 2)), ELDGrowthReason::NumericDomain);
    TestTrue(TEXT("Skipping preparation is host-only; teleport and peaceful mode are owner-only"),
        LDDevTest::IsMatchWide(ELDDevTestOp::SkipPreparation) && !LDDevTest::IsMatchWide(ELDDevTestOp::SetPeaceful)
        && !LDDevTest::IsMatchWide(ELDDevTestOp::TeleportToCamera));
    for (const auto Op : {ELDDevTestOp::SetInvulnerable, ELDDevTestOp::SetCountdownPaused})
    {
        for (int64 Enabled : {int64(0), int64(1)})
        { GrowthTestReason(*this, TEXT("Run-map controls accept explicit on/off state"), LDDevTest::ValidateShape(Command(1, 1, 1, Op, Enabled)), ELDGrowthReason::None); }
        GrowthTestReason(*this, TEXT("Run-map controls refuse non-boolean amounts"), LDDevTest::ValidateShape(Command(1, 1, 1, Op, 2)), ELDGrowthReason::NumericDomain);
    }
    TestTrue(TEXT("Countdown is host-only while health protection is owner-only"),
        LDDevTest::IsMatchWide(ELDDevTestOp::SetCountdownPaused) && !LDDevTest::IsMatchWide(ELDDevTestOp::SetInvulnerable));
    auto CameraCommand = Command(1, 1, 1, ELDDevTestOp::TeleportToCamera, 0);
    CameraCommand.CameraPosition = FVector(100, 200, 300);
    GrowthTestReason(*this, TEXT("A bounded camera position is accepted"), LDDevTest::ValidateShape(CameraCommand), ELDGrowthReason::None);
    auto DifferentCamera = CameraCommand;
    DifferentCamera.CameraPosition.X += 1;
    TestFalse(TEXT("The request replay identity includes camera position"), CameraCommand.SameTerms(DifferentCamera));
    CameraCommand.Op = ELDDevTestOp::SkipPreparation;
    GrowthTestReason(*this, TEXT("Other commands cannot smuggle a camera position"), LDDevTest::ValidateShape(CameraCommand), ELDGrowthReason::InvalidRequest);
    CameraCommand.Op = ELDDevTestOp::TeleportToCamera;
    CameraCommand.CameraPosition.X = std::numeric_limits<double>::infinity();
    GrowthTestReason(*this, TEXT("Nonfinite teleport destinations are refused"), LDDevTest::ValidateShape(CameraCommand), ELDGrowthReason::InvalidRequest);
    GrowthTestReason(*this, TEXT("A positive XP grant is a valid shape"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::GrantExperience, 5)), ELDGrowthReason::None);
    GrowthTestReason(*this, TEXT("Request id 0 is refused"),
        LDDevTest::ValidateShape(Command(1, 1, 0, ELDDevTestOp::GrantExperience, 5)), ELDGrowthReason::InvalidRequest);
    GrowthTestReason(*this, TEXT("An unknown op is refused, not mapped to a neighbour"),
        LDDevTest::ValidateShape(Command(1, 1, 1, static_cast<ELDDevTestOp>(99), 0)), ELDGrowthReason::InvalidRequest);
    // #144 retired GrantGold (2), BuyItem (6) and SellItem (7), #198 LearnOption (5); their numbers are unknown ops, never reused.
    for (const uint8 Retired : {uint8(2), uint8(5), uint8(6), uint8(7)})
    {
        GrowthTestReason(*this, FString::Printf(TEXT("Retired op %u is refused as unknown"), uint32(Retired)),
            LDDevTest::ValidateShape(Command(1, 1, 1, static_cast<ELDDevTestOp>(Retired), 5)), ELDGrowthReason::InvalidRequest);
        TestFalse(FString::Printf(TEXT("Retired op %u is no known op"), uint32(Retired)), LDDevTest::IsKnownOp(static_cast<ELDDevTestOp>(Retired)));
    }
    GrowthTestReason(*this, TEXT("A zero grant is refused"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::GrantExperience, 0)), ELDGrowthReason::NumericDomain);
    GrowthTestReason(*this, TEXT("A negative grant is refused"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::GrantExperience, -3)), ELDGrowthReason::NumericDomain);
    GrowthTestReason(*this, TEXT("A refill with an amount is refused"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::RefillResources, 1)), ELDGrowthReason::NumericDomain);
    GrowthTestReason(*this, TEXT("A cooldown reset without an amount is a valid shape"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::ResetCooldowns, 0)), ELDGrowthReason::None);
    TestFalse(TEXT("Commands that differ only in amount have different terms"),
        Command(1, 1, 1, ELDDevTestOp::GrantExperience, 5).SameTerms(Command(1, 1, 1, ELDDevTestOp::GrantExperience, 6)));
    const auto Attribute = [&Command](uint64 RequestId, ELDDemoBonusStat Stat, int64 Amount, uint32 Generation = 1)
    {
        FLDDevTestCommand Out = Command(Generation, 1, RequestId, ELDDevTestOp::SetAttribute, Amount);
        Out.Stat = uint8(Stat);
        return Out;
    };
    GrowthTestReason(*this, TEXT("A DEV attribute term of 0 (removal) is a valid shape"),
        LDDevTest::ValidateShape(Attribute(1, ELDDemoBonusStat::CritChanceBonusRatio, 0)), ELDGrowthReason::None);
    GrowthTestReason(*this, TEXT("A negative DEV attribute term is refused"),
        LDDevTest::ValidateShape(Attribute(1, ELDDemoBonusStat::ADFlat, -1)), ELDGrowthReason::NumericDomain);
    GrowthTestReason(*this, TEXT("The timed-only ADBonusRatio is no DEV attribute stat"),
        LDDevTest::ValidateShape(Attribute(1, ELDDemoBonusStat::ADBonusRatio, 100)), ELDGrowthReason::InvalidRequest);
    GrowthTestReason(*this, TEXT("A stat outside the enum is refused"),
        LDDevTest::ValidateShape(Attribute(1, static_cast<ELDDemoBonusStat>(40), 100)), ELDGrowthReason::InvalidRequest);
    FLDDevTestCommand ClearNamed = Command(1, 1, 1, ELDDevTestOp::ClearAttributes, 0);
    ClearNamed.Stat = uint8(ELDDemoBonusStat::APFlat);
    GrowthTestReason(*this, TEXT("Only SetAttribute names a stat"), LDDevTest::ValidateShape(ClearNamed), ELDGrowthReason::InvalidRequest);
    GrowthTestReason(*this, TEXT("A clear with an amount is refused"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::ClearAttributes, 5)), ELDGrowthReason::NumericDomain);
    TestFalse(TEXT("Commands that differ only in stat have different terms"),
        Attribute(1, ELDDemoBonusStat::ADFlat, 5).SameTerms(Attribute(1, ELDDemoBonusStat::APFlat, 5)));
    // #198 build ops: a blueprint and a learn name an active, an allocation a stat and a positive amount.
    GrowthTestReason(*this, TEXT("A blueprint grant naming an active is a valid shape"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::GrantBlueprint, TEXT("active_seethe"))), ELDGrowthReason::None);
    GrowthTestReason(*this, TEXT("A blueprint grant names a definition"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::GrantBlueprint, 0)), ELDGrowthReason::InvalidRequest);
    GrowthTestReason(*this, TEXT("A blueprint grant names no slot"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::GrantBlueprint, TEXT("active_seethe"), 0, 1)), ELDGrowthReason::InvalidRequest);
    GrowthTestReason(*this, TEXT("A learn into E is a valid shape"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::LearnActive, TEXT("active_seethe"), 0, 3)), ELDGrowthReason::None);
    GrowthTestReason(*this, TEXT("A learn names slot 0..3"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::LearnActive, TEXT("active_seethe"), 0, 4)), ELDGrowthReason::InvalidRequest);
    GrowthTestReason(*this, TEXT("A learn names a definition"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::LearnActive, 0)), ELDGrowthReason::InvalidRequest);
    GrowthTestReason(*this, TEXT("A learn carries no amount"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::LearnActive, TEXT("active_seethe"), 1)), ELDGrowthReason::NumericDomain);
    GrowthTestReason(*this, TEXT("An allocation of a positive amount to a stat is a valid shape"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::AllocatePoints, TEXT("stat_strength"), 2)), ELDGrowthReason::None);
    GrowthTestReason(*this, TEXT("An allocation of no point is refused"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::AllocatePoints, TEXT("stat_strength"), 0)), ELDGrowthReason::NumericDomain);
    GrowthTestReason(*this, TEXT("An allocation names a stat"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::AllocatePoints, 2)), ELDGrowthReason::InvalidRequest);
    GrowthTestReason(*this, TEXT("A skill point grant names no amount"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::GrantSkillPoint, 1)), ELDGrowthReason::NumericDomain);
    GrowthTestReason(*this, TEXT("Momentum 0 is a valid shape"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::SetMomentum, 0)), ELDGrowthReason::None);
    GrowthTestReason(*this, TEXT("Negative momentum is refused"),
        LDDevTest::ValidateShape(Command(1, 1, 1, ELDDevTestOp::SetMomentum, -1)), ELDGrowthReason::NumericDomain);
    TestTrue(TEXT("The skill point and momentum ops are owner-only"), !LDDevTest::IsMatchWide(ELDDevTestOp::GrantSkillPoint) && !LDDevTest::IsMatchWide(ELDDevTestOp::SetMomentum));
    GrowthTestReason(*this, TEXT("Only the build ops name a definition"),
        LDDevTest::ValidateShape(Named(1, 1, ELDDevTestOp::ResetCooldowns, TEXT("active_seethe"))), ELDGrowthReason::InvalidRequest);

    // ---- Pure combat parts ----
    FLDBodyCombatState::FResources Pool;
    Pool.HpP2 = 40;
    Pool.MaxHpP2 = 100;
    Pool.MomentumP2 = 0;
    Pool.ShieldP2 = 7;
    Pool.Revision = 3;
    TestTrue(TEXT("A refill reports a change"), ALDCombatDirector::DevRefillPool(Pool, 60));
    TestTrue(TEXT("A refill sets HP to its maximum and momentum to the given bar, keeps the shield and advances the revision once"),
        Pool.HpP2 == 100 && Pool.MomentumP2 == 60 && Pool.ShieldP2 == 7 && Pool.Revision == 4);
    TestFalse(TEXT("A full pool refills without a change or a revision"), ALDCombatDirector::DevRefillPool(Pool, 60) || Pool.Revision != 4);
    {
        FLDBodyCombatState::FResources Bar;
        Bar.MomentumP2 = 4000;
        Bar.Revision = 7;
        int64 Micro = 33;
        bool bChanged = true;
        TestTrue(TEXT("Momentum past the maximum is refused and nothing changes"),
            !ALDCombatDirector::DevSetMomentumPool(Bar, Micro, 101, 10000, bChanged) && !bChanged
            && Bar.MomentumP2 == 4000 && Bar.Revision == 7 && Micro == 33);
        TestTrue(TEXT("Negative momentum is refused and nothing changes"),
            !ALDCombatDirector::DevSetMomentumPool(Bar, Micro, -1, 10000, bChanged) && !bChanged && Bar.MomentumP2 == 4000);
        TestTrue(TEXT("Momentum to the maximum advances the revision once and clears the remainder"),
            ALDCombatDirector::DevSetMomentumPool(Bar, Micro, 100, 10000, bChanged) && bChanged
            && Bar.MomentumP2 == 10000 && Bar.Revision == 8 && Micro == 0);
        TestTrue(TEXT("Momentum to 0 is accepted"),
            ALDCombatDirector::DevSetMomentumPool(Bar, Micro, 0, 10000, bChanged) && bChanged && Bar.MomentumP2 == 0 && Bar.Revision == 9);
        TestTrue(TEXT("The same momentum again changes nothing"),
            ALDCombatDirector::DevSetMomentumPool(Bar, Micro, 0, 10000, bChanged) && !bChanged && Bar.Revision == 9);
    }
    TArray<FLDCombatTrack> Tracks;
    FLDCombatTrack& Cooling = Tracks.AddDefaulted_GetRef();
    Cooling.IssuedCooldownId = FGuid(0xD7, 0, 0, 1);
    Cooling.Kind = ELDCombatSourceKind::Learned;
    Cooling.ReadyAtMs = 9000;
    Cooling.LastDurationMs = 8000;
    FLDCombatTrack& Ready = Tracks.AddDefaulted_GetRef();
    Ready.IssuedCooldownId = FGuid(0xD7, 0, 0, 2);
    Ready.ReadyAtMs = 500;
    TestEqual(TEXT("Only the cooling track is reset"), ALDCombatDirector::DevResetTracks(Tracks, 1000), 1);
    TestTrue(TEXT("The reset track is ready now and keeps identity, kind and last duration"),
        Tracks[0].ReadyAtMs == 1000 && Tracks[0].IssuedCooldownId == FGuid(0xD7, 0, 0, 1)
        && Tracks[0].Kind == ELDCombatSourceKind::Learned && Tracks[0].LastDurationMs == 8000);
    TestEqual(TEXT("A track already ready keeps its earlier end"), Tracks[1].ReadyAtMs, int64(500));
    TArray<FLDDemoStatBonus> Layer;
    TestTrue(TEXT("A first DEV term is a change"), ALDCombatDirector::DevApplyAttribute(Layer, false, ELDDemoBonusStat::MoveSpeedBonusRatio, 500));
    TestTrue(TEXT("A second DEV term is a change"), ALDCombatDirector::DevApplyAttribute(Layer, false, ELDDemoBonusStat::ADFlat, 2000));
    TestTrue(TEXT("Range travels as whole cm"), ALDCombatDirector::DevApplyAttribute(Layer, false, ELDDemoBonusStat::AttackRangeCmFlat, 50));
    TestTrue(TEXT("DEV terms stay sorted by stat, range as a Cm rational with no Amount"),
        Layer.Num() == 3 && Layer[0].Stat == ELDDemoBonusStat::ADFlat && Layer[0].Amount == 2000
        && Layer[1].Stat == ELDDemoBonusStat::AttackRangeCmFlat && Layer[1].Amount == 0 && Layer[1].Cm.Numerator == 50
        && Layer[1].Cm.Denominator == 1 && Layer[2].Stat == ELDDemoBonusStat::MoveSpeedBonusRatio);
    TestFalse(TEXT("The same term again is no change"), ALDCombatDirector::DevApplyAttribute(Layer, false, ELDDemoBonusStat::ADFlat, 2000));
    TestTrue(TEXT("A new amount replaces the stat's term"), ALDCombatDirector::DevApplyAttribute(Layer, false, ELDDemoBonusStat::ADFlat, 300)
        && Layer.Num() == 3 && Layer[0].Amount == 300);
    TestTrue(TEXT("Amount 0 removes only that stat's term"), ALDCombatDirector::DevApplyAttribute(Layer, false, ELDDemoBonusStat::ADFlat, 0)
        && Layer.Num() == 2 && Layer[0].Stat == ELDDemoBonusStat::AttackRangeCmFlat);
    TestFalse(TEXT("Removing an absent term is no change"), ALDCombatDirector::DevApplyAttribute(Layer, false, ELDDemoBonusStat::APFlat, 0));
    TestTrue(TEXT("A clear empties the layer"), ALDCombatDirector::DevApplyAttribute(Layer, true, ELDDemoBonusStat::ADFlat, 0) && Layer.IsEmpty());
    TestFalse(TEXT("Clearing an empty layer is no change"), ALDCombatDirector::DevApplyAttribute(Layer, true, ELDDemoBonusStat::ADFlat, 0));

    // ---- Pure projection: the DEV layer is its own additive row ----
    const auto DevTerm = [](ELDDemoBonusStat Stat, int64 Amount)
    {
        FLDDemoStatBonus Out;
        Out.Stat = Stat;
        if (Stat == ELDDemoBonusStat::AttackRangeCmFlat) { Out.Cm.Numerator = Amount; Out.Cm.Denominator = 1; }
        else { Out.Amount = Amount; }
        return Out;
    };
    const auto ProjectWith = [&Catalog](TArray<FLDDemoStatBonus> Dev, TArray<FLDStatPointsValue> Points = {})
    {
        FLDAttributeBuildValues Values(1, MoveTemp(Points));
        Values.DevBonuses = MoveTemp(Dev);
        return LDAttributeProjection::Project(Values, *Catalog);
    };
    const FLDAttributeProjectionResult Plain = ProjectWith({});
    const FLDAttributeProjectionResult WithDev = ProjectWith({DevTerm(ELDDemoBonusStat::ADFlat, 2000),
        DevTerm(ELDDemoBonusStat::AttackSpeedBonusRatio, 2500)});
    if (!TestTrue(TEXT("Level-1 projections with and without a DEV layer succeed"), Plain.IsSuccess() && WithDev.IsSuccess()))
    {
        return false;
    }
    const FLDAttributeProjection& PlainValue = Plain.Value.GetValue();
    const FLDAttributeProjection& DevValue = WithDev.Value.GetValue();
    const FLDAttributeContributions& DevAD = DevValue.Contributions[int32(ELDProjectedAttribute::AD)];
    TestTrue(TEXT("DEV AD +20 points adds exactly 2000 P2 and shows as the Dev row, not as a build source"),
        DevValue.Final.ADP2 == PlainValue.Final.ADP2 + 2000 && DevAD.Dev.Flat.Numerator == 20 && DevAD.Dev.Flat.Denominator == 1
        && DevAD.PermanentChoices.Flat.Numerator == 0);
    const FLDAttributeContributions& DevSpeed = DevValue.Contributions[int32(ELDProjectedAttribute::AttackSpeed)];
    TestTrue(TEXT("A DEV ratio is an additive ratio of the Dev row"),
        DevSpeed.Dev.AdditiveRatio.Numerator * 4 == DevSpeed.Dev.AdditiveRatio.Denominator
        && DevValue.Final.MaxHPP2 == PlainValue.Final.MaxHPP2);
    FLDTemporaryAttributeTerms Timed;
    FLDDemoStatBonus TimedAD;
    TimedAD.Stat = ELDDemoBonusStat::ADFlat;
    TimedAD.Amount = 100;
    Timed.Bonuses.Add(TimedAD);
    const FLDAttributeProjectionResult TimedDev = LDAttributeProjection::ApplyTemporary(DevValue, Timed, *Catalog);
    TestTrue(TEXT("Temporary terms stack on top of the DEV row"),
        TimedDev.IsSuccess() && TimedDev.Value->Final.ADP2 == DevValue.Final.ADP2 + 100);
    const auto ProjectionError = [this](const TCHAR* What, const FLDAttributeProjectionResult& Result, ELDAttributeProjectionError Expected)
    {
        TestEqual(What, int32(Result.Error.Code), int32(Expected));
    };
    ProjectionError(TEXT("A stat named twice in the DEV layer"),
        ProjectWith({DevTerm(ELDDemoBonusStat::ADFlat, 1), DevTerm(ELDDemoBonusStat::ADFlat, 2)}), ELDAttributeProjectionError::DuplicateSource);
    ProjectionError(TEXT("ADBonusRatio in the DEV layer"), ProjectWith({DevTerm(ELDDemoBonusStat::ADBonusRatio, 100)}),
        ELDAttributeProjectionError::InputDomain);
    ProjectionError(TEXT("A negative DEV term"), ProjectWith({DevTerm(ELDDemoBonusStat::APFlat, -100)}),
        ELDAttributeProjectionError::InputDomain);
    const FLDDemoContentParameters& Bounds = Catalog->Get().Parameters;
    ProjectionError(TEXT("A DEV term past the catalog maximum refuses rather than clamps"),
        ProjectWith({DevTerm(ELDDemoBonusStat::MaxHPFlat, Bounds.MaxHP.MaxP2)}), ELDAttributeProjectionError::OutOfBounds);

    // ---- Authority: isolated match with the growth domain ----
    const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
    if (!TestNotNull(TEXT("Isolated DEV test world"), World)) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };
    auto* Mode = World->SpawnActor<ALDGameMode>();
    auto* Public = World->SpawnActor<ALDGameState>();
    auto* Driver = World->SpawnActor<ALDCombatDirector>();
    auto* Growth = World->SpawnActor<ALDGrowthDirector>();
    auto* Development = World->SpawnActor<ALDDevelopmentDirector>();
    if (!Mode || !Public || !Driver || !Growth || !Development) { AddError(TEXT("Fixture actors failed to spawn")); return false; }
    Mode->bDemoWorld = Mode->bEntryAccepted = Mode->bAuthorityInitialized = true;
    Mode->GameState = Public;
    // The directors resolve the core through the world's authority game mode, exactly as in a hosted match.
    World->CopyGameState(Mode, Public);
    Mode->MatchContext = {4, FGuid::NewGuid()};
    Mode->MatchPhase = ELDMatchPhase::Development;
    Mode->Combat = Driver;
    Mode->Growth = Growth;
    Mode->Development = Development;
    Mode->DemoContent = Catalog;
    Mode->AuthorityStep = {Mode->MatchContext, 1, 0, 0};
    const FGuid Tester(0xD7, 0, 0, 0x10);
    const FGuid Leaver(0xD7, 0, 0, 0x20);
    for (const FGuid& Id : {Tester, Leaver})
    {
        auto& Life = Mode->Lives.Add(Id);
        Life.Kind = ELDVictimKind::Contender;
        Life.Phase = Id == Leaver ? ELDLifePhase::Left : ELDLifePhase::Unspawned;
        Life.Life = 1;
        Life.Revision = 2;
    }
    FString Error;
    Growth->Match = Mode->MatchContext;
    Growth->Roster = {Tester, Leaver};
    Growth->Content = Catalog;
    if (!TestTrue(TEXT("Growth opens for the roster"), Development->BeginMatch(Mode->MatchContext, Growth->Roster, Catalog, Error)))
    { AddError(Error); return false; }
    // The tester's persistent combat record: one learned track still cooling down, another one already ready.
    FLDCombatEntityRecord& CombatRecord = Driver->Records.Add(Tester);
    CombatRecord.Kind = ELDVictimKind::Contender;
    CombatRecord.Entity = Tester;
    CombatRecord.Build.Level = 1;
    CombatRecord.Projection = PlainValue;
    FLDCombatTrack& Learned = CombatRecord.Tracks.AddDefaulted_GetRef();
    Learned.IssuedCooldownId = FGuid(0xD7, 0, 1, 1);
    Learned.Kind = ELDCombatSourceKind::Learned;
    Learned.ReadyAtMs = 60000;
    FLDCombatTrack& Spent = CombatRecord.Tracks.AddDefaulted_GetRef();
    Spent.IssuedCooldownId = FGuid(0xD7, 0, 1, 2);
    Spent.Kind = ELDCombatSourceKind::Learned;
    Spent.ReadyAtMs = 0;
    World->Tick(LEVELTICK_TimeOnly, .1f);

    // One 100 ms tick of native time; every boundary below advances 1 ms inside it.
    int64 StepAtMs = 0;
    const auto RunPhase = [&](ELDCommitPhase Phase, TFunctionRef<bool(const FLDGameplayWritePermit&)> Execute)
    {
        StepAtMs += 1;
        Error.Reset();
        const ELDCommitReject Begin = Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, StepAtMs);
        if (Begin != ELDCommitReject::None)
        {
            AddError(FString::Printf(TEXT("The boundary at %lld ms did not begin: reject %d"), StepAtMs, int32(Begin)));
            return false;
        }
        // Native motion of this fixture: every registered living body moved in the open step.
        const bool Ran = Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [&](const FLDGameplayWritePermit&)
            {
                for (auto& Pair : Mode->Lives) { Pair.Value.CompletedMotionStep = Mode->AuthorityStep.StepSerial; }
                return true;
            }, Error)
            && Mode->ExecuteAuthorityPhase(*Driver, Phase, Execute, Error)
            && Mode->FinishAuthorityStep(*Driver, Error);
        if (!Ran) { AddError(FString::Printf(TEXT("Boundary phase %u failed: %s"), uint32(Phase), *Error)); }
        return Ran;
    };
    const auto RunTransactions = [&]()
    {
        return RunPhase(ELDCommitPhase::Transactions,
            [&](const FLDGameplayWritePermit& Permit) { return Growth->ProcessTransactions(Permit, Error); });
    };
    const auto XP = [&](const FGuid& Id) { const FLDProgressionState* P = Development->FindProgression(Id); return P ? P->CumulativeXP : -1; };
    const auto Status = [&](const FString& What, const FLDDevTestResult& Result, ELDAdmissionStatus Expected, ELDGrowthReason Reason)
    {
        GrowthTestEnum(*this, What + TEXT(" (status)"), Result.Status, Expected);
        GrowthTestReason(*this, What + TEXT(" (reason)"), LDGrowthWire::Reason(Result.Reason), Reason);
    };
    const auto LastReceipt = [&](const FGuid& Id) -> const FLDDevTestReceipt*
    {
        const auto* Record = Growth->DevTests.Find(Id);
        return Record && !Record->Unpublished.IsEmpty() ? &Record->Unpublished.Last() : nullptr;
    };
    const uint32 Gen = Mode->MatchContext.Generation;

    // The gate: the rules run carries no -LDDevGrowthFixture switch, so the public entry admits nothing and says why.
    TestFalse(TEXT("The rules run carries no -LDDevGrowthFixture switch"), LDDevGrowthFixture::IsSwitchPresent());
    const FLDDevTestResult Gated = Growth->QueueDevTest(Tester, Command(Gen, 1, 1, ELDDevTestOp::GrantExperience, FirstGrantXP), true);
    Status(TEXT("Without the switch a DEV test command is refused"), Gated, ELDAdmissionStatus::AdmissionRejected,
        ELDGrowthReason::NotAuthority);
    TestTrue(TEXT("The refusal names the switch and no stream was opened"),
        Gated.Detail.Contains(TEXT("-LDDevGrowthFixture")) && !Growth->DevTests.Contains(Tester));

    // Admission behind the gate.
    Status(TEXT("A command of another match"),
        Growth->AdmitDevTest(Tester, Command(Gen + 1, 1, 1, ELDDevTestOp::GrantExperience, FirstGrantXP)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::OldMatch);
    Status(TEXT("A malformed command"), Growth->AdmitDevTest(Tester, Command(Gen, 1, 1, ELDDevTestOp::GrantExperience, 0)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::NumericDomain);
    Status(TEXT("A caller that is not a contender"),
        Growth->AdmitDevTest(FGuid(0xD7, 0, 0, 0x99), Command(Gen, 1, 1, ELDDevTestOp::GrantExperience, FirstGrantXP)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::NotContender);
    Status(TEXT("A first request that skips id 1"),
        Growth->AdmitDevTest(Tester, Command(Gen, 1, 2, ELDDevTestOp::GrantExperience, FirstGrantXP)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::OutOfOrder);
    const FLDDevTestCommand FirstGrant = Command(Gen, 1, 1, ELDDevTestOp::GrantExperience, FirstGrantXP);
    const FLDDevTestResult Accepted = Growth->AdmitDevTest(Tester, FirstGrant);
    Status(TEXT("Request 1 is accepted"), Accepted, ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None);
    TestTrue(TEXT("The accepted request reserves its sequence"), Accepted.bSequenceReserved);
    Status(TEXT("The same request again"), Growth->AdmitDevTest(Tester, FirstGrant), ELDAdmissionStatus::AcceptedPending,
        ELDGrowthReason::None);
    Status(TEXT("Request 1 with other terms"),
        Growth->AdmitDevTest(Tester, Command(Gen, 1, 1, ELDDevTestOp::GrantExperience, FirstGrantXP + 1)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::RequestConflict);
    Status(TEXT("Request 2 while 1 is pending"), Growth->AdmitDevTest(Tester, Command(Gen, 1, 2, ELDDevTestOp::GrantExperience, 5)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::RequestInFlight);
    TestEqual(TEXT("Nothing is granted before the Transactions phase"), XP(Tester), int64(0));

    if (!RunTransactions()) { return false; }
    const FLDDevTestReceipt* Receipt = LastReceipt(Tester);
    TestTrue(TEXT("The XP grant commits once with an applied receipt that names the grant"), Receipt && Receipt->Header.RequestId == 1
        && Receipt->Header.Outcome == ELDReceiptOutcome::Applied && Receipt->Op == ELDDevTestOp::GrantExperience
        && Receipt->Detail.Contains(FString::Printf(TEXT("xp +%lld"), FirstGrantXP)));
    TestEqual(TEXT("Cumulative XP holds the first grant"), XP(Tester), FirstGrantXP);
    const FLDDevTestResult Replay = Growth->AdmitDevTest(Tester, FirstGrant);
    Status(TEXT("A replay of the committed request"), Replay, ELDAdmissionStatus::Final, ELDGrowthReason::None);
    TestTrue(TEXT("The replay answers with the original receipt"), Replay.bHasReceipt && Replay.Receipt.Header.RequestId == 1
        && Replay.Receipt.Header.Outcome == ELDReceiptOutcome::Applied);
    if (!RunTransactions()) { return false; }
    TestEqual(TEXT("The replay commits nothing a second time"), XP(Tester), FirstGrantXP);

    // XP below the next level: cumulative XP only; the level and the build stay.
    Status(TEXT("Request 2: XP below the next level"),
        Growth->AdmitDevTest(Tester, Command(Gen, 1, 2, ELDDevTestOp::GrantExperience, SubLevelXP - FirstGrantXP)),
        ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None);
    if (!RunTransactions()) { return false; }
    Receipt = LastReceipt(Tester);
    TestTrue(TEXT("The XP grant applies"), Receipt && Receipt->Header.RequestId == 2 && Receipt->Header.Outcome == ELDReceiptOutcome::Applied);
    TestEqual(TEXT("Cumulative XP holds both grants"), XP(Tester), SubLevelXP);
    TestTrue(TEXT("The level is unchanged below the threshold"),
        Development->FindBuild(Tester) && Development->FindBuild(Tester)->Level == 1);

    // A command of an earlier life never applies.
    Status(TEXT("Request 3 names life 0"), Growth->AdmitDevTest(Tester, Command(Gen, 0, 3, ELDDevTestOp::GrantExperience, 9)),
        ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None);
    if (!RunTransactions()) { return false; }
    Receipt = LastReceipt(Tester);
    TestTrue(TEXT("The old-life command is rejected"), Receipt && Receipt->Header.RequestId == 3
        && Receipt->Header.Outcome == ELDReceiptOutcome::Rejected
        && LDGrowthWire::Reason(Receipt->Header.Reason) == ELDGrowthReason::OldLife);
    TestEqual(TEXT("The rejected command granted nothing"), XP(Tester), SubLevelXP);

    // Refill needs a living body: a contender that is not Alive is refused (the Alive path is the pure DevRefillPool above).
    Status(TEXT("Request 4: refill while unspawned"), Growth->AdmitDevTest(Tester, Command(Gen, 1, 4, ELDDevTestOp::RefillResources, 0)),
        ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None);
    if (!RunTransactions()) { return false; }
    Receipt = LastReceipt(Tester);
    TestTrue(TEXT("A refill without a living phase is rejected as Dead"), Receipt && Receipt->Header.RequestId == 4
        && LDGrowthWire::Reason(Receipt->Header.Reason) == ELDGrowthReason::Dead);
    // Cooldown reset on the persistent record, at the commit boundary.
    Status(TEXT("Request 5: reset cooldowns"), Growth->AdmitDevTest(Tester, Command(Gen, 1, 5, ELDDevTestOp::ResetCooldowns, 0)),
        ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None);
    if (!RunTransactions()) { return false; }
    Receipt = LastReceipt(Tester);
    TestTrue(TEXT("The reset applies"), Receipt && Receipt->Header.RequestId == 5 && Receipt->Header.Outcome == ELDReceiptOutcome::Applied);
    const FLDCombatEntityRecord& AfterReset = Driver->Records.FindChecked(Tester);
    TestTrue(TEXT("The cooling learned track is ready at the commit boundary"),
        AfterReset.Tracks.Num() == 2 && AfterReset.Tracks[0].ReadyAtMs == StepAtMs
        && AfterReset.Tracks[0].IssuedCooldownId == FGuid(0xD7, 0, 1, 1));
    TestEqual(TEXT("A ready track keeps its earlier end"), AfterReset.Tracks[1].ReadyAtMs, int64(0));

    // A contender that left gets nothing from a DEV command.
    Status(TEXT("The leaver's request 1"), Growth->AdmitDevTest(Leaver, Command(Gen, 1, 1, ELDDevTestOp::GrantExperience, FirstGrantXP)),
        ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None);
    const int64 LeaverXP = XP(Leaver);
    if (!RunTransactions()) { return false; }
    Receipt = LastReceipt(Leaver);
    TestTrue(TEXT("A command of a contender that left is rejected as LeftMatch"), Receipt
        && LDGrowthWire::Reason(Receipt->Header.Reason) == ELDGrowthReason::LeftMatch);
    TestEqual(TEXT("The leaver received no XP"), XP(Leaver), LeaverXP);

    const auto Commit = [&](const TCHAR* What, const FLDDevTestCommand& Sent, ELDGrowthReason Expected) -> const FLDDevTestReceipt*
    {
        Status(What, Growth->AdmitDevTest(Tester, Sent), ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None);
        if (!RunTransactions()) { return nullptr; }
        const FLDDevTestReceipt* Final = LastReceipt(Tester);
        if (TestTrue(FString(What) + TEXT(" finalizes"), Final && Final->Header.RequestId == Sent.RequestId))
        {
            GrowthTestReason(*this, FString(What) + TEXT(" (commit)"), LDGrowthWire::Reason(Final->Header.Reason), Expected);
            return Final;
        }
        return nullptr;
    };
    const FLDCombatEntityRecord& Fighter = Driver->Records.FindChecked(Tester);
    const auto GrowthBuild = [&]() -> const FLDGrowthBuild& { return *Development->FindBuild(Tester); };

    // ---- #198 build ops: like a build command they need a life, never the build safe window ----
    if (!Commit(TEXT("Request 6: learn while unspawned"), Named(Gen, 6, ELDDevTestOp::LearnActive, TEXT("active_seethe")),
        ELDGrowthReason::LifePhaseChanged))
    { return false; }
    Mode->Lives.FindChecked(Tester).Phase = ELDLifePhase::Dead;
    if (!Commit(TEXT("Request 7: a blueprint of an id that is no active"), Named(Gen, 7, ELDDevTestOp::GrantBlueprint, TEXT("stat_strength")),
        ELDGrowthReason::InvalidOption))
    { return false; }

    // ---- DEV attribute layer: Combat's installed build, without a growth build revision ----
    const FLDExpectedBuildVersions InstalledBefore = Fighter.Installed;
    const uint64 GrowthRevisionBefore = GrowthBuild().Revision;
    const FLDDevTestReceipt* AttrReceipt = Commit(TEXT("Request 8: DEV AD +20 while dead"),
        Attribute(8, ELDDemoBonusStat::ADFlat, 2000, Gen), ELDGrowthReason::None);
    if (!AttrReceipt) { return false; }
    TestTrue(TEXT("The receipt names the stat and amount"), AttrReceipt->Stat == uint8(ELDDemoBonusStat::ADFlat) && AttrReceipt->Amount == 2000);
    TestTrue(TEXT("The persistent build holds the DEV term and its projection shows it as the Dev row"),
        Fighter.Build.DevBonuses.Num() == 1 && Fighter.Build.DevBonuses[0].Amount == 2000
        && Fighter.Projection.Final.ADP2 == PlainValue.Final.ADP2 + 2000
        && Fighter.Projection.Contributions[int32(ELDProjectedAttribute::AD)].Dev.Flat.Numerator == 20);
    TestTrue(TEXT("Neither Combat's installed build revision nor the growth build revision moves"),
        Fighter.Installed.BuildRevision == InstalledBefore.BuildRevision && GrowthBuild().Revision == GrowthRevisionBefore);
    const FLDDevTestReceipt* TooMuch = Commit(TEXT("Request 9: DEV max HP past the catalog maximum"),
        Attribute(9, ELDDemoBonusStat::MaxHPFlat, Bounds.MaxHP.MaxP2, Gen), ELDGrowthReason::NumericDomain);
    TestTrue(TEXT("The refusal explains the bound and the layer is unchanged"), TooMuch && TooMuch->Detail.Contains(TEXT("MaxHP"))
        && Fighter.Build.DevBonuses.Num() == 1 && Fighter.Projection.Final.MaxHPP2 == PlainValue.Final.MaxHPP2);
    FLDCombatCaller GrowthCaller;
    GrowthCaller.Match = Mode->GetMatchContext();
    GrowthCaller.Kind = ELDVictimKind::Contender;
    GrowthCaller.EntityId = Tester;
    FLDBuildProjectionInput Smuggled = Fighter.Build;
    Smuggled.ResultBuildRevision = Fighter.Installed.BuildRevision + 1;
    TestEqual(TEXT("A Growth build change that names a DEV layer"),
        int32(Driver->PrepareBuildChange(GrowthCaller, Smuggled, Fighter.Installed).Error), int32(ELDCombatPrepareError::InvalidInput));

    // Points: a DEV allocation spends unspent points on one stat and reaches Combat with the DEV term kept on top.
    const FLDDevTestReceipt* Allocated = Commit(TEXT("Request 10: two points into stat_strength while dead"),
        Named(Gen, 10, ELDDevTestOp::AllocatePoints, TEXT("stat_strength"), 2), ELDGrowthReason::None);
    if (!Allocated) { return false; }
    const FLDAttributeProjectionResult StrengthOnly = ProjectWith({}, {FLDStatPointsValue(TEXT("stat_strength"), 2)});
    TestTrue(TEXT("The build holds the two points and Combat installed it with the DEV term on top"),
        GrowthBuild().StatPoints == TArray<int32>({0, 0, 2, 0, 0}) && Fighter.Installed.BuildRevision == GrowthBuild().Revision
        && StrengthOnly.IsSuccess() && Fighter.Projection.Final.ADP2 == StrengthOnly.Value->Final.ADP2 + 2000
        && Fighter.Build.DevBonuses.Num() == 1);
    const FLDDevTestReceipt* Overdrawn = Commit(TEXT("Request 11: two more points with one left"),
        Named(Gen, 11, ELDDevTestOp::AllocatePoints, TEXT("stat_physique"), 2), ELDGrowthReason::NotEnoughPoints);
    TestTrue(TEXT("The refusal names the unspent points and nothing changed"), Overdrawn && Overdrawn->Detail.Contains(TEXT("1 unspent"))
        && GrowthBuild().StatPoints == TArray<int32>({0, 0, 2, 0, 0}));
    if (!Commit(TEXT("Request 12: points into an id that is no stat"), Named(Gen, 12, ELDDevTestOp::AllocatePoints, TEXT("active_seethe"), 1),
        ELDGrowthReason::InvalidOption))
    { return false; }

    // Blueprints and learns: a blueprint alone never reaches Combat; a learn installs the active in its slot.
    const uint64 InstalledBeforeBlueprint = Fighter.Installed.BuildRevision;
    if (!Commit(TEXT("Request 13: a blueprint of active_seethe"), Named(Gen, 13, ELDDevTestOp::GrantBlueprint, TEXT("active_seethe")),
        ELDGrowthReason::None))
    { return false; }
    TestTrue(TEXT("The blueprint is pending; the growth build revision rises while Combat's installed one stays"),
        GrowthBuild().PendingBlueprints == TArray<FName>({FName(TEXT("active_seethe"))})
        && GrowthBuild().Revision > InstalledBeforeBlueprint && Fighter.Installed.BuildRevision == InstalledBeforeBlueprint);
    if (!Commit(TEXT("Request 14: the same blueprint again"), Named(Gen, 14, ELDDevTestOp::GrantBlueprint, TEXT("active_seethe")),
        ELDGrowthReason::InvalidOption))
    { return false; }
    const FLDDevTestReceipt* LearnedSeethe = Commit(TEXT("Request 15: learn the blueprint into the lowest empty slot"),
        Named(Gen, 15, ELDDevTestOp::LearnActive, TEXT("active_seethe")), ELDGrowthReason::None);
    TestTrue(TEXT("The blueprint is learned in Q and consumed; Combat installed the active at the growth revision"),
        LearnedSeethe && LearnedSeethe->Definition == FName(TEXT("active_seethe")) && GrowthBuild().PendingBlueprints.IsEmpty()
        && GrowthBuild().Actives.Num() == 1 && GrowthBuild().Actives[0].Id == FName(TEXT("active_seethe")) && GrowthBuild().Actives[0].Slot == 0
        && Fighter.Installed.BuildRevision == GrowthBuild().Revision && Fighter.Build.Actives.Num() == 1
        && Fighter.Build.Actives[0].AbilityId == FName(TEXT("active_seethe")) && Fighter.Build.Actives[0].Entry == ELDCombatEntry::Q);
    const FLDDevTestReceipt* Replaced = Commit(TEXT("Request 16: learn active_elbow over Q"),
        Named(Gen, 16, ELDDevTestOp::LearnActive, TEXT("active_elbow"), 0, 1), ELDGrowthReason::None);
    TestTrue(TEXT("The DEV learn forgets the active in the named slot and says so"), Replaced
        && Replaced->Detail.Contains(TEXT("forgotten")) && GrowthBuild().Actives.Num() == 1
        && GrowthBuild().Actives[0].Id == FName(TEXT("active_elbow")) && Fighter.Build.Actives[0].AbilityId == FName(TEXT("active_elbow")));
    if (!Commit(TEXT("Request 17: learn an active already learned"), Named(Gen, 17, ELDDevTestOp::LearnActive, TEXT("active_elbow")),
        ELDGrowthReason::InvalidOption))
    { return false; }
    // The build safe window binds players, not the DEV ops: an unsafe living contender still allocates.
    Mode->Lives.FindChecked(Tester).Phase = ELDLifePhase::Alive;
    Driver->Records.FindChecked(Tester).LastBuildUnsafeAtMs = StepAtMs;
    if (!Commit(TEXT("Request 18: the last point while alive inside the safe window"),
        Named(Gen, 18, ELDDevTestOp::AllocatePoints, TEXT("stat_agility"), 1), ELDGrowthReason::None))
    { return false; }
    TestTrue(TEXT("Every opening point is allocated"), GrowthBuild().StatPoints == TArray<int32>({0, 0, 2, 0, 1}));
    Mode->Lives.FindChecked(Tester).Phase = ELDLifePhase::Dead;
    if (!Commit(TEXT("Request 19: clear the DEV layer"), Command(Gen, 1, 19, ELDDevTestOp::ClearAttributes, 0), ELDGrowthReason::None))
    { return false; }
    TestTrue(TEXT("A clear removes only the DEV term; the learned active and the points stay"),
        Fighter.Build.DevBonuses.IsEmpty() && Fighter.Build.Actives.Num() == 1 && Fighter.Build.StatPoints.Num() == 2);

    // ---- Reset to the match start: the BeginMatch growth state and an empty Combat build, prepared against each other ----
    GrowthTestReason(*this, TEXT("A reset names nothing"),
        LDDevTest::ValidateShape(Command(Gen, 1, 1, ELDDevTestOp::ResetToMatchStart, 5)), ELDGrowthReason::NumericDomain);
    if (!TestTrue(TEXT("The tester holds XP, an active and points before the reset"),
        XP(Tester) == SubLevelXP && GrowthBuild().Actives.Num() == 1))
    { return false; }
    const uint64 BuildRevisionBeforeReset = GrowthBuild().Revision;
    const uint64 OfferRevisionBeforeReset = Development->FindProgression(Tester)->LastOfferRevision;
    Driver->Records.FindChecked(Tester).LastBuildUnsafeAtMs = StepAtMs;
    const FLDDevTestReceipt* ResetReceipt = Commit(TEXT("Request 20: reset to the match start while dead"),
        Command(Gen, 1, 20, ELDDevTestOp::ResetToMatchStart, 0), ELDGrowthReason::None);
    if (!ResetReceipt) { return false; }
    TestTrue(TEXT("The reset receipt explains what changed"), ResetReceipt->Detail.Contains(TEXT("->1"))
        && ResetReceipt->Detail.Contains(TEXT("cooldown tracks dropped")));
    const FLDGrowthBuild* ResetBuild = Development->FindBuild(Tester);
    const FLDProgressionState* ResetProgression = Development->FindProgression(Tester);
    TestTrue(TEXT("Growth is back at level 1 with no XP, actives, blueprints or points and a higher build revision"),
        ResetBuild && ResetBuild->Level == 1 && ResetBuild->Actives.IsEmpty() && ResetBuild->PendingBlueprints.IsEmpty()
        && ResetBuild->StatPoints == TArray<int32>({0, 0, 0, 0, 0}) && ResetBuild->Revision > BuildRevisionBeforeReset
        && ResetProgression && ResetProgression->CumulativeXP == 0);
    TestTrue(TEXT("Only the opening opportunity is open, with a fresh opening offer"),
        ResetProgression && ResetProgression->ActiveEarned == 1 && ResetProgression->ActiveConsumed == 0
        && ResetProgression->Records.IsEmpty() && ResetProgression->Offer.IsSet() && ResetProgression->Offer->Ordinal == 1
        && ResetProgression->Offer->Revision > OfferRevisionBeforeReset && ResetProgression->Offer->Options.Num() == 3);
    TestTrue(TEXT("Combat installed the empty level-1 build at the growth build revision, without a DEV layer"),
        Fighter.Build.Level == 1 && Fighter.Build.StatPoints.IsEmpty() && Fighter.Build.Actives.IsEmpty()
        && Fighter.Build.DevBonuses.IsEmpty() && Fighter.Installed.BuildRevision == ResetBuild->Revision
        && Fighter.Projection.Final.ADP2 == PlainValue.Final.ADP2);
    TestTrue(TEXT("Every learned cooldown track is dropped and the build safe window has passed"), !Fighter.Tracks.ContainsByPredicate(
        [](const FLDCombatTrack& Track) { return Track.Kind != ELDCombatSourceKind::Innate; })
        && Fighter.LastBuildUnsafeAtMs == 0 && Driver->ReadBuildSafeAtMs(Tester) == 0);
    TArray<FLDCombatTrack> Mixed;
    Mixed.AddDefaulted_GetRef().Kind = ELDCombatSourceKind::Learned;
    FLDCombatTrack& Innate = Mixed.AddDefaulted_GetRef();
    Innate.Kind = ELDCombatSourceKind::Innate;
    Innate.ReadyAtMs = 9000;
    Mixed.AddDefaulted_GetRef().Kind = ELDCombatSourceKind::Learned;
    TestTrue(TEXT("The pure track drop keeps only the innate dash, ready now"), ALDCombatDirector::DevDropTracks(Mixed, 1000) == 2
        && Mixed.Num() == 1 && Mixed[0].Kind == ELDCombatSourceKind::Innate && Mixed[0].ReadyAtMs == 1000);
    if (!Commit(TEXT("Request 21: the opening points are allocatable again"),
        Named(Gen, 21, ELDDevTestOp::AllocatePoints, TEXT("stat_brains"), 3), ELDGrowthReason::None))
    { return false; }

    // ---- Skill points and momentum ----
    const auto Points = [&]() { return LDProgression::SkillPoints(Catalog->Get(), GrowthBuild()); };
    const int32 PointsBefore = Points();
    const int32 AffixBefore = GrowthBuild().AffixSkillPoints;
    const FLDDevTestCommand FirstPoint = Command(Gen, 1, 22, ELDDevTestOp::GrantSkillPoint, 0);
    if (!Commit(TEXT("Request 22: a DEV skill point"), FirstPoint, ELDGrowthReason::None)) { return false; }
    if (!Commit(TEXT("Request 23: a second DEV skill point"), Command(Gen, 1, 23, ELDDevTestOp::GrantSkillPoint, 0),
        ELDGrowthReason::None))
    { return false; }
    TestTrue(TEXT("Both DEV points are DEV points; the audit affix's capped count is untouched"),
        Points() == PointsBefore + 2 && GrowthBuild().DevSkillPoints >= 2 && GrowthBuild().AffixSkillPoints == AffixBefore);
    Status(TEXT("A replay of request 32"), Growth->AdmitDevTest(Tester, FirstPoint), ELDAdmissionStatus::Final, ELDGrowthReason::None);
    if (!RunTransactions()) { return false; }
    TestEqual(TEXT("The replay grants no third point"), Points(), PointsBefore + 2);
    if (!Commit(TEXT("Request 24: set momentum while dead"), Command(Gen, 1, 24, ELDDevTestOp::SetMomentum, 50), ELDGrowthReason::Dead))
    { return false; }

    // ---- Match-wide ops: Listen Host connection only ----
    TestTrue(TEXT("Camp refresh and early capture are the match-wide ops"), LDDevTest::IsMatchWide(ELDDevTestOp::RefreshCamps)
        && LDDevTest::IsMatchWide(ELDDevTestOp::OpenCapture) && !LDDevTest::IsMatchWide(ELDDevTestOp::GrantExperience));
    GrowthTestReason(*this, TEXT("A camp refresh names nothing"),
        LDDevTest::ValidateShape(Command(Gen, 1, 1, ELDDevTestOp::RefreshCamps, 1)), ELDGrowthReason::NumericDomain);
    Status(TEXT("A camp refresh from an owning client"), Growth->AdmitDevTest(Tester, Command(Gen, 1, 25, ELDDevTestOp::RefreshCamps, 0)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::NotAuthority);
    Status(TEXT("An early capture from an owning client"), Growth->AdmitDevTest(Tester, Command(Gen, 1, 25, ELDDevTestOp::OpenCapture, 0)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::NotAuthority);
    const auto HostCommit = [&](const TCHAR* What, const FLDDevTestCommand& Sent, ELDGrowthReason Expected) -> const FLDDevTestReceipt*
    {
        Status(What, Growth->AdmitDevTest(Tester, Sent, true), ELDAdmissionStatus::AcceptedPending, ELDGrowthReason::None);
        if (!RunTransactions()) { return nullptr; }
        const FLDDevTestReceipt* Final = LastReceipt(Tester);
        if (TestTrue(FString(What) + TEXT(" finalizes"), Final && Final->Header.RequestId == Sent.RequestId))
        {
            GrowthTestReason(*this, FString(What) + TEXT(" (commit)"), LDGrowthWire::Reason(Final->Header.Reason), Expected);
            return Final;
        }
        return nullptr;
    };
    const FLDDevTestReceipt* NoCamps = HostCommit(TEXT("Request 25: the Host's camp refresh without a camp director"),
        Command(Gen, 1, 25, ELDDevTestOp::RefreshCamps, 0), ELDGrowthReason::DataNotReady);
    TestTrue(TEXT("The refusal names the missing camps"), NoCamps && NoCamps->Detail.Contains(TEXT("camp director")));
    if (!TestTrue(TEXT("The capture reducer begins far in the future"), Mode->CaptureReducer.Begin(1000000, 500, 500, Error))) { return false; }
    Mode->MatchPhase = ELDMatchPhase::CaptureOpen;
    if (!HostCommit(TEXT("Request 26: an early capture outside development"), Command(Gen, 1, 26, ELDDevTestOp::OpenCapture, 0),
        ELDGrowthReason::StaleContext)) { return false; }
    TestEqual(TEXT("A refused early capture keeps the scheduled opening"), Mode->CaptureReducer.GetOpenAtMs(), int64(1000000));
    Mode->MatchPhase = ELDMatchPhase::Development;
    {
        // #198: the DEV shortcut needs a running timed field segment; a fixture timeline with 1 ms rest steps reaches
        // field 1 at 2 ms (fixture timing only, not approved durations).
        FLDTimelineParameters Fast;
        Fast.FieldSegmentMs = 1000000;
        Fast.OpeningBuildMs = Fast.BuildMs = Fast.ReturnMs = 1;
        Fast.SignupMs = Fast.DrawMs = Fast.BettingMs = Fast.PKReadyMs = Fast.PKMaxMs = Fast.SettlementMs = Fast.PayoutMs = 1;
        TArray<FLDTimelineEvent> Events;
        FString TimelineError;
        if (!TestTrue(TEXT("The fixture timeline reaches field 1"), Mode->Timeline.Begin(Fast, 0, TimelineError)
            && Mode->Timeline.Advance(1, 0, true, true, Events, TimelineError) && Mode->Timeline.Advance(2, 0, true, true, Events, TimelineError)
            && Mode->Timeline.GetStage() == ELDMatchStage::Field))
        {
            AddError(TimelineError);
            return false;
        }
    }
    if (!HostCommit(TEXT("Request 27: the Host's early capture during development"), Command(Gen, 1, 27, ELDDevTestOp::OpenCapture, 0),
        ELDGrowthReason::None)) { return false; }
    TestTrue(TEXT("The transaction queues final entry without mutating the world or opening the old circle"),
        Mode->bDevShowdownEntryPending && Mode->CaptureReducer.GetOpenAtMs() == 1000000 && !Mode->CaptureReducer.IsOpen()
        && Mode->Timeline.GetStage() == ELDMatchStage::Field);
    FLDCaptureReducer Circle;
    FString CircleError;
    TestFalse(TEXT("An inactive reducer schedules no opening"), Circle.ScheduleOpen(10, CircleError));
    TestTrue(TEXT("A pure reducer begins"), Circle.Begin(5000, 500, 500, CircleError));
    TestFalse(TEXT("A scheduled opening must be earlier than the current schedule"), Circle.ScheduleOpen(5000, CircleError));
    TOptional<FLDCaptureProposal> Proposal;
    TestTrue(TEXT("A scheduled opening is the next CloseBoundary's opening"), Circle.ScheduleOpen(1200, CircleError)
        && Circle.NextDueMs() == 1200 && Circle.CloseBoundary(1200, Proposal, CircleError) && Circle.IsOpen());
    TestFalse(TEXT("An open circle schedules nothing"), Circle.ScheduleOpen(1300, CircleError));

    // ---- D26 (#79) map event reward: (Event, Serial) is the business identity, so the match pays each event once ----
    const FName Event(TEXT("airdrop"));
    const int64 EventXP = Bounds.AirdropRewardXP;
    if (!TestTrue(TEXT("The approved airdrop pays positive XP"), EventXP > 0)) { return false; }
    ELDRewardOutcome EventOutcome = ELDRewardOutcome::None;
    ELDGrowthReason EventReason = ELDGrowthReason::None;
    FLDRewardReceipt EventReceipt;
    const auto ClaimEvent = [&](const FGuid& Recipient, FName Name, uint64 Serial, int64 Amount)
    {
        EventOutcome = ELDRewardOutcome::None;
        EventReason = ELDGrowthReason::None;
        EventReceipt = FLDRewardReceipt();
        return RunPhase(ELDCommitPhase::Transactions, [&](const FLDGameplayWritePermit& Permit)
        {
            EventOutcome = Growth->CommitFieldReward(Recipient, Name, Serial, Amount, ELDFieldRewardKind::None, Permit, EventReceipt, EventReason);
            return true;
        });
    };
    const int64 EventXPBefore = XP(Tester);
    uint8 EventLevel = 0;
    if (!TestTrue(TEXT("The level after the event XP is defined by the approved curve"),
        LDProgression::LevelForXP(Progression, EventXPBefore + EventXP, EventLevel) == ELDGrowthReason::None))
    { return false; }
    if (!ClaimEvent(Tester, Event, 1, EventXP)) { return false; }
    TestTrue(TEXT("The first claim of airdrop 1 is granted"),
        EventOutcome == ELDRewardOutcome::Granted && EventReason == ELDGrowthReason::None && EventReceipt.Recipient == Tester
        && EventReceipt.XPDelta == EventXP && EventReceipt.LevelBefore == 1 && EventReceipt.LevelAfter == EventLevel);
    TestEqual(TEXT("The event XP reaches the recipient's growth"), XP(Tester), EventXPBefore + EventXP);
    TestTrue(TEXT("Its level follows the approved curve and Combat installed the grown build"),
        GrowthBuild().Level == EventLevel && Driver->Records.FindChecked(Tester).Installed.BuildRevision == GrowthBuild().Revision);
    const uint64 ProgressionRevisionAfterEvent = Development->FindProgression(Tester)->Revision;
    const uint64 BuildRevisionAfterEvent = GrowthBuild().Revision;
    if (!ClaimEvent(Tester, Event, 1, EventXP)) { return false; }
    TestTrue(TEXT("A second claim of the same (Event, Serial) is permanently rejected as FieldRewardDuplicate"),
        EventOutcome == ELDRewardOutcome::PermanentlyRejected && EventReason == ELDGrowthReason::FieldRewardDuplicate);
    TestTrue(TEXT("The refused second claim pays nothing and moves no revision"), XP(Tester) == EventXPBefore + EventXP
        && Development->FindProgression(Tester)->Revision == ProgressionRevisionAfterEvent && GrowthBuild().Revision == BuildRevisionAfterEvent);
    const int64 LeaverXPBeforeEvent = XP(Leaver);
    if (!ClaimEvent(Leaver, Event, 1, EventXP)) { return false; }
    TestTrue(TEXT("The same (Event, Serial) claimed by another contender is refused too: the event pays once, whoever claims it"),
        EventOutcome == ELDRewardOutcome::PermanentlyRejected && EventReason == ELDGrowthReason::FieldRewardDuplicate
        && XP(Leaver) == LeaverXPBeforeEvent);
    const int64 NextXPBefore = XP(Tester);
    if (!ClaimEvent(Tester, Event, 2, EventXP)) { return false; }
    TestTrue(TEXT("A different serial of the same event pays"), EventOutcome == ELDRewardOutcome::Granted
        && EventReceipt.XPDelta == EventXP && XP(Tester) == NextXPBefore + EventXP);
    const int64 AfterSecondEvent = XP(Tester);
    if (!ClaimEvent(Tester, NAME_None, 3, EventXP)) { return false; }
    TestTrue(TEXT("An event without a name is refused"), EventOutcome == ELDRewardOutcome::PermanentlyRejected);
    if (!ClaimEvent(Tester, Event, 0, EventXP)) { return false; }
    TestTrue(TEXT("Event serial 0 is refused"), EventOutcome == ELDRewardOutcome::PermanentlyRejected);
    if (!ClaimEvent(Tester, Event, 3, 0)) { return false; }
    TestTrue(TEXT("An event without XP is refused"), EventOutcome == ELDRewardOutcome::PermanentlyRejected);
    TestEqual(TEXT("Malformed event claims pay nothing"), XP(Tester), AfterSecondEvent);
    if (!ClaimEvent(Tester, Event, 3, EventXP)) { return false; }
    TestTrue(TEXT("A malformed claim does not spend its serial"), EventOutcome == ELDRewardOutcome::Granted
        && XP(Tester) == AfterSecondEvent + EventXP);

    // ---- A camp kill locked while its killer was in the match pays him after he left, without a Combat projection ----
    if (!TestTrue(TEXT("The catalog has a monster"), !Catalog->Get().Monsters.IsEmpty())) { return false; }
    const FName MonsterId(*Catalog->Get().Monsters[0].Id);
    LDProgression::FRewardAmounts MonsterReward;
    if (!TestTrue(TEXT("The first approved monster pays positive XP at stage 0"),
        LDProgression::MonsterKillReward(*Catalog, MonsterId, 0, MonsterReward) == ELDGrowthReason::None && MonsterReward.XP > 0))
    { return false; }
    // Bring the leaver to one kill short of level 2 when the kill alone would not cross it, so the kill raises the level and
    // its build would need a projection if the recipient still had a body.
    const int64 LeaverShortfall = Progression.XPThresholds[1] - MonsterReward.XP - XP(Leaver);
    if (LeaverShortfall > 0)
    {
        if (!ClaimEvent(Leaver, Event, 4, LeaverShortfall)) { return false; }
        if (!TestTrue(TEXT("An event reward to a contender who left settles without a body"),
            EventOutcome == ELDRewardOutcome::Granted && XP(Leaver) == LeaverXPBeforeEvent + LeaverShortfall))
        { return false; }
    }
    FLDCommittedDeath Owed;
    Owed.Key.LedgerMatch = Mode->MatchContext.LedgerMatch;
    Owed.Key.Victim.Kind = ELDVictimKind::CampMember;
    Owed.Key.Victim.EntityId = FGuid(0xD7, 0, 3, 1);
    Owed.Key.Victim.Life = 1;
    Owed.VictimBody.Victim = Owed.Key.Victim;
    Owed.VictimBody.BodyIdentity = FGuid(0xD7, 0, 3, 2);
    Owed.FatalEffectId = FGuid(0xD7, 0, 3, 3);
    Owed.CreditOwner = Leaver;
    Owed.RewardBasis.RewardDefinitionId = MonsterId;
    Owed.RewardBasis.bCreditOwnerEligibleAtDeath = true;
    Owed.RewardBasis.NoRewardReason = ELDNoRewardReason::None;
    Owed.OccurredAtMs = StepAtMs + 1;
    const int64 LeaverXPBeforeKill = XP(Leaver);
    FLDRewardReceipt Owing;
    if (!RunPhase(ELDCommitPhase::DeathsAndRewards,
        [&](const FLDGameplayWritePermit& Permit) { Owing = Growth->CommitDeathReward(Owed, Permit); return true; }))
    { return false; }
    TestTrue(TEXT("The locked camp kill is granted to the contender who left"),
        Owing.Outcome == ELDRewardOutcome::Granted && Owing.Recipient == Leaver && Owing.XPDelta == MonsterReward.XP
        && XP(Leaver) == LeaverXPBeforeKill + MonsterReward.XP);
    TestTrue(TEXT("The kill raised his level, and no Combat record was made for a body he no longer has"),
        Owing.LevelAfter > Owing.LevelBefore && Development->FindBuild(Leaver)->Level == Owing.LevelAfter
        && !Driver->Records.Contains(Leaver));
    FLDRewardReceipt Retried;
    if (!RunPhase(ELDCommitPhase::DeathsAndRewards,
        [&](const FLDGameplayWritePermit& Permit) { Retried = Growth->CommitDeathReward(Owed, Permit); return true; }))
    { return false; }
    TestTrue(TEXT("The retried fact answers with the original receipt and pays nothing again"),
        Retried.Outcome == ELDRewardOutcome::Granted && Retried.XPDelta == MonsterReward.XP
        && XP(Leaver) == LeaverXPBeforeKill + MonsterReward.XP);

    // A closed match opens no new request, while a replay still answers.
    Mode->MatchPhase = ELDMatchPhase::Results;
    Status(TEXT("A new request after the match closed"), Growth->AdmitDevTest(Tester, Command(Gen, 1, 28, ELDDevTestOp::GrantExperience, 5)),
        ELDAdmissionStatus::AdmissionRejected, ELDGrowthReason::MatchClosed);
    Status(TEXT("A replay after the match closed"), Growth->AdmitDevTest(Tester, FirstGrant), ELDAdmissionStatus::Final,
        ELDGrowthReason::None);
    return true;
}

// #112 §8: one contender death settles the killer's and the assisters' XP parts in one composite commit, every part split
// evenly, exactly once; malformed assister facts are refused; contributions record on the single entry.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoAssistSettlementTest, "Lockdown.Rules.DemoAssist.Settlement",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoAssistSettlementTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!GrowthTestReadFixture(*this, Catalog))
    {
        return false;
    }
    const FLDDemoContentParameters& Tuning = Catalog->Get().Parameters;
    TestEqual(TEXT("The approved assist window is 15 s"), Tuning.AssistWindowMs, int64(15000));

    // ---- Public Q/W facts of a build (#112 §10) ----
    if (!TestTrue(TEXT("The catalog has two actives"), Catalog->Get().Abilities.Num() >= 2)) { return false; }
    const FLDDemoAbilityDefinition& Active = Catalog->Get().Abilities[0];
    FLDBuildProjectionInput Build;
    Build.Level = 5;
    FLDLearnedActiveValue& Held = Build.Actives.AddDefaulted_GetRef();
    Held.AbilityId = FName(*Active.Id);
    Held.Entry = ELDCombatEntry::W;
    FLDObservedActivesView Public;
    TestTrue(TEXT("A held W active projects its native id into the W slot only"),
        ALDCombatDirector::PublicActivesOf(Build, *Catalog, Public) && Public.Abilities[0] == 0
        && Public.Abilities[1] == Active.NativeId && Public.Abilities[2] == 0);
    FLDBuildProjectionInput Twice = Build;
    FLDLearnedActiveValue& Second = Twice.Actives.AddDefaulted_GetRef();
    Second.AbilityId = FName(*Catalog->Get().Abilities[1].Id);
    Second.Entry = ELDCombatEntry::W;
    TestFalse(TEXT("Two actives never share a public slot"), ALDCombatDirector::PublicActivesOf(Twice, *Catalog, Public));
    FLDBuildProjectionInput Unknown = Build;
    Unknown.Actives[0].AbilityId = FName(TEXT("active_unknown"));
    TestFalse(TEXT("An active outside the catalog is refused"), ALDCombatDirector::PublicActivesOf(Unknown, *Catalog, Public));
    FLDBuildProjectionInput Unbound = Build;
    Unbound.Actives[0].Entry = ELDCombatEntry::None;
    TestFalse(TEXT("An active without a Q/W/E entry is refused"), ALDCombatDirector::PublicActivesOf(Unbound, *Catalog, Public));

    // ---- Authority fixture ----
    const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
    if (!TestNotNull(TEXT("Isolated assist world"), World)) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };
    auto* Mode = World->SpawnActor<ALDGameMode>();
    auto* GameState = World->SpawnActor<ALDGameState>();
    auto* Driver = World->SpawnActor<ALDCombatDirector>();
    auto* Growth = World->SpawnActor<ALDGrowthDirector>();
    auto* Development = World->SpawnActor<ALDDevelopmentDirector>();
    if (!Mode || !GameState || !Driver || !Growth || !Development) { AddError(TEXT("Fixture actors failed to spawn")); return false; }
    Mode->bDemoWorld = Mode->bEntryAccepted = Mode->bAuthorityInitialized = true;
    Mode->GameState = GameState;
    World->CopyGameState(Mode, GameState);
    Mode->MatchContext = {5, FGuid::NewGuid()};
    Mode->MatchPhase = ELDMatchPhase::Development;
    Mode->Combat = Driver;
    Mode->Growth = Growth;
    Mode->Development = Development;
    Mode->DemoContent = Catalog;
    Mode->AuthorityStep = {Mode->MatchContext, 1, 0, 0};
    // Sorted ids keep the expected assister order readable: A1 < A2.
    const FGuid Killer(0xA5, 0, 0, 0x10), A1(0xA5, 0, 0, 0x20), A2(0xA5, 0, 0, 0x30), Victim(0xA5, 0, 0, 0x40);
    const TArray<FGuid> Roster = {Killer, A1, A2, Victim};
    for (const FGuid& Id : Roster)
    {
        auto& Life = Mode->Lives.Add(Id);
        Life.Kind = ELDVictimKind::Contender;
        Life.Phase = ELDLifePhase::Unspawned;
        Life.Life = 1;
        Life.Revision = 2;
    }
    FString Error;
    Growth->Match = Mode->MatchContext;
    Growth->Roster = Roster;
    Growth->Content = Catalog;
    if (!TestTrue(TEXT("Growth opens for the roster"), Development->BeginMatch(Mode->MatchContext, Roster, Catalog, Error)))
    { AddError(Error); return false; }
    for (const FGuid& Id : Roster)
    {
        FLDCombatEntityRecord& Record = Driver->Records.Add(Id);
        Record.Kind = ELDVictimKind::Contender;
        Record.Entity = Id;
        Record.Build.Level = 1;
    }
    World->Tick(LEVELTICK_TimeOnly, .025f);

    // ---- The single contribution entry ----
    FLDBodyCombatState Life;
    Life.Victim = {ELDVictimKind::Contender, Victim, 1};
    TestTrue(TEXT("Another contender's contact records a contribution"), Driver->RecordAssistContribution(Life, A1, 1000));
    TestFalse(TEXT("A contact by the victim itself is no contribution"), Driver->RecordAssistContribution(Life, Victim, 1100));
    TestFalse(TEXT("An unowned contact is no contribution"), Driver->RecordAssistContribution(Life, FGuid(), 1100));
    TestFalse(TEXT("A contact by an entity without a contender record is no contribution"),
        Driver->RecordAssistContribution(Life, FGuid(0xA5, 0, 0, 0x99), 1100));
    TestTrue(TEXT("A later contact refreshes the same contributor"), Driver->RecordAssistContribution(Life, A1, 4000)
        && Life.AssistContributions.Num() == 1 && Life.AssistContributions[0].LastAtMs == 4000);
    FLDBodyCombatState Camp;
    Camp.Victim = {ELDVictimKind::CampMember, FGuid::NewGuid(), 1};
    TestFalse(TEXT("Camp members collect no assist contributions"), Driver->RecordAssistContribution(Camp, A1, 1000)
        || !Camp.AssistContributions.IsEmpty());
    Life.bPendingDeath = true;
    TestFalse(TEXT("A life whose death is locked takes no new contribution"), Driver->RecordAssistContribution(Life, A2, 5000));

    // ---- Settlement ----
    int64 StepAtMs = 0;
    const auto Settle = [&](const FLDCommittedDeath& Fact, FLDRewardReceipt& Out)
    {
        StepAtMs += 1;
        Error.Reset();
        if (Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, StepAtMs) != ELDCommitReject::None)
        {
            AddError(FString::Printf(TEXT("The boundary at %lld ms did not begin."), StepAtMs));
            return false;
        }
        const bool Ran = Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [](const auto&) { return true; }, Error)
            && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::DeathsAndRewards,
                [&](const FLDGameplayWritePermit& Permit) { Out = Growth->CommitDeathReward(Fact, Permit); return true; }, Error)
            && Mode->FinishAuthorityStep(*Driver, Error);
        if (!Ran) { AddError(FString::Printf(TEXT("DeathsAndRewards boundary failed: %s"), *Error)); }
        return Ran;
    };
    const auto XP = [&](const FGuid& Id) { const FLDProgressionState* P = Development->FindProgression(Id); return P ? P->CumulativeXP : -1; };
    const auto TotalXP = [&]()
    {
        int64 Sum = 0;
        for (const FGuid& Id : Roster) { Sum += XP(Id); }
        return Sum;
    };
    const auto ContenderDeath = [&](uint32 LifeNumber, const TArray<FGuid>& Assisters)
    {
        FLDCommittedDeath Fact;
        Fact.Key = {Mode->MatchContext.LedgerMatch, {ELDVictimKind::Contender, Victim, LifeNumber}};
        Fact.VictimBody = {Fact.Key.Victim, FGuid::NewGuid()};
        Fact.VictimContender = Victim;
        Fact.FatalEffectId = FGuid(0xA5, 1, 0, LifeNumber);
        Fact.CreditOwner = Killer;
        Fact.RewardBasis.RewardDefinitionId = FName(*Catalog->Get().Character.Id);
        Fact.RewardBasis.VictimLevelAtDeath = 1;
        Fact.RewardBasis.bCreditOwnerEligibleAtDeath = true;
        Fact.RewardBasis.NoRewardReason = ELDNoRewardReason::None;
        Fact.Assisters = Assisters;
        Fact.OccurredAtMs = 1000;
        Fact.OccurredAtSeconds = 1.;
        return Fact;
    };
    LDProgression::FRewardAmounts Base;
    GrowthTestReason(*this, TEXT("The level-1 contender bounty is approved"),
        LDProgression::ContenderKillReward(Tuning, uint8(Catalog->Get().Progression.MaxLevel), 1, Base), ELDGrowthReason::None);
    // The killer keeps the whole XP; each assister takes REWARD.AssistXPRatio of it on top + 1 stat point.
    const int64 KillerXP = Base.XP;
    const int64 AssistXP = Base.XP * Catalog->Get().Parameters.AssistXPRatioBp / 10000;
    if (!TestTrue(TEXT("Every assist share is positive and below the whole"), AssistXP > 0 && AssistXP < KillerXP)) { return false; }

    const FLDCommittedDeath Assisted = ContenderDeath(1, {A1, A2});
    FLDRewardReceipt Receipt;
    if (!Settle(Assisted, Receipt)) { return false; }
    TestTrue(TEXT("The assisted kill is granted once"), Receipt.Outcome == ELDRewardOutcome::Granted && Receipt.Recipient == Killer);
    TestTrue(TEXT("Killer receives 100% XP + 1 PvP offer; each assister receives 50% XP + 1 stat point"),
        XP(Killer) == KillerXP && XP(A1) == AssistXP && XP(A2) == AssistXP && XP(Victim) == 0
        && Development->FindProgression(Killer)->PvPKillsInSegment[0] == 1
        && Development->FindBuild(A1)->AwardedPoints == 1 && Development->FindBuild(A2)->AwardedPoints == 1);
    TestTrue(TEXT("The receipt lists both assisters with their parts in fact order"),
        Receipt.Assists.Num() == 2 && Receipt.Assists[0].Recipient == A1 && Receipt.Assists[1].Recipient == A2
        && Receipt.Assists[0].XPDelta == AssistXP && Receipt.Assists[1].XPDelta == AssistXP && Receipt.XPDelta == KillerXP);
    TestTrue(TEXT("The receipt names the killer's committed progression revision"), Receipt.Revisions.bHasProgression
        && Receipt.Revisions.ProgressionRevision == Development->FindProgression(Killer)->Revision);

    FLDRewardReceipt Replay;
    if (!Settle(Assisted, Replay)) { return false; }
    TestTrue(TEXT("The same death settles only once: a replay returns the original receipt and pays nothing"),
        Replay.Outcome == ELDRewardOutcome::Granted && Replay.Assists.Num() == 2 && XP(Killer) == KillerXP && XP(A1) == AssistXP
        && XP(A2) == AssistXP);
    FLDRewardReceipt Conflict;
    if (!Settle(ContenderDeath(1, {A1}), Conflict)) { return false; }
    GrowthTestReason(*this, TEXT("Another assister set under the same death key conflicts"), Conflict.Reason, ELDGrowthReason::DeathConflict);
    // P6: the camp affix and the dealer flag frozen at death are part of the fact.
    FLDCommittedDeath Affixed = Assisted;
    Affixed.RewardBasis.CampAffixAtDeath = uint8(ELDCampAffix::Teambuild);
    FLDRewardReceipt AffixConflict;
    if (!Settle(Affixed, AffixConflict)) { return false; }
    GrowthTestReason(*this, TEXT("Another camp affix under the same death key conflicts"), AffixConflict.Reason, ELDGrowthReason::DeathConflict);
    FLDCommittedDeath Dealer = Assisted;
    Dealer.RewardBasis.bPeddlerAtDeath = true;
    FLDRewardReceipt DealerConflict;
    if (!Settle(Dealer, DealerConflict)) { return false; }
    GrowthTestReason(*this, TEXT("Another dealer flag under the same death key conflicts"), DealerConflict.Reason, ELDGrowthReason::DeathConflict);

    const auto Refused = [&](const TCHAR* What, const FLDCommittedDeath& Fact)
    {
        FLDRewardReceipt Out;
        const int64 Before = TotalXP();
        if (!Settle(Fact, Out)) { return; }
        TestTrue(What, Out.Outcome == ELDRewardOutcome::PermanentlyRejected && Out.Reason == ELDGrowthReason::DataInvalid
            && TotalXP() == Before);
    };
    Refused(TEXT("The killer is never his own assister"), ContenderDeath(2, {A1, Killer}));
    Refused(TEXT("Assisters are sorted and unique"), ContenderDeath(3, {A2, A1}));
    Refused(TEXT("The victim is never an assister"), ContenderDeath(4, {Victim}));
    Refused(TEXT("An assister must be a contender of this match"), ContenderDeath(5, {FGuid(0xA5, 0, 0, 0x99)}));
    FLDCommittedDeath Unowned = ContenderDeath(6, {A1});
    Unowned.CreditOwner.Invalidate();
    Unowned.RewardBasis.bCreditOwnerEligibleAtDeath = false;
    Unowned.RewardBasis.NoRewardReason = ELDNoRewardReason::NoOwner;
    Refused(TEXT("A death without a killer carries no assisters"), Unowned);
    FLDCommittedDeath Camp2;
    Camp2.Key = {Mode->MatchContext.LedgerMatch, {ELDVictimKind::CampMember, FGuid::NewGuid(), 1}};
    Camp2.CreditOwner = Killer;
    Camp2.RewardBasis.RewardDefinitionId = FName(*Catalog->Get().Monsters[0].Id);
    Camp2.RewardBasis.bCreditOwnerEligibleAtDeath = true;
    Camp2.RewardBasis.NoRewardReason = ELDNoRewardReason::None;
    Camp2.Assisters = {A1};
    Refused(TEXT("A camp kill only rewards the last hit"), Camp2);

    FLDRewardReceipt Plain;
    const int64 XPBeforeUnowned = TotalXP();
    Unowned = ContenderDeath(7, {});
    Unowned.CreditOwner.Invalidate();
    Unowned.RewardBasis.bCreditOwnerEligibleAtDeath = false;
    Unowned.RewardBasis.NoRewardReason = ELDNoRewardReason::NoOwner;
    if (!Settle(Unowned, Plain)) { return false; }
    TestTrue(TEXT("A death without a killer pays nobody"), Plain.Outcome == ELDRewardOutcome::NoReward && TotalXP() == XPBeforeUnowned);

    // REWARD.LevelGapXP through the settlement entry: a victim above the killer pays more, assists share the scaled XP,
    // the bounty is added unscaled, and a replay after the killer levelled returns the original receipt.
    const uint8 KillerLevelBefore = Development->FindBuild(Killer)->Level;
    const uint8 GapVictimLevel = 5;
    FLDCommittedDeath Gapped = ContenderDeath(8, {A1, A2});
    Gapped.RewardBasis.VictimLevelAtDeath = GapVictimLevel;
    Mode->BountyDeaths.Add(Gapped.Key);
    const int64 GapBase = Tuning.PlayerXPBase + Tuning.PlayerXPPerLevel * (GapVictimLevel - 1);
    const int64 GapBp = FMath::Clamp<int64>(10000 - Tuning.LevelGapXPStepBp * (int64(KillerLevelBefore) - GapVictimLevel),
        Tuning.LevelGapXPMinBp, Tuning.LevelGapXPMaxBp);
    const int64 GapKillXP = GapBase * GapBp / 10000;
    const int64 GapAssistXP = GapKillXP * Tuning.AssistXPRatioBp / 10000;
    const int64 KillerXPBefore = XP(Killer), A1XPBefore = XP(A1), A2XPBefore = XP(A2);
    FLDRewardReceipt GapReceipt;
    if (!Settle(Gapped, GapReceipt)) { return false; }
    TestTrue(TEXT("The fixture kill crosses levels: the killer is below the victim and the factor is above 1"),
        KillerLevelBefore < GapVictimLevel && GapBp > 10000 && GapKillXP > GapBase);
    TestTrue(TEXT("A cross-level bounty kill pays the scaled XP plus the unscaled bounty; assisters share the scaled XP only"),
        GapReceipt.Outcome == ELDRewardOutcome::Granted && GapReceipt.XPDelta == GapKillXP + Tuning.BountyXP
        && XP(Killer) == KillerXPBefore + GapKillXP + Tuning.BountyXP
        && GapReceipt.Assists.Num() == 2 && GapReceipt.Assists[0].XPDelta == GapAssistXP && GapReceipt.Assists[1].XPDelta == GapAssistXP
        && XP(A1) == A1XPBefore + GapAssistXP && XP(A2) == A2XPBefore + GapAssistXP);
    TestTrue(TEXT("The reward raised the killer's level"), Development->FindBuild(Killer)->Level > KillerLevelBefore);
    const int64 TotalAfterGap = TotalXP();
    FLDRewardReceipt GapReplay;
    if (!Settle(Gapped, GapReplay)) { return false; }
    TestTrue(TEXT("A replay after the level-up returns the original XP and pays nothing"),
        GapReplay.Outcome == ELDRewardOutcome::Granted && GapReplay.XPDelta == GapReceipt.XPDelta
        && GapReplay.Assists.Num() == 2 && GapReplay.Assists[0].XPDelta == GapAssistXP && TotalXP() == TotalAfterGap);
    // The killer's two rewarded kills of this segment paid card offers; the next three pay one stat point each and
    // later ones pay no point.
    const int64 PointsAfterOffers = Development->FindBuild(Killer)->AwardedPoints;
    TArray<int64> PointSteps;
    for (uint32 LifeNumber = 9; LifeNumber <= 12; ++LifeNumber)
    {
        FLDRewardReceipt Extra;
        if (!Settle(ContenderDeath(LifeNumber, {}), Extra)) { return false; }
        TestTrue(FString::Printf(TEXT("Kill of life %u is granted"), LifeNumber), Extra.Outcome == ELDRewardOutcome::Granted);
        PointSteps.Add(Development->FindBuild(Killer)->AwardedPoints - PointsAfterOffers);
    }
    TestTrue(TEXT("Kills three to five of a segment pay one stat point each and the sixth pays none"),
        PointSteps == TArray<int64>({1, 2, 3, 3}));

    FLDTimelineParameters TimelineParameters;
    TArray<FLDTimelineEvent> TimelineEvents;
    if (!TestTrue(TEXT("Create a timeline for the final field"),
        FLDTimelineParameters::FromContent(Tuning, TimelineParameters, Error)
        && Mode->Timeline.Begin(TimelineParameters, 0, Error)
        && Mode->Timeline.Advance(Mode->Timeline.NextDueMs(), 0, true, true, TimelineEvents, Error)
        && Mode->Timeline.Advance(Mode->Timeline.NextDueMs(), 0, true, true, TimelineEvents, Error)
        && Mode->Timeline.DevSkipToFinalRest(Mode->Timeline.MakeView(Mode->MatchContext.Generation, 1).FieldStartedAtMs,
            TimelineEvents, Error)
        && Mode->Timeline.Advance(Mode->Timeline.NextDueMs(), 0, true, true, TimelineEvents, Error)))
    { AddError(Error); return false; }

    const int64 BeforeFinalDeath = TotalXP();
    const FLDCommittedDeath FinalDeath = ContenderDeath(13, {A1, A2});
    FLDRewardReceipt FinalReceipt;
    if (!Settle(FinalDeath, FinalReceipt)) { return false; }
    TestTrue(TEXT("A final-field kill and its assists grant no growth"),
        FinalReceipt.Outcome == ELDRewardOutcome::NoReward && FinalReceipt.Reason == ELDGrowthReason::PhaseClosed
        && FinalReceipt.Recipient == Killer && TotalXP() == BeforeFinalDeath);
    if (!Settle(FinalDeath, Replay)) { return false; }
    TestTrue(TEXT("A final-field death replay preserves its no-reward receipt"),
        Replay.Outcome == ELDRewardOutcome::NoReward && Replay.Reason == ELDGrowthReason::PhaseClosed
        && TotalXP() == BeforeFinalDeath);
    ELDRewardOutcome FieldOutcome = ELDRewardOutcome::Granted;
    ELDGrowthReason FieldReason = ELDGrowthReason::None;
    FLDRewardReceipt FieldReceipt;
    ++StepAtMs;
    if (Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, StepAtMs) != ELDCommitReject::None
        || !Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [](const auto&) { return true; }, Error)
        || !Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::DeathsAndRewards,
            [&](const FLDGameplayWritePermit& Permit)
            {
                FieldOutcome = Growth->CommitFieldReward(Killer, TEXT("airdrop"), 1, 1, ELDFieldRewardKind::BuildDraw,
                    Permit, FieldReceipt, FieldReason);
                return true;
            }, Error)
        || !Mode->FinishAuthorityStep(*Driver, Error))
    { AddError(Error); return false; }
    TestTrue(TEXT("A late final-field map reward cannot grant XP or components"),
        FieldOutcome == ELDRewardOutcome::PermanentlyRejected && FieldReason == ELDGrowthReason::PhaseClosed
        && TotalXP() == BeforeFinalDeath);
    // #305: the audit affix's skill point is paid at a camp clear, inside DeathsAndRewards; it changes no Combat projection.
    bool bPointGranted = false;
    FString PointError;
    ++StepAtMs;
    if (Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, StepAtMs) != ELDCommitReject::None
        || !Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [](const auto&) { return true; }, Error)
        || !Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::DeathsAndRewards,
            [&](const FLDGameplayWritePermit& Permit)
            {
                bPointGranted = Mode->Development->GrantSkillPoint(Killer, TEXT("ca_audit"), Permit, PointError);
                return true;
            }, Error)
        || !Mode->FinishAuthorityStep(*Driver, Error))
    { AddError(Error); return false; }
    TestTrue(TEXT("A skill point reward commits in the death and reward phase: ") + PointError, bPointGranted);
    return true;
}

// #198 build commands through admission and the Transactions commit: the opening choice learned in Q during the countdown,
// points allocated in the countdown, replay and same-terms dedupe, stale build/offer revisions, offers queued at levels 3 and
// 6, #222 build commands right after a combat action and while dead (learned, installed and allocated at once, the body
// reprojected but not healed), dead choices and allocations,
// and a queued opportunity without an eligible active waiting without an offer until a build change frees one.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoGrowthBuildCommandsTest, "Lockdown.Rules.DemoGrowthBuildCommands",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoGrowthBuildCommandsTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!GrowthTestReadFixture(*this, Catalog))
    {
        return false;
    }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const int64 WindowMs = Content.Parameters.BuildSafeWindowMs;
    const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
    if (!TestNotNull(TEXT("Isolated build command world"), World)) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };
    auto* Mode = World->SpawnActor<ALDGameMode>();
    auto* Public = World->SpawnActor<ALDGameState>();
    auto* Driver = World->SpawnActor<ALDCombatDirector>();
    auto* Growth = World->SpawnActor<ALDGrowthDirector>();
    auto* Development = World->SpawnActor<ALDDevelopmentDirector>();
    if (!Mode || !Public || !Driver || !Growth || !Development) { AddError(TEXT("Fixture actors failed to spawn")); return false; }
    Mode->bDemoWorld = Mode->bEntryAccepted = Mode->bAuthorityInitialized = true;
    Mode->GameState = Public;
    World->CopyGameState(Mode, Public);
    Mode->MatchContext = {6, FGuid::NewGuid()};
    // #198: the match opens in the opening rest R0, build step.
    Mode->MatchPhase = ELDMatchPhase::Rest;
    {
        FLDTimelineParameters TimelineParameters;
        FString TimelineError;
        if (!TestTrue(TEXT("The approved timeline begins in the R0 build step"),
            FLDTimelineParameters::FromContent(Content.Parameters, TimelineParameters, TimelineError)
            && Mode->Timeline.Begin(TimelineParameters, 0, TimelineError)))
        {
            AddError(TimelineError);
            return false;
        }
    }
    Mode->Combat = Driver;
    Mode->Growth = Growth;
    Mode->Development = Development;
    Mode->DemoContent = Catalog;
    Mode->AuthorityStep = {Mode->MatchContext, 1, 0, 0};
    const FGuid Tester(0x198, 6, 0, 1);
    const FGuid Hoarder(0x198, 6, 0, 2);
    const FGuid Skipper(0x198, 6, 0, 3);
    const TArray<FGuid> Roster = {Tester, Hoarder, Skipper};
    for (const FGuid& Id : Roster)
    {
        auto& Life = Mode->Lives.Add(Id);
        Life.Kind = ELDVictimKind::Contender;
        Life.Phase = ELDLifePhase::Alive;
        Life.Life = 1;
        Life.Revision = 2;
    }
    FString Error;
    Growth->Match = Mode->MatchContext;
    Growth->Roster = Roster;
    Growth->Content = Catalog;
    if (!TestTrue(TEXT("Growth opens"), Development->BeginMatch(Mode->MatchContext, Roster, Catalog, Error))) { AddError(Error); return false; }
    const FLDAttributeProjectionResult Plain = LDAttributeProjection::Project(FLDAttributeBuildValues(1, {}), *Catalog);
    if (!TestTrue(TEXT("The level-1 projection"), Plain.IsSuccess())) { return false; }
    for (const FGuid& Id : Roster)
    {
        FLDCombatEntityRecord& Record = Driver->Records.Add(Id);
        Record.Kind = ELDVictimKind::Contender;
        Record.Entity = Id;
        Record.Build.Level = 1;
        Record.Projection = Plain.Value.GetValue();
    }
    // Native time for every boundary below, which must stay at or below the world clock.
    for (int32 Tick = 0; Tick < 200; ++Tick) { World->Tick(LEVELTICK_TimeOnly, .1f); }
    int64 StepAtMs = 0;
    // Native motion of this fixture: every registered living body moved in the open step.
    const auto Moved = [&](const FLDGameplayWritePermit&)
    {
        for (auto& Pair : Mode->Lives) { Pair.Value.CompletedMotionStep = Mode->AuthorityStep.StepSerial; }
        return true;
    };
    const auto RunTransactions = [&](int64 AtMs)
    {
        StepAtMs = FMath::Max(AtMs, StepAtMs + 1);
        Error.Reset();
        const bool bRan = Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, StepAtMs) == ELDCommitReject::None
            && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, Moved, Error)
            && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Transactions,
                [&](const FLDGameplayWritePermit& Permit) { return Growth->ProcessTransactions(Permit, Error); }, Error)
            && Mode->FinishAuthorityStep(*Driver, Error);
        if (!bRan) { AddError(FString::Printf(TEXT("Transactions boundary at %lld ms failed: %s"), StepAtMs, *Error)); }
        return bRan;
    };
    const auto Reward = [&](const FGuid& Id, uint64 Serial, int64 Amount)
    {
        StepAtMs += 1;
        Error.Reset();
        ELDRewardOutcome Outcome = ELDRewardOutcome::None;
        ELDGrowthReason Reason = ELDGrowthReason::None;
        FLDRewardReceipt Receipt;
        const bool bRan = Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, StepAtMs) == ELDCommitReject::None
            && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, Moved, Error)
            && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Transactions, [&](const FLDGameplayWritePermit& Permit)
                {
                    Outcome = Growth->CommitFieldReward(Id, FName(TEXT("airdrop")), Serial, Amount, ELDFieldRewardKind::None, Permit, Receipt, Reason);
                    return true;
                }, Error)
            && Mode->FinishAuthorityStep(*Driver, Error);
        return TestTrue(FString::Printf(TEXT("An event reward of %lld XP is granted (%s; outcome=%u, reason=%s)"),
            Amount, *Error, uint32(Outcome), LDGrowthWire::ReasonName(Reason)),
            bRan && Outcome == ELDRewardOutcome::Granted);
    };
    const uint32 Gen = Mode->MatchContext.Generation;
    TMap<FGuid, uint64> NextRequest;
    // The command a client builds from its own accepted view; the RequestId is the next one of that contender's stream.
    const auto Base = [&](const FGuid& Id, ELDBuildCommandKind Kind)
    {
        const FLDProgressionView View = Development->ReadProgression(Id);
        FLDBuildCommand Out;
        Out.Generation = View.Generation;
        Out.Life = View.Life;
        Out.ExpectedLifePhase = View.LifePhase;
        Out.RequestId = NextRequest.FindRef(Id) + 1;
        Out.ExpectedBuildRevision = View.BuildRevision;
        Out.CatalogDigest = View.CatalogDigest;
        Out.Kind = Kind;
        return Out;
    };
    const auto Choice = [&](const FGuid& Id, FName Option, bool bLearn, uint8 Slot = FLDBuildCommand::AnySlot)
    {
        const FLDProgressionView View = Development->ReadProgression(Id);
        FLDBuildCommand Out = Base(Id, ELDBuildCommandKind::ActiveChoice);
        Out.OfferId = View.ActiveOffer.OfferId;
        Out.OfferRevision = View.ActiveOffer.OfferRevision;
        FLDDefinitionWire::Encode(Option, Out.Option);
        Out.bLearnIfPossible = bLearn;
        Out.Slot = Slot;
        return Out;
    };
    const auto Skip = [&](const FGuid& Id)
    {
        const FLDProgressionView View = Development->ReadProgression(Id);
        FLDBuildCommand Out = Base(Id, ELDBuildCommandKind::SkipActiveOffer);
        Out.OfferId = View.ActiveOffer.OfferId;
        Out.OfferRevision = View.ActiveOffer.OfferRevision;
        return Out;
    };
    const auto LearnBlueprint = [&](const FGuid& Id, FName Blueprint, uint8 Slot)
    {
        FLDBuildCommand Out = Base(Id, ELDBuildCommandKind::LearnBlueprint);
        FLDDefinitionWire::Encode(Blueprint, Out.Blueprint);
        Out.Slot = Slot;
        return Out;
    };
    const auto Allocate = [&](const FGuid& Id, TArray<uint8> Counts)
    {
        FLDBuildCommand Out = Base(Id, ELDBuildCommandKind::AllocatePoints);
        Out.PointCounts = MoveTemp(Counts);
        return Out;
    };
    const auto Query = [&](const FGuid& Id, uint64 RequestId)
    {
        FLDReceiptQuery Lookup;
        Lookup.Generation = Gen;
        Lookup.Family = ELDGrowthFamily::Build;
        Lookup.RequestId = RequestId;
        return Development->QueryBuildReceipt(Id, Lookup);
    };
    // Admits Command, commits it at AtMs and returns its final receipt (an empty one when it never finalized).
    const auto Commit = [&](const FGuid& Id, const FLDBuildCommand& Command, int64 AtMs, const TCHAR* What) -> FLDBuildReceipt
    {
        const FLDSubmitResult Admitted = Development->QueueBuild(Id, Command);
        if (!TestTrue(FString::Printf(TEXT("%s is admitted (%s)"), What, LDGrowthWire::ReasonName(LDGrowthWire::Reason(Admitted.Reason))),
            Admitted.Status == ELDAdmissionStatus::AcceptedPending && Admitted.bSequenceReserved))
        {
            return FLDBuildReceipt();
        }
        NextRequest.FindOrAdd(Id) = Command.RequestId;
        const FLDBuildReceiptQueryResult Pending = Query(Id, Command.RequestId);
        TestTrue(FString::Printf(TEXT("%s is pending until the Transactions phase"), What), Pending.Lookup == ELDReceiptLookup::Pending
            && Pending.bHasPending && Pending.Pending.OriginalLife == Command.Life);
        if (!RunTransactions(AtMs)) { return FLDBuildReceipt(); }
        const FLDBuildReceiptQueryResult Final = Query(Id, Command.RequestId);
        TestTrue(FString::Printf(TEXT("%s finalizes"), What), Final.Lookup == ELDReceiptLookup::Final && Final.bHasReceipt);
        return Final.Receipt;
    };
    const auto Rejected = [&](const FLDBuildReceipt& Receipt, ELDGrowthReason Reason, const TCHAR* What)
    {
        return TestTrue(FString::Printf(TEXT("%s is rejected"), What), Receipt.Header.Outcome == ELDReceiptOutcome::Rejected)
            && GrowthTestReason(*this, FString::Printf(TEXT("%s (reason)"), What), LDGrowthWire::Reason(Receipt.Header.Reason), Reason);
    };
    const auto BuildOf = [&](const FGuid& Id) -> const FLDGrowthBuild& { return *Development->FindBuild(Id); };
    const auto ProgressionOf = [&](const FGuid& Id) -> const FLDProgressionState& { return *Development->FindProgression(Id); };
    const auto Unspent = [&](const FGuid& Id) { return Development->ReadProgression(Id).UnspentPoints; };
    const auto FightOf = [&](const FGuid& Id) -> FLDCombatEntityRecord& { return Driver->Records.FindChecked(Id); };

    const FLDProgressionView SkipOpening = Development->ReadProgression(Skipper);
    const int64 SkipPoints = Content.Parameters.ActiveSkipPoints;
    if (!TestTrue(TEXT("The opening offer advertises its stat points for declining"),
        SkipOpening.bHasActiveOffer && SkipOpening.ActiveOffer.SkipPoints == SkipPoints && SkipPoints > 0)) { return false; }
    FLDBuildCommand SkipStale = Skip(Skipper);
    ++SkipStale.OfferRevision;
    Rejected(Commit(Skipper, SkipStale, 100, TEXT("Skipping against a stale offer revision")),
        ELDGrowthReason::OfferGuardStale, TEXT("Skipping against a stale offer revision"));
    const FLDBuildCommand SkipOpeningCommand = Skip(Skipper);
    const FLDBuildReceipt SkipOpeningReceipt = Commit(Skipper, SkipOpeningCommand, 101, TEXT("Skipping the opening offer"));
    const FLDProgressionView AfterSkipOpening = Development->ReadProgression(Skipper);
    TestTrue(TEXT("Skipping consumes the offer once, pays its stat points and still opens the opening card offer"),
        SkipOpeningReceipt.Header.Outcome == ELDReceiptOutcome::Applied && SkipOpeningReceipt.PointsDelta == SkipPoints
        && AfterSkipOpening.UnspentPoints == 3 + SkipPoints
        && SkipOpeningReceipt.OpportunityOrdinal == 1 && SkipOpeningReceipt.UnspentPointsAfter == 3 + SkipPoints
        && BuildOf(Skipper).Actives.IsEmpty() && ProgressionOf(Skipper).ActiveConsumed == 1
        && ProgressionOf(Skipper).Records.Num() == 1 && ProgressionOf(Skipper).Records[0].Chosen.IsNone()
        && AfterSkipOpening.bHasCardOffer && AfterSkipOpening.CardOffer.Source == ELDCardOfferSource::Opening
        && AfterSkipOpening.CardOffer.Options.Num() == 3);
    const uint64 RevisionAfterSkip = BuildOf(Skipper).Revision;
    const FLDSubmitResult SkipReplay = Development->QueueBuild(Skipper, SkipOpeningCommand);
    TestTrue(TEXT("Replaying a skip returns the original award without awarding again"),
        SkipReplay.Status == ELDAdmissionStatus::Final && SkipReplay.bHasBuildReceipt
        && SkipReplay.BuildReceipt.PointsDelta == SkipPoints && BuildOf(Skipper).Revision == RevisionAfterSkip
        && Unspent(Skipper) == 3 + SkipPoints);
    FLDBuildCommand SkipConsumed = Skip(Skipper);
    SkipConsumed.OfferId = SkipOpening.ActiveOffer.OfferId;
    SkipConsumed.OfferRevision = SkipOpening.ActiveOffer.OfferRevision;
    Rejected(Commit(Skipper, SkipConsumed, 102, TEXT("Skipping an already consumed offer")),
        ELDGrowthReason::OfferAlreadyCommitted, TEXT("Skipping an already consumed offer"));
    TestEqual(TEXT("An already consumed offer awards no points"), Unspent(Skipper), 3 + SkipPoints);

    // ---- Admission: the shape of each kind, the match and the membership ----
    const FLDProgressionView Opening = Development->ReadProgression(Tester);
    if (!TestTrue(TEXT("The tester holds the opening offer"), Opening.bHasActiveOffer && Opening.ActiveOffer.Options.Num() == 3)) { return false; }
    const FName First = Opening.ActiveOffer.Options[0];
    const auto Refused = [&](const TCHAR* What, const FLDBuildCommand& Command, ELDGrowthReason Reason)
    {
        const FLDSubmitResult Result = Development->QueueBuild(Tester, Command);
        TestTrue(FString::Printf(TEXT("%s is refused at admission"), What),
            Result.Status == ELDAdmissionStatus::AdmissionRejected && !Result.bSequenceReserved && !Result.bHasBuildReceipt);
        GrowthTestReason(*this, FString::Printf(TEXT("%s (admission reason)"), What), LDGrowthWire::Reason(Result.Reason), Reason);
    };
    const FLDBuildCommand Good = Choice(Tester, First, true);
    FLDBuildCommand Bad = Good;
    Bad.Option = FLDDefinitionWire();
    Refused(TEXT("An active choice without an option"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = Good;
    Bad.OfferId.Invalidate();
    Refused(TEXT("An active choice without an offer"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = Good;
    Bad.PointCounts = {1, 0, 0, 0, 0};
    Refused(TEXT("An active choice carrying points"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = Good;
    FLDDefinitionWire::Encode(FName(TEXT("active_seethe")), Bad.Blueprint);
    Refused(TEXT("An active choice naming a blueprint"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = Good;
    Bad.Slot = 3;
    Refused(TEXT("An active choice preferring a slot past E"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = Good;
    Bad.bLearnIfPossible = false;
    Bad.Slot = 1;
    Refused(TEXT("An active choice preferring a slot without asking to learn"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = LearnBlueprint(Tester, First, FLDBuildCommand::AnySlot);
    Refused(TEXT("A blueprint learn without a slot"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = LearnBlueprint(Tester, First, 0);
    Bad.OfferId = Good.OfferId;
    Refused(TEXT("A blueprint learn naming an offer"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = LearnBlueprint(Tester, First, 0);
    Bad.bLearnIfPossible = true;
    Refused(TEXT("A blueprint learn asking to learn if possible"), Bad, ELDGrowthReason::InvalidRequest);
    Refused(TEXT("An allocation without a count per stat"), Allocate(Tester, {1, 0, 0, 0}), ELDGrowthReason::InvalidRequest);
    Refused(TEXT("An allocation of no point"), Allocate(Tester, {0, 0, 0, 0, 0}), ELDGrowthReason::InvalidRequest);
    Bad = Allocate(Tester, {1, 0, 0, 0, 0});
    Bad.Slot = 0;
    Refused(TEXT("An allocation naming a slot"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = Good;
    Bad.Kind = ELDBuildCommandKind::None;
    Refused(TEXT("A command without a kind"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = Good;
    Bad.Kind = static_cast<ELDBuildCommandKind>(4);
    Refused(TEXT("An unknown command kind"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = Good;
    Bad.ExpectedBuildRevision = 0;
    Refused(TEXT("A command without a build revision"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = Good;
    Bad.ExpectedLifePhase = ELDLifePhase::Unspawned;
    Refused(TEXT("A command of an unspawned contender"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = Good;
    Bad.Generation = Gen + 1;
    Refused(TEXT("A command of another match"), Bad, ELDGrowthReason::OldMatch);
    GrowthTestReason(*this, TEXT("A caller outside the roster is refused"),
        LDGrowthWire::Reason(Development->QueueBuild(FGuid(0x198, 6, 0, 9), Good).Reason), ELDGrowthReason::NotContender);
    Bad = Good;
    Bad.RequestId = 2;
    Refused(TEXT("A first request that skips id 1"), Bad, ELDGrowthReason::OutOfOrder);
    // A respec takes everything back without counts or single points back with one count per stat (the stat bar's refund).
    FLDBuildCommand Refund = Base(Tester, ELDBuildCommandKind::Respec);
    Refund.PointCounts = {0, 0, 1, 0, 0};
    Refund.RequestId = 2;
    Refused(TEXT("A single-point respec passes the shape (then skips id 1)"), Refund, ELDGrowthReason::OutOfOrder);
    Refund.PointCounts = {0, 0, 1, 0};
    Refused(TEXT("A respec without a count per stat"), Refund, ELDGrowthReason::InvalidRequest);
    Refund.PointCounts = {0, 0, 0, 0, 0};
    Refused(TEXT("A respec of no point"), Refund, ELDGrowthReason::InvalidRequest);

    // ---- Countdown: the opening choice is learned at once, points are allocated whatever the window ----
    FightOf(Tester).LastBuildUnsafeAtMs = 1;
    const FLDBuildReceipt Opened = Commit(Tester, Good, 1000, TEXT("The opening choice in the countdown"));
    TestTrue(TEXT("The opening choice is applied and learned into Q"), Opened.Header.Outcome == ELDReceiptOutcome::Applied
        && Opened.Kind == ELDBuildCommandKind::ActiveChoice && Opened.DefinitionId == First && Opened.OpportunityOrdinal == 1
        && Opened.ChoiceResult == ELDBuildChoiceResult::Learned && Opened.LearnedSlot == 0
        && LDGrowthWire::Reason(Opened.StoredReason) == ELDGrowthReason::None && Opened.OfferId == Opening.ActiveOffer.OfferId
        && !Opened.bHasNextOffer && Opened.UnspentPointsAfter == 3);
    TestTrue(TEXT("The build holds it in Q; the opportunity is consumed with nothing left queued"),
        BuildOf(Tester).Actives.Num() == 1 && BuildOf(Tester).Actives[0].Id == First && BuildOf(Tester).Actives[0].Slot == 0
        && ProgressionOf(Tester).ActiveConsumed == 1 && ProgressionOf(Tester).QueuedActiveOpportunities() == 0
        && !ProgressionOf(Tester).Offer.IsSet() && ProgressionOf(Tester).Records.Num() == 1
        && ProgressionOf(Tester).Records[0].Chosen == First && ProgressionOf(Tester).Records[0].RequestId == Good.RequestId);
    TestTrue(TEXT("The receipt names the committed revisions and Combat installed the active in Q"),
        Opened.Header.Revisions.bHasBuild && Opened.Header.Revisions.BuildRevision == BuildOf(Tester).Revision
        && Opened.Header.Revisions.ProgressionRevision == ProgressionOf(Tester).Revision
        && FightOf(Tester).Installed.BuildRevision == BuildOf(Tester).Revision && FightOf(Tester).Build.Actives.Num() == 1
        && FightOf(Tester).Build.Actives[0].AbilityId == First && FightOf(Tester).Build.Actives[0].Entry == ELDCombatEntry::Q);
    const uint64 RevisionAfterOpening = BuildOf(Tester).Revision;
    const FLDSubmitResult Replayed = Development->QueueBuild(Tester, Good);
    TestTrue(TEXT("A replay answers the original receipt and changes nothing"), Replayed.Status == ELDAdmissionStatus::Final
        && Replayed.bHasBuildReceipt && Replayed.BuildReceipt.Header.RequestId == Good.RequestId
        && Replayed.BuildReceipt.ChoiceResult == ELDBuildChoiceResult::Learned && BuildOf(Tester).Revision == RevisionAfterOpening);
    FLDBuildCommand Conflict = Good;
    Conflict.Option = FLDDefinitionWire();
    FLDDefinitionWire::Encode(Opening.ActiveOffer.Options[1], Conflict.Option);
    Refused(TEXT("The same request id with another option"), Conflict, ELDGrowthReason::RequestConflict);
    FLDBuildCommand Missing = Choice(Tester, Opening.ActiveOffer.Options[1], true);
    Missing.OfferId = FGuid(0x198, 6, 1, 2);
    Missing.OfferRevision = 1;
    Rejected(Commit(Tester, Missing, 1001, TEXT("A choice without a current offer")), ELDGrowthReason::NoActiveOffer,
        TEXT("A choice without a current offer"));
    FLDBuildCommand Consumed = Choice(Tester, Opening.ActiveOffer.Options[1], true);
    Consumed.OfferId = Opening.ActiveOffer.OfferId;
    Consumed.OfferRevision = Opening.ActiveOffer.OfferRevision;
    Rejected(Commit(Tester, Consumed, 1002, TEXT("A second choice of the consumed opening offer")), ELDGrowthReason::OfferAlreadyCommitted,
        TEXT("A second choice of the consumed opening offer"));

    // One physique and two strength points, at their design-order positions.
    const int32 PhysiqueAt = Content.StatDesignIndex(TEXT("stat_physique")), StrengthAt = Content.StatDesignIndex(TEXT("stat_strength"));
    if (!TestTrue(TEXT("The catalog has physique and strength"), PhysiqueAt != INDEX_NONE && StrengthAt != INDEX_NONE)) { return false; }
    TArray<uint8> Counts;
    Counts.SetNumZeroed(Content.Stats.Num());
    Counts[PhysiqueAt] = 1;
    Counts[StrengthAt] = 2;
    TArray<int32> Allocated;
    for (const uint8 Count : Counts) { Allocated.Add(Count); }
    const FLDBuildCommand Spend = Allocate(Tester, Counts);
    const FLDBuildReceipt Spent = Commit(Tester, Spend, 1003, TEXT("Allocating the opening points in the countdown"));
    const FLDAttributeProjectionResult Expected = LDAttributeProjection::Project(FLDAttributeBuildValues(1,
        {FLDStatPointsValue(TEXT("stat_physique"), 1), FLDStatPointsValue(TEXT("stat_strength"), 2)}), *Catalog);
    TestTrue(TEXT("The allocation is applied in one step and reported per stat"), Spent.Header.Outcome == ELDReceiptOutcome::Applied
        && Spent.Kind == ELDBuildCommandKind::AllocatePoints && Spent.PointsSpent == Counts
        && Spent.UnspentPointsAfter == 0 && BuildOf(Tester).StatPoints == Allocated && Unspent(Tester) == 0);
    TestTrue(TEXT("Combat projects the allocated points"), Expected.IsSuccess() && FightOf(Tester).Installed.BuildRevision == BuildOf(Tester).Revision
        && FightOf(Tester).Projection.Final.ADP2 == Expected.Value->Final.ADP2
        && FightOf(Tester).Projection.Final.MaxHPP2 == Expected.Value->Final.MaxHPP2
        && FightOf(Tester).Projection.Final.ADP2 > Plain.Value->Final.ADP2);
    const uint64 RevisionAfterPoints = BuildOf(Tester).Revision;
    Rejected(Commit(Tester, Allocate(Tester, {0, 0, 0, 0, 1}), 1004, TEXT("A point with none left")), ELDGrowthReason::NotEnoughPoints,
        TEXT("A point with none left"));
    TestTrue(TEXT("A refused allocation changes nothing"), BuildOf(Tester).Revision == RevisionAfterPoints
        && BuildOf(Tester).StatPoints == Allocated);

    // ---- Spec §6.4: the opening card offer follows the opening active; a pick installs in the same commit ----
    const FLDProgressionView Picking = Development->ReadProgression(Tester);
    if (!TestTrue(TEXT("The chosen opening active opens the opening card offer with the free rerolls and six slots"),
        Picking.bHasCardOffer && Picking.CardOffer.Source == ELDCardOfferSource::Opening && Picking.CardOffer.Ordinal == 1
        && Picking.CardOffer.Options.Num() == 3 && GrowthTestDistinct(Picking.CardOffer.Options)
        && Picking.Cards.IsEmpty() && Picking.CardRerolls == Content.Parameters.Cards.FreeRerolls
        && Picking.CardCapacity == Content.Parameters.Cards.CapacityBase)) { return false; }
    // A card kind against the current card offer.
    const auto CardOffer = [&](const FGuid& Id, ELDBuildCommandKind Kind, FName Option = NAME_None)
    {
        const FLDProgressionView View = Development->ReadProgression(Id);
        FLDBuildCommand Out = Base(Id, Kind);
        Out.OfferId = View.CardOffer.OfferId;
        Out.OfferRevision = View.CardOffer.OfferRevision;
        if (!Option.IsNone()) { FLDDefinitionWire::Encode(Option, Out.Option); }
        return Out;
    };
    const auto Place = [](FLDBuildCommand& Out, const FLDCardTarget& Target)
    {
        Out.CardTarget = Target.Kind;
        if (!Target.Active.IsNone()) { FLDDefinitionWire::Encode(Target.Active, Out.TargetDefinition); }
        Out.Element = Target.Element;
    };
    const FName Taken = Picking.CardOffer.Options[0];
    FLDCardTarget TakenAt;
    if (!TestTrue(TEXT("The offered card has a legal place in the opening build"),
        LDProgression::DefaultCardTarget(Content, BuildOf(Tester), Taken, TakenAt))) { return false; }
    Bad = CardOffer(Tester, ELDBuildCommandKind::PickCard, Taken);
    Place(Bad, TakenAt);
    Refused(TEXT("A pick naming a place without asking to install"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = CardOffer(Tester, ELDBuildCommandKind::PickCard, Taken);
    Bad.bInstallIfPossible = true;
    Refused(TEXT("A pick asking to install without a place"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = CardOffer(Tester, ELDBuildCommandKind::PickCard, Taken);
    Bad.PointCounts = {1, 0, 0, 0, 0};
    Refused(TEXT("A pick carrying points"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = CardOffer(Tester, ELDBuildCommandKind::RerollCards, Taken);
    Refused(TEXT("A reroll naming a card"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = Base(Tester, ELDBuildCommandKind::InstallCard);
    Bad.CardSerial = 1;
    Bad.CardTarget = static_cast<ELDCardTargetKind>(9);
    Refused(TEXT("An install naming an unknown place"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = Base(Tester, ELDBuildCommandKind::InstallCard);
    Bad.CardSerial = 1;
    Bad.CardTarget = ELDCardTargetKind::Body;
    Bad.Element = static_cast<ELDDemoElement>(7);
    Refused(TEXT("An install naming an unknown element"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = Base(Tester, ELDBuildCommandKind::UninstallCard);
    Bad.CardSerial = 1;
    Bad.CardTarget = ELDCardTargetKind::Body;
    Refused(TEXT("An uninstall naming a place"), Bad, ELDGrowthReason::InvalidRequest);
    Bad = Good;
    Bad.CardSerial = 1;
    Refused(TEXT("An active choice naming a card"), Bad, ELDGrowthReason::InvalidRequest);
    FLDBuildCommand Pick = CardOffer(Tester, ELDBuildCommandKind::PickCard, Taken);
    Pick.bInstallIfPossible = true;
    Place(Pick, TakenAt);
    const FLDBuildReceipt Picked = Commit(Tester, Pick, 1006, TEXT("Picking the opening card"));
    const FLDCardInstance* PickedInstance = BuildOf(Tester).FindCard(Picked.CardSerial);
    TestTrue(TEXT("The pick is installed in the same commit and Combat installs it"), Picked.Header.Outcome == ELDReceiptOutcome::Applied
        && Picked.Kind == ELDBuildCommandKind::PickCard && Picked.CardId == Taken && Picked.CardSerial == 1 && Picked.bCardInstalled
        && LDGrowthWire::Reason(Picked.InstallStoredReason) == ELDGrowthReason::None && PickedInstance && PickedInstance->OfferOrdinal == 1
        && PickedInstance->Target == TakenAt && FightOf(Tester).Installed.BuildRevision == BuildOf(Tester).Revision
        && FightOf(Tester).Build.Cards.Num() == 1 && FightOf(Tester).Build.Cards[0].CardId == Taken);
    const FLDProgressionView PickedView = Development->ReadProgression(Tester);
    TestTrue(TEXT("The pick closes the offer and the owner view lists the installed copy"),
        !PickedView.bHasCardOffer && PickedView.Cards.Num() == 1 && PickedView.Cards[0].DefinitionId == Taken
        && PickedView.Cards[0].IsInstalled() && PickedView.Cards[0].Serial == 1);
    FLDBuildCommand SecondPick = Pick;
    SecondPick.RequestId = NextRequest.FindRef(Tester) + 1;
    SecondPick.ExpectedBuildRevision = BuildOf(Tester).Revision;
    Rejected(Commit(Tester, SecondPick, 1007, TEXT("A second pick of the closed offer")), ELDGrowthReason::NoCardOffer,
        TEXT("A second pick of the closed offer"));
    FLDBuildCommand Off = Base(Tester, ELDBuildCommandKind::UninstallCard);
    Off.CardSerial = 1;
    const FLDBuildReceipt Removed = Commit(Tester, Off, 1007, TEXT("Uninstalling in the opening rest"));
    TestTrue(TEXT("The rest window uninstalls it back to the library"), Removed.Header.Outcome == ELDReceiptOutcome::Applied
        && !BuildOf(Tester).FindCard(1)->IsInstalled() && FightOf(Tester).Build.Cards.IsEmpty());
    FLDBuildCommand On = Base(Tester, ELDBuildCommandKind::InstallCard);
    On.CardSerial = 1;
    Place(On, TakenAt);
    const FLDBuildReceipt Reinstalled = Commit(Tester, On, 1007, TEXT("Re-installing in the opening rest"));
    TestTrue(TEXT("The rest window re-installs a library card"), Reinstalled.Header.Outcome == ELDReceiptOutcome::Applied
        && Reinstalled.bCardInstalled && FightOf(Tester).Build.Cards.Num() == 1);
    FLDBuildCommand Unowned = Base(Tester, ELDBuildCommandKind::InstallCard);
    Unowned.CardSerial = 9;
    Place(Unowned, TakenAt);
    Rejected(Commit(Tester, Unowned, 1008, TEXT("Installing an unowned card")), ELDGrowthReason::NotOwned, TEXT("Installing an unowned card"));
    TestTrue(TEXT("The refused card commands changed nothing"), BuildOf(Tester).Cards.Num() == 1
        && BuildOf(Tester).Cards[0].IsInstalled() && FightOf(Tester).Build.Cards.Num() == 1);

    // ---- Development: level 3 queues an offer of every active but the learned one ----
    Mode->MatchPhase = ELDMatchPhase::Development;
    FightOf(Tester).LastBuildUnsafeAtMs = 0;
    if (!Reward(Skipper, 4, 590)) { return false; }
    const FLDProgressionView QueuedSkips = Development->ReadProgression(Skipper);
    if (!TestTrue(TEXT("Level 6 has two queued opportunities behind a single generated offer"),
        QueuedSkips.Level == 6 && QueuedSkips.QueuedActiveOpportunities == 2 && QueuedSkips.bHasActiveOffer
        && QueuedSkips.ActiveOffer.OpportunityOrdinal == 2)) { return false; }
    const FLDBuildReceipt FirstQueuedSkip = Commit(Skipper, Skip(Skipper), StepAtMs + 1, TEXT("Skipping the first queued offer"));
    const FLDProgressionView NextSkip = Development->ReadProgression(Skipper);
    TestTrue(TEXT("Skipping one queued offer generates the next distinct group"),
        FirstQueuedSkip.Header.Outcome == ELDReceiptOutcome::Applied && FirstQueuedSkip.PointsDelta == SkipPoints
        && NextSkip.QueuedActiveOpportunities == 1 && NextSkip.bHasActiveOffer && NextSkip.ActiveOffer.OpportunityOrdinal == 3
        && NextSkip.ActiveOffer.OfferId != QueuedSkips.ActiveOffer.OfferId);
    const FLDBuildReceipt LastQueuedSkip = Commit(Skipper, Skip(Skipper), StepAtMs + 1, TEXT("Skipping the next queued offer"));
    TestTrue(TEXT("The next group is consumed independently"),
        LastQueuedSkip.Header.Outcome == ELDReceiptOutcome::Applied && LastQueuedSkip.PointsDelta == SkipPoints
        && Development->ReadProgression(Skipper).QueuedActiveOpportunities == 0 && ProgressionOf(Skipper).ActiveConsumed == 3);
    if (!Reward(Tester, 1, 140)) { return false; }
    const FLDProgressionView Three = Development->ReadProgression(Tester);
    TestTrue(TEXT("Level 3 queues opportunity 2 with an offer and adds 6 points"), Three.Level == 3 && Three.ActiveOpportunitiesEarned == 2
        && Three.QueuedActiveOpportunities == 1 && Three.bHasActiveOffer && Three.ActiveOffer.OpportunityOrdinal == 2
        && Three.ActiveOffer.Options.Num() == 3 && GrowthTestDistinct(Three.ActiveOffer.Options)
        && !Three.ActiveOffer.Options.Contains(First) && Three.UnspentPoints == 6);
    TestTrue(TEXT("Levels 2 and 3 queue a level-up card offer (plus an optional odd-level medal); the head is drawn at once"),
        Three.bHasCardOffer && Three.CardOffer.Source == ELDCardOfferSource::LevelUp && Three.CardOffer.Ordinal == 2
        && Three.CardOffer.Options.Num() == 3
        && (Three.Cards.Num() == 1 || (Three.Cards.Num() == 2 && !Three.Cards[1].IsInstalled())) && Three.Cards[0].Serial == 1);
    // #222: the field moves cards too; Combat follows each commit.
    FLDBuildCommand FieldOffCommand = Base(Tester, ELDBuildCommandKind::UninstallCard);
    FieldOffCommand.CardSerial = 1;
    const FLDBuildReceipt FieldOff = Commit(Tester, FieldOffCommand, StepAtMs + 1, TEXT("Uninstalling on the field"));
    TestTrue(TEXT("The field uninstalls it back to the library and Combat drops it"), FieldOff.Header.Outcome == ELDReceiptOutcome::Applied
        && !BuildOf(Tester).FindCard(1)->IsInstalled() && FightOf(Tester).Build.Cards.IsEmpty());
    FLDBuildCommand FieldOnCommand = Base(Tester, ELDBuildCommandKind::InstallCard);
    FieldOnCommand.CardSerial = 1;
    Place(FieldOnCommand, TakenAt);
    const FLDBuildReceipt FieldOn = Commit(Tester, FieldOnCommand, StepAtMs + 1, TEXT("Re-installing on the field"));
    TestTrue(TEXT("The field re-installs a library card and Combat installs it"),
        FieldOn.Header.Outcome == ELDReceiptOutcome::Applied && FieldOn.bCardInstalled && FightOf(Tester).Build.Cards.Num() == 1);
    const uint64 BuildBeforeRefusals = BuildOf(Tester).Revision;
    FLDBuildCommand Stale = Allocate(Tester, {1, 0, 0, 0, 0});
    Stale.ExpectedBuildRevision -= 1;
    Rejected(Commit(Tester, Stale, StepAtMs + 1, TEXT("An allocation against an older build revision")), ELDGrowthReason::BuildStale,
        TEXT("An allocation against an older build revision"));
    FLDBuildCommand Foreign = Allocate(Tester, {1, 0, 0, 0, 0});
    Foreign.CatalogDigest.Bytes[0] ^= 0xFF;
    Rejected(Commit(Tester, Foreign, StepAtMs + 1, TEXT("A command for another catalog")), ELDGrowthReason::CatalogMismatch,
        TEXT("A command for another catalog"));
    FLDBuildCommand LaterLife = Allocate(Tester, {1, 0, 0, 0, 0});
    LaterLife.Life = 2;
    Rejected(Commit(Tester, LaterLife, StepAtMs + 1, TEXT("A command of another life")), ELDGrowthReason::OldLife,
        TEXT("A command of another life"));
    FLDBuildCommand WrongPhase = Allocate(Tester, {1, 0, 0, 0, 0});
    WrongPhase.ExpectedLifePhase = ELDLifePhase::Dead;
    Rejected(Commit(Tester, WrongPhase, StepAtMs + 1, TEXT("A command expecting another life phase")), ELDGrowthReason::LifePhaseChanged,
        TEXT("A command expecting another life phase"));
    FLDBuildCommand OldGuard = Choice(Tester, Three.ActiveOffer.Options[0], true);
    OldGuard.OfferRevision += 1;
    Rejected(Commit(Tester, OldGuard, StepAtMs + 1, TEXT("A choice against another offer revision")), ELDGrowthReason::OfferGuardStale,
        TEXT("A choice against another offer revision"));
    FLDBuildCommand Unknown = Choice(Tester, Three.ActiveOffer.Options[0], true);
    Unknown.OfferId = FGuid(0x198, 6, 1, 1);
    Rejected(Commit(Tester, Unknown, StepAtMs + 1, TEXT("A choice of an unknown offer")), ELDGrowthReason::UnknownOffer,
        TEXT("A choice of an unknown offer"));
    Rejected(Commit(Tester, Choice(Tester, First, true), StepAtMs + 1, TEXT("A choice of an active outside the offer")),
        ELDGrowthReason::InvalidOption, TEXT("A choice of an active outside the offer"));
    TestTrue(TEXT("Every refusal left the offer and the build untouched"), Development->ReadProgression(Tester).ActiveOffer.OfferId
        == Three.ActiveOffer.OfferId && BuildOf(Tester).Revision == BuildBeforeRefusals && Unspent(Tester) == 6);

    // ---- #222: a combat action no longer blocks choosing, learning or allocating ----
    const int64 CombatAt = StepAtMs + 10;
    FightOf(Tester).LastBuildUnsafeAtMs = CombatAt;
    TestEqual(TEXT("Combat still reads its last combat action for the HUD's combat fold"), Driver->ReadBuildSafeAtMs(Tester),
        CombatAt + WindowMs);
    const FName Chosen = Three.ActiveOffer.Options[0];
    const FLDBuildReceipt Stored = Commit(Tester, Choice(Tester, Chosen, false), CombatAt + 1, TEXT("A choice kept as a blueprint right after combat"));
    TestTrue(TEXT("Right after combat a choice that does not ask to learn consumes its offer and keeps the blueprint without a reason"),
        Stored.Header.Outcome == ELDReceiptOutcome::Applied && Stored.ChoiceResult == ELDBuildChoiceResult::StoredAsBlueprint
        && LDGrowthWire::Reason(Stored.StoredReason) == ELDGrowthReason::None && Stored.OpportunityOrdinal == 2
        && BuildOf(Tester).PendingBlueprints == TArray<FName>({Chosen}) && BuildOf(Tester).Actives.Num() == 1
        && ProgressionOf(Tester).ActiveConsumed == 2 && !ProgressionOf(Tester).Offer.IsSet());
    TestEqual(TEXT("A blueprint alone does not reach Combat"), FightOf(Tester).Build.Actives.Num(), 1);
    const FLDBuildReceipt Safe = Commit(Tester, Allocate(Tester, {0, 1, 0, 0, 0}), CombatAt + 2, TEXT("Allocating right after combat"));
    TestTrue(TEXT("Right after combat the allocation is applied"), Safe.Header.Outcome == ELDReceiptOutcome::Applied
        && Safe.UnspentPointsAfter == 5);
    Rejected(Commit(Tester, LearnBlueprint(Tester, Chosen, 0), CombatAt + 3, TEXT("Learning into the occupied Q")),
        ELDGrowthReason::SlotOccupied, TEXT("Learning into the occupied Q"));
    const FName MissingBlueprint = Opening.ActiveOffer.Options[1] != Chosen
        ? Opening.ActiveOffer.Options[1] : Opening.ActiveOffer.Options[2];
    if (!TestTrue(TEXT("The unowned blueprint differs from the stored choice"),
        MissingBlueprint != Chosen && MissingBlueprint != First && !BuildOf(Tester).HasBlueprint(MissingBlueprint))) { return false; }
    Rejected(Commit(Tester, LearnBlueprint(Tester, MissingBlueprint, 1), CombatAt + 3, TEXT("Learning without the blueprint")),
        ELDGrowthReason::NoBlueprint, TEXT("Learning without the blueprint"));
    const FLDBuildReceipt Learned = Commit(Tester, LearnBlueprint(Tester, Chosen, 1), CombatAt + 4, TEXT("Learning right after combat"));
    TestTrue(TEXT("Right after combat the blueprint is learned into W and Combat installs it"), Learned.Header.Outcome == ELDReceiptOutcome::Applied
        && Learned.Kind == ELDBuildCommandKind::LearnBlueprint && Learned.ChoiceResult == ELDBuildChoiceResult::Learned
        && Learned.LearnedSlot == 1 && Learned.DefinitionId == Chosen && BuildOf(Tester).PendingBlueprints.IsEmpty()
        && BuildOf(Tester).Actives.Num() == 2 && BuildOf(Tester).Actives[1].Id == Chosen && BuildOf(Tester).Actives[1].Slot == 1
        && FightOf(Tester).Build.Actives.Num() == 2 && FightOf(Tester).Installed.BuildRevision == BuildOf(Tester).Revision);

    // ---- Dead: a choice is stored, a learn waits for the next life, points can be allocated ----
    Mode->Lives.FindChecked(Tester).Phase = ELDLifePhase::Dead;
    if (!Reward(Tester, 2, 450)) { return false; }
    const FLDProgressionView Six = Development->ReadProgression(Tester);
    TestTrue(TEXT("Level 6 queues opportunity 3 with an offer of the remaining actives and adds 9 points"), Six.Level == 6
        && Six.ActiveOpportunitiesEarned == 3 && Six.QueuedActiveOpportunities == 1 && Six.bHasActiveOffer
        && Six.ActiveOffer.OpportunityOrdinal == 3 && !Six.ActiveOffer.Options.Contains(First) && !Six.ActiveOffer.Options.Contains(Chosen)
        && Six.UnspentPoints == 14 && Six.ActiveOffer.OfferRevision > Three.ActiveOffer.OfferRevision);
    const FName DeadPick = Six.ActiveOffer.Options[0];
    const FLDBuildReceipt DeadChoice = Commit(Tester, Choice(Tester, DeadPick, true), StepAtMs + 1, TEXT("A choice while dead"));
    TestTrue(TEXT("A dead contender chooses and learns into the empty E at once (#222)"),
        DeadChoice.Header.Outcome == ELDReceiptOutcome::Applied && DeadChoice.ChoiceResult == ELDBuildChoiceResult::Learned
        && DeadChoice.LearnedSlot == 2 && LDGrowthWire::Reason(DeadChoice.StoredReason) == ELDGrowthReason::None
        && !BuildOf(Tester).HasBlueprint(DeadPick) && BuildOf(Tester).ActiveInSlot(2) != INDEX_NONE
        && Development->ReadProgression(Tester).QueuedActiveOpportunities == 0);
    TestTrue(TEXT("The dead learn reaches the persistent Combat build without reviving the contender"),
        FightOf(Tester).Build.Actives.Num() == 3 && FightOf(Tester).Installed.BuildRevision == BuildOf(Tester).Revision
        && Mode->Lives.FindChecked(Tester).Phase == ELDLifePhase::Dead);
    FightOf(Tester).LastBuildUnsafeAtMs = StepAtMs;
    const FLDBuildReceipt DeadPoints = Commit(Tester, Allocate(Tester, {0, 0, 0, 0, 2}), StepAtMs + 1, TEXT("Allocating while dead"));
    TestTrue(TEXT("The death wait allows allocating, inside the window too"), DeadPoints.Header.Outcome == ELDReceiptOutcome::Applied
        && DeadPoints.UnspentPointsAfter == 12 && BuildOf(Tester).StatPoints
            == TArray<int32>({Allocated[0], Allocated[1] + 1, Allocated[2], Allocated[3], Allocated[4] + 2}));

    // ---- An opportunity without an eligible active waits without an offer and never blocks points ----
    {
        auto& Hoard = Development->Records.FindChecked(Hoarder);
        for (const FLDDemoAbilityDefinition& Ability : Content.Abilities)
        {
            Hoard.Build.PendingBlueprints.Add(FName(*Ability.Id));
        }
        LDProgression::NormalizeBuild(Hoard.Build);
        FLDActiveOpportunityRecord& Record = Hoard.Progression.Records.AddDefaulted_GetRef();
        Record.Ordinal = 1;
        Record.OfferId = Hoard.Progression.Offer->OfferId;
        Record.Chosen = Hoard.Progression.Offer->Options[0];
        Hoard.Progression.ActiveConsumed = 1;
        Hoard.Progression.Offer.Reset();
    }
    if (!Reward(Hoarder, 3, 140)) { return false; }
    const FLDProgressionView Waiting = Development->ReadProgression(Hoarder);
    TestTrue(TEXT("Level 3 queues opportunity 2, which keeps no offer while no active is eligible"), Waiting.Level == 3
        && Waiting.QueuedActiveOpportunities == 1 && !Waiting.bHasActiveOffer && Waiting.UnspentPoints == 9);
    FLDBuildCommand NoOffer = Choice(Hoarder, FName(TEXT("active_elbow")), true);
    NoOffer.OfferId = FGuid(0x198, 6, 2, 1);
    NoOffer.OfferRevision = 1;
    Rejected(Commit(Hoarder, NoOffer, StepAtMs + 1, TEXT("A choice while the opportunity waits")), ELDGrowthReason::NoActiveOffer,
        TEXT("A choice while the opportunity waits"));
    const FLDBuildReceipt HoardPoints = Commit(Hoarder, Allocate(Hoarder, {9, 0, 0, 0, 0}), StepAtMs + 1, TEXT("Allocating while waiting"));
    TestTrue(TEXT("The waiting opportunity never blocks points, and the build change finds nothing eligible yet"),
        HoardPoints.Header.Outcome == ELDReceiptOutcome::Applied && HoardPoints.UnspentPointsAfter == 0 && !HoardPoints.bHasNextOffer
        && !Development->ReadProgression(Hoarder).bHasActiveOffer);
    // A build change that frees an active (as a rest-only forget will in #198 PR5) draws the waiting head at once.
    const FName Freed = Development->Records.FindChecked(Hoarder).Build.PendingBlueprints.Last();
    Development->Records.FindChecked(Hoarder).Build.PendingBlueprints.Remove(Freed);
    const FName Kept = Development->Records.FindChecked(Hoarder).Build.PendingBlueprints[0];
    const FLDBuildReceipt Freeing = Commit(Hoarder, LearnBlueprint(Hoarder, Kept, 0), StepAtMs + 1, TEXT("A learn after an active was freed"));
    const FLDProgressionView Drawn = Development->ReadProgression(Hoarder);
    TestTrue(TEXT("The waiting opportunity draws its offer from the one eligible active"),
        Freeing.Header.Outcome == ELDReceiptOutcome::Applied && Freeing.bHasNextOffer && Drawn.bHasActiveOffer
        && Freeing.NextOfferId == Drawn.ActiveOffer.OfferId && Drawn.ActiveOffer.OpportunityOrdinal == 2
        && Drawn.ActiveOffer.Options == TArray<FName>({Freed}));

    // The extra final mod card (the Boss, the arena) is granted at most once.
    const uint64 BeforeCard = ProgressionOf(Tester).Revision;
    StepAtMs += 1;
    bool bBoss = false, bBossAgain = false;
    if (!TestTrue(TEXT("The boss reward runs at a death boundary"),
        Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, StepAtMs) == ELDCommitReject::None
        && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, Moved, Error)
        && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::DeathsAndRewards, [&](const FLDGameplayWritePermit& Permit)
        {
            bBoss = Development->GrantExtraFinalModCard(Tester, Permit, Error);
            bBossAgain = Development->GrantExtraFinalModCard(Tester, Permit, Error);
            return bBoss && bBossAgain;
        }, Error)
        && Mode->FinishAuthorityStep(*Driver, Error))) { AddError(Error); return false; }
    TestTrue(TEXT("Boss reward is owner-visible and idempotent"),
        Development->ReadProgression(Tester).bExtraFinalModCard && ProgressionOf(Tester).Revision == BeforeCard + 1);
    StepAtMs += 1;
    if (!TestTrue(TEXT("Final offers open at an authority boundary"),
        Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, StepAtMs) == ELDCommitReject::None
        && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, Moved, Error)
        && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Transactions,
            [&](const FLDGameplayWritePermit& Permit) { return Development->OpenFinalMods(Permit, Error); }, Error)
        && Mode->FinishAuthorityStep(*Driver, Error))) { AddError(Error); return false; }
    const FLDProgressionView BossOffer = Development->ReadProgression(Tester);
    const FLDProgressionView NormalOffer = Development->ReadProgression(Hoarder);
    TestTrue(TEXT("The extra card produces four options while an unrewarded contender gets three"),
        BossOffer.bFinalModPending && BossOffer.FinalModOptions.Num() == 4
        && NormalOffer.bFinalModPending && NormalOffer.FinalModOptions.Num() == 3);

    StepAtMs += 1;
    bool bLateCard = true;
    FString LateError;
    if (!TestTrue(TEXT("Opened offers remain fixed across subsequent boundaries"),
        Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, StepAtMs) == ELDCommitReject::None
        && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, Moved, Error)
        && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::DeathsAndRewards, [&](const FLDGameplayWritePermit& Permit)
        {
            bLateCard = Development->GrantExtraFinalModCard(Hoarder, Permit, LateError);
            return true;
        }, Error)
        && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Transactions,
            [&](const FLDGameplayWritePermit& Permit) { return Development->OpenFinalMods(Permit, Error); }, Error)
        && Mode->FinishAuthorityStep(*Driver, Error))) { AddError(Error); return false; }
    const FLDProgressionView NormalAgain = Development->ReadProgression(Hoarder);
    TestTrue(TEXT("A late reward is refused and reopening does not redraw the existing offer"),
        !bLateCard && !LateError.IsEmpty() && !NormalAgain.bExtraFinalModCard
        && NormalAgain.FinalModOfferId == NormalOffer.FinalModOfferId && NormalAgain.FinalModOptions == NormalOffer.FinalModOptions);

    // ---- A closed match opens no new request, while a replay still answers ----
    Mode->MatchPhase = ELDMatchPhase::Results;
    Refused(TEXT("A new request after the match closed"), Allocate(Tester, {1, 0, 0, 0, 0}), ELDGrowthReason::MatchClosed);
    GrowthTestEnum(*this, TEXT("A replay after the match closed answers its receipt"), Development->QueueBuild(Tester, Spend).Status,
        ELDAdmissionStatus::Final);
    return true;
}


// ---- Spec §6 P2 card rules (pure LDProgression over the approved catalog) ----
namespace GrowthCardTests
{
LDProgression::FBuildContext Live()
{
    LDProgression::FBuildContext Context;
    Context.Stage = LDProgression::EMatchStage::Live;
    Context.LifePhase = ELDLifePhase::Alive;
    return Context;
}

// A progression whose opening opportunity is resolved, with Count queued level-up offers and the free rerolls.
FLDProgressionState Queued(const FLDDemoContentDefinitions& Content, int32 Count)
{
    FLDProgressionState Out;
    FLDActiveOpportunityRecord& Opening = Out.Records.AddDefaulted_GetRef();
    Opening.Ordinal = 1;
    Out.ActiveEarned = Out.ActiveConsumed = 1;
    Out.CardRerollsGranted = Content.Parameters.Cards.FreeRerolls;
    uint16 First = 0, Last = 0;
    LDProgression::QueueCardOffers(Out, ELDCardOfferSource::LevelUp, Count, First, Last);
    return Out;
}

FLDGrowthBuild Learned(const FLDDemoContentDefinitions& Content, uint8 Level)
{
    FLDGrowthBuild Build = LDProgression::StartBuild(Content);
    Build.Level = Level;
    Build.Actives.Add({FName(TEXT("active_elbow")), 0});
    LDProgression::NormalizeBuild(Build);
    return Build;
}

const FGuid Secret(0x289, 1, 2, 3), Contender(0x289, 4, 5, 6);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthCardsOfferTest, "Lockdown.Rules.Growth.Cards.Offer",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthCardsOfferTest::RunTest(const FString& Parameters)
{
    using namespace GrowthCardTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const FLDGrowthBuild Build = Learned(Content, 3);
    // Spec §6.4: three distinct cards, fixed by the seed, weighted x2 toward the build's vocabulary.
    TArray<FName> Options, Again;
    bool bGood = GrowthTestReason(*this, TEXT("An offer draws"), LDProgression::DrawCardOffer(Content, Build, 3, 7, Options),
        ELDGrowthReason::None);
    LDProgression::DrawCardOffer(Content, Build, 3, 7, Again);
    bGood &= TestTrue(TEXT("Three distinct cards, fixed by the seed"), Options.Num() == 3 && GrowthTestDistinct(Options) && Options == Again);
    const uint32 Vocab = LDProgression::BuildVocab(Content, Build);
    int32 Shared = 0, Total = 0;
    for (uint64 Seed = 1; Seed <= 400; ++Seed)
    {
        LDProgression::DrawCardOffer(Content, Build, 3, Seed, Options);
        const FName First = Options[0];
        const FLDDemoCardDefinition* Card = Content.Cards.FindByPredicate([First](const FLDDemoCardDefinition& Row) { return FName(*Row.Id) == First; });
        Shared += Card && (Card->VocabMask & Vocab) != 0;
        ++Total;
    }
    double WeightedBaseSum = 0., PlainBaseSum = 0., SharedPlainSum = 0.;
    for (const FLDDemoCardDefinition& Row : Content.Cards)
    {
        if (!LDProgression::HasValidSkillHost(Content, Build, FName(*Row.Id))) { continue; }
        const double Base = double(FMath::Max(1, Row.DropWeight));
        PlainBaseSum += Base;
        const int32 Overlap = FMath::CountBits(Row.VocabMask & Vocab);
        if (Overlap > 0)
        {
            SharedPlainSum += Base;
            const double Mult = Overlap >= 2 ? 1.8 : 1.2;
            WeightedBaseSum += Base * Mult;
        }
        else
        {
            WeightedBaseSum += Base;
        }
    }
    const double Weighted = (WeightedBaseSum - (PlainBaseSum - SharedPlainSum)) / WeightedBaseSum;
    const double Plain = SharedPlainSum / PlainBaseSum;
    bGood &= TestTrue(FString::Printf(TEXT("Vocabulary-sharing cards are weighted 1.2x/1.8x over rarity weights (%d of %d; weighted %.2f, plain %.2f)"),
        Shared, Total, Weighted, Plain), Vocab != 0 && double(Shared) / Total > Plain);
    // Branch VocabMask contributes to BuildVocab.
    {
        FLDGrowthBuild Unbranched = LDProgression::StartBuild(Content);
        Unbranched.Actives.Add({FName(TEXT("active_flyer_trap")), 0, ELDSkillBranch::None});
        FLDGrowthBuild Branched = Unbranched;
        Branched.Actives[0].Branch = ELDSkillBranch::B2;
        bGood &= TestTrue(TEXT("Selected branch VocabMask expands BuildVocab"),
            (LDProgression::BuildVocab(Content, Branched) | LDProgression::BuildVocab(Content, Unbranched)) == LDProgression::BuildVocab(Content, Branched));
    }
    // A build with no area skill never draws an area-only skill card in level-up offers.
    {
        FLDGrowthBuild SingleTarget = LDProgression::StartBuild(Content);
        SingleTarget.Actives.Add({FName(TEXT("active_elbow")), 0});
        LDProgression::NormalizeBuild(SingleTarget);
        bool bDrewAreaCard = false;
        for (uint64 Seed = 1; Seed <= 250; ++Seed)
        {
            TArray<FName> Filtered;
            LDProgression::DrawCardOffer(Content, SingleTarget, 3, Seed, Filtered);
            bDrewAreaCard |= Filtered.Contains(FName(TEXT("card_crowd_hit")));
        }
        bGood &= TestFalse(TEXT("Host-incompatible skill cards are zero-weighted out of level-up offers"), bDrewAreaCard);
    }
    // The opening offer waits for the opening opportunity, then the head is drawn once.
    FLDProgressionState Waiting = Queued(Content, 1);
    Waiting.Records.Reset();
    bool bDrawn = true;
    LDProgression::RefreshCardOffer(Content, Build, Waiting, Secret, Contender, bDrawn);
    bGood &= TestTrue(TEXT("No card offer before the opening opportunity resolves"), !bDrawn && !Waiting.CardOffer.IsSet());
    FLDProgressionState Ready = Queued(Content, 2);
    LDProgression::RefreshCardOffer(Content, Build, Ready, Secret, Contender, bDrawn);
    const FGuid FirstOffer = Ready.CardOffer.IsSet() ? Ready.CardOffer->OfferId : FGuid();
    LDProgression::RefreshCardOffer(Content, Build, Ready, Secret, Contender, bDrawn);
    bGood &= TestTrue(TEXT("The head is drawn once; a current offer is never redrawn"), !bDrawn && Ready.CardOffer.IsSet()
        && Ready.CardOffer->OfferId == FirstOffer && Ready.CardOffer->Ordinal == 1 && Ready.CardQueue.Num() == 2);
    // Taking a card resolves the head; the next offer follows.
    FLDGrowthBuild Out;
    FLDProgressionState After;
    LDProgression::FCardPickOutcome Outcome;
    const FName Taken = Ready.CardOffer->Options[0];
    bGood &= GrowthTestReason(*this, TEXT("Taking a card"), LDProgression::ApplyPickCard(Content, Build, Ready, FirstOffer, Taken, false,
        FLDCardTarget(), Live(), Out, After, Outcome), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("The card goes to the library and the offer resolves"), Out.Cards.Num() == 1 && Out.Cards[0].Id == Taken
        && !Out.Cards[0].IsInstalled() && !After.CardOffer.IsSet() && After.CardQueue.Num() == 1 && Outcome.Serial == 1);
    LDProgression::RefreshCardOffer(Content, Out, After, Secret, Contender, bDrawn);
    bGood &= TestTrue(TEXT("The next queued offer is drawn"), bDrawn && After.CardOffer.IsSet() && After.CardOffer->Ordinal == 2);
    // Skipping resolves the offer and awards CARDS.SkipPoints stat points.
    FLDProgressionState Skipped;
    FLDGrowthBuild SkippedBuild;
    bGood &= GrowthTestReason(*this, TEXT("Skipping the offer"), LDProgression::ApplySkipCards(Content, Out, After, After.CardOffer->OfferId,
        Live(), SkippedBuild, Skipped), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("A skip resolves the offer and awards its stat points"), !Skipped.CardOffer.IsSet() && Skipped.CardQueue.IsEmpty()
        && Skipped.CardRerollsGranted == After.CardRerollsGranted
        && SkippedBuild.AwardedPoints == Out.AwardedPoints + Content.Parameters.Cards.SkipPoints);
    bGood &= GrowthTestReason(*this, TEXT("Taking a card outside the offer"), LDProgression::ApplyPickCard(Content, Out, After,
        After.CardOffer->OfferId, FName(TEXT("card_missing")), false, FLDCardTarget(), Live(), Out, Skipped, Outcome),
        ELDGrowthReason::NotInOffer);
    bGood &= GrowthTestReason(*this, TEXT("Taking from a resolved offer"), LDProgression::ApplyPickCard(Content, Build, Ready, FGuid(9, 9, 9, 9),
        Taken, false, FLDCardTarget(), Live(), Out, Skipped, Outcome), ELDGrowthReason::NoCardOffer);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthCardsRerollTest, "Lockdown.Rules.Growth.Cards.Reroll",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthCardsRerollTest::RunTest(const FString& Parameters)
{
    using namespace GrowthCardTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const FLDGrowthBuild Build = Learned(Content, 3);
    FLDProgressionState Progression = Queued(Content, 1);
    bool bDrawn = false;
    LDProgression::RefreshCardOffer(Content, Build, Progression, Secret, Contender, bDrawn);
    if (!TestTrue(TEXT("An offer is current"), bDrawn)) { return false; }
    bool bGood = TestEqual(TEXT("Three free rerolls at match start"), LDProgression::CardRerollsLeft(Progression), 3);
    TSet<FName> Seen(Progression.CardOffer->Options);
    for (int32 Reroll = 1; Reroll <= 3; ++Reroll)
    {
        FLDProgressionState Out;
        const FGuid Before = Progression.CardOffer->OfferId;
        bGood &= GrowthTestReason(*this, FString::Printf(TEXT("Reroll %d"), Reroll), LDProgression::ApplyRerollCards(Content, Build,
            Progression, Before, Secret, Contender, Live(), Out), ELDGrowthReason::None);
        bGood &= TestTrue(FString::Printf(TEXT("Reroll %d spends one and draws a new offer of three"), Reroll),
            Out.CardOffer.IsSet() && Out.CardOffer->OfferId != Before && Out.CardOffer->Options.Num() == 3
            && Out.CardOffer->Revision > Progression.CardOffer->Revision && LDProgression::CardRerollsLeft(Out) == 3 - Reroll);
        Seen.Append(Out.CardOffer->Options);
        Progression = Out;
    }
    bGood &= TestTrue(TEXT("Rerolls show other cards"), Seen.Num() > 3);
    FLDProgressionState Out;
    bGood &= GrowthTestReason(*this, TEXT("No reroll left"), LDProgression::ApplyRerollCards(Content, Build, Progression,
        Progression.CardOffer->OfferId, Secret, Contender, Live(), Out), ELDGrowthReason::NoReroll);
    // Each mid-match rest grants one more (LDGrowthDirector::GrantRestRerolls adds CARDS.RerollsPerRest).
    Progression.CardRerollsGranted += Content.Parameters.Cards.RerollsPerRest;
    bGood &= TestEqual(TEXT("One more per rest"), Content.Parameters.Cards.RerollsPerRest, 1)
        && GrowthTestReason(*this, TEXT("A rest reroll"), LDProgression::ApplyRerollCards(Content, Build, Progression,
            Progression.CardOffer->OfferId, Secret, Contender, Live(), Out), ELDGrowthReason::None);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthCardsDuplicatesTest, "Lockdown.Rules.Growth.Cards.Duplicates",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthCardsDuplicatesTest::RunTest(const FString& Parameters)
{
    using namespace GrowthCardTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    // Spec §6.1: copies of one card are separate cards; each takes its own slot and any number may sit on one place.
    FLDGrowthBuild Build = Learned(Content, 6);
    uint16 A = 0, B = 0, C = 0;
    bool bGood = GrowthTestReason(*this, TEXT("Receiving a copy"), LDProgression::ReceiveCard(Content, Build, TEXT("card_encore"), 2, A),
        ELDGrowthReason::None);
    LDProgression::ReceiveCard(Content, Build, TEXT("card_encore"), 3, B);
    LDProgression::ReceiveCard(Content, Build, TEXT("card_encore"), 4, C);
    bGood &= TestTrue(TEXT("Each copy has its own serial"), A == 1 && B == 2 && C == 3 && Build.Cards.Num() == 3);
    FLDCardTarget Elbow;
    Elbow.Kind = ELDCardTargetKind::Skill;
    Elbow.Active = TEXT("active_elbow");
    FLDGrowthBuild One, Two, Three;
    bGood &= GrowthTestReason(*this, TEXT("The first copy on the skill"), LDProgression::ApplyInstallCard(Content, Build, A, Elbow, Live(), One),
        ELDGrowthReason::None);
    bGood &= GrowthTestReason(*this, TEXT("The second copy on the same skill"), LDProgression::ApplyInstallCard(Content, One, B, Elbow, Live(), Two),
        ELDGrowthReason::None);
    bGood &= GrowthTestReason(*this, TEXT("The third copy on the same skill"), LDProgression::ApplyInstallCard(Content, Two, C, Elbow, Live(), Three),
        ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("Three copies take three slots on one place; no column cap"), LDProgression::InstalledCards(Content, Three) == 3
        && LDProgression::ValidateBuild(Content, Three) == ELDGrowthReason::None);
    FLDGrowthBuild Again;
    bGood &= GrowthTestReason(*this, TEXT("An installed copy is not installed again"),
        LDProgression::ApplyInstallCard(Content, Three, A, Elbow, Live(), Again), ELDGrowthReason::AlreadyInstalled);
    // Different forms side by side: no form excludes another; the basic attack's cards sit on the body.
    uint16 Basic = 0, Body = 0;
    LDProgression::ReceiveCard(Content, Three, TEXT("card_third_breath"), 5, Basic);
    LDProgression::ReceiveCard(Content, Three, TEXT("card_spiky_hide"), 6, Body);
    FLDCardTarget OnBody, OnDash;
    OnBody.Kind = ELDCardTargetKind::Body;
    OnDash.Kind = ELDCardTargetKind::Dash;
    FLDGrowthBuild Mixed, Wrong;
    bGood &= GrowthTestReason(*this, TEXT("A basic attack's card on the body beside the skill copies"), LDProgression::ApplyInstallCard(Content,
        Three, Basic, OnBody, Live(), Mixed), ELDGrowthReason::None);
    bGood &= GrowthTestReason(*this, TEXT("A body card on the dash is refused"), LDProgression::ApplyInstallCard(Content, Mixed, Body, OnDash,
        Live(), Wrong), ELDGrowthReason::InvalidTarget);
    // An element medal: no capacity, a skill's or the body's element slot, and a second medal swaps the first out.
    uint16 Fire = 0, Rot = 0;
    LDProgression::ReceiveCard(Content, Mixed, TEXT("medal_fire"), 7, Fire);
    LDProgression::ReceiveCard(Content, Mixed, TEXT("medal_rot"), 8, Rot);
    const int32 Before = LDProgression::InstalledCards(Content, Mixed);
    FLDGrowthBuild WithFire, Swapped;
    bGood &= GrowthTestReason(*this, TEXT("A medal goes into the body's element slot"), LDProgression::ApplyInstallCard(Content, Mixed, Fire, OnBody,
        Live(), WithFire), ELDGrowthReason::None);
    bGood &= TestEqual(TEXT("A medal takes no workshop capacity"), LDProgression::InstalledCards(Content, WithFire), Before);
    TArray<uint16> Out;
    bGood &= GrowthTestReason(*this, TEXT("A second medal into the same slot"), LDProgression::ApplyInstallCard(Content, WithFire, Rot, OnBody,
        Live(), Swapped, 0, &Out), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("The second medal swaps the first back to the library"), Out == TArray<uint16>({Fire})
        && !Swapped.FindCard(Fire)->IsInstalled() && Swapped.FindCard(Rot)->IsInstalled());
    // Same-color medal fusion (Lv1 -> Lv2 -> Lv3) and reversible unpack back to library.
    uint16 Fire2 = 0, Fire3 = 0, Fire4 = 0;
    LDProgression::ReceiveCard(Content, WithFire, TEXT("medal_fire"), 9, Fire2);
    LDProgression::ReceiveCard(Content, WithFire, TEXT("medal_fire"), 10, Fire3);
    LDProgression::ReceiveCard(Content, WithFire, TEXT("medal_fire"), 11, Fire4);
    FLDGrowthBuild Fused2, Fused3, Refused4, Unpacked;
    bGood &= GrowthTestReason(*this, TEXT("Fusing second same-element medal to Tier 2"),
        LDProgression::ApplyInstallCard(Content, WithFire, Fire2, OnBody, Live(), Fused2), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("Tier 2 merges the duplicate serial into the host medal"),
        Fused2.FindCard(Fire) && Fused2.FindCard(Fire)->Tier == 2 && !Fused2.FindCard(Fire2));
    bGood &= GrowthTestReason(*this, TEXT("Fusing third same-element medal to Tier 3"),
        LDProgression::ApplyInstallCard(Content, Fused2, Fire3, OnBody, Live(), Fused3), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("Tier 3 reaches the cap"), Fused3.FindCard(Fire) && Fused3.FindCard(Fire)->Tier == 3 && !Fused3.FindCard(Fire3));
    bGood &= GrowthTestReason(*this, TEXT("A fourth same-element medal past Tier 3 is refused"),
        LDProgression::ApplyInstallCard(Content, Fused3, Fire4, OnBody, Live(), Refused4), ELDGrowthReason::InvalidTarget);
    bGood &= GrowthTestReason(*this, TEXT("Uninstalling a Tier 3 medal unpacks all three copies back to library"),
        LDProgression::ApplyUninstallCard(Content, Fused3, Fire, Live(), Unpacked), ELDGrowthReason::None);
    int32 UnpackedFireCopies = 0;
    for (const FLDCardInstance& Inst : Unpacked.Cards)
    {
        if (Inst.Id == TEXT("medal_fire") && !Inst.IsInstalled() && Inst.Tier == 1) { ++UnpackedFireCopies; }
    }
    bGood &= TestEqual(TEXT("Three library copies + the untouched fourth = 4 tier-1 copies"), UnpackedFireCopies, 4);
    bGood &= GrowthTestReason(*this, TEXT("A medal on the dash is refused"), LDProgression::ApplyInstallCard(Content, WithFire, Rot, OnDash,
        Live(), Wrong), ELDGrowthReason::InvalidTarget);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthCardsCapacityTest, "Lockdown.Rules.Growth.Cards.Capacity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthCardsCapacityTest::RunTest(const FString& Parameters)
{
    using namespace GrowthCardTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    // 6 slots at levels 1-3, then one more every three levels: 11 at level 16.
    bool bGood = TestTrue(TEXT("Capacity 6 / 6 / 7 / 8 / 10 / 11 at levels 1 / 3 / 4 / 7 / 13 / 16"),
        LDProgression::CardCapacity(Content.Parameters, 1) == 6 && LDProgression::CardCapacity(Content.Parameters, 3) == 6
        && LDProgression::CardCapacity(Content.Parameters, 4) == 7 && LDProgression::CardCapacity(Content.Parameters, 7) == 8
        && LDProgression::CardCapacity(Content.Parameters, 13) == 10 && LDProgression::CardCapacity(Content.Parameters, 16) == 11);
    FLDGrowthBuild Build = Learned(Content, 1);
    FLDCardTarget OnBody;
    OnBody.Kind = ELDCardTargetKind::Body;
    for (int32 Index = 0; Index < 7; ++Index)
    {
        uint16 Serial = 0;
        LDProgression::ReceiveCard(Content, Build, TEXT("card_spiky_hide"), uint16(Index + 2), Serial);
    }
    FLDGrowthBuild Out;
    for (uint16 Serial = 1; Serial <= 6; ++Serial)
    {
        bGood &= GrowthTestReason(*this, FString::Printf(TEXT("Copy %u fits"), Serial),
            LDProgression::ApplyInstallCard(Content, Build, Serial, OnBody, Live(), Out), ELDGrowthReason::None);
        Build = Out;
    }
    bGood &= GrowthTestReason(*this, TEXT("The seventh at level 1 is refused"),
        LDProgression::ApplyInstallCard(Content, Build, 7, OnBody, Live(), Out), ELDGrowthReason::WorkshopFull);
    bGood &= TestEqual(TEXT("A refused install changes nothing"), LDProgression::InstalledCards(Content, Out), 6);
    TArray<uint16> Swapped;
    bGood &= GrowthTestReason(*this, TEXT("A full workshop swaps one card for another"),
        LDProgression::ApplyInstallCard(Content, Build, 7, OnBody, Live(), Out, 1, &Swapped), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("The replaced card goes back to the library"), Swapped == TArray<uint16>({1}) && !Out.FindCard(1)->IsInstalled()
        && Out.FindCard(7)->IsInstalled() && LDProgression::InstalledCards(Content, Out) == 6);
    FLDGrowthBuild Freed;
    bGood &= GrowthTestReason(*this, TEXT("An uninstall frees a slot"), LDProgression::ApplyUninstallCard(Content, Build, 6, Live(), Freed),
        ELDGrowthReason::None) && GrowthTestReason(*this, TEXT("The freed slot takes the next card"),
        LDProgression::ApplyInstallCard(Content, Freed, 7, OnBody, Live(), Out), ELDGrowthReason::None);
    FLDGrowthBuild Over = Build;
    Over.FindCard(7)->Target = OnBody;
    bGood &= GrowthTestReason(*this, TEXT("A stored build past its capacity is invalid"), LDProgression::ValidateBuild(Content, Over),
        ELDGrowthReason::DataInvalid);
    Over.Level = 4;
    bGood &= GrowthTestReason(*this, TEXT("Level 4 holds seven"), LDProgression::ValidateBuild(Content, Over), ELDGrowthReason::None);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDevBreakoutPresetsTest, "Lockdown.Rules.Dev.BreakoutPresets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDevBreakoutPresetsTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    // Spec §7.6: the nine P2 samples and the P4 minefield, then the evaluation-only samples, each a valid max-level build that
    // Combat projects with every card installed; the AI aims only at the P2 ones.
    const TArray<FLDBreakoutPreset>& All = LDBreakoutPresets::All();
    bool bGood = TestEqual(TEXT("Eleven samples"), All.Num(), 11)
        && TestTrue(TEXT("The minefield follows the P2 samples and no sample after the P2 ones is an AI goal"),
            FString(All[9].Id) == TEXT("breakout_minefield") && FString(All.Last().Id) == TEXT("breakout_long_grab")
            && !All[9].bAIGoal && !All.Last().bAIGoal
            && Algo::CountIf(All, [](const FLDBreakoutPreset& Preset) { return Preset.bAIGoal; }) == 9);
    TSet<FString> Ids;
    for (const FLDBreakoutPreset& Preset : All)
    {
        Ids.Add(Preset.Id);
        FLDGrowthBuild Build;
        int64 XP = 0;
        FString Error;
        if (!TestTrue(FString::Printf(TEXT("%s builds: %s"), Preset.Id, *Error), LDBreakoutPresets::Build(Content, Preset, Build, XP, Error)))
        {
            bGood = false;
            continue;
        }
        bGood &= TestTrue(FString::Printf(TEXT("%s: a valid build at the top level with every card installed"), Preset.Id),
            LDProgression::ValidateBuild(Content, Build) == ELDGrowthReason::None && Build.Level == Content.Progression.MaxLevel
            && LDProgression::InstalledCards(Content, Build) == Preset.Cards.Num() && Build.Actives.Num() == Preset.Skills.Num()
            && LDProgression::InstalledCards(Content, Build) <= LDProgression::CardCapacity(Content.Parameters, Build.Level));
        const FLDAttributeProjectionResult Projected = LDCombatSourceRules::ProjectBuildInput(
            LDProgression::CombatProjectionInput(&Content, Build), *Catalog);
        bGood &= TestTrue(FString::Printf(TEXT("%s: Combat projects it"), Preset.Id), Projected.IsSuccess()
            && Projected.Value->InstalledCards.Num() == Preset.Cards.Num());
        bGood &= TestTrue(FString::Printf(TEXT("%s: found by id and owns its cards"), Preset.Id),
            LDBreakoutPresets::Find(FName(Preset.Id)) == &Preset && Algo::AllOf(Preset.Cards, [&Preset](const FLDBreakoutCard& Card)
            { return LDBreakoutPresets::HasCard(Preset, FName(Card.Card)); }));
    }
    bGood &= TestEqual(TEXT("Distinct sample ids"), Ids.Num(), All.Num());
    bGood &= TestNull(TEXT("An unknown sample is absent"), LDBreakoutPresets::Find(FName(TEXT("breakout_missing"))));
    return bGood;
}

// Skill crafting: a slot holds one crafted delivery row of its own (the slot is the skill), placed and changed by SetDelivery.
namespace GrowthDeliveryTests
{
const FName QTargeted(TEXT("craft_q_targeted")), QGround(TEXT("craft_q_ground")), QSelf(TEXT("craft_q_self")),
    WGround(TEXT("craft_w_ground")), EDirectional(TEXT("craft_e_directional")), Blaze(TEXT("build_blaze")), Elbow(TEXT("active_elbow"));

FLDGrowthBuild Holding(const FLDDemoContentDefinitions& Content, uint8 Level, std::initializer_list<TPair<FName, uint8>> Rows)
{
    FLDGrowthBuild Build = LDProgression::StartBuild(Content);
    Build.Level = Level;
    for (const TPair<FName, uint8>& Row : Rows) { Build.Actives.Add({Row.Key, Row.Value}); }
    LDProgression::NormalizeBuild(Build);
    return Build;
}

ELDGrowthReason Set(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, uint8 Slot, FName Delivery,
    FLDGrowthBuild& Out, FName& Replaced, TArray<uint16>& Reclaimed)
{
    return LDProgression::ApplySetDelivery(Content, Build, Slot, Delivery, GrowthCardTests::Live(), Out, Replaced, Reclaimed);
}

bool SameActives(const FLDGrowthBuild& A, const FLDGrowthBuild& B)
{
    if (A.Actives.Num() != B.Actives.Num()) { return false; }
    for (int32 Index = 0; Index < A.Actives.Num(); ++Index)
    {
        if (A.Actives[Index].Id != B.Actives[Index].Id || A.Actives[Index].Slot != B.Actives[Index].Slot) { return false; }
    }
    return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthDeliverySlotsTest, "Lockdown.Rules.Growth.Delivery.Slots",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthDeliverySlotsTest::RunTest(const FString& Parameters)
{
    using namespace GrowthDeliveryTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    FLDGrowthBuild Out;
    FName Replaced;
    TArray<uint16> Reclaimed;
    // One slot unlocks per active opportunity the level has earned: Q at level 1, W at 2, E at 5.
    bool bGood = TestTrue(TEXT("Slots unlock with the active opportunities (1 / 2 / 3 at levels 1 / 2 / 5)"),
        LDProgression::UnlockedSlots(Content, Holding(Content, 1, {})) == 1 && LDProgression::UnlockedSlots(Content, Holding(Content, 2, {})) == 2
        && LDProgression::UnlockedSlots(Content, Holding(Content, 4, {})) == 2 && LDProgression::UnlockedSlots(Content, Holding(Content, 5, {})) == 3
        && LDProgression::UnlockedSlots(Content, Holding(Content, 12, {})) == 3);
    // The same delivery sits in two slots as two skills, each its own row.
    const FLDGrowthBuild Q = Holding(Content, 2, {{QGround, 0}});
    bGood &= GrowthTestReason(*this, TEXT("Ground into the empty unlocked W while Q is ground"),
        Set(Content, Q, 1, WGround, Out, Replaced, Reclaimed), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("Q and W both hold the ground delivery, each its own slot's row"),
        Out.Actives.Num() == 2 && Out.Actives[0].Id == QGround && Out.Actives[0].Slot == 0 && Out.Actives[1].Id == WGround
        && Out.Actives[1].Slot == 1 && Replaced.IsNone() && LDProgression::ValidateBuild(Content, Out) == ELDGrowthReason::None);
    bGood &= GrowthTestReason(*this, TEXT("A stored row outside its own slot is invalid"),
        LDProgression::ValidateBuild(Content, Holding(Content, 2, {{QGround, 1}})), ELDGrowthReason::DataInvalid);
    // Refusals.
    bGood &= GrowthTestReason(*this, TEXT("Another slot's row is refused"), Set(Content, Q, 1, QSelf, Out, Replaced, Reclaimed),
        ELDGrowthReason::InvalidOption);
    bGood &= GrowthTestReason(*this, TEXT("A fixed active is no delivery"), Set(Content, Q, 1, Elbow, Out, Replaced, Reclaimed),
        ELDGrowthReason::InvalidOption);
    bGood &= GrowthTestReason(*this, TEXT("The row already in the slot is refused"), Set(Content, Q, 0, QGround, Out, Replaced, Reclaimed),
        ELDGrowthReason::InvalidOption);
    bGood &= GrowthTestReason(*this, TEXT("A slot outside Q/W/E is refused"), Set(Content, Q, 3, WGround, Out, Replaced, Reclaimed),
        ELDGrowthReason::InvalidRequest);
    bGood &= GrowthTestReason(*this, TEXT("An empty slot the level has not unlocked is refused"),
        Set(Content, Holding(Content, 4, {{QGround, 0}, {WGround, 1}}), 2, EDirectional, Out, Replaced, Reclaimed),
        ELDGrowthReason::SlotLocked);
    bGood &= GrowthTestReason(*this, TEXT("A slot holding a fixed active is refused"),
        Set(Content, Holding(Content, 1, {{Elbow, 0}}), 0, QGround, Out, Replaced, Reclaimed), ELDGrowthReason::SlotOccupied);
    LDProgression::FBuildContext Closed;
    Closed.LifePhase = ELDLifePhase::Alive;
    bGood &= GrowthTestReason(*this, TEXT("SetDelivery is closed when learning is"),
        LDProgression::ApplySetDelivery(Content, Q, 1, WGround, Closed, Out, Replaced, Reclaimed), ELDGrowthReason::PhaseClosed);
    bGood &= TestTrue(TEXT("A refusal leaves the build unchanged"), SameActives(Out, Q));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthDeliverySwapTest, "Lockdown.Rules.Growth.Delivery.Swap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthDeliverySwapTest::RunTest(const FString& Parameters)
{
    using namespace GrowthDeliveryTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    FLDGrowthBuild Build = Holding(Content, 1, {{QTargeted, 0}});
    uint16 Serial = 0;
    FLDGrowthBuild Out;
    FLDCardTarget OnQ;
    OnQ.Kind = ELDCardTargetKind::Skill;
    OnQ.Active = QTargeted;
    bool bGood = GrowthTestReason(*this, TEXT("A build card goes into the library"), LDProgression::ReceiveCard(Content, Build, Blaze, 0, Serial),
        ELDGrowthReason::None);
    bGood &= GrowthTestReason(*this, TEXT("The build card installs on Q"),
        LDProgression::ApplyInstallCard(Content, Build, Serial, OnQ, GrowthCardTests::Live(), Out), ELDGrowthReason::None);
    Build = Out;
    FName Replaced;
    TArray<uint16> Reclaimed;
    bGood &= GrowthTestReason(*this, TEXT("Q changes its delivery to ground"), Set(Content, Build, 0, QGround, Out, Replaced, Reclaimed),
        ELDGrowthReason::None);
    const FLDCardInstance* Card = Out.FindCard(Serial);
    bGood &= TestTrue(TEXT("The slot keeps its skill under the new row and names the row it held"),
        Out.Actives.Num() == 1 && Out.Actives[0].Id == QGround && Out.Actives[0].Slot == 0 && Replaced == QTargeted);
    bGood &= TestTrue(TEXT("The fitting build card moves onto the new delivery"),
        Card && Card->Target.Kind == ELDCardTargetKind::Skill && Card->Target.Active == QGround && Reclaimed.IsEmpty()
        && LDProgression::ValidateBuild(Content, Out) == ELDGrowthReason::None);
    // A pending blueprint or an offer never holds a crafted row.
    FLDGrowthBuild Pending = Build;
    Pending.PendingBlueprints.Add(WGround);
    bGood &= GrowthTestReason(*this, TEXT("A crafted row is never a pending blueprint"), LDProgression::ValidateBuild(Content, Pending),
        ELDGrowthReason::DataInvalid);
    TArray<FName> Stock;
    LDProgression::EligibleBlueprints(Content, Build, Stock);
    TArray<FName> Offer;
    LDProgression::EligibleActives(Content, Build, 2, Offer);
    const auto Crafted = [&Content](const TArray<FName>& Ids)
    {
        return Ids.ContainsByPredicate([&Content](FName Id)
        {
            return Content.Abilities.ContainsByPredicate([Id](const FLDDemoAbilityDefinition& Row) { return Row.bCrafted && FName(*Row.Id) == Id; });
        });
    };
    bGood &= TestTrue(TEXT("Crafted rows are never in an active offer or the shop's skill stock"),
        !Stock.IsEmpty() && !Offer.IsEmpty() && !Crafted(Stock) && !Crafted(Offer));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthDeliveryDefaultTest, "Lockdown.Rules.Growth.Delivery.DefaultLoadout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthDeliveryDefaultTest::RunTest(const FString& Parameters)
{
    using namespace GrowthDeliveryTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    bool bGood = TestTrue(TEXT("The default loadout is Q targeted, W ground, E directional"),
        LDProgression::DefaultDelivery(Content, 0) == QTargeted && LDProgression::DefaultDelivery(Content, 1) == WGround
        && LDProgression::DefaultDelivery(Content, 2) == EDirectional && LDProgression::DefaultDelivery(Content, 3).IsNone());
    // A skipped opening offer still leaves a castable Q.
    FLDGrowthBuild Out;
    int64 Points = 0;
    LDProgression::FChoiceOutcome Placed;
    FName PlacedId;
    bGood &= GrowthTestReason(*this, TEXT("The opening offer is skipped"), LDProgression::ApplySkipActiveOffer(Content,
        LDProgression::StartBuild(Content), GrowthCardTests::Live(), Out, Points, &Placed, &PlacedId), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("The skip pays its points and places Q's default delivery"),
        Points > 0 && Placed.Result == ELDBuildChoiceResult::Learned && Placed.Slot == 0 && PlacedId == QTargeted
        && Out.Actives.Num() == 1 && Out.Actives[0].Id == QTargeted && Out.Actives[0].Slot == 0);
    const FLDDemoAbilityDefinition* Row = Content.Abilities.FindByPredicate(
        [](const FLDDemoAbilityDefinition& Ability) { return FName(*Ability.Id) == QTargeted; });
    bGood &= TestTrue(TEXT("The placed blank is castable bare: it carries its own damage and a cost the bar holds"),
        Row && Row->bCrafted && !Row->Opening && Row->CooldownFamily == TEXT("cd_craft_q")
        && Row->Values.MomentumCostP2 <= Content.Parameters.Momentum.MaxP2 && !Row->Values.Effects.IsEmpty());
    // A skip at level 2 with Q held fills W; with every unlocked slot held it places nothing.
    bGood &= GrowthTestReason(*this, TEXT("A level-2 skip"), LDProgression::ApplySkipActiveOffer(Content,
        Holding(Content, 2, {{Elbow, 0}}), GrowthCardTests::Live(), Out, Points, &Placed, &PlacedId), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("W takes its default delivery"), Placed.Slot == 1 && PlacedId == WGround && Out.Actives.Num() == 2);
    bGood &= GrowthTestReason(*this, TEXT("A skip with the unlocked slots held"), LDProgression::ApplySkipActiveOffer(Content,
        Holding(Content, 1, {{Elbow, 0}}), GrowthCardTests::Live(), Out, Points, &Placed, &PlacedId), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("Nothing is placed"), Placed.Result == ELDBuildChoiceResult::None && PlacedId.IsNone() && Out.Actives.Num() == 1);
    return bGood;
}

#endif // WITH_DEV_AUTOMATION_TESTS
