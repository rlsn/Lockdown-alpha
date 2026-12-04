#include "Development/LDResearchWorkbench.h"

#include "Development/LDProgressionRules.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

bool LDResearch::SameBuild(const FLDResearchBuild& A, const FLDResearchBuild& B)
{
    if (A.Level != B.Level || A.XP != B.XP || A.ExtraPoints != B.ExtraPoints || A.ShopSpentPoints != B.ShopSpentPoints || A.Points != B.Points
        || A.Actives.Num() != B.Actives.Num() || A.Cards.Num() != B.Cards.Num()) { return false; }
    for (int32 I = 0; I < A.Actives.Num(); ++I)
    {
        const auto& X = A.Actives[I]; const auto& Y = B.Actives[I];
        if (X.Slot != Y.Slot || X.DefinitionId != Y.DefinitionId || X.bNonAttack != Y.bNonAttack) { return false; }
    }
    for (int32 I = 0; I < A.Cards.Num(); ++I)
    {
        const auto& X = A.Cards[I]; const auto& Y = B.Cards[I];
        if (X.DefinitionId != Y.DefinitionId || X.Target.Kind != Y.Target.Kind
            || X.Target.Active != Y.Target.Active || X.Target.Element != Y.Target.Element) { return false; }
    }
    return true;
}

bool LDResearch::Shape(const FLDResearchBuild& Recipe, bool bEmpty)
{
    if (bEmpty) { return SameBuild(Recipe, FLDResearchBuild()); }
    if (Recipe.Level < 1 || Recipe.XP < 0 || Recipe.ExtraPoints < 0 || Recipe.ExtraPoints > MAX_int32
        || Recipe.ShopSpentPoints < 0 || Recipe.ShopSpentPoints > MAX_int32
        || Recipe.Points.Num() != 5 || Recipe.Actives.Num() < 1 || Recipe.Actives.Num() > 3
        || Recipe.Cards.Num() > MaxCards) { return false; }
    for (int32 Points : Recipe.Points) { if (Points < 0 || Points > 10000) { return false; } }
    for (int32 I = 0; I < Recipe.Actives.Num(); ++I)
    {
        FLDDefinitionWire Wire;
        if (Recipe.Actives[I].Slot != I || !FLDDefinitionWire::Encode(Recipe.Actives[I].DefinitionId, Wire)) { return false; }
    }
    for (const auto& Card : Recipe.Cards)
    {
        FLDDefinitionWire Wire;
        if (!FLDDefinitionWire::Encode(Card.DefinitionId, Wire) || Card.Serial || Card.OfferOrdinal
            || uint8(Card.Target.Kind) == 1 || uint8(Card.Target.Kind) > uint8(ELDCardTargetKind::Body)
            || uint8(Card.Target.Element) > uint8(ELDDemoElement::Rot)) { return false; }
        if (Card.Target.Kind == ELDCardTargetKind::Skill && Card.Target.Active.IsNone()) { return false; }
        if (!Card.Target.Active.IsNone()
            && (Card.Target.Kind == ELDCardTargetKind::None || !FLDDefinitionWire::Encode(Card.Target.Active, Wire))) { return false; }
        if (Card.Target.Kind == ELDCardTargetKind::None && Card.Target.Element != ELDDemoElement::None) { return false; }
    }
    return true;
}

FLDResearchBuild LDResearch::Capture(const FLDGrowthBuild& Build, const FLDProgressionState& Progression)
{
    FLDResearchBuild Recipe;
    Recipe.Level = Build.Level; Recipe.XP = Progression.CumulativeXP;
    Recipe.ExtraPoints = Build.AwardedPoints;
    Recipe.ShopSpentPoints = Build.ShopSpentPoints;
    Recipe.Points = Build.StatPoints;
    for (const auto& Active : Build.Actives)
    {
        auto& Row = Recipe.Actives.AddDefaulted_GetRef();
        Row.Slot = Active.Slot; Row.DefinitionId = Active.Id; Row.bNonAttack = Active.bNonAttack;
    }
    for (const auto& Card : Build.Cards)
    {
        auto& Row = Recipe.Cards.AddDefaulted_GetRef();
        Row.DefinitionId = Card.Id; Row.Target.Kind = Card.Target.Kind;
        Row.Target.Active = Card.Target.Active; Row.Target.Element = Card.Target.Element;
    }
    return Recipe;
}

ELDGrowthReason LDResearch::Compile(const FLDDemoContentDefinitions& Content, const FLDResearchBuild& Recipe,
    uint16 NextSerial, FLDGrowthBuild& Out, FString& Error)
{
    if (!Shape(Recipe) || Recipe.Points.Num() != Content.Stats.Num())
    { Error = TEXT("构筑配方形状无效；需要五维点数、连续技能槽及有界牌库。"); return ELDGrowthReason::InvalidRequest; }
    uint8 Level = 0;
    if (LDProgression::LevelForXP(Content.Progression, Recipe.XP, Level) != ELDGrowthReason::None || Level != Recipe.Level)
    { Error = TEXT("等级与累计经验不匹配。"); return ELDGrowthReason::NumericDomain; }
    if (NextSerial == 0 || int32(NextSerial) + Recipe.Cards.Num() > MAX_uint16)
    { Error = TEXT("本局卡牌身份已耗尽，请开始新局。"); return ELDGrowthReason::CapacityExceeded; }
    int64 Earned = 0, Spent = Recipe.ShopSpentPoints;
    const ELDGrowthReason Budget = LDProgression::EarnedPoints(Content, Recipe.Level, Recipe.XP, Earned);
    if (Budget != ELDGrowthReason::None) { Error = LDGrowthWire::ReasonName(Budget); return Budget; }
    if (Earned > MAX_int64 - Recipe.ExtraPoints)
    { Error = TEXT("配方点数超出数值范围。"); return ELDGrowthReason::ArithmeticOverflow; }
    for (int32 Points : Recipe.Points) { Spent += Points; }
    if (Spent > Earned + Recipe.ExtraPoints)
    { Error = TEXT("分配点数超过等级与额外点数的总预算。"); return ELDGrowthReason::NotEnoughPoints; }
    FLDGrowthBuild Build = LDProgression::StartBuild(Content, uint8(Recipe.Actives.Num()));
    Build.Level = Recipe.Level; Build.StatPoints = Recipe.Points;
    Build.AwardedPoints = Recipe.ExtraPoints; Build.NextCardSerial = NextSerial;
    Build.ShopSpentPoints = Recipe.ShopSpentPoints;
    Build.Actives.Reset();
    for (const auto& Active : Recipe.Actives) { Build.Actives.Add({Active.DefinitionId, Active.Slot, Active.bNonAttack}); }
    ELDGrowthReason Reason = LDProgression::ValidateBuild(Content, Build);
    if (Reason != ELDGrowthReason::None) { Error = LDGrowthWire::ReasonName(Reason); return Reason; }
    TArray<uint16> Serials;
    for (const auto& Card : Recipe.Cards)
    {
        uint16 Serial = 0;
        Reason = LDProgression::ReceiveCard(Content, Build, Card.DefinitionId, 0, Serial);
        if (Reason != ELDGrowthReason::None)
        { Error = Card.DefinitionId.ToString() + TEXT(": ") + LDGrowthWire::ReasonName(Reason); return Reason; }
        Serials.Add(Serial);
    }
    const LDProgression::FBuildContext Context{LDProgression::EMatchStage::Rest, ELDLifePhase::Alive};
    TArray<int32> Pending;
    for (int32 I = 0; I < Recipe.Cards.Num(); ++I)
    { if (Recipe.Cards[I].IsInstalled()) { Pending.Add(I); } }
    while (!Pending.IsEmpty())
    {
        bool bProgress = false;
        int32 FailedIndex = INDEX_NONE;
        for (int32 I = 0; I < Pending.Num();)
        {
            const int32 Index = Pending[I];
            const auto& Card = Recipe.Cards[Index];
            const FLDCardTarget Target{Card.Target.Kind, Card.Target.Active, Card.Target.Element};
            FLDGrowthBuild Installed;
            Reason = LDProgression::ApplyInstallCard(Content, Build, Serials[Index], Target, Context, Installed);
            if (Reason == ELDGrowthReason::None)
            {
                Build = MoveTemp(Installed);
                Pending.RemoveAt(I);
                bProgress = true;
            }
            else { FailedIndex = Index; ++I; }
        }
        if (!bProgress)
        { Error = Recipe.Cards[FailedIndex].DefinitionId.ToString() + TEXT(": ") + LDGrowthWire::ReasonName(Reason); return Reason; }
    }
    int64 Unspent = 0;
    Reason = LDProgression::UnspentPoints(Content, Build, Recipe.XP, Unspent);
    if (Reason == ELDGrowthReason::None) { Reason = LDProgression::ValidateBuild(Content, Build); }
    if (Reason != ELDGrowthReason::None) { Error = LDGrowthWire::ReasonName(Reason); return Reason; }
    Out = MoveTemp(Build);
    Error.Reset();
    return ELDGrowthReason::None;
}

namespace
{
FString PresetPath(int32 Slot)
{
    return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ResearchWorkbench"), FString::Printf(TEXT("Preset%d.json"), Slot + 1));
}
bool Whole(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, int64 Min, int64 Max, int64& Out)
{
    double Value = 0;
    if (!Object || !Object->TryGetNumberField(Key, Value) || !FMath::IsFinite(Value)
        || Value < double(Min) || Value > double(Max) || FMath::FloorToDouble(Value) != Value) { return false; }
    Out = int64(Value); return true;
}
}

bool LDResearch::EncodePreset(const FString& Catalog, const FString& Map, const FLDResearchBuild& Recipe,
    const FVector& Bookmark, FString& Json, FString& Error)
{
    if (!Shape(Recipe) || Bookmark.ContainsNaN()
        || Bookmark.GetAbsMax() > HALF_WORLD_MAX || Recipe.XP > 9007199254740991LL)
    { Error = TEXT("预设无效，未写入文件。"); return false; }
    auto Root = MakeShared<FJsonObject>();
    Root->SetNumberField(TEXT("version"), 1); Root->SetStringField(TEXT("catalog"), Catalog); Root->SetStringField(TEXT("map"), Map);
    Root->SetNumberField(TEXT("level"), Recipe.Level); Root->SetNumberField(TEXT("xp"), double(Recipe.XP));
    Root->SetNumberField(TEXT("extra_points"), double(Recipe.ExtraPoints));
    Root->SetNumberField(TEXT("shop_spent_points"), double(Recipe.ShopSpentPoints));
    Root->SetNumberField(TEXT("x"), Bookmark.X); Root->SetNumberField(TEXT("y"), Bookmark.Y); Root->SetNumberField(TEXT("z"), Bookmark.Z);
    TArray<TSharedPtr<FJsonValue>> Points, Actives, Cards;
    for (int32 P : Recipe.Points) { Points.Add(MakeShared<FJsonValueNumber>(P)); }
    for (const auto& A : Recipe.Actives)
    {
        auto O = MakeShared<FJsonObject>(); O->SetStringField(TEXT("id"), A.DefinitionId.ToString());
        O->SetBoolField(TEXT("non_attack"), A.bNonAttack); Actives.Add(MakeShared<FJsonValueObject>(O));
    }
    for (const auto& C : Recipe.Cards)
    {
        auto O = MakeShared<FJsonObject>(); O->SetStringField(TEXT("id"), C.DefinitionId.ToString());
        O->SetNumberField(TEXT("target"), uint8(C.Target.Kind)); O->SetStringField(TEXT("host"), C.Target.Active.ToString());
        O->SetNumberField(TEXT("element"), uint8(C.Target.Element)); Cards.Add(MakeShared<FJsonValueObject>(O));
    }
    Root->SetArrayField(TEXT("points"), Points); Root->SetArrayField(TEXT("actives"), Actives); Root->SetArrayField(TEXT("cards"), Cards);
    Json.Reset();
    if (!FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Json)))
    { Error = TEXT("预设序列化失败。"); return false; }
    Error.Reset(); return true;
}

bool LDResearch::Save(int32 Slot, const FString& Catalog, const FString& Map, const FLDResearchBuild& Recipe,
    const FVector& Bookmark, FString& Error)
{
#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
    if (Slot < 0 || Slot >= PresetSlots) { Error = TEXT("未知预设槽。"); return false; }
    FString Json;
    if (!EncodePreset(Catalog, Map, Recipe, Bookmark, Json, Error)) { return false; }
    const FString Path = PresetPath(Slot), Temp = Path + TEXT(".tmp");
    if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true)
        || !FFileHelper::SaveStringToFile(Json, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
        || !IFileManager::Get().Move(*Path, *Temp, true, true))
    {
        Error = TEXT("预设写入失败，检查 Saved/ResearchWorkbench 的写入权限。");
        if (!IFileManager::Get().Delete(*Temp, false, true)) { Error += TEXT(" 临时文件清理失败。"); }
        return false;
    }
    return true;
#else
    Error = TEXT("发行版本不支持研究预设。"); return false;
#endif
}

bool LDResearch::Load(int32 Slot, const FString& Catalog, const FString& Map, FLDResearchBuild& Recipe,
    FVector& Bookmark, FString& Error)
{
#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
    if (Slot < 0 || Slot >= PresetSlots) { Error = TEXT("未知预设槽。"); return false; }
    const FString Path = PresetPath(Slot);
    const int64 Size = IFileManager::Get().FileSize(*Path);
    if (Size < 1 || Size > 128 * 1024) { Error = TEXT("预设不存在或超过 128 KiB。"); return false; }
    FString Json;
    if (!FFileHelper::LoadFileToString(Json, *Path))
    { Error = TEXT("预设文件读取失败。"); return false; }
    return DecodePreset(Catalog, Map, Json, Recipe, Bookmark, Error);
#else
    Error = TEXT("发行版本不支持研究预设。"); return false;
#endif
}

bool LDResearch::DecodePreset(const FString& Catalog, const FString& Map, const FString& Json,
    FLDResearchBuild& Recipe, FVector& Bookmark, FString& Error)
{
    TSharedPtr<FJsonObject> Root;
    if (Json.Len() > 128 * 1024 || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root)
    { Error = TEXT("预设 JSON 损坏。"); return false; }
    auto Bad = [&Error]() { Error = TEXT("预设字段无效，未替换当前草稿。"); return false; };
    int64 N = 0; FString Identity, SavedMap;
    if (!Whole(Root, TEXT("version"), 1, 1, N) || !Root->TryGetStringField(TEXT("catalog"), Identity) || Identity != Catalog
        || !Root->TryGetStringField(TEXT("map"), SavedMap) || SavedMap != Map)
    { Error = TEXT("预设版本、内容目录或地图不匹配。"); return false; }
    FLDResearchBuild Loaded;
    if (!Whole(Root, TEXT("level"), 1, 255, N)) { return Bad(); } Loaded.Level = uint8(N);
    if (!Whole(Root, TEXT("xp"), 0, 9007199254740991LL, Loaded.XP)
        || !Whole(Root, TEXT("extra_points"), 0, MAX_int32, Loaded.ExtraPoints)
        || !Whole(Root, TEXT("shop_spent_points"), 0, MAX_int32, Loaded.ShopSpentPoints)) { return Bad(); }
    FVector Position;
    if (!Root->TryGetNumberField(TEXT("x"), Position.X) || !Root->TryGetNumberField(TEXT("y"), Position.Y)
        || !Root->TryGetNumberField(TEXT("z"), Position.Z) || Position.ContainsNaN() || Position.GetAbsMax() > HALF_WORLD_MAX) { return Bad(); }
    const TArray<TSharedPtr<FJsonValue>> *Points = nullptr, *Actives = nullptr, *Cards = nullptr;
    if (!Root->TryGetArrayField(TEXT("points"), Points) || Points->Num() != 5
        || !Root->TryGetArrayField(TEXT("actives"), Actives) || Actives->Num() < 1 || Actives->Num() > 3
        || !Root->TryGetArrayField(TEXT("cards"), Cards) || Cards->Num() > MaxCards) { return Bad(); }
    for (const auto& Value : *Points)
    {
        double P = 0;
        if (!Value->TryGetNumber(P) || !FMath::IsFinite(P) || P < 0 || P > 10000 || FMath::FloorToDouble(P) != P) { return Bad(); }
        Loaded.Points.Add(int32(P));
    }
    for (const auto& Value : *Actives)
    {
        const TSharedPtr<FJsonObject>* O = nullptr; FString Id; bool NonAttack = false;
        if (!Value->TryGetObject(O) || !(*O)->TryGetStringField(TEXT("id"), Id) || !(*O)->TryGetBoolField(TEXT("non_attack"), NonAttack)) { return Bad(); }
        auto& A = Loaded.Actives.AddDefaulted_GetRef(); A.Slot = uint8(Loaded.Actives.Num() - 1); A.DefinitionId = FName(*Id); A.bNonAttack = NonAttack;
    }
    for (const auto& Value : *Cards)
    {
        const TSharedPtr<FJsonObject>* O = nullptr; FString Id, Host;
        if (!Value->TryGetObject(O) || !(*O)->TryGetStringField(TEXT("id"), Id) || !(*O)->TryGetStringField(TEXT("host"), Host)
            || !Whole(*O, TEXT("target"), 0, uint8(ELDCardTargetKind::Body), N)) { return Bad(); }
        auto& C = Loaded.Cards.AddDefaulted_GetRef(); C.DefinitionId = FName(*Id); C.Target.Kind = ELDCardTargetKind(N); C.Target.Active = FName(*Host);
        if (!Whole(*O, TEXT("element"), 0, uint8(ELDDemoElement::Rot), N)) { return Bad(); } C.Target.Element = ELDDemoElement(N);
    }
    if (!Shape(Loaded)) { return Bad(); }
    Recipe = MoveTemp(Loaded); Bookmark = Position; Error.Reset(); return true;
}
