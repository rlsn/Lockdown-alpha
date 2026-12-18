#include "Development/LDDevTestProtocol.h"

#include "Development/LDDemoContentDefinitions.h"
#include "Framework/LDPacingTypes.h"
#include "Framework/LDPracticeRoom.h"
#include "Combat/LDAttributeProjection.h"
#include "UI/LDTerms.h"
#include "Combat/LDCombatElements.h"

bool FLDDevTestCommand::SameTerms(const FLDDevTestCommand& Other) const
{
    return Generation == Other.Generation && Life == Other.Life && RequestId == Other.RequestId && Op == Other.Op
        && Amount == Other.Amount && Definition == Other.Definition && Slot == Other.Slot && Stat == Other.Stat
        && CameraPosition == Other.CameraPosition && ResearchTarget == Other.ResearchTarget
        && LDResearch::SameBuild(ResearchBuild, Other.ResearchBuild);
}

bool LDDevTest::IsKnownOp(ELDDevTestOp Op)
{
    switch (Op)
    {
    case ELDDevTestOp::GrantExperience:
    case ELDDevTestOp::RefillResources:
    case ELDDevTestOp::ResetCooldowns:
    case ELDDevTestOp::SetAttribute:
    case ELDDevTestOp::ClearAttributes:
    case ELDDevTestOp::ResetToMatchStart:
    case ELDDevTestOp::RefreshCamps:
    case ELDDevTestOp::OpenCapture:
    case ELDDevTestOp::AllocatePoints:
    case ELDDevTestOp::SkipPreparation:
    case ELDDevTestOp::SetPeaceful:
    case ELDDevTestOp::TeleportToCamera:
    case ELDDevTestOp::ApplyBreakoutPreset:
    case ELDDevTestOp::SpawnGroundState:
    case ELDDevTestOp::SetDailyPreset:
    case ELDDevTestOp::SetMomentum:
    case ELDDevTestOp::SetInvulnerable:
    case ELDDevTestOp::SetCountdownPaused:
    case ELDDevTestOp::AdvanceCountdown:
    case ELDDevTestOp::DecideMatch:
    case ELDDevTestOp::GrantCard:
    case ELDDevTestOp::GrantTestPoints:
    case ELDDevTestOp::SetDummyInfiniteHealth:
    case ELDDevTestOp::SetNoCooldown:
    case ELDDevTestOp::ApplyResearchBuild:
    case ELDDevTestOp::ReadResearch:
    case ELDDevTestOp::SetResearchAIPaused:
    case ELDDevTestOp::SetResearchSpeed:
    case ELDDevTestOp::BringResearchAI:
    case ELDDevTestOp::SetSkill:
    case ELDDevTestOp::InstallCard:
    case ELDDevTestOp::UnlockSlots:
    case ELDDevTestOp::ClearCards:
    case ELDDevTestOp::KillSelf:
    case ELDDevTestOp::Revive:
    case ELDDevTestOp::SetHealthPercent:
    case ELDDevTestOp::ApplyElement:
    case ELDDevTestOp::ClearGroundStates:
    case ELDDevTestOp::SetPracticeBudget:
    case ELDDevTestOp::SetPracticeSparring:
    case ELDDevTestOp::ResetPracticeBlock:
    case ELDDevTestOp::SetPracticeDuel:
        return true;
    default:
        return false;
    }
}

const TCHAR* LDDevTest::OpName(ELDDevTestOp Op)
{
    switch (Op)
    {
    case ELDDevTestOp::GrantExperience: return TEXT("GrantExperience");
    case ELDDevTestOp::RefillResources: return TEXT("RefillResources");
    case ELDDevTestOp::ResetCooldowns: return TEXT("ResetCooldowns");
    case ELDDevTestOp::SetAttribute: return TEXT("SetAttribute");
    case ELDDevTestOp::ClearAttributes: return TEXT("ClearAttributes");
    case ELDDevTestOp::ResetToMatchStart: return TEXT("ResetToMatchStart");
    case ELDDevTestOp::RefreshCamps: return TEXT("RefreshCamps");
    case ELDDevTestOp::OpenCapture: return TEXT("OpenCapture");
    case ELDDevTestOp::AllocatePoints: return TEXT("AllocatePoints");
    case ELDDevTestOp::SkipPreparation: return TEXT("SkipPreparation");
    case ELDDevTestOp::SetPeaceful: return TEXT("SetPeaceful");
    case ELDDevTestOp::TeleportToCamera: return TEXT("TeleportToCamera");
    case ELDDevTestOp::ApplyBreakoutPreset: return TEXT("ApplyBreakoutPreset");
    case ELDDevTestOp::SpawnGroundState: return TEXT("SpawnGroundState");
    case ELDDevTestOp::SetDailyPreset: return TEXT("SetDailyPreset");
    case ELDDevTestOp::SetMomentum: return TEXT("SetMomentum");
    case ELDDevTestOp::SetInvulnerable: return TEXT("SetInvulnerable");
    case ELDDevTestOp::SetCountdownPaused: return TEXT("SetCountdownPaused");
    case ELDDevTestOp::AdvanceCountdown: return TEXT("AdvanceCountdown");
    case ELDDevTestOp::DecideMatch: return TEXT("DecideMatch");
    case ELDDevTestOp::GrantCard: return TEXT("GrantCard");
    case ELDDevTestOp::GrantTestPoints: return TEXT("GrantTestPoints");
    case ELDDevTestOp::SetDummyInfiniteHealth: return TEXT("SetDummyInfiniteHealth");
    case ELDDevTestOp::SetNoCooldown: return TEXT("SetNoCooldown");
    case ELDDevTestOp::ApplyResearchBuild: return TEXT("ApplyResearchBuild");
    case ELDDevTestOp::ReadResearch: return TEXT("ReadResearch");
    case ELDDevTestOp::SetResearchAIPaused: return TEXT("SetResearchAIPaused");
    case ELDDevTestOp::SetResearchSpeed: return TEXT("SetResearchSpeed");
    case ELDDevTestOp::BringResearchAI: return TEXT("BringResearchAI");
    case ELDDevTestOp::SetSkill: return TEXT("SetSkill");
    case ELDDevTestOp::InstallCard: return TEXT("InstallCard");
    case ELDDevTestOp::UnlockSlots: return TEXT("UnlockSlots");
    case ELDDevTestOp::ClearCards: return TEXT("ClearCards");
    case ELDDevTestOp::KillSelf: return TEXT("KillSelf");
    case ELDDevTestOp::Revive: return TEXT("Revive");
    case ELDDevTestOp::SetHealthPercent: return TEXT("SetHealthPercent");
    case ELDDevTestOp::ApplyElement: return TEXT("ApplyElement");
    case ELDDevTestOp::ClearGroundStates: return TEXT("ClearGroundStates");
    case ELDDevTestOp::SetPracticeBudget: return TEXT("SetPracticeBudget");
    case ELDDevTestOp::SetPracticeSparring: return TEXT("SetPracticeSparring");
    case ELDDevTestOp::ResetPracticeBlock: return TEXT("ResetPracticeBlock");
    case ELDDevTestOp::SetPracticeDuel: return TEXT("SetPracticeDuel");
    default: return TEXT("Unknown");
    }
}

bool LDDevTest::IsPracticeOp(ELDDevTestOp Op)
{
    return Op == ELDDevTestOp::GrantTestPoints || Op == ELDDevTestOp::GrantCard
        || Op == ELDDevTestOp::SetNoCooldown || Op == ELDDevTestOp::SetDummyInfiniteHealth
        || Op == ELDDevTestOp::SetSkill || Op == ELDDevTestOp::InstallCard || Op == ELDDevTestOp::ClearCards;
}

bool LDDevTest::IsPracticeRoomOnly(ELDDevTestOp Op)
{
    return Op == ELDDevTestOp::SetPracticeBudget || Op == ELDDevTestOp::SetPracticeSparring || Op == ELDDevTestOp::ResetPracticeBlock
        || Op == ELDDevTestOp::SetPracticeDuel;
}

bool LDDevTest::IsMatchWide(ELDDevTestOp Op)
{
    return Op == ELDDevTestOp::RefreshCamps || Op == ELDDevTestOp::OpenCapture || Op == ELDDevTestOp::SkipPreparation
        || Op == ELDDevTestOp::SetDailyPreset || Op == ELDDevTestOp::SetDummyInfiniteHealth
        || Op == ELDDevTestOp::SetCountdownPaused || Op == ELDDevTestOp::AdvanceCountdown || Op == ELDDevTestOp::DecideMatch
        || Op == ELDDevTestOp::SetResearchAIPaused || Op == ELDDevTestOp::SetResearchSpeed || Op == ELDDevTestOp::BringResearchAI
        || Op == ELDDevTestOp::ClearGroundStates || Op == ELDDevTestOp::SetPracticeSparring || Op == ELDDevTestOp::ResetPracticeBlock
        || Op == ELDDevTestOp::SetPracticeDuel;
}

bool LDDevTest::IsResearchAI(const FLDLobbyView& Lobby, const FGuid& Target)
{
    return Target.IsValid() && Lobby.Members.ContainsByPredicate([&Target](const FLDLobbyMember& Member)
    { return Member.ContenderId == Target && Member.Kind == ELDContenderKind::OpponentAI; });
}

ELDGrowthReason LDDevTest::ValidateShape(const FLDDevTestCommand& Command)
{
    if (Command.RequestId == 0 || !IsKnownOp(Command.Op))
    {
        return ELDGrowthReason::InvalidRequest;
    }
    if (Command.Op >= ELDDevTestOp::ApplyResearchBuild && Command.Op <= ELDDevTestOp::BringResearchAI)
    {
        const bool bApply = Command.Op == ELDDevTestOp::ApplyResearchBuild;
        const bool bAI = Command.Op == ELDDevTestOp::SetResearchAIPaused || Command.Op == ELDDevTestOp::BringResearchAI;
        if (Command.Stat || Command.Slot || !(Command.Definition == FLDDefinitionWire())
            || Command.CameraPosition != FVector::ZeroVector
            || (!bApply && !bAI && Command.ResearchTarget.IsValid()) || (bAI && !Command.ResearchTarget.IsValid())
            || !LDResearch::Shape(Command.ResearchBuild, !bApply)) { return ELDGrowthReason::InvalidRequest; }
        if (Command.Op == ELDDevTestOp::SetResearchSpeed)
        {
            return Command.Amount == 25 || Command.Amount == 50 || Command.Amount == 100 || Command.Amount == 200
                ? ELDGrowthReason::None : ELDGrowthReason::NumericDomain;
        }
        return Command.Op == ELDDevTestOp::SetResearchAIPaused ? (Command.Amount == 0 || Command.Amount == 1
            ? ELDGrowthReason::None : ELDGrowthReason::NumericDomain)
            : Command.Amount == 0 ? ELDGrowthReason::None : ELDGrowthReason::NumericDomain;
    }
    if (Command.ResearchTarget.IsValid() || !LDResearch::Shape(Command.ResearchBuild, true)) { return ELDGrowthReason::InvalidRequest; }
    const bool bSetAttribute = Command.Op == ELDDevTestOp::SetAttribute;
    bool bAmountValid = Command.Amount == 0;
    switch (Command.Op)
    {
    case ELDDevTestOp::GrantExperience:
    case ELDDevTestOp::AllocatePoints:
    case ELDDevTestOp::AdvanceCountdown:
    case ELDDevTestOp::GrantCard:
        bAmountValid = Command.Amount > 0;
        break;
    // Positive awards points; negative spends them (a saved build's shop spending beyond its awards).
    case ELDDevTestOp::GrantTestPoints:
        bAmountValid = Command.Amount != 0 && Command.Amount != MIN_int64;
        break;
    // SetAttribute and SetMomentum take any amount from 0; the commit checks momentum against MOMENTUM.Max.
    case ELDDevTestOp::SetAttribute:
    case ELDDevTestOp::SetMomentum:
        bAmountValid = Command.Amount >= 0;
        break;
    case ELDDevTestOp::SetPeaceful:
    case ELDDevTestOp::SetInvulnerable:
    case ELDDevTestOp::SetCountdownPaused:
    case ELDDevTestOp::SetDummyInfiniteHealth:
    case ELDDevTestOp::SetNoCooldown:
    case ELDDevTestOp::SetPracticeDuel:
        bAmountValid = Command.Amount == 0 || Command.Amount == 1;
        break;
    case ELDDevTestOp::SetPracticeBudget:
        bAmountValid = LDPracticeRoom::IsBudget(Command.Amount);
        break;
    case ELDDevTestOp::SetPracticeSparring:
        bAmountValid = Command.Amount >= 0 && Command.Amount <= int64(ELDPracticeSparring::EmblemRunner);
        break;
    case ELDDevTestOp::SpawnGroundState:
        bAmountValid = Command.Amount >= 1 && Command.Amount < LDGroundStateKindCount;
        break;
    case ELDDevTestOp::SetDailyPreset:
        bAmountValid = LDDevTest::DecodeDailyPreset(Command.Amount, nullptr);
        break;
    case ELDDevTestOp::SetSkill:
        bAmountValid = Command.Amount >= 0 && Command.Amount <= 2;
        break;
    case ELDDevTestOp::InstallCard:
        // Element (low three bits, 0..Rot) plus 8 x the skill pick (0 default, 1..3 Q/W/E).
        bAmountValid = Command.Amount >= 0 && Command.Amount % 8 <= int64(ELDDemoElement::Rot) && Command.Amount / 8 <= 3;
        break;
    case ELDDevTestOp::UnlockSlots:
        bAmountValid = Command.Amount >= 1 && Command.Amount <= 3;
        break;
    case ELDDevTestOp::SetHealthPercent:
        bAmountValid = Command.Amount >= 1 && Command.Amount <= 100;
        break;
    case ELDDevTestOp::ApplyElement:
        bAmountValid = Command.Amount >= 1 && Command.Amount < LDCombatElementCount;
        break;
    default:
        break;
    }
    if (!bAmountValid)
    {
        return ELDGrowthReason::NumericDomain;
    }
    // ADBonusRatio and APBonusRatio are timed/conditional-only stats, so the permanent DEV layer ends at CritChanceBonusRatio.
    if (bSetAttribute ? Command.Stat > uint8(ELDDemoBonusStat::CritChanceBonusRatio) : Command.Stat != 0)
    {
        return ELDGrowthReason::InvalidRequest;
    }
    const bool bNamesDefinition = Command.Op == ELDDevTestOp::AllocatePoints || Command.Op == ELDDevTestOp::ApplyBreakoutPreset
        || Command.Op == ELDDevTestOp::GrantCard || Command.Op == ELDDevTestOp::SetSkill || Command.Op == ELDDevTestOp::InstallCard;
    FName Decoded;
    if (bNamesDefinition ? !Command.Definition.Decode(Decoded) : !(Command.Definition == FLDDefinitionWire()))
    {
        return ELDGrowthReason::InvalidRequest;
    }
    // SetSkill names a Q/W/E slot; InstallCard also the dash (3) and the body (4).
    const uint8 MaxSlot = Command.Op == ELDDevTestOp::SetSkill ? 2 : Command.Op == ELDDevTestOp::InstallCard ? 4 : 0;
    if (Command.Slot > MaxSlot)
    {
        return ELDGrowthReason::InvalidRequest;
    }
    if (Command.CameraPosition.ContainsNaN() || Command.CameraPosition.GetAbsMax() > HALF_WORLD_MAX
        || (Command.Op != ELDDevTestOp::TeleportToCamera && Command.CameraPosition != FVector::ZeroVector))
    {
        return ELDGrowthReason::InvalidRequest;
    }
    return ELDGrowthReason::None;
}

FLDDevTestResult LDDevTest::Refused(const FLDDevTestCommand& Command, ELDGrowthReason Reason, const FString& Detail)
{
    FLDDevTestResult Result;
    Result.Generation = Command.Generation;
    Result.RequestId = Command.RequestId;
    Result.Status = ELDAdmissionStatus::AdmissionRejected;
    Result.Reason = LDGrowthWire::Raw(Reason);
    Result.Detail = Detail;
    return Result;
}

TConstArrayView<LDDevTest::FStatField> LDDevTest::StatFields()
{
    static const FStatField Fields[] =
    {
        {TEXT("MaxHP"), uint8(ELDDemoBonusStat::MaxHPFlat), 2, TEXT("points"), uint8(ELDProjectedAttribute::MaxHP)},
        {TEXT("AD"), uint8(ELDDemoBonusStat::ADFlat), 2, TEXT("points"), uint8(ELDProjectedAttribute::AD)},
        {TEXT("AP"), uint8(ELDDemoBonusStat::APFlat), 2, TEXT("points"), uint8(ELDProjectedAttribute::AP)},
        {TEXT("Resist"), uint8(ELDDemoBonusStat::ResistFlat), 2, TEXT("points"), uint8(ELDProjectedAttribute::Resist)},
        {TEXT("Haste"), uint8(ELDDemoBonusStat::CooldownHasteFlat), 2, TEXT("points"), uint8(ELDProjectedAttribute::CooldownHaste)},
        {TEXT("Range"), uint8(ELDDemoBonusStat::AttackRangeCmFlat), 0, TEXT("cm"), uint8(ELDProjectedAttribute::AttackRange)},
        {TEXT("AttackSpeed"), uint8(ELDDemoBonusStat::AttackSpeedBonusRatio), 2, TEXT("% of base"), uint8(ELDProjectedAttribute::AttackSpeed)},
        {TEXT("MoveSpeed"), uint8(ELDDemoBonusStat::MoveSpeedBonusRatio), 2, TEXT("% of base"), uint8(ELDProjectedAttribute::MoveSpeed)},
        {TEXT("Crit"), uint8(ELDDemoBonusStat::CritChanceBonusRatio), 2, TEXT("percentage points"), uint8(ELDProjectedAttribute::CritChance)},
    };
    return Fields;
}

bool LDDevTest::ParseAmount(const FString& Raw, int64& Out)
{
    Out = 0;
    const FString Text = Raw.TrimStartAndEnd();
    if (Text.IsEmpty() || Text.Len() > 18)
    {
        return false;
    }
    for (const TCHAR Char : Text)
    {
        if (!FChar::IsDigit(Char))
        {
            return false;
        }
    }
    Out = FCString::Atoi64(*Text);
    return Out > 0;
}

bool LDDevTest::ParseScaled(const FString& Raw, int32 Decimals, int64& Out)
{
    Out = 0;
    const FString Text = Raw.TrimStartAndEnd();
    FString Whole, Fraction;
    if (!Text.Split(TEXT("."), &Whole, &Fraction))
    {
        Whole = Text;
    }
    else if (Fraction.IsEmpty())
    {
        return false;
    }
    if (Whole.IsEmpty() || Whole.Len() > 15 || Fraction.Len() > Decimals)
    {
        return false;
    }
    for (const TCHAR Char : Whole + Fraction)
    {
        if (!FChar::IsDigit(Char))
        {
            return false;
        }
    }
    while (Fraction.Len() < Decimals)
    {
        Fraction += TEXT("0");
    }
    Out = FCString::Atoi64(*(Whole + Fraction));
    return true;
}

const TCHAR* LDDevTest::OpLabel(ELDDevTestOp Op)
{
    switch (Op)
    {
    case ELDDevTestOp::GrantExperience: { static const FString Label=FString(TEXT("加"))+LDTerms::Experience; return *Label; }
    case ELDDevTestOp::RefillResources: { static const FString Label=FString(TEXT("补满"))+LDTerms::Health+TEXT("与")+LDTerms::Momentum; return *Label; }
    case ELDDevTestOp::ResetCooldowns: return TEXT("重置冷却");
    case ELDDevTestOp::SetAttribute: return TEXT("设置测试属性");
    case ELDDevTestOp::ClearAttributes: return TEXT("清除测试属性");
    case ELDDevTestOp::ResetToMatchStart: return TEXT("重置到开局");
    case ELDDevTestOp::RefreshCamps: return TEXT("刷新野怪");
    case ELDDevTestOp::OpenCapture: return TEXT("提前开圈");
    case ELDDevTestOp::AllocatePoints: return TEXT("分配属性点");
    case ELDDevTestOp::SkipPreparation: return TEXT("跳过准备，进入场景");
    case ELDDevTestOp::SetPeaceful: return TEXT("和平模式");
    case ELDDevTestOp::TeleportToCamera: return TEXT("传送到镜头位置");
    case ELDDevTestOp::ApplyBreakoutPreset: return TEXT("质变样板");
    case ELDDevTestOp::SpawnGroundState: return TEXT("生成地面状态");
    case ELDDevTestOp::SetDailyPreset: return TEXT("下一局热点");
    case ELDDevTestOp::SetMomentum: { static const FString Label=FString(TEXT("设置"))+LDTerms::Momentum; return *Label; }
    case ELDDevTestOp::SetInvulnerable: return TEXT("生命不减");
    case ELDDevTestOp::SetCountdownPaused: return TEXT("阶段倒计时暂停");
    case ELDDevTestOp::AdvanceCountdown: return TEXT("阶段倒计时前进");
    case ELDDevTestOp::DecideMatch: return TEXT("直接结算");
    case ELDDevTestOp::GrantCard: return TEXT("发牌");
    case ELDDevTestOp::GrantTestPoints: return TEXT("给予属性点");
    case ELDDevTestOp::SetDummyInfiniteHealth: return TEXT("假人无限生命");
    case ELDDevTestOp::SetNoCooldown: return TEXT("无限技能");
    case ELDDevTestOp::ApplyResearchBuild: return TEXT("应用研究构筑");
    case ELDDevTestOp::ReadResearch: return TEXT("采样");
    case ELDDevTestOp::SetResearchAIPaused: return TEXT("AI 决策");
    case ELDDevTestOp::SetResearchSpeed: return TEXT("模拟速度");
    case ELDDevTestOp::BringResearchAI: return TEXT("召回测试对手");
    case ELDDevTestOp::SetSkill: return TEXT("装备技能");
    case ELDDevTestOp::InstallCard: return TEXT("装上卡牌");
    case ELDDevTestOp::UnlockSlots: return TEXT("解锁技能槽");
    case ELDDevTestOp::ClearCards: return TEXT("清空卡牌");
    case ELDDevTestOp::KillSelf: return TEXT("立即阵亡");
    case ELDDevTestOp::Revive: return TEXT("立即复活");
    case ELDDevTestOp::SetHealthPercent: { static const FString Label=FString(TEXT("设置"))+LDTerms::Health; return *Label; }
    case ELDDevTestOp::ApplyElement: return TEXT("给自己上元素");
    case ELDDevTestOp::ClearGroundStates: return TEXT("清除地面状态");
    case ELDDevTestOp::SetPracticeBudget: return TEXT("连招档位");
    case ELDDevTestOp::SetPracticeSparring: return TEXT("陪练");
    case ELDDevTestOp::ResetPracticeBlock: return TEXT("一键复原街区");
    case ELDDevTestOp::SetPracticeDuel: return TEXT("好友斗牛 PK");
    default: return TEXT("未知操作");
    }
}

bool LDDevTest::DecodeDailyPreset(int64 Amount, ELDDailyModifier* Out)
{
    if (Out) { *Out = ELDDailyModifier::None; }
    if (Amount < 0 || Amount > LDPacing::DailyModifiers || (Amount > 0 && !LDPacing::DailyLive(ELDDailyModifier(Amount)))) { return false; }
    if (Out) { *Out = ELDDailyModifier(Amount); }
    return true;
}
